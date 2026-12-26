# 게임 만들기

노드에 스크립트(TypeScript)를 붙이고 플레이를 누르면 그 자리에서 게임이 된다. 처음이라면 에디터에서 `만들기 > 예제 게임: 하늘섬 별 모으기`를 고르고 플레이를 누른다.

- `WASD` 걷기, `Shift` 뛰기, `Space` 점프, 마우스 둘러보기, `R` 다시 하기. 게임패드도 된다
- 마우스가 갇히면 `Esc`로 풀고, 한 번 더 누르면 게임이 끝난다. 플레이 단추를 다시 눌러도 된다. 플레이 중 바뀐 것은 모두 버리고 편집하던 씬으로 돌아온다

## 순서

1. `게임` 작업 공간의 스크립트 창에서 처음 글(3인칭·1인칭 캐릭터, 모으는 물건, 오가는 발판, 빈 스크립트)을 골라 `새로 만들기`
2. 3D 뷰에서 노드를 고르고 `고른 노드에 붙이기`. 인스펙터의 `script` 칸에서 파일을 고르거나 열 수도 있다
3. 캐릭터가 설 바닥에는 인스펙터에서 `collider`와 `body`(정적)를 붙인다. 도시의 땅과 건물은 그대로 밟힌다
4. 위 띠의 플레이 방식을 `게임`으로 두고 플레이. 스크립트가 붙은 노드가 없으면 걷기로 시작한다

오류는 스크립트 창 아래에 파일과 줄 번호로 나오고, 누르면 그 줄로 간다. 도는 게임에는 고친 글이 다시 시작할 때 들어간다.

## 스크립트

```ts
export const values = {spin: 90};          // 인스펙터에서 노드마다 바꾸는 값

export default class extends Script {
  start() {}                               // 게임이 시작될 때 (async도 된다)
  update(dt: number) {                     // 화면을 그릴 때마다
    this.node.rotation.y += this.values.spin * dt;
  }
  fixedUpdate(dt: number) {}               // 물리와 같이 1초에 60번
  onContact(other: GameNode | null, c: Contact) {}   // 닿기 시작. 땅이나 건물이면 null
  onContactEnd(other: GameNode | null, c: Contact) {}
  stop() {}                                // 노드가 없어지거나 게임이 끝날 때
}
```

쓸 수 있는 전역: `scene`, `input`, `camera`, `physics`, `audio`, `ui`, `game`, `Vec3`, `wait`·`after`·`every`. 전체 타입은 [prism-game.d.ts](../../engine/bindings/ts/prism-game.d.ts)에 있고 코드 칸에서 자동완성된다. 길이는 m, 각도는 도, 시간은 초다. `import {x} from './lib/a'`로 다른 스크립트의 코드를 쓴다.

- 캐릭터: `const body = this.node.character({height, radius})` 뒤 `body.walk({speed, run, jump})`. 계단을 오르고 벽에 막힌다. 직접 움직이려면 `body.move(vx, vz)`, `body.jump()`
- 카메라: `update`에서 `camera.thirdPerson(body)`나 `camera.firstPerson(body)`. 직접 두려면 `camera.position`, `camera.lookAt()`
- 광선과 모양: 아래 [물리](#물리)

`node.position` 같은 값은 배열 하나로 엔진과 주고받아 명령을 거치지 않는다. `node.get`·`node.set`·`game.call`은 명령을 부르므로 프레임마다 쓰지 않는다.

## 물리

충돌체와 몸 종류는 `패널 > 물리`에서 정한다. 빠른 물체도 얇은 벽이나 트리거를 건너뛰지 않는다.

```ts
export default class Rocket extends Script {
  fixedUpdate() {
    this.node.addForce([0, 30, 0]);                       // N. 한 단계 동안만이니 fixedUpdate마다 부른다
    if (input.down('Space')) this.explode();
  }
  explode() {
    for (const n of physics.overlapSphere(this.node.worldPosition, 5, {layers: '적'}))
      n.impulse(n.worldPosition.sub(this.node.worldPosition).normalize().scale(8), this.node.worldPosition);
    this.node.destroy();
  }
}
```

- 힘: `addForce(v, 점?)`, `addTorque(v)`, `impulse(v, 점?)`, `addSpin(v)`. 점은 월드 자리이고, 가운데를 벗어나면 돈다. 몸 종류가 움직임인 노드만 된다
- 찾기: `overlapSphere`·`overlapBox`·`overlapCapsule`은 겹친 노드를, `sweepSphere`·`sweepBox`·`sweepCapsule`은 옮기면서 처음 닿는 것을 준다. `raycast`는 처음 것, `raycastAll`은 모두(가까운 차례, 64개까지)
- 찾기의 마지막 값: `{layers: ['적'], ignore: this.node, triggers: true}`
- 충돌 층: `패널 > 물리`의 `충돌 층`에서 층을 더하고 서로 부딪힐 짝을 고른다. 노드의 층은 충돌체의 `layer`다. 캐릭터와 트리거에도 통한다. 표는 부딪힘에만 쓰고, 찾기는 `layers`로 고른다

## 애니메이션

뼈대와 클립이 든 glTF를 가져오면 `node.animator`로 재생한다. 캐릭터 노드에서 불러도 그 아래의 첫 애니메이터를 찾는다.

```ts
export default class extends Script {
  start() {
    // 빠르기 0·2·6 m/s에 맞는 클립을 이어 섞는다
    this.node.animator.play([[0, 'idle'], [2, 'walk'], [6, 'run']], {fade: 0.2});
  }
  update() {
    const a = this.node.animator;
    a.value(input.down('run') ? 6 : input.down('forward') ? 2 : 0);
    // 상체(Spine 아래)만 손을 흔들고, 끝나면 스며 나간다
    if (input.pressed('use')) a.play('wave', {layer: 1, mask: 'Spine', loop: false, fade: 0.15});
  }
  onAnimation(name: string, info: {clip: string}) {
    if (name === 'step') audio.play(scene.find('발소리')!);   // 타임라인에 둔 사건. 소리 노드의 이름
    if (name === 'end') console.log(info.clip, '끝');  // 되풀이하지 않는 동작이 끝났을 때
  }
}
```

- 한 번만 하고 돌아가기: `play('kick', {loop: false, then: 'idle', fade: 0.1})`
- 사건은 타임라인에서 재생 헤드를 옮기고 이름을 적은 뒤 `사건 두기`로 둔다. 같은 자리에서 다시 누르면 지운다. 프레임이 느려도 빠지지 않는다
- 스크립트 없이 재생하려면 타임라인의 `시작할 때`에서 클립을 고른다
- 플레이를 끝내면 자세도 편집하던 대로 돌아온다

## 입력

스크립트는 키가 아니라 동작 이름을 본다: `input.down('jump')`, `input.pressed('use')`, `input.value('forward')`. 표는 `창 > 스크립트 명령·입력 표`의 `입력 표`에서 고치고 프로젝트에 저장된다.

기본 동작: `forward` `back` `left` `right` `jump` `run` `use` `fire` `look-left` `look-right` `look-up` `look-down`.
키 이름은 `KeyW`·`Space`·`ShiftLeft`(KeyboardEvent.code), `Mouse0`~`Mouse2`, 패드 단추 `Pad0`~`Pad16`, 스틱 `PadAxis0-`·`PadAxis0+`.

## 2D 화면

`2D 화면` 작업 공간에서 만든 화면이 게임 위에 겹친다. 스크립트가 `ui.set('score', 3)`을 하면 화면은 `prism.on('state', (v) => …)`로 받는다. 화면의 단추는 `prism.call('script.event', {name: 'restart'})`로 알리고 스크립트는 `ui.on('restart', …)`로 받는다. 게임을 시작하면 값은 모두 빈다.
웹 판의 게임 화면은 `script.event`, `ui.state.get`·`set`, `ui.screen.show`·`list`, `audio.play`·`stop`만 부를 수 있다.

## 저장

`.prism`에는 스크립트와 입력 표가 함께 담긴다. `.pscene`은 옆의 `<씬>.assets/scripts/`에 둔다. 고치는 원본은 `.ts`이고 엔진은 에디터가 바꿔 넣은 `.js`를 읽는다.

## 안전

- 받은 파일의 스크립트는 사람이 켜기 전에는 돌지 않는다. 플레이를 누르면 묻고, 스크립트 창에서도 켤 수 있다. AI는 켤 수 없다
- 스크립트는 엔진에 든 QuickJS-ng 안에서 돈다. 파일, 인터넷, 다른 프로그램에 닿는 기능은 넣지 않았다. 엔진 명령은 허용한 것만 되고 파일 경로를 넘기는 인자는 거절한다
- 한도: 메모리 128 MB(웹 64 MB), 시작 5초, 한 번 부를 때 0.25초. 넘으면 그 스크립트를 멈추고 오류로 알린다
- 막지 못하는 것: 켠 스크립트는 열려 있는 씬 안의 노드를 마음대로 바꾼다(플레이를 끝내면 돌아온다). 네이티브에서는 프로세스를 나누지 않았으므로 QuickJS 자체에 허점이 있으면 막을 다른 벽이 없다. 믿지 못하는 파일은 켜지 않는다

## 빠르기

회전과 높이를 프레임마다 바꾸는 스크립트 500개를 쟀다(M 계열 맥, Release). 네이티브는 JS 1.2~2.1 ms, 플레이 전체 1.5~2.6 ms. WASM(Node)은 JS 2.1 ms, 전체 2.6 ms. JS 메모리는 1.5 MB다. 다른 빌드가 함께 돌던 때의 WASM은 JS 4.9 ms까지 나왔다. 브라우저 안에서는 재지 않았다. 잰 것은 `prism_script_tests`의 마지막 시험이다.

## AI(MCP)로

[플러그인의 MCP 설명](../../engine/plugins/script/mcp/README.md). 에디터 없이 도는 `prism_mcp`에는 TS 변환기가 없어 타입 표기가 없는 글만 돈다.

## 아직 없는 것

게임 저장 데이터(세이브), 여럿이 하는 게임, 스크립트 디버거(중단점), 화면 터치 조작. 전체 목록과 고치는 순서는 [게임 기능 표준 목록](game-features.md)에 있다.
