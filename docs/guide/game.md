# 게임 만들기

노드에 스크립트(TypeScript)를 붙이고 플레이를 누르면 그 자리에서 게임이 된다. 처음이라면 에디터에서 `만들기 > 예제 게임: 하늘섬 별 모으기`를 고르고 플레이를 누른다.

- `WASD` 걷기, `Shift` 뛰기, `Space` 점프, 마우스 둘러보기, `R` 다시 하기. 게임패드도 된다
- `예제 게임: 2인 미니 축구`는 한 화면에서 둘이 한다. 1번은 `WASD`와 `Space`, 2번은 화살표와 `Enter`, 패드 둘도 된다. `M`에서 키와 골 수를 바꾸고, 이긴 수는 저장된다
- `예제 게임: 5대5 축구`는 한 명을 몰고 나머지 아홉은 컴퓨터가 한다. `예제 게임: 쫓아오는 적`은 벽을 돌아 찾아오는 적을 쏘는 게임이다
- `예제 게임: 도시 운전`은 차로 관문 아홉 개를 도는 게임이다. 차단기를 밀고 지나가고, 치인 허수아비는 쓰러졌다가 일어난다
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

쓸 수 있는 전역: `scene`, `input`, `camera`, `physics`, `audio`, `ui`, `game`, `save`, `tween`, `nav`, `machine`, `bt`, `Vec3`, `wait`·`after`·`every`. 전체 타입은 [prism-game.d.ts](../../engine/bindings/ts/prism-game.d.ts)에 있고 코드 칸에서 자동완성된다. 길이는 m, 각도는 도, 시간은 초다. `import {x} from './lib/a'`로 다른 스크립트의 코드를 쓴다.

- 캐릭터: `const body = this.node.character({height, radius})` 뒤 `body.walk({speed, run, jump})`. 계단을 오르고 벽에 막힌다. 직접 움직이려면 `body.move(vx, vz)`, `body.jump()`
- 카메라: 아래 [카메라](#카메라)
- 광선과 모양: 아래 [물리](#물리)

### 디버거

스크립트 창에서 줄 번호 옆을 누르거나 F9를 누르면 중단점이 걸린다. 플레이하다 그 줄에 오면 게임이 멈추고 변수와 부른 차례가 보인다.

| 단추 | 키 | 하는 일 |
|---|---|---|
| 계속 | F8 | 다음 중단점까지 |
| 다음 줄 | F10 | 함수 안은 건너뛴다 |
| 안으로 | F11 | 부르는 함수 안으로 |
| 밖으로 | Shift+F11 | 지금 함수를 부른 곳으로 |
| 앞 줄 | Shift+F10 | 지나온 줄로 되돌아간다 |

- 게임은 중단점에 걸린 **프레임을 끝까지 돌고** 멈춘다. 에디터는 그 프레임에서 지나간 줄과 변수를 적어 두고 하나씩 보여 준다. 그래서 되돌아갈 수 있지만, 멈춘 채 변수를 바꿀 수는 없다
- 적어 둔 줄이 끝나면 게임을 한 프레임씩 넘겨 다음 줄로 간다. 한 번에 5000줄까지 적는다
- 중단점 없이 시작한 게임에는 다시 시작해야 걸린다. 그 대신 중단점이 없으면 게임이 느려지지 않는다
- 중단점은 프로젝트에 저장하지 않고, 내보낸 앱에는 들어가지 않는다
- getter와 `Proxy` 안은 읽지 않는다. 읽기만 해도 게임이 달라질 수 있기 때문이다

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

### 관절

두 몸체를 고르고 오른쪽 클릭 메뉴의 `관절로 잇기`를 누르거나 스크립트에서 잇는다. 문, 그네, 사슬, 크레인, 차단기에 쓴다.

```ts
const door = physics.join(this.node, scene.find('기둥'), {type: 'hinge', axis: [0, 1, 0], anchor: [-0.5, 0, 0], min: 0, max: 110});
door.motor(90, 200);                // 초당 90도, 200 N·m까지
if (door.value > 100) door.motor(0);
```

- 종류: `hinge`(경첩), `ball`(공), `slider`(미끄럼), `spring`(스프링), `fixed`(고정). 상대에 `null`을 주면 그 자리에 매단다
- 플레이를 시작할 때(스크립트로 이을 때는 그 순간)의 모습이 0이다. `breakForce`를 넘는 힘을 받으면 끊어진다
- 노드 하나에 관절은 하나다. 더 필요하면 몸체 아래에 빈 노드를 두고 거기에 붙인다. 관절의 자리는 그 노드의 자리다
- 아주 무거운 것을 가벼운 사슬에 매달면 이음매가 조금 벌어진다(20배 무거운 추에 열 마디 사슬로 25 mm)

### 탈것

움직임 몸체에 `탈것` 컴포넌트를, 그 아래 바퀴 노드에 `바퀴` 컴포넌트를 붙인다. 앞은 -z다. 바퀴는 차가 짐을 싣고 서 있을 때의 자리에 둔다.

```ts
update() {
  this.node.vehicle!.control();     // WASD, Space는 손 브레이크. 패드도 된다
  ui.set('speed', Math.round(this.node.vehicle!.speed * 3.6));
}
```

- 컴퓨터가 몰 때는 `drive({throttle, steer, brake, handbrake})`. 다시 부를 때까지 이어진다
- 바퀴마다 꺾기·굴리기·손 브레이크를 켜고, 접지력을 낮추면 미끄러진다. `wheels`에서 바퀴마다 밟은 노드와 미끄러지는 빠르기를 읽어 소리나 자국을 낸다
- 변속기와 엔진 회전수는 없다. 가속은 가장 빠른 값에 가까울수록 줄어든다

### 래그돌

애니메이터가 있는 모델은 준비 없이 쓰러뜨릴 수 있다.

```ts
const doll = this.node.ragdoll({velocity: [0, 2, 6]});   // 걷던 빠르기에 더한다
while (!doll.still) await wait(0.1);                    
doll.stop({fade: 0.5});                                  // 쓰러진 자리에서 애니메이션으로 돌아간다
```

- 뼈마다 그 뼈를 따르는 메시를 감싸는 상자를 만들고 공 관절로 잇는다. 손가락처럼 작은 뼈는 위 뼈에 붙는다
- 무게와 관절이 벌어지는 각은 애니메이터 노드의 `래그돌` 컴포넌트에서 고친다. 뼈마다 따로 줄 수도 있다. 그 노드를 고르면 3D 뷰에 상자가 보인다
- 쓰러져 있는 동안 캐릭터는 쉰다. 한 뼈만 밀려면 그 뼈 노드의 `impulse`를 쓴다
- 무릎과 팔꿈치도 공 관절이라 뒤로도 조금 꺾인다. 한계는 저장된 자세에서 잰다

### 천과 밧줄

만들기 메뉴의 `천`과 `밧줄`(명령은 `scene.create`의 `cloth`, `rope`)로 만든다. 편집할 때는 펴진 모습이고, 재생하면 늘어진다.

```ts
const flag = this.node.cloth!;
flag.free(flag.at(0, 0));                       // 왼쪽 위 귀퉁이를 놓는다
flag.push([0, 0, -3]);                          // 모든 점의 빠르기를 더한다 (m/s)
const rope = scene.find('Rope')!.rope!;
rope.pin(rope.count - 1, this.node, [0, 1, 0]); // 끝을 이 노드에 맨다. 노드를 따라 움직인다
rope.end;                                       // 마지막 점의 자리
```

- 천의 `고정하는 곳`과 밧줄의 `다른 끝을 맬 노드`로 처음 매는 점을 고른다. 노드를 옮기면 맨 점이 따라온다
- 콜라이더, 캐릭터, 땅에 걸린다. 바람은 날씨의 바람을 읽고, 천마다 타는 정도를 정한다
- 천은 다른 몸체를 밀지 않고, 자기 자신과는 부딪히지 않는다. 물건을 매달아 끄는 데는 관절을 쓴다
- 멈추면 계산을 쉰다. 카메라에서 150 m 넘게 떨어진 천도 쉰다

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

### 상태 기계

동작이 많아지면 `play`를 직접 부르는 대신 상태와 조건을 그려 두고 스크립트는 값만 넣는다. `애니메이션` 작업 공간의 `상태 기계` 창에서 만든다.

- 상자가 상태, 화살표가 전환이다. `전환 잇기`를 누르고 갈 상태를 누르면 이어지고, 오른쪽 칸에서 조건을 고른다
- 값은 숫자, 켜기, 방아쇠 셋이다. 방아쇠는 한 번 쓰이면 꺼지고, 0.25초 안에 쓰이지 않아도 꺼진다
- 상태 하나가 클립 하나이거나, 값으로 섞는 줄(걷기 ↔ 뛰기)이다. 층을 더하면 상체만 다른 동작을 덮는다
- 플레이 중에는 지금 상태가 밝아지고, 스크립트 없이 값을 넣어 볼 수 있다

```ts
update() {
  const a = this.node.animator!;
  a.set('speed', this.body.velocity.length());
  if (input.pressed('jump')) a.trigger('jump');
  if (a.current() === 'land') this.body.move(0, 0);
}
```

### 이동량으로 걷기 (루트 모션)

타임라인의 `이동량으로 옮기기`를 켠 클립은 뼈대가 간 만큼 캐릭터가 간다. 발이 미끄러지지 않는다. 벽에는 막힌다.
옆으로 가는 것만 쓴다. 클립 안의 회전으로 몸을 돌리지는 않는다. 길을 찾아 걷는 에이전트에서는 쓰지 않는다(에이전트가 옮긴다).

### 손, 고개, 발 맞추기 (IK)

```ts
start() {
  const a = this.node.animator!;
  a.feet(['FootL', 'FootR'], {hips: 'Hips'});   // 계단과 비탈에 발을 맞춘다
  a.look(scene.find('Enemy'), {joint: 'Head'}); // 고개로 따라 본다 (70도까지)
}
grab(handle: GameNode) { this.node.animator!.reach('HandR', handle); }   // null이면 놓는다
```

스크립트 없이 쓰려면 애니메이터 노드에 `실행 중 IK`(animik) 컴포넌트를 붙인다. 그대로 놓은 glTF 모델은 앞이 +Z라 `forward`를 맞춘다.

### 표정

glTF의 모프 타깃(blend shape)이 표정으로 들어온다. `표정` 창의 막대로 섞고 `표정 키 찍기`로 클립에 넣는다. 게임에서는 클립이 움직이거나 스크립트가 정한다.

```ts
update(dt: number) { this.node.morph('웃음', Math.min(1, this.node.morph('웃음') + dt)); }
```

## 입력

스크립트는 키가 아니라 동작 이름을 본다: `input.down('jump')`, `input.pressed('use')`, `input.value('forward')`. 표는 `창 > 스크립트 명령·입력 표`의 `입력 표`에서 고치고 프로젝트에 저장된다.

기본 동작: `forward` `back` `left` `right` `jump` `run` `use` `fire` `look-left` `look-right` `look-up` `look-down`.
키 이름은 `KeyW`·`Space`·`ShiftLeft`(KeyboardEvent.code), `Mouse0`~`Mouse2`, 패드 단추 `Pad0`~`Pad16`, 스틱 `PadAxis0-`·`PadAxis0+`.

패드는 넷까지 플레이어마다 따로 읽는다. 키보드와 마우스는 1번의 것이고 `input.keyboard(2)`로 넘긴다. `input.value('forward')`처럼 플레이어를 적지 않으면 모두 합친 값이다.

```ts
update() {
  const me = input.player(this.values.player);
  this.body.move((me.value('right') - me.value('left')) * 5, (me.value('back') - me.value('forward')) * 5);
  if (me.pressed('fire')) this.shoot();
}
```

- 꽂힘과 빠짐: `input.onPad((player, connected) => …)`, `input.pads`. 빠진 자리는 다시 꽂은 패드가 채운다
- 진동: `input.rumble(세기, 초)`는 모든 패드, `input.player(2).rumble(1, 0.3)`은 한 사람. 셋째 값은 여린 모터의 세기다. 패드가 없는 휴대폰은 기기가 떨고, 못 하는 기기에서는 아무 일도 없다
- 게임 중 키 바꾸기: `await input.rebind('jump')`가 다음에 누르는 키로 바꾸고 설정에 저장한다. `Esc`면 그만둔다. 지금 키는 `input.keys('jump')`, 처음 키로는 `input.bind('jump', null)`. 프로젝트의 입력 표는 바뀌지 않는다

### 터치 조작

`창 > 2D 화면`의 `터치 조작`이 스틱과 단추가 든 화면을 만든다. 터치 기기에서만 보이고, 스크립트는 키와 똑같이 동작 이름으로 읽는다. 어느 2D 화면에서나 속성만 적으면 된다.

| 속성 | 하는 일 |
|---|---|
| `data-stick="left right forward back"` | 스틱. 왼쪽·오른쪽·위·아래로 민 만큼 0~1. 안 쓰는 쪽은 `-` |
| `data-action="jump"` | 누르는 동안 눌린 단추. 여러 이름은 띄어 쓴다 |
| `data-look="1.5"` | 끌면 마우스처럼 둘러본다. 값은 빠르기 |
| `data-player="2"` | 이 안의 것은 2번 플레이어의 것 |
| `data-touch` | 터치 기기에서만 보인다 |

손잡이는 CSS 변수 `--x`·`--y`(-1~1)로 움직이고, 누르는 동안 `held` 클래스가 붙는다. 손가락은 따로 센다.

## 카메라

`update`에서 `camera.thirdPerson(body)`나 `camera.firstPerson(body)`를 부르거나, 한 번 `camera.follow(…)`를 불러 두면 알아서 따라간다. 직접 두려면 `camera.position`, `camera.lookAt()`.

```ts
start() {
  camera.follow([this.red, this.blue], {offset: [0, 10, 10], smooth: 0.25});  // 여럿이면 모두 보이게 물러난다
  camera.blend(1.5);                                                         // 지금 시점에서 부드럽게 넘어간다
}
onContact() { camera.shake(0.3, 0.4); }                                      // 세기(m), 시간(초)
```

벽에 막히면 당겨진다(`wall: false`로 끈다). 사람끼리 부딪혀 당겨지는 일을 막으려면 `layers`에 벽으로 볼 충돌 층을 적는다.

### 화면 나누기

```ts
start() {
  camera.split(2);                                    // 양옆. {rows: true}면 위아래, 셋은 위 하나와 아래 둘, 넷은 바둑판
  camera.view(1).follow(this.red, {turn: true});
  camera.view(2).follow(this.blue, {turn: true});     // 화면마다 따라가기·흔들림·넘어가기가 따로다
}
```

자리는 `rects: [[x, y, 너비, 높이], …]`(전체가 1)로 직접 정한다. 뒤의 화면이 위에 그려져서 작은 뒷거울이나 지도도 된다. 화면마다 따로 컬링하고 그리므로 그만큼 무거워진다. 소리와 날씨는 첫 화면의 카메라를 따른다. `camera.split(1)`이면 다시 하나다.

## 세이브

```ts
start() {
  save.version(2, (data, from) => ({...data, coins: data.coins ?? 0}));  // 옛 저장을 고친다. 읽기 전에 부른다
  this.coins = save.get('coins', 0);
}
collect() { save.set('coins', ++this.coins); }
```

- 칸: `save.open('slot-2')`, `save.slots()`, `save.clear()`. 소리 크기 같은 설정은 칸과 상관없는 `save.settings`에 둔다
- 쓴 값은 0.5초 안에, 그리고 게임이 끝날 때 파일로 간다. 바로 쓰려면 `save.flush()`. 새 파일을 다 쓴 뒤에 바꿔 끼우고 앞 저장을 `.bak`으로 남겨, 쓰다 꺼져도 앞 저장이 남는다
- 자리는 엔진이 정한다: 앱 데이터 폴더의 `saves/<게임 id>/save-<칸>.json`. 웹은 브라우저 저장소(IndexedDB)다. 한 칸에 4 MB, 100칸까지
- 에디터에서 플레이해도 저장은 남는다. `패널 > 게임 저장`에서 보고 고친다

## 태그와 풀

`scene.withTag('enemy')`는 `tag` 컴포넌트가 붙은 노드를 찾는다. 장면이 커져도 느려지지 않는다. 붙이고 떼기는 `node.addTag`, `node.removeTag`.
총알처럼 자주 나고 없어지는 것은 풀에서 꺼내 쓴다.

```ts
start() { this.shots = scene.pool(scene.find('Bullet')!, {size: 100}); }  // 숨겨 둔 노드를 복사해 둔다
fire() {
  const b = this.shots.take(this.node.worldPosition);
  if (!b) return;                       // max를 정했고 모두 나와 있다
  b.velocity = this.node.forward.scale(40);
  after(2, () => this.shots.give(b));   // 또는 총알 스크립트에서 this.node.release()
}
```

복사본의 `start`는 만들 때 한 번만 불리므로, 꺼낼 때마다 할 일은 `onTake()`에 쓴다. 돌려놓은 노드는 보이지 않고, 부딪히지 않고, 찾기에도 나오지 않는다.

## 길 찾기와 에이전트

`node.agent()`는 캐릭터에 길 찾기를 더한 것이다. 벽을 돌아가고, 서로 비키고, 길이 막히면 다시 찾는다. 빠르기와 크기는 `agent` 컴포넌트나 인자로 정한다.

```ts
start() { this.a = this.node.agent({speed: 4}); this.patrol(); }
async patrol() {
  for (;;) {
    const ok = await this.a.goTo([10, 0, 5]);   // 닿으면 true, 못 가거나 그새 다른 곳으로 보내면 false
    await wait(ok ? 2 : 0.5);
    await this.a.goTo(nav.random(this.a.feet, 8) ?? this.a.feet);
  }
}
```

- `a.follow(node)`는 `a.stop()`까지 따라간다. `a.state`, `a.remaining`, `a.path`로 지금을 본다
- 이어진 길이 없으면 갈 수 있는 데까지 간 뒤 `false`를 준다
- 길만 필요하면 `await nav.path(from, to)`. 없으면 `null`이다. 프레임마다 정해진 만큼만 찾으므로 먼 길은 늦게 오고 게임은 멈추지 않는다
- `nav.nearest(p)`는 가장 가까운 걸을 수 있는 자리, `nav.random(p, r)`은 둘레에서 걸어서 닿는 아무 자리, `nav.clear(a, b)`는 곧게 걸어갈 수 있는지다

걸을 수 있는 곳은 `길 찾기·군중` 창에서 보고 고친다. 만든 범위가 없으면 처음 쓴 자리 둘레 128 m를 쓴다. 다리와 그 아래, 건물 안 여러 층도 따로 걷는다. 게임 중에 막는 것은 충돌체뿐이고, 문처럼 멈춘 충돌체를 옮기거나 끄면 그 자리만 다시 잰다(1초 안).

- 아직 안 되는 것: 높은 데서 뛰어내리거나 뛰어 건너는 길. 칸은 창에서 정한 사람 반지름(기본 0.35 m)으로 재므로 훨씬 큰 에이전트는 좁은 틈에 걸릴 수 있다

## 행동 도구

`machine`은 상태 기계다. `update`가 다른 상태의 이름을 돌려주면 그리로 간다.

```ts
start() {
  this.brain = machine({
    idle: () => this.node.sees(this.hero, {range: 15, angle: 120}) ? 'chase' : undefined,
    chase: {
      enter: () => this.a.follow(this.hero),
      update: () => this.node.sees(this.hero, {range: 20}) ? undefined : 'idle',
      exit: () => this.a.stop(),
    },
  }, 'idle');
}
```

할 일이 많으면 행동 트리 `bt`가 편하다. `bt.first`는 프레임마다 앞에서부터 다시 보므로 급한 일을 앞에 둔다. 마디는 `true`나 아무것도 안 돌려주면 된 것, `false`면 안 된 것, `'running'`이면 아직이다. `async` 함수도 된다.

```ts
bt.run(bt.first(
  bt.when(() => this.hp < 2, () => this.runAway()),
  bt.when(() => this.node.sees(this.hero), bt.cooldown(1, () => this.shoot())),
  bt.all(() => this.a.goTo(this.post), bt.wait(2)),
));
```

`node.sees(target, {range, angle, height, layers})`는 거리와 각도 안에 있고 충돌체가 가리지 않으면 `true`다.

## 값 움직이기

```ts
await tween(this.node, {position: [0, 3, 0]}, 0.6, {ease: 'back-out'}).done;
tween(this.node, {rotation: [0, 180, 0]}, 1, {repeat: true, yoyo: true});
tween.value('#ff0000', '#00ff00', 1, (c) => ui.set('bar', c));
```

노드의 자리·돌림·크기는 많이 움직여도 된다. `tween.value` 안에서 `node.set`으로 재질 색을 바꾸는 것은 프레임마다 명령을 부르므로 몇 개에만 쓴다.

## 2D 화면

`2D 화면` 작업 공간에서 만든 화면이 게임 위에 겹친다. 스크립트가 `ui.set('score', 3)`을 하면 화면은 `prism.on('state', (v) => …)`로 받는다. 화면의 단추는 `prism.call('script.event', {name: 'restart'})`로 알리고 스크립트는 `ui.on('restart', …)`로 받는다. 게임을 시작하면 값은 모두 빈다.
웹 판의 게임 화면은 `script.event`, `ui.state.get`·`set`, `ui.screen.show`·`list`, `audio.play`·`stop`만 부를 수 있다.

## 온라인

방장의 컴퓨터가 게임을 정하고 손님은 따라간다. `net.isHost`는 혼자 할 때도 참이라 같은 스크립트로 혼자와 여럿을 함께 만든다. `만들기 > 예제 게임: 온라인 공놀이`가 아래를 모두 쓴다.

**서버.** 방을 이어 주는 중계 서버가 하나 필요하다. 저장소의 [net/relay.mjs](../../net/relay.mjs)는 파일 하나이고 Node 말고는 아무것도 필요 없다.

```
node net/relay.mjs                                   이 컴퓨터에서만. 주소는 ws://localhost:7777
node net/relay.mjs --host 0.0.0.0                    집 안의 다른 컴퓨터도. ws://192.168.x.x:7777
node net/relay.mjs --host 0.0.0.0 --port 443 --cert 인증서.pem --key 열쇠.pem      인터넷. wss://이름
```

에디터의 `온라인` 창에서 `게임 서버 정하기`에 주소를 넣으면 프로젝트에 저장된다. 게임은 이 서버 하나에만 닿고, 스크립트와 AI는 주소를 바꿀 수 없다. 인터넷의 서버는 암호화한 `wss://`만 받는다.

**방과 글.**

```ts
ui.on('host', async () => ui.set('room', await net.host({players: 8})));  // 방 번호 여섯 글자
ui.on('join', (code) => net.join(code).catch((e) => ui.set('note', e.message)));
net.on('chat', (text, from) => ui.set('chat', from + ': ' + text));
net.send('chat', '안녕');  // 방장은 모두에게, 손님은 방장에게
```

**노드 나누기.** 씬에 있던 노드는 모든 컴퓨터가 `start`에서 `net.sync(node, {score: 0})`을 부르고, 게임 중에 만드는 것은 방장만 `net.spawn(본, {at, player})`을 부른다. 방장이 옮긴 자리와 고친 `values`가 초마다 20번, 바뀐 것만 간다. 손님 쪽에서는 물리가 이 노드를 움직이지 않고, 0.1초쯤 늦춰 사이를 잇는다. 연결이 들쭉날쭉하면 0.5초까지 늦춘다.

**내 캐릭터.** `net.control`에 입력과 한 걸음을 나눠 적는다. 주인의 화면에서는 바로 움직이고, 방장이 같은 입력으로 낸 결과와 다르면 그 자리로 돌아가 뒤의 입력을 다시 밟는다.

```ts
start() {
  const me = net.of(this.node);
  if (!me) return;  // 본보기 노드
  this.body = this.node.character();
  net.control(this.node, {
    state: {wait: 0},
    input: () => ({x: input.value('right') - input.value('left'), z: input.value('back') - input.value('forward'), jump: input.down('jump')}),
    step: (i, dt, state) => {
      const l = Math.max(1, Math.hypot(i.x, i.z));  // 손님이 보낸 값이다: 크기를 맞춘다
      this.body.move(i.x / l * 5, i.z / l * 5);
      if (i.jump && this.body.grounded) this.body.jump(5);
    },
  });
}
```

지킬 것:

- `step`은 입력과 `state`만 본다. `Math.random()`, `input`, `game.time`을 쓰면 두 컴퓨터의 결과가 달라져 자꾸 되돌린다. 점수나 공처럼 남의 것을 바꾸는 일은 `if (net.isHost)` 안에서만 한다
- 들어가기 전에 바꾼 씬은 맞춰 주지 않는다. 시작 화면에서 들어가게 만든다. `game.restart`는 방에서도 나간다
- 방장이 나가면 방이 끝난다. 방장의 창이 가려지거나 접히면 브라우저가 게임을 늦춰 모두가 멈춘다
- 방장은 자기 컴퓨터에서 무엇이든 할 수 있다. 돈이나 순위가 걸린 게임에는 맞지 않는다
- 래그돌, 천, 애니메이션 상태는 저절로 나누지 않는다. `values`로 알리고 각자 재생한다
- 웹소켓은 잃은 묶음을 다시 보내므로 나쁜 연결에서는 늦어진다. 0.1초를 다투는 게임을 멀리 있는 사람과 하기에는 늦다

`net.sim.set {latency: 100, loss: 2}`로 이 컴퓨터에 들어오는 글을 늦춰 볼 수 있다.

## 저장

`.prism`에는 스크립트와 입력 표가 함께 담긴다. `.pscene`은 옆의 `<씬>.assets/scripts/`에 둔다. 고치는 원본은 `.ts`이고 엔진은 에디터가 바꿔 넣은 `.js`를 읽는다.

## 안전

- 받은 파일의 스크립트는 사람이 켜기 전에는 돌지 않는다. 플레이를 누르면 묻고, 스크립트 창에서도 켤 수 있다. AI는 켤 수 없다
- 스크립트는 엔진에 든 QuickJS-ng 안에서 돈다. 파일과 다른 프로그램에 닿는 기능은 넣지 않았고, 인터넷은 사람이 정한 게임 서버 하나에만 `net`으로 닿는다. 다른 사람이 보낸 값은 글과 수일 뿐 스크립트로 돌지 않는다. 엔진 명령은 허용한 것만 되고 파일 경로를 넘기는 인자는 거절한다
- 한도: 메모리 128 MB(웹 64 MB), 시작 5초, 한 번 부를 때 0.25초. 넘으면 그 스크립트를 멈추고 오류로 알린다
- 막지 못하는 것: 켠 스크립트는 열려 있는 씬 안의 노드를 마음대로 바꾼다(플레이를 끝내면 돌아온다). 네이티브에서는 프로세스를 나누지 않았으므로 QuickJS 자체에 허점이 있으면 막을 다른 벽이 없다. 믿지 못하는 파일은 켜지 않는다

## 빠르기

회전과 높이를 프레임마다 바꾸는 스크립트 500개를 쟀다(M 계열 맥, Release). 네이티브는 JS 1.2~2.1 ms, 플레이 전체 1.5~2.6 ms. WASM(Node)은 JS 2.1 ms, 전체 2.6 ms. JS 메모리는 1.5 MB다. 다른 빌드가 함께 돌던 때의 WASM은 JS 4.9 ms까지 나왔다. 브라우저 안에서는 재지 않았다. 잰 것은 `prism_script_tests`의 마지막 시험이다.

## AI(MCP)로

[플러그인의 MCP 설명](../../engine/plugins/script/mcp/README.md). 에디터 없이 도는 `prism_mcp`에는 TS 변환기가 없어 타입 표기가 없는 글만 돈다.

## 아직 없는 것

방장이 나가도 이어지는 방, 전용 서버에서 도는 게임, 음성 대화. 전체 목록과 고치는 순서는 [게임 기능 표준 목록](game-features.md)에 있다.
