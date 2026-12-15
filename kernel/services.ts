// 서비스: ROS의 서비스처럼 요청·응답. 같은 프로세스라 그냥 함수 호출이다.
// 한 서비스는 플러그인 하나만 제공한다. 프레임마다 엔티티 단위로 부르지 말고 묶어서 부른다.

export interface Service<Req, Res> {
  readonly name: string;
  readonly __req?: Req;
  readonly __res?: Res;
}

export function defineService<Req, Res>(name: string): Service<Req, Res> {
  return Object.freeze({name});
}

interface Provided {plugin: string; handler: (req: any) => any}

export class ServiceRegistry {
  private map = new Map<string, Provided>();

  provide<Req, Res>(service: Service<Req, Res>, plugin: string, handler: (req: Req) => Res): void {
    const prev = this.map.get(service.name);
    if (prev) throw new Error(`서비스 ${service.name}는 이미 ${prev.plugin}가 제공한다 (${plugin}가 다시 제공하려 함)`);
    this.map.set(service.name, {plugin, handler});
  }

  has(service: Service<unknown, unknown>): boolean {return this.map.has(service.name);}

  call<Req, Res>(service: Service<Req, Res>, req: Req): Res {
    const p = this.map.get(service.name);
    if (!p) throw new Error(`서비스 ${service.name}를 제공하는 플러그인이 없다`);
    return p.handler(req);
  }

  /** 없으면 undefined를 돌려준다(선택 의존용). */
  tryCall<Req, Res>(service: Service<Req, Res>, req: Req): Res | undefined {
    const p = this.map.get(service.name);
    return p ? p.handler(req) : undefined;
  }

  list(): {name: string; plugin: string}[] {
    return [...this.map].map(([name, p]) => ({name, plugin: p.plugin}));
  }
}
