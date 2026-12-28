// 만든 파일: tools/gen-api.mjs가 엔진 명령 정의(prism_api_dump)에서 만든다. 손으로 고치지 않는다.
// 명령 이름 → 인자·결과 타입. 게임 코드와 에디터 코드 편집기가 자동완성에 쓴다 (클라이언트는 prism.ts).
// 엔진 API 3, 명령 374개.

/* eslint-disable */
export interface PrismCommands {
  /**
   * 간격 똑같이
   *
   * 고른 노드를 한 축으로 간격이 똑같게 벌린다 (양 끝은 그대로). by가 gaps면 사이 틈을, centers면 가운데끼리 거리를 같게
   *
   * MCP 도구 `align_distribute` · 묶음 align
   */
  "align.distribute": {
    args: {
      /** 축 — 기본 "x" */
      axis?: "x" | "y" | "z";
      /** 무엇을 같게 (틈·가운데) — 기본 "gaps" */
      by?: "gaps" | "centers";
      /** 틈을 이 값으로 (없으면 양 끝 사이를 고르게) — 0~100000, 단위 length */
      gap?: number;
      ids?: number[];
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 맞추기
   *
   * 고른 노드를 한 축으로 맞춘다: 가장 작은 쪽·가운데·큰 쪽. relative가 selection이면 고른 것 전체, first면 첫 노드, origin이면 0에 맞춘다
   *
   * MCP 도구 `align_nodes` · 묶음 align
   */
  "align.nodes": {
    args: {
      /** 축 — 기본 "x" */
      axis?: "x" | "y" | "z";
      ids?: number[];
      /** 무엇에 — 기본 "selection" */
      relative?: "selection" | "first" | "origin";
      /** 어디에 (작은 쪽·가운데·큰 쪽) — 기본 "center" */
      to?: "min" | "center" | "max";
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 클립 만들기
   *
   * 새 클립을 만든다 (copy를 주면 그 클립을 복사). 만든 클립이 키를 찍는 클립이 된다
   *
   * MCP 도구 `anim_clip_add` · 묶음 anim
   */
  "anim.clip.add": {
    args: {
      /** 복사할 클립 — 0~ */
      copy?: number;
      /** 애니메이터 노드 (없으면 고른 노드의 애니메이터) — 1~ */
      id?: number;
      /** 길이(초) — ~3600, 기본 2 */
      length?: number;
      /** 이름 */
      name?: string;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 타임라인에서 옮기기
   *
   * 타임라인에 놓인 클립을 옮긴다 (다른 트랙으로도). 자석·밀어내기 규칙은 anim.clip.place와 같다
   *
   * MCP 도구 `anim_clip_move` · 묶음 anim
   */
  "anim.clip.move": {
    args: {
      /** 애니메이터 노드 (없으면 고른 노드의 애니메이터) — 1~ */
      id?: number;
      /** 트랙 안 번호 — 0~ */
      index: number;
      /** 붙는 거리(초) — 0~10, 기본 0.2 */
      snap?: number;
      /** 새 시작(초) — 0~100000 */
      start: number;
      /** 옮길 트랙 — 0~31 */
      to_track?: number;
      /** 지금 트랙 — 0~ */
      track: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 타임라인에 놓기
   *
   * 클립을 타임라인 트랙에 놓는다 (488). 끝끼리 snap 초 안이면 자석처럼 붙고, 겹치면 겹친 클립 뒤로 민다. start가 없으면 그 트랙 끝에 붙인다. 트랙이 모자라면 만든다
   *
   * MCP 도구 `anim_clip_place` · 묶음 anim
   */
  "anim.clip.place": {
    args: {
      /** 클립 — 0~ */
      clip: number;
      /** 애니메이터 노드 (없으면 고른 노드의 애니메이터) — 1~ */
      id?: number;
      /** 붙는 거리(초) — 0~10, 기본 0.2 */
      snap?: number;
      /** 시작(초) — 0~100000 */
      start?: number;
      /** 트랙 (0이 맨 아래) — 0~31, 기본 0 */
      track?: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 클립 지우기
   *
   * 클립을 지운다 (타임라인에 놓인 것도 함께)
   *
   * MCP 도구 `anim_clip_remove` · 묶음 anim
   */
  "anim.clip.remove": {
    args: {
      /** 클립 — 0~ */
      clip: number;
      /** 애니메이터 노드 (없으면 고른 노드의 애니메이터) — 1~ */
      id?: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 클립 고치기
   *
   * 클립 이름·길이를 바꾼다. root를 켜면 게임에서 그 클립의 가로 이동량으로 캐릭터를 옮긴다 (루트 모션: 벽에 막히고, 자세는 제자리에 남는다)
   *
   * MCP 도구 `anim_clip_set` · 묶음 anim
   */
  "anim.clip.set": {
    args: {
      /** 클립 — 0~ */
      clip: number;
      /** 애니메이터 노드 (없으면 고른 노드의 애니메이터) — 1~ */
      id?: number;
      /** 길이(초) — ~3600 */
      length?: number;
      /** 이름 */
      name?: string;
      /** 루트 모션 (이동량으로 캐릭터 옮기기) */
      root?: boolean;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 타임라인에서 빼기
   *
   * 타임라인에서 클립 하나를 뺀다 (클립은 남는다)
   *
   * MCP 도구 `anim_clip_unplace` · 묶음 anim
   */
  "anim.clip.unplace": {
    args: {
      /** 애니메이터 노드 (없으면 고른 노드의 애니메이터) — 1~ */
      id?: number;
      /** 트랙 안 번호 — 0~ */
      index: number;
      /** 트랙 — 0~ */
      track: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 클립 사건
   *
   * 클립의 한 시각에 사건을 둔다(발소리, 타격). 게임에서 그 시각을 지나면 스크립트의 onAnimation(name)이 받는다. 같은 시각·이름이면 그대로 두고, remove면 그 시각(0.01초 안)의 사건을 지운다 (name을 주면 그 이름만)
   *
   * MCP 도구 `anim_event_set` · 묶음 anim
   */
  "anim.event.set": {
    args: {
      /** 클립 (없으면 고른 클립) — 0~ */
      clip?: number;
      /** 애니메이터 노드 (없으면 고른 노드의 애니메이터) — 1~ */
      id?: number;
      /** 이름 */
      name?: string;
      /** 지우기 — 기본 false */
      remove?: boolean;
      /** 시각(초, 없으면 재생 헤드) — 0~3600 */
      time?: number;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 동작 내보내기
   *
   * 애니메이터 노드와 아래(메시·뼈대 메시 포함)를 클립과 함께 glTF(.gltf/.glb)로 내보낸다 (487). ease 키가 있는 채널은 1/30초마다 구워 같은 움직임을 남긴다
   *
   * MCP 도구 `anim_export` · 묶음 anim
   */
  "anim.export": {
    args: {
      /** 클립 (없으면 모두) */
      clips?: number[];
      /** ease 굽기 초당 수 — 1~240, 기본 30 */
      fps?: number;
      /** 애니메이터 노드 (없으면 고른 노드의 애니메이터) — 1~ */
      id?: number;
      /** 파일 (.gltf .glb) */
      path: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 상태 기계 값 넣어 보기
   *
   * 게임이 도는 중에 상태 기계의 값 하나를 넣어 본다 (켜기와 방아쇠는 0이나 1). 스크립트 없이 전환을 시험할 때 쓴다. 게임을 멈추면 사라지고 되돌리기 기록에 남지 않는다
   *
   * MCP 도구 `anim_graph_drive` · 묶음 anim
   */
  "anim.graph.drive": {
    args: {
      /** 애니메이터 노드 (없으면 고른 노드의 애니메이터) — 1~ */
      id?: number;
      /** 값 이름 */
      name: string;
      /** 값 */
      value: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 상태 기계 보기
   *
   * 상태 기계를 읽는다: 원본(graph), 쓸 수 없으면 까닭(error), 고를 수 있는 클립. 게임이 도는 중이면 층마다 지금 상태(now)와 값(live)도 준다
   *
   * MCP 도구 `anim_graph_info` · 묶음 anim · 읽기만
   */
  "anim.graph.info": {
    args: {
      /** 애니메이터 노드 (없으면 고른 노드의 애니메이터) — 1~ */
      id?: number;
    };
    result: {
      /** 고를 수 있는 클립 */
      clips?: string[];
      /** 쓸 수 없는 까닭 */
      error?: string;
      /** 상태 기계 원본 (없으면 null) */
      graph?: unknown;
      /** 애니메이터 노드 */
      id?: number;
      /** 클립이 움직이는 관절 */
      joints?: string[];
      /** 값의 지금 값 (게임 중) */
      live?: unknown;
      /** 층마다 지금 상태 (게임 중) */
      now?: string[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 상태 기계 바꾸기
   *
   * 애니메이터의 상태 기계를 통째로 바꾼다 (없으면 만든다). 먼저 anim.graph.info로 읽어 고친 것을 넣는다. 클립·값·상태 이름이 맞는지 검사하고, 틀리면 아무것도 바꾸지 않는다. graph 없이 copy에 다른 애니메이터 노드를 주면 그 상태 기계를 복사한다. 둘 다 없으면 지금 클립으로 처음 것을 만든다
   *
   * MCP 도구 `anim_graph_set` · 묶음 anim
   */
  "anim.graph.set": {
    args: {
      /** 복사해 올 애니메이터 노드 — 1~ */
      copy?: number;
      /** 상태 기계 */
      graph?: {
        /** 층 (0번이 온몸, 그 위는 덮는 동작) */
        layers: Array<{
          /** 이 관절 아래만 움직인다 (위층) */
          mask?: string;
          /** 이름 */
          name?: string;
          /** 시작 상태 (없으면 첫 상태) */
          start?: string;
          /** 상태 */
          states: {
            /** 값으로 섞을 클립 줄 */
            blend?: {
              /** 값 */
              at: number;
              /** 클립 */
              clip: string;
            }[];
            /** 줄의 자리를 정하는 값 */
            by?: string;
            /** 클립 (위층에서 비우면 아래층이 보인다) */
            clip?: string;
            /** 되풀이 — 기본 true */
            loop?: boolean;
            /** 이름 */
            name: string;
            /** 빠르기 — -100~100, 기본 1 */
            speed?: number;
            /** 빠르기에 곱할 값 */
            speed_by?: string;
            /** 그림에서 가로 자리 */
            x?: number;
            /** 그림에서 세로 자리 */
            y?: number;
          }[];
          /** 전환 (앞에 있는 것이 먼저) */
          transitions?: Array<{
            /** 클립의 이만큼이 지난 뒤에 (1이면 끝난 뒤) — 0~1 */
            exit?: number;
            /** 스며드는 시간 (초) — 0~10, 기본 0.2 */
            fade?: number;
            /** 떠나는 상태 (*이면 어디서나) — 기본 "*" */
            from?: string;
            /** 가는 상태 */
            to: string;
            /** 조건 (모두 맞아야 한다) */
            when?: Array<{
              /** 켜져 있는가 (켜기) — 기본 true */
              is?: boolean;
              /** 견주기 (숫자) — 기본 ">" */
              op?: ">" | "<" | ">=" | "<=" | "==" | "!=";
              /** 값 */
              param: string;
              /** 견줄 수 — 기본 0 */
              value?: number;
            }>;
          }>;
        }>;
        /** 값 */
        params?: Array<{
          /** 이름 */
          name: string;
          /** 종류 (숫자, 켜기, 방아쇠) — 기본 "number" */
          type?: "number" | "flag" | "trigger";
          /** 처음 값 */
          value?: number | boolean;
        }>;
      };
      /** 애니메이터 노드 (없으면 고른 노드의 애니메이터) — 1~ */
      id?: number;
      /** 상태 기계를 뗀다 — 기본 false */
      remove?: boolean;
    };
    result: {
      /** 애니메이터 노드 */
      id?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: false;
  };
  /**
   * 애니메이터 상태
   *
   * 애니메이터 상태: 클립(이름·길이·채널·키 시각), 트랙, 지금 시각·보기·길이, 키가 들어갈 클립. pose를 켜면 지금 포즈(관절마다 값과 기본자세가 아닌지), path를 주면 그 관절의 키
   *
   * MCP 도구 `anim_info` · 묶음 anim · 읽기만
   */
  "anim.info": {
    args: {
      /** 애니메이터 노드 (없으면 고른 노드의 애니메이터) — 1~ */
      id?: number;
      /** 키를 볼 관절 노드 — 1~ */
      node?: number;
      /** 키를 볼 관절 경로 */
      path?: string;
      /** 지금 포즈 — 기본 false */
      pose?: boolean;
    };
    result: {
      /** 고른 클립 */
      active?: number;
      /** 저절로 키 찍기 */
      auto_key?: boolean;
      /** 게임이 시작될 때 재생할 클립 */
      autoplay?: string;
      /** 클립 */
      clips?: {
        /** 채널 수 */
        channels?: number;
        /** 사건 */
        events?: {
          /** 이름 */
          name?: string;
          /** 시각(초) */
          time?: number;
          [key: string]: unknown;
        }[];
        /** 차례 */
        index?: number;
        /** 키 시각(초) */
        key_times?: number[];
        /** 키 수 */
        keys?: number;
        /** 길이(초) */
        length?: number;
        /** 이름 */
        name?: string;
        /** 루트 모션 */
        root?: boolean;
        [key: string]: unknown;
      }[];
      /** 애니메이터 노드 */
      id?: number;
      /** IK */
      ik?: boolean;
      /** 관절 수 */
      joints?: number;
      /** 키가 들어갈 곳 */
      key_target?: {
        /** 클립 */
        clip?: number;
        /** 시각(초) */
        time?: number;
        [key: string]: unknown;
      };
      /** 키 */
      keys?: {
        /** 보간 */
        interp?: string;
        /** 속성 */
        prop?: string;
        /** 시각(초) */
        t?: number;
        /** 값 */
        v?: number[];
        [key: string]: unknown;
      }[];
      /** 길이(초) */
      length?: number;
      /** 되풀이 */
      loop?: boolean;
      /** 관절 */
      path?: string;
      /** 지금 포즈 */
      pose?: {
        /** 관절 */
        path?: string;
        /** 위치 */
        position?: number[];
        /** 회전(도) */
        rotation?: number[];
        /** 크기 배율 */
        scale?: number[];
        /** 기본자세와 다름 */
        used?: boolean;
        [key: string]: unknown;
      }[];
      /** 재생 구간(초) */
      range?: number[];
      /** 지금 시각(초) */
      time?: number;
      /** 트랙 */
      tracks?: {
        /** 놓인 클립 */
        items?: {
          /** 클립 */
          clip?: number;
          /** 끝(초) */
          end?: number;
          /** 이름 */
          name?: string;
          /** 시작(초) */
          start?: number;
          [key: string]: unknown;
        }[];
        /** 섞는 방식 */
        mode?: string;
        [key: string]: unknown;
      }[];
      /** 보기 */
      view?: string;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 키 지우기
   *
   * 그 시각 키를 지운다. nodes가 없고 고른 것도 애니메이터 아래가 아니면 그 시각의 모든 관절 키
   *
   * MCP 도구 `anim_key_remove` · 묶음 anim
   */
  "anim.key.remove": {
    args: {
      /** 클립 — 0~ */
      clip?: number;
      /** 애니메이터 노드 (없으면 고른 노드의 애니메이터) — 1~ */
      id?: number;
      /** 관절 노드 */
      nodes?: number[];
      /** 시각 (없으면 재생 헤드) — 0~ */
      time?: number;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 키 찍기
   *
   * 고른 관절(노드)의 지금 값으로 키를 찍는다 (328). 같은 시각 키는 바꾼다. interp로 이 키에서 다음 키까지의 보간을 고른다 (491: ease 완만-급격-완만, linear 일정). value_from keep이면 값은 두고 보간만 바꾼다
   *
   * MCP 도구 `anim_key_set` · 묶음 anim
   */
  "anim.key.set": {
    args: {
      /** 클립 (없으면 재생 헤드 아래) — 0~ */
      clip?: number;
      /** 애니메이터 노드 (없으면 고른 노드의 애니메이터) — 1~ */
      id?: number;
      /** 보간 */
      interp?: "ease" | "linear";
      /** 관절 노드 (없으면 고른 것) */
      nodes?: number[];
      /** 속성 */
      props?: Array<"position" | "rotation" | "scale">;
      /** 시각 (없으면 재생 헤드) — 0~ */
      time?: number;
      /** 값 — 기본 "node" */
      value_from?: "node" | "keep";
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 트랙 합성
   *
   * 트랙 합성 방식 (489): mix는 관절마다 기본자세가 아닌 트랙끼리 평균, override는 이 트랙이 쓰는 관절을 덮음, mute는 뺌. 없는 다음 번호를 주면 트랙을 만들고, remove는 트랙을 지운다
   *
   * MCP 도구 `anim_layer_set` · 묶음 anim
   */
  "anim.layer.set": {
    args: {
      /** 애니메이터 노드 (없으면 고른 노드의 애니메이터) — 1~ */
      id?: number;
      /** 방식 */
      mode?: "mix" | "override" | "mute";
      /** 트랙 지우기 — 기본 false */
      remove?: boolean;
      /** 트랙 — 0~31 */
      track: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 포즈 잡기
   *
   * 포즈를 잡는다 (486): 관절마다 위치·회전·크기를 주거나, ik로 손발 끝을 world 목표로 끌면 부모(팔꿈치·무릎)와 조부모(어깨·엉덩이)를 두 뼈 IK로 돌린다. key가 참(없으면 자동 키 설정)이면 바뀐 값으로 키도 찍는다
   *
   * MCP 도구 `anim_pose_set` · 묶음 anim
   */
  "anim.pose.set": {
    args: {
      /** 애니메이터 노드 (없으면 고른 노드의 애니메이터) — 1~ */
      id?: number;
      /** 두 뼈 IK */
      ik?: {
        /** 손발 끝 노드 — 1~ */
        node: number;
        /** 목표 (월드) — 3개 */
        target: [number, number, number];
      };
      /** 관절 값 */
      items?: {
        /** 1~ */
        node: number;
        /** 3개 */
        position?: [number, number, number];
        /** 3개 */
        rotation?: [number, number, number];
        /** 3개 */
        scale?: [number, number, number];
      }[];
      /** 키도 찍기 */
      key?: boolean;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 기본자세 다시 잡기
   *
   * 지금 포즈를 바인드 포즈(기본자세)로 다시 잡는다. 층 합성에서 '안 쓰는 관절'을 가르는 기준이다
   *
   * MCP 도구 `anim_rest_set` · 묶음 anim
   */
  "anim.rest.set": {
    args: {
      /** 애니메이터 노드 (없으면 고른 노드의 애니메이터) — 1~ */
      id?: number;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 애니메이터 설정
   *
   * 애니메이터 설정: 보기(clip·timeline), 키를 찍는 클립, 자동 키, IK, 되풀이, 재생 범위, 기본자세 허용치, 게임이 시작될 때 재생할 클립(autoplay)
   *
   * MCP 도구 `anim_set` · 묶음 anim
   */
  "anim.set": {
    args: {
      /** 키를 찍는 클립 — 0~ */
      active?: number;
      /** 자동 키 */
      auto_key?: boolean;
      /** 게임이 시작될 때 재생할 클립 이름 (비우면 없음) */
      autoplay?: string;
      /** 애니메이터 노드 (없으면 고른 노드의 애니메이터) — 1~ */
      id?: number;
      /** 손발 끝 끌면 IK */
      ik?: boolean;
      /** 되풀이 */
      loop?: boolean;
      /** 재생 범위(초) — 2개 */
      range?: [number, number];
      /** 기본자세 허용 각(도) — 0~45 */
      tolerance_deg?: number;
      /** 기본자세 허용 거리(m) — 0~1 */
      tolerance_m?: number;
      /** 보기 */
      view?: "clip" | "timeline";
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 애니메이터 만들기
   *
   * 노드를 애니메이터로 만든다: 지금 이 노드와 아래 노드의 변형을 바인드 포즈(기본자세)로 잡고 빈 클립 하나를 둔다
   *
   * MCP 도구 `anim_setup` · 묶음 anim
   */
  "anim.setup": {
    args: {
      /** 애니메이터 노드 (없으면 고른 노드의 애니메이터) — 1~ */
      id?: number;
      /** 첫 클립 길이(초) — ~3600, 기본 2 */
      length?: number;
      /** 첫 클립 이름 — 기본 "동작 1" */
      name?: string;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 시각 옮기기
   *
   * 재생 헤드를 옮기고 그 시각 포즈를 노드에 보여 준다 (327 미리보기). 되돌리기 기록에 남지 않는다
   *
   * MCP 도구 `anim_time_set` · 묶음 anim
   */
  "anim.time.set": {
    args: {
      /** 애니메이터 노드 (없으면 고른 노드의 애니메이터) — 1~ */
      id?: number;
      /** 시각(초) — 0~100000 */
      time: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 배열 다시 만들기
   *
   * 배열을 지금 값으로 다시 만든다 (복제본에 손댄 것은 사라진다)
   *
   * MCP 도구 `array_apply` · 묶음 array
   */
  "array.apply": {
    args: {
      ids?: number[];
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 규칙 굽기
   *
   * 배열이나 오토 레이아웃을 굽는다: 규칙을 떼고 복제본을 보통 노드로 남긴다
   *
   * MCP 도구 `array_bake` · 묶음 array
   */
  "array.bake": {
    args: {
      ids?: number[];
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 배열 만들기
   *
   * 고른 노드(첫 노드가 원본)로 배열을 만든다: 줄(개수·간격), 격자, 둥글게, 곡선 따라, 영역에 흩뿌리기. 규칙으로 남아 값을 고치면 다시 만든다
   *
   * MCP 도구 `array_make` · 묶음 array
   */
  "array.make": {
    args: {
      /** 펼칠 각(도) — -3600~3600 */
      angle?: number;
      /** 영역 (흩뿌리기) — 3개, 단위 length */
      area?: [number, number, number];
      /** 돌리는 축 (둥글게) */
      axis?: "x" | "y" | "z";
      /** 개수 — 1~10000, 기본 3 */
      count?: number;
      /** 개수 x·y·z (격자) — 3개 */
      counts?: [number, number, number];
      /** 곡선 노드 id (경로) — 1~ */
      curve?: number;
      /** 밀도(m²당) — 0~100 */
      density?: number;
      /** 곡선 방향으로 돌리기 */
      follow?: boolean;
      ids?: number[];
      /** 방식 (줄·격자·둥글게·경로·흩뿌리기) — 기본 "linear" */
      mode?: "linear" | "grid" | "radial" | "path" | "scatter";
      /** 이름 — 기본 "배열" */
      name?: string;
      /** 간격 (줄) — 3개, 단위 length */
      offset?: [number, number, number];
      /** 회전 흔들기(도) — 0~180 */
      rotate_jitter?: number;
      /** 크기 흔들기 — 0~0.95 */
      scale_jitter?: number;
      /** 씨앗 — 0~2147483647 */
      seed?: number;
      /** 간격 x·y·z (격자) — 3개, 단위 length */
      spacing?: [number, number, number];
      /** 경로 간격(m) — 0~100000, 단위 length */
      step?: number;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 새 에셋 폴더
   *
   * 에셋 폴더(작업 폴더의 assets 아래)에 새 폴더를 만든다
   *
   * MCP 도구 `asset_folder_create` · 묶음 asset
   */
  "asset.folder.create": {
    args: {
      /** 폴더 (예: 가구/의자) */
      path: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 에셋 목록
   *
   * 에셋 목록: 메시·프리팹·재질, 폴더. query는 이름에 든 글자, kind는 종류, folder는 그 폴더만(아래 폴더 포함). folders에는 거르기와 상관없이 모든 폴더가 온다
   *
   * MCP 도구 `asset_list` · 묶음 asset · 읽기만
   */
  "asset.list": {
    args: {
      /** 폴더 (없으면 모두) */
      folder?: string;
      /** 종류 — 기본 "all" */
      kind?: "all" | "mesh" | "prefab" | "material";
      /** 찾기 — 기본 "" */
      query?: string;
    };
    result: {
      /** 폴더 */
      folders?: string[];
      /** 에셋 */
      items?: {
        /** 바탕색 그림 */
        base_map?: string;
        /** 색 */
        color?: number[];
        /** 폴더 */
        folder?: string;
        /** 에셋 id */
        id?: string;
        /** 종류 */
        kind?: string;
        /** 재질 슬롯 수 */
        materials?: number;
        /** 금속도 */
        metallic?: number;
        /** 이름 */
        name?: string;
        /** 노드 수 */
        nodes?: number;
        /** 파일 */
        path?: string;
        /** 거칠기 */
        roughness?: number;
        /** 크기 */
        size?: number[];
        /** 원본 파일 */
        source?: string;
        /** 삼각형 */
        triangles?: number;
        /** 형식 버전 */
        version?: number;
        /** 정점 */
        vertices?: number;
        [key: string]: unknown;
      }[];
      /** 에셋 폴더 */
      root?: string;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 에셋 옮기기
   *
   * 에셋을 다른 폴더로 옮긴다. 씬은 id로 잇기 때문에 옮겨도 링크가 남는다
   *
   * MCP 도구 `asset_move` · 묶음 asset
   */
  "asset.move": {
    args: {
      /** 폴더 (빈 글이면 맨 위) */
      folder: string;
      /** 에셋 id */
      id: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 에셋 놓기
   *
   * 에셋을 지금 씬에 놓는다 (에셋 브라우저에서 3D 뷰로 끌어 놓기, 두 번 누르기). position이 있으면 바닥 가운데를 거기에
   *
   * MCP 도구 `asset_place` · 묶음 asset
   */
  "asset.place": {
    args: {
      /** 에셋 id */
      id: string;
      /** 부모 id — 0~ */
      parent?: number;
      /** 자리 (월드) — 3개 */
      position?: [number, number, number];
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 에셋 미리보기
   *
   * 재질의 바탕색 그림을 줄인 미리보기(PNG 데이터 주소). 처음 부르면 뒤에서 만들기 시작하고 pending에 넣는다: 조금 뒤 같은 id로 다시 부른다. 그림이 없거나 읽지 못하는 재질은 none에 넣는다 (바탕색은 asset.list의 color)
   *
   * MCP 도구 `asset_preview` · 묶음 asset · 읽기만
   */
  "asset.preview": {
    args: {
      /** 재질 id들 */
      ids: string[];
      /** 한 변 (화소) — 16~256, 기본 128 */
      size?: number;
    };
    result: {
      /** 그림이 없거나 못 읽음 */
      none?: string[];
      /** 만드는 중 */
      pending?: string[];
      /** 만든 그림 */
      ready?: {
        /** 에셋 id */
        id?: string;
        /** PNG 데이터 주소 */
        url?: string;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 에셋 이름 바꾸기
   *
   * 에셋 이름을 바꾼다 (파일 이름도). id는 그대로라 씬의 링크가 남는다
   *
   * MCP 도구 `asset_rename` · 묶음 asset
   */
  "asset.rename": {
    args: {
      /** 에셋 id */
      id: string;
      /** 새 이름 */
      name: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 쓰는 곳 찾기
   *
   * 에셋을 쓰는 곳: 모든 씬의 노드(메시·프리팹 복사본)와, 그 메시를 담은 프리팹
   *
   * MCP 도구 `asset_usages` · 묶음 asset · 읽기만
   */
  "asset.usages": {
    args: {
      /** 에셋 id */
      id: string;
    };
    result: {
      /** 쓰는 노드 */
      nodes?: {
        /** 번호 */
        id?: number;
        /** 종류 */
        kind?: string;
        /** 이름 */
        name?: string;
        /** 씬 */
        scene?: string;
        [key: string]: unknown;
      }[];
      /** 담은 프리팹 */
      prefabs?: {
        /** 프리팹 id */
        id?: string;
        /** 이름 */
        name?: string;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 소켓에서 떼기
   *
   * 소켓에서 떼어 낸다. 기본은 월드 자리를 두고 소켓 노드의 부모 아래로 옮긴다. keep_parent면 자식으로 둔 채 따라가기만 멈춘다
   *
   * MCP 도구 `attach_clear` · 묶음 sockets
   */
  "attach.clear": {
    args: {
      /** 뗄 노드 */
      ids?: number[];
      /** 부모 그대로 두기 — 기본 false */
      keep_parent?: boolean;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 소켓에 붙이기
   *
   * 노드를 다른 노드(target)의 소켓에 붙인다. 붙은 노드는 target의 자식이 되고 소켓 자리(겉면)를 따라간다. position·rotation은 소켓 자리에서 덧붙인 위치(m)·회전(도). ids가 없으면 고른 노드 (target은 뺀다)
   *
   * MCP 도구 `attach_set` · 묶음 sockets
   */
  "attach.set": {
    args: {
      /** 붙일 노드 */
      ids?: number[];
      /** 덧붙인 위치 — 3개, 기본 [0,0,0], 단위 length */
      position?: [number, number, number];
      /** 덧붙인 회전(도) — 3개, 기본 [0,0,0] */
      rotation?: [number, number, number];
      /** 소켓 이름 */
      socket: string;
      /** 소켓 노드 — 1~ */
      target: number;
    };
    result: {
      /** 붙인 노드 */
      ids?: number[];
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 지금 바탕 소리
   *
   * 지금 바탕 소리: 쓰는 값(비·눈·바람·돌풍·천둥·젖음)과 어디서 왔는지(weather = 날씨, manual = 손으로 준 값), 하늘이 열린 몫(0 지붕 밑 .. 1 열린 하늘), 지붕 너머 남는 몫(세 대역), 땅 단단함, 아직 들리지 않은 천둥 수, 들리는 물·불(종류·자리·거리·크기·벽 너머 남는 몫), 설정
   *
   * MCP 도구 `audio_ambience_info` · 묶음 audio · 읽기만
   */
  "audio.ambience.info": {
    args: Record<string, never>;
    result: {
      /** 돌풍 */
      gust?: number;
      /** 땅 단단함 */
      hardness?: number;
      /** 비 */
      rain?: number;
      /** 지붕에 막히는 정도(낮은·가운데·높은 소리) */
      roof?: number[];
      /** 설정 */
      settings?: Record<string, unknown>;
      /** 하늘이 트인 정도 */
      sky?: number;
      /** 눈 */
      snow?: number;
      /** 출처 */
      source?: "weather" | "manual";
      /** 물·불 소리 */
      sources?: Array<{
        /** 거리(m) */
        distance?: number;
        /** 크기 배율 */
        gain?: number;
        /** 노드 */
        id?: number;
        /** 종류 */
        kind?: "waves" | "lake" | "river" | "waterfall" | "fire";
        /** 이름 */
        name?: string;
        /** 벽 너머 남는 몫 */
        occlusion?: number[];
        /** 위치 */
        position?: number[];
        [key: string]: unknown;
      }>;
      /** 1분 천둥 수 */
      thunder?: number;
      /** 오는 천둥 */
      thunder_coming?: number;
      /** 땅 젖음 */
      wet?: number;
      /** 바람 */
      wind?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 비·바람 소리 설정
   *
   * 비·바람·천둥 바탕 소리 설정 (준 칸만). follow_weather가 켜져 있으면(기본) 날씨(자연현상)를 따르고, 날씨가 없거나 끄면 손으로 준 rain(0..1)·snow(0..1)·wind(m/s)·gust(0..1)·thunder(1분 번개 수)·wet(땅 젖음 0..1)를 쓴다. gain은 바탕 소리 크기, water_gain·fire_gain·explosion_gain은 물 판·불 영역·폭발 자리에서 나는 소리 크기(0이면 끔, gain도 곱한다). 날씨를 따르면 천둥은 화면 번개마다 그쪽에서 거리만큼 늦게 난다. 지붕 밑이면 비가 둔해지고, 빗방울 소리는 땅 소리 재질(audio.contact.set ground)을 따른다. 씬에 남고 되돌릴 수 있다
   *
   * MCP 도구 `audio_ambience_set` · 묶음 audio
   */
  "audio.ambience.set": {
    args: {
      /** 폭발 소리 크기 — 0~4, 기본 1 */
      explosion_gain?: number;
      /** 불 소리 크기 — 0~4, 기본 1 */
      fire_gain?: number;
      /** 날씨 따르기 — 기본 true */
      follow_weather?: boolean;
      /** 바탕 소리 크기 — 0~4, 기본 1 */
      gain?: number;
      /** 돌풍 (0..1) — 0~1, 기본 0.3 */
      gust?: number;
      /** 비 (0..1) — 0~1, 기본 0 */
      rain?: number;
      /** 눈 (0..1) — 0~1, 기본 0 */
      snow?: number;
      /** 천둥 (1분 번개 수) — 0~60, 기본 0 */
      thunder?: number;
      /** 물 소리 크기 — 0~4, 기본 1 */
      water_gain?: number;
      /** 땅 젖음 (0..1) — 0~1, 기본 0 */
      wet?: number;
      /** 바람 (m/s) — 0~60, 기본 0 */
      wind?: number;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 소리 파일 확인
   *
   * 소리 파일(.wav)이나 내장 소리(tone:440·noise·hum·chime)를 읽어 본다: 길이·표본율·채널
   *
   * MCP 도구 `audio_clip_check` · 묶음 audio · 읽기만
   */
  "audio.clip.check": {
    args: {
      /** 소리 */
      clip: string;
    };
    result: {
      /** 채널 */
      channels?: number;
      /** 표본율(Hz) */
      rate?: number;
      /** 길이(초) */
      seconds?: number;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 접촉 소리 상태
   *
   * 접촉 소리 상태: 설정, 지금 우는 부딪힘·긁힘·굴림 소리 수, 받은·버린 사건 수, 마지막 사건들(종류, 두 재질, 세기, 속도)
   *
   * MCP 도구 `audio_contact_info` · 묶음 audio · 읽기만
   */
  "audio.contact.info": {
    args: Record<string, never>;
    result: {
      /** 긁힘·굴림 소리 */
      continuous?: number;
      /** 버린 사건 */
      dropped?: number;
      /** 켜기 */
      enabled?: boolean;
      /** 받은 사건 */
      events?: number;
      /** 접촉 소리 크기 */
      gain?: number;
      /** 땅 재질 */
      ground?: string;
      /** 부딪히는 소리 */
      impacts?: number;
      /** 마지막 사건 */
      recent?: {
        /** 첫째 재질 */
        a?: string;
        /** 둘째 재질 */
        b?: string;
        /** 종류 */
        kind?: string;
        /** 빠르기(m/s) */
        speed?: number;
        /** 세기 */
        strength?: number;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 접촉 소리 설정
   *
   * 플레이 중 물리 접촉에서 나는 부딪힘·긁힘·굴림 소리 설정 (준 칸만): 켜기, 크기, 가장 약한 부딪힘(N·s), 소리를 만드는 거리(m), 땅의 소리 재질. 씬에 남고 되돌릴 수 있다
   *
   * MCP 도구 `audio_contact_set` · 묶음 audio
   */
  "audio.contact.set": {
    args: {
      /** 접촉 소리 켜기 — 기본 true */
      enabled?: boolean;
      /** 크기 — 0~4, 기본 1 */
      gain?: number;
      /** 땅 소리 재질 (보통 단단한 면, 콘크리트, 벽돌, 회벽(매끈), 석고보드 벽, 타일, 도자기, 돌, 대리석, 유리, 나무, 합판, 금속(강철), 플라스틱, 고무, 리놀륨 바닥, 카펫, 천(커튼), 흡음재, 풀밭, 흙, 자갈, 눈, 물·얼음) — 기본 "concrete" */
      ground?: "generic" | "concrete" | "brick" | "plaster" | "drywall" | "tile" | "ceramic" | "stone" | "marble" | "glass" | "wood" | "plywood" | "metal" | "plastic" | "rubber" | "linoleum" | "carpet" | "fabric" | "acoustic_panel" | "grass" | "dirt" | "gravel" | "snow" | "water";
      /** 소리를 만드는 거리 (m) — 1~10000, 기본 60 */
      max_distance?: number;
      /** 가장 약한 부딪힘 (N·s) — 0~100, 기본 0.02 */
      min_impulse?: number;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 접촉 소리 들어 보기
   *
   * 두 재질이 부딪히거나(impact) 긁히거나(slide) 구르는(roll) 소리를 바로 들어 본다 (플레이 없이). a·b는 프리셋 이름이나 재질 id. speed는 m/s, strength는 부딪힘 충격량(N·s) 또는 누르는 힘(N), size는 물체 크기(m, 높이를 정한다), seconds는 긁힘·굴림 길이. 기록에 남지 않는다
   *
   * MCP 도구 `audio_contact_test` · 묶음 audio
   */
  "audio.contact.test": {
    args: {
      /** 재질 A (프리셋이나 재질 id) */
      a: string;
      /** 재질 B (프리셋이나 재질 id) */
      b: string;
      /** 종류 (부딪힘·긁힘·굴림) — 기본 "impact" */
      kind?: "impact" | "slide" | "roll";
      /** 긁힘·굴림 길이 (초) — 0.1~10, 기본 1.5 */
      seconds?: number;
      /** A 크기 (m) — 0.01~100, 기본 0.3 */
      size_a?: number;
      /** B 크기 (m) — 0.01~100, 기본 2 */
      size_b?: number;
      /** 속도 (m/s) — 0~50, 기본 2 */
      speed?: number;
      /** 세기 (N·s 또는 N) — 0~10000, 기본 1 */
      strength?: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 지금 공간
   *
   * 듣는 자리의 공간: 방 크기(m), 막힌 정도(0 열린 들판 .. 1 닫힌 방), 잔향 시간 RT60(초, 낮음 <300 Hz·가운데·높음 >3 kHz), 잔향 크기, 초기 반사(반사점과 세 대역 크기), 모은 벽 상자 수, 소리마다 벽 너머 남는 몫(세 대역)·도플러 배율, 설정
   *
   * MCP 도구 `audio_env_info` · 묶음 audio · 읽기만
   */
  "audio.env.info": {
    args: Record<string, never>;
    result: {
      /** 소리를 막는 상자 */
      boxes?: number;
      /** 막힌 정도 */
      enclosure?: number;
      /** 초기 반사 */
      reflections?: unknown[];
      /** 방 크기 */
      room?: number;
      /** 잔향 시간(낮은·가운데·높은 소리, 초) */
      rt60?: number[];
      /** 설정 */
      settings?: Record<string, unknown>;
      /** 들리는 소리 */
      voices?: unknown[];
      /** 잔향 크기 */
      wet?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 공간 음향 설정
   *
   * 공간 음향 설정 (준 칸만): 잔향, 초기 반사, 벽 너머 막힘(투과 손실), 도플러, 머리 전달(HRTF, 끄면 좌우 크기만), 잔향 크기, 소리 빠르기(m/s). 씬에 남고 되돌릴 수 있다
   *
   * MCP 도구 `audio_env_set` · 묶음 audio
   */
  "audio.env.set": {
    args: {
      /** 도플러 — 기본 true */
      doppler?: boolean;
      /** 머리 전달 (HRTF) — 기본 true */
      hrtf?: boolean;
      /** 벽 너머 막힘 — 기본 true */
      occlusion?: boolean;
      /** 초기 반사 — 기본 true */
      reflections?: boolean;
      /** 잔향 — 기본 true */
      reverb?: boolean;
      /** 잔향 크기 — 0~4, 기본 1 */
      reverb_gain?: number;
      /** 소리 빠르기 (m/s) — 50~2000, 기본 343 */
      speed_of_sound?: number;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 소리 설정 원본 읽기
   *
   * 지금 씬의 소리 설정 원본 (되돌리기용 날것). 없으면 audio는 null
   *
   * MCP 도구 `audio_get` · 묶음 audio · 읽기만
   */
  "audio.get": {
    args: Record<string, never>;
    result: {
      /** 소리 설정 원본 */
      audio?: unknown;
      /** 씬 */
      scene?: string;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 소리 상태
   *
   * 소리 상태: 장치가 열렸는지, 전체 크기, 듣는 자리, 소리 노드마다 값과 재생 중인지·지금 들리는 크기·좌우(-1 왼쪽, 1 오른쪽)·거리
   *
   * MCP 도구 `audio_info` · 묶음 audio · 읽기만
   */
  "audio.info": {
    args: Record<string, never>;
    result: {
      /** 소리 장치 열림 */
      device?: boolean;
      /** 듣는 자리 */
      listener?: number[];
      /** 전체 크기 */
      master?: number;
      /** 표본율(Hz) */
      rate?: number;
      /** 소리 노드 */
      sources?: {
        /** 플레이하면 재생 */
        autoplay?: boolean;
        /** 소리 파일 */
        clip?: string;
        /** 거리(m) */
        distance?: number;
        /** 켜기 */
        enabled?: boolean;
        /** 지금 들리는 크기 */
        gain?: number;
        /** 번호 */
        id?: number;
        /** 길이(초) */
        length?: number;
        /** 되풀이 */
        loop?: boolean;
        /** 안 들리는 거리(m) */
        max_distance?: number;
        /** 다 들리는 거리(m) */
        min_distance?: number;
        /** 이름 */
        name?: string;
        /** 좌우(-1 왼쪽 1 오른쪽) */
        pan?: number;
        /** 재생 중 */
        playing?: boolean;
        /** 재생 시각(초) */
        time?: number;
        /** 크기 */
        volume?: number;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 노드의 소리 재질
   *
   * 노드가 실제로 쓰는 소리 재질과 어디서 왔는지 (from: body = 몸체의 sound_material, material = 재질의 소리 값, guess = 재질 이름·PBR로 짐작, default = 재질 없음). id가 없으면 고른 노드
   *
   * MCP 도구 `audio_material_of` · 묶음 audio · 읽기만
   */
  "audio.material.of": {
    args: {
      /** 노드 (없으면 고른 것) — 1~ */
      id?: number;
    };
    result: {
      /** 값의 출처 */
      from?: "body" | "material" | "guess" | "default";
      /** 노드 */
      id?: number;
      /** 재질 */
      material?: string;
      /** 값 */
      values?: Record<string, unknown>;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 소리 재질 프리셋
   *
   * 소리 재질 프리셋 목록: 이름, 한국어 이름, 값(흡음·산란·투과 손실 옥타브 7칸 125 Hz~8 kHz, 밀도·영률·감쇠·단단함·거칠기)과 값의 출처
   *
   * MCP 도구 `audio_material_presets` · 묶음 audio · 읽기만
   */
  "audio.material.presets": {
    args: Record<string, never>;
    result: {
      /** 주파수 띠(Hz) */
      bands_hz?: number[];
      /** 미리 설정 */
      presets?: {
        /** 프리셋 */
        name?: string;
        /** 출처 */
        source?: string;
        /** 제목 */
        title?: string;
        /** 값 */
        values?: Record<string, unknown>;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 재질 소리 값 바꾸기
   *
   * 재질의 소리 값을 바꾼다 (준 칸만, reset이면 먼저 프리셋으로). material.set {acoustic}과 같은 일을 칸 하나씩 고르기 쉽게 한 것. 그 재질을 쓰는 모든 물체의 부딪힘·반사·투과가 바로 바뀐다. 되돌릴 수 있다
   *
   * MCP 도구 `audio_material_set` · 묶음 audio
   */
  "audio.material.set": {
    args: {
      /** 흡음 (125 Hz~8 kHz 옥타브 7칸) — 7개 */
      absorption?: number[];
      /** 질량 감쇠 (1/s) — 0~10000 */
      damping_alpha?: number;
      /** 강성 감쇠 (s) — 0~0.001 */
      damping_beta?: number;
      /** 밀도 (kg/m³) — 1~30000 */
      density?: number;
      /** 부딪힘 단단함 — 0~1 */
      hardness?: number;
      /** 부딪힘 녹음 (.wav, 여럿이면 번갈아) */
      impact_clips?: string[];
      /** 재질 */
      material: string;
      /** 푸아송 비 — 0~0.5 */
      poisson?: number;
      /** 소리 프리셋 */
      preset?: "generic" | "concrete" | "brick" | "plaster" | "drywall" | "tile" | "ceramic" | "stone" | "marble" | "glass" | "wood" | "plywood" | "metal" | "plastic" | "rubber" | "linoleum" | "carpet" | "fabric" | "acoustic_panel" | "grass" | "dirt" | "gravel" | "snow" | "water";
      /** 바꾼 값 모두 지우고 프리셋으로 */
      reset?: boolean;
      /** 굴림 녹음 (되풀이) */
      roll_clip?: string;
      /** 긁힘 거칠기 — 0~1 */
      roughness?: number;
      /** 산란 — 0~1 */
      scattering?: number;
      /** 긁힘 녹음 (되풀이) */
      scrape_clip?: string;
      /** 두께 (m, 투과 계산) — 0.0001~10 */
      thickness?: number;
      /** 투과 손실 dB (옥타브 7칸) — 7개 */
      transmission_db?: number[];
      /** 단단함 (영률, Pa) — 1000~1000000000000 */
      young?: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 소리 재생
   *
   * 소리 노드를 처음부터 재생한다 (344). ids가 없으면 고른 노드(아래 포함)의 소리, all이면 씬의 켜진 소리 모두. 듣는 자리는 3D 뷰 카메라. 기록에 남지 않는다
   *
   * MCP 도구 `audio_play` · 묶음 audio
   */
  "audio.play": {
    args: {
      /** 모두 — 기본 false */
      all?: boolean;
      /** 소리 노드 */
      ids?: number[];
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 소리 설정 원본 쓰기
   *
   * 씬의 소리 설정 원본을 통째로 쓴다 (되돌리기용 날것, 기록 안 함). audio가 null이면 기본값으로
   *
   * MCP 도구 `audio_put` · 묶음 audio
   */
  "audio.put": {
    args: {
      audio: unknown;
      scene: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 소리 전체 크기
   *
   * 소리 전체 크기 (모든 소리에 곱한다). 기록에 남지 않는다
   *
   * MCP 도구 `audio_set` · 묶음 audio
   */
  "audio.set": {
    args: {
      /** 전체 크기 — 0~4 */
      master: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 소리 멈춤
   *
   * 소리를 멈춘다 (344). ids가 없고 고른 노드에도 소리가 없으면 모두
   *
   * MCP 도구 `audio_stop` · 묶음 audio
   */
  "audio.stop": {
    args: {
      /** 모두 — 기본 false */
      all?: boolean;
      /** 소리 노드 */
      ids?: number[];
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 블록을 필지로
   *
   * 점을 둘러싼 도로들의 앞면을 폭만큼 나눠 필지를 만든다. 필지에는 점이 든 구역을 붙인다
   *
   * MCP 도구 `city_block_parcels` · 묶음 city
   */
  "city.block.parcels": {
    args: {
      /** 블록 안의 점 — 2개 */
      at: [number, number];
      /** 교차로에서 띄울 거리(m) — 0~60, 기본 10 */
      corner?: number;
      /** 필지 깊이(m) — 6~200, 기본 25 */
      depth?: number;
      /** 필지 폭(m) — 6~200, 기본 20 */
      width?: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 건물 정보
   *
   * 건물 하나의 자리·크기·스타일·층수 (자동으로 생긴 것 포함)
   *
   * MCP 도구 `city_building_info` · 묶음 city · 읽기만
   */
  "city.building.info": {
    args: {
      /** 건물 */
      id: string;
    };
    result: {
      /** 세로(m) */
      d?: number;
      /** 층수 */
      floors?: number;
      /** 자동으로 생김 */
      generated?: boolean;
      /** 높이(m) */
      height?: number;
      /** 건물 */
      id: string;
      /** 방향(도) */
      rot?: number;
      /** 스타일 */
      style: string;
      /** 가로(m) */
      w?: number;
      /** X(m) */
      x?: number;
      /** Z(m) */
      z?: number;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 건물 옮기기
   *
   * 건물을 옮긴다. 자동으로 생긴 건물은 손으로 고친 것으로 남아 다시 생성해도 그 자리를 지킨다
   *
   * MCP 도구 `city_building_move` · 묶음 city
   */
  "city.building.move": {
    args: {
      /** 건물 */
      id: string;
      /** 방향(도) — -360~360 */
      rot?: number;
      /** -20000~20000 */
      x: number;
      /** -20000~20000 */
      z: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 건물 고르기
   *
   * 점에 있는 건물 (자동으로 생긴 것 포함)
   *
   * MCP 도구 `city_building_pick` · 묶음 city · 읽기만
   */
  "city.building.pick": {
    args: {
      /** 점 — 2개 */
      at: [number, number];
    };
    result: {
      /** 건물 */
      building?: {
        /** 세로(m) */
        d?: number;
        /** 자동으로 생김 */
        generated?: boolean;
        /** 높이(m) */
        height?: number;
        /** 건물 id */
        id?: string;
        /** 회전 */
        rot?: number;
        /** 가로(m) */
        w?: number;
        /** X(m) */
        x?: number;
        /** Z(m) */
        z?: number;
        [key: string]: unknown;
      };
      /** 찾음 */
      found?: boolean;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 건물 지우기
   *
   * 건물을 지운다. 자동으로 생긴 건물은 그 자리를 건축 금지로 남겨 다시 생성해도 비워 둔다
   *
   * MCP 도구 `city_building_remove` · 묶음 city
   */
  "city.building.remove": {
    args: {
      /** 건물 */
      id: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 건물 스타일
   *
   * 건물 스타일을 바꾼다. 자동으로 생긴 건물은 다시 생성해도 지킨다
   *
   * MCP 도구 `city_building_style` · 묶음 city
   */
  "city.building.style": {
    args: {
      /** 건물 */
      id: string;
      /** 스타일 (주택, 가게, 아파트, 사무실, 고층, 공공, 헛간, 산장, 랜드마크) */
      style: "house" | "shop" | "apartment" | "office" | "highrise" | "civic" | "barn" | "lodge" | "landmark";
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 손으로 고친 것
   *
   * 손으로 고친 것(건물 옮김·스타일·지움, 건축 금지) 목록과 다시 생성한 뒤에도 지켜졌는지
   *
   * MCP 도구 `city_edits_list` · 묶음 city · 읽기만
   */
  "city.edits.list": {
    args: Record<string, never>;
    result: {
      /** 손으로 고친 것 */
      items?: {
        /** 자리 */
        at?: number[];
        /** 지켜짐 */
        held?: boolean;
        /** 편집 id */
        id?: string;
        /** 종류 */
        kind?: string;
        /** 까닭 */
        reason?: string;
        /** 고친 것 */
        target?: string;
        [key: string]: unknown;
      }[];
      /** 지켜진 것 */
      kept?: number;
      /** 못 지킨 것 */
      lost?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 손으로 고친 것 되돌리기
   *
   * 손으로 고친 것 하나를 빼서 생성 규칙대로 돌린다
   *
   * MCP 도구 `city_edits_revert` · 묶음 city
   */
  "city.edits.revert": {
    args: {
      /** 고친 것 id */
      id: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 도시 원본 읽기
   *
   * 지금 씬의 도시 원본 (되돌리기용 날것). 없으면 city는 null
   *
   * MCP 도구 `city_get` · 묶음 city · 읽기만
   */
  "city.get": {
    args: Record<string, never>;
    result: {
      /** 도시 원본 */
      city?: unknown;
      /** 씬 */
      scene?: string;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 지도 가져오기
   *
   * OpenStreetMap(.osm), GeoJSON, Shapefile(.shp+.dbf)에서 실제 도로·건물·땅 쓰임을 가져온다. new는 가져온 곳 크기의 평평한 땅에 새 도시로, add는 지금 도시에 더한다(좌표는 지금 원점 기준)
   *
   * MCP 도구 `city_import` · 묶음 city
   */
  "city.import": {
    args: {
      /** 건물 — 기본 true */
      buildings?: boolean;
      /** 새 도시로 / 지금 도시에 더하기 — 기본 "new" */
      mode?: "new" | "add";
      /** 파일 (.osm .geojson .json .shp) */
      path: string;
      /** 도로 — 기본 true */
      roads?: boolean;
      /** 땅 쓰임(구역) — 기본 true */
      zones?: boolean;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 도시 요약
   *
   * 도시 요약: 도로·구역·건물·소품·교차로 수, 마지막에 바뀐 칸 수, 생성 시간(ms)
   *
   * MCP 도구 `city_info` · 묶음 city · 읽기만
   */
  "city.info": {
    args: Record<string, never>;
    result: {
      /** 건물 */
      buildings?: number;
      /** 도시 칸 */
      cells?: number;
      /** 마지막에 바뀐 칸 */
      changed_cells?: number;
      /** 손으로 고친 것 */
      edits?: number;
      /** 교차로 */
      junctions?: number;
      /** 생성 시간(ms) */
      ms?: number;
      /** 생성됨 */
      ok?: boolean;
      /** 이 씬의 도시 */
      own?: boolean;
      /** 필지 */
      parcels?: number;
      /** 소품 */
      props?: number;
      /** 거른 것 */
      rejected?: number;
      /** 고친 횟수 */
      revision?: number;
      /** 도로 */
      roads?: number;
      /** 경고 */
      warnings?: number;
      /** 구역 */
      zones?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 새 도시
   *
   * 도시를 새로 시작한다: 예시 도시(sample) 또는 평평한 빈 땅(empty)
   *
   * MCP 도구 `city_new` · 묶음 city
   */
  "city.new": {
    args: {
      /** 시작 — 기본 "empty" */
      from?: "sample" | "empty";
      /** 빈 땅 한 변(m) — 100~4000, 기본 400 */
      size?: number;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 도로 따라 소품
   *
   * 가로등·나무·표지판 등을 도로 등급을 따라 간격 맞춰 늘어놓는다. 같은 종류·등급 규칙이 있으면 바꾼다
   *
   * MCP 도구 `city_props_along` · 묶음 city
   */
  "city.props.along": {
    args: {
      /** 종류 */
      kind: "lamp" | "tree" | "sign" | "bench" | "bin" | "bollard";
      /** 가장자리에서(m) — 0~50, 기본 0.6 */
      offset?: number;
      /** 도로 등급 */
      roadClass: "expressway" | "arterial1" | "arterial2" | "collector" | "local";
      /** 쪽 — 기본 "both" */
      side?: "both" | "left" | "right" | "stagger" | "median";
      /** 간격(m) — 2~200, 기본 25 */
      spacing?: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 소품 규칙 지우기
   *
   * 도로 따라 소품 규칙을 지운다
   *
   * MCP 도구 `city_props_remove` · 묶음 city
   */
  "city.props.remove": {
    args: {
      /** 규칙 id */
      rule: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 도시 원본 쓰기
   *
   * 씬의 도시 원본을 통째로 쓴다 (되돌리기용 날것, 기록 안 함). city가 null이면 지운다
   *
   * MCP 도구 `city_put` · 묶음 city
   */
  "city.put": {
    args: {
      city: unknown;
      scene: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 도시 지우기
   *
   * 씬의 도시를 통째로 지운다: 땅·도로·구역·건물·소품 모두 (되돌리기 가능). 노드는 그대로 남는다
   *
   * MCP 도구 `city_remove` · 묶음 city
   */
  "city.remove": {
    args: Record<string, never>;
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 도로 그리기
   *
   * 점을 찍어 도로를 그린다. 단면(2차선·4차선·일방통행·골목 등)에 따라 차선과 인도가 저절로 생기고, 다른 도로와 만나면 교차로가 저절로 생긴다
   *
   * MCP 도구 `city_road_add` · 묶음 city
   */
  "city.road.add": {
    args: {
      /** 곡선 — 기본 "catmull" */
      curve?: "line" | "catmull";
      /** 단면 (2차선, 4차선, 일방통행, 골목, 고속도로, 간선 1, 간선 2, 집산, 국지) — 기본 "2lane" */
      profile?: "2lane" | "4lane" | "oneway" | "alley" | "expressway" | "arterial1" | "arterial2" | "collector" | "local";
      /** 점 */
      pts: [number, number][];
      /** 끝점을 가까운 도로에 붙이기 — 기본 true */
      snap?: boolean;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 도로 정보
   *
   * 도로 하나의 단면 이름, 길이, 차로 수와 차로·중앙 분리대·주차·보도·가로수 띠·갓길 폭(단면 기본값과 손으로 바꾼 값을 합친 것)
   *
   * MCP 도구 `city_road_info` · 묶음 city · 읽기만
   */
  "city.road.info": {
    args: {
      /** 도로 */
      road: string;
    };
    result: {
      /** 차로 폭(m) — 2~6 */
      lane_width?: number;
      /** 차로 수 (한쪽 방향, 일방통행이면 모두) — 1~8 */
      lanes: number;
      /** 길이(m) */
      length?: number;
      /** 중앙 분리대 폭(m) — 0~20 */
      median?: number;
      /** 일방통행 */
      one_way?: boolean;
      /** 왼쪽 주차 폭(m) — 0~6 */
      parking_left?: number;
      /** 오른쪽 주차 폭(m) — 0~6 */
      parking_right?: number;
      /** 가로수 띠 폭(m) — 0~6 */
      planting?: number;
      /** 점 수 */
      points?: number;
      /** 단면 */
      profile: string;
      /** 도로 */
      road: string;
      /** 갓길 폭(m) — 0~6 */
      shoulder?: number;
      /** 보도 폭(m) — 0~15 */
      sidewalk?: number;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 도로 점 고치기
   *
   * 도로 점을 옮기거나(move) 그 앞에 끼우거나(insert) 뺀다(remove)
   *
   * MCP 도구 `city_road_point` · 묶음 city
   */
  "city.road.point": {
    args: {
      /** 자리 — 2개 */
      at?: [number, number];
      /** 몇 번째 점 — 0~ */
      index: number;
      /** 할 일 — 기본 "move" */
      op?: "move" | "insert" | "remove";
      /** 도로 */
      road: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 도로 단면
   *
   * 도로 단면을 바꾼다: 2차선, 4차선, 일방통행, 골목 또는 등급 이름
   *
   * MCP 도구 `city_road_profile` · 묶음 city
   */
  "city.road.profile": {
    args: {
      /** 단면 (2차선, 4차선, 일방통행, 골목, 고속도로, 간선 1, 간선 2, 집산, 국지) */
      profile: "2lane" | "4lane" | "oneway" | "alley" | "expressway" | "arterial1" | "arterial2" | "collector" | "local";
      /** 도로 */
      road: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 도로 지우기
   *
   * 도로와 그 도로에 붙은 필지·경사로를 지운다
   *
   * MCP 도구 `city_road_remove` · 묶음 city
   */
  "city.road.remove": {
    args: {
      /** 도로 */
      road: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 도로 차선
   *
   * 도로의 차로 수와 폭들을 바꾼다 (준 칸만). 나머지는 단면(city.road.profile) 값 그대로고, 단면을 다시 고르면 모두 그 단면 값으로 돌아간다
   *
   * MCP 도구 `city_road_set` · 묶음 city
   */
  "city.road.set": {
    args: {
      /** 차로 폭(m) — 2~6 */
      lane_width?: number;
      /** 차로 수 (한쪽 방향, 일방통행이면 모두) — 1~8 */
      lanes?: number;
      /** 중앙 분리대 폭(m) — 0~20 */
      median?: number;
      /** 일방통행 */
      one_way?: boolean;
      /** 왼쪽 주차 폭(m) — 0~6 */
      parking_left?: number;
      /** 오른쪽 주차 폭(m) — 0~6 */
      parking_right?: number;
      /** 가로수 띠 폭(m) — 0~6 */
      planting?: number;
      /** 도로 */
      road: string;
      /** 갓길 폭(m) — 0~6 */
      shoulder?: number;
      /** 보도 폭(m) — 0~15 */
      sidewalk?: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 도시 고르기
   *
   * 도시를 통째로 고르거나(on이 참) 푼다. 고르면 노드 고르기는 풀리고, 인자 없는 scene.delete(Delete 키)가 도시를 지운다
   *
   * MCP 도구 `city_select` · 묶음 city
   */
  "city.select": {
    args: {
      /** 고르기 — 기본 true */
      on?: boolean;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 도로에 붙이기
   *
   * 도로 가장자리(edge)·차선 가운데(lane)·인도 위(walk)·가운데 선(center)·가장 가까운 곳(any)에 붙일 자리
   *
   * MCP 도구 `city_snap` · 묶음 city · 읽기만
   */
  "city.snap": {
    args: {
      /** 점 — 2개 */
      at: [number, number];
      /** 어디에 — 기본 "any" */
      mode?: "any" | "edge" | "lane" | "walk" | "center";
      /** 찾을 거리(m) — 0.5~100, 기본 12 */
      radius?: number;
    };
    result: {
      /** 붙은 곳 */
      kind?: string;
      /** 가운데 선에서 거리(m) */
      offset?: number;
      /** 찾음 */
      ok?: boolean;
      /** 도로 */
      road?: string;
      /** 도로를 따라 잰 거리(m) */
      s?: number;
      /** X(m) */
      x?: number;
      /** 높이(m) */
      y?: number;
      /** Z(m) */
      z?: number;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 도시 검사
   *
   * 도시 원본 검증 오류, 생성이 거른 것, 경고를 자리(at)와 함께. level로 거를 수 있다
   *
   * MCP 도구 `city_validate` · 묶음 city · 읽기만
   */
  "city.validate": {
    args: {
      /** 종류 — 기본 "all" */
      level?: "all" | "error" | "reject" | "warning";
      /** 최대 몇 개 — 1~2000, 기본 500 */
      limit?: number;
    };
    result: {
      /** 오류 */
      errors?: number;
      /** 목록 */
      items?: {
        /** 자리 */
        at?: number[];
        /** 분류 */
        code?: string;
        /** 수준 */
        level?: string;
        /** 내용 */
        msg?: string;
        /** 어디 */
        where?: string;
        [key: string]: unknown;
      }[];
      /** 거른 것 */
      rejects?: number;
      /** 경고 */
      warnings?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 구역 칠하기
   *
   * 붓으로 구역 쓰임(주거·상업·공원 등)을 칠한다. 붓이 지난 구역은 쓰임이 바뀌어 건물 성격이 달라지고, 구역이 없는 곳이면 붓 자국을 감싸는 새 구역을 만든다
   *
   * MCP 도구 `city_zone_paint` · 묶음 city
   */
  "city.zone.paint": {
    args: {
      /** 붓 지나간 점 */
      pts: [number, number][];
      /** 붓 반지름(m) — 1~200, 기본 12 */
      radius?: number;
      /** 쓰임 */
      use: "residential" | "commercial" | "office" | "industrial" | "civic" | "park" | "nature" | "farm" | "water";
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 구역 지우기
   *
   * 구역을 지운다 (그 구역을 쓰던 필지는 구역을 비운다)
   *
   * MCP 도구 `city_zone_remove` · 묶음 city
   */
  "city.zone.remove": {
    args: {
      /** 구역 */
      zone: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 구역 규칙
   *
   * 구역 규칙을 바꾼다: 높이(층수 범위)·쓰임·건물 스타일·밀도. 필지의 건물이 이 규칙으로 다시 채워진다
   *
   * MCP 도구 `city_zone_rules` · 묶음 city
   */
  "city.zone.rules": {
    args: {
      /** 스타일 지우기 — 기본 false */
      clear_style?: boolean;
      /** 밀도 — 0~1 */
      density?: number;
      /** 층수 [최소, 최대] (빈 배열이면 지움) */
      floors?: number[];
      /** 건물 스타일 (비우면 쓰임대로) */
      style?: "house" | "shop" | "apartment" | "office" | "highrise" | "civic" | "barn" | "lodge" | "landmark";
      /** 쓰임 */
      use?: "residential" | "commercial" | "office" | "industrial" | "civic" | "park" | "nature" | "farm" | "water";
      /** 구역 */
      zone: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 컴포넌트 붙이기
   *
   * 노드에 컴포넌트를 기본값으로 붙인다
   *
   * MCP 도구 `component_add` · 묶음 component
   */
  "component.add": {
    args: {
      component: string;
      ids?: number[];
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 컴포넌트 찾기
   *
   * 붙일 수 있는 컴포넌트 목록. query로 이름을 찾는다
   *
   * MCP 도구 `component_list` · 묶음 component · 읽기만
   */
  "component.list": {
    args: {
      /** 찾을 말 */
      query?: string;
    };
    result: {
      /** 컴포넌트 */
      components?: {
        /** 설명 */
        description?: string;
        /** 이름 */
        name?: string;
        /** 플러그인 */
        plugin?: string;
        /** 입력 칸 정의 */
        schema?: unknown;
        /** 제목 */
        title?: string;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 컴포넌트 등록
   *
   * 새 컴포넌트 종류를 등록한다 (플러그인·스크립트용). schema는 type: object
   *
   * MCP 도구 `component_register` · 묶음 component
   */
  "component.register": {
    args: {
      description?: string;
      name: string;
      plugin?: string;
      schema: Record<string, unknown>;
      title?: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 컴포넌트 떼기
   *
   * 노드에서 컴포넌트를 뗀다
   *
   * MCP 도구 `component_remove` · 묶음 component
   */
  "component.remove": {
    args: {
      component: string;
      ids?: number[];
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 오른쪽 클릭 메뉴
   *
   * 오른쪽 클릭 메뉴: 그 자리(고른 노드, 고른 도시 또는 빈 곳)에서 쓸 수 있는 명령. 고른 노드에 맞지 않는 명령(광원이 아닌데 광원 단위 등)은 뺀다
   *
   * MCP 도구 `context_commands` · 묶음 ui · 읽기만
   */
  "context.commands": {
    args: {
      ids?: number[];
    };
    result: {
      /** 명령 */
      commands?: {
        /** 단축키 */
        keys?: string[];
        /** 명령 */
        name?: string;
        /** 입력이 필요함 */
        needs_args?: boolean;
        /** 제목 */
        title?: string;
        [key: string]: unknown;
      }[];
      /** 누른 곳 */
      on?: string;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 3D 커서
   *
   * 3D 커서 자리
   *
   * MCP 도구 `cursor_get` · 묶음 cursor · 읽기만
   */
  "cursor.get": {
    args: Record<string, never>;
    result: {
      /** 3D 커서 자리 */
      position?: number[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 3D 커서 옮기기
   *
   * 3D 커서를 옮긴다 (피벗 옮기기·거리 재기의 기준점)
   *
   * MCP 도구 `cursor_set` · 묶음 cursor
   */
  "cursor.set": {
    args: {
      /** 3개 */
      position: [number, number, number];
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 곡선 정보
   *
   * 곡선 노드의 조절점(월드 좌표)과 길이
   *
   * MCP 도구 `curve_info` · 묶음 curve · 읽기만
   */
  "curve.info": {
    args: {
      /** 곡선 노드 id — 1~ */
      id: number;
    };
    result: {
      /** 닫힌 곡선 */
      closed?: boolean;
      /** 번호 */
      id: number;
      /** 길이(m) */
      length: number;
      /** 점 (월드 좌표) */
      points: number[][];
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 곡선 점
   *
   * 곡선 노드의 점 하나를 옮기거나(move) 그 번호 앞에 끼우거나(insert, 점 수와 같은 번호면 맨 뒤) 뺀다(remove). at은 월드 좌표 [x, y, z]. 곡선 강의 물길과 곡선을 따라 놓은 배열이 함께 바뀐다
   *
   * MCP 도구 `curve_point` · 묶음 curve
   */
  "curve.point": {
    args: {
      /** 자리 (월드 좌표) — 3개, 단위 length */
      at?: [number, number, number];
      /** 곡선 노드 id — 1~ */
      id: number;
      /** 점 번호 — 0~ */
      index: number;
      /** 하는 일 (옮기기, 끼우기, 빼기) — 기본 "move" */
      op?: "move" | "insert" | "remove";
    };
    result: {
      /** 개수 */
      count?: number;
      /** 번호 */
      id?: number;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 데칼 놓기
   *
   * 낙서·얼룩·도로 표시(데칼)를 표면에 놓는다. origin·direction 광선이 처음 맞은 메시나 땅, 또는 position·normal 자리. 데칼의 위(+y)를 면의 법선에, 그림 위쪽을 광선이 가는 쪽에 맞춘다
   *
   * MCP 도구 `decal_place` · 묶음 material
   */
  "decal.place": {
    args: {
      /** 색 — 3개 */
      color?: [number, number, number];
      /** 광선 방향 — 3개 */
      direction?: [number, number, number];
      /** 재질 — 기본 "" */
      material?: string;
      /** 이름 */
      name?: string;
      /** 면 법선 — 3개 */
      normal?: [number, number, number];
      /** 불투명도 — 0~1 */
      opacity?: number;
      /** 광선 시작 — 3개 */
      origin?: [number, number, number];
      /** 자리 — 3개, 단위 length */
      position?: [number, number, number];
      /** 만든 뒤 고르기 — 기본 true */
      select?: boolean;
      /** 가로·세로(m) — 2개 */
      size?: [number, number];
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 묶어 실행
   *
   * 여러 명령을 차례로 부르고 기록 하나로 남긴다 (AI 요청 한 번을 한 번에 되돌릴 수 있게). 하나라도 실패하면 모두 되돌린다
   *
   * MCP 도구 `edit_batch` · 묶음 edit
   */
  "edit.batch": {
    args: {
      calls: {
        args?: Record<string, unknown>;
        command: string;
      }[];
      label?: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 묶음 시작
   *
   * 끝날 때까지 한 명령들을 기록 하나로 묶는다 (끌기 한 번처럼)
   *
   * MCP 도구 `edit_group_begin` · 묶음 edit
   */
  "edit.group.begin": {
    args: {
      label: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 묶음 끝
   *
   * 묶음을 닫는다
   *
   * MCP 도구 `edit_group_end` · 묶음 edit
   */
  "edit.group.end": {
    args: Record<string, never>;
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 기록 보기
   *
   * 실행 취소 기록 목록. position 앞까지가 적용된 기록. origin이 mcp면 AI가 한 것
   *
   * MCP 도구 `edit_history` · 묶음 edit · 읽기만
   */
  "edit.history": {
    args: {
      /** 1~500, 기본 100 */
      limit?: number;
    };
    result: {
      /** 기록 */
      entries?: {
        /** 적용됨 */
        applied?: boolean;
        /** 명령 */
        command?: string;
        /** 차례 */
        index?: number;
        /** 한 일 */
        label?: string;
        /** 바뀐 노드 */
        nodes?: number[];
        /** 누가 */
        origin?: string;
        /** 몇 초 전 */
        seconds_ago?: number;
        [key: string]: unknown;
      }[];
      /** 적용된 기록 수 */
      position?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 기록 시점으로
   *
   * 기록의 그 시점으로 간다: index번 기록까지 적용된 상태 (-1이면 맨 처음)
   *
   * MCP 도구 `edit_jump` · 묶음 edit
   */
  "edit.jump": {
    args: {
      /** -1~ */
      index: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 다시 실행
   *
   * 되돌린 기록 하나를 다시 한다
   *
   * MCP 도구 `edit_redo` · 묶음 edit
   */
  "edit.redo": {
    args: Record<string, never>;
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 실행 취소
   *
   * 마지막 기록 하나를 되돌린다. 에디터와 MCP가 같은 기록을 쓴다
   *
   * MCP 도구 `edit_undo` · 묶음 edit
   */
  "edit.undo": {
    args: Record<string, never>;
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 환경 설정 원본 읽기
   *
   * 지금 씬의 환경 설정 원본 (되돌리기용 날것). 없으면 environment는 null
   *
   * MCP 도구 `environment_get` · 묶음 environment · 읽기만
   */
  "environment.get": {
    args: Record<string, never>;
    result: {
      /** 환경 설정 원본 */
      environment?: unknown;
      /** 씬 */
      scene?: string;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 환경 설정 원본 쓰기
   *
   * 씬의 환경 설정 원본을 통째로 쓴다 (되돌리기용 날것, 기록 안 함). environment가 null이면 기본값으로
   *
   * MCP 도구 `environment_put` · 묶음 environment
   */
  "environment.put": {
    args: {
      environment: unknown;
      scene: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 지금 자동 저장
   *
   * 지금 모든 씬을 복구 파일에 써 둔다 (자동 저장과 같은 것)
   *
   * MCP 도구 `file_autosave` · 묶음 file
   */
  "file.autosave": {
    args: Record<string, never>;
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 내보내기
   *
   * 고른 노드(아래 포함)·셀·씬 전체를 모델 파일로 내보낸다. 형식은 확장자(.gltf .glb .fbx .obj .usd .usda .usdz .stl .ply .dae .3ds)로 정한다. glTF·GLB에는 입힌 재질의 색·바탕색 그림·비침(오려 내기·반투명)도 싣는다
   *
   * MCP 도구 `file_export` · 묶음 file
   */
  "file.export": {
    args: {
      /** 셀 (예: 0_-1) */
      cell?: string;
      /** 노드 id (없으면 고른 것) */
      ids?: number[];
      /** 숨긴 노드도 — 기본 false */
      include_hidden?: boolean;
      /** 파일 경로 (.gltf .glb .fbx .obj .usda .usdz .stl .ply .dae .3ds) */
      path: string;
      /** 단위 — 기본 "m" */
      unit?: "m" | "cm" | "mm" | "in" | "ft";
      /** 위쪽 축 — 기본 "y" */
      up?: "y" | "z";
      /** 무엇을 — 기본 "selection" */
      what?: "selection" | "scene" | "cell";
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 모델 형식
   *
   * 가져오고 내보낼 수 있는 모델 형식
   *
   * MCP 도구 `file_formats` · 묶음 file · 읽기만
   */
  "file.formats": {
    args: Record<string, never>;
    result: {
      /** 내보내기 */
      export?: string[];
      /** 가져오기 */
      import?: string[];
      /** 나중에 더할 것 */
      later?: string[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 파일에서 가져오기
   *
   * 모델 파일(glTF·GLB·FBX·OBJ·USD/USDA/USDZ·STL·PLY·DAE·3DS)을 지금 씬에 가져온다. 단위·위쪽 축은 파일에서 읽거나 고르고, 빠진 그림·뒤집힌 법선·많은 삼각형을 알린다. 파일 재질은 재질 에셋으로 만들어 슬롯에 입힌다(glTF는 바탕색·법선 그림, 거칠기·금속도·가림(AO) 그림, 빛, 오려 내기, 반투명)
   *
   * MCP 도구 `file_import` · 묶음 file
   */
  "file.import": {
    args: {
      /** 뒤집힌 법선 바로잡기 — 기본 false */
      flip_flipped?: boolean;
      /** 파일 재질을 재질 에셋(.pmat)으로 만들기 (그림·거칠기·금속도·빛·오려 내기·반투명) — 기본 true */
      materials?: boolean;
      /** 부모 id(0이면 맨 위) — 0~ */
      parent?: number;
      /** 파일 경로 */
      path: string;
      /** 놓을 자리 — 3개 */
      position?: [number, number, number];
      /** 법선 다시 계산 — 기본 false */
      recompute_normals?: boolean;
      /** 크기 배율 — ~100000, 기본 1 */
      scale?: number;
      /** 가져온 뒤 고르기 — 기본 true */
      select?: boolean;
      /** 단위 (auto: 파일에서) — 기본 "auto" */
      unit?: "auto" | "m" | "cm" | "mm" | "in" | "ft";
      /** 위쪽 축 (auto: 파일에서) — 기본 "auto" */
      up?: "auto" | "y" | "z";
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 열기
   *
   * 프로젝트(.prism, 안의 씬 모두)나 씬 파일(.pscene), 셀 폴더(.pworld)를 새 씬으로 연다. 예전 형식이면 새 형식으로 바꾸고 백업을 남긴다. 되돌리면 닫힌다
   *
   * MCP 도구 `file_open` · 묶음 file
   */
  "file.open": {
    args: {
      /** 경로 */
      path: string;
      /** 저장 안 한 것으로 열기 (옮겨 온 작업) — 기본 false */
      unsaved?: boolean;
      /** 예전 형식이면 새 형식으로 다시 쓰기(백업 남김) — 기본 true */
      upgrade?: boolean;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 복구
   *
   * 지난번에 저장하지 않고 끝난 작업을 다시 연다 (복구한 씬은 '(복구)'가 붙고 저장 안 된 상태)
   *
   * MCP 도구 `file_recover` · 묶음 file
   */
  "file.recover": {
    args: Record<string, never>;
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 복구 파일 버리기
   *
   * 지난번에 저장하지 않고 끝난 작업을 버린다
   *
   * MCP 도구 `file_recover_discard` · 묶음 file
   * 되돌릴 수 없음: 저장하지 않은 지난 작업이 사라짐 (confirm: true가 있어야 돈다)
   */
  "file.recover.discard": {
    args: Record<string, never>;
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 저장
   *
   * 파일로 저장한다. path가 없으면 지난번 경로. .prism이면 열린 씬 모두와 쓰는 메시·재질·그림·소리·2D 화면을 파일 하나에 담는다(담지 못한 것은 missing). .pscene은 지금 씬만, .pworld나 폴더 경로면 셀마다 나눠 바뀐 셀만 쓴다
   *
   * MCP 도구 `file_save` · 묶음 file
   */
  "file.save": {
    args: {
      /** 경로 (.prism 프로젝트, .pscene 씬만, .pworld 셀 폴더) */
      path?: string;
      /** 씬 이름(없으면 지금 씬) */
      scene?: string;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 다른 이름으로 저장
   *
   * 새 경로로 저장한다(.prism 프로젝트, .pscene, .pworld). 그다음부터 저장은 그 경로로 간다
   *
   * MCP 도구 `file_save_as` · 묶음 file
   */
  "file.save.as": {
    args: {
      /** 경로 (.prism 프로젝트, .pscene 씬만, .pworld 셀 폴더) */
      path: string;
      /** 씬 이름(없으면 지금 씬) */
      scene?: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 사본 저장
   *
   * 열린 씬 모두와 쓰는 에셋을 .prism 사본 하나로 쓴다. 지금 연 파일과의 이음과 저장 안 됨 표시는 그대로다
   *
   * MCP 도구 `file_save_copy` · 묶음 file
   */
  "file.save.copy": {
    args: {
      /** 경로 (.prism) */
      path: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 파일 상태
   *
   * 씬마다 파일 경로와 저장 안 된 것, 셀 폴더면 셀마다 저장 상태, 자동 저장과 복구
   *
   * MCP 도구 `file_status` · 묶음 file · 읽기만
   */
  "file.status": {
    args: {
      /** 지금 씬의 셀마다 상태 — 기본 false */
      cells?: boolean;
    };
    result: {
      /** 자동 저장 */
      autosave?: {
        /** 폴더 */
        dir?: string;
        /** 간격(분) */
        minutes?: number;
        /** 복구할 것 있음 */
        recovery?: boolean;
        [key: string]: unknown;
      };
      /** 셀 */
      cells?: {
        /** 셀 */
        cell?: string;
        /** 셀 X */
        cx?: number;
        /** 셀 Z */
        cz?: number;
        /** 노드 수 */
        nodes?: number;
        /** 저장 상태 */
        status?: string;
        [key: string]: unknown;
      }[];
      /** 파일 형식 버전 */
      format_version?: number;
      /** 씬 목록 */
      scenes?: {
        /** 지금 연 씬 */
        active?: boolean;
        /** 저장 안 한 것 있음 */
        dirty?: boolean;
        /** 이름 */
        name?: string;
        /** 파일 */
        path?: string;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 불 끄기
   *
   * 불 영역·타는 메시(ids, 없으면 건물까지 씬의 모두)의 불을 끈다 (다 탄 자리는 그대로)
   *
   * MCP 도구 `fire_extinguish` · 묶음 fire
   */
  "fire.extinguish": {
    args: {
      ids?: number[];
    };
    result: {
      /** 꺼진 칸 */
      extinguished?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: false;
  };
  /**
   * 불 붙이기
   *
   * 불 영역이나 flammable 메시(ids, 없으면 고른 것)에 불을 붙인다. position(에디터 좌표)을 주면 그 칸(메시는 가장 가까운 자리), 아니면 가운데 칸(메시는 맨 아래). position만 주고 고른 불 영역·메시가 없으면 3 m 안의 도시 건물에 붙인다. 씬에 남지 않는다
   *
   * MCP 도구 `fire_ignite` · 묶음 fire
   */
  "fire.ignite": {
    args: {
      ids?: number[];
      /** 자리 — 3개 */
      position?: [number, number, number];
    };
    result: {
      /** 불붙은 칸 */
      ignited?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: false;
  };
  /**
   * 불·폭발·자국 지우기
   *
   * 폭발과 자국(눈 위 자국까지)을 모두 지우고 불 영역을 처음(타지 않은 상태)으로 돌린다. ids를 주면 그 불 영역·타는 메시와 거기 남은 검댕만 처음으로 돌린다
   *
   * MCP 도구 `fx_clear` · 묶음 fx
   */
  "fx.clear": {
    args: {
      ids?: number[];
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 자국 찍기
   *
   * 자리(position)에 GPU 자국 하나를 찍는다. normal 쪽 면에 붙는다 (자국 상자 안 장면 면에 칠해진다). kind는 scorch 그을음, soot 검댕, wet 젖은 자국, crack 금, leaves 낙엽, paint 물감. lifetime초 뒤 사라지고(0이면 fx.clear까지), 2048개가 넘으면 오래된 것부터 버린다
   *
   * MCP 도구 `fx_decal` · 묶음 fx
   */
  "fx.decal": {
    args: {
      /** 돌림 (도) — -360~360, 기본 0 */
      angle?: number;
      /** 종류 (그을음, 검댕, 젖은 자국, 금, 낙엽, 물감) — 기본 "scorch" */
      kind?: "scorch" | "soot" | "wet" | "crack" | "leaves" | "paint";
      /** 수명 (초, 0이면 지울 때까지) — 0~86400, 기본 120 */
      lifetime?: number;
      /** 붙는 면의 법선 — 3개, 기본 [0,1,0] */
      normal?: [number, number, number];
      /** 자리 — 3개 */
      position: [number, number, number];
      /** 크기 (m) — 0.05~50, 기본 1 */
      size?: number;
    };
    result: {
      /** 개수 */
      count?: number;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 폭발
   *
   * 자리(position, 에디터 좌표)에서 폭발한다: 불덩이·연기·불꽃 입자, 번쩍이는 빛, 그을음 자국(scorch), 화면 흔들림, 열 아지랑이. ignite가 참이면 둘레(크기 × 1.5) 불 영역 칸과 flammable 메시·도시 건물에 불이 붙는다. size는 불덩이 반지름 어림(m). 씬에 남지 않고 되돌리기 기록에도 남지 않는다
   *
   * MCP 도구 `fx_explode` · 묶음 fx
   */
  "fx.explode": {
    args: {
      /** 둘레 불 영역·타는 메시·건물에 불 붙이기 — 기본 true */
      ignite?: boolean;
      /** 자리 — 3개 */
      position: [number, number, number];
      /** 그을음 자국 — 기본 true */
      scorch?: boolean;
      /** 크기 (m) — 0.5~50, 기본 4 */
      size?: number;
    };
    result: {
      /** 불붙은 칸 */
      ignited?: number;
      /** 차례 */
      serial?: number;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 불·폭발·자국 정보
   *
   * 지금 폭발(자리·크기·지난 시간), 자국 수(종류별), 불 영역(칸 수, 타는 칸, 다 탄 칸), 불이 붙은 메시·건물 겉면(자리 수)
   *
   * MCP 도구 `fx_info` · 묶음 fx · 읽기만
   */
  "fx.info": {
    args: Record<string, never>;
    result: {
      /** 타는 건물 */
      buildings?: {
        /** 타는 칸 */
        burning?: number;
        /** 탄 칸 */
        burnt?: number;
        /** 개수 */
        count?: number;
        [key: string]: unknown;
      };
      /** 자국 */
      decals: {
        /** 종류마다 */
        by_kind?: Record<string, unknown>;
        /** 개수 */
        count?: number;
        [key: string]: unknown;
      };
      /** 지금 그린 것 */
      drawn?: {
        /** 자국 */
        decals?: number;
        /** 열 아지랑이 */
        heat_haze?: boolean;
        [key: string]: unknown;
      };
      /** 폭발 */
      explosions: {
        /** 지난 시간(초) */
        age?: number;
        /** 위치 */
        position?: number[];
        /** 차례 */
        serial?: number;
        /** 크기 */
        size?: number;
        [key: string]: unknown;
      }[];
      /** 불 영역 */
      fires: {
        /** 타는 칸 */
        burning?: number;
        /** 탄 칸 */
        burnt?: number;
        /** 칸 수 */
        cells?: number;
        /** 칸 수 */
        grid?: number[];
        /** 번호 */
        id?: number;
        /** 이름 */
        name?: string;
        /** 위치 */
        position?: number[];
        [key: string]: unknown;
      }[];
      /** 타는 메시 */
      flammables?: {
        /** 타는 칸 */
        burning?: number;
        /** 탄 칸 */
        burnt?: number;
        /** 번호 */
        id?: number;
        /** 이름 */
        name?: string;
        /** 불 자리 수 */
        points?: number;
        /** 위치 */
        position?: number[];
        [key: string]: unknown;
      }[];
      /** 눈 위 자국 수 */
      snow_tracks?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 앱으로 내보내기
   *
   * 프로젝트를 에디터 없이 켜지는 앱으로 내보내기를 부탁한다. 에디터에 내보내기 창이 열리고, 폴더를 고르고 시작하는 것은 사람이 한다. game.export.status로 결과를 본다
   *
   * MCP 도구 `game_export` · 묶음 game
   */
  "game.export": {
    args: {
      /** 대상 */
      targets?: Array<"mac-arm64" | "mac-x64" | "win-x64" | "linux-x64" | "web">;
    };
    result: {
      /** 요청 번호 */
      id?: number;
      /** 안내 */
      message?: string;
      /** 상태 */
      state?: "none" | "asked" | "running" | "done" | "failed" | "cancelled";
      /** 대상 */
      targets?: Array<"mac-arm64" | "mac-x64" | "win-x64" | "linux-x64" | "web">;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: false;
  };
  /**
   * 내보내기 상태 적기
   *
   * 에디터가 내보내기 상태를 적는다
   *
   * MCP 도구 `game_export_report` · 묶음 game · 사람만 (MCP 불가)
   */
  "game.export.report": {
    args: {
      /** 안내 */
      message?: string;
      /** 상태 */
      state?: "none" | "running" | "done" | "failed" | "cancelled";
    };
    result: {
      /** 요청 번호 */
      id?: number;
      /** 안내 */
      message?: string;
      /** 상태 */
      state?: "none" | "asked" | "running" | "done" | "failed" | "cancelled";
      /** 대상 */
      targets?: Array<"mac-arm64" | "mac-x64" | "win-x64" | "linux-x64" | "web">;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: false;
  };
  /**
   * 내보내기 상태
   *
   * 앱으로 내보내기의 상태: asked(사람을 기다림), running, done, failed, cancelled
   *
   * MCP 도구 `game_export_status` · 묶음 game · 읽기만
   */
  "game.export.status": {
    args: Record<string, never>;
    result: {
      /** 요청 번호 */
      id?: number;
      /** 안내 */
      message?: string;
      /** 상태 */
      state?: "none" | "asked" | "running" | "done" | "failed" | "cancelled";
      /** 대상 */
      targets?: Array<"mac-arm64" | "mac-x64" | "win-x64" | "linux-x64" | "web">;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 게임 저장 읽기
   *
   * 저장 칸 하나의 값
   *
   * MCP 도구 `game_save_get` · 묶음 game · 읽기만
   */
  "game.save.get": {
    args: {
      /** 칸 */
      slot: string;
    };
    result: {
      /** 값 */
      data?: Record<string, unknown>;
      /** 칸 */
      slot?: string;
      /** 저장 판 */
      version?: number;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 게임 저장 칸
   *
   * 이 게임(프로젝트)의 저장 칸. 스크립트의 save.*가 쓴 것이고, 자리는 엔진이 정한다
   *
   * MCP 도구 `game_save_list` · 묶음 game · 읽기만
   */
  "game.save.list": {
    args: Record<string, never>;
    result: {
      /** 칸 */
      slots?: {
        /** 크기(바이트) */
        size?: number;
        /** 칸 */
        slot?: string;
        /** 저장한 때 (1970년부터 초) */
        time?: number;
        /** 저장 판 */
        version?: number;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 게임 저장 고치기
   *
   * 저장 칸을 쓴다 (시험할 때: 끝판 직전 저장 만들기, 처음부터 해 보기). data가 없으면 칸을 비운다. 되돌리기에는 안 들어가고, 비운 칸의 마지막 저장은 저장 폴더에 .gone 파일로 남는다. 게임이 도는 동안에는 못 쓴다
   *
   * MCP 도구 `game_save_put` · 묶음 game
   */
  "game.save.put": {
    args: {
      /** 값 (비우면 칸도 비운다) */
      data?: Record<string, unknown>;
      /** 칸 (소문자·숫자·-) — 기본 "main" */
      slot: string;
      /** 저장 판 — 0~, 기본 1 */
      version?: number;
    };
    result: {
      /** 크기(바이트) */
      size?: number;
      /** 칸 */
      slot?: string;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 게임 설정
   *
   * 앱으로 내보낼 때 쓰는 게임 설정: 이름, 앱 id, 버전, 첫 씬, 창 크기, 전체 화면, 아이콘
   *
   * MCP 도구 `game_settings_get` · 묶음 game · 읽기만
   */
  "game.settings.get": {
    args: Record<string, never>;
    result: {
      /** 전체 화면으로 시작 — 기본 false */
      fullscreen?: boolean;
      /** 창 높이 — 320~7680, 기본 720 */
      height?: number;
      /** 아이콘 (PNG) — 기본 "" */
      icon?: string;
      /** 앱 id — 기본 "" */
      id?: string;
      /** 게임 이름 — 기본 "" */
      name?: string;
      /** 첫 씬 — 기본 "" */
      scene?: string;
      /** 버전 — 기본 "1.0.0" */
      version?: string;
      /** 창 너비 — 320~7680, 기본 1280 */
      width?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 게임 설정 통째로 쓰기
   *
   * 게임 설정을 통째로 쓴다 (되돌리기용 날것, 기록 안 함)
   *
   * MCP 도구 `game_settings_put` · 묶음 game · 사람만 (MCP 불가)
   */
  "game.settings.put": {
    args: {
      /** 전체 화면으로 시작 — 기본 false */
      fullscreen?: boolean;
      /** 창 높이 — 320~7680, 기본 720 */
      height?: number;
      /** 아이콘 (PNG) — 기본 "" */
      icon?: string;
      /** 앱 id — 기본 "" */
      id?: string;
      /** 게임 이름 — 기본 "" */
      name?: string;
      /** 첫 씬 — 기본 "" */
      scene?: string;
      /** 버전 — 기본 "1.0.0" */
      version?: string;
      /** 창 너비 — 320~7680, 기본 1280 */
      width?: number;
    };
    result: {
      /** 전체 화면으로 시작 — 기본 false */
      fullscreen?: boolean;
      /** 창 높이 — 320~7680, 기본 720 */
      height?: number;
      /** 아이콘 (PNG) — 기본 "" */
      icon?: string;
      /** 앱 id — 기본 "" */
      id?: string;
      /** 게임 이름 — 기본 "" */
      name?: string;
      /** 첫 씬 — 기본 "" */
      scene?: string;
      /** 버전 — 기본 "1.0.0" */
      version?: string;
      /** 창 너비 — 320~7680, 기본 1280 */
      width?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: false;
  };
  /**
   * 게임 설정
   *
   * 게임 설정을 바꾼다. 준 칸만 바뀌고 프로젝트 파일(.prism)에 저장된다
   *
   * MCP 도구 `game_settings_set` · 묶음 game
   */
  "game.settings.set": {
    args: {
      /** 전체 화면으로 시작 — 기본 false */
      fullscreen?: boolean;
      /** 창 높이 — 320~7680, 기본 720 */
      height?: number;
      /** 아이콘 (PNG) — 기본 "" */
      icon?: string;
      /** 앱 id — 기본 "" */
      id?: string;
      /** 게임 이름 — 기본 "" */
      name?: string;
      /** 첫 씬 — 기본 "" */
      scene?: string;
      /** 버전 — 기본 "1.0.0" */
      version?: string;
      /** 창 너비 — 320~7680, 기본 1280 */
      width?: number;
    };
    result: {
      /** 전체 화면으로 시작 — 기본 false */
      fullscreen?: boolean;
      /** 창 높이 — 320~7680, 기본 720 */
      height?: number;
      /** 아이콘 (PNG) — 기본 "" */
      icon?: string;
      /** 앱 id — 기본 "" */
      id?: string;
      /** 게임 이름 — 기본 "" */
      name?: string;
      /** 첫 씬 — 기본 "" */
      scene?: string;
      /** 버전 — 기본 "1.0.0" */
      version?: string;
      /** 창 너비 — 320~7680, 기본 1280 */
      width?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: false;
  };
  /**
   * 명령 도움말
   *
   * 명령 하나의 도움말: 제목, 설명, 단축키, 인자 표 (에디터 도움말과 MCP 도구 설명이 같은 글)
   *
   * MCP 도구 `help_command` · 묶음 help · 읽기만
   */
  "help.command": {
    args: {
      name: string;
    };
    result: {
      /** 설명 */
      description?: string;
      /** 사람만 */
      human_only?: boolean;
      /** 되돌릴 수 없는 까닭 */
      irreversible?: string;
      /** 단축키 */
      keys?: string[];
      /** 도움말 글 */
      markdown?: string;
      /** 명령 */
      name?: string;
      /** 읽기만 */
      readonly?: boolean;
      /** 입력 칸 정의 */
      schema?: unknown;
      /** 제목 */
      title?: string;
      /** MCP 도구 */
      tool?: string;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 명령 문서
   *
   * 모든 명령의 문서(마크다운). plugin을 주면 그 플러그인 것만, groups를 주면 그 묶음(scene, file 등)만 (패널의 ? 단추)
   *
   * MCP 도구 `help_docs` · 묶음 help · 읽기만
   */
  "help.docs": {
    args: {
      groups?: string[];
      plugin?: string;
    };
    result: {
      /** 문서 */
      markdown?: string;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 입력 표 보기
   *
   * 입력 표: 동작 이름마다 키 이름들. changed는 기본 표에서 바꾼 것만
   *
   * MCP 도구 `input_get` · 묶음 script · 읽기만
   */
  "input.get": {
    args: Record<string, never>;
    result: {
      /** 동작 → 키 이름들 */
      actions?: Record<string, unknown>;
      /** 기본 표에서 바꾼 것 */
      changed?: Record<string, unknown>;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 게임 입력 넣기
   *
   * 게임에 키·마우스·패드 입력을 넣는다 (play.start mode game에서). 창은 프레임마다 한 번 묶어 부르고, AI도 이것으로 게임을 해 볼 수 있다. events의 항목: ["key", "KeyW", 1] (뗄 때 0. 이름은 KeyboardEvent.code), ["button", 0, 1] (0 왼쪽·1 가운데·2 오른쪽), ["move", dx, dy] (픽셀), ["wheel", dy], ["pad", 번호, 0~1, 패드], ["axis", 번호, -1~1, 패드], ["plug", 패드, 1] (뽑힐 때 0), ["action", "jump", 0~1, 플레이어] (화면의 스틱과 단추. 플레이어는 1~4, 없으면 1), ["release"] (모두 떼기). 패드는 0~3이고 플레이어 1~4의 것이다 (없으면 0). 눌린 키는 뗄 때까지 눌려 있다. 결과의 mouse_lock은 게임이 마우스를 가두고 싶어 하는지, rumble은 떨 패드 [패드, 센 쪽, 여린 쪽, 초]
   *
   * MCP 도구 `input_send` · 묶음 play
   */
  "input.send": {
    args: {
      /** 입력 사건 */
      events: unknown[][];
    };
    result: {
      /** 게임이 도는가 */
      active?: boolean;
      /** 마우스 가두기 */
      mouse_lock?: boolean;
      /** 패드 진동 [패드, 센 쪽, 여린 쪽, 초] */
      rumble?: number[][];
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 입력 표
   *
   * 입력 표를 바꾼다. 넣은 동작만 바뀌고, null이면 기본값으로 돌아가고(새 동작이면 없어지고), reset이면 먼저 모두 기본값으로 돌린다. 키 이름은 KeyW·Space·ShiftLeft(KeyboardEvent.code), Mouse0~2, Pad0~16, PadAxis0-·PadAxis0+
   *
   * MCP 도구 `input_set` · 묶음 script
   */
  "input.set": {
    args: {
      /** 동작 → 키 이름들 */
      actions: Record<string, unknown>;
      /** 기본값으로 — 기본 false */
      reset?: boolean;
    };
    result: {
      /** 동작 → 키 이름들 */
      actions?: Record<string, unknown>;
      /** 기본 표에서 바꾼 것 */
      changed?: Record<string, unknown>;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 값 검사
   *
   * 값을 넣기 전에 컴포넌트 스키마에 맞는지 본다. 안 맞으면 이유
   *
   * MCP 도구 `inspector_check` · 묶음 inspector · 읽기만
   */
  "inspector.check": {
    args: {
      component: string;
      key: string;
      value: unknown;
    };
    result: {
      /** 문제 */
      issues?: {
        /** 칸 */
        path?: string;
        /** 까닭 */
        reason?: string;
        [key: string]: unknown;
      }[];
      /** 맞음 */
      ok?: boolean;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 인스펙터 값
   *
   * 고른 노드(또는 ids)의 컴포넌트와 값. 노드마다 다른 값은 mixed로 알린다. 스키마에 안 맞는 값은 issues에 이유
   *
   * MCP 도구 `inspector_get` · 묶음 inspector · 읽기만
   */
  "inspector.get": {
    args: {
      ids?: number[];
    };
    result: {
      /** 컴포넌트 */
      components?: {
        /** 칸 */
        fields?: {
          /** 맞지 않는 까닭 */
          issues?: unknown;
          /** 키 */
          key?: string;
          /** 노드마다 다름 */
          mixed?: boolean;
          /** 입력 칸 정의 */
          schema?: unknown;
          /** 제목 */
          title?: string;
          /** 값 */
          value?: unknown;
          [key: string]: unknown;
        }[];
        /** 이름 */
        name?: string;
        /** 제목 */
        title?: string;
        [key: string]: unknown;
      }[];
      /** 고른 수 */
      count?: number;
      /** 노드 */
      ids?: number[];
      /** 이름 */
      name?: string;
      /** 일부 노드에만 있는 컴포넌트 */
      partial?: string[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * kernel.commands
   *
   * 등록된 명령 목록(이름, MCP 도구 이름, 설명, 플러그인, 입력 스키마)
   *
   * MCP 도구 `kernel_commands` · 묶음 kernel · 읽기만
   */
  "kernel.commands": {
    args: Record<string, never>;
    result: {
      /** 설명 */
      description?: string;
      /** 명령 */
      name?: string;
      /** 플러그인 */
      plugin?: string;
      /** 입력 칸 정의 */
      schema?: unknown;
      /** MCP 도구 */
      tool?: string;
      [key: string]: unknown;
    }[];
    argsRequired: false;
    readonly: true;
  };
  /**
   * kernel.plugins
   *
   * 올라온 플러그인 목록(이름, 버전, 출처, 활성)
   *
   * MCP 도구 `kernel_plugins` · 묶음 kernel · 읽기만
   */
  "kernel.plugins": {
    args: Record<string, never>;
    result: {
      /** 켜짐 */
      active?: boolean;
      /** 등록한 명령 */
      commands?: string[];
      /** 의존 플러그인 */
      depends?: string[];
      /** 켜기 설정 */
      enabled?: boolean;
      /** 엔진 API 버전 */
      engine_api?: number;
      /** 이름 */
      name?: string;
      /** 붙은 방식 */
      source?: string;
      /** 버전 */
      version?: string;
      [key: string]: unknown;
    }[];
    argsRequired: false;
    readonly: true;
  };
  /**
   * 단축키 보기
   *
   * 모든 단축키(명령 → 키). 맥에서는 Ctrl이 Cmd
   *
   * MCP 도구 `keymap_list` · 묶음 ui · 읽기만
   */
  "keymap.list": {
    args: Record<string, never>;
    result: {
      /** 단축키 */
      bindings?: {
        /** 명령 */
        command?: string;
        /** 단축키 */
        keys?: string[];
        /** 제목 */
        title?: string;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 단축키 기본값
   *
   * 단축키를 기본값으로 되돌린다. command가 없으면 모두
   *
   * MCP 도구 `keymap_reset` · 묶음 ui
   */
  "keymap.reset": {
    args: {
      command?: string;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 단축키 바꾸기
   *
   * 명령에 키를 지정한다(빈 배열이면 키를 뺀다). 다른 명령과 겹치면 conflicts에 알린다
   *
   * MCP 도구 `keymap_set` · 묶음 ui
   */
  "keymap.set": {
    args: {
      command: string;
      keys: string[];
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 레이어 만들기
   *
   * 레이어를 만든다. assign이면 고른 노드를 넣는다
   *
   * MCP 도구 `layer_add` · 묶음 layer
   */
  "layer.add": {
    args: {
      /** 고른 것을 넣기 — 기본 false */
      assign?: boolean;
      /** 색 — 3개 */
      color?: [number, number, number];
      /** 이름 */
      name: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 레이어에 넣기
   *
   * 노드를 레이어에 넣는다 (빈 이름이면 기본 레이어로)
   *
   * MCP 도구 `layer_assign` · 묶음 layer
   */
  "layer.assign": {
    args: {
      ids?: number[];
      /** 레이어 (비면 기본) */
      layer: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 레이어 표 읽기
   *
   * 지금 씬의 레이어 표 (되돌리기용 날것)
   *
   * MCP 도구 `layer_get` · 묶음 layer · 읽기만
   */
  "layer.get": {
    args: Record<string, never>;
    result: {
      /** 레이어 */
      layers?: {
        /** 색 */
        color?: number[];
        /** 잠금 */
        locked?: boolean;
        /** 이름 */
        name?: string;
        /** 보임 */
        visible?: boolean;
        [key: string]: unknown;
      }[];
      /** 씬 */
      scene?: string;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 레이어 목록
   *
   * 레이어 목록: 이름, 보이기, 잠금, 색, 노드 수 (기본 레이어 포함)
   *
   * MCP 도구 `layer_list` · 묶음 layer · 읽기만
   */
  "layer.list": {
    args: Record<string, never>;
    result: {
      /** 레이어 */
      layers?: {
        /** 색 */
        color?: number[];
        /** 노드 수 */
        count?: number;
        /** 잠금 */
        locked?: boolean;
        /** 이름 */
        name?: string;
        /** 보임 */
        visible?: boolean;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 레이어 표 쓰기
   *
   * 씬의 레이어 표를 통째로 쓴다 (되돌리기용 날것, 기록 안 함)
   *
   * MCP 도구 `layer_put` · 묶음 layer
   */
  "layer.put": {
    args: {
      layers: Record<string, unknown>[];
      scene: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 레이어 지우기
   *
   * 레이어를 지운다. 그 안의 노드는 기본 레이어로 간다 (노드는 지우지 않음)
   *
   * MCP 도구 `layer_remove` · 묶음 layer
   */
  "layer.remove": {
    args: {
      /** 레이어 */
      name: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 레이어 바꾸기
   *
   * 레이어를 한꺼번에 보이거나 숨기고, 잠그고, 색·이름을 바꾼다
   *
   * MCP 도구 `layer_set` · 묶음 layer
   */
  "layer.set": {
    args: {
      /** 색 — 3개 */
      color?: [number, number, number];
      /** 잠금 */
      locked?: boolean;
      /** 레이어 */
      name: string;
      /** 새 이름 */
      rename?: string;
      /** 보이기 */
      visible?: boolean;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 오토 레이아웃 만들기
   *
   * 고른 노드를 오토 레이아웃 그룹으로 묶는다: 한 방향으로 간격을 두고 늘어놓고, 넣거나 빼면 다시 자리 잡는다 (Figma 오토 레이아웃처럼)
   *
   * MCP 도구 `layout_make` · 묶음 layout
   */
  "layout.make": {
    args: {
      /** 옆 맞춤 — 기본 "center" */
      align?: "start" | "center" | "end";
      /** 방향 (축) — 기본 "x" */
      direction?: "x" | "y" | "z";
      /** 간격(m) — 0~100000, 기본 0.5, 단위 length */
      gap?: number;
      ids?: number[];
      /** 줄 맞춤 — 기본 "start" */
      justify?: "start" | "center" | "end";
      /** 이름 — 기본 "오토 레이아웃" */
      name?: string;
      /** 여백(m) — 0~100000, 기본 0, 단위 length */
      padding?: number;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 광원 비추기
   *
   * 광원이 target(월드 점) 쪽이나 direction 쪽을 비추게 돌린다 (노드의 -Y를 그쪽으로)
   *
   * MCP 도구 `light_aim` · 묶음 light
   */
  "light.aim": {
    args: {
      /** 비출 쪽 — 3개 */
      direction?: [number, number, number];
      ids?: number[];
      /** 비출 점 — 3개, 단위 length */
      target?: [number, number, number];
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 광원 목록
   *
   * 씬의 광원 모두: 종류, 색(색온도를 곱한 실제 색), 세기와 단위, 닿는 거리, 스포트 각, 그림자, 월드 자리와 비추는 쪽. 도시 가로등 수와 켜짐·밝기도 준다
   *
   * MCP 도구 `light_list` · 묶음 light · 읽기만
   */
  "light.list": {
    args: Record<string, never>;
    result: {
      /** 광원 */
      lights?: {
        /** 광도(cd) */
        candela?: number;
        /** 그림자 */
        cast_shadow?: boolean;
        /** 색 */
        color?: number[];
        /** 바깥 각(도) */
        cone_deg?: number;
        /** 비추는 쪽 */
        direction?: number[];
        /** 켜기 */
        enabled?: boolean;
        /** 세로(m) */
        height?: number;
        /** 번호 */
        id?: number;
        /** 안쪽 각(도) */
        inner_deg?: number;
        /** 세기 */
        intensity?: number;
        /** 이름 */
        name?: string;
        /** 위치 */
        position?: number[];
        /** 닿는 거리(m) */
        range?: number;
        /** 종류 */
        type?: string;
        /** 단위 */
        unit?: string;
        /** 가로(m) */
        width?: number;
        [key: string]: unknown;
      }[];
      /** 한 프레임 최대 광원 */
      max_per_frame?: number;
      /** 도시 가로등 */
      street?: {
        /** 색온도(K) */
        kelvin?: number;
        /** 가로등 수 */
        lamps?: number;
        /** 밝기(lm) */
        lumens?: number;
        /** 켜짐 */
        on?: boolean;
        [key: string]: unknown;
      };
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 광원 단위 바꾸기
   *
   * 광원 세기 단위를 바꾼다: lm(루멘), cd(칸델라), lux(럭스). keep이 참이면(기본) 밝기는 그대로 두고 숫자만 바꾼다
   *
   * MCP 도구 `light_unit` · 묶음 light
   */
  "light.unit": {
    args: {
      ids?: number[];
      /** 밝기 그대로 — 기본 true */
      keep?: boolean;
      /** 단위 */
      unit: "lm" | "cd" | "lux";
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 알림 남기기
   *
   * 알림을 남긴다 (플러그인·스크립트용). node를 주면 누를 때 그 오브젝트로 간다
   *
   * MCP 도구 `log_add` · 묶음 ui
   */
  "log.add": {
    args: {
      level: "info" | "warn" | "error";
      message: string;
      /** 1~ */
      node?: number;
      source?: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 알림 비우기
   *
   * 알림 목록을 비운다
   *
   * MCP 도구 `log_clear` · 묶음 ui
   */
  "log.clear": {
    args: Record<string, never>;
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 알림 목록
   *
   * 경고·오류·알림 목록 (최근 것이 뒤). node가 있으면 원인 오브젝트
   *
   * MCP 도구 `log_list` · 묶음 ui · 읽기만
   */
  "log.list": {
    args: {
      level?: "info" | "warn" | "error";
      /** 1~500, 기본 100 */
      limit?: number;
    };
    result: {
      /** 알림 */
      entries?: {
        /** 되풀이 */
        count?: number;
        /** 수준 */
        level?: string;
        /** 내용 */
        message?: string;
        /** 원인 노드 */
        node?: number;
        /** 몇 초 전 */
        seconds_ago?: number;
        /** 차례 */
        seq?: number;
        /** 낸 곳 */
        source?: string;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 재질 입히기
   *
   * 재질을 노드에 입힌다. slot을 주면 그 슬롯만(면 하나에 놓으면 그 면의 슬롯), 없으면 모든 슬롯. material이 빈 글이면 메시 자체 색으로 되돌린다
   *
   * MCP 도구 `material_assign` · 묶음 material
   */
  "material.assign": {
    args: {
      /** 노드 (없으면 고른 것) */
      ids?: number[];
      /** 재질 (빈 글은 빼기) */
      material: string;
      /** 슬롯 (없으면 모두) — 0~255 */
      slot?: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 새 재질
   *
   * 새 재질 에셋을 만든다 (작업 폴더 assets에 .pmat). from을 주면 그 재질을 복사하고, 준 칸으로 바꾼다. node를 주면 그 노드 메시 색·거칠기·금속도에서 시작한다
   *
   * MCP 도구 `material_create` · 묶음 material
   */
  "material.create": {
    args: {
      /** 소리 */
      acoustic?: {
        /** 흡음 (125 Hz~8 kHz 옥타브 7칸) — 7개 */
        absorption?: number[];
        /** 질량 감쇠 (1/s) — 0~10000 */
        damping_alpha?: number;
        /** 강성 감쇠 (s) — 0~0.001 */
        damping_beta?: number;
        /** 밀도 (kg/m³) — 1~30000 */
        density?: number;
        /** 부딪힘 단단함 — 0~1 */
        hardness?: number;
        /** 부딪힘 녹음 (.wav, 여럿이면 번갈아) */
        impact_clips?: string[];
        /** 푸아송 비 — 0~0.5 */
        poisson?: number;
        /** 소리 프리셋 */
        preset?: "generic" | "concrete" | "brick" | "plaster" | "drywall" | "tile" | "ceramic" | "stone" | "marble" | "glass" | "wood" | "plywood" | "metal" | "plastic" | "rubber" | "linoleum" | "carpet" | "fabric" | "acoustic_panel" | "grass" | "dirt" | "gravel" | "snow" | "water";
        /** 바꾼 값 모두 지우고 프리셋으로 */
        reset?: boolean;
        /** 굴림 녹음 (되풀이) */
        roll_clip?: string;
        /** 긁힘 거칠기 — 0~1 */
        roughness?: number;
        /** 산란 — 0~1 */
        scattering?: number;
        /** 긁힘 녹음 (되풀이) */
        scrape_clip?: string;
        /** 두께 (m, 투과 계산) — 0.0001~10 */
        thickness?: number;
        /** 투과 손실 dB (옥타브 7칸) — 7개 */
        transmission_db?: number[];
        /** 단단함 (영률, Pa) — 1000~1000000000000 */
        young?: number;
      };
      /** 오려 내기 문턱 (바탕색 그림 알파가 이보다 작으면 안 그림, 0 끔) — 0~1 */
      alpha_cutoff?: number;
      /** 비침 (불투명, 오려 내기, 반투명) */
      alpha_mode?: "opaque" | "cutout" | "blend";
      /** 가림(AO) 그림 파일 (R 채널. 둘레 빛에만 곱함) */
      ao_map?: string;
      /** 가림 그림 세기 — 0~1 */
      ao_strength?: number;
      /** 바탕색 — 3개 */
      base_color?: [number, number, number];
      /** 바탕색 그림 파일 */
      base_map?: string;
      /** 빛 색 — 3개 */
      emissive?: [number, number, number];
      /** 빛 세기 — 0~100000 */
      emissive_strength?: number;
      /** 복사할 재질 */
      from?: string;
      /** 굴절률 (유리 1.5, 물 1.33) — 1~2.5 */
      ior?: number;
      /** 금속도 (그림이 있으면 그 값에 곱함) — 0~1 */
      metallic?: number;
      /** 금속도 그림 파일 (B 채널) */
      metallic_map?: string;
      /** 이름 */
      name?: string;
      /** 값을 가져올 노드 — 1~ */
      node?: number;
      /** 법선 그림 파일 */
      normal_map?: string;
      /** 법선 세기 — 0~4 */
      normal_strength?: number;
      /** 불투명도 (반투명일 때 바탕색 그림 알파에 곱함. 불투명한 재질을 1보다 낮추면 반투명이 됨) — 0~1 */
      opacity?: number;
      /** 거칠기 (그림이 있으면 그 값에 곱함) — 0~1 */
      roughness?: number;
      /** 거칠기 그림 파일 (G 채널. glTF ORM·ARM처럼 묶은 그림이면 세 칸에 같은 파일) */
      roughness_map?: string;
      /** 얇은 유리 (창유리처럼 안 꺾임. 끄면 속이 찬 덩어리로 굴절) */
      thin?: boolean;
      /** 빛 투과 (유리: 0 불투명, 1 맑음. 지나간 빛에 바탕색을 곱함) — 0~1 */
      transmission?: number;
      /** 되풀이 (가로·세로) — 2개 */
      uv_scale?: [number, number];
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 재질 끌어 놓기
   *
   * 화면에서 재질을 끌어 놓은 자리의 노드에 입힌다. face가 참이면 맞은 면의 슬롯만, 아니면 노드 전체. origin·direction은 월드 광선
   *
   * MCP 도구 `material_drop` · 묶음 material
   */
  "material.drop": {
    args: {
      /** 광선 방향 — 3개 */
      direction: [number, number, number];
      /** 면 하나만 — 기본 false */
      face?: boolean;
      /** 재질 */
      material: string;
      /** 광선 시작 — 3개 */
      origin: [number, number, number];
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 재질 보기
   *
   * 재질 값 하나 (그림 파일의 실제 경로와 쓰는 노드 수도)
   *
   * MCP 도구 `material_get` · 묶음 material · 읽기만
   */
  "material.get": {
    args: {
      /** 재질 */
      id: string;
    };
    result: {
      /** 소리 값 */
      acoustic?: unknown;
      /** 알파 오려내기 */
      alpha_cutoff?: number;
      /** 비침(opaque·cutout·blend) */
      alpha_mode?: string;
      /** 가림 그림 */
      ao_map?: string;
      /** 가림 그림 파일 */
      ao_map_file?: string;
      /** 가림 그림 세기 */
      ao_strength?: number;
      /** 바탕색 */
      base_color?: number[];
      /** 바탕색 그림 */
      base_map?: string;
      /** 바탕색 그림 파일 */
      base_map_file?: string;
      /** 스스로 내는 빛 */
      emissive?: number[];
      /** 내는 빛 세기 */
      emissive_strength?: number;
      /** 재질 id */
      id?: string;
      /** 굴절률 */
      ior?: number;
      /** 금속도 */
      metallic?: number;
      /** 금속도 그림 */
      metallic_map?: string;
      /** 금속도 그림 파일 */
      metallic_map_file?: string;
      /** 이름 */
      name?: string;
      /** 쓰는 노드 수 */
      nodes?: number;
      /** 법선 그림 */
      normal_map?: string;
      /** 법선 그림 파일 */
      normal_map_file?: string;
      /** 법선 세기 */
      normal_strength?: number;
      /** 불투명도 */
      opacity?: number;
      /** 파일 */
      path?: string;
      /** 거칠기 */
      roughness?: number;
      /** 거칠기 그림 */
      roughness_map?: string;
      /** 거칠기 그림 파일 */
      roughness_map_file?: string;
      /** 얇은 유리 */
      thin?: boolean;
      /** 빛 투과 */
      transmission?: number;
      /** 그림 반복 */
      uv_scale?: number[];
      /** 형식 버전 */
      version?: number;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 재질 파일 다시 읽기
   *
   * 밖에서 고친 재질 파일을 다시 읽는다 (그리개가 자주 부른다). 다시 읽은 재질 id
   *
   * MCP 도구 `material_poll` · 묶음 material · 읽기만
   */
  "material.poll": {
    args: Record<string, never>;
    result: {
      /** 다시 읽은 재질 */
      reloaded?: string[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 재질 상태 쓰기
   *
   * 재질 값을 통째로 쓴다 (되돌리기용 날것, 기록 안 함). 준 재질만 바꾼다
   *
   * MCP 도구 `material_restore` · 묶음 material
   */
  "material.restore": {
    args: {
      materials: Record<string, unknown>;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 재질 바꾸기
   *
   * 재질 값을 바꾼다 (준 칸만). 그 재질을 쓰는 모든 곳이 바로 바뀐다. 되돌릴 수 있다
   *
   * MCP 도구 `material_set` · 묶음 material
   */
  "material.set": {
    args: {
      /** 소리 */
      acoustic?: {
        /** 흡음 (125 Hz~8 kHz 옥타브 7칸) — 7개 */
        absorption?: number[];
        /** 질량 감쇠 (1/s) — 0~10000 */
        damping_alpha?: number;
        /** 강성 감쇠 (s) — 0~0.001 */
        damping_beta?: number;
        /** 밀도 (kg/m³) — 1~30000 */
        density?: number;
        /** 부딪힘 단단함 — 0~1 */
        hardness?: number;
        /** 부딪힘 녹음 (.wav, 여럿이면 번갈아) */
        impact_clips?: string[];
        /** 푸아송 비 — 0~0.5 */
        poisson?: number;
        /** 소리 프리셋 */
        preset?: "generic" | "concrete" | "brick" | "plaster" | "drywall" | "tile" | "ceramic" | "stone" | "marble" | "glass" | "wood" | "plywood" | "metal" | "plastic" | "rubber" | "linoleum" | "carpet" | "fabric" | "acoustic_panel" | "grass" | "dirt" | "gravel" | "snow" | "water";
        /** 바꾼 값 모두 지우고 프리셋으로 */
        reset?: boolean;
        /** 굴림 녹음 (되풀이) */
        roll_clip?: string;
        /** 긁힘 거칠기 — 0~1 */
        roughness?: number;
        /** 산란 — 0~1 */
        scattering?: number;
        /** 긁힘 녹음 (되풀이) */
        scrape_clip?: string;
        /** 두께 (m, 투과 계산) — 0.0001~10 */
        thickness?: number;
        /** 투과 손실 dB (옥타브 7칸) — 7개 */
        transmission_db?: number[];
        /** 단단함 (영률, Pa) — 1000~1000000000000 */
        young?: number;
      };
      /** 오려 내기 문턱 (바탕색 그림 알파가 이보다 작으면 안 그림, 0 끔) — 0~1 */
      alpha_cutoff?: number;
      /** 비침 (불투명, 오려 내기, 반투명) */
      alpha_mode?: "opaque" | "cutout" | "blend";
      /** 가림(AO) 그림 파일 (R 채널. 둘레 빛에만 곱함) */
      ao_map?: string;
      /** 가림 그림 세기 — 0~1 */
      ao_strength?: number;
      /** 바탕색 — 3개 */
      base_color?: [number, number, number];
      /** 바탕색 그림 파일 */
      base_map?: string;
      /** 빛 색 — 3개 */
      emissive?: [number, number, number];
      /** 빛 세기 — 0~100000 */
      emissive_strength?: number;
      /** 재질 */
      id: string;
      /** 굴절률 (유리 1.5, 물 1.33) — 1~2.5 */
      ior?: number;
      /** 금속도 (그림이 있으면 그 값에 곱함) — 0~1 */
      metallic?: number;
      /** 금속도 그림 파일 (B 채널) */
      metallic_map?: string;
      /** 이름 */
      name?: string;
      /** 법선 그림 파일 */
      normal_map?: string;
      /** 법선 세기 — 0~4 */
      normal_strength?: number;
      /** 불투명도 (반투명일 때 바탕색 그림 알파에 곱함. 불투명한 재질을 1보다 낮추면 반투명이 됨) — 0~1 */
      opacity?: number;
      /** 거칠기 (그림이 있으면 그 값에 곱함) — 0~1 */
      roughness?: number;
      /** 거칠기 그림 파일 (G 채널. glTF ORM·ARM처럼 묶은 그림이면 세 칸에 같은 파일) */
      roughness_map?: string;
      /** 얇은 유리 (창유리처럼 안 꺾임. 끄면 속이 찬 덩어리로 굴절) */
      thin?: boolean;
      /** 빛 투과 (유리: 0 불투명, 1 맑음. 지나간 빛에 바탕색을 곱함) — 0~1 */
      transmission?: number;
      /** 되풀이 (가로·세로) — 2개 */
      uv_scale?: [number, number];
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 재질 슬롯
   *
   * 메시 노드의 재질 슬롯 목록: 슬롯마다 이름, 삼각형 수, 입힌 재질 (없으면 메시 자체 색)
   *
   * MCP 도구 `material_slots` · 묶음 material · 읽기만
   */
  "material.slots": {
    args: {
      /** 노드 id (없으면 고른 것) — 1~ */
      id?: number;
    };
    result: {
      /** 노드 */
      id?: number;
      /** 재질 슬롯 */
      slots?: {
        /** 재질 id */
        material?: string;
        /** 재질 이름 */
        material_name?: string;
        /** 이름 */
        name?: string;
        /** 슬롯 번호 */
        slot?: number;
        /** 삼각형 */
        triangles?: number;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 재질 상태 읽기
   *
   * 모든 재질 값 (되돌리기용 날것). 폴더의 재질을 모두 읽어 둔다
   *
   * MCP 도구 `material_state` · 묶음 material · 읽기만
   */
  "material.state": {
    args: Record<string, never>;
    result: {
      /** 재질 값 원본 */
      materials?: unknown;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * AI가 바꾼 노드
   *
   * AI가 최근에 바꾼 노드 (뷰포트에 표시하는 것)
   *
   * MCP 도구 `mcp_activity` · 묶음 mcp · 읽기만
   */
  "mcp.activity": {
    args: {
      /** 0~3600, 기본 10 */
      seconds?: number;
    };
    result: {
      /** AI가 바꾼 노드 */
      nodes?: {
        /** 번호 */
        id?: number;
        /** 이름 */
        name?: string;
        /** 몇 초 전 */
        seconds_ago?: number;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * AI 요청 적용
   *
   * 기다리는 AI 요청을 적용한다 (사람만)
   *
   * MCP 도구 `mcp_approve` · 묶음 mcp · 사람만 (MCP 불가)
   */
  "mcp.approve": {
    args: {
      /** 1~ */
      id: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 기다리는 AI 요청
   *
   * 사람의 확인을 기다리는 AI 요청
   *
   * MCP 도구 `mcp_pending` · 묶음 mcp · 읽기만
   */
  "mcp.pending": {
    args: Record<string, never>;
    result: {
      /** 기다리는 요청 */
      pending?: {
        /** 입력 */
        args?: unknown;
        /** 명령 */
        command?: string;
        /** 요청 번호 */
        id?: number;
        /** 몇 초 전 */
        seconds_ago?: number;
        /** 제목 */
        title?: string;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * AI 요청 거절
   *
   * 기다리는 AI 요청을 버린다 (사람만)
   *
   * MCP 도구 `mcp_reject` · 묶음 mcp · 사람만 (MCP 불가)
   */
  "mcp.reject": {
    args: {
      /** 1~ */
      id: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * MCP 설정
   *
   * MCP를 켜고 끄거나, AI를 읽기 전용으로 두거나, AI 명령을 사람이 확인한 뒤 적용하게 한다 (사람만)
   *
   * MCP 도구 `mcp_set` · 묶음 mcp · 사람만 (MCP 불가)
   */
  "mcp.set": {
    args: {
      /** 확인 뒤 적용 */
      approval?: boolean;
      /** 켜기 */
      enabled?: boolean;
      /** 읽기만 */
      readonly?: boolean;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * MCP 상태
   *
   * MCP 서버 상태: 켜짐, 읽기 전용, 사람 확인, 연결 방식(localhost 전용), 기다리는 요청 수
   *
   * MCP 도구 `mcp_status` · 묶음 mcp · 읽기만
   */
  "mcp.status": {
    args: Record<string, never>;
    result: {
      /** 사람 확인 받기 */
      approval?: boolean;
      /** 부른 횟수 */
      calls?: number;
      /** 연결한 프로그램 */
      client?: string;
      /** 켜짐 */
      enabled?: boolean;
      /** 이 컴퓨터만 */
      localhost_only?: boolean;
      /** 기다리는 요청 */
      pending?: number;
      /** AI는 읽기만 */
      readonly?: boolean;
      /** 연결 방식 */
      transport?: string;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 거리 재기
   *
   * 두 자리 사이 거리를 잰다 (3D 뷰 거리 재기 M과 같다). 끝마다 월드 점(from·to) 또는 노드(from_id·to_id)를 준다. 노드는 at이 origin이면 피벗, center면 상자 가운데, bottom이면 바닥 가운데. 거리와 축마다 차이(m)
   *
   * MCP 도구 `measure_distance` · 묶음 view · 읽기만
   */
  "measure.distance": {
    args: {
      /** 노드의 어느 자리 — 기본 "origin" */
      at?: "origin" | "center" | "bottom";
      /** 시작 점 (월드) — 3개 */
      from?: [number, number, number];
      /** 시작 노드 — 1~ */
      from_id?: number;
      /** 끝 점 (월드) — 3개 */
      to?: [number, number, number];
      /** 끝 노드 — 1~ */
      to_id?: number;
    };
    result: {
      /** 축마다 차이(m) */
      delta?: number[];
      /** 거리(m) */
      distance?: number;
      /** 시작점 */
      from?: number[];
      /** 수평 거리(m) */
      horizontal?: number;
      /** 끝점 */
      to?: number[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 셀·재질로 묶기
   *
   * 같은 셀·같은 재질(색·그림)의 메시를 하나로 합쳐 그리기 횟수를 줄인다. 자식 없는 보이는 메시만, 원래 조각은 mesh.unmerge로 되돌린다. dry_run이면 계획만
   *
   * MCP 도구 `mesh_batch` · 묶음 mesh
   */
  "mesh.batch": {
    args: {
      /** 셀 (scope가 cell일 때) */
      cell?: string;
      /** 계획만 보기 — 기본 false */
      dry_run?: boolean;
      /** 이만큼 모여야 묶기 — 2~, 기본 2 */
      min?: number;
      /** 어디서 — 기본 "scene" */
      scope?: "scene" | "selection" | "cell";
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 면 떼어 내기
   *
   * 메시에서 고른 면(삼각형 번호)만 떼어 새 노드로 만든다. 나머지는 원래 노드에 남는다
   *
   * MCP 도구 `mesh_detach` · 묶음 mesh
   */
  "mesh.detach": {
    args: {
      /** 면(삼각형) 번호 */
      faces: number[];
      /** 노드 id (없으면 고른 것) — 1~ */
      id?: number;
      /** 새 노드 이름 */
      name?: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 메시 요소
   *
   * 요소 편집용 점·선·면 목록 (월드 좌표). 같은 자리 정점은 점 하나다. 번호는 mesh.edit.move·mesh.detach가 쓴다
   *
   * MCP 도구 `mesh_edit_elements` · 묶음 mesh · 읽기만
   */
  "mesh.edit.elements": {
    args: {
      /** 노드 id (없으면 고른 것) — 1~ */
      id?: number;
      /** 최대 개수 — 1~200000, 기본 20000 */
      limit?: number;
    };
    result: {
      /** 선 */
      edges?: unknown;
      /** 면 */
      faces?: unknown;
      /** 다 싣지 못함 */
      truncated?: boolean;
      /** 점 */
      vertices?: unknown;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 요소 옮기기
   *
   * 메시의 점·선·면(mesh.edit.elements 번호)을 offset(월드 m)만큼 옮긴다. 같은 자리 정점은 같이 움직인다
   *
   * MCP 도구 `mesh_edit_move` · 묶음 mesh
   */
  "mesh.edit.move": {
    args: {
      /** 번호 */
      elements: number[];
      /** 노드 id (없으면 고른 것) — 1~ */
      id?: number;
      /** 요소 (점·선·면) */
      mode: "vertex" | "edge" | "face";
      /** 옮길 거리(월드, m) — 3개, 단위 length */
      offset: [number, number, number];
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 법선 뒤집기
   *
   * 메시의 면 방향(법선)을 뒤집는다
   *
   * MCP 도구 `mesh_flip` · 묶음 mesh
   */
  "mesh.flip": {
    args: {
      ids?: number[];
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 메시 정보
   *
   * 메시 노드의 정점·삼각형·재질 슬롯·떨어진 덩어리 수, 합친 메시면 원래 조각 수
   *
   * MCP 도구 `mesh_info` · 묶음 mesh · 읽기만
   */
  "mesh.info": {
    args: {
      /** 노드 id (없으면 고른 것) — 1~ */
      id?: number;
    };
    result: {
      /** 메시 에셋 */
      asset?: string;
      /** 떨어진 덩어리 */
      loose_parts?: number;
      /** 재질 슬롯 이름 */
      materials?: string[];
      /** 합친 조각 */
      merged_parts?: number;
      /** 재질 슬롯 수 */
      slots?: number;
      /** 삼각형 */
      triangles?: number;
      /** 정점 */
      vertices?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * LOD 단계 만들기
   *
   * 메시를 줄인 LOD 단계를 만들고 바꿀 거리를 정한다 (노드 lod 성분). 단계마다 남는 삼각형 수를 돌려준다
   *
   * MCP 도구 `mesh_lod_generate` · 묶음 mesh
   */
  "mesh.lod.generate": {
    args: {
      ids?: number[];
      /** 단계 — 기본 [{"distance":30,"ratio":0.5},{"distance":80,"ratio":0.25}] */
      levels?: {
        /** 거리(m) — 0~100000 */
        distance: number;
        /** 삼각형 비율 — 0.001~1 */
        ratio: number;
      }[];
      /** LOD 단계 지우기 — 기본 false */
      remove?: boolean;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 메시 합치기
   *
   * 고른 메시 노드(아래 포함)를 메시 하나로 합친다. 재질은 슬롯으로 남고, 원래 조각 정보를 남겨 mesh.unmerge로 되돌린다
   *
   * MCP 도구 `mesh_merge` · 묶음 mesh
   */
  "mesh.merge": {
    args: {
      ids?: number[];
      /** 합친 노드 이름 */
      name?: string;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 메시 나누기
   *
   * 메시를 떨어진 덩어리마다(loose) 또는 재질 슬롯마다(material) 따로 노드로 나눈다. 첫 조각은 원래 노드에 남는다
   *
   * MCP 도구 `mesh_separate` · 묶음 mesh
   */
  "mesh.separate": {
    args: {
      /** 무엇으로 (떨어진 덩어리·재질) — 기본 "loose" */
      by?: "loose" | "material";
      ids?: number[];
      /** 같은 점으로 볼 거리(m) — 0~1, 기본 0.00001 */
      weld?: number;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 합친 것 풀기
   *
   * 합친 메시를 합치기 전의 노드들로 되돌린다 (합친 뒤 옮긴 만큼 같이 옮긴다)
   *
   * MCP 도구 `mesh_unmerge` · 묶음 mesh
   */
  "mesh.unmerge": {
    args: {
      ids?: number[];
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 표정 보기
   *
   * 메시에 든 표정의 이름과 지금 무게 (게임 중이면 게임이 정한 값)
   *
   * MCP 도구 `morph_info` · 묶음 anim · 읽기만
   */
  "morph.info": {
    args: {
      /** 표정이 있는 메시 노드나 그 위 (없으면 고른 노드) — 1~ */
      id?: number;
    };
    result: {
      /** 키가 들어갈 애니메이터 (없으면 0) */
      animator?: number;
      /** 메시 노드 */
      id?: number;
      /** 표정 */
      morphs?: {
        /** 이름 */
        name?: string;
        /** 무게 */
        value?: number;
        /** 움직이는 정점 */
        vertices?: number;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 표정 키 찍기
   *
   * 지금 표정을 키로 찍는다. 키를 찍는 클립의 재생 헤드 자리에 들어간다. names가 없으면 지금 0이 아니거나 클립에 이미 있는 표정 모두
   *
   * MCP 도구 `morph_key` · 묶음 anim
   */
  "morph.key": {
    args: {
      /** 표정이 있는 메시 노드나 그 위 (없으면 고른 노드) — 1~ */
      id?: number;
      /** 이 키에서 다음 키까지 — 기본 "ease" */
      interp?: "ease" | "linear";
      /** 표정 이름 */
      names?: string[];
    };
    result: {
      /** 클립 */
      clip?: number;
      /** 찍은 표정 */
      keys?: number;
      /** 시각(초) */
      time?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: false;
  };
  /**
   * 표정 정하기
   *
   * 표정의 무게를 정한다. 0이면 그대로, 1이면 다 바뀐 모양. weights로 여럿을 한 번에 바꾼다. reset을 켜면 적지 않은 것은 0이 된다
   *
   * MCP 도구 `morph_set` · 묶음 anim
   */
  "morph.set": {
    args: {
      /** 표정이 있는 메시 노드나 그 위 (없으면 고른 노드) — 1~ */
      id?: number;
      /** 나머지는 0으로 — 기본 false */
      reset?: boolean;
      /** 이름마다 무게 */
      weights: Record<string, number>;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 에이전트 보기
   *
   * 게임(플레이)에서 길을 따라 걷는 에이전트: 상태(idle·searching·moving·arrived·failed), 자리, 목표, 남은 길
   *
   * MCP 도구 `nav_agents` · 묶음 nav · 읽기만
   */
  "nav.agents": {
    args: Record<string, never>;
    result: {
      /** 에이전트 */
      agents?: {
        /** 자리 */
        feet?: unknown;
        /** 목표 */
        goal?: unknown;
        /** 노드 */
        id?: number;
        /** 남은 길 */
        path?: unknown;
        /** 빠르기(m/s) */
        speed?: number;
        /** 상태 */
        state?: string;
        /** 따라가는 노드 */
        "target?"?: number;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 칸 보기
   *
   * 한 점의 칸: walk(걸을 수 있음)·road(차도)·steep(너무 가파름)·blocked(막힘 또는 범위 밖)와 땅 높이
   *
   * MCP 도구 `nav_area` · 묶음 nav · 읽기만
   */
  "nav.area": {
    args: {
      /** x */
      x: number;
      /** z */
      z: number;
    };
    result: {
      /** 칸 종류 */
      area?: string;
      /** 땅 높이(m) */
      y?: number;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 길 찾기 다시 만들기
   *
   * 걸을 수 있는 곳을 지금 씬·도시에 맞춘다 (300·301). 보통은 바뀐 타일만 다시 재고, all이면 모두. rebuilt·kept로 몇 타일을 다시 쟀는지 알려 준다
   *
   * MCP 도구 `nav_build` · 묶음 nav
   */
  "nav.build": {
    args: {
      /** 모두 다시 — 기본 false */
      all?: boolean;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 길 찾기 상태
   *
   * 길 찾기 상태: 설정, 범위, 칸 통계, 차로 수, 돌려 보는 중이면 사람·차 수
   *
   * MCP 도구 `nav_info` · 묶음 nav · 읽기만
   */
  "nav.info": {
    args: Record<string, never>;
    result: {
      /** 차로 */
      lanes?: {
        /** 손으로 더한 것 */
        added?: number;
        /** 저절로 만든 것 */
        automatic?: number;
        /** 차로 수 */
        edges?: number;
        /** 끈 것 */
        off?: number;
        [key: string]: unknown;
      };
      /** 설정 노드 */
      node?: number;
      /** 범위(m) */
      range?: number[];
      /** 설정 */
      settings?: {
        /** 사람 키(m) */
        agent_height?: number;
        /** 사람 반지름(m) */
        agent_radius?: number;
        /** 칸 크기(m) */
        cell?: number;
        /** 오를 수 있는 기울기(도) */
        max_slope?: number;
        /** 오를 수 있는 턱(m) */
        max_step?: number;
        /** 범위(m) */
        size?: number;
        /** 도시 도로 쓰기 */
        use_city?: boolean;
        [key: string]: unknown;
      };
      /** 군중 */
      sim?: {
        /** 차 */
        cars?: number;
        /** 평균 차 빠르기(m/s) */
        mean_car_speed?: number;
        /** 사람 */
        people?: number;
        /** 돌고 있음 */
        running?: boolean;
        /** 멈춘 차 */
        stopped_cars?: number;
        /** 시각(초) */
        time?: number;
        [key: string]: unknown;
      };
      /** 칸 통계 */
      stats?: {
        /** 막힌 넓이(m²) */
        blocked_m2?: number;
        /** 그대로 둔 타일 */
        kept?: number;
        /** 걸린 시간(ms) */
        ms?: number;
        /** 다시 만든 타일 */
        rebuilt?: number;
        /** 없앤 타일 */
        removed?: number;
        /** 차도 넓이(m²) */
        road_m2?: number;
        /** 가파른 넓이(m²) */
        steep_m2?: number;
        /** 타일 */
        tiles?: number;
        /** 걷는 넓이(m²) */
        walk_m2?: number;
        [key: string]: unknown;
      };
      /** 걷는 길 연결 */
      walk_edges?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 차로 보기
   *
   * 차로 연결 목록 (302): 도시 도로에서 저절로 만든 방향 차로와 손으로 더한 것. key로 끄고 켜고 지운다. near {x, z, radius}로 가까운 것만, limit개까지
   *
   * MCP 도구 `nav_lanes` · 묶음 nav · 읽기만
   */
  "nav.lanes": {
    args: {
      /** 최대 개수 — 1~20000, 기본 500 */
      limit?: number;
      /** 가까운 것만 */
      near?: {
        /** 0~ */
        radius?: number;
        x?: number;
        z?: number;
        [key: string]: unknown;
      };
    };
    result: {
      /** 손으로 더한 것 */
      added?: number;
      /** 저절로 만든 것 */
      automatic?: number;
      /** 차로 수 */
      count?: number;
      /** 차로 */
      edges?: {
        /** 시작점 */
        a?: number[];
        /** 손으로 더함 */
        added?: boolean;
        /** 끝점 */
        b?: number[];
        /** 차로 키 */
        key?: string;
        /** 켜짐 */
        on?: boolean;
        /** 한쪽 길 */
        one_way?: boolean;
        [key: string]: unknown;
      }[];
      /** 끈 것 */
      off?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 차로 더하기
   *
   * 차로 연결을 손으로 더한다 (302): a에서 b로 (two_way면 양쪽). 끝점이 기존 노드 1.5 m 안이면 그 노드에 붙는다
   *
   * MCP 도구 `nav_lanes_add` · 묶음 nav
   */
  "nav.lanes.add": {
    args: {
      /** 시작 — 3개 */
      a: [number, number, number];
      /** 끝 — 3개 */
      b: [number, number, number];
      /** 양쪽 — 기본 false */
      two_way?: boolean;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 더한 차로 지우기
   *
   * 손으로 더한 차로를 지운다 (302). 저절로 만든 차로는 nav.lanes.set으로 끈다
   *
   * MCP 도구 `nav_lanes_remove` · 묶음 nav
   */
  "nav.lanes.remove": {
    args: {
      /** 차로 */
      keys: string[];
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 차로 손질 되돌리기
   *
   * 차로 손질을 모두 되돌린다 (302): 끈 차로를 켜고 더한 차로를 지운다
   *
   * MCP 도구 `nav_lanes_reset` · 묶음 nav
   */
  "nav.lanes.reset": {
    args: Record<string, never>;
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 차로 끄고 켜기
   *
   * 차로 연결을 끄거나 켠다 (302). keys는 nav.lanes의 key. 끈 차로로는 차가 들어가지 않는다
   *
   * MCP 도구 `nav_lanes_set` · 묶음 nav
   */
  "nav.lanes.set": {
    args: {
      /** 차로 */
      keys: string[];
      /** 켬 */
      on: boolean;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 길 찾기
   *
   * 두 점 사이 걷는 길을 찾는다 (300). 막힌 칸은 피하고 차도는 되도록 피한다 (avoid_road 거짓이면 그냥 지난다). 점은 [x, y, z] 또는 [x, z]. 찾은 길은 꺾이는 점 목록과 길이
   *
   * MCP 도구 `nav_path` · 묶음 nav · 읽기만
   */
  "nav.path": {
    args: {
      /** 차도 피하기 — 기본 true */
      avoid_road?: boolean;
      /** 출발 */
      from: number[];
      /** 도착 */
      to: number[];
    };
    result: {
      /** 길이(m) */
      length?: number;
      /** 꺾이는 점 */
      points?: unknown;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 길 찾기 설정
   *
   * 길 찾기 설정을 바꾼다 (300). 처음이면 '길 찾기' 노드를 만든다 (범위 가운데는 3D 커서). 준 칸만 바꾸고, 바꾼 뒤 칸을 다시 잰다 (바뀐 타일만). center는 [x, z], size는 범위 한 변(m)
   *
   * MCP 도구 `nav_set` · 묶음 nav
   */
  "nav.set": {
    args: {
      /** 사람 키(m) — 0.2~10 */
      agent_height?: number;
      /** 사람 반지름(m) — 0~5 */
      agent_radius?: number;
      /** 칸 크기(m) — 0.1~4 */
      cell?: number;
      /** 범위 가운데 (x, z) — 2개 */
      center?: [number, number];
      /** 오를 수 있는 기울기 — 0~10 */
      max_slope?: number;
      /** 넘는 턱 높이(m) — 0~5 */
      max_step?: number;
      /** 범위 한 변(m) — 8~2048 */
      size?: number;
      /** 도시 땅·도로·건물 쓰기 */
      use_city?: boolean;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 군중 상태
   *
   * 돌려 보는 군중: 사람·차 수, 멈춘 차, 평균 차 속도. agents면 각자 자리(최대 limit)
   *
   * MCP 도구 `nav_sim_info` · 묶음 nav · 읽기만
   */
  "nav.sim.info": {
    args: {
      /** 각자 자리 — 기본 false */
      agents?: boolean;
      /** 최대 — 1~5000, 기본 200 */
      limit?: number;
    };
    result: {
      /** 사람과 차 */
      agents?: {
        /** 종류 */
        kind?: string;
        /** 자리 */
        pos?: number[];
        /** 빠르기(m/s) */
        speed?: number;
        [key: string]: unknown;
      }[];
      /** 차 */
      cars?: number;
      /** 평균 차 빠르기(m/s) */
      mean_car_speed?: number;
      /** 사람 */
      people?: number;
      /** 돌고 있음 */
      running?: boolean;
      /** 멈춘 차 */
      stopped_cars?: number;
      /** 시각(초) */
      time?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 군중 돌려 보기
   *
   * 에디터 안에서 사람과 차를 돌려 본다 (303). 사람은 보도(없으면 걸을 수 있는 칸)를, 차는 켜진 차로를 따라 다닌다. 기록에 남지 않고 씬을 바꾸지 않는다. 같은 seed면 같게 움직인다
   *
   * MCP 도구 `nav_sim_start` · 묶음 nav
   */
  "nav.sim.start": {
    args: {
      /** 차 — 0~2000, 기본 40 */
      cars?: number;
      /** 사람 — 0~5000, 기본 100 */
      people?: number;
      /** 씨앗 — 0~4294967295, 기본 1 */
      seed?: number;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 군중 앞으로
   *
   * 돌려 보는 군중을 seconds초 앞으로 (0.05초씩). 에이전트 MCP나 테스트가 프레임 없이 돌릴 때
   *
   * MCP 도구 `nav_sim_step` · 묶음 nav
   */
  "nav.sim.step": {
    args: {
      /** 초 — 0~600, 기본 1 */
      seconds?: number;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 군중 멈추기
   *
   * 군중 돌려 보기를 멈추고 사람·차를 치운다 (303)
   *
   * MCP 도구 `nav_sim_stop` · 묶음 nav
   */
  "nav.sim.stop": {
    args: Record<string, never>;
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 연결 상태
   *
   * 방과 연결의 모습: 상태, 방 번호, 사람들, 주고받은 양
   *
   * MCP 도구 `net_info` · 묶음 net · 읽기만
   */
  "net.info": {
    args: Record<string, never>;
    result: {
      /** 끊긴 까닭 */
      error?: string;
      /** 내 번호 (방장 0) */
      me?: number;
      /** 다른 사람 */
      peers?: number[];
      /** 상태 */
      phase?: "off" | "opening" | "host" | "guest";
      /** 받은 글 */
      received?: number;
      /** 받은 바이트 */
      received_bytes?: number;
      /** 방 번호 */
      room?: string;
      /** 보낸 글 */
      sent?: number;
      /** 보낸 바이트 */
      sent_bytes?: number;
      /** 흉내 */
      sim?: {
        /** 들쭉날쭉 (ms) — 0~2000 */
        jitter?: number;
        /** 늦음 (ms) — 0~2000 */
        latency?: number;
        /** 잃음 (%) — 0~50 */
        loss?: number;
        [key: string]: unknown;
      };
      /** 서버 주소 — 기본 "" */
      url?: string;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 글 바꾸기
   *
   * 앱의 페이지가 연 웹소켓과 글을 바꾼다
   *
   * MCP 도구 `net_pump` · 묶음 net · 사람만 (MCP 불가)
   */
  "net.pump": {
    args: {
      /** 들어온 일 */
      in?: string[][];
    };
    result: {
      /** 닫기 */
      close?: boolean;
      /** 첫 글 */
      hello?: string;
      /** 연결을 쓰는 중 */
      on?: boolean;
      /** 열 주소 */
      open?: string;
      /** 보낼 글 */
      send?: string[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: false;
  };
  /**
   * 게임 서버
   *
   * 이 프로젝트의 게임 서버(중계) 주소
   *
   * MCP 도구 `net_server_get` · 묶음 net · 읽기만
   */
  "net.server.get": {
    args: Record<string, never>;
    result: {
      /** 서버 주소 — 기본 "" */
      url?: string;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 게임 서버 정하기
   *
   * 게임 서버(중계) 주소를 정한다. 게임은 이 서버에만 연결한다. 사람만 할 수 있다
   *
   * MCP 도구 `net_server_set` · 묶음 net · 사람만 (MCP 불가)
   */
  "net.server.set": {
    args: {
      /** 서버 주소 — 기본 "" */
      url?: string;
    };
    result: {
      /** 서버 주소 — 기본 "" */
      url?: string;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: false;
  };
  /**
   * 느린 연결 흉내
   *
   * 느린 연결을 흉내 낸다: 이 컴퓨터에 들어오는 글을 늦춘다. 잃은 글은 웹소켓처럼 다시 와서 뒤의 글까지 늦어진다. 저장하지 않는다
   *
   * MCP 도구 `net_sim_set` · 묶음 net
   */
  "net.sim.set": {
    args: {
      /** 들쭉날쭉 (ms) — 0~2000 */
      jitter?: number;
      /** 늦음 (ms) — 0~2000 */
      latency?: number;
      /** 잃음 (%) — 0~50 */
      loss?: number;
    };
    result: {
      /** 들쭉날쭉 (ms) — 0~2000 */
      jitter?: number;
      /** 늦음 (ms) — 0~2000 */
      latency?: number;
      /** 잃음 (%) — 0~50 */
      loss?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: false;
  };
  /**
   * 숨기기
   *
   * 노드를 숨기거나 다시 보인다 (H). hidden이 없으면 첫 노드의 반대로. 숨긴 노드는 고르기에서도 빠진다
   *
   * MCP 도구 `node_hide` · 묶음 outliner
   */
  "node.hide": {
    args: {
      /** 숨김 */
      hidden?: boolean;
      ids?: number[];
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 잠그기
   *
   * 노드를 잠그거나 푼다. 잠긴 노드는 골라지지만 옮기거나 지울 수 없다. locked가 없으면 첫 노드의 반대로
   *
   * MCP 도구 `node_lock` · 묶음 outliner
   */
  "node.lock": {
    args: {
      ids?: number[];
      /** 잠금 */
      locked?: boolean;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 클릭으로 고르기
   *
   * 3D 뷰에서 클릭으로 골라지게 하거나 안 되게 한다 (보이기는 그대로, 아웃라이너에서는 골라짐)
   *
   * MCP 도구 `node_pickable` · 묶음 outliner
   */
  "node.pickable": {
    args: {
      ids?: number[];
      /** 클릭으로 골라짐 */
      pickable?: boolean;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 편집 상태 보기
   *
   * 노드의 숨김·잠금·클릭·레이어 상태 (조상과 레이어까지 따진 것과 자기 것)
   *
   * MCP 도구 `node_state` · 묶음 outliner · 읽기만
   */
  "node.state": {
    args: {
      ids?: number[];
    };
    result: {
      /** 노드 */
      nodes?: {
        /** 숨김 */
        hidden?: boolean;
        /** 번호 */
        id?: number;
        /** 레이어 */
        layer?: string;
        /** 잠금 */
        locked?: boolean;
        /** 자기 값 */
        own?: {
          /** 숨김 */
          hidden?: boolean;
          /** 레이어 */
          layer?: string;
          /** 잠금 */
          locked?: boolean;
          /** 클릭 안 됨 */
          unpickable?: boolean;
          [key: string]: unknown;
        };
        /** 클릭 안 됨 */
        unpickable?: boolean;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 모두 보이기
   *
   * 지금 씬에서 숨긴 노드를 모두 다시 보인다 (Alt+H)
   *
   * MCP 도구 `node_unhide_all` · 묶음 outliner
   */
  "node.unhide.all": {
    args: Record<string, never>;
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 명령 찾기
   *
   * 명령을 이름으로 찾는다 (명령 팔레트, Ctrl+K). 제목·명령 이름·설명에서 찾는다
   *
   * MCP 도구 `palette_search` · 묶음 ui · 읽기만
   */
  "palette.search": {
    args: {
      /** 1~200, 기본 30 */
      limit?: number;
      query?: string;
    };
    result: {
      /** 명령 */
      commands?: {
        /** 설명 */
        description?: string;
        /** 단축키 */
        keys?: string[];
        /** 명령 */
        name?: string;
        /** 입력이 필요함 */
        needs_args?: boolean;
        /** 읽기만 */
        readonly?: boolean;
        /** 제목 */
        title?: string;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 입자 한꺼번에 내기
   *
   * 방출기(ids, 없으면 고른 것)에서 다음 프레임에 입자를 한꺼번에 더 낸다 (최대 수까지). 되돌리기 기록에 남지 않는다
   *
   * MCP 도구 `particles_burst` · 묶음 particles
   */
  "particles.burst": {
    args: {
      /** 수 — 1~65536, 기본 100 */
      count?: number;
      ids?: number[];
    };
    result: {
      /** 번호 목록 */
      ids?: number[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: false;
  };
  /**
   * 입자 정보
   *
   * 씬의 입자 방출기 목록: id, 이름, 미리 설정, 내는 중인지, 1초 수, 수명, 최대 수, 산 입자 어림(1초 수 × 수명, 최대 수까지), GPU 버퍼 크기(최대 수 × 48바이트)와 합계
   *
   * MCP 도구 `particles_info` · 묶음 particles · 읽기만
   */
  "particles.info": {
    args: Record<string, never>;
    result: {
      /** 개수 */
      count: number;
      /** 지금 그린 것 */
      drawn?: {
        /** 메모리(바이트) */
        bytes?: number;
        /** 자리 수 */
        capacity?: number;
        /** 장면에 부딪히는 방출기 수 */
        colliding?: number;
        /** 방출기 */
        emitters?: number;
        /** 그림자를 드리운 연기 방출기 수 */
        smoke_shadows?: number;
        /** 새로 생긴 수 */
        spawned?: number;
        [key: string]: unknown;
      };
      /** 방출기 */
      emitters: {
        /** 섞는 방식 */
        blend?: string;
        /** 내뿜는 중 */
        emitting?: boolean;
        /** 입자 수(어림) */
        estimate?: number;
        /** 번호 */
        id?: number;
        /** 수명(초) */
        lifetime?: number;
        /** 최대 입자 */
        max_particles?: number;
        /** 이름 */
        name?: string;
        /** 위치 */
        position?: number[];
        /** 미리 설정 */
        preset?: string;
        /** 1초에 내뿜는 수 */
        rate?: number;
        [key: string]: unknown;
      }[];
      /** GPU 메모리(바이트) */
      gpu_bytes: number;
      /** 입자 수(어림) */
      particles_estimate: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 입자 미리 설정
   *
   * 노드(ids, 없으면 고른 것)의 입자 방출기를 미리 설정 값으로 바꾼다. 방출기가 없으면 붙인다. smoke 연기, fire 불, sparks 불꽃(땅에 튐), dust 먼지(상자), steam 김, fountain 분수, leaves 낙엽, embers 불티. 켜짐 여부는 그대로 둔다
   *
   * MCP 도구 `particles_preset` · 묶음 particles
   */
  "particles.preset": {
    args: {
      ids?: number[];
      /** 미리 설정 */
      name: "smoke" | "fire" | "sparks" | "dust" | "steam" | "fountain" | "leaves" | "embers";
    };
    result: {
      /** 번호 목록 */
      ids?: number[];
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 입자 미리 설정 목록
   *
   * 입자 미리 설정 목록과 각 값 (particle_emitter 컴포넌트 값 모양)
   *
   * MCP 도구 `particles_presets` · 묶음 particles · 읽기만
   */
  "particles.presets": {
    args: Record<string, never>;
    result: {
      /** 미리 설정 */
      presets: {
        /** 이름 */
        name?: string;
        /** 제목 */
        title?: string;
        /** 값 */
        value?: Record<string, unknown>;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 입자 처음부터
   *
   * 방출기(ids, 없으면 씬의 모두)의 산 입자를 지우고 처음부터 낸다. 되돌리기 기록에 남지 않는다
   *
   * MCP 도구 `particles_restart` · 묶음 particles
   */
  "particles.restart": {
    args: {
      ids?: number[];
    };
    result: {
      /** 번호 목록 */
      ids?: number[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: false;
  };
  /**
   * 프레임 시간
   *
   * 최근 프레임 시간(ms)과 예산: 평균·최대·95%·예산을 넘은 프레임 수. count는 최근 몇 개(기본 모두)
   *
   * MCP 도구 `perf_frames` · 묶음 view · 읽기만
   */
  "perf.frames": {
    args: {
      /** 최근 몇 개 — 1~240 */
      count?: number;
    };
    result: {
      /** 평균(ms) */
      avg_ms?: number;
      /** 예산(ms) */
      budget_ms?: number;
      /** 초당 프레임 */
      fps?: number;
      /** 프레임 시간(ms) */
      frames?: number[];
      /** 최대(ms) */
      max_ms?: number;
      /** 예산 넘은 프레임 */
      over?: number;
      /** 느린 5% 기준(ms) */
      p95_ms?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * GPU 패스 시간
   *
   * 패스 이름마다 GPU 시간(ms, 부드럽게 한 값). 장치가 못 재면 supported가 거짓
   *
   * MCP 도구 `perf_gpu` · 묶음 view · 읽기만
   */
  "perf.gpu": {
    args: Record<string, never>;
    result: {
      /** 패스 */
      passes?: {
        /** 걸린 시간(ms) */
        ms?: number;
        /** 이름 */
        name?: string;
        [key: string]: unknown;
      }[];
      /** 잴 수 있음 */
      supported?: boolean;
      /** 모두(ms) */
      total_ms?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 메모리와 예산
   *
   * 메모리와 예산: GPU에 올린 재질 그림·노드 메시·도시 칸·합친 메시(바이트, MB), 장치에 잡힌 모두(device: 화면 그림·그림자 지도까지), 메시 에셋(CPU), 셀마다 삼각형·메모리·예산 넘음 (메모리 큰 순, sort=triangles면 삼각형 순). GPU 값은 지난 프레임 것 (머리 없는 실행은 0)
   *
   * MCP 도구 `perf_memory` · 묶음 view · 읽기만
   */
  "perf.memory": {
    args: {
      /** 셀 몇 개까지 — 1~10000, 기본 20 */
      limit?: number;
      /** 셀 순서 — 기본 "bytes" */
      sort?: "bytes" | "triangles";
    };
    result: {
      /** 예산 */
      budgets?: {
        /** 셀 메모리(MB) */
        cell_mb?: number;
        /** 셀 삼각형 */
        cell_triangles?: number;
        /** 모양(MB) */
        geometry_mb?: number;
        /** 그림(MB) */
        textures_mb?: number;
        [key: string]: unknown;
      };
      /** 셀 */
      cells?: {
        /** 셀 */
        cell?: number[];
        /** 도시(MB) */
        city_mb?: number;
        /** 메모리(MB) */
        mb?: number;
        /** 노드 수 */
        nodes?: number;
        /** 노드(MB) */
        nodes_mb?: number;
        /** 예산 넘음 */
        over_budget?: boolean;
        /** 상태 */
        state?: string;
        /** 삼각형 */
        triangles?: number;
        [key: string]: unknown;
      }[];
      /** 셀 메모리(MB) */
      cells_mb?: number;
      /** 예산 넘은 셀 */
      cells_over?: number;
      /** 모든 셀 */
      cells_total?: number;
      /** GPU 메모리 */
      gpu?: {
        /** 도시 */
        city?: {
          /** 메모리(바이트) */
          bytes?: number;
          /** 메모리(MB) */
          mb?: number;
          [key: string]: unknown;
        };
        /** 장치에 잡힌 모두 */
        device?: {
          /** 버퍼 */
          buffers?: {
            /** 메모리(바이트) */
            bytes?: number;
            /** 개수 */
            count?: number;
            /** 메모리(MB) */
            mb?: number;
            [key: string]: unknown;
          };
          /** 모두(MB) */
          mb?: number;
          /** 텍스처 */
          textures?: {
            /** 메모리(바이트) */
            bytes?: number;
            /** 개수 */
            count?: number;
            /** 메모리(MB) */
            mb?: number;
            [key: string]: unknown;
          };
          [key: string]: unknown;
        };
        /** 모양 전체 */
        geometry?: {
          /** 메모리(바이트) */
          bytes?: number;
          /** 메모리(MB) */
          mb?: number;
          [key: string]: unknown;
        };
        /** 합친 메시 */
        hlod?: {
          /** 메모리(바이트) */
          bytes?: number;
          /** 메모리(MB) */
          mb?: number;
          [key: string]: unknown;
        };
        /** 노드 메시 */
        meshes?: {
          /** 메모리(바이트) */
          bytes?: number;
          /** 개수 */
          count?: number;
          /** 메모리(MB) */
          mb?: number;
          [key: string]: unknown;
        };
        /** 재질 그림 */
        textures?: {
          /** 메모리(바이트) */
          bytes?: number;
          /** 개수 */
          count?: number;
          /** 메모리(MB) */
          mb?: number;
          [key: string]: unknown;
        };
        /** 모두(MB) */
        total_mb?: number;
        [key: string]: unknown;
      };
      /** 메시 에셋(CPU) */
      mesh_assets?: {
        /** 메모리(바이트) */
        bytes?: number;
        /** 개수 */
        count?: number;
        /** 메모리(MB) */
        mb?: number;
        [key: string]: unknown;
      };
      /** 예산 넘음 */
      over?: {
        /** 모양 */
        geometry?: boolean;
        /** 그림 */
        textures?: boolean;
        [key: string]: unknown;
      };
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 플러그인별 시간
   *
   * 플러그인마다 시간: 명령 CPU 시간(ms·호출 수), 메시지 받기 CPU 시간(ms·메시지 수), GPU 패스 시간(ms). reset이면 CPU 누적을 0으로
   *
   * MCP 도구 `perf_plugins` · 묶음 view · 읽기만
   */
  "perf.plugins": {
    args: {
      /** 누적을 0으로 */
      reset?: boolean;
    };
    result: {
      /** GPU 시간을 잴 수 있음 */
      gpu_supported?: boolean;
      /** 플러그인 */
      plugins?: {
        /** 명령 부른 횟수 */
        calls?: number;
        /** 명령(ms) */
        command_ms?: number;
        /** CPU(ms) */
        cpu_ms?: number;
        /** GPU(ms) */
        gpu_ms?: number;
        /** 메시지(ms) */
        message_ms?: number;
        /** 받은 메시지 */
        messages?: number;
        /** 플러그인 */
        plugin?: string;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 초당 프레임
   *
   * 지난 0.5초의 초당 프레임(엔진이 끝까지 그린 것만)과 프레임·CPU·GPU 시간. uncapped가 거짓이면 화면 주사율에 묶인 값이라 최대가 아니다. fps가 0이면 아직 재는 중
   *
   * MCP 도구 `perf_rate` · 묶음 view · 읽기만
   */
  "perf.rate": {
    args: Record<string, never>;
    result: {
      /** 제한을 풀 수 있음 */
      can_uncap?: boolean;
      /** CPU(ms) */
      cpu_ms?: number;
      /** 초당 프레임 */
      fps?: number;
      /** 프레임 시간(ms) */
      frame_ms?: number;
      /** GPU(ms) */
      gpu_ms?: number;
      /** GPU 시간을 잴 수 있음 */
      gpu_supported?: boolean;
      /** 제한을 풀었음 */
      uncapped?: boolean;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 느린 명령
   *
   * 화면을 오래(500 ms 이상) 막은 명령: 이름, 걸린 시간(ms), 몇 초 전. 최근 64개까지, 새것부터
   *
   * MCP 도구 `perf_slow` · 묶음 view · 읽기만
   */
  "perf.slow": {
    args: Record<string, never>;
    result: {
      /** 느린 명령(새것부터) */
      commands?: {
        /** 몇 초 전 */
        ago_s?: number;
        /** 걸린 시간(ms) */
        ms?: number;
        /** 명령 */
        name?: string;
        [key: string]: unknown;
      }[];
      /** 느리다고 보는 시간(ms) */
      threshold_ms?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 화면 통계
   *
   * 화면 통계: 프레임 시간, 그리기 호출, 정점·삼각형, 노드(보이는 것·모두), 컬링, 셀 스트리밍(올라온·기다리는 셀, 올린 도시 칸 수와 시간), 3D 뷰 크기
   *
   * MCP 도구 `perf_stats` · 묶음 view · 읽기만
   */
  "perf.stats": {
    args: Record<string, never>;
    result: {
      /** 컬링 */
      culling?: {
        /** 켜짐 */
        enabled?: boolean;
        /** 화면 밖 */
        frustum?: number;
        /** 가려짐 */
        occluded?: number;
        /** 가리개 */
        occluders?: number;
        /** 살펴본 것 */
        tested?: number;
        [key: string]: unknown;
      };
      /** 그리기 호출 */
      draw_calls?: number;
      /** 초당 프레임 */
      fps?: number;
      /** 프레임 시간(ms) */
      frame_ms?: number;
      /** 모든 노드 */
      nodes?: number;
      /** 씬 */
      scene?: string;
      /** 셀 스트리밍 */
      streaming?: {
        /** 모든 셀 */
        cells?: number;
        /** 올라온 셀 */
        loaded?: number;
        /** 기다리는 셀 */
        queued?: number;
        /** 올린 시간(ms) */
        upload_ms?: number;
        /** 올린 도시 칸 */
        uploaded?: number;
        [key: string]: unknown;
      };
      /** 삼각형 */
      triangles?: number;
      /** 정점 */
      vertices?: number;
      /** 3D 뷰 크기(픽셀) */
      view?: number[];
      /** 보이는 노드 */
      visible_nodes?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 프레임 제한 풀기
   *
   * 최대 FPS 재기: 켜면 화면 주사율을 기다리지 않고 쉬지 않고 그린다. 게임 빠르기는 그대로다. 전기와 열이 늘어 이번 실행에만 켜지고 저장하지 않는다. 잰 값은 perf.rate. 제한을 풀 수 없는 실행(창 없는 MCP, prism_viewer 창)에서는 켜지지 않고 까닭을 알린다
   *
   * MCP 도구 `perf_uncap` · 묶음 view
   */
  "perf.uncap": {
    args: {
      /** 제한 풀기 */
      on: boolean;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 충돌체 맞추기
   *
   * 고른 노드의 충돌체를 메시에 맞춘다 (316): box는 감싸는 상자, sphere는 감싸는 구, convex는 메시 점의 볼록 껍질, mesh는 삼각형 그대로(움직이지 않는 몸체만, 움직이면 볼록). collider 컴포넌트를 새로 채운다 (가운데·크기는 노드 안 좌표)
   *
   * MCP 도구 `physics_collider_fit` · 묶음 physics
   */
  "physics.collider.fit": {
    args: {
      ids?: number[];
      /** 모양 — 기본 "box" */
      shape?: "box" | "sphere" | "convex" | "mesh";
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 물리 설정 원본 읽기
   *
   * 지금 씬의 물리 설정 원본 (되돌리기용 날것). 없으면 physics는 null
   *
   * MCP 도구 `physics_get` · 묶음 physics · 읽기만
   */
  "physics.get": {
    args: Record<string, never>;
    result: {
      /** 물리 설정 원본 */
      physics?: unknown;
      /** 씬 */
      scene?: string;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 물리 상태
   *
   * 물리 몸체 상태 (315·319): ids를 주면 그 노드, 없으면 고른 것(없으면 모두, 200개까지). 몸체마다 종류(dynamic·kinematic·static), 실제 모양과 월드 가운데·반 크기·반지름·껍질 점 수, 무게·마찰·튀기, 플레이 중이면 속도·잠. 씬 전체 몸체 수, 플레이 중이면 접촉 수
   *
   * MCP 도구 `physics_info` · 묶음 physics · 읽기만
   */
  "physics.info": {
    args: {
      ids?: number[];
    };
    result: {
      /** 깨어 있음 */
      awake?: number;
      /** 몸체 */
      bodies?: {
        /** 고른 모양 */
        asked_shape?: string;
        /** 튀기 */
        bounce?: number;
        /** 감싼 상자 위 */
        bounds_hi?: number[];
        /** 감싼 상자 아래 */
        bounds_lo?: number[];
        /** 가운데 */
        center?: number[];
        /** 껍질 면 수 */
        faces?: number;
        /** 메시에 맞춤 */
        fitted?: boolean;
        /** 마찰 */
        friction?: number;
        /** 반 크기(m) */
        half?: number[];
        /** 번호 */
        id?: number;
        /** 종류 */
        kind?: string;
        /** 무게(kg) */
        mass?: number;
        /** 이름 */
        name?: string;
        /** 껍질 점 수 */
        points?: number;
        /** 반지름(m) */
        radius?: number;
        /** 실제 모양 */
        shape?: string;
        /** 잠듦 */
        sleeping?: boolean;
        /** 삼각형 */
        triangles?: number;
        /** 속도(m/s) */
        velocity?: number[];
        [key: string]: unknown;
      }[];
      /** 닿은 곳 */
      contacts?: number;
      /** 움직이는 몸체 */
      dynamic?: number;
      /** 관절 */
      joints?: {
        /** 매인 몸체 */
        a?: number;
        /** 상대 몸체(0이면 월드) */
        b?: number;
        /** 끊어짐 */
        broken?: boolean;
        /** 붙드는 힘(N) */
        force?: number;
        /** 번호 */
        id?: number;
        /** 이름 */
        name?: string;
        /** 이어짐 */
        ok?: boolean;
        /** 종류 */
        type?: string;
        /** 지금 값(도나 m) */
        value?: number;
        [key: string]: unknown;
      }[];
      /** 스스로 가는 몸체 */
      kinematic?: number;
      /** 플레이 중 */
      playing?: boolean;
      /** 충돌체 보이기 */
      show_colliders?: boolean;
      /** 잠듦 */
      sleeping?: number;
      /** 멈춘 몸체 */
      static?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 관절로 잇기
   *
   * 고른 두 몸체 사이에 관절을 놓는다. 첫 노드 아래에 빈 노드 '관절'을 만들고 joint 컴포넌트를 붙인다. 하나만 고르면 월드에 맨다. 자리는 at(월드), 없으면 둘의 가운데(하나면 그 노드의 자리). 자세한 값은 joint 컴포넌트에서 고친다
   *
   * MCP 도구 `physics_joint_connect` · 묶음 physics
   */
  "physics.joint.connect": {
    args: {
      /** 자리 (월드, m) — 3개, 단위 length */
      at?: [number, number, number];
      /** 축 (월드) — 3개, 기본 [0,1,0] */
      axis?: [number, number, number];
      /** 이을 노드 (하나나 둘) */
      ids?: number[];
      /** 종류 (경첩·공·고정·미끄럼·스프링) — 기본 "hinge" */
      type?: "hinge" | "ball" | "fixed" | "slider" | "spring";
    };
    result: {
      /** 매인 몸체 */
      a?: number;
      /** 상대 몸체 (0이면 월드) */
      b?: number;
      /** 만든 관절 노드 */
      id?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: false;
  };
  /**
   * 충돌 층 더하기
   *
   * 충돌 층을 더한다 (31개까지). 노드의 collider.layer에 이름을 적으면 그 층이 된다. 새 층은 모두와 부딪힌다
   *
   * MCP 도구 `physics_layer_add` · 묶음 physics
   */
  "physics.layer.add": {
    args: {
      /** 이름 */
      name: string;
    };
    result: {
      /** 층 이름 (맨 앞은 늘 있는 기본) */
      layers?: string[];
      /** 부딪히지 않는 짝 */
      off?: string[][];
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 충돌 층 목록
   *
   * 충돌 층의 이름과 서로 부딪히지 않는 짝
   *
   * MCP 도구 `physics_layer_list` · 묶음 physics · 읽기만
   */
  "physics.layer.list": {
    args: Record<string, never>;
    result: {
      /** 층 이름 (맨 앞은 늘 있는 기본) */
      layers?: string[];
      /** 부딪히지 않는 짝 */
      off?: string[][];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 충돌 층 짝
   *
   * 두 충돌 층이 서로 부딪힐지 정한다 (같은 층끼리도 된다). 광선과 모양 질의는 층을 직접 고르므로 바뀌지 않는다
   *
   * MCP 도구 `physics_layer_pair` · 묶음 physics
   */
  "physics.layer.pair": {
    args: {
      /** 층 — 기본 "기본" */
      a: string;
      /** 다른 층 — 기본 "기본" */
      b: string;
      /** 부딪힘 — 기본 true */
      collide: boolean;
    };
    result: {
      /** 층 이름 (맨 앞은 늘 있는 기본) */
      layers?: string[];
      /** 부딪히지 않는 짝 */
      off?: string[][];
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 충돌 층 없애기
   *
   * 충돌 층을 없앤다. 그 층이던 노드는 기본 층으로 다룬다
   *
   * MCP 도구 `physics_layer_remove` · 묶음 physics
   */
  "physics.layer.remove": {
    args: {
      /** 이름 */
      name: string;
    };
    result: {
      /** 층 이름 (맨 앞은 늘 있는 기본) */
      layers?: string[];
      /** 부딪히지 않는 짝 */
      off?: string[][];
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 물리 설정 원본 쓰기
   *
   * 씬의 물리 설정 원본을 통째로 쓴다 (되돌리기용 날것, 기록 안 함). physics가 null이면 기본값으로
   *
   * MCP 도구 `physics_put` · 묶음 physics
   */
  "physics.put": {
    args: {
      physics: unknown;
      scene: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 모양으로 찾기
   *
   * 모양이 겹치거나 쓸면서 닿는 몸체를 찾는다 (편집 중에는 씬의 몸체, 플레이 중에는 움직인 자리 그대로). motion이 없으면 겹친 것, 있으면 그만큼 옮기며 닿는 것을 가까운 차례로. node가 0이면 땅이나 건물. 스크립트는 physics.overlapSphere, sweepSphere 같은 것을 쓴다
   *
   * MCP 도구 `physics_query` · 묶음 physics · 읽기만
   */
  "physics.query": {
    args: {
      /** 모두 (끄면 처음 것만) — 기본 true */
      all?: boolean;
      /** 가운데 (캡슐은 한 끝, 광선은 시작점) — 3개 */
      at: [number, number, number];
      /** 지나갈 노드 — 0~, 기본 0 */
      ignore?: number;
      /** 볼 충돌 층 (없으면 모두) */
      layers?: string[];
      /** 옮기는 거리 (m) — 3개, 기본 [0,0,0] */
      motion?: [number, number, number];
      /** 반지름 (m) — ~10000, 기본 0.5 */
      radius?: number;
      /** 상자 돌림 (도) — 3개, 기본 [0,0,0] */
      rotation?: [number, number, number];
      /** 모양 (구, 상자, 캡슐, 광선) — 기본 "sphere" */
      shape: "sphere" | "box" | "capsule" | "ray";
      /** 상자 크기 (m) — 3개, 기본 [1,1,1] */
      size?: [number, number, number];
      /** 캡슐의 다른 끝 — 3개 */
      to?: [number, number, number];
      /** 트리거도 — 기본 false */
      triggers?: boolean;
    };
    result: {
      /** 찾은 수 */
      count?: number;
      /** 가까운 차례 */
      hits?: {
        /** 간 거리 (m) */
        distance?: number;
        /** 이름 */
        name?: string;
        /** 노드 */
        node?: number;
        /** 면 방향 */
        normal?: number[];
        /** 닿은 자리 */
        point?: number[];
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 광선 쏘기
   *
   * 광선을 쏴 처음 맞는 몸체를 찾는다 (편집 중에는 씬의 몸체, 플레이 중에는 움직인 자리 그대로). node가 0이면 땅이나 건물. ignore 노드와 그 아래는 지나간다
   *
   * MCP 도구 `physics_raycast` · 묶음 physics · 읽기만
   */
  "physics.raycast": {
    args: {
      /** 방향 — 3개 */
      direction: [number, number, number];
      /** 닿는 거리 (m) — ~100000, 기본 1000 */
      distance?: number;
      /** 시작점 (m) — 3개 */
      from: [number, number, number];
      /** 지나갈 노드 — 0~, 기본 0 */
      ignore?: number;
    };
    result: {
      /** 거리 (m) */
      distance?: number;
      /** 맞음 */
      hit?: boolean;
      /** 이름 */
      name?: string;
      /** 맞은 노드 */
      node?: number;
      /** 면 방향 */
      normal?: number[];
      /** 맞은 자리 */
      point?: number[];
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 칠해 놓기
   *
   * 붓 한 획으로 나무(tree)·덤불(bush)·바위(rock)·상자(box)나 고른 노드(node)를 땅 위에 밀도대로 놓는다. 자리는 세상에 고정된 흔들린 격자라 같은 곳을 다시 칠하면 빈자리만 채운다. erase는 획 반경 안의 칠해 놓은 것(같은 붓만, all이면 모두)을 지운다
   *
   * MCP 도구 `place_paint` · 묶음 terrain
   */
  "place.paint": {
    args: {
      /** 지우개가 붓 종류를 가리지 않는다 — 기본 false */
      all?: boolean;
      /** 밀도 (100m²마다 개수) — 0.01~100, 기본 4 */
      density?: number;
      /** 지우개 — 기본 false */
      erase?: boolean;
      /** 놓을 노드 id (source가 node일 때) — 0~, 기본 0 */
      node?: number;
      /** 점 [x, z] */
      pts: [number, number][];
      /** 반경(m) — 0.5~200, 기본 8 */
      radius?: number;
      /** 제자리에서 아무렇게나 돌리기 — 기본 true */
      rotate?: boolean;
      /** 크기 흔들기 — 0~0.9, 기본 0.25 */
      scale_jitter?: number;
      /** 씨앗 — 0~2147483647, 기본 1 */
      seed?: number;
      /** 놓을 것 — 기본 "tree" */
      source?: "tree" | "bush" | "rock" | "box" | "node";
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 플레이에서 바뀐 것
   *
   * 플레이를 시작한 뒤 바뀐 노드 (411): kind changed·added·removed, 바뀐 것(name, parent, 컴포넌트 이름), 시뮬레이션이 옮겼는지(by_play), 플레이 중 고쳤는지(by_edit)
   *
   * MCP 도구 `play_changes` · 묶음 play · 읽기만
   */
  "play.changes": {
    args: Record<string, never>;
    result: {
      /** 바뀐 노드 */
      changes?: {
        /** 플레이 중 고침 */
        by_edit?: boolean;
        /** 시뮬레이션이 옮김 */
        by_play?: boolean;
        /** 바뀐 것 */
        fields?: string[];
        /** 번호 */
        id?: number;
        /** 종류 */
        kind?: string;
        /** 이름 */
        name?: string;
        [key: string]: unknown;
      }[];
      /** 바뀐 수 */
      count?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 플레이 멈춤
   *
   * 플레이를 멈추거나 다시 돌린다 (412). on이 없으면 바꾼다
   *
   * MCP 도구 `play_pause` · 묶음 play
   */
  "play.pause": {
    args: {
      /** 멈춤 */
      on?: boolean;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 플레이
   *
   * 지금 자리에서 플레이를 시작한다 (410): from camera는 3D 뷰 카메라 아래 땅(걷기) 또는 카메라 자리(날기), point는 준 발 자리. mode walk(WASD·스페이스 점프), fly(날기), none(플레이어 없이 몸체만), game(게임: 노드의 script 컴포넌트가 움직인다. 스크립트는 에디터나 내보낸 앱이 돌린다). paused면 멈춘 채 시작해 play.step으로 넘긴다. 플레이 중 고친 것과 시뮬레이션이 옮긴 것은 play.stop에서 남길지 고른다
   *
   * MCP 도구 `play_start` · 묶음 play
   */
  "play.start": {
    args: {
      /** 시작 자리 — 기본 "camera" */
      from?: "camera" | "point";
      /** 방식 — 기본 "walk" */
      mode?: "walk" | "fly" | "none" | "game";
      /** 멈춘 채 시작 — 기본 false */
      paused?: boolean;
      /** 발 자리 (m) — 3개 */
      point?: [number, number, number];
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 플레이 상태
   *
   * 플레이 상태: 돌고 있는지, 멈췄는지, 시뮬레이션 시간·프레임, 플레이어 자리, 몸체 수, 바뀐 노드 수
   *
   * MCP 도구 `play_state` · 묶음 play · 읽기만
   */
  "play.state": {
    args: Record<string, never>;
    result: {
      /** 플레이 중 */
      active?: boolean;
      /** 몸체 수 */
      bodies?: number;
      /** 바뀐 노드 */
      changes?: number;
      /** 프레임 수 */
      frames?: number;
      /** 플레이 방식 */
      mode?: string;
      /** 멈춤 */
      paused?: boolean;
      /** 플레이어 */
      player?: {
        /** 눈 자리 */
        eye?: number[];
        /** 발 자리 */
        feet?: number[];
        /** 땅에 닿음 */
        on_ground?: boolean;
        /** 속도(m/s) */
        velocity?: number[];
        [key: string]: unknown;
      };
      /** 씬 */
      scene?: string;
      /** 시각(초) */
      time?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 한 프레임 넘기기
   *
   * 멈춘 플레이를 고정 단계(1/60초)로 frames만큼 넘긴다 (412). 돌던 중이면 먼저 멈춘다. input을 주면 그동안 플레이어를 움직인다(사람의 W·A·S·D·Space·Shift·E·Q와 같다): move는 월드 방향 [x, z] 또는 [x, y, z](길이 1까지), up은 날기에서 위(+1)·아래(-1), jump는 첫 프레임에만 뛴다, run은 달리기. input이 없으면 플레이어는 서 있다
   *
   * MCP 도구 `play_step` · 묶음 play
   */
  "play.step": {
    args: {
      /** 프레임 수 — 1~600, 기본 1 */
      frames?: number;
      /** 플레이어 입력 */
      input?: {
        /** 뛰기 (첫 프레임) — 기본 false */
        jump?: boolean;
        /** 이동 방향 (월드 [x, z] 또는 [x, y, z]) */
        move?: number[];
        /** 달리기 — 기본 false */
        run?: boolean;
        /** 날기 위·아래 — -1~1, 기본 0 */
        up?: number;
      };
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 플레이 끝
   *
   * 플레이를 끝내고 편집 상태로 돌아간다 (411). keep none은 바뀐 것을 모두 버리고, all은 플레이 씬의 마지막 상태를 남기고, ids는 고른 노드의 값(이름·컴포넌트)만 남긴다. 남긴 것은 되돌리기 한 번으로 풀리는 기록 하나가 된다. 플레이 중 다른 씬에서 고친 것은 버린다
   *
   * MCP 도구 `play_stop` · 묶음 play
   */
  "play.stop": {
    args: {
      /** 남길 노드 */
      ids?: number[];
      /** 남길 것 — 기본 "none" */
      keep?: "none" | "all" | "ids";
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 플러그인 켜기·끄기
   *
   * 플러그인을 켜거나 끈다. 끄면 그것에 기대는 플러그인도 함께 꺼진다
   *
   * MCP 도구 `plugin_enable` · 묶음 plugin
   */
  "plugin.enable": {
    args: {
      enabled: boolean;
      name: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 플러그인 목록
   *
   * 설치된 플러그인: 이름, 버전, 켜짐, 의존, 등록한 명령
   *
   * MCP 도구 `plugin_list` · 묶음 plugin · 읽기만
   */
  "plugin.list": {
    args: Record<string, never>;
    result: {
      /** 실행 중 다시 불러오기 */
      hot_reload?: boolean;
      /** 플러그인 */
      plugins?: {
        /** 켜짐 */
        active?: boolean;
        /** 등록한 명령 */
        commands?: string[];
        /** 의존 플러그인 */
        depends?: string[];
        /** 켜기 설정 */
        enabled?: boolean;
        /** 엔진 API 버전 */
        engine_api?: number;
        /** 이름 */
        name?: string;
        /** 붙은 방식 */
        source?: string;
        /** 버전 */
        version?: string;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 플러그인 다시 불러오기
   *
   * 개발 중 플러그인을 다시 불러온다. 공유 라이브러리면 파일을 다시 연다. 상태는 플러그인이 state_put으로 넘긴 만큼 남는다
   *
   * MCP 도구 `plugin_reload` · 묶음 plugin
   */
  "plugin.reload": {
    args: {
      name: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 새 플러그인 만들기
   *
   * plugins/_template를 복사해 새 C++ 플러그인 폴더(editor/, mcp/ 포함)를 만든다
   *
   * MCP 도구 `plugin_scaffold` · 묶음 plugin
   * 되돌릴 수 없음: 새 폴더와 파일을 디스크에 만든다(실행 취소로 지워지지 않음) (confirm: true가 있어야 돈다)
   */
  "plugin.scaffold": {
    args: {
      confirm?: boolean;
      /** 만들 폴더 (없으면 틀 옆) */
      dir?: string;
      /** 플러그인 이름 (예: acme.trees) */
      name: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 후처리 구역 보기
   *
   * 한 점(없으면 지금 카메라 눈)에서 어느 후처리 구역이 얼마나 먹는지와, 장면 설정에 차례로 섞은 블룸·노출·채도·대비·색온도·색 곱하기·비네트
   *
   * MCP 도구 `post_at` · 묶음 render · 읽기만
   */
  "post.at": {
    args: {
      /** 점 (m) — 3개 */
      point?: [number, number, number];
    };
    result: {
      /** 먹는 구역 */
      active?: {
        /** 번호 */
        id?: number;
        /** 이름 */
        name?: string;
        /** 먹는 정도 */
        weight?: number;
        [key: string]: unknown;
      }[];
      /** 섞은 색 보정 */
      grade?: {
        /** 블룸 */
        bloom?: number;
        /** 대비 */
        contrast?: number;
        /** 노출 보정(EV) */
        exposure_ev?: number;
        /** 채도 */
        saturation?: number;
        /** 색온도 */
        temperature?: number;
        /** 색 곱하기 */
        tint?: number[];
        /** 비네트 */
        vignette?: number;
        [key: string]: unknown;
      };
      /** 본 자리 */
      point?: number[];
      /** 후처리 구역 수 */
      volumes?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 원본에 반영
   *
   * 복사본에서 바꾼 것을 원본(프리팹)에 반영한다. 모든 씬의 다른 복사본이 따라오고, 그쪽에서 덮어쓴 칸은 그대로 남는다
   *
   * MCP 도구 `prefab_apply` · 묶음 asset
   */
  "prefab.apply": {
    args: {
      /** 복사본(또는 그 안의) 노드 id — 1~ */
      id?: number;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 프리팹 만들기
   *
   * 고른 노드(여럿이면 묶어서)를 재사용 원본(프리팹)으로 저장하고, 고른 것은 그 복사본이 된다
   *
   * MCP 도구 `prefab_create` · 묶음 asset
   */
  "prefab.create": {
    args: {
      ids?: number[];
      /** 이름 (없으면 노드 이름) */
      name?: string;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 덮어쓴 칸
   *
   * 프리팹 복사본에서 원본과 다르게 바꾼 칸(덮어쓰기)과 덧붙인 노드
   *
   * MCP 도구 `prefab_overrides` · 묶음 asset · 읽기만
   */
  "prefab.overrides": {
    args: {
      /** 복사본(또는 그 안의) 노드 id — 1~ */
      id?: number;
    };
    result: {
      /** 덧붙인 노드 */
      added?: number[];
      /** 복사본 노드 */
      instance?: number;
      /** 이름 */
      name?: string;
      /** 덮어쓴 칸 */
      overrides?: {
        /** 컴포넌트 */
        component?: string;
        /** 번호 */
        id?: number;
        /** 칸 */
        key?: string;
        /** 프리팹 안 자리 */
        path?: string;
        [key: string]: unknown;
      }[];
      /** 프리팹 id */
      prefab?: string;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 원본 값으로
   *
   * 덮어쓴 칸을 원본 값으로 되돌린다. component·key를 주면 그 칸만, 없으면 그 노드 전부(복사본 맨 위면 아래까지 원본대로)
   *
   * MCP 도구 `prefab_revert` · 묶음 asset
   */
  "prefab.revert": {
    args: {
      /** 컴포넌트 */
      component?: string;
      /** 노드 id — 1~ */
      id?: number;
      /** 칸 */
      key?: string;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 프리팹 풀기
   *
   * 프리팹 복사본을 보통 노드로 푼다 (원본과의 연결을 끊는다)
   *
   * MCP 도구 `prefab_unpack` · 묶음 asset
   */
  "prefab.unpack": {
    args: {
      ids?: number[];
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 프로브 다시 굽기
   *
   * 프로브 볼륨을 다시 굽는다 (장면을 고친 뒤 튕긴 빛·가림을 맞출 때). 그리기가 프레임마다 몇 개씩 굽고, 다 구우면 probe.info의 ready가 참, bakes가 하나 는다
   *
   * MCP 도구 `probe_bake` · 묶음 render
   */
  "probe.bake": {
    args: Record<string, never>;
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 프로브 상태
   *
   * 프로브 볼륨 상태: 켜진 볼륨 수, 쓰는 볼륨(격자 첫 점·수·간격), 굽는 프로브 수와 받은 수, 셰이더가 쓰는지(ready), 다 구운 횟수·시간
   *
   * MCP 도구 `probe_info` · 묶음 render · 읽기만
   */
  "probe.info": {
    args: Record<string, never>;
    result: {
      /** 쓰는 볼륨 */
      active?: {
        /** 격자 수 */
        counts?: number[];
        /** 번호 */
        id?: number;
        /** 이름 */
        name?: string;
        /** 격자 첫 점 */
        origin?: number[];
        /** 간격(m) */
        spacing?: number[];
        [key: string]: unknown;
      };
      /** 굽는 시간(ms) */
      bake_ms?: number;
      /** 구운 프로브 */
      baked?: number;
      /** 다 구운 횟수 */
      bakes?: number;
      /** 프로브 수 */
      probes?: number;
      /** 광선으로 굽기 */
      rays?: boolean;
      /** 쓸 수 있음 */
      ready?: boolean;
      /** 굽기 요청 횟수 */
      request?: number;
      /** 구울 프로브 */
      total?: number;
      /** 프로브 볼륨 수 */
      volumes?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 그리기 설정 원본 읽기
   *
   * 지금 씬의 그리기 설정 원본 (되돌리기용 날것). 없으면 render는 null
   *
   * MCP 도구 `render_get` · 묶음 render · 읽기만
   */
  "render.get": {
    args: Record<string, never>;
    result: {
      /** 그리기 설정 원본 */
      render?: unknown;
      /** 씬 */
      scene?: string;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 그리기 정보
   *
   * 지난 프레임을 어떻게 그렸는지(내부 해상도, PBR·TAA 여부, 블룸 단계, 환경광 굽기, 셰이딩한 광원 수, 그림자 단계·그린 수·누가 드리웠는지, 해·달과 하늘 때)와 지금 그리기 설정·품질을 합친 실제 값
   *
   * MCP 도구 `render_info` · 묶음 render · 읽기만
   */
  "render.info": {
    args: Record<string, never>;
    result: {
      /** 묶음 그리기 수 */
      batch_draws?: number;
      /** 묶어 그리는 노드 수 */
      batched_nodes?: number;
      /** 블룸 단계 */
      bloom_levels?: number;
      /** 품질까지 합친 실제 값 */
      effective?: {
        /** 어두워질 때 적응 속도(초당) — 0.01~50 */
        adapt_down?: number;
        /** 밝아질 때 적응 속도(초당) — 0.01~50 */
        adapt_up?: number;
        /** 물리 하늘: 먼 곳이 하늘빛으로 바래는 정도 (실제 공기의 배수, 0 끔) — 0~1000 */
        atmo_aerial?: number;
        /** 물리 하늘: 뿌연 정도 (미 배율) — 0~50 */
        atmo_mie?: number;
        /** 물리 하늘: 파란 정도 (레일리 배율) — 0~10 */
        atmo_rayleigh?: number;
        /** 오로라 — 0~1 */
        aurora?: number;
        /** 자동 묶기 (조각이 많은 모델을 적은 명령으로 그리기, 멀면 모양 줄이기) */
        auto_batch?: boolean;
        /** 자동 노출 */
        auto_exposure?: boolean;
        /** 자동 노출이 맞출 중간 회색 — 0.01~1 */
        auto_key?: number;
        /** 자동 노출 범위: 가장 밝게(EV) — -16~16 */
        auto_max_ev?: number;
        /** 자동 노출 범위: 가장 어둡게(EV) — -16~16 */
        auto_min_ev?: number;
        /** 블룸 세기 (0이면 끔) — 0~1 */
        bloom?: number;
        /** 블룸 퍼짐 — 0~2 */
        bloom_radius?: number;
        /** 가까운 폭발에 화면 흔들림 */
        camera_shake?: boolean;
        /** 색수차 (가장자리 색 번짐) — 0~1 */
        chromatic_aberration?: number;
        /** 구름 양 (0 맑음, 1 흐림) — 0~1 */
        cloud_cover?: number;
        /** 구름 짙기 — 0~1 */
        cloud_density?: number;
        /** 구름 가장자리 침식 — 0~1 */
        cloud_detail?: number;
        /** 구름 높이(m) — 100~20000, 단위 length */
        cloud_height?: number;
        /** 구름 덩어리 크기(km) — 0.1~50 */
        cloud_scale?: number;
        /** 구름 그림자 (땅·안개, 0이면 고르게 어둡게) — 0~1 */
        cloud_shadow?: number;
        /** 바람 빠르기(m/s) — 0~200 */
        cloud_speed?: number;
        /** 볼륨 구름 걸음 수 (품질 단계 최대까지) — 16~128 */
        cloud_steps?: number;
        /** 구름 두께(m) — 50~15000, 단위 length */
        cloud_thickness?: number;
        /** 구름 종류 (적운, 층적운, 층운, 적란운, 고적운, 권운) */
        cloud_type?: "cumulus" | "stratocumulus" | "stratus" | "cumulonimbus" | "altocumulus" | "cirrus";
        /** 볼륨 구름 (끄면 판 구름, 품질 low는 늘 판) */
        cloud_volumetric?: boolean;
        /** 바람 방향(도) — -360~360 */
        cloud_wind?: number;
        /** 구름 */
        clouds?: boolean;
        /** 하늘 환경광 세기 — 0~10 */
        env_intensity?: number;
        /** 노출 보정(EV) — -10~10 */
        exposure_ev?: number;
        /** 안개 */
        fog?: boolean;
        /** 안개 색 — 3개 */
        fog_color?: [number, number, number];
        /** 거리 안개 짙기 (1 km당 소광) — 0~1000 */
        fog_distance_density?: number;
        /** 높이 안개 기준 높이(m) — -10000~10000, 단위 length */
        fog_height?: number;
        /** 높이 안개 짙기 (기준 높이에서 1 km당 소광) — 0~1000 */
        fog_height_density?: number;
        /** 높이 안개가 옅어지는 높이(m) — 0.5~10000, 단위 length */
        fog_height_falloff?: number;
        /** 광원 안개 빛 세기 — 0~10 */
        fog_light_scatter?: number;
        /** 광원이 안개에 빛을 남김 (가로등·스포트 빛 원뿔) */
        fog_lights?: boolean;
        /** 안개가 가장 짙어도 가리는 정도 — 0~1 */
        fog_max?: number;
        /** 안개 덩어리 세기 — 0~1 */
        fog_noise?: number;
        /** 안개 덩어리 크기(m) — 1~1000, 단위 length */
        fog_noise_size?: number;
        /** 거리 안개 시작 거리(m) — 0~100000, 단위 length */
        fog_start?: number;
        /** 볼륨 안개 걸음 수 (품질 단계 최대까지) — 8~64 */
        fog_steps?: number;
        /** 안개 해 쪽 빛무리 (0 고르게) — 0~0.95 */
        fog_sun_scatter?: number;
        /** 볼륨 안개 거리(m, 그 뒤는 닫힌 식) — 10~5000, 단위 length */
        fog_vol_distance?: number;
        /** 볼륨 안개 (빛줄기·광원 빛 원뿔, 끄면 닫힌 식, 품질 low는 늘 닫힌 식) */
        fog_volumetric?: boolean;
        /** FXAA 계단 줄이기 */
        fxaa?: boolean;
        /** 대비 (1 그대로) — 0.5~2 */
        grade_contrast?: number;
        /** 채도 (0 흑백, 1 그대로) — 0~2 */
        grade_saturation?: number;
        /** 색온도 (-1 차갑게, 1 따뜻하게) — -1~1 */
        grade_temperature?: number;
        /** 색 곱하기 — 3개 */
        grade_tint?: [number, number, number];
        /** 먼 땅 위 열 아지랑이 (불·폭발 둘레는 저절로) — 0~1 */
        heat_haze?: number;
        /** 조리개 날 수 (짝수면 갈래가 그만큼, 홀수면 두 배) — 5~9 */
        lens_blades?: number;
        /** 렌즈 먼지 (밝은 빛에 뜬다) — 0~2 */
        lens_dirt?: number;
        /** 렌즈 플레어 (해) — 0~2 */
        lens_flare?: number;
        /** 렌즈에 빗방울 (비가 올 때) */
        lens_rain?: boolean;
        /** 스타버스트 (해에서 뻗는 빛 갈래) — 0~2 */
        lens_starburst?: number;
        /** 빛 공해 (도시 불빛에 흐린 별부터 사라진다) — 0~1 */
        light_pollution?: number;
        /** 번개 줄기 */
        lightning_bolts?: boolean;
        /** 그림자를 드리우는 점·스포트·면광 최대 수 (가깝고 센 것부터, 0 끔) — 0~8 */
        local_shadows?: number;
        /** 은하수 세기 — 0~2 */
        milky_way?: number;
        /** 그리기 방식 (래스터, 레이트레이싱, 경로 추적) */
        mode?: "raster" | "raytracing" | "path_tracing";
        /** 달 크기 (1이 진짜 크기) — 0.5~10 */
        moon_size?: number;
        /** 밤 노출 (어두울 때 맞출 회색 배율, 1이면 낮과 같다) — 0.05~1 */
        night_key?: number;
        /** 입자가 건물·지형에 부딪히기 */
        particle_collision?: boolean;
        /** 그리기 경로 (예전 모습, PBR) */
        path?: "classic" | "pbr";
        /** 경로 추적 튕김 수 — 1~8 */
        path_bounces?: number;
        /** 경로 추적 잡티 거르기 (표본이 쌓일수록 저절로 약해진다) */
        path_denoise?: boolean;
        /** 경로 추적: 거울 튕김 수 (보통 튕김과 따로) — 0~32 */
        path_mirror_bounces?: number;
        /** 평면 반사 (거울 노드 하나를 장면을 다시 그려 비춘다) */
        planar_reflections?: boolean;
        /** 평면 반사 해상도 (장면 대비) — 0.25~1 */
        planar_resolution?: number;
        /** 행성 (시간대를 켰을 때) */
        planets?: boolean;
        /** 내리는 것 못 박기 (기온으로, 비, 진눈깨비, 눈) */
        precip_kind?: "auto" | "rain" | "sleet" | "snow";
        /** 웅덩이 크기(m) — 0.2~50, 단위 length */
        puddle_size?: number;
        /** 웅덩이 물 높이 (평평한 위 면에 고인다) — 0~1 */
        puddles?: number;
        /** 강수 세기 (무엇이 내릴지는 기온이 정한다) — 0~1 */
        rain?: number;
        /** 지붕 밑 비 가림 */
        rain_cover?: boolean;
        /** 땅에 튀는 물방울 */
        rain_splashes?: boolean;
        /** 빗줄기·눈송이 그리기 */
        rain_streaks?: boolean;
        /** 무지개 (날씨가 더 크면 날씨 값) — 0~1 */
        rainbow?: number;
        /** 레이트레이싱 가림 (구석 어둡게) */
        rt_ao?: boolean;
        /** 가림 반지름(m) — 0.05~100, 단위 length */
        rt_ao_radius?: number;
        /** 가림 광선 수 (화소마다) — 1~16 */
        rt_ao_rays?: number;
        /** 프로브 GI를 광선으로 굽기 (여러 번 튕김) */
        rt_gi?: boolean;
        /** 픽셀 GI 시간 쌓기 프레임 수 — 1~128 */
        rt_gi_history?: number;
        /** 픽셀 GI 해상도 (장면 대비) — 0.25~1 */
        rt_gi_resolution?: number;
        /** 하드웨어 광선 추적 (장치가 받을 때만, 아니면 소프트웨어) */
        rt_hardware?: boolean;
        /** 레이트레이싱: 반사 이어 가기 (마주 본 거울 겹 수) — 1~16 */
        rt_reflection_bounces?: number;
        /** 반사 광선 거리(m) — 1~100000, 단위 length */
        rt_reflection_distance?: number;
        /** 반사하는 거칠기 한계 — 0~1 */
        rt_reflection_roughness?: number;
        /** 레이트레이싱 반사 */
        rt_reflections?: boolean;
        /** 해 원반 지름(도, 그림자 가장자리 흐림) — 0~10 */
        rt_sun_angle?: number;
        /** 그림자 단계 수 — 1~4 */
        shadow_cascades?: number;
        /** 그림자 거리(m) — 5~5000, 단위 length */
        shadow_distance?: number;
        /** 그림자 해상도(단계 한 칸, px) */
        shadow_resolution?: 512 | 1024 | 2048 | 4096;
        /** 단계 나누기 (0 고르게, 1 가까이 촘촘) — 0~1 */
        shadow_split?: number;
        /** 그림자 진하기 — 0~1 */
        shadow_strength?: number;
        /** HDR 하늘 그림 파일 (.hdr·.exr, 등장방형) */
        sky_image?: string;
        /** HDR 하늘 밝기 배율 — 0~1000 */
        sky_image_intensity?: number;
        /** HDR 하늘 돌리기(도) — -360~360 */
        sky_image_rotation?: number;
        /** 하늘 (간단, 물리 대기 산란, HDR 그림) */
        sky_mode?: "simple" | "physical" | "image";
        /** 연기 그림자 */
        smoke_shadows?: boolean;
        /** 눈 덮임 (위를 보는 면부터 하얗게, 날씨가 더 크면 날씨 값) — 0~1 */
        snow_cover?: number;
        /** 눈 깊이 (덮임 1일 때, m) — 0~1, 단위 length */
        snow_depth?: number;
        /** 화면 반사 (매끈한 면에 화면에 보이는 것이 비친다) */
        ssr?: boolean;
        /** 화면 반사를 하는 거칠기 한계 — 0~1 */
        ssr_roughness?: number;
        /** 화면 반사 걸음 수 (품질 단계 최대까지) — 8~64 */
        ssr_steps?: number;
        /** 별 밝기 배율 — 0~4 */
        star_brightness?: number;
        /** 밤하늘 (별·은하수·달 위상) */
        stars?: boolean;
        /** 가로등 색온도(K) — 1000~20000 */
        street_light_kelvin?: number;
        /** 가로등 하나 밝기(lm) — 0~200000 */
        street_light_lm?: number;
        /** 도시 가로등 모두 켜기 */
        street_lights?: boolean;
        /** 해 방위(도) — -360~360 */
        sun_azimuth?: number;
        /** 해 높이(도, 0 아래는 밤: 달이 뜬다) — -90~90 */
        sun_elevation?: number;
        /** 해 세기 — 0~100 */
        sun_intensity?: number;
        /** 해 그림자 */
        sun_shadows?: boolean;
        /** 해 크기 (1이 진짜 크기) — 0.5~10 */
        sun_size?: number;
        /** 젖음 (면이 어둡고 매끈해진다, 날씨가 더 크면 날씨 값) — 0~1 */
        surface_wetness?: number;
        /** TAA 시간 계단 줄이기 (원근만) */
        taa?: boolean;
        /** TAA 이전 프레임 비율 — 0~0.98 */
        taa_feedback?: number;
        /** 톤매핑 방법 (ACES, AgX, 중립, Reinhard, 끔) */
        tonemap?: "aces" | "agx" | "neutral" | "reinhard" | "none";
        /** 물 밑 안개 (카메라가 바다 밑일 때) */
        underwater?: boolean;
        /** 바람에 흔들림 (메시의 wind_sway) */
        vegetation_wind?: boolean;
        /** 후처리 보기 (최종, HDR, 블룸만, 휘도) */
        view?: "final" | "hdr" | "bloom" | "luminance";
        /** 비네트 (가장자리 어둡게) — 0~1 */
        vignette?: number;
        /** 물 그리기 (바다·호수·강·폭포) */
        water?: boolean;
        /** 물빛 무늬 (바다 밑 면) */
        water_caustics?: boolean;
        /** FFT 바다 파도 (끄면 파도 12개) */
        water_fft?: boolean;
        /** 배·사람이 만드는 물결 */
        water_ripples?: boolean;
        [key: string]: unknown;
      };
      /** 환경광 굽기(ms) */
      env_bake_ms?: number;
      /** 환경광 구운 횟수 */
      env_bakes?: number;
      /** 그린 세로(픽셀) */
      height?: number;
      /** 그린 광원 */
      lights?: number;
      /** 모든 광원 */
      lights_total?: number;
      /** 광원 그림자 그리기 수 */
      local_shadow_draws?: number;
      /** 그림자를 드리운 점·스포트·면광 수 */
      local_shadows?: number;
      /** PBR로 그림 */
      pbr?: boolean;
      /** 후처리 */
      post?: {
        /** 먹는 구역 */
        active?: {
          /** 번호 */
          id?: number;
          /** 이름 */
          name?: string;
          /** 먹는 정도 */
          weight?: number;
          [key: string]: unknown;
        }[];
        /** 섞은 색 보정 */
        grade?: {
          /** 블룸 */
          bloom?: number;
          /** 대비 */
          contrast?: number;
          /** 노출 보정(EV) */
          exposure_ev?: number;
          /** 채도 */
          saturation?: number;
          /** 색온도 */
          temperature?: number;
          /** 색 곱하기 */
          tint?: number[];
          /** 비네트 */
          vignette?: number;
          [key: string]: unknown;
        };
        /** 후처리 구역 수 */
        volumes?: number;
        [key: string]: unknown;
      };
      /** 프로브 간접광 */
      probes?: {
        /** 쓰는 볼륨 */
        active?: {
          /** 격자 수 */
          counts?: number[];
          /** 번호 */
          id?: number;
          /** 이름 */
          name?: string;
          /** 격자 첫 점 */
          origin?: number[];
          /** 간격(m) */
          spacing?: number[];
          [key: string]: unknown;
        };
        /** 굽는 시간(ms) */
        bake_ms?: number;
        /** 구운 프로브 */
        baked?: number;
        /** 다 구운 횟수 */
        bakes?: number;
        /** 프로브 수 */
        probes?: number;
        /** 광선으로 굽기 */
        rays?: boolean;
        /** 쓸 수 있음 */
        ready?: boolean;
        /** 굽기 요청 횟수 */
        request?: number;
        /** 구울 프로브 */
        total?: number;
        /** 프로브 볼륨 수 */
        volumes?: number;
        [key: string]: unknown;
      };
      /** 품질 */
      quality?: string;
      /** 반사 */
      reflections?: {
        /** 거울 수 */
        mirrors?: number;
        /** 평면 반사 세로(픽셀) */
        planar_height?: number;
        /** 평면 반사 거울 */
        planar_mirror?: number;
        /** 평면 반사 가로(픽셀) */
        planar_width?: number;
        /** 화면 반사 */
        ssr?: boolean;
        [key: string]: unknown;
      };
      /** 레이트레이싱 */
      rt?: {
        /** 켜짐 */
        active?: boolean;
        /** 준비 시간(ms) */
        build_ms?: number;
        /** 메모리(바이트) */
        bytes?: number;
        /** 간접광 세로(픽셀) */
        gi_height?: number;
        /** 간접광 가로(픽셀) */
        gi_width?: number;
        /** 하드웨어 광선으로 추적 */
        hardware?: boolean;
        /** 장치가 하드웨어 광선을 받음 */
        hardware_supported?: boolean;
        /** 놓인 메시 */
        instances?: number;
        /** 메시 종류 */
        meshes?: number;
        /** 광선 계산 방식 */
        method?: string;
        /** 쌓인 표본 */
        path_samples?: number;
        /** 경로 추적 */
        path_trace?: boolean;
        /** 픽셀 간접광 */
        pixel_gi?: boolean;
        /** 삼각형 */
        triangles?: number;
        [key: string]: unknown;
      };
      /** 그리기 설정 */
      settings?: {
        /** 어두워질 때 적응 속도(초당) — 0.01~50 */
        adapt_down?: number;
        /** 밝아질 때 적응 속도(초당) — 0.01~50 */
        adapt_up?: number;
        /** 물리 하늘: 먼 곳이 하늘빛으로 바래는 정도 (실제 공기의 배수, 0 끔) — 0~1000 */
        atmo_aerial?: number;
        /** 물리 하늘: 뿌연 정도 (미 배율) — 0~50 */
        atmo_mie?: number;
        /** 물리 하늘: 파란 정도 (레일리 배율) — 0~10 */
        atmo_rayleigh?: number;
        /** 오로라 — 0~1 */
        aurora?: number;
        /** 자동 묶기 (조각이 많은 모델을 적은 명령으로 그리기, 멀면 모양 줄이기) */
        auto_batch?: boolean;
        /** 자동 노출 */
        auto_exposure?: boolean;
        /** 자동 노출이 맞출 중간 회색 — 0.01~1 */
        auto_key?: number;
        /** 자동 노출 범위: 가장 밝게(EV) — -16~16 */
        auto_max_ev?: number;
        /** 자동 노출 범위: 가장 어둡게(EV) — -16~16 */
        auto_min_ev?: number;
        /** 블룸 세기 (0이면 끔) — 0~1 */
        bloom?: number;
        /** 블룸 퍼짐 — 0~2 */
        bloom_radius?: number;
        /** 가까운 폭발에 화면 흔들림 */
        camera_shake?: boolean;
        /** 색수차 (가장자리 색 번짐) — 0~1 */
        chromatic_aberration?: number;
        /** 구름 양 (0 맑음, 1 흐림) — 0~1 */
        cloud_cover?: number;
        /** 구름 짙기 — 0~1 */
        cloud_density?: number;
        /** 구름 가장자리 침식 — 0~1 */
        cloud_detail?: number;
        /** 구름 높이(m) — 100~20000, 단위 length */
        cloud_height?: number;
        /** 구름 덩어리 크기(km) — 0.1~50 */
        cloud_scale?: number;
        /** 구름 그림자 (땅·안개, 0이면 고르게 어둡게) — 0~1 */
        cloud_shadow?: number;
        /** 바람 빠르기(m/s) — 0~200 */
        cloud_speed?: number;
        /** 볼륨 구름 걸음 수 (품질 단계 최대까지) — 16~128 */
        cloud_steps?: number;
        /** 구름 두께(m) — 50~15000, 단위 length */
        cloud_thickness?: number;
        /** 구름 종류 (적운, 층적운, 층운, 적란운, 고적운, 권운) */
        cloud_type?: "cumulus" | "stratocumulus" | "stratus" | "cumulonimbus" | "altocumulus" | "cirrus";
        /** 볼륨 구름 (끄면 판 구름, 품질 low는 늘 판) */
        cloud_volumetric?: boolean;
        /** 바람 방향(도) — -360~360 */
        cloud_wind?: number;
        /** 구름 */
        clouds?: boolean;
        /** 하늘 환경광 세기 — 0~10 */
        env_intensity?: number;
        /** 노출 보정(EV) — -10~10 */
        exposure_ev?: number;
        /** 안개 */
        fog?: boolean;
        /** 안개 색 — 3개 */
        fog_color?: [number, number, number];
        /** 거리 안개 짙기 (1 km당 소광) — 0~1000 */
        fog_distance_density?: number;
        /** 높이 안개 기준 높이(m) — -10000~10000, 단위 length */
        fog_height?: number;
        /** 높이 안개 짙기 (기준 높이에서 1 km당 소광) — 0~1000 */
        fog_height_density?: number;
        /** 높이 안개가 옅어지는 높이(m) — 0.5~10000, 단위 length */
        fog_height_falloff?: number;
        /** 광원 안개 빛 세기 — 0~10 */
        fog_light_scatter?: number;
        /** 광원이 안개에 빛을 남김 (가로등·스포트 빛 원뿔) */
        fog_lights?: boolean;
        /** 안개가 가장 짙어도 가리는 정도 — 0~1 */
        fog_max?: number;
        /** 안개 덩어리 세기 — 0~1 */
        fog_noise?: number;
        /** 안개 덩어리 크기(m) — 1~1000, 단위 length */
        fog_noise_size?: number;
        /** 거리 안개 시작 거리(m) — 0~100000, 단위 length */
        fog_start?: number;
        /** 볼륨 안개 걸음 수 (품질 단계 최대까지) — 8~64 */
        fog_steps?: number;
        /** 안개 해 쪽 빛무리 (0 고르게) — 0~0.95 */
        fog_sun_scatter?: number;
        /** 볼륨 안개 거리(m, 그 뒤는 닫힌 식) — 10~5000, 단위 length */
        fog_vol_distance?: number;
        /** 볼륨 안개 (빛줄기·광원 빛 원뿔, 끄면 닫힌 식, 품질 low는 늘 닫힌 식) */
        fog_volumetric?: boolean;
        /** FXAA 계단 줄이기 */
        fxaa?: boolean;
        /** 대비 (1 그대로) — 0.5~2 */
        grade_contrast?: number;
        /** 채도 (0 흑백, 1 그대로) — 0~2 */
        grade_saturation?: number;
        /** 색온도 (-1 차갑게, 1 따뜻하게) — -1~1 */
        grade_temperature?: number;
        /** 색 곱하기 — 3개 */
        grade_tint?: [number, number, number];
        /** 먼 땅 위 열 아지랑이 (불·폭발 둘레는 저절로) — 0~1 */
        heat_haze?: number;
        /** 조리개 날 수 (짝수면 갈래가 그만큼, 홀수면 두 배) — 5~9 */
        lens_blades?: number;
        /** 렌즈 먼지 (밝은 빛에 뜬다) — 0~2 */
        lens_dirt?: number;
        /** 렌즈 플레어 (해) — 0~2 */
        lens_flare?: number;
        /** 렌즈에 빗방울 (비가 올 때) */
        lens_rain?: boolean;
        /** 스타버스트 (해에서 뻗는 빛 갈래) — 0~2 */
        lens_starburst?: number;
        /** 빛 공해 (도시 불빛에 흐린 별부터 사라진다) — 0~1 */
        light_pollution?: number;
        /** 번개 줄기 */
        lightning_bolts?: boolean;
        /** 그림자를 드리우는 점·스포트·면광 최대 수 (가깝고 센 것부터, 0 끔) — 0~8 */
        local_shadows?: number;
        /** 은하수 세기 — 0~2 */
        milky_way?: number;
        /** 그리기 방식 (래스터, 레이트레이싱, 경로 추적) */
        mode?: "raster" | "raytracing" | "path_tracing";
        /** 달 크기 (1이 진짜 크기) — 0.5~10 */
        moon_size?: number;
        /** 밤 노출 (어두울 때 맞출 회색 배율, 1이면 낮과 같다) — 0.05~1 */
        night_key?: number;
        /** 입자가 건물·지형에 부딪히기 */
        particle_collision?: boolean;
        /** 그리기 경로 (예전 모습, PBR) */
        path?: "classic" | "pbr";
        /** 경로 추적 튕김 수 — 1~8 */
        path_bounces?: number;
        /** 경로 추적 잡티 거르기 (표본이 쌓일수록 저절로 약해진다) */
        path_denoise?: boolean;
        /** 경로 추적: 거울 튕김 수 (보통 튕김과 따로) — 0~32 */
        path_mirror_bounces?: number;
        /** 평면 반사 (거울 노드 하나를 장면을 다시 그려 비춘다) */
        planar_reflections?: boolean;
        /** 평면 반사 해상도 (장면 대비) — 0.25~1 */
        planar_resolution?: number;
        /** 행성 (시간대를 켰을 때) */
        planets?: boolean;
        /** 내리는 것 못 박기 (기온으로, 비, 진눈깨비, 눈) */
        precip_kind?: "auto" | "rain" | "sleet" | "snow";
        /** 웅덩이 크기(m) — 0.2~50, 단위 length */
        puddle_size?: number;
        /** 웅덩이 물 높이 (평평한 위 면에 고인다) — 0~1 */
        puddles?: number;
        /** 강수 세기 (무엇이 내릴지는 기온이 정한다) — 0~1 */
        rain?: number;
        /** 지붕 밑 비 가림 */
        rain_cover?: boolean;
        /** 땅에 튀는 물방울 */
        rain_splashes?: boolean;
        /** 빗줄기·눈송이 그리기 */
        rain_streaks?: boolean;
        /** 무지개 (날씨가 더 크면 날씨 값) — 0~1 */
        rainbow?: number;
        /** 레이트레이싱 가림 (구석 어둡게) */
        rt_ao?: boolean;
        /** 가림 반지름(m) — 0.05~100, 단위 length */
        rt_ao_radius?: number;
        /** 가림 광선 수 (화소마다) — 1~16 */
        rt_ao_rays?: number;
        /** 프로브 GI를 광선으로 굽기 (여러 번 튕김) */
        rt_gi?: boolean;
        /** 픽셀 GI 시간 쌓기 프레임 수 — 1~128 */
        rt_gi_history?: number;
        /** 픽셀 GI 해상도 (장면 대비) — 0.25~1 */
        rt_gi_resolution?: number;
        /** 하드웨어 광선 추적 (장치가 받을 때만, 아니면 소프트웨어) */
        rt_hardware?: boolean;
        /** 레이트레이싱: 반사 이어 가기 (마주 본 거울 겹 수) — 1~16 */
        rt_reflection_bounces?: number;
        /** 반사 광선 거리(m) — 1~100000, 단위 length */
        rt_reflection_distance?: number;
        /** 반사하는 거칠기 한계 — 0~1 */
        rt_reflection_roughness?: number;
        /** 레이트레이싱 반사 */
        rt_reflections?: boolean;
        /** 해 원반 지름(도, 그림자 가장자리 흐림) — 0~10 */
        rt_sun_angle?: number;
        /** 그림자 단계 수 — 1~4 */
        shadow_cascades?: number;
        /** 그림자 거리(m) — 5~5000, 단위 length */
        shadow_distance?: number;
        /** 그림자 해상도(단계 한 칸, px) */
        shadow_resolution?: 512 | 1024 | 2048 | 4096;
        /** 단계 나누기 (0 고르게, 1 가까이 촘촘) — 0~1 */
        shadow_split?: number;
        /** 그림자 진하기 — 0~1 */
        shadow_strength?: number;
        /** HDR 하늘 그림 파일 (.hdr·.exr, 등장방형) */
        sky_image?: string;
        /** HDR 하늘 밝기 배율 — 0~1000 */
        sky_image_intensity?: number;
        /** HDR 하늘 돌리기(도) — -360~360 */
        sky_image_rotation?: number;
        /** 하늘 (간단, 물리 대기 산란, HDR 그림) */
        sky_mode?: "simple" | "physical" | "image";
        /** 연기 그림자 */
        smoke_shadows?: boolean;
        /** 눈 덮임 (위를 보는 면부터 하얗게, 날씨가 더 크면 날씨 값) — 0~1 */
        snow_cover?: number;
        /** 눈 깊이 (덮임 1일 때, m) — 0~1, 단위 length */
        snow_depth?: number;
        /** 화면 반사 (매끈한 면에 화면에 보이는 것이 비친다) */
        ssr?: boolean;
        /** 화면 반사를 하는 거칠기 한계 — 0~1 */
        ssr_roughness?: number;
        /** 화면 반사 걸음 수 (품질 단계 최대까지) — 8~64 */
        ssr_steps?: number;
        /** 별 밝기 배율 — 0~4 */
        star_brightness?: number;
        /** 밤하늘 (별·은하수·달 위상) */
        stars?: boolean;
        /** 가로등 색온도(K) — 1000~20000 */
        street_light_kelvin?: number;
        /** 가로등 하나 밝기(lm) — 0~200000 */
        street_light_lm?: number;
        /** 도시 가로등 모두 켜기 */
        street_lights?: boolean;
        /** 해 방위(도) — -360~360 */
        sun_azimuth?: number;
        /** 해 높이(도, 0 아래는 밤: 달이 뜬다) — -90~90 */
        sun_elevation?: number;
        /** 해 세기 — 0~100 */
        sun_intensity?: number;
        /** 해 그림자 */
        sun_shadows?: boolean;
        /** 해 크기 (1이 진짜 크기) — 0.5~10 */
        sun_size?: number;
        /** 젖음 (면이 어둡고 매끈해진다, 날씨가 더 크면 날씨 값) — 0~1 */
        surface_wetness?: number;
        /** TAA 시간 계단 줄이기 (원근만) */
        taa?: boolean;
        /** TAA 이전 프레임 비율 — 0~0.98 */
        taa_feedback?: number;
        /** 톤매핑 방법 (ACES, AgX, 중립, Reinhard, 끔) */
        tonemap?: "aces" | "agx" | "neutral" | "reinhard" | "none";
        /** 물 밑 안개 (카메라가 바다 밑일 때) */
        underwater?: boolean;
        /** 바람에 흔들림 (메시의 wind_sway) */
        vegetation_wind?: boolean;
        /** 후처리 보기 (최종, HDR, 블룸만, 휘도) */
        view?: "final" | "hdr" | "bloom" | "luminance";
        /** 비네트 (가장자리 어둡게) — 0~1 */
        vignette?: number;
        /** 물 그리기 (바다·호수·강·폭포) */
        water?: boolean;
        /** 물빛 무늬 (바다 밑 면) */
        water_caustics?: boolean;
        /** FFT 바다 파도 (끄면 파도 12개) */
        water_fft?: boolean;
        /** 배·사람이 만드는 물결 */
        water_ripples?: boolean;
        [key: string]: unknown;
      };
      /** 그림자 단계 */
      shadow_cascades?: number;
      /** 그림자 그리기 수 */
      shadow_draws?: number;
      /** 그림자를 만든 빛 */
      shadow_from?: string;
      /** 하늘 */
      sky?: {
        /** 공기 원근 */
        aerial?: boolean;
        /** 대기 계산 횟수 */
        atmosphere_builds?: number;
        /** 대기 계산(ms) */
        atmosphere_ms?: number;
        /** 번개 줄기 토막 수 */
        bolt_segments?: number;
        /** 구름 그림자 */
        cloud_shadow?: boolean;
        /** 구름 */
        clouds?: boolean;
        /** 볼륨 구름 */
        clouds_volumetric?: boolean;
        /** 직사광 */
        direct?: string;
        /** 직사광 색 */
        direct_color?: number[];
        /** 빛이 오는 쪽 */
        direction?: number[];
        /** 안개 */
        fog?: boolean;
        /** 볼륨 안개 */
        fog_volumetric?: boolean;
        /** 하늘 그림 오류 */
        image_error?: string;
        /** 번개 밝기 */
        lightning?: number;
        /** 하늘 방식 */
        mode?: string;
        /** 밤하늘 */
        night_sky?: boolean;
        /** 하늘 때 */
        phase?: string;
        /** 그린 행성 수 */
        planets_drawn?: number;
        /** 빗방울·눈송이 */
        precip_drops?: number;
        /** 비 가림 */
        rain_cover?: boolean;
        /** 튀는 물방울 */
        rain_splashes?: number;
        /** 무지개 */
        rainbow?: number;
        /** 보이는 별 등급 */
        star_limit?: number;
        /** 그린 별 수 */
        stars_drawn?: number;
        [key: string]: unknown;
      };
      /** TAA(시간 안티에일리어싱) */
      taa?: boolean;
      /** 그린 가로(픽셀) */
      width?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 그리기 방식
   *
   * 그리기 방식을 고른다: raster(래스터, 가장 빠름), raytracing(레이트레이싱: 화소마다 간접광·광선 그림자·반사·가림), path_tracing(경로 추적 레퍼런스, 멈춰 있으면 표본이 쌓임). mode를 안 주면 읽기만 한다. 돌려준 active는 품질 단계와 그리기 경로를 따진 실제 방식이다 (web·low 품질이나 classic 경로면 raster)
   *
   * MCP 도구 `render_mode` · 묶음 render
   */
  "render.mode": {
    args: {
      /** 그리기 방식 (래스터, 레이트레이싱, 경로 추적) */
      mode?: "raster" | "raytracing" | "path_tracing";
    };
    result: {
      /** 켜짐 */
      active: "raster" | "raytracing" | "path_tracing";
      /** 방식 */
      mode: "raster" | "raytracing" | "path_tracing";
      /** 품질 */
      quality: string;
      /** 까닭 */
      reason?: string;
    };
    argsRequired: false;
    readonly: false;
  };
  /**
   * 그리기 설정 원본 쓰기
   *
   * 씬의 그리기 설정 원본을 통째로 쓴다 (되돌리기용 날것, 기록 안 함). render가 null이면 기본값으로
   *
   * MCP 도구 `render_put` · 묶음 render
   */
  "render.put": {
    args: {
      render: unknown;
      scene: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 그리기 품질
   *
   * 그리기 품질 단계를 바꾼다: low(예전 모습, 반 해상도), medium, high, web. 에디터 설정 render_profile에 저장한다
   *
   * MCP 도구 `render_quality` · 묶음 render
   */
  "render.quality": {
    args: {
      /** 품질 단계 */
      profile?: "low" | "medium" | "high" | "web";
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 그리기 설정
   *
   * 씬의 그리기 설정을 바꾼다 (준 칸만): 경로, 톤매핑, 노출, 자동 노출 범위·속도, 블룸, TAA, FXAA, 후처리 보기, 해, 환경광, 도시 가로등(한꺼번에 켜기·밝기·색온도), 하늘(간단·물리·HDR 그림), 구름, 안개(거리·높이·색), 그리기 방식(mode: raster 래스터, raytracing 레이트레이싱, path_tracing 경로 추적 레퍼런스)과 레이트레이싱 세부(rt_*, path_bounces). 아무 칸도 안 주면 지금 값과 품질 단계를 합친 실제 값을 돌려준다
   *
   * MCP 도구 `render_settings` · 묶음 render
   */
  "render.settings": {
    args: {
      /** 어두워질 때 적응 속도(초당) — 0.01~50 */
      adapt_down?: number;
      /** 밝아질 때 적응 속도(초당) — 0.01~50 */
      adapt_up?: number;
      /** 물리 하늘: 먼 곳이 하늘빛으로 바래는 정도 (실제 공기의 배수, 0 끔) — 0~1000 */
      atmo_aerial?: number;
      /** 물리 하늘: 뿌연 정도 (미 배율) — 0~50 */
      atmo_mie?: number;
      /** 물리 하늘: 파란 정도 (레일리 배율) — 0~10 */
      atmo_rayleigh?: number;
      /** 오로라 — 0~1 */
      aurora?: number;
      /** 자동 묶기 (조각이 많은 모델을 적은 명령으로 그리기, 멀면 모양 줄이기) */
      auto_batch?: boolean;
      /** 자동 노출 */
      auto_exposure?: boolean;
      /** 자동 노출이 맞출 중간 회색 — 0.01~1 */
      auto_key?: number;
      /** 자동 노출 범위: 가장 밝게(EV) — -16~16 */
      auto_max_ev?: number;
      /** 자동 노출 범위: 가장 어둡게(EV) — -16~16 */
      auto_min_ev?: number;
      /** 블룸 세기 (0이면 끔) — 0~1 */
      bloom?: number;
      /** 블룸 퍼짐 — 0~2 */
      bloom_radius?: number;
      /** 가까운 폭발에 화면 흔들림 */
      camera_shake?: boolean;
      /** 색수차 (가장자리 색 번짐) — 0~1 */
      chromatic_aberration?: number;
      /** 구름 양 (0 맑음, 1 흐림) — 0~1 */
      cloud_cover?: number;
      /** 구름 짙기 — 0~1 */
      cloud_density?: number;
      /** 구름 가장자리 침식 — 0~1 */
      cloud_detail?: number;
      /** 구름 높이(m) — 100~20000, 단위 length */
      cloud_height?: number;
      /** 구름 덩어리 크기(km) — 0.1~50 */
      cloud_scale?: number;
      /** 구름 그림자 (땅·안개, 0이면 고르게 어둡게) — 0~1 */
      cloud_shadow?: number;
      /** 바람 빠르기(m/s) — 0~200 */
      cloud_speed?: number;
      /** 볼륨 구름 걸음 수 (품질 단계 최대까지) — 16~128 */
      cloud_steps?: number;
      /** 구름 두께(m) — 50~15000, 단위 length */
      cloud_thickness?: number;
      /** 구름 종류 (적운, 층적운, 층운, 적란운, 고적운, 권운) */
      cloud_type?: "cumulus" | "stratocumulus" | "stratus" | "cumulonimbus" | "altocumulus" | "cirrus";
      /** 볼륨 구름 (끄면 판 구름, 품질 low는 늘 판) */
      cloud_volumetric?: boolean;
      /** 바람 방향(도) — -360~360 */
      cloud_wind?: number;
      /** 구름 */
      clouds?: boolean;
      /** 하늘 환경광 세기 — 0~10 */
      env_intensity?: number;
      /** 노출 보정(EV) — -10~10 */
      exposure_ev?: number;
      /** 안개 */
      fog?: boolean;
      /** 안개 색 — 3개 */
      fog_color?: [number, number, number];
      /** 거리 안개 짙기 (1 km당 소광) — 0~1000 */
      fog_distance_density?: number;
      /** 높이 안개 기준 높이(m) — -10000~10000, 단위 length */
      fog_height?: number;
      /** 높이 안개 짙기 (기준 높이에서 1 km당 소광) — 0~1000 */
      fog_height_density?: number;
      /** 높이 안개가 옅어지는 높이(m) — 0.5~10000, 단위 length */
      fog_height_falloff?: number;
      /** 광원 안개 빛 세기 — 0~10 */
      fog_light_scatter?: number;
      /** 광원이 안개에 빛을 남김 (가로등·스포트 빛 원뿔) */
      fog_lights?: boolean;
      /** 안개가 가장 짙어도 가리는 정도 — 0~1 */
      fog_max?: number;
      /** 안개 덩어리 세기 — 0~1 */
      fog_noise?: number;
      /** 안개 덩어리 크기(m) — 1~1000, 단위 length */
      fog_noise_size?: number;
      /** 거리 안개 시작 거리(m) — 0~100000, 단위 length */
      fog_start?: number;
      /** 볼륨 안개 걸음 수 (품질 단계 최대까지) — 8~64 */
      fog_steps?: number;
      /** 안개 해 쪽 빛무리 (0 고르게) — 0~0.95 */
      fog_sun_scatter?: number;
      /** 볼륨 안개 거리(m, 그 뒤는 닫힌 식) — 10~5000, 단위 length */
      fog_vol_distance?: number;
      /** 볼륨 안개 (빛줄기·광원 빛 원뿔, 끄면 닫힌 식, 품질 low는 늘 닫힌 식) */
      fog_volumetric?: boolean;
      /** FXAA 계단 줄이기 */
      fxaa?: boolean;
      /** 대비 (1 그대로) — 0.5~2 */
      grade_contrast?: number;
      /** 채도 (0 흑백, 1 그대로) — 0~2 */
      grade_saturation?: number;
      /** 색온도 (-1 차갑게, 1 따뜻하게) — -1~1 */
      grade_temperature?: number;
      /** 색 곱하기 — 3개 */
      grade_tint?: [number, number, number];
      /** 먼 땅 위 열 아지랑이 (불·폭발 둘레는 저절로) — 0~1 */
      heat_haze?: number;
      /** 조리개 날 수 (짝수면 갈래가 그만큼, 홀수면 두 배) — 5~9 */
      lens_blades?: number;
      /** 렌즈 먼지 (밝은 빛에 뜬다) — 0~2 */
      lens_dirt?: number;
      /** 렌즈 플레어 (해) — 0~2 */
      lens_flare?: number;
      /** 렌즈에 빗방울 (비가 올 때) */
      lens_rain?: boolean;
      /** 스타버스트 (해에서 뻗는 빛 갈래) — 0~2 */
      lens_starburst?: number;
      /** 빛 공해 (도시 불빛에 흐린 별부터 사라진다) — 0~1 */
      light_pollution?: number;
      /** 번개 줄기 */
      lightning_bolts?: boolean;
      /** 그림자를 드리우는 점·스포트·면광 최대 수 (가깝고 센 것부터, 0 끔) — 0~8 */
      local_shadows?: number;
      /** 은하수 세기 — 0~2 */
      milky_way?: number;
      /** 그리기 방식 (래스터, 레이트레이싱, 경로 추적) */
      mode?: "raster" | "raytracing" | "path_tracing";
      /** 달 크기 (1이 진짜 크기) — 0.5~10 */
      moon_size?: number;
      /** 밤 노출 (어두울 때 맞출 회색 배율, 1이면 낮과 같다) — 0.05~1 */
      night_key?: number;
      /** 입자가 건물·지형에 부딪히기 */
      particle_collision?: boolean;
      /** 그리기 경로 (예전 모습, PBR) */
      path?: "classic" | "pbr";
      /** 경로 추적 튕김 수 — 1~8 */
      path_bounces?: number;
      /** 경로 추적 잡티 거르기 (표본이 쌓일수록 저절로 약해진다) */
      path_denoise?: boolean;
      /** 경로 추적: 거울 튕김 수 (보통 튕김과 따로) — 0~32 */
      path_mirror_bounces?: number;
      /** 평면 반사 (거울 노드 하나를 장면을 다시 그려 비춘다) */
      planar_reflections?: boolean;
      /** 평면 반사 해상도 (장면 대비) — 0.25~1 */
      planar_resolution?: number;
      /** 행성 (시간대를 켰을 때) */
      planets?: boolean;
      /** 내리는 것 못 박기 (기온으로, 비, 진눈깨비, 눈) */
      precip_kind?: "auto" | "rain" | "sleet" | "snow";
      /** 웅덩이 크기(m) — 0.2~50, 단위 length */
      puddle_size?: number;
      /** 웅덩이 물 높이 (평평한 위 면에 고인다) — 0~1 */
      puddles?: number;
      /** 강수 세기 (무엇이 내릴지는 기온이 정한다) — 0~1 */
      rain?: number;
      /** 지붕 밑 비 가림 */
      rain_cover?: boolean;
      /** 땅에 튀는 물방울 */
      rain_splashes?: boolean;
      /** 빗줄기·눈송이 그리기 */
      rain_streaks?: boolean;
      /** 무지개 (날씨가 더 크면 날씨 값) — 0~1 */
      rainbow?: number;
      /** 모두 기본값으로 */
      reset?: boolean;
      /** 레이트레이싱 가림 (구석 어둡게) */
      rt_ao?: boolean;
      /** 가림 반지름(m) — 0.05~100, 단위 length */
      rt_ao_radius?: number;
      /** 가림 광선 수 (화소마다) — 1~16 */
      rt_ao_rays?: number;
      /** 프로브 GI를 광선으로 굽기 (여러 번 튕김) */
      rt_gi?: boolean;
      /** 픽셀 GI 시간 쌓기 프레임 수 — 1~128 */
      rt_gi_history?: number;
      /** 픽셀 GI 해상도 (장면 대비) — 0.25~1 */
      rt_gi_resolution?: number;
      /** 하드웨어 광선 추적 (장치가 받을 때만, 아니면 소프트웨어) */
      rt_hardware?: boolean;
      /** 레이트레이싱: 반사 이어 가기 (마주 본 거울 겹 수) — 1~16 */
      rt_reflection_bounces?: number;
      /** 반사 광선 거리(m) — 1~100000, 단위 length */
      rt_reflection_distance?: number;
      /** 반사하는 거칠기 한계 — 0~1 */
      rt_reflection_roughness?: number;
      /** 레이트레이싱 반사 */
      rt_reflections?: boolean;
      /** 해 원반 지름(도, 그림자 가장자리 흐림) — 0~10 */
      rt_sun_angle?: number;
      /** 그림자 단계 수 — 1~4 */
      shadow_cascades?: number;
      /** 그림자 거리(m) — 5~5000, 단위 length */
      shadow_distance?: number;
      /** 그림자 해상도(단계 한 칸, px) */
      shadow_resolution?: 512 | 1024 | 2048 | 4096;
      /** 단계 나누기 (0 고르게, 1 가까이 촘촘) — 0~1 */
      shadow_split?: number;
      /** 그림자 진하기 — 0~1 */
      shadow_strength?: number;
      /** HDR 하늘 그림 파일 (.hdr·.exr, 등장방형) */
      sky_image?: string;
      /** HDR 하늘 밝기 배율 — 0~1000 */
      sky_image_intensity?: number;
      /** HDR 하늘 돌리기(도) — -360~360 */
      sky_image_rotation?: number;
      /** 하늘 (간단, 물리 대기 산란, HDR 그림) */
      sky_mode?: "simple" | "physical" | "image";
      /** 연기 그림자 */
      smoke_shadows?: boolean;
      /** 눈 덮임 (위를 보는 면부터 하얗게, 날씨가 더 크면 날씨 값) — 0~1 */
      snow_cover?: number;
      /** 눈 깊이 (덮임 1일 때, m) — 0~1, 단위 length */
      snow_depth?: number;
      /** 화면 반사 (매끈한 면에 화면에 보이는 것이 비친다) */
      ssr?: boolean;
      /** 화면 반사를 하는 거칠기 한계 — 0~1 */
      ssr_roughness?: number;
      /** 화면 반사 걸음 수 (품질 단계 최대까지) — 8~64 */
      ssr_steps?: number;
      /** 별 밝기 배율 — 0~4 */
      star_brightness?: number;
      /** 밤하늘 (별·은하수·달 위상) */
      stars?: boolean;
      /** 가로등 색온도(K) — 1000~20000 */
      street_light_kelvin?: number;
      /** 가로등 하나 밝기(lm) — 0~200000 */
      street_light_lm?: number;
      /** 도시 가로등 모두 켜기 */
      street_lights?: boolean;
      /** 해 방위(도) — -360~360 */
      sun_azimuth?: number;
      /** 해 높이(도, 0 아래는 밤: 달이 뜬다) — -90~90 */
      sun_elevation?: number;
      /** 해 세기 — 0~100 */
      sun_intensity?: number;
      /** 해 그림자 */
      sun_shadows?: boolean;
      /** 해 크기 (1이 진짜 크기) — 0.5~10 */
      sun_size?: number;
      /** 젖음 (면이 어둡고 매끈해진다, 날씨가 더 크면 날씨 값) — 0~1 */
      surface_wetness?: number;
      /** TAA 시간 계단 줄이기 (원근만) */
      taa?: boolean;
      /** TAA 이전 프레임 비율 — 0~0.98 */
      taa_feedback?: number;
      /** 톤매핑 방법 (ACES, AgX, 중립, Reinhard, 끔) */
      tonemap?: "aces" | "agx" | "neutral" | "reinhard" | "none";
      /** 물 밑 안개 (카메라가 바다 밑일 때) */
      underwater?: boolean;
      /** 바람에 흔들림 (메시의 wind_sway) */
      vegetation_wind?: boolean;
      /** 후처리 보기 (최종, HDR, 블룸만, 휘도) */
      view?: "final" | "hdr" | "bloom" | "luminance";
      /** 비네트 (가장자리 어둡게) — 0~1 */
      vignette?: number;
      /** 물 그리기 (바다·호수·강·폭포) */
      water?: boolean;
      /** 물빛 무늬 (바다 밑 면) */
      water_caustics?: boolean;
      /** FFT 바다 파도 (끄면 파도 12개) */
      water_fft?: boolean;
      /** 배·사람이 만드는 물결 */
      water_ripples?: boolean;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 씬 복제본 만들기
   *
   * 씬을 통째로 복제한 새 씬을 만들고 연다 (파일 경로는 따라가지 않음)
   *
   * MCP 도구 `scene_clone` · 묶음 scene
   */
  "scene.clone": {
    args: {
      /** 새 씬 이름 */
      name?: string;
      /** 복제할 씬(없으면 지금 씬) */
      source?: string;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 복사
   *
   * 노드를 복사해 둔다(다른 씬에 붙여 넣을 수 있다)
   *
   * MCP 도구 `scene_copy` · 묶음 scene
   */
  "scene.copy": {
    args: {
      ids?: number[];
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 다른 씬으로 복사
   *
   * 노드를 다른 씬으로 바로 복사한다
   *
   * MCP 도구 `scene_copyto` · 묶음 scene
   */
  "scene.copyto": {
    args: {
      ids?: number[];
      /** 넣을 씬 */
      scene: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 노드 만들기
   *
   * 노드를 만든다. shape로 기본 도형·광원·카메라를 고르고, 만든 노드를 고른다
   *
   * MCP 도구 `scene_create` · 묶음 scene
   */
  "scene.create": {
    args: {
      /** 더 넣을 컴포넌트 */
      components?: Record<string, unknown>;
      /** 이름 */
      name?: string;
      /** 부모 id(0이면 맨 위) — 0~ */
      parent?: number;
      /** 위치 — 3개 */
      position?: [number, number, number];
      /** 만든 뒤 고르기 — 기본 true */
      select?: boolean;
      /** 종류 — 기본 "box" */
      shape?: "empty" | "box" | "sphere" | "plane" | "cylinder" | "cone" | "stairs" | "ramp" | "block" | "light" | "camera" | "sound" | "curve" | "decal" | "post_volume" | "probe_volume" | "weather_zone" | "particle_emitter" | "water" | "fire" | "cloth" | "rope";
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 지우기
   *
   * 노드를 아래 노드까지 지운다(되돌리기 가능). ids가 없으면 고른 것 (도시를 골랐으면 도시를 통째로)
   *
   * MCP 도구 `scene_delete` · 묶음 scene
   */
  "scene.delete": {
    args: {
      /** 노드 id */
      ids?: number[];
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 복제
   *
   * 노드를 같은 자리(또는 offset만큼 옮긴 자리)에 복사하고, 복사본을 고른다
   *
   * MCP 도구 `scene_duplicate` · 묶음 scene
   */
  "scene.duplicate": {
    args: {
      ids?: number[];
      /** 옮길 거리 — 3개 */
      offset?: [number, number, number];
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 노드 찾기
   *
   * 노드를 찾는다. 낱말은 이름, t:종류(mesh·light·camera·decal·folder), tag:태그, mat:재질 이름이나 기본 도형 색(#rrggbb), layer:레이어, comp:컴포넌트(예: comp:script). select면 찾은 것을 고른다
   *
   * MCP 도구 `scene_find` · 묶음 outliner
   */
  "scene.find": {
    args: {
      /** 1~1000000, 기본 1000 */
      limit?: number;
      /** 찾을 말 */
      query: string;
      /** 찾은 것 고르기 — 기본 false */
      select?: boolean;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 그룹 만들기
   *
   * 고른 노드를 새 그룹(빈 노드) 아래로 묶는다 (Ctrl+G). 그룹의 피벗은 묶은 것의 바닥 가운데, 월드 자리는 그대로
   *
   * MCP 도구 `scene_group` · 묶음 scene
   */
  "scene.group": {
    args: {
      ids?: number[];
      /** 이름 — 기본 "그룹" */
      name?: string;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 씬 목록
   *
   * 씬 목록과 각 씬의 노드 수, 지금 연 씬
   *
   * MCP 도구 `scene_list` · 묶음 scene · 읽기만
   */
  "scene.list": {
    args: Record<string, never>;
    result: {
      /** 지금 연 씬 */
      active?: string;
      /** 씬 목록 */
      scenes?: {
        /** 지금 연 씬 */
        active?: boolean;
        /** 이름 */
        name?: string;
        /** 노드 수 */
        nodes?: number;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 새 씬
   *
   * 새 빈 씬을 만들고 연다
   *
   * MCP 도구 `scene_new` · 묶음 scene
   */
  "scene.new": {
    args: {
      /** 씬 이름 */
      name: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 노드 보기
   *
   * 노드 하나의 모든 값(이름, 부모, 자식, 컴포넌트)
   *
   * MCP 도구 `scene_node` · 묶음 scene · 읽기만
   */
  "scene.node": {
    args: {
      /** 노드 id — 1~ */
      id: number;
      scene?: string;
    };
    result: {
      /** 자식 */
      children?: number[];
      /** 컴포넌트 */
      components?: unknown;
      /** 번호 */
      id?: number;
      /** 이름 */
      name?: string;
      /** 부모 */
      parent?: number;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 씬 열기
   *
   * 다른 씬으로 바꿔 연다
   *
   * MCP 도구 `scene_open` · 묶음 scene
   */
  "scene.open": {
    args: {
      /** 씬 이름 */
      name: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 붙여넣기
   *
   * 복사해 둔 노드를 붙여 넣는다. scene을 주면 그 씬에 넣는다
   *
   * MCP 도구 `scene_paste` · 묶음 scene
   */
  "scene.paste": {
    args: {
      /** 3개 */
      offset?: [number, number, number];
      /** 0~ */
      parent?: number;
      /** 넣을 씬(없으면 지금 씬) */
      scene?: string;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 씬 지우기
   *
   * 씬을 지운다(되돌리기 가능). 마지막 씬은 지울 수 없다
   *
   * MCP 도구 `scene_remove` · 묶음 scene
   */
  "scene.remove": {
    args: {
      /** 씬 이름 */
      name: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 이름 바꾸기
   *
   * 노드 이름을 바꾼다
   *
   * MCP 도구 `scene_rename` · 묶음 scene
   */
  "scene.rename": {
    args: {
      /** 1~ */
      id: number;
      /** 새 이름 */
      name: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 부모 바꾸기
   *
   * 노드를 다른 부모 아래로 옮긴다(0이면 맨 위). 자기 아래로는 못 옮긴다
   *
   * MCP 도구 `scene_reparent` · 묶음 scene
   */
  "scene.reparent": {
    args: {
      ids?: number[];
      /** 형제 사이 자리 — 0~ */
      index?: number;
      /** 월드 자리 지키기 — 기본 false */
      keep_world?: boolean;
      /** 0~ */
      parent: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 같은 자리 교체
   *
   * 고른 노드를 같은 자리에서 다른 것으로 바꾼다: 다른 노드(with_node, 그 아래까지 복사), 메시 에셋(with_asset), 기본 도형(with_shape)
   *
   * MCP 도구 `scene_replace` · 묶음 scene
   */
  "scene.replace": {
    args: {
      ids?: number[];
      /** 크기는 원래 것대로 — 기본 true */
      keep_scale?: boolean;
      /** 바꿀 메시 에셋 id */
      with_asset?: string;
      /** 바꿀 노드 id — 1~ */
      with_node?: number;
      /** 바꿀 기본 도형 */
      with_shape?: "box" | "sphere" | "plane" | "cylinder" | "cone" | "stairs" | "ramp";
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 값 바꾸기
   *
   * 노드들의 컴포넌트 값을 바꾼다. key를 주면 그 칸만, 없으면 value 객체의 칸들을 합친다
   *
   * MCP 도구 `scene_set` · 묶음 scene
   */
  "scene.set": {
    args: {
      component: string;
      ids?: number[];
      key?: string;
      value: unknown;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 노드 나무
   *
   * 씬의 노드 나무: id, 이름, 컴포넌트 이름, 자식. city는 씬에 도시가 있는지
   *
   * MCP 도구 `scene_tree` · 묶음 scene · 읽기만
   */
  "scene.tree": {
    args: {
      /** 깊이 — 1~64, 기본 64 */
      depth?: number;
      /** 노드마다 자기 숨김·잠금·클릭 막기(hidden, locked, unpickable)도 넣기 — 기본 false */
      flags?: boolean;
      /** 씬 이름(없으면 지금 씬) */
      scene?: string;
    };
    result: {
      /** 도시가 있음 */
      city?: boolean;
      /** 노드 */
      nodes?: {
        /** 자식 */
        children?: {
          /** 자식 */
          children?: unknown;
          /** 컴포넌트 */
          components?: string[];
          /** 숨김 */
          hidden?: boolean;
          /** 번호 */
          id?: number;
          /** 레이어 */
          layer?: string;
          /** 잠금 */
          locked?: boolean;
          /** 이름 */
          name?: string;
          /** 보임 */
          visible?: boolean;
          [key: string]: unknown;
        }[];
        /** 컴포넌트 */
        components?: string[];
        /** 숨김 */
        hidden?: boolean;
        /** 번호 */
        id?: number;
        /** 레이어 */
        layer?: string;
        /** 잠금 */
        locked?: boolean;
        /** 이름 */
        name?: string;
        /** 보임 */
        visible?: boolean;
        [key: string]: unknown;
      }[];
      /** 씬 */
      scene?: string;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 그룹 풀기
   *
   * 그룹을 푼다 (Ctrl+Shift+G): 자식을 그룹의 부모로 옮기고(월드 자리 그대로), 모양 없는 빈 그룹은 지운다
   *
   * MCP 도구 `scene_ungroup` · 묶음 scene
   */
  "scene.ungroup": {
    args: {
      ids?: number[];
      /** 빈 그룹 남기기 — 기본 false */
      keep_group?: boolean;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 스크립트 만들기
   *
   * 새 스크립트를 만든다. template: empty 빈 틀, third-person 3인칭 캐릭터, first-person 1인칭 캐릭터, collect 모으는 물건, platform 오가는 발판. 노드에는 scene.create나 component.add로 script 컴포넌트를 붙이고 file에 이름을 넣는다
   *
   * MCP 도구 `script_add` · 묶음 script
   */
  "script.add": {
    args: {
      /** 파일 */
      path: string;
      /** 틀 — 기본 "empty" */
      template?: "empty" | "third-person" | "first-person" | "collect" | "platform";
    };
    result: {
      /** 파일 */
      path?: string;
      /** 글 */
      text?: string;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 받은 스크립트 켜기
   *
   * 받은 파일의 스크립트를 켜거나 막는다. 사람만 할 수 있다
   *
   * MCP 도구 `script_allow` · 묶음 script · 사람만 (MCP 불가)
   */
  "script.allow": {
    args: {
      /** 켜기 — 기본 true */
      on?: boolean;
    };
    result: {
      /** 막힘 */
      blocked?: boolean;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: false;
  };
  /**
   * 중단점
   *
   * 중단점을 건다(on이 false면 뺀다). 게임이 그 줄에 오면 그 프레임이 끝날 때 멈추고, 그 줄부터 지나간 줄과 변수를 script.debug.state로 본다. 문장이 없는 줄이면 그 아래 첫 문장에 걸린다. 중단점 없이 시작한 게임에는 다시 시작해야 걸린다(armed가 false). 프로젝트에는 저장하지 않는다
   *
   * MCP 도구 `script_debug_break` · 묶음 script
   */
  "script.debug.break": {
    args: {
      /** 줄 — 1~1000000 */
      line: number;
      /** 걸기 — 기본 true */
      on?: boolean;
      /** 파일 */
      path: string;
    };
    result: {
      /** 중단점이 듣는 게임 */
      armed?: boolean;
      /** 중단점 */
      breakpoints?: {
        /** 실제로 걸리는 줄 (아직 모르면 0) */
        at?: number;
        /** 줄 */
        line?: number;
        /** 파일 */
        path?: string;
        [key: string]: unknown;
      }[];
      /** 도는 중 */
      running?: boolean;
      /** 멈춘 자리 */
      stopped?: {
        /** 너무 많아 끝까지 적지 못함 */
        cut?: boolean;
        /** 파일 */
        file?: string;
        /** 중단점 */
        hit?: boolean;
        /** 줄 */
        line?: number;
        /** 부른 차례 */
        stack?: {
          /** 파일 */
          file?: string;
          /** 줄 */
          line?: number;
          /** 함수 */
          name?: string;
          [key: string]: unknown;
        }[];
        /** 몇 번째 줄 */
        step?: number;
        /** 적어 둔 줄 수 */
        steps?: number;
        /** 변수 */
        vars?: Array<{
          /** 종류 */
          kind?: "this" | "arg" | "local" | "outer";
          /** 이름 */
          name?: string;
          /** 값 */
          value?: string;
          [key: string]: unknown;
        }>;
        [key: string]: unknown;
      } | null;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 중단점 모두 빼기
   *
   * 중단점을 모두 뺀다
   *
   * MCP 도구 `script_debug_clear` · 묶음 script
   */
  "script.debug.clear": {
    args: Record<string, never>;
    result: {
      /** 중단점이 듣는 게임 */
      armed?: boolean;
      /** 중단점 */
      breakpoints?: {
        /** 실제로 걸리는 줄 (아직 모르면 0) */
        at?: number;
        /** 줄 */
        line?: number;
        /** 파일 */
        path?: string;
        [key: string]: unknown;
      }[];
      /** 도는 중 */
      running?: boolean;
      /** 멈춘 자리 */
      stopped?: {
        /** 너무 많아 끝까지 적지 못함 */
        cut?: boolean;
        /** 파일 */
        file?: string;
        /** 중단점 */
        hit?: boolean;
        /** 줄 */
        line?: number;
        /** 부른 차례 */
        stack?: {
          /** 파일 */
          file?: string;
          /** 줄 */
          line?: number;
          /** 함수 */
          name?: string;
          [key: string]: unknown;
        }[];
        /** 몇 번째 줄 */
        step?: number;
        /** 적어 둔 줄 수 */
        steps?: number;
        /** 변수 */
        vars?: Array<{
          /** 종류 */
          kind?: "this" | "arg" | "local" | "outer";
          /** 이름 */
          name?: string;
          /** 값 */
          value?: string;
          [key: string]: unknown;
        }>;
        [key: string]: unknown;
      } | null;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: false;
  };
  /**
   * 디버거 상태
   *
   * 디버거의 모습: 중단점과 멈춘 자리(파일, 줄, 부른 차례, 변수). step/steps는 적어 둔 줄 가운데 몇 번째인지. 값은 그 줄을 돌리기 바로 전의 것이다
   *
   * MCP 도구 `script_debug_state` · 묶음 script · 읽기만
   */
  "script.debug.state": {
    args: Record<string, never>;
    result: {
      /** 중단점이 듣는 게임 */
      armed?: boolean;
      /** 중단점 */
      breakpoints?: {
        /** 실제로 걸리는 줄 (아직 모르면 0) */
        at?: number;
        /** 줄 */
        line?: number;
        /** 파일 */
        path?: string;
        [key: string]: unknown;
      }[];
      /** 도는 중 */
      running?: boolean;
      /** 멈춘 자리 */
      stopped?: {
        /** 너무 많아 끝까지 적지 못함 */
        cut?: boolean;
        /** 파일 */
        file?: string;
        /** 중단점 */
        hit?: boolean;
        /** 줄 */
        line?: number;
        /** 부른 차례 */
        stack?: {
          /** 파일 */
          file?: string;
          /** 줄 */
          line?: number;
          /** 함수 */
          name?: string;
          [key: string]: unknown;
        }[];
        /** 몇 번째 줄 */
        step?: number;
        /** 적어 둔 줄 수 */
        steps?: number;
        /** 변수 */
        vars?: Array<{
          /** 종류 */
          kind?: "this" | "arg" | "local" | "outer";
          /** 이름 */
          name?: string;
          /** 값 */
          value?: string;
          [key: string]: unknown;
        }>;
        [key: string]: unknown;
      } | null;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 한 줄씩
   *
   * 멈춘 자리에서 옮긴다. over 다음 줄, into 부르는 함수 안으로, out 함수 밖으로, back 앞 줄로, continue 다음 중단점까지. 적어 둔 프레임이 끝나면 게임을 다음 문장이 나올 때까지(2초까지) 넘기고, continue는 게임을 다시 돌린다. 이미 지나간 프레임을 되짚는 것이라 변수는 바꿀 수 없다
   *
   * MCP 도구 `script_debug_step` · 묶음 script
   */
  "script.debug.step": {
    args: {
      /** 옮기기 — 기본 "over" */
      kind?: "over" | "into" | "out" | "back" | "continue";
    };
    result: {
      /** 중단점이 듣는 게임 */
      armed?: boolean;
      /** 중단점 */
      breakpoints?: {
        /** 실제로 걸리는 줄 (아직 모르면 0) */
        at?: number;
        /** 줄 */
        line?: number;
        /** 파일 */
        path?: string;
        [key: string]: unknown;
      }[];
      /** 도는 중 */
      running?: boolean;
      /** 멈춘 자리 */
      stopped?: {
        /** 너무 많아 끝까지 적지 못함 */
        cut?: boolean;
        /** 파일 */
        file?: string;
        /** 중단점 */
        hit?: boolean;
        /** 줄 */
        line?: number;
        /** 부른 차례 */
        stack?: {
          /** 파일 */
          file?: string;
          /** 줄 */
          line?: number;
          /** 함수 */
          name?: string;
          [key: string]: unknown;
        }[];
        /** 몇 번째 줄 */
        step?: number;
        /** 적어 둔 줄 수 */
        steps?: number;
        /** 변수 */
        vars?: Array<{
          /** 종류 */
          kind?: "this" | "arg" | "local" | "outer";
          /** 이름 */
          name?: string;
          /** 값 */
          value?: string;
          [key: string]: unknown;
        }>;
        [key: string]: unknown;
      } | null;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: false;
  };
  /**
   * 스크립트에 알리기
   *
   * 도는 게임의 스크립트에 일을 알린다. 스크립트는 ui.on(name, fn)으로 받는다. 2D 화면의 단추가 prism.call('script.event', {name, data})로 부른다
   *
   * MCP 도구 `script_event` · 묶음 script
   */
  "script.event": {
    args: {
      /** 값 */
      data?: unknown;
      /** 이름 */
      name: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 스크립트의 JS 넣기
   *
   * TS를 바꾼 JS를 넣는다 (짝 .ts가 있는 .js만, 기록 안 함)
   *
   * MCP 도구 `script_file_compiled` · 묶음 script · 사람만 (MCP 불가)
   */
  "script.file.compiled": {
    args: {
      /** 파일 */
      path: string;
      /** 글 */
      text: string;
    };
    result: {
      /** 바뀜 */
      changed?: boolean;
      /** 파일 */
      path?: string;
      /** 크기(바이트) */
      size?: number;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 스크립트 읽기
   *
   * 스크립트 글을 읽는다
   *
   * MCP 도구 `script_file_get` · 묶음 script · 읽기만
   */
  "script.file.get": {
    args: {
      /** 파일 */
      path: string;
    };
    result: {
      /** 파일 */
      path?: string;
      /** 글 */
      text?: string;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 스크립트 쓰기
   *
   * 스크립트를 쓴다 (없으면 만든다). TS나 JS, 512KB까지. export default class extends Script 하나에 start·update(dt)·fixedUpdate(dt)·onContact(other, contact)·onContactEnd·stop을 두고, export const values로 인스펙터에서 바꿀 값을 낸다. 쓸 수 있는 것은 docs/guide/game.md와 engine/bindings/ts/prism-game.d.ts. 도는 게임에는 다시 시작할 때 들어간다
   *
   * MCP 도구 `script_file_set` · 묶음 script
   */
  "script.file.set": {
    args: {
      /** 파일 */
      path: string;
      /** 글 */
      text: string;
    };
    result: {
      /** 바뀜 */
      changed?: boolean;
      /** 파일 */
      path?: string;
      /** 크기(바이트) */
      size?: number;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 스크립트 모두 읽기
   *
   * 스크립트와 입력 표 전체 (되돌리기용 날것)
   *
   * MCP 도구 `script_get` · 묶음 script · 읽기만
   */
  "script.get": {
    args: Record<string, never>;
    result: {
      /** 파일 (경로 → 글) */
      files?: Record<string, string>;
      /** 입력 표 */
      input?: unknown;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 스크립트 목록
   *
   * 게임 스크립트 파일 목록. values는 파일의 공개 값(export const values), blocked면 사람이 켜기 전에는 돌지 않는다
   *
   * MCP 도구 `script_list` · 묶음 script · 읽기만
   */
  "script.list": {
    args: Record<string, never>;
    result: {
      /** 막힘 */
      blocked?: boolean;
      /** 파일 */
      files?: {
        /** JS 있음 */
        compiled?: boolean;
        /** 파일 */
        path?: string;
        /** 노드에 붙일 수 있음 */
        script?: boolean;
        /** 크기(바이트) */
        size?: number;
        /** 공개 값 */
        values?: Record<string, unknown>;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 스크립트 모두 쓰기
   *
   * 스크립트와 입력 표를 통째로 쓴다 (되돌리기용 날것, 기록 안 함)
   *
   * MCP 도구 `script_put` · 묶음 script
   */
  "script.put": {
    args: {
      /** 파일 (경로 → 글) */
      files: Record<string, string>;
      /** 입력 표 */
      input?: unknown;
    };
    result: {
      /** 파일 수 */
      files?: number;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 스크립트 빼기
   *
   * 스크립트를 프로젝트에서 뺀다 (폴더에 이미 쓴 파일은 지우지 않는다)
   *
   * MCP 도구 `script_remove` · 묶음 script
   */
  "script.remove": {
    args: {
      /** 파일 */
      path: string;
    };
    result: {
      /** 파일 */
      path?: string;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 스크립트 폴더 읽기
   *
   * 스크립트 폴더
   *
   * MCP 도구 `script_root_get` · 묶음 script · 읽기만
   */
  "script.root.get": {
    args: Record<string, never>;
    result: {
      /** 폴더 */
      path?: string;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 스크립트 폴더
   *
   * 스크립트 폴더를 정한다. load(기본)면 폴더에서 읽고(읽은 스크립트는 사람이 켤 때까지 막힌다), 아니면 지금 것을 폴더에 쓴다. 빈 글이면 메모리에만 둔다
   *
   * MCP 도구 `script_root_set` · 묶음 script · 사람만 (MCP 불가)
   */
  "script.root.set": {
    args: {
      /** 폴더에서 읽기 — 기본 true */
      load?: boolean;
      /** 폴더 */
      path: string;
    };
    result: {
      /** 막힘 */
      blocked?: boolean;
      /** 파일 수 */
      files?: number;
      /** 폴더 */
      path?: string;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 스크립트 상태
   *
   * 게임 스크립트가 도는 모습: 스크립트 수, 지난 프레임에 쓴 시간, 오류 (끝난 뒤에는 마지막 게임의 오류)
   *
   * MCP 도구 `script_status` · 묶음 script · 읽기만
   */
  "script.status": {
    args: Record<string, never>;
    result: {
      /** 막힘 */
      blocked?: boolean;
      /** 오류 */
      errors?: {
        /** 내용 */
        message?: string;
        /** 노드 */
        node?: number;
        [key: string]: unknown;
      }[];
      /** 프레임 시간 (ms) */
      frame_ms?: number;
      /** JS 메모리 (바이트) */
      memory?: number;
      /** 도는 중 */
      running?: boolean;
      /** 스크립트 수 */
      scripts?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 모두 고르기
   *
   * 지금 씬의 노드를 모두 고른다
   *
   * MCP 도구 `selection_all` · 묶음 selection
   */
  "selection.all": {
    args: Record<string, never>;
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 선택 비우기
   *
   * 선택을 비운다
   *
   * MCP 도구 `selection_clear` · 묶음 selection
   */
  "selection.clear": {
    args: Record<string, never>;
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 선택 보기
   *
   * 고른 노드 id와 이름. city가 참이면 도시를 통째로 골랐다
   *
   * MCP 도구 `selection_get` · 묶음 selection · 읽기만
   */
  "selection.get": {
    args: Record<string, never>;
    result: {
      /** 도시를 고름 */
      city?: boolean;
      /** 고른 번호 */
      ids?: number[];
      /** 고른 노드 */
      nodes?: {
        /** 번호 */
        id?: number;
        /** 이름 */
        name?: string;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 선택 뒤집기
   *
   * 고른 것과 안 고른 것을 뒤바꾼다
   *
   * MCP 도구 `selection_invert` · 묶음 selection
   */
  "selection.invert": {
    args: Record<string, never>;
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 고르기
   *
   * 노드를 고른다. mode: replace(바꾸기), add(더하기), remove(빼기), toggle(뒤집기)
   *
   * MCP 도구 `selection_set` · 묶음 selection
   */
  "selection.set": {
    args: {
      ids: number[];
      /** 기본 "replace" */
      mode?: "replace" | "add" | "remove" | "toggle";
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 같은 것 모두 고르기
   *
   * 고른 것과 같은 메시(도형)·재질(색)·프리팹·태그를 가진 노드를 모두 고른다. id가 없으면 지금 고른 것을 기준으로
   *
   * MCP 도구 `selection_similar` · 묶음 selection
   */
  "selection.similar": {
    args: {
      /** 지금 선택에 더하기 — 기본 false */
      add?: boolean;
      /** 기준 */
      by: "mesh" | "material" | "prefab" | "tag";
      /** 기준 노드 — 1~ */
      id?: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 설정 보기
   *
   * 에디터 설정: 단위, 자동 저장 간격, 카메라 속도, 툴팁, 화면 배율, 스냅, 기즈모, 고르기, 보기 방식, 단축키
   *
   * MCP 도구 `settings_get` · 묶음 settings · 읽기만
   */
  "settings.get": {
    args: Record<string, never>;
    result: {
      /** 입력 칸 정의 */
      schema?: unknown;
      /** 설정 */
      settings?: {
        /** 자동 저장 간격(분, 0이면 끔) — 0~120, 기본 5 */
        autosave_minutes?: number;
        /** 예산을 넘으면 알리기 (셀 폴리곤·메모리, GPU 메모리) — 기본 true */
        budget_warn?: boolean;
        /** 카메라 속도 — 0.1~10, 기본 1 */
        camera_speed?: number;
        /** 칠하기 붓 반지름(m) — 1~200, 기본 12 */
        city_paint_radius?: number;
        /** 칠할 구역 쓰임 (주거, 상업, 업무, 공업, 공공, 공원, 자연, 농지, 물) — 기본 "commercial" */
        city_paint_use?: "residential" | "commercial" | "office" | "industrial" | "civic" | "park" | "nature" | "farm" | "water";
        /** 필지 폭(m) — 4~200, 기본 20 */
        city_parcel_width?: number;
        /** 새 도로 단면 (2차선, 4차선, 일방통행, 골목) — 기본 "2lane" */
        city_road_profile?: "2lane" | "4lane" | "oneway" | "alley";
        /** 도로 붙이기 방식 (가장 가까운 것, 도로 가운데 선, 차로 가운데, 도로 가장자리, 보도) — 기본 "any" */
        city_snap_mode?: "any" | "center" | "lane" | "edge" | "walk";
        /** 컬링: 시야 밖·가려진 것을 그리지 않기 — 기본 true */
        culling?: boolean;
        /** 가림 컬링 (건물·큰 상자 뒤에 가려진 것) — 기본 true */
        culling_occlusion?: boolean;
        /** 컬링이 뺀 것을 색으로 보기 (빨강 시야 밖, 파랑 가려짐) — 기본 false */
        culling_show?: boolean;
        /** 프레임 예산(ms). 성능 그래프의 기준선 (16.7이면 60fps) — 1~1000, 기본 16.7 */
        frame_budget_ms?: number;
        /** 여럿을 돌리고 키울 때 기준 (공통 중심, 각자 피벗) — 기본 "median" */
        gizmo_pivot?: "median" | "individual";
        /** 기즈모 방향 — 기본 "world" */
        gizmo_space?: "world" | "local";
        /** 파일을 끌어 놓으면 가져오기 설정을 먼저 묻기 — 기본 true */
        import_ask?: boolean;
        /** 단축키 */
        keymap?: Record<string, string[]>;
        /** 화면 언어 (한국어, English) — 기본 "ko" */
        language?: "ko" | "en";
        /** 패널 배치 — 기본 "편집" */
        layout?: string;
        /** 저장한 패널 배치 — 기본 {} */
        layouts?: Record<string, Record<string, unknown>>;
        /** 메시 GPU 메모리 예산(MB, 노드·도시·합친 메시) — 1~1000000, 기본 512 */
        memory_budget_geometry_mb?: number;
        /** 재질 그림 GPU 메모리 예산(MB) — 1~1000000, 기본 512 */
        memory_budget_textures_mb?: number;
        /** 3D 뷰에서 차로 고치기 (누르면 끄고 켜기, 노드에서 노드로 끌면 더하기) — 기본 false */
        nav_lane_edit?: boolean;
        /** 고를 대상 — 기본 "all" */
        pick_filter?: "all" | "mesh" | "light" | "camera" | "collider" | "sound" | "empty";
        /** 칠해 놓기 밀도 (100m²마다) — 0.01~100, 기본 4 */
        place_density?: number;
        /** 칠해 놓을 노드 id — 0~, 기본 0 */
        place_node?: number;
        /** 칠해 놓을 것 — 기본 "tree" */
        place_source?: "tree" | "bush" | "rock" | "box" | "node";
        /** 플레이를 끝낼 때 바뀐 값: 묻기, 모두 남기기, 모두 버리기 — 기본 "ask" */
        play_keep?: "ask" | "all" | "none";
        /** 그리기 품질 (낮음, 보통, 높음, 웹) — 기본 "high" */
        render_profile?: "low" | "medium" | "high" | "web";
        /** 클릭하면 고를 것 (오브젝트, 그룹 전체. 그룹은 더블클릭으로 들어간다) — 기본 "group" */
        select_mode?: "object" | "group";
        /** 셀 경계와 번호 보이기 — 기본 false */
        show_cells?: boolean;
        /** 충돌체 선 보이기 (몸체 종류마다 색) — 기본 false */
        show_colliders?: boolean;
        /** 고른 것의 크기 보이기 — 기본 true */
        show_dimensions?: boolean;
        /** 차로 연결 보이기 — 기본 false */
        show_lanes?: boolean;
        /** 걸을 수 있는 곳 색으로 보이기 — 기본 false */
        show_nav?: boolean;
        /** 모든 소리의 범위 보이기 (끄면 고른 소리만) — 기본 false */
        show_sounds?: boolean;
        /** 툴팁 보이기 — 기본 true */
        show_tooltips?: boolean;
        /** 스냅 켜기 (Ctrl을 누르는 동안 반대로) — 기본 false */
        snap?: boolean;
        /** 끌어 옮길 때 도로에 붙이기 — 기본 false */
        snap_city?: boolean;
        /** 이동 스냅(m) — 0~1000, 기본 1 */
        snap_move?: number;
        /** 다른 물체의 점·모서리·면에 붙이기 — 기본 false */
        snap_points?: boolean;
        /** 회전 스냅(도) — 0~180, 기본 15 */
        snap_rotate?: number;
        /** 크기 스냅 — 0~10, 기본 0.1 */
        snap_scale?: number;
        /** 끌 때 표면에 놓고 법선으로 세우기 — 기본 false */
        snap_surface?: boolean;
        /** 3D 뷰 구석에 화면 통계 보이기 (프레임, 그리기 호출, 삼각형) — 기본 false */
        stats_overlay?: boolean;
        /** 지형 길 깎는 비탈 — 0~50, 기본 2 */
        terrain_cut?: number;
        /** 풀·나무 밀도 (100m²마다) — 0~100, 기본 40 */
        terrain_density?: number;
        /** 풀·나무·칠해 놓기 지우개 — 기본 false */
        terrain_erase?: boolean;
        /** 지형 길 메우는 비탈 — 0~50, 기본 2 */
        terrain_fill?: number;
        /** 칠할 풀·나무 — 기본 "grass" */
        terrain_foliage?: "grass" | "tree";
        /** 칠할 땅 층 — 기본 "grass" */
        terrain_layer?: "dirt" | "grass" | "rock" | "clear";
        /** 지형 붓 — 기본 "raise" */
        terrain_mode?: "raise" | "lower" | "flatten" | "smooth" | "path" | "layer" | "foliage" | "place";
        /** 땅 층 붓 세기 — 0~1, 기본 0.6 */
        terrain_paint_strength?: number;
        /** 지형 붓 반경(m) — 0.5~200, 기본 15 */
        terrain_radius?: number;
        /** 지형 붓 세기 (올리기·내리기는 누르고 있는 1초에 m) — 0~50, 기본 2 */
        terrain_strength?: number;
        /** 지형 길 폭(m) — 0.5~200, 기본 8 */
        terrain_width?: number;
        /** 화면 밝기 테마 (어둡게, 밝게, 고전) — 기본 "dark" */
        theme?: "dark" | "light" | "classic";
        /** 3D 뷰 트랙패드 빠르기 — 0.1~5, 기본 1 */
        trackpad_speed?: number;
        /** 화면 크기 배율 — 0.5~3, 기본 1 */
        ui_scale?: number;
        /** 길이 단위 — 기본 "m" */
        units?: "m" | "cm" | "ft";
        /** 카메라 책갈피 (1~9, Ctrl+숫자로 남김) — 기본 {} */
        view_bookmarks?: Record<string, Record<string, unknown>>;
        /** 보기 방식 — 기본 "lit" */
        view_mode?: "lit" | "unlit" | "wireframe" | "normals" | "lod";
        /** 3D 뷰 스크롤 장치 (자동으로 가리기, 트랙패드, 마우스 휠) — 기본 "auto" */
        view_pointer?: "auto" | "trackpad" | "mouse";
        /** 셀 하나의 메모리 예산(MB) — 1~100000, 기본 256 */
        world_budget_mb?: number;
        /** 셀 하나의 폴리곤 예산 — 1000~100000000, 기본 2000000 */
        world_budget_triangles?: number;
        /** 멀리 있는 셀을 합친 메시로 그리기 — 기본 true */
        world_hlod?: boolean;
        /** 합친 메시 LOD 1 모으기 칸(m) — 0.25~64, 기본 4 */
        world_hlod_cluster?: number;
        /** LOD 2 기둥 임포스터 칸 수(한 변) — 2~64, 기본 16 */
        world_hlod_grid?: number;
        /** 셀을 올리는 반경(m) — 64~100000, 기본 2048 */
        world_load_radius?: number;
        /** 한 프레임에 올리는 셀 수 — 1~1000, 기본 8 */
        world_loads_per_frame?: number;
        /** LOD 1이 되는 거리(m) — 0~100000, 기본 300 */
        world_lod1?: number;
        /** LOD 2(멀리, 임포스터)가 되는 거리(m) — 0~100000, 기본 800 */
        world_lod2?: number;
        /** 원점(카메라가 든 셀)이 옮겨지면 알리기 — 기본 true */
        world_origin_notice?: boolean;
        /** 카메라 둘레 셀만 올리기 (끄면 모든 셀) — 기본 true */
        world_streaming?: boolean;
        [key: string]: unknown;
      };
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 설정 바꾸기
   *
   * 에디터 설정을 바꾼다 (준 칸만). 파일이 있으면 저장한다
   *
   * MCP 도구 `settings_set` · 묶음 settings
   */
  "settings.set": {
    args: {
      /** 자동 저장 간격(분, 0이면 끔) — 0~120 */
      autosave_minutes?: number;
      /** 예산을 넘으면 알리기 (셀 폴리곤·메모리, GPU 메모리) */
      budget_warn?: boolean;
      /** 카메라 속도 — 0.1~10 */
      camera_speed?: number;
      /** 칠하기 붓 반지름(m) — 1~200 */
      city_paint_radius?: number;
      /** 칠할 구역 쓰임 (주거, 상업, 업무, 공업, 공공, 공원, 자연, 농지, 물) */
      city_paint_use?: "residential" | "commercial" | "office" | "industrial" | "civic" | "park" | "nature" | "farm" | "water";
      /** 필지 폭(m) — 4~200 */
      city_parcel_width?: number;
      /** 새 도로 단면 (2차선, 4차선, 일방통행, 골목) */
      city_road_profile?: "2lane" | "4lane" | "oneway" | "alley";
      /** 도로 붙이기 방식 (가장 가까운 것, 도로 가운데 선, 차로 가운데, 도로 가장자리, 보도) */
      city_snap_mode?: "any" | "center" | "lane" | "edge" | "walk";
      /** 컬링: 시야 밖·가려진 것을 그리지 않기 */
      culling?: boolean;
      /** 가림 컬링 (건물·큰 상자 뒤에 가려진 것) */
      culling_occlusion?: boolean;
      /** 컬링이 뺀 것을 색으로 보기 (빨강 시야 밖, 파랑 가려짐) */
      culling_show?: boolean;
      /** 프레임 예산(ms). 성능 그래프의 기준선 (16.7이면 60fps) — 1~1000 */
      frame_budget_ms?: number;
      /** 여럿을 돌리고 키울 때 기준 (공통 중심, 각자 피벗) */
      gizmo_pivot?: "median" | "individual";
      /** 기즈모 방향 */
      gizmo_space?: "world" | "local";
      /** 파일을 끌어 놓으면 가져오기 설정을 먼저 묻기 */
      import_ask?: boolean;
      /** 화면 언어 (한국어, English) */
      language?: "ko" | "en";
      /** 패널 배치 */
      layout?: string;
      /** 저장한 패널 배치 */
      layouts?: Record<string, Record<string, unknown>>;
      /** 메시 GPU 메모리 예산(MB, 노드·도시·합친 메시) — 1~1000000 */
      memory_budget_geometry_mb?: number;
      /** 재질 그림 GPU 메모리 예산(MB) — 1~1000000 */
      memory_budget_textures_mb?: number;
      /** 3D 뷰에서 차로 고치기 (누르면 끄고 켜기, 노드에서 노드로 끌면 더하기) */
      nav_lane_edit?: boolean;
      /** 고를 대상 */
      pick_filter?: "all" | "mesh" | "light" | "camera" | "collider" | "sound" | "empty";
      /** 칠해 놓기 밀도 (100m²마다) — 0.01~100 */
      place_density?: number;
      /** 칠해 놓을 노드 id — 0~ */
      place_node?: number;
      /** 칠해 놓을 것 */
      place_source?: "tree" | "bush" | "rock" | "box" | "node";
      /** 플레이를 끝낼 때 바뀐 값: 묻기, 모두 남기기, 모두 버리기 */
      play_keep?: "ask" | "all" | "none";
      /** 그리기 품질 (낮음, 보통, 높음, 웹) */
      render_profile?: "low" | "medium" | "high" | "web";
      /** 클릭하면 고를 것 (오브젝트, 그룹 전체. 그룹은 더블클릭으로 들어간다) */
      select_mode?: "object" | "group";
      /** 셀 경계와 번호 보이기 */
      show_cells?: boolean;
      /** 충돌체 선 보이기 (몸체 종류마다 색) */
      show_colliders?: boolean;
      /** 고른 것의 크기 보이기 */
      show_dimensions?: boolean;
      /** 차로 연결 보이기 */
      show_lanes?: boolean;
      /** 걸을 수 있는 곳 색으로 보이기 */
      show_nav?: boolean;
      /** 모든 소리의 범위 보이기 (끄면 고른 소리만) */
      show_sounds?: boolean;
      /** 툴팁 보이기 */
      show_tooltips?: boolean;
      /** 스냅 켜기 (Ctrl을 누르는 동안 반대로) */
      snap?: boolean;
      /** 끌어 옮길 때 도로에 붙이기 */
      snap_city?: boolean;
      /** 이동 스냅(m) — 0~1000 */
      snap_move?: number;
      /** 다른 물체의 점·모서리·면에 붙이기 */
      snap_points?: boolean;
      /** 회전 스냅(도) — 0~180 */
      snap_rotate?: number;
      /** 크기 스냅 — 0~10 */
      snap_scale?: number;
      /** 끌 때 표면에 놓고 법선으로 세우기 */
      snap_surface?: boolean;
      /** 3D 뷰 구석에 화면 통계 보이기 (프레임, 그리기 호출, 삼각형) */
      stats_overlay?: boolean;
      /** 지형 길 깎는 비탈 — 0~50 */
      terrain_cut?: number;
      /** 풀·나무 밀도 (100m²마다) — 0~100 */
      terrain_density?: number;
      /** 풀·나무·칠해 놓기 지우개 */
      terrain_erase?: boolean;
      /** 지형 길 메우는 비탈 — 0~50 */
      terrain_fill?: number;
      /** 칠할 풀·나무 */
      terrain_foliage?: "grass" | "tree";
      /** 칠할 땅 층 */
      terrain_layer?: "dirt" | "grass" | "rock" | "clear";
      /** 지형 붓 */
      terrain_mode?: "raise" | "lower" | "flatten" | "smooth" | "path" | "layer" | "foliage" | "place";
      /** 땅 층 붓 세기 — 0~1 */
      terrain_paint_strength?: number;
      /** 지형 붓 반경(m) — 0.5~200 */
      terrain_radius?: number;
      /** 지형 붓 세기 (올리기·내리기는 누르고 있는 1초에 m) — 0~50 */
      terrain_strength?: number;
      /** 지형 길 폭(m) — 0.5~200 */
      terrain_width?: number;
      /** 화면 밝기 테마 (어둡게, 밝게, 고전) */
      theme?: "dark" | "light" | "classic";
      /** 3D 뷰 트랙패드 빠르기 — 0.1~5 */
      trackpad_speed?: number;
      /** 화면 크기 배율 — 0.5~3 */
      ui_scale?: number;
      /** 길이 단위 */
      units?: "m" | "cm" | "ft";
      /** 카메라 책갈피 (1~9, Ctrl+숫자로 남김) */
      view_bookmarks?: Record<string, Record<string, unknown>>;
      /** 보기 방식 */
      view_mode?: "lit" | "unlit" | "wireframe" | "normals" | "lod";
      /** 3D 뷰 스크롤 장치 (자동으로 가리기, 트랙패드, 마우스 휠) */
      view_pointer?: "auto" | "trackpad" | "mouse";
      /** 셀 하나의 메모리 예산(MB) — 1~100000 */
      world_budget_mb?: number;
      /** 셀 하나의 폴리곤 예산 — 1000~100000000 */
      world_budget_triangles?: number;
      /** 멀리 있는 셀을 합친 메시로 그리기 */
      world_hlod?: boolean;
      /** 합친 메시 LOD 1 모으기 칸(m) — 0.25~64 */
      world_hlod_cluster?: number;
      /** LOD 2 기둥 임포스터 칸 수(한 변) — 2~64 */
      world_hlod_grid?: number;
      /** 셀을 올리는 반경(m) — 64~100000 */
      world_load_radius?: number;
      /** 한 프레임에 올리는 셀 수 — 1~1000 */
      world_loads_per_frame?: number;
      /** LOD 1이 되는 거리(m) — 0~100000 */
      world_lod1?: number;
      /** LOD 2(멀리, 임포스터)가 되는 거리(m) — 0~100000 */
      world_lod2?: number;
      /** 원점(카메라가 든 셀)이 옮겨지면 알리기 */
      world_origin_notice?: boolean;
      /** 카메라 둘레 셀만 올리기 (끄면 모든 셀) */
      world_streaming?: boolean;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 셰이더 고칠 파일 만들기
   *
   * 셰이더를 고칠 파일을 만든다 (작업 폴더/shaders/<이름>.wgsl, 없으면 빌드 판을 복사). 고치고 저장하면 바로 다시 불러온다
   *
   * MCP 도구 `shader_edit` · 묶음 shader
   */
  "shader.edit": {
    args: {
      /** 셰이더 이름 */
      name: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 셰이더 목록
   *
   * 셰이더 목록: 상태(builtin 빌드 판, ok 고친 파일 판, error, checking), 고칠 파일 자리, 마지막 오류와 줄
   *
   * MCP 도구 `shader_list` · 묶음 shader · 읽기만
   */
  "shader.list": {
    args: Record<string, never>;
    result: {
      /** 컴파일러 */
      compiler?: string;
      /** 고칠 폴더 */
      dir?: string;
      /** 셰이더 */
      shaders?: {
        /** 오류 칸 */
        column?: number;
        /** 오류 */
        error?: string;
        /** 고친 파일 씀 */
        file?: boolean;
        /** 오류 줄 */
        line?: number;
        /** 이름 */
        name?: string;
        /** 파일 */
        path?: string;
        /** 고친 횟수 */
        revision?: number;
        /** 상태 */
        status?: string;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 셰이더 다시 불러오기
   *
   * 셰이더 파일을 다시 읽어 컴파일한다 (이름이 없으면 모두)
   *
   * MCP 도구 `shader_reload` · 묶음 shader
   */
  "shader.reload": {
    args: {
      /** 셰이더 이름 (비면 모두) */
      name?: string;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 셰이더 되돌리기
   *
   * 고친 셰이더 파일을 지우고 빌드에 넣은 판으로 돌아간다
   *
   * MCP 도구 `shader_revert` · 묶음 shader
   */
  "shader.revert": {
    args: {
      /** 셰이더 이름 */
      name: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 셰이더 원문
   *
   * 셰이더 원문(WGSL): 고친 파일이 있으면 그것, 없으면 빌드에 넣은 판
   *
   * MCP 도구 `shader_source` · 묶음 shader · 읽기만
   */
  "shader.source": {
    args: {
      /** 빌드 판을 보기 — 기본 false */
      builtin?: boolean;
      /** 셰이더 이름 */
      name: string;
    };
    result: {
      /** 오류 칸 */
      column?: number;
      /** 오류 */
      error?: string;
      /** 고친 파일 씀 */
      file?: boolean;
      /** 오류 줄 */
      line?: number;
      /** 이름 */
      name?: string;
      /** 파일 */
      path?: string;
      /** 고친 횟수 */
      revision?: number;
      /** 원문 */
      source?: string;
      /** 상태 */
      status?: string;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 셰이더 쓰기
   *
   * 셰이더 파일에 원문을 쓰고 다시 불러온다. 컴파일이 안 되면 오류와 줄을 돌려주고 앞의 판을 계속 쓴다
   *
   * MCP 도구 `shader_write` · 묶음 shader
   */
  "shader.write": {
    args: {
      /** 셰이더 이름 */
      name: string;
      /** WGSL 원문 */
      source: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 눈에 자국 찍기
   *
   * 눈 위에 자국 하나를 찍는다 (눈이 쌓였을 때만 보이고 남는다). direction은 나아가는 쪽, kind는 feet 발자국, wheels 바퀴 한 토막, body 끌린 자국. 저절로 남기려면 노드에 tracks 컴포넌트를 붙인다. 씬에 남지 않는다
   *
   * MCP 도구 `snow_track` · 묶음 fx
   */
  "snow.track": {
    args: {
      /** 나아가는 쪽 — 3개, 기본 [0,0,1] */
      direction?: [number, number, number];
      /** 자국 종류 (발, 바퀴, 끌린 몸) — 기본 "feet" */
      kind?: "feet" | "wheels" | "body";
      /** 길이 (m) — 0.05~20, 기본 0.3 */
      length?: number;
      /** 자리 — 3개 */
      position: [number, number, number];
      /** 눌린 정도 — 0~1, 기본 1 */
      press?: number;
      /** 폭 (m) — 0.02~20, 기본 0.11 */
      width?: number;
    };
    result: {
      /** 자국 수 */
      count?: number;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 소켓 두기
   *
   * 노드 메시 겉면에 소켓을 둔다. point(월드, 없으면 3D 커서)에 가장 가까운 겉면 점이나 vertex(정점 번호)에. 같은 이름이 있으면 바꾼다. 뼈대 메시면 지금 포즈에서 찾고, 그 뒤로 포즈를 따라간다
   *
   * MCP 도구 `socket_add` · 묶음 sockets
   */
  "socket.add": {
    args: {
      /** 겉면 따라 돌리기 — 기본 true */
      align?: boolean;
      /** 노드 (없으면 고른 것) — 1~ */
      id?: number;
      /** 이름 */
      name: string;
      /** 띄움(m) — -100~100, 기본 0, 단위 length */
      offset?: number;
      /** 월드 자리 (없으면 3D 커서) — 3개, 단위 length */
      point?: [number, number, number];
      /** 정점 번호 (point 대신) — 0~ */
      vertex?: number;
    };
    result: {
      /** 겉면 따라 돌리기 */
      align?: boolean;
      /** 붙은 노드 */
      attached?: number[];
      /** 무게중심 좌표 */
      bary?: number[];
      /** 이름 */
      name?: string;
      /** 법선 */
      normal?: number[];
      /** 띄움(m) */
      offset?: number;
      /** 월드 자리 */
      point?: number[];
      /** 삼각형 */
      triangle?: number;
      /** 메시 위에 있음 */
      valid?: boolean;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 소켓 목록
   *
   * 소켓 목록. id를 주면 그 노드만, 없으면 씬에서 소켓이 있는 모든 노드. 소켓마다 월드 자리·법선·붙은 노드
   *
   * MCP 도구 `socket_list` · 묶음 sockets · 읽기만
   */
  "socket.list": {
    args: {
      /** 노드 — 1~ */
      id?: number;
    };
    result: {
      /** 소켓 노드 */
      nodes?: {
        /** 노드 */
        id?: number;
        /** 이름 */
        name?: string;
        /** 소켓 */
        sockets?: {
          /** 겉면 따라 돌리기 */
          align?: boolean;
          /** 붙은 노드 */
          attached?: number[];
          /** 무게중심 좌표 */
          bary?: number[];
          /** 이름 */
          name?: string;
          /** 법선 */
          normal?: number[];
          /** 띄움(m) */
          offset?: number;
          /** 월드 자리 */
          point?: number[];
          /** 삼각형 */
          triangle?: number;
          /** 메시 위에 있음 */
          valid?: boolean;
          [key: string]: unknown;
        }[];
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 소켓 지우기
   *
   * 노드의 소켓을 지운다. 거기 붙은 노드는 그 자리에 남고 attach가 떨어진다
   *
   * MCP 도구 `socket_remove` · 묶음 sockets
   */
  "socket.remove": {
    args: {
      /** 노드 (없으면 고른 것) — 1~ */
      id?: number;
      /** 이름 */
      name: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 상태 보기
   *
   * 상태 막대 값: 선택 수, 노드·폴리곤 수, 셀, 프레임 시간, 저장 상태, 경고·오류 수, MCP
   *
   * MCP 도구 `status_get` · 묶음 ui · 읽기만
   */
  "status.get": {
    args: Record<string, never>;
    result: {
      /** 셀 */
      cell?: number[];
      /** 저장 안 한 것 있음 */
      dirty?: boolean;
      /** 그리기 호출 */
      draws?: number;
      /** 오류 */
      errors?: number;
      /** 초당 프레임 */
      fps?: number;
      /** 프레임 시간(ms) */
      frame_ms?: number;
      /** 기록 수 */
      history?: {
        /** 다시 하기 */
        redo?: number;
        /** 되돌리기 */
        undo?: number;
        [key: string]: unknown;
      };
      /** MCP */
      mcp?: {
        /** 사람 확인 받기 */
        approval?: boolean;
        /** 켜짐 */
        enabled?: boolean;
        /** 기다리는 요청 */
        pending?: number;
        /** AI는 읽기만 */
        readonly?: boolean;
        [key: string]: unknown;
      };
      /** 노드 수 */
      nodes?: number;
      /** 위치 정밀도(mm) */
      precision_mm?: number;
      /** 정밀도 경고 */
      precision_warn?: boolean;
      /** 저장 상태 */
      saved?: string;
      /** 씬 */
      scene?: string;
      /** 고른 수 */
      selection?: number;
      /** 셰이더 오류 있음 */
      shader_errors?: boolean;
      /** 삼각형 */
      triangles?: number;
      /** 경고 */
      warnings?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 지형 붓
   *
   * 지형 붓 한 획: 점들을 지나며 반경 안의 땅을 올리거나(raise) 내리거나(lower) 평평하게(flatten, 획이 지난 곳의 평균 높이로, times를 주면 시작한 자리의 높이로) 부드럽게(smooth) 한다. 도로를 깎기 전에 들어간다. times로 점마다 머문 시간을 주면 누르고 있는 붓처럼 시간만큼 쌓인다
   *
   * MCP 도구 `terrain_brush` · 묶음 terrain
   */
  "terrain.brush": {
    args: {
      /** 붓 — 기본 "raise" */
      mode?: "raise" | "lower" | "flatten" | "smooth";
      /** 점 [x, z] */
      pts: [number, number][];
      /** 반경(m) — 0.5~200, 기본 15 */
      radius?: number;
      /** 세기 (올리기·내리기는 m, times를 주면 1초에 m. 평평하게·부드럽게는 0..1) — 0~50, 기본 2 */
      strength?: number;
      /** 점마다 머문 시간(초) */
      times?: number[];
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 지형 편집 지우기
   *
   * 지형 편집 하나를 지운다 (붓·길·평지·도로 깎기·층·풀나무)
   *
   * MCP 도구 `terrain_edit_remove` · 묶음 terrain
   */
  "terrain.edit.remove": {
    args: {
      /** 편집 id */
      id: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 지형 편집 목록
   *
   * 지형 편집 목록: 평지(pad)·도로 깎기(corridor)·붓(brush)·길(path)·층 칠하기(paint)·풀나무(foliage). grass·trees는 지금 심긴 칠한 풀 포기·나무 수
   *
   * MCP 도구 `terrain_edits` · 묶음 terrain · 읽기만
   */
  "terrain.edits": {
    args: Record<string, never>;
    result: {
      /** 너무 많아 줄임 */
      capped?: boolean;
      /** 칸 크기(m) */
      cell?: number;
      /** 지형 편집 */
      edits?: {
        /** 자리 */
        at?: number[];
        /** 밀도(m²당) */
        density?: number;
        /** 지우개 */
        erase?: boolean;
        /** 편집 id */
        id?: string;
        /** 종류 */
        kind?: string;
        /** 바닥 층 */
        layer?: string;
        /** 방식 */
        mode?: string;
        /** 심은 것 */
        plant?: string;
        /** 점 수 */
        points?: number;
        /** 반지름(m) */
        radius?: number;
        /** 도로 */
        road?: string;
        /** 세기 */
        strength?: number;
        /** 폭(m) */
        width?: number;
        [key: string]: unknown;
      }[];
      /** 풀 포기 */
      grass?: number;
      /** 격자 칸 수 */
      grid?: number[];
      /** 격자 첫 점 */
      origin?: number[];
      /** 나무 */
      trees?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 풀·나무 칠하기
   *
   * 풀이나 나무를 밀도로 칠한다. 획이 지난 곳에 100m²마다 density 그루쯤 심고 (같은 곳을 다시 칠하면 새 밀도로 바뀐다), erase는 그 자리를 비운다. 도로와 건물 자리는 비운다
   *
   * MCP 도구 `terrain_foliage` · 묶음 terrain
   */
  "terrain.foliage": {
    args: {
      /** 밀도 (100m²마다 그루 수) — 0~100, 기본 40 */
      density?: number;
      /** 지우개 (획 안의 풀·나무를 뺀다) — 기본 false */
      erase?: boolean;
      /** 풀 / 나무 — 기본 "grass" */
      kind?: "grass" | "tree";
      /** 점 [x, z] */
      pts: [number, number][];
      /** 반경(m) — 0.5~200, 기본 10 */
      radius?: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 땅 높이
   *
   * 한 점의 땅 높이(m). 붓·길·평지와 도로 깎기를 모두 지난 높이
   *
   * MCP 도구 `terrain_height` · 묶음 terrain · 읽기만
   */
  "terrain.height": {
    args: {
      x: number;
      z: number;
    };
    result: {
      /** 지형 안 */
      inside?: boolean;
      /** 땅 높이(m) */
      y?: number;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 높이 지도 가져오기
   *
   * 높이 지도(PNG 8·16비트, EXR, RAW 8·16·32비트, JPEG·TGA·HDR)를 지형 높이 격자로 가져온다. 그림의 오른쪽이 +x, 아래쪽이 +z다. 도로는 그대로 두고 다시 깎는다
   *
   * MCP 도구 `terrain_import` · 묶음 terrain
   */
  "terrain.import": {
    args: {
      /** 붓·길 편집도 지운다 — 기본 false */
      clear_edits?: boolean;
      /** 크기 (grid: 지금 땅 넓이에 맞춘다, image: 화소 하나를 5m 칸 하나로) — 기본 "grid" */
      fit?: "grid" | "image";
      /** 흰색의 높이(m) — -400~400, 기본 100 */
      max_height?: number;
      /** 검정의 높이(m) — -400~400, 기본 0 */
      min_height?: number;
      /** 파일 (PNG·EXR·RAW·JPEG·TGA·HDR) */
      path: string;
      /** RAW 비트 (16은 부호 없는 리틀엔디언, 32는 float) — 기본 16 */
      raw_bits?: 8 | 16 | 32;
      /** RAW 세로 — 0~16384, 기본 0 */
      raw_height?: number;
      /** RAW 가로 (0이면 정사각형) — 0~16384, 기본 0 */
      raw_width?: number;
      /** 값 (auto: EXR·HDR·32비트 RAW는 미터, 나머지는 0..1) — 기본 "auto" */
      values?: "auto" | "normalized" | "metres";
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 땅 층 칠하기
   *
   * 흙(dirt)·풀(grass)·바위(rock) 층을 붓으로 칠한다. 획 가운데일수록 세게 덮고, clear는 칠한 층을 걷어 높이에 따른 바탕색으로 돌린다
   *
   * MCP 도구 `terrain_paint` · 묶음 terrain
   */
  "terrain.paint": {
    args: {
      /** 층 (흙·풀·바위·지우기) — 기본 "grass" */
      layer?: "dirt" | "grass" | "rock" | "clear";
      /** 점 [x, z] */
      pts: [number, number][];
      /** 반경(m) — 0.5~200, 기본 10 */
      radius?: number;
      /** 세기 (0..1) — 0~1, 기본 0.6 */
      strength?: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 길 따라 깎고 메우기
   *
   * 점을 잇는 길을 따라 땅을 평평하게 깎고 메운다. 길 높이는 시작에서 끝까지 곧게 바뀌고, 길 밖은 cut·fill 비탈로 원래 땅에 이어진다. 도로는 만들지 않는다
   *
   * MCP 도구 `terrain_path` · 묶음 terrain
   */
  "terrain.path": {
    args: {
      /** 깎는 비탈 (가로/세로) — 0~50, 기본 2 */
      cut?: number;
      /** 메우는 비탈 (가로/세로) — 0~50, 기본 2 */
      fill?: number;
      /** 점 [x, z] */
      pts: [number, number][];
      /** 길섶(m) — 0~100, 기본 1 */
      shoulder?: number;
      /** 길 폭(m) — 0.5~200, 기본 8 */
      width?: number;
      /** 시작 높이(m, 없으면 그 자리 땅) — -400~400 */
      y0?: number;
      /** 끝 높이(m, 없으면 그 자리 땅) — -400~400 */
      y1?: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 재질 라이브러리 목록
   *
   * 재질 목록 (찾기·분류·쪽). 처음 부르면 목록을 받기 시작하고 state가 loading이다. 항목마다 id, 이름, 분류, 태그, 출처 페이지, 받아 둔 미리보기 경로(preview), 원본을 받았는지(cached), 앞으로 받을 바이트 수(bytes, 크기를 모르면 없음), 만든 재질 id(material). sizes_pending이 참이면 크기 표를 받는 중이라 조금 뒤 다시 부르면 bytes가 생긴다
   *
   * MCP 도구 `texlib_catalog` · 묶음 texlib
   */
  "texlib.catalog": {
    args: {
      /** 분류 (앞부분이 같으면 포함) */
      category?: string;
      /** 최대 수 (기본 60) — 1~500 */
      limit?: number;
      /** 건너뛸 수 — 0~ */
      offset?: number;
      /** 찾기 (이름·태그·분류) */
      query?: string;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 재질 라이브러리 주소
   *
   * 재질 라이브러리 주소를 바꾼다 (https:// 또는 file://, 끝은 /). 바꾸면 목록을 다시 받는다. 기본은 kusbeoms/prism-material-library
   *
   * MCP 도구 `texlib_configure` · 묶음 texlib
   */
  "texlib.configure": {
    args: {
      /** 데이터셋 주소 (resolve/main/까지) */
      base_url: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 재질 받기
   *
   * 재질 원본(바탕색·법선·ARM 그림)을 받아 캐시에 두고 재질(.pmat)을 만든다. 이미 받았으면 바로 재질 id를 준다(state ready). 아니면 state downloading: 다 받으면 재질이 생기고 알림이 뜬다 (texlib.status의 recent나 texlib.catalog의 material로 확인)
   *
   * MCP 도구 `texlib_fetch` · 묶음 texlib
   */
  "texlib.fetch": {
    args: {
      /** 재질 id */
      id: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 재질 미리보기 받기
   *
   * 재질 미리보기 그림을 받는다 (데이터셋의 previews/<id>.jpg, 없으면 바탕색 그림). 이미 받은 것의 경로를 ready에 준다. data가 참이면 경로 대신 화면에 바로 쓰는 그림 데이터 주소를 준다. 받지 못한 것은 failed에 넣고, 나머지는 조금 뒤 같은 id로 다시 부른다
   *
   * MCP 도구 `texlib_preview` · 묶음 texlib
   */
  "texlib.preview": {
    args: {
      /** 그림 데이터 주소로 받기 — 기본 false */
      data?: boolean;
      /** 재질 id들 */
      ids: string[];
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 재질 라이브러리 상태
   *
   * 온라인 재질 라이브러리 상태: 주소, 캐시 폴더, 목록 상태, 받는 중인 재질, 최근에 받은 재질과 만든 재질 id
   *
   * MCP 도구 `texlib_status` · 묶음 texlib · 읽기만
   */
  "texlib.status": {
    args: Record<string, never>;
    result: {
      /** 받을 수 있음 */
      available?: boolean;
      /** 주소 */
      base_url?: string;
      /** 캐시 폴더 */
      cache_dir?: string;
      /** 재질 수 */
      count?: number;
      /** 오류 */
      error?: string;
      /** 받는 중 */
      fetching?: string[];
      /** 기다리는 파일 */
      pending?: number;
      /** 미리보기 있음 */
      previews_in_dataset?: boolean;
      /** 최근에 받은 것 */
      recent?: {
        /** 라이브러리 id */
        id?: string;
        /** 만든 재질 id */
        material?: string;
        [key: string]: unknown;
      }[];
      /** 건너뛴 줄 */
      skipped?: number;
      /** 목록 상태 */
      state?: string;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 시간대 읽기
   *
   * 시간대를 읽는다: 설정(날짜·시각·위치·흐름)과 지금 장면 시각, 해와 달·행성의 자리(고도·방위, 도), 달 위상, 밤인지
   *
   * MCP 도구 `time_get` · 묶음 time · 읽기만
   */
  "time.get": {
    args: Record<string, never>;
    result: {
      /** 가로등 저절로 */
      auto_street_lights?: boolean;
      /** 실제 시계 따르기 */
      clock: boolean;
      /** 날짜 */
      date: string;
      /** 시각 */
      hour: number;
      /** 위도 */
      latitude?: number;
      /** 경도 */
      longitude?: number;
      /** 달 */
      moon: {
        /** 방위각(도) */
        azimuth?: number;
        /** 고도(도) */
        elevation?: number;
        /** 밝은 비율 */
        illumination?: number;
        /** 위상 */
        phase?: number;
        [key: string]: unknown;
      };
      /** 밤 */
      night: boolean;
      /** 북쪽 방위각(도) */
      north_azimuth?: number;
      /** 지금 */
      now: {
        /** 날짜 */
        date?: string;
        /** 시각 */
        hour?: number;
        [key: string]: unknown;
      };
      /** 행성 */
      planets?: {
        /** 방위각(도) */
        azimuth?: number;
        /** 고도(도) */
        elevation?: number;
        /** 해에서 떨어진 각(도) */
        elongation?: number;
        /** 등급 */
        magnitude?: number;
        /** 이름 */
        name?: string;
        /** 제목 */
        title?: string;
        [key: string]: unknown;
      }[];
      /** 시간 흐름 */
      running: boolean;
      /** 해 */
      sun: {
        /** 방위각(도) */
        azimuth?: number;
        /** 고도(도) */
        elevation?: number;
        [key: string]: unknown;
      };
      /** 시간 빠르기 */
      time_scale?: number;
      /** 시간대(UTC와 차이) */
      utc_offset?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 시간대 바꾸기
   *
   * 시간대를 바꾼다 (준 칸만): 날짜·시각·위도·경도·시차로 해와 달 자리를 정하고(clock), 시간을 흐르게 한다(running, time_scale). 시각이나 날짜를 주면 흐르던 장면 시각도 거기서 다시 시작한다. 결과는 time.get과 같다
   *
   * MCP 도구 `time_set` · 묶음 time
   */
  "time.set": {
    args: {
      /** 해가 지면 가로등 켜기 */
      auto_street_lights?: boolean;
      /** 시간대가 해 자리를 정하기 (끄면 그리기 설정의 해 높이·방위) */
      clock?: boolean;
      /** 날짜 (YYYY-MM-DD) */
      date?: string;
      /** 시각 (0~24, 소수는 분) — 0~24 */
      hour?: number;
      /** 위도(도, 북 +) — -90~90 */
      latitude?: number;
      /** 경도(도, 동 +) — -180~180 */
      longitude?: number;
      /** 북쪽 방향 (엔진 방위, 도) — -360~360 */
      north_azimuth?: number;
      /** 시간 흐르기 */
      running?: boolean;
      /** 실제 1초에 흐르는 장면 초 (60이면 1분) — 0~86400 */
      time_scale?: number;
      /** UTC와의 시차(시간) — -14~14 */
      utc_offset?: number;
    };
    result: {
      /** 가로등 저절로 */
      auto_street_lights?: boolean;
      /** 실제 시계 따르기 */
      clock: boolean;
      /** 날짜 */
      date: string;
      /** 시각 */
      hour: number;
      /** 위도 */
      latitude?: number;
      /** 경도 */
      longitude?: number;
      /** 달 */
      moon: {
        /** 방위각(도) */
        azimuth?: number;
        /** 고도(도) */
        elevation?: number;
        /** 밝은 비율 */
        illumination?: number;
        /** 위상 */
        phase?: number;
        [key: string]: unknown;
      };
      /** 밤 */
      night: boolean;
      /** 북쪽 방위각(도) */
      north_azimuth?: number;
      /** 지금 */
      now: {
        /** 날짜 */
        date?: string;
        /** 시각 */
        hour?: number;
        [key: string]: unknown;
      };
      /** 행성 */
      planets?: {
        /** 방위각(도) */
        azimuth?: number;
        /** 고도(도) */
        elevation?: number;
        /** 해에서 떨어진 각(도) */
        elongation?: number;
        /** 등급 */
        magnitude?: number;
        /** 이름 */
        name?: string;
        /** 제목 */
        title?: string;
        [key: string]: unknown;
      }[];
      /** 시간 흐름 */
      running: boolean;
      /** 해 */
      sun: {
        /** 방위각(도) */
        azimuth?: number;
        /** 고도(도) */
        elevation?: number;
        [key: string]: unknown;
      };
      /** 시간 빠르기 */
      time_scale?: number;
      /** 시간대(UTC와 차이) */
      utc_offset?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: false;
  };
  /**
   * 바닥에 떨어뜨리기
   *
   * 고른 것을 바로 아래 바닥·지형·다른 물체 위까지 떨어뜨린다 (모양의 바닥이 닿게)
   *
   * MCP 도구 `transform_drop` · 묶음 transform
   */
  "transform.drop": {
    args: {
      ids?: number[];
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 거울 복사
   *
   * 고른 노드를 축 기준으로 거울처럼 뒤집는다. copy면 뒤집은 복사본을 만든다 (기본). 메시는 뒤집힌 모양으로 새 에셋이 된다
   *
   * MCP 도구 `transform_mirror` · 묶음 transform
   */
  "transform.mirror": {
    args: {
      /** 뒤집는 축 — 기본 "x" */
      axis?: "x" | "y" | "z";
      /** 복사본을 만듦 — 기본 true */
      copy?: boolean;
      ids?: number[];
      /** 거울 면 자리 (고른 것 가운데·각자·원점·값) — 기본 "selection" */
      pivot?: "selection" | "each" | "origin" | "value";
      /** 거울 면 자리 (pivot이 value일 때, 월드) — 기본 0, 단위 length */
      value?: number;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 피벗 옮기기
   *
   * 피벗(노드 원점)을 옮긴다. 모양과 자식은 제자리에 있다. mode: center(가운데), bottom(바닥 가운데), corner(상자 모서리, corner 0~7), cursor(3D 커서), point(월드 점, 꼭짓점 붙이기에 씀)
   *
   * MCP 도구 `transform_pivot` · 묶음 transform
   */
  "transform.pivot": {
    args: {
      /** 모서리 번호(x·y·z 비트) — 0~7, 기본 0 */
      corner?: number;
      ids?: number[];
      /** 어디로 */
      mode: "center" | "bottom" | "corner" | "cursor" | "point";
      /** 월드 점 — 3개 */
      point?: [number, number, number];
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 변형 기본값으로
   *
   * 위치·회전·크기를 기본값(0, 0, 1)으로 되돌린다. parts로 하나씩 고른다
   *
   * MCP 도구 `transform_reset` · 묶음 transform
   */
  "transform.reset": {
    args: {
      ids?: number[];
      /** 되돌릴 것 — 기본 ["position","rotation","scale"] */
      parts?: Array<"position" | "rotation" | "scale">;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 변형 바꾸기
   *
   * 노드마다 위치·회전(도)·크기를 준다 (준 칸만 바뀜). 기즈모 끌기와 G/R/S가 쓴다. 한 번 부른 것이 기록 하나
   *
   * MCP 도구 `transform_set` · 묶음 transform
   */
  "transform.set": {
    args: {
      items: {
        /** 1~ */
        id: number;
        /** 3개 */
        position?: [number, number, number];
        /** 3개 */
        rotation?: [number, number, number];
        /** 3개 */
        scale?: [number, number, number];
      }[];
      label?: string;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * TS를 바꾼 JS 넣기
   *
   * TS를 바꾼 JS를 넣는다 (짝 .ts가 있는 .js만, 기록 안 함)
   *
   * MCP 도구 `ui_file_compiled` · 묶음 ui · 사람만 (MCP 불가)
   */
  "ui.file.compiled": {
    args: {
      /** 이름 */
      name: string;
      /** 파일 */
      path: string;
      /** 글 */
      text: string;
    };
    result: {
      /** 바뀜 */
      changed?: boolean;
      /** 화면 */
      name?: string;
      /** 파일 */
      path?: string;
      /** 크기(바이트) */
      size?: number;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 2D 화면 파일 읽기
   *
   * 2D 화면 파일의 글을 읽는다
   *
   * MCP 도구 `ui_file_get` · 묶음 ui · 읽기만
   */
  "ui.file.get": {
    args: {
      /** 이름 */
      name: string;
      /** 파일 */
      path: string;
    };
    result: {
      /** 화면 */
      name?: string;
      /** 파일 */
      path?: string;
      /** 글 */
      text?: string;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 2D 화면 파일 목록
   *
   * 2D 화면의 파일 목록 (경로, 크기)
   *
   * MCP 도구 `ui_file_list` · 묶음 ui · 읽기만
   */
  "ui.file.list": {
    args: {
      /** 이름 */
      name: string;
    };
    result: {
      /** 진입 파일 */
      entry?: string;
      /** 파일 */
      files?: {
        /** 파일 */
        path?: string;
        /** 크기(바이트) */
        size?: number;
        [key: string]: unknown;
      }[];
      /** 화면 */
      name?: string;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 2D 화면 파일 쓰기
   *
   * 2D 화면 파일을 쓴다 (없으면 만든다). html·css·ts·js·json·svg·txt·md, 512KB까지. 에디터는 .ts를 고치면 같은 이름 .js로 바꿔 넣는다. 앱은 보이는 화면을 다시 읽는다
   *
   * MCP 도구 `ui_file_set` · 묶음 ui
   */
  "ui.file.set": {
    args: {
      /** 이름 */
      name: string;
      /** 파일 */
      path: string;
      /** 글 */
      text: string;
    };
    result: {
      /** 바뀜 */
      changed?: boolean;
      /** 화면 */
      name?: string;
      /** 파일 */
      path?: string;
      /** 크기(바이트) */
      size?: number;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 2D 화면 표 읽기
   *
   * 2D 화면 표 전체와 파일 글 (되돌리기용 날것)
   *
   * MCP 도구 `ui_get` · 묶음 ui · 읽기만
   */
  "ui.get": {
    args: Record<string, never>;
    result: {
      /** 화면 */
      screens: {
        /** 진입 파일 */
        entry: string;
        /** 파일 (경로 → 글) */
        files?: Record<string, string>;
        /** 이름 */
        name: string;
        /** 보이기 */
        visible: boolean;
      }[];
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 2D 화면 미리보기 그림 뜨기
   *
   * 2D 화면 미리보기 그림을 요청한다. 에디터가 그리면 ui.preview.get으로 PNG를 받는다 (AI가 화면을 본다)
   *
   * MCP 도구 `ui_preview_capture` · 묶음 ui
   */
  "ui.preview.capture": {
    args: {
      /** 높이 — 64~2160, 기본 720 */
      height?: number;
      /** 이름 */
      name: string;
      /** 너비 — 64~3840, 기본 1280 */
      width?: number;
    };
    result: {
      /** 요청 */
      id?: number;
      /** 화면 */
      name?: string;
      /** 안내 */
      note?: string;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 2D 화면 미리보기 그림 받기
   *
   * 2D 화면 미리보기 그림 (PNG). ready가 거짓이면 조금 뒤 다시 부른다
   *
   * MCP 도구 `ui_preview_get` · 묶음 ui · 읽기만
   */
  "ui.preview.get": {
    args: {
      /** 이름 */
      name: string;
    };
    result: {
      /** PNG (base64) */
      data?: string;
      /** 높이 */
      height?: number;
      /** 요청 */
      id?: number;
      /** 그림 형식 */
      mimeType?: string;
      /** 화면 */
      name?: string;
      /** 안내 */
      note?: string;
      /** 그림 있음 */
      ready?: boolean;
      /** 너비 */
      width?: number;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 미리보기 그림 요청
   *
   * 에디터가 그릴 미리보기 요청
   *
   * MCP 도구 `ui_preview_pending` · 묶음 ui · 읽기만 · 사람만 (MCP 불가)
   */
  "ui.preview.pending": {
    args: Record<string, never>;
    result: {
      /** 요청 */
      requests?: {
        /** 높이 */
        height?: number;
        /** 요청 */
        id?: number;
        /** 화면 */
        name?: string;
        /** 너비 */
        width?: number;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 미리보기 그림 넣기
   *
   * 에디터가 그린 미리보기 그림을 넣는다
   *
   * MCP 도구 `ui_preview_put` · 묶음 ui · 사람만 (MCP 불가)
   */
  "ui.preview.put": {
    args: {
      /** PNG (base64) */
      data: string;
      /** 요청 — 1~ */
      id: number;
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 2D 화면 표 쓰기
   *
   * 2D 화면 표를 파일 글까지 통째로 쓴다 (되돌리기용 날것, 기록 안 함)
   *
   * MCP 도구 `ui_put` · 묶음 ui
   */
  "ui.put": {
    args: {
      /** 화면 */
      screens: {
        /** 진입 파일 */
        entry: string;
        /** 파일 (경로 → 글) */
        files?: Record<string, string>;
        /** 이름 */
        name: string;
        /** 보이기 */
        visible: boolean;
      }[];
    };
    result: {
      /** 화면 */
      screens: {
        /** 진입 파일 */
        entry: string;
        /** 파일 (경로 → 글) */
        files?: Record<string, string>;
        /** 이름 */
        name: string;
        /** 보이기 */
        visible: boolean;
      }[];
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 2D 화면 폴더 읽기
   *
   * 2D 화면 폴더
   *
   * MCP 도구 `ui_root_get` · 묶음 ui · 읽기만
   */
  "ui.root.get": {
    args: Record<string, never>;
    result: {
      /** 폴더 */
      path?: string;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 2D 화면 폴더
   *
   * 2D 화면 폴더를 정한다. load(기본)면 폴더의 screens.json과 파일을 읽고(없으면 빈 표), 아니면 지금 화면을 폴더에 쓴다. 빈 글이면 메모리에만 둔다
   *
   * MCP 도구 `ui_root_set` · 묶음 ui · 사람만 (MCP 불가)
   */
  "ui.root.set": {
    args: {
      /** 폴더에서 읽기 — 기본 true */
      load?: boolean;
      /** 폴더 */
      path: string;
    };
    result: {
      /** 읽음 */
      loaded?: boolean;
      /** 폴더 */
      path?: string;
      /** 화면 수 */
      screens?: number;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 2D 화면 만들기
   *
   * 2D 화면을 만든다. template(기본 참)이면 진입 HTML·style.css·app.ts(와 바꾼 app.js)를 만든다. kind가 touch면 터치 스틱·단추 화면이다. 진입 파일은 화면 폴더 안 상대 경로(기본 index.html). 앱은 보이는 화면을 웹뷰에 띄운다
   *
   * MCP 도구 `ui_screen_add` · 묶음 ui
   */
  "ui.screen.add": {
    args: {
      /** 진입 파일 — 기본 "index.html" */
      entry?: string;
      /** 처음 파일의 종류 — 기본 "basic" */
      kind?: "basic" | "touch";
      /** 이름 */
      name: string;
      /** 처음 파일 만들기 — 기본 true */
      template?: boolean;
      /** 바로 보이기 — 기본 true */
      visible?: boolean;
    };
    result: {
      /** 화면 */
      screens: {
        /** 진입 파일 */
        entry: string;
        /** 파일 (경로 → 글) */
        files?: Record<string, string>;
        /** 이름 */
        name: string;
        /** 보이기 */
        visible: boolean;
      }[];
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 2D 화면 목록
   *
   * 게임의 2D 화면(HTML·CSS·TS 페이지) 목록: 이름, 진입 파일, 보이는지
   *
   * MCP 도구 `ui_screen_list` · 묶음 ui · 읽기만
   */
  "ui.screen.list": {
    args: Record<string, never>;
    result: {
      /** 화면 */
      screens: {
        /** 진입 파일 */
        entry: string;
        /** 파일 (경로 → 글) */
        files?: Record<string, string>;
        /** 이름 */
        name: string;
        /** 보이기 */
        visible: boolean;
      }[];
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 2D 화면 빼기
   *
   * 2D 화면을 목록에서 뺀다 (폴더의 파일은 지우지 않는다)
   *
   * MCP 도구 `ui_screen_remove` · 묶음 ui
   */
  "ui.screen.remove": {
    args: {
      /** 이름 */
      name: string;
    };
    result: {
      /** 화면 */
      screens: {
        /** 진입 파일 */
        entry: string;
        /** 파일 (경로 → 글) */
        files?: Record<string, string>;
        /** 이름 */
        name: string;
        /** 보이기 */
        visible: boolean;
      }[];
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 2D 화면 보이기·숨기기
   *
   * 2D 화면을 보이거나 숨긴다
   *
   * MCP 도구 `ui_screen_show` · 묶음 ui
   */
  "ui.screen.show": {
    args: {
      /** 이름 */
      name: string;
      /** 보이기 — 기본 true */
      visible?: boolean;
    };
    result: {
      /** 화면 */
      screens: {
        /** 진입 파일 */
        entry: string;
        /** 파일 (경로 → 글) */
        files?: Record<string, string>;
        /** 이름 */
        name: string;
        /** 보이기 */
        visible: boolean;
      }[];
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 게임 상태 값 읽기
   *
   * 게임 상태 값을 읽는다 (key가 없으면 전부)
   *
   * MCP 도구 `ui_state_get` · 묶음 ui · 읽기만
   */
  "ui.state.get": {
    args: {
      /** 키 (비우면 전부) */
      key?: string;
    };
    result: {
      /** 키 */
      key?: string;
      /** 값 */
      value?: unknown;
      /** 값 전부 */
      values?: Record<string, unknown>;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 게임 상태 값 넣기
   *
   * 게임 상태 값을 넣는다. 2D 화면은 prism.on('state')로 바뀐 값을 프레임마다 한 번 묶어 받는다 (되돌리기 기록 없음)
   *
   * MCP 도구 `ui_state_set` · 묶음 ui
   */
  "ui.state.set": {
    args: {
      /** 키 */
      key: string;
      /** 값 */
      value?: unknown;
    };
    result: {
      /** 키 */
      key: string;
      /** 값 */
      value?: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * viewer.camera.get
   *
   * 뷰어 카메라 상태(방위각, 올려본 각, 거리, 바라보는 점, 화각)
   *
   * MCP 도구 `viewer_camera_get` · 묶음 viewer · 읽기만
   */
  "viewer.camera.get": {
    args: Record<string, never>;
    result: {
      /** 거리(m) */
      distance?: number;
      /** 화각(도) */
      fov?: number;
      /** 올려본 각(도) */
      pitch?: number;
      /** 바라보는 점(m) */
      target?: number[];
      /** 방위각(도) */
      yaw?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * viewer.camera.reset
   *
   * 뷰어 카메라를 처음 자리로
   *
   * MCP 도구 `viewer_camera_reset` · 묶음 viewer
   */
  "viewer.camera.reset": {
    args: Record<string, never>;
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * viewer.camera.set
   *
   * 뷰어 카메라를 바꾼다. 준 값만 바뀐다
   *
   * MCP 도구 `viewer_camera_set` · 묶음 viewer
   */
  "viewer.camera.set": {
    args: {
      /** 거리(m) — 0.5~3000 */
      distance?: number;
      /** 눈 자리(m, 도시 기준). 주면 눈에서 target을 보도록 방위·각·거리를 잰다 — 3개 */
      eye?: [number, number, number];
      /** 화각(도) — 10~120 */
      fov?: number;
      /** 올려본 각(도) — -89~89 */
      pitch?: number;
      /** 바라보는 점(m, 도시 기준) — 3개 */
      target?: [number, number, number];
      /** 방위각(도) */
      yaw?: number;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * viewer.stats
   *
   * 뷰어 상태(백엔드, 장치, 하드웨어 광선 지원, 크기, 그린 프레임 수, 도시 삼각형·건물·소품·나무 수, 3D 뷰 글꼴과 글꼴에 없는 글자)
   *
   * MCP 도구 `viewer_stats` · 묶음 viewer · 읽기만
   */
  "viewer.stats": {
    args: Record<string, never>;
    result: {
      /** 그래픽 장치 */
      adapter?: string;
      /** 그래픽 방식 */
      backend?: string;
      /** 건물 */
      buildings?: number;
      /** 그린 프레임 */
      frames?: number;
      /** 하드웨어 광선 추적 */
      hardware_rays?: boolean;
      /** 세로(픽셀) */
      height?: number;
      /** 글꼴에 없는 글자 */
      missing_glyphs?: string;
      /** 소품 */
      props?: number;
      /** 나무 */
      trees?: number;
      /** 도시 삼각형 */
      triangles?: number;
      /** 3D 뷰 글꼴 */
      ui_font?: string;
      /** 가로(픽셀) */
      width?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 수면 높이
   *
   * 점 (x, z)(에디터 좌표, m)의 수면 높이. 3D 뷰가 그리는 수면과 같은 파도 식(바람·시각)을 CPU에서 푼다. time을 주지 않으면 지금 장면 시각. 물이 덮지 않으면 found가 거짓
   *
   * MCP 도구 `water_height` · 묶음 water · 읽기만
   */
  "water.height": {
    args: {
      /** 장면 시각 (초, 없으면 지금) — 0~ */
      time?: number;
      /** x (m) */
      x: number;
      /** z (m) */
      z: number;
    };
    result: {
      /** 찾음 */
      found: boolean;
      /** 물결 높이(m) */
      height?: number;
      /** 번호 */
      id?: number;
      /** 잔잔한 수면 높이(m) */
      level?: number;
      /** 시각(초) */
      time?: number;
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 물 정보
   *
   * 씬의 물 목록: id, 이름, 종류(ocean 바다, lake 호수, river 강, waterfall 폭포), 수면 높이(파도 없는 높이), 크기 [폭, 길이](바다는 없음), 곡선을 따라 흐르는지, 바람이 정한 유의 파고(m)와 지금 바람. 바다는 씬에 하나만 그린다 (여럿이면 첫째)
   *
   * MCP 도구 `water_info` · 묶음 water · 읽기만
   */
  "water.info": {
    args: Record<string, never>;
    result: {
      /** 물 판 */
      bodies: {
        /** 곡선 강 */
        curved?: boolean;
        /** 흐르는 빠르기(m/s) */
        flow_speed?: number;
        /** 번호 */
        id?: number;
        /** 종류 */
        kind?: string;
        /** 수면 높이(m) */
        level?: number;
        /** 이름 */
        name?: string;
        /** 미리 설정 */
        preset?: string;
        /** 크기 */
        size?: number[];
        /** 유의 파고(m) */
        wave_height?: number;
        [key: string]: unknown;
      }[];
      /** 개수 */
      count: number;
      /** 지금 그린 것 */
      drawn?: {
        /** 물 판 */
        bodies?: number;
        /** 물결 */
        ripples?: boolean;
        /** 강 LOD */
        river_lods?: number[];
        /** 카메라가 물 밑 */
        underwater?: boolean;
        /** 정점 */
        vertices?: number;
        [key: string]: unknown;
      };
      /** 바다 */
      ocean?: boolean;
      /** 바람 */
      wind?: {
        /** 방향 */
        direction?: number;
        /** 빠르기(m/s) */
        speed?: number;
        [key: string]: unknown;
      };
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 물 미리 설정
   *
   * 노드(ids, 없으면 고른 것)의 물을 미리 설정 값으로 바꾼다. 물이 없으면 붙인다. ocean 맑은 바다(끝없는 수면), lake 녹색 호수, river 흙탕 강(흐름 1.5 m/s), waterfall 폭포(흰 물살, 흐름 6 m/s). 켜짐 여부는 그대로 둔다
   *
   * MCP 도구 `water_preset` · 묶음 water
   */
  "water.preset": {
    args: {
      ids?: number[];
      /** 미리 설정 */
      name: "ocean" | "lake" | "river" | "waterfall";
    };
    result: {
      /** 번호 목록 */
      ids?: number[];
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 물 미리 설정 목록
   *
   * 물 미리 설정 목록과 각 값 (water 컴포넌트 값 모양)
   *
   * MCP 도구 `water_presets` · 묶음 water · 읽기만
   */
  "water.presets": {
    args: Record<string, never>;
    result: {
      /** 미리 설정 */
      presets: {
        /** 이름 */
        name?: string;
        /** 제목 */
        title?: string;
        /** 값 */
        value?: Record<string, unknown>;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 곡선 강
   *
   * 곡선을 따라 흐르는 강. points(월드 좌표 [x, y, z], 둘 이상, 물은 첫 점에서 끝 점으로 흐른다)로 새 강 노드를 만들고 고른다. id를 주면 그 물 노드를 곡선 강으로 바꾼다: points가 없으면 지금 판의 폭·길이·흐름 쪽을 그대로 옮긴다. 점은 curve.point로, 폭은 scene.set water width로 고친다
   *
   * MCP 도구 `water_river` · 묶음 water
   */
  "water.river": {
    args: {
      /** 바꿀 물 노드 id — 1~ */
      id?: number;
      /** 이름 (새 강) */
      name?: string;
      /** 점 (월드 좌표) — 단위 length */
      points?: [number, number, number][];
      /** 폭 (m) — 0.2~2000, 단위 length */
      width?: number;
    };
    result: {
      /** 번호 */
      id?: number;
      /** 길이 */
      length?: number;
      /** 점 */
      points?: number;
      /** 가로 */
      width?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: false;
  };
  /**
   * 물결 일으키기
   *
   * 점 (x, z)(에디터 좌표, m)의 수면을 눌렀다 놓아 물결 고리와 물에 빠지는 소리를 일으킨다 (돌·물고기·총알이 물에 떨어진 자리). 노드가 지나며 저절로 물결을 남기려면 wake 컴포넌트를 붙인다. 씬에 남지 않는다. 물이 없으면 실패한다
   *
   * MCP 도구 `water_splash` · 묶음 water
   */
  "water.splash": {
    args: {
      /** 누르는 깊이 (m) — 0.01~2, 기본 0.4, 단위 length */
      height?: number;
      /** 반지름 (m) — 0.05~20, 기본 0.6, 단위 length */
      radius?: number;
      /** x (m) */
      x: number;
      /** z (m) */
      z: number;
    };
    result: {
      /** 번호 */
      id?: number;
      /** 위치 */
      position?: number[];
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 날씨 읽기
   *
   * 날씨를 읽는다: 설정한 값(state), 지금 값(current: 바뀌는 중이면 섞는 중, 쌓인 젖음·웅덩이·눈), 카메라 자리의 값(at_view: 날씨 구역을 섞은 값), 바뀌는 진행, 날씨 구역 목록
   *
   * MCP 도구 `weather_get` · 묶음 weather · 읽기만
   */
  "weather.get": {
    args: Record<string, never>;
    result: {
      /** 쌓이고 마르는 빠르기 */
      accumulation?: Record<string, unknown>;
      /** 카메라 자리의 값 */
      at_view?: {
        /** 구름 양 */
        cloud_cover?: number;
        /** 구름 종류 */
        cloud_type?: string;
        /** 먼지 */
        dust?: number;
        /** 안개 */
        fog?: number;
        /** 돌풍 */
        gust?: number;
        /** 습도 */
        humidity?: number;
        /** 1분 번개 수 */
        lightning_rate?: number;
        /** 내리는 것 (auto는 기온으로) */
        precip_kind?: string;
        /** 강수 세기 */
        precipitation?: number;
        /** 웅덩이 */
        puddles?: number;
        /** 눈 덮임 */
        snow_cover?: number;
        /** 기온(℃) */
        temperature?: number;
        /** 젖음 */
        wetness?: number;
        /** 바람 방향(도) */
        wind_direction?: number;
        /** 바람 빠르기(m/s) */
        wind_speed?: number;
        [key: string]: unknown;
      };
      /** 바뀌는 중 */
      changing: boolean;
      /** 지금 값 */
      current: {
        /** 구름 양 */
        cloud_cover?: number;
        /** 구름 종류 */
        cloud_type?: string;
        /** 먼지 */
        dust?: number;
        /** 안개 */
        fog?: number;
        /** 돌풍 */
        gust?: number;
        /** 습도 */
        humidity?: number;
        /** 1분 번개 수 */
        lightning_rate?: number;
        /** 내리는 것 (auto는 기온으로) */
        precip_kind?: string;
        /** 강수 세기 */
        precipitation?: number;
        /** 웅덩이 */
        puddles?: number;
        /** 눈 덮임 */
        snow_cover?: number;
        /** 기온(℃) */
        temperature?: number;
        /** 젖음 */
        wetness?: number;
        /** 바람 방향(도) */
        wind_direction?: number;
        /** 바람 빠르기(m/s) */
        wind_speed?: number;
        [key: string]: unknown;
      };
      /** 켜기 */
      enabled: boolean;
      /** 지금 내리는 것 */
      falling?: "none" | "rain" | "sleet" | "snow";
      /** 미리 설정 */
      preset: string;
      /** 진행 */
      progress?: number;
      /** 남은 시간(초) */
      seconds_left?: number;
      /** 씨앗 */
      seed?: number;
      /** 목표 날씨 */
      state: {
        /** 구름 양 */
        cloud_cover?: number;
        /** 구름 종류 */
        cloud_type?: string;
        /** 먼지 */
        dust?: number;
        /** 안개 */
        fog?: number;
        /** 돌풍 */
        gust?: number;
        /** 습도 */
        humidity?: number;
        /** 1분 번개 수 */
        lightning_rate?: number;
        /** 내리는 것 (auto는 기온으로) */
        precip_kind?: string;
        /** 강수 세기 */
        precipitation?: number;
        /** 웅덩이 */
        puddles?: number;
        /** 눈 덮임 */
        snow_cover?: number;
        /** 기온(℃) */
        temperature?: number;
        /** 젖음 */
        wetness?: number;
        /** 바람 방향(도) */
        wind_direction?: number;
        /** 바람 빠르기(m/s) */
        wind_speed?: number;
        [key: string]: unknown;
      };
      /** 날씨 구역 */
      zones?: {
        /** 번호 */
        id?: number;
        /** 이름 */
        name?: string;
        /** 미리 설정 */
        preset?: string;
        /** 카메라 자리에서 먹는 정도 */
        weight_at_view?: number;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 날씨 미리 설정
   *
   * 미리 설정으로 날씨를 바꾼다: clear 맑음, partly_cloudy 구름 조금, overcast 흐림, fog 안개, drizzle 이슬비, rain 비, shower 소나기, thunderstorm 뇌우, snow 눈, blizzard 눈보라, sandstorm 모래바람. seconds에 걸쳐 바뀐다 (0이면 바로). 바람 방향은 그대로 둔다 (keep_wind가 거짓이면 미리 설정의 방향). 날씨를 켠다
   *
   * MCP 도구 `weather_preset` · 묶음 weather
   */
  "weather.preset": {
    args: {
      /** 바람 방향 그대로 — 기본 true */
      keep_wind?: boolean;
      /** 날씨 */
      name: "clear" | "partly_cloudy" | "overcast" | "fog" | "drizzle" | "rain" | "shower" | "thunderstorm" | "snow" | "blizzard" | "sandstorm";
      /** 바뀌는 데 걸리는 시간(초) — 0~3600, 기본 10 */
      seconds?: number;
    };
    result: {
      /** 쌓이고 마르는 빠르기 */
      accumulation?: Record<string, unknown>;
      /** 카메라 자리의 값 */
      at_view?: {
        /** 구름 양 */
        cloud_cover?: number;
        /** 구름 종류 */
        cloud_type?: string;
        /** 먼지 */
        dust?: number;
        /** 안개 */
        fog?: number;
        /** 돌풍 */
        gust?: number;
        /** 습도 */
        humidity?: number;
        /** 1분 번개 수 */
        lightning_rate?: number;
        /** 내리는 것 (auto는 기온으로) */
        precip_kind?: string;
        /** 강수 세기 */
        precipitation?: number;
        /** 웅덩이 */
        puddles?: number;
        /** 눈 덮임 */
        snow_cover?: number;
        /** 기온(℃) */
        temperature?: number;
        /** 젖음 */
        wetness?: number;
        /** 바람 방향(도) */
        wind_direction?: number;
        /** 바람 빠르기(m/s) */
        wind_speed?: number;
        [key: string]: unknown;
      };
      /** 바뀌는 중 */
      changing: boolean;
      /** 지금 값 */
      current: {
        /** 구름 양 */
        cloud_cover?: number;
        /** 구름 종류 */
        cloud_type?: string;
        /** 먼지 */
        dust?: number;
        /** 안개 */
        fog?: number;
        /** 돌풍 */
        gust?: number;
        /** 습도 */
        humidity?: number;
        /** 1분 번개 수 */
        lightning_rate?: number;
        /** 내리는 것 (auto는 기온으로) */
        precip_kind?: string;
        /** 강수 세기 */
        precipitation?: number;
        /** 웅덩이 */
        puddles?: number;
        /** 눈 덮임 */
        snow_cover?: number;
        /** 기온(℃) */
        temperature?: number;
        /** 젖음 */
        wetness?: number;
        /** 바람 방향(도) */
        wind_direction?: number;
        /** 바람 빠르기(m/s) */
        wind_speed?: number;
        [key: string]: unknown;
      };
      /** 켜기 */
      enabled: boolean;
      /** 지금 내리는 것 */
      falling?: "none" | "rain" | "sleet" | "snow";
      /** 미리 설정 */
      preset: string;
      /** 진행 */
      progress?: number;
      /** 남은 시간(초) */
      seconds_left?: number;
      /** 씨앗 */
      seed?: number;
      /** 목표 날씨 */
      state: {
        /** 구름 양 */
        cloud_cover?: number;
        /** 구름 종류 */
        cloud_type?: string;
        /** 먼지 */
        dust?: number;
        /** 안개 */
        fog?: number;
        /** 돌풍 */
        gust?: number;
        /** 습도 */
        humidity?: number;
        /** 1분 번개 수 */
        lightning_rate?: number;
        /** 내리는 것 (auto는 기온으로) */
        precip_kind?: string;
        /** 강수 세기 */
        precipitation?: number;
        /** 웅덩이 */
        puddles?: number;
        /** 눈 덮임 */
        snow_cover?: number;
        /** 기온(℃) */
        temperature?: number;
        /** 젖음 */
        wetness?: number;
        /** 바람 방향(도) */
        wind_direction?: number;
        /** 바람 빠르기(m/s) */
        wind_speed?: number;
        [key: string]: unknown;
      };
      /** 날씨 구역 */
      zones?: {
        /** 번호 */
        id?: number;
        /** 이름 */
        name?: string;
        /** 미리 설정 */
        preset?: string;
        /** 카메라 자리에서 먹는 정도 */
        weight_at_view?: number;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: false;
  };
  /**
   * 날씨 미리 설정 목록
   *
   * 날씨 미리 설정 목록과 각 값
   *
   * MCP 도구 `weather_presets` · 묶음 weather · 읽기만
   */
  "weather.presets": {
    args: Record<string, never>;
    result: {
      /** 미리 설정 */
      presets: {
        /** 이름 */
        name?: string;
        /** 날씨 값 */
        state?: {
          /** 구름 양 */
          cloud_cover?: number;
          /** 구름 종류 */
          cloud_type?: string;
          /** 먼지 */
          dust?: number;
          /** 안개 */
          fog?: number;
          /** 돌풍 */
          gust?: number;
          /** 습도 */
          humidity?: number;
          /** 1분 번개 수 */
          lightning_rate?: number;
          /** 내리는 것 (auto는 기온으로) */
          precip_kind?: string;
          /** 강수 세기 */
          precipitation?: number;
          /** 웅덩이 */
          puddles?: number;
          /** 눈 덮임 */
          snow_cover?: number;
          /** 기온(℃) */
          temperature?: number;
          /** 젖음 */
          wetness?: number;
          /** 바람 방향(도) */
          wind_direction?: number;
          /** 바람 빠르기(m/s) */
          wind_speed?: number;
          [key: string]: unknown;
        };
        /** 제목 */
        title?: string;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 날씨 바꾸기
   *
   * 날씨 값을 바꾼다 (준 칸만). 강수(precipitation)가 비로 내릴지 눈으로 내릴지는 기온(temperature)이 정한다: 2°C 위는 비, -1°C 아래는 눈, 그 사이는 진눈깨비. 값을 바꾸면 미리 설정 이름은 custom이 된다. seconds를 주면 그 시간에 걸쳐 바뀐다. 젖음·웅덩이·눈 덮임을 주면 쌓인 값을 바로 그 값으로 한다. 결과는 weather.get과 같다
   *
   * MCP 도구 `weather_set` · 묶음 weather
   */
  "weather.set": {
    args: {
      /** 쌓이는 빠르기 (장면 1시간당) */
      accumulation?: {
        /** 0~1000 */
        dry_per_hour?: number;
        /** 0~1000 */
        melt_per_hour?: number;
        /** 0~1000 */
        puddle_dry_per_hour?: number;
        /** 0~1000 */
        puddle_per_hour?: number;
        /** 0~1000 */
        snow_per_hour?: number;
        /** 0~1000 */
        wet_per_hour?: number;
      };
      /** 구름 덮임 (0 맑음, 1 흐림) — 0~1 */
      cloud_cover?: number;
      /** 구름 종류 (적운, 층적운, 층운, 적란운, 고적운, 권운) */
      cloud_type?: "cumulus" | "stratocumulus" | "stratus" | "cumulonimbus" | "altocumulus" | "cirrus";
      /** 먼지·모래 짙기 — 0~1 */
      dust?: number;
      /** 날씨 켜기 (구름·안개·해 세기에 들어간다) */
      enabled?: boolean;
      /** 안개 짙기 — 0~1 */
      fog?: number;
      /** 돌풍 세기 (바람 대비) — 0~1 */
      gust?: number;
      /** 습도 — 0~1 */
      humidity?: number;
      /** 번개 (1분에 몇 번) — 0~120 */
      lightning_rate?: number;
      /** 내리는 것 못 박기 (기온으로, 비, 진눈깨비, 눈) */
      precip_kind?: "auto" | "rain" | "sleet" | "snow";
      /** 강수 세기 (무엇이 내릴지는 기온이 정한다) — 0~1 */
      precipitation?: number;
      /** 웅덩이 물 높이 (비가 오면 쌓인다) — 0~1 */
      puddles?: number;
      /** 바뀌는 데 걸리는 시간(초) — 0~3600, 기본 0 */
      seconds?: number;
      /** 씨앗 (돌풍 잡음) — 0~4294967295 */
      seed?: number;
      /** 눈 덮임 (영하에 눈이 오면 쌓인다) — 0~1 */
      snow_cover?: number;
      /** 기온(°C, 2도 위는 비, -1도 아래는 눈, 그 사이는 진눈깨비) — -60~60 */
      temperature?: number;
      /** 땅 젖음 (비가 오면 쌓인다) — 0~1 */
      wetness?: number;
      /** 바람이 불어 가는 쪽(도) — -360~360 */
      wind_direction?: number;
      /** 바람 세기(m/s) — 0~100 */
      wind_speed?: number;
    };
    result: {
      /** 쌓이고 마르는 빠르기 */
      accumulation?: Record<string, unknown>;
      /** 카메라 자리의 값 */
      at_view?: {
        /** 구름 양 */
        cloud_cover?: number;
        /** 구름 종류 */
        cloud_type?: string;
        /** 먼지 */
        dust?: number;
        /** 안개 */
        fog?: number;
        /** 돌풍 */
        gust?: number;
        /** 습도 */
        humidity?: number;
        /** 1분 번개 수 */
        lightning_rate?: number;
        /** 내리는 것 (auto는 기온으로) */
        precip_kind?: string;
        /** 강수 세기 */
        precipitation?: number;
        /** 웅덩이 */
        puddles?: number;
        /** 눈 덮임 */
        snow_cover?: number;
        /** 기온(℃) */
        temperature?: number;
        /** 젖음 */
        wetness?: number;
        /** 바람 방향(도) */
        wind_direction?: number;
        /** 바람 빠르기(m/s) */
        wind_speed?: number;
        [key: string]: unknown;
      };
      /** 바뀌는 중 */
      changing: boolean;
      /** 지금 값 */
      current: {
        /** 구름 양 */
        cloud_cover?: number;
        /** 구름 종류 */
        cloud_type?: string;
        /** 먼지 */
        dust?: number;
        /** 안개 */
        fog?: number;
        /** 돌풍 */
        gust?: number;
        /** 습도 */
        humidity?: number;
        /** 1분 번개 수 */
        lightning_rate?: number;
        /** 내리는 것 (auto는 기온으로) */
        precip_kind?: string;
        /** 강수 세기 */
        precipitation?: number;
        /** 웅덩이 */
        puddles?: number;
        /** 눈 덮임 */
        snow_cover?: number;
        /** 기온(℃) */
        temperature?: number;
        /** 젖음 */
        wetness?: number;
        /** 바람 방향(도) */
        wind_direction?: number;
        /** 바람 빠르기(m/s) */
        wind_speed?: number;
        [key: string]: unknown;
      };
      /** 켜기 */
      enabled: boolean;
      /** 지금 내리는 것 */
      falling?: "none" | "rain" | "sleet" | "snow";
      /** 미리 설정 */
      preset: string;
      /** 진행 */
      progress?: number;
      /** 남은 시간(초) */
      seconds_left?: number;
      /** 씨앗 */
      seed?: number;
      /** 목표 날씨 */
      state: {
        /** 구름 양 */
        cloud_cover?: number;
        /** 구름 종류 */
        cloud_type?: string;
        /** 먼지 */
        dust?: number;
        /** 안개 */
        fog?: number;
        /** 돌풍 */
        gust?: number;
        /** 습도 */
        humidity?: number;
        /** 1분 번개 수 */
        lightning_rate?: number;
        /** 내리는 것 (auto는 기온으로) */
        precip_kind?: string;
        /** 강수 세기 */
        precipitation?: number;
        /** 웅덩이 */
        puddles?: number;
        /** 눈 덮임 */
        snow_cover?: number;
        /** 기온(℃) */
        temperature?: number;
        /** 젖음 */
        wetness?: number;
        /** 바람 방향(도) */
        wind_direction?: number;
        /** 바람 빠르기(m/s) */
        wind_speed?: number;
        [key: string]: unknown;
      };
      /** 날씨 구역 */
      zones?: {
        /** 번호 */
        id?: number;
        /** 이름 */
        name?: string;
        /** 미리 설정 */
        preset?: string;
        /** 카메라 자리에서 먹는 정도 */
        weight_at_view?: number;
        [key: string]: unknown;
      }[];
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: false;
  };
  /**
   * 번개 치기
   *
   * 번개를 지금 한 번 친다 (날씨를 꺼 두어도 된다): 하늘이 번쩍이고, 그쪽에 구름 밑에서 땅까지 줄기가 보이고, 거리만큼 늦게 천둥이 난다. azimuth를 안 주면 보는 쪽이다. 씬에 남지 않고 되돌리기 기록에도 남지 않는다
   *
   * MCP 도구 `weather_strike` · 묶음 weather
   */
  "weather.strike": {
    args: {
      /** 쪽 (엔진 방위, 도) — -360~360 */
      azimuth?: number;
      /** 거리 (m) — 100~10000, 기본 2000 */
      distance?: number;
      /** 높이 (도) — 1~80, 기본 20 */
      elevation?: number;
    };
    result: {
      /** 쪽(도) */
      azimuth?: number;
      /** 거리(m) */
      distance?: number;
      /** 천둥이 들릴 때까지(초) */
      thunder_delay?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: false;
  };
  /**
   * 바람 읽기
   *
   * 바람 방향·세기·돌풍을 읽는다 (날씨의 바람 값)
   *
   * MCP 도구 `wind_get` · 묶음 wind · 읽기만
   */
  "wind.get": {
    args: Record<string, never>;
    result: {
      /** 카메라 자리의 값 */
      at_view?: Record<string, unknown>;
      /** 방향 */
      direction: number;
      /** 켜기 */
      enabled: boolean;
      /** 돌풍 */
      gust: number;
      /** 빠르기(m/s) */
      speed: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 바람 재기
   *
   * 한 점의 바람 속도(m/s, x·y·z)를 읽는다. 돌풍 잡음까지 넣은 값으로, 그리기(풀·입자)가 쓰는 식과 같다. time을 안 주면 지금 시각
   *
   * MCP 도구 `wind_sample` · 묶음 wind · 읽기만
   */
  "wind.sample": {
    args: {
      /** 자리 (에디터 좌표, m) — 3개 */
      position: [number, number, number];
      /** 시각(초) */
      time?: number;
    };
    result: {
      /** 방향 */
      direction?: number;
      /** 빠르기(m/s) */
      speed: number;
      /** 속도(m/s) */
      velocity: number[];
      [key: string]: unknown;
    };
    argsRequired: true;
    readonly: true;
  };
  /**
   * 바람 바꾸기
   *
   * 바람을 바꾼다 (준 칸만): 불어 가는 쪽(엔진 방위, 도), 세기(m/s), 돌풍 세기. 풀·나무·천·입자·비·구름이 같은 바람을 읽는다. seconds에 걸쳐 바뀐다
   *
   * MCP 도구 `wind_set` · 묶음 wind
   */
  "wind.set": {
    args: {
      /** 불어 가는 쪽(도) — -360~360 */
      direction?: number;
      /** 돌풍 세기 (바람 대비) — 0~1 */
      gust?: number;
      /** 바뀌는 데 걸리는 시간(초) — 0~3600, 기본 0 */
      seconds?: number;
      /** 세기(m/s) — 0~100 */
      speed?: number;
    };
    result: {
      /** 카메라 자리의 값 */
      at_view?: Record<string, unknown>;
      /** 방향 */
      direction: number;
      /** 켜기 */
      enabled: boolean;
      /** 돌풍 */
      gust: number;
      /** 빠르기(m/s) */
      speed: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: false;
  };
  /**
   * 셀 올리기
   *
   * 사람이 내린 셀을 다시 올린다 (반경 밖이면 스트리밍이 다시 내릴 수 있다). cells는 "x,z" 셀 열쇠
   *
   * MCP 도구 `world_cell_load` · 묶음 world
   */
  "world.cell.load": {
    args: {
      /** 셀 열쇠 */
      cells: string[];
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 셀 내리기
   *
   * 셀을 내린다: 그 셀의 노드와 도시를 그리지도 고르지도 않는다 (씬 자료는 그대로). cells는 "x,z" 셀 열쇠
   *
   * MCP 도구 `world_cell_unload` · 묶음 world
   */
  "world.cell.unload": {
    args: {
      /** 셀 열쇠 */
      cells: string[];
    };
    result: unknown;
    argsRequired: true;
    readonly: false;
  };
  /**
   * 월드 셀
   *
   * 월드 셀 표(256 m): 상태 loaded·queued·unloaded, LOD(0 가까움·1 중간·2 멀리), 카메라에서의 거리, 도시·노드 폴리곤, 노드 수, 메모리(바이트), 예산 넘음, 사람이 내림, 일하는 셀. state로 거른다
   *
   * MCP 도구 `world_cells` · 묶음 world · 읽기만
   */
  "world.cells": {
    args: {
      /** 이 상태만 */
      state?: "loaded" | "queued" | "unloaded";
    };
    result: {
      /** 셀 */
      cells?: {
        /** 메모리(바이트) */
        bytes?: number;
        /** 셀 */
        cell?: number[];
        /** 도시 삼각형 */
        city_triangles?: number;
        /** 거리(m) */
        distance?: number;
        /** 따라가는 셀 */
        focus?: boolean;
        /** 하는 일 */
        job?: string;
        /** 셀 번호 */
        key?: string;
        /** LOD 단계 */
        lod?: number;
        /** 노드 삼각형 */
        node_triangles?: number;
        /** 노드 */
        nodes?: number;
        /** 예산 넘음 */
        over_budget?: boolean;
        /** 상태 */
        state?: string;
        /** 삼각형 */
        triangles?: number;
        /** 사람이 내림 */
        user_unloaded?: boolean;
        [key: string]: unknown;
      }[];
      /** 따라가는 자리 */
      focus?: {
        /** 셀 */
        cell?: number[];
        /** 셀 번호 */
        key?: string;
        [key: string]: unknown;
      }[];
      /** 올린 셀 */
      loaded?: number;
      /** 올린 메모리(바이트) */
      loaded_bytes?: number;
      /** 올린 삼각형 */
      loaded_triangles?: number;
      /** 원점 */
      origin?: {
        /** 원점 옮기기 켜짐 */
        active?: boolean;
        /** 카메라 자리(m) */
        camera?: number[];
        /** 원점 셀 */
        cell?: number[];
        /** 가장 먼 내용(m) */
        farthest_m?: number;
        /** 원점 셀 번호 */
        key?: string;
        /** 원점 옮긴 횟수 */
        moves?: number;
        /** 위치 정밀도(mm) */
        precision_mm?: number;
        /** 정밀도 경고 */
        precision_warn?: boolean;
        [key: string]: unknown;
      };
      /** 올리는 반경(m) */
      radius?: number;
      /** 스트리밍 */
      streaming?: boolean;
      /** 모든 셀 */
      total?: number;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
  /**
   * 일하는 셀만
   *
   * 일하는 셀만 올린다: cells("x,z")나 selection(고른 것이 든 셀). margin은 둘레 몇 셀을 더할지. 나머지 셀은 내려간다
   *
   * MCP 도구 `world_focus` · 묶음 world
   */
  "world.focus": {
    args: {
      /** 셀 열쇠 */
      cells?: string[];
      /** 둘레 셀 — 0~8, 기본 0 */
      margin?: number;
      /** 고른 것이 든 셀 — 기본 false */
      selection?: boolean;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 일하는 셀 풀기
   *
   * 일하는 셀을 풀어 카메라 둘레 반경 규칙으로 돌아간다
   *
   * MCP 도구 `world_focus_clear` · 묶음 world
   */
  "world.focus.clear": {
    args: Record<string, never>;
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 셀 합친 메시 만들기
   *
   * 멀리 보이는 셀의 합친 메시를 만든다: LOD 1은 셀의 도시와 메시 노드를 한데 모아 줄인 것(모으기 칸 cluster m), LOD 2는 2.5D 기둥 임포스터(grid×grid). cells가 비면 내용이 있는 모든 셀. 셀 내용이 바뀌면 낡음(stale)이 되어 원래 메시로 그린다
   *
   * MCP 도구 `world_hlod_build` · 묶음 world
   */
  "world.hlod.build": {
    args: {
      /** 셀 열쇠 */
      cells?: string[];
      /** LOD 1 모으기 칸(m) — 0.25~64 */
      cluster?: number;
      /** LOD 2 기둥 수(한 변) — 2~64 */
      grid?: number;
    };
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 셀 합친 메시 지우기
   *
   * 셀 합친 메시를 모두 지운다 (멀리 있는 셀도 원래 메시로 그린다)
   *
   * MCP 도구 `world_hlod_clear` · 묶음 world
   */
  "world.hlod.clear": {
    args: Record<string, never>;
    result: unknown;
    argsRequired: false;
    readonly: false;
  };
  /**
   * 원점
   *
   * 지금 원점(카메라가 든 셀)과 카메라 월드 좌표, 원점을 옮긴 횟수, 편집 원점에서 가장 먼 내용까지 거리와 float 정밀도(mm). 정밀도가 1mm보다 거칠면 precision_warn
   *
   * MCP 도구 `world_origin` · 묶음 world · 읽기만
   */
  "world.origin": {
    args: Record<string, never>;
    result: {
      /** 원점 옮기기 켜짐 */
      active?: boolean;
      /** 카메라 자리(m) */
      camera?: number[];
      /** 원점 셀 */
      cell?: number[];
      /** 가장 먼 내용(m) */
      farthest_m?: number;
      /** 원점 셀 번호 */
      key?: string;
      /** 원점 옮긴 횟수 */
      moves?: number;
      /** 위치 정밀도(mm) */
      precision_mm?: number;
      /** 정밀도 경고 */
      precision_warn?: boolean;
      [key: string]: unknown;
    };
    argsRequired: false;
    readonly: true;
  };
}

/** 명령 이름 */
export type PrismCommandName = keyof PrismCommands;
/** 명령 인자 */
export type PrismArgs<K extends PrismCommandName> = PrismCommands[K]['args'];
/** 명령 결과 (스키마에 x-result가 없으면 unknown) */
export type PrismResult<K extends PrismCommandName> = PrismCommands[K]['result'];
/** 엔진 API 판 (PRISM_ENGINE_API_VERSION) */
export declare const PRISM_ENGINE_API: 3;
