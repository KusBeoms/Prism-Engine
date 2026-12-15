// 타입 있는 메시지 버스. ROS의 토픽처럼 플러그인끼리 발행·구독으로만 대화한다.
// 같은 프로세스 안이라 직렬화가 없다. 토픽은 문자열이 아니라 정수 id로 찾고,
// 메시지는 토픽별 배열에 모았다가 단계(phase) 경계에서 한 번에 넘긴다.
// 배열은 프레임마다 재사용해서 메시지마다 할당하지 않는다(메시지 객체 자체는 보낸 쪽 몫).

export interface Topic<T> {
  readonly id: number;
  readonly name: string;
  /** 타입 표시용. 실행 중에는 쓰지 않는다. */
  readonly __type?: T;
}

const topicNames = new Map<string, Topic<unknown>>();
let nextTopicId = 0;

/** 토픽을 정의한다. 같은 이름은 같은 토픽을 돌려준다(플러그인 두 곳에서 정의해도 하나). */
export function defineTopic<T>(name: string): Topic<T> {
  const found = topicNames.get(name);
  if (found) return found as Topic<T>;
  const topic: Topic<T> = Object.freeze({id: nextTopicId++, name});
  topicNames.set(name, topic as Topic<unknown>);
  return topic;
}

export type Handler<T> = (batch: readonly T[]) => void;

interface Channel {
  /** 이번에 모으는 쪽 */
  pending: unknown[];
  /** 넘기는 중인 쪽. 넘기는 동안 발행된 메시지는 pending으로 가서 다음 flush에 간다. */
  delivering: unknown[];
  handlers: Handler<unknown>[];
  /** latch 토픽의 마지막 값 */
  last: unknown;
  hasLast: boolean;
  published: number;
}

export interface BusStats {topic: string; published: number; subscribers: number}

export class MessageBus {
  private channels: Channel[] = [];

  private channel(topic: Topic<unknown>): Channel {
    let ch = this.channels[topic.id];
    if (!ch) {
      ch = {pending: [], delivering: [], handlers: [], last: undefined, hasLast: false, published: 0};
      this.channels[topic.id] = ch;
    }
    return ch;
  }

  publish<T>(topic: Topic<T>, message: T): void {
    const ch = this.channel(topic as Topic<unknown>);
    ch.pending.push(message);
    ch.last = message;
    ch.hasLast = true;
    ch.published++;
  }

  /** 배치 단위로 받는다. 돌려준 함수를 부르면 구독을 끊는다. */
  subscribe<T>(topic: Topic<T>, handler: Handler<T>): () => void {
    const ch = this.channel(topic as Topic<unknown>);
    ch.handlers.push(handler as Handler<unknown>);
    return () => {
      const i = ch.handlers.indexOf(handler as Handler<unknown>);
      if (i >= 0) ch.handlers.splice(i, 1);
    };
  }

  /** 마지막으로 발행된 값(상태 토픽용). 없으면 undefined. */
  latest<T>(topic: Topic<T>): T | undefined {
    const ch = this.channels[topic.id];
    return ch && ch.hasLast ? (ch.last as T) : undefined;
  }

  /** 모인 메시지를 구독자에게 한 번에 넘긴다. 엔진이 단계 경계마다 부른다. */
  flush(): number {
    let delivered = 0;
    for (const ch of this.channels) {
      if (!ch || ch.pending.length === 0) continue;
      const batch = ch.pending;
      ch.pending = ch.delivering;
      ch.delivering = batch;
      for (const h of ch.handlers) h(batch);
      delivered += batch.length;
      batch.length = 0;
    }
    return delivered;
  }

  stats(): BusStats[] {
    const out: BusStats[] = [];
    for (const topic of topicNames.values()) {
      const ch = this.channels[topic.id];
      if (ch) out.push({topic: topic.name, published: ch.published, subscribers: ch.handlers.length});
    }
    return out;
  }
}
