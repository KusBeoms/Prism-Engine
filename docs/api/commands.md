# Prism Engine 명령 목록

> 만든 파일: `node tools/gen-api.mjs`가 엔진 명령 정의에서 만든다. 손으로 고치지 않는다. 쓰는 법은 [README](README.md).

엔진 API 3 · 명령 374개. 게임 코드, 에디터, MCP가 같은 명령을 부른다. MCP 도구 이름은 명령 이름의 `.`을 `_`로 바꾼 것이다.

## 묶음

[align](#align) (2) · [anim](#anim) (23) · [array](#array) (3) · [asset](#asset) (12) · [audio](#audio) (17) · [city](#city) (28) · [component](#component) (4) · [cursor](#cursor) (2) · [curve](#curve) (2) · [edit](#edit) (7) · [environment](#environment) (2) · [file](#file) (11) · [fire](#fire) (2) · [fx](#fx) (5) · [game](#game) (9) · [help](#help) (2) · [inspector](#inspector) (2) · [kernel](#kernel) (2) · [layer](#layer) (7) · [layout](#layout) (1) · [light](#light) (3) · [material](#material) (10) · [mcp](#mcp) (6) · [mesh](#mesh) (10) · [nav](#nav) (15) · [net](#net) (5) · [outliner](#outliner) (6) · [particles](#particles) (5) · [physics](#physics) (11) · [play](#play) (7) · [plugin](#plugin) (4) · [render](#render) (9) · [scene](#scene) (19) · [script](#script) (19) · [selection](#selection) (6) · [settings](#settings) (2) · [shader](#shader) (6) · [sockets](#sockets) (5) · [terrain](#terrain) (9) · [texlib](#texlib) (5) · [time](#time) (2) · [transform](#transform) (5) · [ui](#ui) (27) · [view](#view) (9) · [viewer](#viewer) (4) · [water](#water) (6) · [weather](#weather) (5) · [wind](#wind) (3) · [world](#world) (8)

## align

### `align.distribute` — 간격 똑같이

MCP 도구 `align_distribute`

고른 노드를 한 축으로 간격이 똑같게 벌린다 (양 끝은 그대로). by가 gaps면 사이 틈을, centers면 가운데끼리 거리를 같게

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `axis` | `"x"` \\| `"y"` \\| `"z"` |  | 축, 기본 "x" |
| `by` | `"gaps"` \\| `"centers"` |  | 무엇을 같게 (틈·가운데), 기본 "gaps" |
| `gap` | number |  | 틈을 이 값으로 (없으면 양 끝 사이를 고르게), 0~100000, 단위 length |
| `ids` | integer[] |  |  |

### `align.nodes` — 맞추기

MCP 도구 `align_nodes`

고른 노드를 한 축으로 맞춘다: 가장 작은 쪽·가운데·큰 쪽. relative가 selection이면 고른 것 전체, first면 첫 노드, origin이면 0에 맞춘다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `axis` | `"x"` \\| `"y"` \\| `"z"` |  | 축, 기본 "x" |
| `ids` | integer[] |  |  |
| `relative` | `"selection"` \\| `"first"` \\| `"origin"` |  | 무엇에, 기본 "selection" |
| `to` | `"min"` \\| `"center"` \\| `"max"` |  | 어디에 (작은 쪽·가운데·큰 쪽), 기본 "center" |

## anim

### `anim.clip.add` — 클립 만들기

MCP 도구 `anim_clip_add`

새 클립을 만든다 (copy를 주면 그 클립을 복사). 만든 클립이 키를 찍는 클립이 된다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `copy` | integer |  | 복사할 클립, 0~ |
| `id` | integer |  | 애니메이터 노드 (없으면 고른 노드의 애니메이터), 1~ |
| `length` | number |  | 길이(초), ~3600, 기본 2 |
| `name` | string |  | 이름 |

### `anim.clip.move` — 타임라인에서 옮기기

MCP 도구 `anim_clip_move`

타임라인에 놓인 클립을 옮긴다 (다른 트랙으로도). 자석·밀어내기 규칙은 anim.clip.place와 같다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer |  | 애니메이터 노드 (없으면 고른 노드의 애니메이터), 1~ |
| `index` | integer | 예 | 트랙 안 번호, 0~ |
| `snap` | number |  | 붙는 거리(초), 0~10, 기본 0.2 |
| `start` | number | 예 | 새 시작(초), 0~100000 |
| `to_track` | integer |  | 옮길 트랙, 0~31 |
| `track` | integer | 예 | 지금 트랙, 0~ |

### `anim.clip.place` — 타임라인에 놓기

MCP 도구 `anim_clip_place`

클립을 타임라인 트랙에 놓는다 (488). 끝끼리 snap 초 안이면 자석처럼 붙고, 겹치면 겹친 클립 뒤로 민다. start가 없으면 그 트랙 끝에 붙인다. 트랙이 모자라면 만든다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `clip` | integer | 예 | 클립, 0~ |
| `id` | integer |  | 애니메이터 노드 (없으면 고른 노드의 애니메이터), 1~ |
| `snap` | number |  | 붙는 거리(초), 0~10, 기본 0.2 |
| `start` | number |  | 시작(초), 0~100000 |
| `track` | integer |  | 트랙 (0이 맨 아래), 0~31, 기본 0 |

### `anim.clip.remove` — 클립 지우기

MCP 도구 `anim_clip_remove`

클립을 지운다 (타임라인에 놓인 것도 함께)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `clip` | integer | 예 | 클립, 0~ |
| `id` | integer |  | 애니메이터 노드 (없으면 고른 노드의 애니메이터), 1~ |

### `anim.clip.set` — 클립 고치기

MCP 도구 `anim_clip_set`

클립 이름·길이를 바꾼다. root를 켜면 게임에서 그 클립의 가로 이동량으로 캐릭터를 옮긴다 (루트 모션: 벽에 막히고, 자세는 제자리에 남는다)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `clip` | integer | 예 | 클립, 0~ |
| `id` | integer |  | 애니메이터 노드 (없으면 고른 노드의 애니메이터), 1~ |
| `length` | number |  | 길이(초), ~3600 |
| `name` | string |  | 이름 |
| `root` | boolean |  | 루트 모션 (이동량으로 캐릭터 옮기기) |

### `anim.clip.unplace` — 타임라인에서 빼기

MCP 도구 `anim_clip_unplace`

타임라인에서 클립 하나를 뺀다 (클립은 남는다)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer |  | 애니메이터 노드 (없으면 고른 노드의 애니메이터), 1~ |
| `index` | integer | 예 | 트랙 안 번호, 0~ |
| `track` | integer | 예 | 트랙, 0~ |

### `anim.event.set` — 클립 사건

MCP 도구 `anim_event_set`

클립의 한 시각에 사건을 둔다(발소리, 타격). 게임에서 그 시각을 지나면 스크립트의 onAnimation(name)이 받는다. 같은 시각·이름이면 그대로 두고, remove면 그 시각(0.01초 안)의 사건을 지운다 (name을 주면 그 이름만)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `clip` | integer |  | 클립 (없으면 고른 클립), 0~ |
| `id` | integer |  | 애니메이터 노드 (없으면 고른 노드의 애니메이터), 1~ |
| `name` | string |  | 이름 |
| `remove` | boolean |  | 지우기, 기본 false |
| `time` | number |  | 시각(초, 없으면 재생 헤드), 0~3600 |

### `anim.export` — 동작 내보내기

MCP 도구 `anim_export` · 기록 안 남김

애니메이터 노드와 아래(메시·뼈대 메시 포함)를 클립과 함께 glTF(.gltf/.glb)로 내보낸다 (487). ease 키가 있는 채널은 1/30초마다 구워 같은 움직임을 남긴다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `clips` | integer[] |  | 클립 (없으면 모두) |
| `fps` | number |  | ease 굽기 초당 수, 1~240, 기본 30 |
| `id` | integer |  | 애니메이터 노드 (없으면 고른 노드의 애니메이터), 1~ |
| `path` | string | 예 | 파일 (.gltf .glb) |

### `anim.graph.drive` — 상태 기계 값 넣어 보기

MCP 도구 `anim_graph_drive` · 기록 안 남김

게임이 도는 중에 상태 기계의 값 하나를 넣어 본다 (켜기와 방아쇠는 0이나 1). 스크립트 없이 전환을 시험할 때 쓴다. 게임을 멈추면 사라지고 되돌리기 기록에 남지 않는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer |  | 애니메이터 노드 (없으면 고른 노드의 애니메이터), 1~ |
| `name` | string | 예 | 값 이름 |
| `value` | number | 예 | 값 |

### `anim.graph.info` — 상태 기계 보기

MCP 도구 `anim_graph_info` · 읽기만

상태 기계를 읽는다: 원본(graph), 쓸 수 없으면 까닭(error), 고를 수 있는 클립. 게임이 도는 중이면 층마다 지금 상태(now)와 값(live)도 준다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer |  | 애니메이터 노드 (없으면 고른 노드의 애니메이터), 1~ |

| 결과 | 형식 | 설명 |
|---|---|---|
| `clips` | string[] | 고를 수 있는 클립 |
| `error` | string | 쓸 수 없는 까닭 |
| `graph` | any | 상태 기계 원본 (없으면 null) |
| `id` | integer | 애니메이터 노드 |
| `joints` | string[] | 클립이 움직이는 관절 |
| `live` | any | 값의 지금 값 (게임 중) |
| `now` | string[] | 층마다 지금 상태 (게임 중) |

### `anim.graph.set` — 상태 기계 바꾸기

MCP 도구 `anim_graph_set`

애니메이터의 상태 기계를 통째로 바꾼다 (없으면 만든다). 먼저 anim.graph.info로 읽어 고친 것을 넣는다. 클립·값·상태 이름이 맞는지 검사하고, 틀리면 아무것도 바꾸지 않는다. graph 없이 copy에 다른 애니메이터 노드를 주면 그 상태 기계를 복사한다. 둘 다 없으면 지금 클립으로 처음 것을 만든다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `copy` | integer |  | 복사해 올 애니메이터 노드, 1~ |
| `graph` | object |  | 상태 기계 |
| `id` | integer |  | 애니메이터 노드 (없으면 고른 노드의 애니메이터), 1~ |
| `remove` | boolean |  | 상태 기계를 뗀다, 기본 false |

| 결과 | 형식 | 설명 |
|---|---|---|
| `id` | integer | 애니메이터 노드 |

### `anim.info` — 애니메이터 상태

MCP 도구 `anim_info` · 읽기만

애니메이터 상태: 클립(이름·길이·채널·키 시각), 트랙, 지금 시각·보기·길이, 키가 들어갈 클립. pose를 켜면 지금 포즈(관절마다 값과 기본자세가 아닌지), path를 주면 그 관절의 키

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer |  | 애니메이터 노드 (없으면 고른 노드의 애니메이터), 1~ |
| `node` | integer |  | 키를 볼 관절 노드, 1~ |
| `path` | string |  | 키를 볼 관절 경로 |
| `pose` | boolean |  | 지금 포즈, 기본 false |

| 결과 | 형식 | 설명 |
|---|---|---|
| `active` | integer | 고른 클립 |
| `auto_key` | boolean | 저절로 키 찍기 |
| `autoplay` | string | 게임이 시작될 때 재생할 클립 |
| `clips` | object[] | 클립 |
| `id` | integer | 애니메이터 노드 |
| `ik` | boolean | IK |
| `joints` | integer | 관절 수 |
| `key_target` | object | 키가 들어갈 곳 |
| `keys` | object[] | 키 |
| `length` | number | 길이(초) |
| `loop` | boolean | 되풀이 |
| `path` | string | 관절 |
| `pose` | object[] | 지금 포즈 |
| `range` | number[] | 재생 구간(초) |
| `time` | number | 지금 시각(초) |
| `tracks` | object[] | 트랙 |
| `view` | string | 보기 |

### `anim.key.remove` — 키 지우기

MCP 도구 `anim_key_remove`

그 시각 키를 지운다. nodes가 없고 고른 것도 애니메이터 아래가 아니면 그 시각의 모든 관절 키

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `clip` | integer |  | 클립, 0~ |
| `id` | integer |  | 애니메이터 노드 (없으면 고른 노드의 애니메이터), 1~ |
| `nodes` | integer[] |  | 관절 노드 |
| `time` | number |  | 시각 (없으면 재생 헤드), 0~ |

### `anim.key.set` — 키 찍기

MCP 도구 `anim_key_set`

고른 관절(노드)의 지금 값으로 키를 찍는다 (328). 같은 시각 키는 바꾼다. interp로 이 키에서 다음 키까지의 보간을 고른다 (491: ease 완만-급격-완만, linear 일정). value_from keep이면 값은 두고 보간만 바꾼다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `clip` | integer |  | 클립 (없으면 재생 헤드 아래), 0~ |
| `id` | integer |  | 애니메이터 노드 (없으면 고른 노드의 애니메이터), 1~ |
| `interp` | `"ease"` \\| `"linear"` |  | 보간 |
| `nodes` | integer[] |  | 관절 노드 (없으면 고른 것) |
| `props` | `"position"` \\| `"rotation"` \\| `"scale"`[] |  | 속성 |
| `time` | number |  | 시각 (없으면 재생 헤드), 0~ |
| `value_from` | `"node"` \\| `"keep"` |  | 값, 기본 "node" |

### `anim.layer.set` — 트랙 합성

MCP 도구 `anim_layer_set`

트랙 합성 방식 (489): mix는 관절마다 기본자세가 아닌 트랙끼리 평균, override는 이 트랙이 쓰는 관절을 덮음, mute는 뺌. 없는 다음 번호를 주면 트랙을 만들고, remove는 트랙을 지운다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer |  | 애니메이터 노드 (없으면 고른 노드의 애니메이터), 1~ |
| `mode` | `"mix"` \\| `"override"` \\| `"mute"` |  | 방식 |
| `remove` | boolean |  | 트랙 지우기, 기본 false |
| `track` | integer | 예 | 트랙, 0~31 |

### `anim.pose.set` — 포즈 잡기

MCP 도구 `anim_pose_set`

포즈를 잡는다 (486): 관절마다 위치·회전·크기를 주거나, ik로 손발 끝을 world 목표로 끌면 부모(팔꿈치·무릎)와 조부모(어깨·엉덩이)를 두 뼈 IK로 돌린다. key가 참(없으면 자동 키 설정)이면 바뀐 값으로 키도 찍는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer |  | 애니메이터 노드 (없으면 고른 노드의 애니메이터), 1~ |
| `ik` | object |  | 두 뼈 IK |
| `items` | object[] |  | 관절 값 |
| `key` | boolean |  | 키도 찍기 |

### `anim.rest.set` — 기본자세 다시 잡기

MCP 도구 `anim_rest_set`

지금 포즈를 바인드 포즈(기본자세)로 다시 잡는다. 층 합성에서 '안 쓰는 관절'을 가르는 기준이다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer |  | 애니메이터 노드 (없으면 고른 노드의 애니메이터), 1~ |

### `anim.set` — 애니메이터 설정

MCP 도구 `anim_set`

애니메이터 설정: 보기(clip·timeline), 키를 찍는 클립, 자동 키, IK, 되풀이, 재생 범위, 기본자세 허용치, 게임이 시작될 때 재생할 클립(autoplay)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `active` | integer |  | 키를 찍는 클립, 0~ |
| `auto_key` | boolean |  | 자동 키 |
| `autoplay` | string |  | 게임이 시작될 때 재생할 클립 이름 (비우면 없음) |
| `id` | integer |  | 애니메이터 노드 (없으면 고른 노드의 애니메이터), 1~ |
| `ik` | boolean |  | 손발 끝 끌면 IK |
| `loop` | boolean |  | 되풀이 |
| `range` | number[] |  | 재생 범위(초), 2개 |
| `tolerance_deg` | number |  | 기본자세 허용 각(도), 0~45 |
| `tolerance_m` | number |  | 기본자세 허용 거리(m), 0~1 |
| `view` | `"clip"` \\| `"timeline"` |  | 보기 |

### `anim.setup` — 애니메이터 만들기

MCP 도구 `anim_setup`

노드를 애니메이터로 만든다: 지금 이 노드와 아래 노드의 변형을 바인드 포즈(기본자세)로 잡고 빈 클립 하나를 둔다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer |  | 애니메이터 노드 (없으면 고른 노드의 애니메이터), 1~ |
| `length` | number |  | 첫 클립 길이(초), ~3600, 기본 2 |
| `name` | string |  | 첫 클립 이름, 기본 "동작 1" |

### `anim.time.set` — 시각 옮기기

MCP 도구 `anim_time_set` · 기록 안 남김

재생 헤드를 옮기고 그 시각 포즈를 노드에 보여 준다 (327 미리보기). 되돌리기 기록에 남지 않는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer |  | 애니메이터 노드 (없으면 고른 노드의 애니메이터), 1~ |
| `time` | number | 예 | 시각(초), 0~100000 |

### `morph.info` — 표정 보기

MCP 도구 `morph_info` · 읽기만

메시에 든 표정의 이름과 지금 무게 (게임 중이면 게임이 정한 값)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer |  | 표정이 있는 메시 노드나 그 위 (없으면 고른 노드), 1~ |

| 결과 | 형식 | 설명 |
|---|---|---|
| `animator` | integer | 키가 들어갈 애니메이터 (없으면 0) |
| `id` | integer | 메시 노드 |
| `morphs` | object[] | 표정 |

### `morph.key` — 표정 키 찍기

MCP 도구 `morph_key`

지금 표정을 키로 찍는다. 키를 찍는 클립의 재생 헤드 자리에 들어간다. names가 없으면 지금 0이 아니거나 클립에 이미 있는 표정 모두

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer |  | 표정이 있는 메시 노드나 그 위 (없으면 고른 노드), 1~ |
| `interp` | `"ease"` \\| `"linear"` |  | 이 키에서 다음 키까지, 기본 "ease" |
| `names` | string[] |  | 표정 이름 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `clip` | integer | 클립 |
| `keys` | integer | 찍은 표정 |
| `time` | number | 시각(초) |

### `morph.set` — 표정 정하기

MCP 도구 `morph_set`

표정의 무게를 정한다. 0이면 그대로, 1이면 다 바뀐 모양. weights로 여럿을 한 번에 바꾼다. reset을 켜면 적지 않은 것은 0이 된다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer |  | 표정이 있는 메시 노드나 그 위 (없으면 고른 노드), 1~ |
| `reset` | boolean |  | 나머지는 0으로, 기본 false |
| `weights` | object | 예 | 이름마다 무게 |

## array

### `array.apply` — 배열 다시 만들기

MCP 도구 `array_apply`

배열을 지금 값으로 다시 만든다 (복제본에 손댄 것은 사라진다)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |

### `array.bake` — 규칙 굽기

MCP 도구 `array_bake`

배열이나 오토 레이아웃을 굽는다: 규칙을 떼고 복제본을 보통 노드로 남긴다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |

### `array.make` — 배열 만들기

MCP 도구 `array_make`

고른 노드(첫 노드가 원본)로 배열을 만든다: 줄(개수·간격), 격자, 둥글게, 곡선 따라, 영역에 흩뿌리기. 규칙으로 남아 값을 고치면 다시 만든다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `angle` | number |  | 펼칠 각(도), -3600~3600 |
| `area` | number[] |  | 영역 (흩뿌리기), 3개, 단위 length |
| `axis` | `"x"` \\| `"y"` \\| `"z"` |  | 돌리는 축 (둥글게) |
| `count` | integer |  | 개수, 1~10000, 기본 3 |
| `counts` | integer[] |  | 개수 x·y·z (격자), 3개 |
| `curve` | integer |  | 곡선 노드 id (경로), 1~ |
| `density` | number |  | 밀도(m²당), 0~100 |
| `follow` | boolean |  | 곡선 방향으로 돌리기 |
| `ids` | integer[] |  |  |
| `mode` | `"linear"` \\| `"grid"` \\| `"radial"` \\| `"path"` \\| `"scatter"` |  | 방식 (줄·격자·둥글게·경로·흩뿌리기), 기본 "linear" |
| `name` | string |  | 이름, 기본 "배열" |
| `offset` | number[] |  | 간격 (줄), 3개, 단위 length |
| `rotate_jitter` | number |  | 회전 흔들기(도), 0~180 |
| `scale_jitter` | number |  | 크기 흔들기, 0~0.95 |
| `seed` | integer |  | 씨앗, 0~2147483647 |
| `spacing` | number[] |  | 간격 x·y·z (격자), 3개, 단위 length |
| `step` | number |  | 경로 간격(m), 0~100000, 단위 length |

## asset

### `asset.folder.create` — 새 에셋 폴더

MCP 도구 `asset_folder_create` · 기록 안 남김

에셋 폴더(작업 폴더의 assets 아래)에 새 폴더를 만든다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `path` | string | 예 | 폴더 (예: 가구/의자) |

### `asset.list` — 에셋 목록

MCP 도구 `asset_list` · 읽기만

에셋 목록: 메시·프리팹·재질, 폴더. query는 이름에 든 글자, kind는 종류, folder는 그 폴더만(아래 폴더 포함). folders에는 거르기와 상관없이 모든 폴더가 온다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `folder` | string |  | 폴더 (없으면 모두) |
| `kind` | `"all"` \\| `"mesh"` \\| `"prefab"` \\| `"material"` |  | 종류, 기본 "all" |
| `query` | string |  | 찾기, 기본 "" |

| 결과 | 형식 | 설명 |
|---|---|---|
| `folders` | string[] | 폴더 |
| `items` | object[] | 에셋 |
| `root` | string | 에셋 폴더 |

### `asset.move` — 에셋 옮기기

MCP 도구 `asset_move` · 기록 안 남김

에셋을 다른 폴더로 옮긴다. 씬은 id로 잇기 때문에 옮겨도 링크가 남는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `folder` | string | 예 | 폴더 (빈 글이면 맨 위) |
| `id` | string | 예 | 에셋 id |

### `asset.place` — 에셋 놓기

MCP 도구 `asset_place`

에셋을 지금 씬에 놓는다 (에셋 브라우저에서 3D 뷰로 끌어 놓기, 두 번 누르기). position이 있으면 바닥 가운데를 거기에

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | string | 예 | 에셋 id |
| `parent` | integer |  | 부모 id, 0~ |
| `position` | number[] |  | 자리 (월드), 3개 |

### `asset.preview` — 에셋 미리보기

MCP 도구 `asset_preview` · 읽기만

재질의 바탕색 그림을 줄인 미리보기(PNG 데이터 주소). 처음 부르면 뒤에서 만들기 시작하고 pending에 넣는다: 조금 뒤 같은 id로 다시 부른다. 그림이 없거나 읽지 못하는 재질은 none에 넣는다 (바탕색은 asset.list의 color)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | string[] | 예 | 재질 id들 |
| `size` | integer |  | 한 변 (화소), 16~256, 기본 128 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `none` | string[] | 그림이 없거나 못 읽음 |
| `pending` | string[] | 만드는 중 |
| `ready` | object[] | 만든 그림 |

### `asset.rename` — 에셋 이름 바꾸기

MCP 도구 `asset_rename` · 기록 안 남김

에셋 이름을 바꾼다 (파일 이름도). id는 그대로라 씬의 링크가 남는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | string | 예 | 에셋 id |
| `name` | string | 예 | 새 이름 |

### `asset.usages` — 쓰는 곳 찾기

MCP 도구 `asset_usages` · 읽기만

에셋을 쓰는 곳: 모든 씬의 노드(메시·프리팹 복사본)와, 그 메시를 담은 프리팹

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | string | 예 | 에셋 id |

| 결과 | 형식 | 설명 |
|---|---|---|
| `nodes` | object[] | 쓰는 노드 |
| `prefabs` | object[] | 담은 프리팹 |

### `prefab.apply` — 원본에 반영

MCP 도구 `prefab_apply`

복사본에서 바꾼 것을 원본(프리팹)에 반영한다. 모든 씬의 다른 복사본이 따라오고, 그쪽에서 덮어쓴 칸은 그대로 남는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer |  | 복사본(또는 그 안의) 노드 id, 1~ |

### `prefab.create` — 프리팹 만들기

MCP 도구 `prefab_create`

고른 노드(여럿이면 묶어서)를 재사용 원본(프리팹)으로 저장하고, 고른 것은 그 복사본이 된다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |
| `name` | string |  | 이름 (없으면 노드 이름) |

### `prefab.overrides` — 덮어쓴 칸

MCP 도구 `prefab_overrides` · 읽기만

프리팹 복사본에서 원본과 다르게 바꾼 칸(덮어쓰기)과 덧붙인 노드

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer |  | 복사본(또는 그 안의) 노드 id, 1~ |

| 결과 | 형식 | 설명 |
|---|---|---|
| `added` | number[] | 덧붙인 노드 |
| `instance` | integer | 복사본 노드 |
| `name` | string | 이름 |
| `overrides` | object[] | 덮어쓴 칸 |
| `prefab` | string | 프리팹 id |

### `prefab.revert` — 원본 값으로

MCP 도구 `prefab_revert`

덮어쓴 칸을 원본 값으로 되돌린다. component·key를 주면 그 칸만, 없으면 그 노드 전부(복사본 맨 위면 아래까지 원본대로)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `component` | string |  | 컴포넌트 |
| `id` | integer |  | 노드 id, 1~ |
| `key` | string |  | 칸 |

### `prefab.unpack` — 프리팹 풀기

MCP 도구 `prefab_unpack`

프리팹 복사본을 보통 노드로 푼다 (원본과의 연결을 끊는다)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |

## audio

### `audio.ambience.info` — 지금 바탕 소리

MCP 도구 `audio_ambience_info` · 읽기만

지금 바탕 소리: 쓰는 값(비·눈·바람·돌풍·천둥·젖음)과 어디서 왔는지(weather = 날씨, manual = 손으로 준 값), 하늘이 열린 몫(0 지붕 밑 .. 1 열린 하늘), 지붕 너머 남는 몫(세 대역), 땅 단단함, 아직 들리지 않은 천둥 수, 들리는 물·불(종류·자리·거리·크기·벽 너머 남는 몫), 설정

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `gust` | number | 돌풍 |
| `hardness` | number | 땅 단단함 |
| `rain` | number | 비 |
| `roof` | number[] | 지붕에 막히는 정도(낮은·가운데·높은 소리) |
| `settings` | object | 설정 |
| `sky` | number | 하늘이 트인 정도 |
| `snow` | number | 눈 |
| `source` | `"weather"` \\| `"manual"` | 출처 |
| `sources` | object[] | 물·불 소리 |
| `thunder` | number | 1분 천둥 수 |
| `thunder_coming` | integer | 오는 천둥 |
| `wet` | number | 땅 젖음 |
| `wind` | number | 바람 |

### `audio.ambience.set` — 비·바람 소리 설정

MCP 도구 `audio_ambience_set`

비·바람·천둥 바탕 소리 설정 (준 칸만). follow_weather가 켜져 있으면(기본) 날씨(자연현상)를 따르고, 날씨가 없거나 끄면 손으로 준 rain(0..1)·snow(0..1)·wind(m/s)·gust(0..1)·thunder(1분 번개 수)·wet(땅 젖음 0..1)를 쓴다. gain은 바탕 소리 크기, water_gain·fire_gain·explosion_gain은 물 판·불 영역·폭발 자리에서 나는 소리 크기(0이면 끔, gain도 곱한다). 날씨를 따르면 천둥은 화면 번개마다 그쪽에서 거리만큼 늦게 난다. 지붕 밑이면 비가 둔해지고, 빗방울 소리는 땅 소리 재질(audio.contact.set ground)을 따른다. 씬에 남고 되돌릴 수 있다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `explosion_gain` | number |  | 폭발 소리 크기, 0~4, 기본 1 |
| `fire_gain` | number |  | 불 소리 크기, 0~4, 기본 1 |
| `follow_weather` | boolean |  | 날씨 따르기, 기본 true |
| `gain` | number |  | 바탕 소리 크기, 0~4, 기본 1 |
| `gust` | number |  | 돌풍 (0..1), 0~1, 기본 0.3 |
| `rain` | number |  | 비 (0..1), 0~1, 기본 0 |
| `snow` | number |  | 눈 (0..1), 0~1, 기본 0 |
| `thunder` | number |  | 천둥 (1분 번개 수), 0~60, 기본 0 |
| `water_gain` | number |  | 물 소리 크기, 0~4, 기본 1 |
| `wet` | number |  | 땅 젖음 (0..1), 0~1, 기본 0 |
| `wind` | number |  | 바람 (m/s), 0~60, 기본 0 |

### `audio.clip.check` — 소리 파일 확인

MCP 도구 `audio_clip_check` · 읽기만

소리 파일(.wav)이나 내장 소리(tone:440·noise·hum·chime)를 읽어 본다: 길이·표본율·채널

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `clip` | string | 예 | 소리 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `channels` | integer | 채널 |
| `rate` | integer | 표본율(Hz) |
| `seconds` | number | 길이(초) |

### `audio.contact.info` — 접촉 소리 상태

MCP 도구 `audio_contact_info` · 읽기만

접촉 소리 상태: 설정, 지금 우는 부딪힘·긁힘·굴림 소리 수, 받은·버린 사건 수, 마지막 사건들(종류, 두 재질, 세기, 속도)

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `continuous` | integer | 긁힘·굴림 소리 |
| `dropped` | integer | 버린 사건 |
| `enabled` | boolean | 켜기 |
| `events` | integer | 받은 사건 |
| `gain` | number | 접촉 소리 크기 |
| `ground` | string | 땅 재질 |
| `impacts` | integer | 부딪히는 소리 |
| `recent` | object[] | 마지막 사건 |

### `audio.contact.set` — 접촉 소리 설정

MCP 도구 `audio_contact_set`

플레이 중 물리 접촉에서 나는 부딪힘·긁힘·굴림 소리 설정 (준 칸만): 켜기, 크기, 가장 약한 부딪힘(N·s), 소리를 만드는 거리(m), 땅의 소리 재질. 씬에 남고 되돌릴 수 있다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `enabled` | boolean |  | 접촉 소리 켜기, 기본 true |
| `gain` | number |  | 크기, 0~4, 기본 1 |
| `ground` | `"generic"` \\| `"concrete"` \\| `"brick"` \\| `"plaster"` \\| `"drywall"` \\| `"tile"` \\| `"ceramic"` \\| `"stone"` \\| `"marble"` \\| `"glass"` \\| `"wood"` \\| `"plywood"` \\| `"metal"` \\| `"plastic"` \\| `"rubber"` \\| `"linoleum"` \\| `"carpet"` \\| `"fabric"` \\| `"acoustic_panel"` \\| `"grass"` \\| `"dirt"` \\| `"gravel"` \\| `"snow"` \\| `"water"` |  | 땅 소리 재질 (보통 단단한 면, 콘크리트, 벽돌, 회벽(매끈), 석고보드 벽, 타일, 도자기, 돌, 대리석, 유리, 나무, 합판, 금속(강철), 플라스틱, 고무, 리놀륨 바닥, 카펫, 천(커튼), 흡음재, 풀밭, 흙, 자갈, 눈, 물·얼음), 기본 "concrete" |
| `max_distance` | number |  | 소리를 만드는 거리 (m), 1~10000, 기본 60 |
| `min_impulse` | number |  | 가장 약한 부딪힘 (N·s), 0~100, 기본 0.02 |

### `audio.contact.test` — 접촉 소리 들어 보기

MCP 도구 `audio_contact_test` · 기록 안 남김

두 재질이 부딪히거나(impact) 긁히거나(slide) 구르는(roll) 소리를 바로 들어 본다 (플레이 없이). a·b는 프리셋 이름이나 재질 id. speed는 m/s, strength는 부딪힘 충격량(N·s) 또는 누르는 힘(N), size는 물체 크기(m, 높이를 정한다), seconds는 긁힘·굴림 길이. 기록에 남지 않는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `a` | string | 예 | 재질 A (프리셋이나 재질 id) |
| `b` | string | 예 | 재질 B (프리셋이나 재질 id) |
| `kind` | `"impact"` \\| `"slide"` \\| `"roll"` |  | 종류 (부딪힘·긁힘·굴림), 기본 "impact" |
| `seconds` | number |  | 긁힘·굴림 길이 (초), 0.1~10, 기본 1.5 |
| `size_a` | number |  | A 크기 (m), 0.01~100, 기본 0.3 |
| `size_b` | number |  | B 크기 (m), 0.01~100, 기본 2 |
| `speed` | number |  | 속도 (m/s), 0~50, 기본 2 |
| `strength` | number |  | 세기 (N·s 또는 N), 0~10000, 기본 1 |

### `audio.env.info` — 지금 공간

MCP 도구 `audio_env_info` · 읽기만

듣는 자리의 공간: 방 크기(m), 막힌 정도(0 열린 들판 .. 1 닫힌 방), 잔향 시간 RT60(초, 낮음 <300 Hz·가운데·높음 >3 kHz), 잔향 크기, 초기 반사(반사점과 세 대역 크기), 모은 벽 상자 수, 소리마다 벽 너머 남는 몫(세 대역)·도플러 배율, 설정

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `boxes` | number | 소리를 막는 상자 |
| `enclosure` | number | 막힌 정도 |
| `reflections` | any[] | 초기 반사 |
| `room` | number | 방 크기 |
| `rt60` | number[] | 잔향 시간(낮은·가운데·높은 소리, 초) |
| `settings` | object | 설정 |
| `voices` | any[] | 들리는 소리 |
| `wet` | number | 잔향 크기 |

### `audio.env.set` — 공간 음향 설정

MCP 도구 `audio_env_set`

공간 음향 설정 (준 칸만): 잔향, 초기 반사, 벽 너머 막힘(투과 손실), 도플러, 머리 전달(HRTF, 끄면 좌우 크기만), 잔향 크기, 소리 빠르기(m/s). 씬에 남고 되돌릴 수 있다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `doppler` | boolean |  | 도플러, 기본 true |
| `hrtf` | boolean |  | 머리 전달 (HRTF), 기본 true |
| `occlusion` | boolean |  | 벽 너머 막힘, 기본 true |
| `reflections` | boolean |  | 초기 반사, 기본 true |
| `reverb` | boolean |  | 잔향, 기본 true |
| `reverb_gain` | number |  | 잔향 크기, 0~4, 기본 1 |
| `speed_of_sound` | number |  | 소리 빠르기 (m/s), 50~2000, 기본 343 |

### `audio.get` — 소리 설정 원본 읽기

MCP 도구 `audio_get` · 읽기만

지금 씬의 소리 설정 원본 (되돌리기용 날것). 없으면 audio는 null

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `audio` | any | 소리 설정 원본 |
| `scene` | string | 씬 |

### `audio.info` — 소리 상태

MCP 도구 `audio_info` · 읽기만

소리 상태: 장치가 열렸는지, 전체 크기, 듣는 자리, 소리 노드마다 값과 재생 중인지·지금 들리는 크기·좌우(-1 왼쪽, 1 오른쪽)·거리

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `device` | boolean | 소리 장치 열림 |
| `listener` | number[] | 듣는 자리 |
| `master` | number | 전체 크기 |
| `rate` | integer | 표본율(Hz) |
| `sources` | object[] | 소리 노드 |

### `audio.material.of` — 노드의 소리 재질

MCP 도구 `audio_material_of` · 읽기만

노드가 실제로 쓰는 소리 재질과 어디서 왔는지 (from: body = 몸체의 sound_material, material = 재질의 소리 값, guess = 재질 이름·PBR로 짐작, default = 재질 없음). id가 없으면 고른 노드

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer |  | 노드 (없으면 고른 것), 1~ |

| 결과 | 형식 | 설명 |
|---|---|---|
| `from` | `"body"` \\| `"material"` \\| `"guess"` \\| `"default"` | 값의 출처 |
| `id` | integer | 노드 |
| `material` | string | 재질 |
| `values` | object | 값 |

### `audio.material.presets` — 소리 재질 프리셋

MCP 도구 `audio_material_presets` · 읽기만

소리 재질 프리셋 목록: 이름, 한국어 이름, 값(흡음·산란·투과 손실 옥타브 7칸 125 Hz~8 kHz, 밀도·영률·감쇠·단단함·거칠기)과 값의 출처

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `bands_hz` | number[] | 주파수 띠(Hz) |
| `presets` | object[] | 미리 설정 |

### `audio.material.set` — 재질 소리 값 바꾸기

MCP 도구 `audio_material_set`

재질의 소리 값을 바꾼다 (준 칸만, reset이면 먼저 프리셋으로). material.set {acoustic}과 같은 일을 칸 하나씩 고르기 쉽게 한 것. 그 재질을 쓰는 모든 물체의 부딪힘·반사·투과가 바로 바뀐다. 되돌릴 수 있다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `absorption` | number[] |  | 흡음 (125 Hz~8 kHz 옥타브 7칸), 7개 |
| `damping_alpha` | number |  | 질량 감쇠 (1/s), 0~10000 |
| `damping_beta` | number |  | 강성 감쇠 (s), 0~0.001 |
| `density` | number |  | 밀도 (kg/m³), 1~30000 |
| `hardness` | number |  | 부딪힘 단단함, 0~1 |
| `impact_clips` | string[] |  | 부딪힘 녹음 (.wav, 여럿이면 번갈아) |
| `material` | string | 예 | 재질 |
| `poisson` | number |  | 푸아송 비, 0~0.5 |
| `preset` | `"generic"` \\| `"concrete"` \\| `"brick"` \\| `"plaster"` \\| `"drywall"` \\| `"tile"` \\| `"ceramic"` \\| `"stone"` \\| `"marble"` \\| `"glass"` \\| `"wood"` \\| `"plywood"` \\| `"metal"` \\| `"plastic"` \\| `"rubber"` \\| `"linoleum"` \\| `"carpet"` \\| `"fabric"` \\| `"acoustic_panel"` \\| `"grass"` \\| `"dirt"` \\| `"gravel"` \\| `"snow"` \\| `"water"` |  | 소리 프리셋 |
| `reset` | boolean |  | 바꾼 값 모두 지우고 프리셋으로 |
| `roll_clip` | string |  | 굴림 녹음 (되풀이) |
| `roughness` | number |  | 긁힘 거칠기, 0~1 |
| `scattering` | number |  | 산란, 0~1 |
| `scrape_clip` | string |  | 긁힘 녹음 (되풀이) |
| `thickness` | number |  | 두께 (m, 투과 계산), 0.0001~10 |
| `transmission_db` | number[] |  | 투과 손실 dB (옥타브 7칸), 7개 |
| `young` | number |  | 단단함 (영률, Pa), 1000~1000000000000 |

### `audio.play` — 소리 재생

MCP 도구 `audio_play` · 기록 안 남김

소리 노드를 처음부터 재생한다 (344). ids가 없으면 고른 노드(아래 포함)의 소리, all이면 씬의 켜진 소리 모두. 듣는 자리는 3D 뷰 카메라. 기록에 남지 않는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `all` | boolean |  | 모두, 기본 false |
| `ids` | integer[] |  | 소리 노드 |

### `audio.put` — 소리 설정 원본 쓰기

MCP 도구 `audio_put` · 기록 안 남김

씬의 소리 설정 원본을 통째로 쓴다 (되돌리기용 날것, 기록 안 함). audio가 null이면 기본값으로

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `audio` | any | 예 |  |
| `scene` | string | 예 |  |

### `audio.set` — 소리 전체 크기

MCP 도구 `audio_set` · 기록 안 남김

소리 전체 크기 (모든 소리에 곱한다). 기록에 남지 않는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `master` | number | 예 | 전체 크기, 0~4 |

### `audio.stop` — 소리 멈춤

MCP 도구 `audio_stop` · 기록 안 남김

소리를 멈춘다 (344). ids가 없고 고른 노드에도 소리가 없으면 모두

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `all` | boolean |  | 모두, 기본 false |
| `ids` | integer[] |  | 소리 노드 |

## city

### `city.block.parcels` — 블록을 필지로

MCP 도구 `city_block_parcels`

점을 둘러싼 도로들의 앞면을 폭만큼 나눠 필지를 만든다. 필지에는 점이 든 구역을 붙인다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `at` | number[] | 예 | 블록 안의 점, 2개 |
| `corner` | number |  | 교차로에서 띄울 거리(m), 0~60, 기본 10 |
| `depth` | number |  | 필지 깊이(m), 6~200, 기본 25 |
| `width` | number |  | 필지 폭(m), 6~200, 기본 20 |

### `city.building.info` — 건물 정보

MCP 도구 `city_building_info` · 읽기만

건물 하나의 자리·크기·스타일·층수 (자동으로 생긴 것 포함)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | string | 예 | 건물 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `d` | number | 세로(m) |
| `floors` | integer | 층수 |
| `generated` | boolean | 자동으로 생김 |
| `height` | number | 높이(m) |
| `id` | string | 건물 |
| `rot` | number | 방향(도) |
| `style` | string | 스타일 |
| `w` | number | 가로(m) |
| `x` | number | X(m) |
| `z` | number | Z(m) |

### `city.building.move` — 건물 옮기기

MCP 도구 `city_building_move`

건물을 옮긴다. 자동으로 생긴 건물은 손으로 고친 것으로 남아 다시 생성해도 그 자리를 지킨다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | string | 예 | 건물 |
| `rot` | number |  | 방향(도), -360~360 |
| `x` | number | 예 | -20000~20000 |
| `z` | number | 예 | -20000~20000 |

### `city.building.pick` — 건물 고르기

MCP 도구 `city_building_pick` · 읽기만

점에 있는 건물 (자동으로 생긴 것 포함)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `at` | number[] | 예 | 점, 2개 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `building` | object | 건물 |
| `found` | boolean | 찾음 |

### `city.building.remove` — 건물 지우기

MCP 도구 `city_building_remove`

건물을 지운다. 자동으로 생긴 건물은 그 자리를 건축 금지로 남겨 다시 생성해도 비워 둔다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | string | 예 | 건물 |

### `city.building.style` — 건물 스타일

MCP 도구 `city_building_style`

건물 스타일을 바꾼다. 자동으로 생긴 건물은 다시 생성해도 지킨다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | string | 예 | 건물 |
| `style` | `"house"` \\| `"shop"` \\| `"apartment"` \\| `"office"` \\| `"highrise"` \\| `"civic"` \\| `"barn"` \\| `"lodge"` \\| `"landmark"` | 예 | 스타일 (주택, 가게, 아파트, 사무실, 고층, 공공, 헛간, 산장, 랜드마크) |

### `city.edits.list` — 손으로 고친 것

MCP 도구 `city_edits_list` · 읽기만

손으로 고친 것(건물 옮김·스타일·지움, 건축 금지) 목록과 다시 생성한 뒤에도 지켜졌는지

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `items` | object[] | 손으로 고친 것 |
| `kept` | integer | 지켜진 것 |
| `lost` | integer | 못 지킨 것 |

### `city.edits.revert` — 손으로 고친 것 되돌리기

MCP 도구 `city_edits_revert`

손으로 고친 것 하나를 빼서 생성 규칙대로 돌린다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | string | 예 | 고친 것 id |

### `city.get` — 도시 원본 읽기

MCP 도구 `city_get` · 읽기만

지금 씬의 도시 원본 (되돌리기용 날것). 없으면 city는 null

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `city` | any | 도시 원본 |
| `scene` | string | 씬 |

### `city.import` — 지도 가져오기

MCP 도구 `city_import`

OpenStreetMap(.osm), GeoJSON, Shapefile(.shp+.dbf)에서 실제 도로·건물·땅 쓰임을 가져온다. new는 가져온 곳 크기의 평평한 땅에 새 도시로, add는 지금 도시에 더한다(좌표는 지금 원점 기준)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `buildings` | boolean |  | 건물, 기본 true |
| `mode` | `"new"` \\| `"add"` |  | 새 도시로 / 지금 도시에 더하기, 기본 "new" |
| `path` | string | 예 | 파일 (.osm .geojson .json .shp) |
| `roads` | boolean |  | 도로, 기본 true |
| `zones` | boolean |  | 땅 쓰임(구역), 기본 true |

### `city.info` — 도시 요약

MCP 도구 `city_info` · 읽기만

도시 요약: 도로·구역·건물·소품·교차로 수, 마지막에 바뀐 칸 수, 생성 시간(ms)

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `buildings` | integer | 건물 |
| `cells` | integer | 도시 칸 |
| `changed_cells` | integer | 마지막에 바뀐 칸 |
| `edits` | integer | 손으로 고친 것 |
| `junctions` | integer | 교차로 |
| `ms` | number | 생성 시간(ms) |
| `ok` | boolean | 생성됨 |
| `own` | boolean | 이 씬의 도시 |
| `parcels` | integer | 필지 |
| `props` | integer | 소품 |
| `rejected` | integer | 거른 것 |
| `revision` | integer | 고친 횟수 |
| `roads` | integer | 도로 |
| `warnings` | integer | 경고 |
| `zones` | integer | 구역 |

### `city.new` — 새 도시

MCP 도구 `city_new`

도시를 새로 시작한다: 예시 도시(sample) 또는 평평한 빈 땅(empty)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `from` | `"sample"` \\| `"empty"` |  | 시작, 기본 "empty" |
| `size` | number |  | 빈 땅 한 변(m), 100~4000, 기본 400 |

### `city.props.along` — 도로 따라 소품

MCP 도구 `city_props_along`

가로등·나무·표지판 등을 도로 등급을 따라 간격 맞춰 늘어놓는다. 같은 종류·등급 규칙이 있으면 바꾼다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `kind` | `"lamp"` \\| `"tree"` \\| `"sign"` \\| `"bench"` \\| `"bin"` \\| `"bollard"` | 예 | 종류 |
| `offset` | number |  | 가장자리에서(m), 0~50, 기본 0.6 |
| `roadClass` | `"expressway"` \\| `"arterial1"` \\| `"arterial2"` \\| `"collector"` \\| `"local"` | 예 | 도로 등급 |
| `side` | `"both"` \\| `"left"` \\| `"right"` \\| `"stagger"` \\| `"median"` |  | 쪽, 기본 "both" |
| `spacing` | number |  | 간격(m), 2~200, 기본 25 |

### `city.props.remove` — 소품 규칙 지우기

MCP 도구 `city_props_remove`

도로 따라 소품 규칙을 지운다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `rule` | string | 예 | 규칙 id |

### `city.put` — 도시 원본 쓰기

MCP 도구 `city_put` · 기록 안 남김

씬의 도시 원본을 통째로 쓴다 (되돌리기용 날것, 기록 안 함). city가 null이면 지운다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `city` | any | 예 |  |
| `scene` | string | 예 |  |

### `city.remove` — 도시 지우기

MCP 도구 `city_remove`

씬의 도시를 통째로 지운다: 땅·도로·구역·건물·소품 모두 (되돌리기 가능). 노드는 그대로 남는다

인자 없음.

### `city.road.add` — 도로 그리기

MCP 도구 `city_road_add`

점을 찍어 도로를 그린다. 단면(2차선·4차선·일방통행·골목 등)에 따라 차선과 인도가 저절로 생기고, 다른 도로와 만나면 교차로가 저절로 생긴다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `curve` | `"line"` \\| `"catmull"` |  | 곡선, 기본 "catmull" |
| `profile` | `"2lane"` \\| `"4lane"` \\| `"oneway"` \\| `"alley"` \\| `"expressway"` \\| `"arterial1"` \\| `"arterial2"` \\| `"collector"` \\| `"local"` |  | 단면 (2차선, 4차선, 일방통행, 골목, 고속도로, 간선 1, 간선 2, 집산, 국지), 기본 "2lane" |
| `pts` | number[][] | 예 | 점 |
| `snap` | boolean |  | 끝점을 가까운 도로에 붙이기, 기본 true |

### `city.road.info` — 도로 정보

MCP 도구 `city_road_info` · 읽기만

도로 하나의 단면 이름, 길이, 차로 수와 차로·중앙 분리대·주차·보도·가로수 띠·갓길 폭(단면 기본값과 손으로 바꾼 값을 합친 것)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `road` | string | 예 | 도로 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `lane_width` | number | 차로 폭(m) |
| `lanes` | integer | 차로 수 (한쪽 방향, 일방통행이면 모두) |
| `length` | number | 점을 곧게 이은 길이 |
| `median` | number | 중앙 분리대 폭(m) |
| `one_way` | boolean | 일방통행 |
| `parking_left` | number | 왼쪽 주차 폭(m) |
| `parking_right` | number | 오른쪽 주차 폭(m) |
| `planting` | number | 가로수 띠 폭(m) |
| `points` | integer | 점 수 |
| `profile` | string | 단면 |
| `road` | string | 도로 |
| `shoulder` | number | 갓길 폭(m) |
| `sidewalk` | number | 보도 폭(m) |

### `city.road.point` — 도로 점 고치기

MCP 도구 `city_road_point`

도로 점을 옮기거나(move) 그 앞에 끼우거나(insert) 뺀다(remove)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `at` | number[] |  | 자리, 2개 |
| `index` | integer | 예 | 몇 번째 점, 0~ |
| `op` | `"move"` \\| `"insert"` \\| `"remove"` |  | 할 일, 기본 "move" |
| `road` | string | 예 | 도로 |

### `city.road.profile` — 도로 단면

MCP 도구 `city_road_profile`

도로 단면을 바꾼다: 2차선, 4차선, 일방통행, 골목 또는 등급 이름

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `profile` | `"2lane"` \\| `"4lane"` \\| `"oneway"` \\| `"alley"` \\| `"expressway"` \\| `"arterial1"` \\| `"arterial2"` \\| `"collector"` \\| `"local"` | 예 | 단면 (2차선, 4차선, 일방통행, 골목, 고속도로, 간선 1, 간선 2, 집산, 국지) |
| `road` | string | 예 | 도로 |

### `city.road.remove` — 도로 지우기

MCP 도구 `city_road_remove`

도로와 그 도로에 붙은 필지·경사로를 지운다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `road` | string | 예 | 도로 |

### `city.road.set` — 도로 차선

MCP 도구 `city_road_set`

도로의 차로 수와 폭들을 바꾼다 (준 칸만). 나머지는 단면(city.road.profile) 값 그대로고, 단면을 다시 고르면 모두 그 단면 값으로 돌아간다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `lane_width` | number |  | 차로 폭(m), 2~6 |
| `lanes` | integer |  | 차로 수 (한쪽 방향, 일방통행이면 모두), 1~8 |
| `median` | number |  | 중앙 분리대 폭(m), 0~20 |
| `one_way` | boolean |  | 일방통행 |
| `parking_left` | number |  | 왼쪽 주차 폭(m), 0~6 |
| `parking_right` | number |  | 오른쪽 주차 폭(m), 0~6 |
| `planting` | number |  | 가로수 띠 폭(m), 0~6 |
| `road` | string | 예 | 도로 |
| `shoulder` | number |  | 갓길 폭(m), 0~6 |
| `sidewalk` | number |  | 보도 폭(m), 0~15 |

### `city.select` — 도시 고르기

MCP 도구 `city_select` · 기록 안 남김

도시를 통째로 고르거나(on이 참) 푼다. 고르면 노드 고르기는 풀리고, 인자 없는 scene.delete(Delete 키)가 도시를 지운다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `on` | boolean |  | 고르기, 기본 true |

### `city.snap` — 도로에 붙이기

MCP 도구 `city_snap` · 읽기만

도로 가장자리(edge)·차선 가운데(lane)·인도 위(walk)·가운데 선(center)·가장 가까운 곳(any)에 붙일 자리

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `at` | number[] | 예 | 점, 2개 |
| `mode` | `"any"` \\| `"edge"` \\| `"lane"` \\| `"walk"` \\| `"center"` |  | 어디에, 기본 "any" |
| `radius` | number |  | 찾을 거리(m), 0.5~100, 기본 12 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `kind` | string | 붙은 곳 |
| `offset` | number | 가운데 선에서 거리(m) |
| `ok` | boolean | 찾음 |
| `road` | string | 도로 |
| `s` | number | 도로를 따라 잰 거리(m) |
| `x` | number | X(m) |
| `y` | number | 높이(m) |
| `z` | number | Z(m) |

### `city.validate` — 도시 검사

MCP 도구 `city_validate` · 읽기만

도시 원본 검증 오류, 생성이 거른 것, 경고를 자리(at)와 함께. level로 거를 수 있다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `level` | `"all"` \\| `"error"` \\| `"reject"` \\| `"warning"` |  | 종류, 기본 "all" |
| `limit` | integer |  | 최대 몇 개, 1~2000, 기본 500 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `errors` | integer | 오류 |
| `items` | object[] | 목록 |
| `rejects` | integer | 거른 것 |
| `warnings` | integer | 경고 |

### `city.zone.paint` — 구역 칠하기

MCP 도구 `city_zone_paint`

붓으로 구역 쓰임(주거·상업·공원 등)을 칠한다. 붓이 지난 구역은 쓰임이 바뀌어 건물 성격이 달라지고, 구역이 없는 곳이면 붓 자국을 감싸는 새 구역을 만든다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `pts` | number[][] | 예 | 붓 지나간 점 |
| `radius` | number |  | 붓 반지름(m), 1~200, 기본 12 |
| `use` | `"residential"` \\| `"commercial"` \\| `"office"` \\| `"industrial"` \\| `"civic"` \\| `"park"` \\| `"nature"` \\| `"farm"` \\| `"water"` | 예 | 쓰임 |

### `city.zone.remove` — 구역 지우기

MCP 도구 `city_zone_remove`

구역을 지운다 (그 구역을 쓰던 필지는 구역을 비운다)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `zone` | string | 예 | 구역 |

### `city.zone.rules` — 구역 규칙

MCP 도구 `city_zone_rules`

구역 규칙을 바꾼다: 높이(층수 범위)·쓰임·건물 스타일·밀도. 필지의 건물이 이 규칙으로 다시 채워진다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `clear_style` | boolean |  | 스타일 지우기, 기본 false |
| `density` | number |  | 밀도, 0~1 |
| `floors` | integer[] |  | 층수 [최소, 최대] (빈 배열이면 지움) |
| `style` | `"house"` \\| `"shop"` \\| `"apartment"` \\| `"office"` \\| `"highrise"` \\| `"civic"` \\| `"barn"` \\| `"lodge"` \\| `"landmark"` |  | 건물 스타일 (비우면 쓰임대로) |
| `use` | `"residential"` \\| `"commercial"` \\| `"office"` \\| `"industrial"` \\| `"civic"` \\| `"park"` \\| `"nature"` \\| `"farm"` \\| `"water"` |  | 쓰임 |
| `zone` | string | 예 | 구역 |

## component

### `component.add` — 컴포넌트 붙이기

MCP 도구 `component_add`

노드에 컴포넌트를 기본값으로 붙인다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `component` | string | 예 |  |
| `ids` | integer[] |  |  |

### `component.list` — 컴포넌트 찾기

MCP 도구 `component_list` · 읽기만

붙일 수 있는 컴포넌트 목록. query로 이름을 찾는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `query` | string |  | 찾을 말 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `components` | object[] | 컴포넌트 |

### `component.register` — 컴포넌트 등록

MCP 도구 `component_register` · 기록 안 남김

새 컴포넌트 종류를 등록한다 (플러그인·스크립트용). schema는 type: object

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `description` | string |  |  |
| `name` | string | 예 |  |
| `plugin` | string |  |  |
| `schema` | object | 예 |  |
| `title` | string |  |  |

### `component.remove` — 컴포넌트 떼기

MCP 도구 `component_remove`

노드에서 컴포넌트를 뗀다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `component` | string | 예 |  |
| `ids` | integer[] |  |  |

## cursor

### `cursor.get` — 3D 커서

MCP 도구 `cursor_get` · 읽기만

3D 커서 자리

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `position` | number[] | 3D 커서 자리 |

### `cursor.set` — 3D 커서 옮기기

MCP 도구 `cursor_set` · 기록 안 남김

3D 커서를 옮긴다 (피벗 옮기기·거리 재기의 기준점)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `position` | number[] | 예 | 3개 |

## curve

### `curve.info` — 곡선 정보

MCP 도구 `curve_info` · 읽기만

곡선 노드의 조절점(월드 좌표)과 길이

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer | 예 | 곡선 노드 id, 1~ |

| 결과 | 형식 | 설명 |
|---|---|---|
| `closed` | boolean | 닫힌 곡선 |
| `id` | integer | 번호 |
| `length` | number | 길이(m) |
| `points` | number[][] | 점 (월드 좌표) |

### `curve.point` — 곡선 점

MCP 도구 `curve_point`

곡선 노드의 점 하나를 옮기거나(move) 그 번호 앞에 끼우거나(insert, 점 수와 같은 번호면 맨 뒤) 뺀다(remove). at은 월드 좌표 [x, y, z]. 곡선 강의 물길과 곡선을 따라 놓은 배열이 함께 바뀐다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `at` | number[] |  | 자리 (월드 좌표), 3개, 단위 length |
| `id` | integer | 예 | 곡선 노드 id, 1~ |
| `index` | integer | 예 | 점 번호, 0~ |
| `op` | `"move"` \\| `"insert"` \\| `"remove"` |  | 하는 일 (옮기기, 끼우기, 빼기), 기본 "move" |

| 결과 | 형식 | 설명 |
|---|---|---|
| `count` | integer | 점 수 |
| `id` | integer | 번호 |

## edit

### `edit.batch` — 묶어 실행

MCP 도구 `edit_batch`

여러 명령을 차례로 부르고 기록 하나로 남긴다 (AI 요청 한 번을 한 번에 되돌릴 수 있게). 하나라도 실패하면 모두 되돌린다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `calls` | object[] | 예 |  |
| `label` | string |  |  |

### `edit.group.begin` — 묶음 시작

MCP 도구 `edit_group_begin` · 기록 안 남김

끝날 때까지 한 명령들을 기록 하나로 묶는다 (끌기 한 번처럼)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `label` | string | 예 |  |

### `edit.group.end` — 묶음 끝

MCP 도구 `edit_group_end` · 기록 안 남김

묶음을 닫는다

인자 없음.

### `edit.history` — 기록 보기

MCP 도구 `edit_history` · 읽기만

실행 취소 기록 목록. position 앞까지가 적용된 기록. origin이 mcp면 AI가 한 것

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `limit` | integer |  | 1~500, 기본 100 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `entries` | object[] | 기록 |
| `position` | integer | 적용된 기록 수 |

### `edit.jump` — 기록 시점으로

MCP 도구 `edit_jump` · 기록 안 남김

기록의 그 시점으로 간다: index번 기록까지 적용된 상태 (-1이면 맨 처음)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `index` | integer | 예 | -1~ |

### `edit.redo` — 다시 실행

MCP 도구 `edit_redo` · 기록 안 남김

되돌린 기록 하나를 다시 한다

인자 없음.

### `edit.undo` — 실행 취소

MCP 도구 `edit_undo` · 기록 안 남김

마지막 기록 하나를 되돌린다. 에디터와 MCP가 같은 기록을 쓴다

인자 없음.

## environment

### `environment.get` — 환경 설정 원본 읽기

MCP 도구 `environment_get` · 읽기만

지금 씬의 환경 설정 원본 (되돌리기용 날것). 없으면 environment는 null

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `environment` | any | 환경 설정 원본 |
| `scene` | string | 씬 |

### `environment.put` — 환경 설정 원본 쓰기

MCP 도구 `environment_put` · 기록 안 남김

씬의 환경 설정 원본을 통째로 쓴다 (되돌리기용 날것, 기록 안 함). environment가 null이면 기본값으로

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `environment` | any | 예 |  |
| `scene` | string | 예 |  |

## file

### `file.autosave` — 지금 자동 저장

MCP 도구 `file_autosave` · 기록 안 남김

지금 모든 씬을 복구 파일에 써 둔다 (자동 저장과 같은 것)

인자 없음.

### `file.export` — 내보내기

MCP 도구 `file_export` · 기록 안 남김

고른 노드(아래 포함)·셀·씬 전체를 모델 파일로 내보낸다. 형식은 확장자(.gltf .glb .fbx .obj .usd .usda .usdz .stl .ply .dae .3ds)로 정한다. glTF·GLB에는 입힌 재질의 색·바탕색 그림·비침(오려 내기·반투명)도 싣는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `cell` | string |  | 셀 (예: 0_-1) |
| `ids` | integer[] |  | 노드 id (없으면 고른 것) |
| `include_hidden` | boolean |  | 숨긴 노드도, 기본 false |
| `path` | string | 예 | 파일 경로 (.gltf .glb .fbx .obj .usda .usdz .stl .ply .dae .3ds) |
| `unit` | `"m"` \\| `"cm"` \\| `"mm"` \\| `"in"` \\| `"ft"` |  | 단위, 기본 "m" |
| `up` | `"y"` \\| `"z"` |  | 위쪽 축, 기본 "y" |
| `what` | `"selection"` \\| `"scene"` \\| `"cell"` |  | 무엇을, 기본 "selection" |

### `file.formats` — 모델 형식

MCP 도구 `file_formats` · 읽기만

가져오고 내보낼 수 있는 모델 형식

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `export` | string[] | 내보내기 |
| `import` | string[] | 가져오기 |
| `later` | string[] | 나중에 더할 것 |

### `file.import` — 파일에서 가져오기

MCP 도구 `file_import`

모델 파일(glTF·GLB·FBX·OBJ·USD/USDA/USDZ·STL·PLY·DAE·3DS)을 지금 씬에 가져온다. 단위·위쪽 축은 파일에서 읽거나 고르고, 빠진 그림·뒤집힌 법선·많은 삼각형을 알린다. 파일 재질은 재질 에셋으로 만들어 슬롯에 입힌다(glTF는 바탕색·법선 그림, 거칠기·금속도·가림(AO) 그림, 빛, 오려 내기, 반투명)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `flip_flipped` | boolean |  | 뒤집힌 법선 바로잡기, 기본 false |
| `materials` | boolean |  | 파일 재질을 재질 에셋(.pmat)으로 만들기 (그림·거칠기·금속도·빛·오려 내기·반투명), 기본 true |
| `parent` | integer |  | 부모 id(0이면 맨 위), 0~ |
| `path` | string | 예 | 파일 경로 |
| `position` | number[] |  | 놓을 자리, 3개 |
| `recompute_normals` | boolean |  | 법선 다시 계산, 기본 false |
| `scale` | number |  | 크기 배율, ~100000, 기본 1 |
| `select` | boolean |  | 가져온 뒤 고르기, 기본 true |
| `unit` | `"auto"` \\| `"m"` \\| `"cm"` \\| `"mm"` \\| `"in"` \\| `"ft"` |  | 단위 (auto: 파일에서), 기본 "auto" |
| `up` | `"auto"` \\| `"y"` \\| `"z"` |  | 위쪽 축 (auto: 파일에서), 기본 "auto" |

### `file.open` — 열기

MCP 도구 `file_open`

프로젝트(.prism, 안의 씬 모두)나 씬 파일(.pscene), 셀 폴더(.pworld)를 새 씬으로 연다. 예전 형식이면 새 형식으로 바꾸고 백업을 남긴다. 되돌리면 닫힌다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `path` | string | 예 | 경로 |
| `unsaved` | boolean |  | 저장 안 한 것으로 열기 (옮겨 온 작업), 기본 false |
| `upgrade` | boolean |  | 예전 형식이면 새 형식으로 다시 쓰기(백업 남김), 기본 true |

### `file.recover` — 복구

MCP 도구 `file_recover` · 기록 안 남김

지난번에 저장하지 않고 끝난 작업을 다시 연다 (복구한 씬은 '(복구)'가 붙고 저장 안 된 상태)

인자 없음.

### `file.recover.discard` — 복구 파일 버리기

MCP 도구 `file_recover_discard` · 되돌릴 수 없음: 저장하지 않은 지난 작업이 사라짐 · 기록 안 남김

지난번에 저장하지 않고 끝난 작업을 버린다

인자 없음.

### `file.save` — 저장

MCP 도구 `file_save` · 기록 안 남김

파일로 저장한다. path가 없으면 지난번 경로. .prism이면 열린 씬 모두와 쓰는 메시·재질·그림·소리·2D 화면을 파일 하나에 담는다(담지 못한 것은 missing). .pscene은 지금 씬만, .pworld나 폴더 경로면 셀마다 나눠 바뀐 셀만 쓴다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `path` | string |  | 경로 (.prism 프로젝트, .pscene 씬만, .pworld 셀 폴더) |
| `scene` | string |  | 씬 이름(없으면 지금 씬) |

### `file.save.as` — 다른 이름으로 저장

MCP 도구 `file_save_as` · 기록 안 남김

새 경로로 저장한다(.prism 프로젝트, .pscene, .pworld). 그다음부터 저장은 그 경로로 간다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `path` | string | 예 | 경로 (.prism 프로젝트, .pscene 씬만, .pworld 셀 폴더) |
| `scene` | string |  | 씬 이름(없으면 지금 씬) |

### `file.save.copy` — 사본 저장

MCP 도구 `file_save_copy` · 기록 안 남김

열린 씬 모두와 쓰는 에셋을 .prism 사본 하나로 쓴다. 지금 연 파일과의 이음과 저장 안 됨 표시는 그대로다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `path` | string | 예 | 경로 (.prism) |

### `file.status` — 파일 상태

MCP 도구 `file_status` · 읽기만

씬마다 파일 경로와 저장 안 된 것, 셀 폴더면 셀마다 저장 상태, 자동 저장과 복구

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `cells` | boolean |  | 지금 씬의 셀마다 상태, 기본 false |

| 결과 | 형식 | 설명 |
|---|---|---|
| `autosave` | object | 자동 저장 |
| `cells` | object[] | 셀 |
| `format_version` | integer | 파일 형식 버전 |
| `scenes` | object[] | 씬 목록 |

## fire

### `fire.extinguish` — 불 끄기

MCP 도구 `fire_extinguish` · 기록 안 남김

불 영역·타는 메시(ids, 없으면 건물까지 씬의 모두)의 불을 끈다 (다 탄 자리는 그대로)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |

| 결과 | 형식 | 설명 |
|---|---|---|
| `extinguished` | integer | 꺼진 칸 |

### `fire.ignite` — 불 붙이기

MCP 도구 `fire_ignite` · 기록 안 남김

불 영역이나 flammable 메시(ids, 없으면 고른 것)에 불을 붙인다. position(에디터 좌표)을 주면 그 칸(메시는 가장 가까운 자리), 아니면 가운데 칸(메시는 맨 아래). position만 주고 고른 불 영역·메시가 없으면 3 m 안의 도시 건물에 붙인다. 씬에 남지 않는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |
| `position` | number[] |  | 자리, 3개 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `ignited` | integer | 불붙은 칸 |

## fx

### `fx.clear` — 불·폭발·자국 지우기

MCP 도구 `fx_clear` · 기록 안 남김

폭발과 자국(눈 위 자국까지)을 모두 지우고 불 영역을 처음(타지 않은 상태)으로 돌린다. ids를 주면 그 불 영역·타는 메시와 거기 남은 검댕만 처음으로 돌린다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |

### `fx.decal` — 자국 찍기

MCP 도구 `fx_decal` · 기록 안 남김

자리(position)에 GPU 자국 하나를 찍는다. normal 쪽 면에 붙는다 (자국 상자 안 장면 면에 칠해진다). kind는 scorch 그을음, soot 검댕, wet 젖은 자국, crack 금, leaves 낙엽, paint 물감. lifetime초 뒤 사라지고(0이면 fx.clear까지), 2048개가 넘으면 오래된 것부터 버린다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `angle` | number |  | 돌림 (도), -360~360, 기본 0 |
| `kind` | `"scorch"` \\| `"soot"` \\| `"wet"` \\| `"crack"` \\| `"leaves"` \\| `"paint"` |  | 종류 (그을음, 검댕, 젖은 자국, 금, 낙엽, 물감), 기본 "scorch" |
| `lifetime` | number |  | 수명 (초, 0이면 지울 때까지), 0~86400, 기본 120 |
| `normal` | number[] |  | 붙는 면의 법선, 3개, 기본 [0,1,0] |
| `position` | number[] | 예 | 자리, 3개 |
| `size` | number |  | 크기 (m), 0.05~50, 기본 1 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `count` | integer | 지금 자국 수 |

### `fx.explode` — 폭발

MCP 도구 `fx_explode` · 기록 안 남김

자리(position, 에디터 좌표)에서 폭발한다: 불덩이·연기·불꽃 입자, 번쩍이는 빛, 그을음 자국(scorch), 화면 흔들림, 열 아지랑이. ignite가 참이면 둘레(크기 × 1.5) 불 영역 칸과 flammable 메시·도시 건물에 불이 붙는다. size는 불덩이 반지름 어림(m). 씬에 남지 않고 되돌리기 기록에도 남지 않는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ignite` | boolean |  | 둘레 불 영역·타는 메시·건물에 불 붙이기, 기본 true |
| `position` | number[] | 예 | 자리, 3개 |
| `scorch` | boolean |  | 그을음 자국, 기본 true |
| `size` | number |  | 크기 (m), 0.5~50, 기본 4 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `ignited` | integer | 불이 붙은 칸·겉면 자리 수 |
| `serial` | integer | 차례 |

### `fx.info` — 불·폭발·자국 정보

MCP 도구 `fx_info` · 읽기만

지금 폭발(자리·크기·지난 시간), 자국 수(종류별), 불 영역(칸 수, 타는 칸, 다 탄 칸), 불이 붙은 메시·건물 겉면(자리 수)

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `buildings` | object | 타는 건물 |
| `decals` | object | 자국 |
| `drawn` | object | 지난 3D 뷰 프레임에 그린 것 |
| `explosions` | object[] | 폭발 |
| `fires` | object[] | 불 영역 |
| `flammables` | object[] | flammable 컴포넌트가 있는 메시 |
| `snow_tracks` | integer | 눈 위 자국 수 |

### `snow.track` — 눈에 자국 찍기

MCP 도구 `snow_track` · 기록 안 남김

눈 위에 자국 하나를 찍는다 (눈이 쌓였을 때만 보이고 남는다). direction은 나아가는 쪽, kind는 feet 발자국, wheels 바퀴 한 토막, body 끌린 자국. 저절로 남기려면 노드에 tracks 컴포넌트를 붙인다. 씬에 남지 않는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `direction` | number[] |  | 나아가는 쪽, 3개, 기본 [0,0,1] |
| `kind` | `"feet"` \\| `"wheels"` \\| `"body"` |  | 자국 종류 (발, 바퀴, 끌린 몸), 기본 "feet" |
| `length` | number |  | 길이 (m), 0.05~20, 기본 0.3 |
| `position` | number[] | 예 | 자리, 3개 |
| `press` | number |  | 눌린 정도, 0~1, 기본 1 |
| `width` | number |  | 폭 (m), 0.02~20, 기본 0.11 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `count` | integer | 지금 자국 수 |

## game

### `game.export` — 앱으로 내보내기

MCP 도구 `game_export` · 기록 안 남김

프로젝트를 에디터 없이 켜지는 앱으로 내보내기를 부탁한다. 에디터에 내보내기 창이 열리고, 폴더를 고르고 시작하는 것은 사람이 한다. game.export.status로 결과를 본다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `targets` | `"mac-arm64"` \\| `"mac-x64"` \\| `"win-x64"` \\| `"linux-x64"` \\| `"web"`[] |  | 대상 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `id` | integer | 요청 번호 |
| `message` | string | 안내 |
| `state` | `"none"` \\| `"asked"` \\| `"running"` \\| `"done"` \\| `"failed"` \\| `"cancelled"` | 상태 |
| `targets` | `"mac-arm64"` \\| `"mac-x64"` \\| `"win-x64"` \\| `"linux-x64"` \\| `"web"`[] | 대상 |

### `game.export.report` — 내보내기 상태 적기

MCP 도구 `game_export_report` · 사람만 (MCP 불가) · 기록 안 남김

에디터가 내보내기 상태를 적는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `message` | string |  | 안내 |
| `state` | `"none"` \\| `"running"` \\| `"done"` \\| `"failed"` \\| `"cancelled"` |  | 상태 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `id` | integer | 요청 번호 |
| `message` | string | 안내 |
| `state` | `"none"` \\| `"asked"` \\| `"running"` \\| `"done"` \\| `"failed"` \\| `"cancelled"` | 상태 |
| `targets` | `"mac-arm64"` \\| `"mac-x64"` \\| `"win-x64"` \\| `"linux-x64"` \\| `"web"`[] | 대상 |

### `game.export.status` — 내보내기 상태

MCP 도구 `game_export_status` · 읽기만

앱으로 내보내기의 상태: asked(사람을 기다림), running, done, failed, cancelled

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `id` | integer | 요청 번호 |
| `message` | string | 안내 |
| `state` | `"none"` \\| `"asked"` \\| `"running"` \\| `"done"` \\| `"failed"` \\| `"cancelled"` | 상태 |
| `targets` | `"mac-arm64"` \\| `"mac-x64"` \\| `"win-x64"` \\| `"linux-x64"` \\| `"web"`[] | 대상 |

### `game.save.get` — 게임 저장 읽기

MCP 도구 `game_save_get` · 읽기만

저장 칸 하나의 값

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `slot` | string | 예 | 칸 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `data` | object | 값 |
| `slot` | string | 칸 |
| `version` | number | 저장 판 |

### `game.save.list` — 게임 저장 칸

MCP 도구 `game_save_list` · 읽기만

이 게임(프로젝트)의 저장 칸. 스크립트의 save.*가 쓴 것이고, 자리는 엔진이 정한다

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `slots` | object[] | 칸 |

### `game.save.put` — 게임 저장 고치기

MCP 도구 `game_save_put` · 기록 안 남김

저장 칸을 쓴다 (시험할 때: 끝판 직전 저장 만들기, 처음부터 해 보기). data가 없으면 칸을 비운다. 되돌리기에는 안 들어가고, 비운 칸의 마지막 저장은 저장 폴더에 .gone 파일로 남는다. 게임이 도는 동안에는 못 쓴다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `data` | object |  | 값 (비우면 칸도 비운다) |
| `slot` | string | 예 | 칸 (소문자·숫자·-), 기본 "main" |
| `version` | number |  | 저장 판, 0~, 기본 1 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `size` | integer | 크기(바이트) |
| `slot` | string | 칸 |

### `game.settings.get` — 게임 설정

MCP 도구 `game_settings_get` · 읽기만

앱으로 내보낼 때 쓰는 게임 설정: 이름, 앱 id, 버전, 첫 씬, 창 크기, 전체 화면, 아이콘

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `fullscreen` | boolean | 전체 화면으로 시작 |
| `height` | integer | 창 높이 |
| `icon` | string | 정사각형 PNG 파일 경로 (512×512 권장). 비우면 Prism 아이콘 |
| `id` | string | com.example.game 꼴. 저장 자료가 이 이름의 자리에 남으니 한 번 내면 바꾸지 않는다. 비우면 프로젝트마다 저절로 정한다 |
| `name` | string | 창 제목과 앱 파일 이름. 비우면 프로젝트 파일 이름 |
| `scene` | string | 켜면 처음 여는 씬 이름. 비우면 저장할 때 보던 씬 |
| `version` | string | 1.2.3 꼴 |
| `width` | integer | 창 너비 |

### `game.settings.put` — 게임 설정 통째로 쓰기

MCP 도구 `game_settings_put` · 사람만 (MCP 불가) · 기록 안 남김

게임 설정을 통째로 쓴다 (되돌리기용 날것, 기록 안 함)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `fullscreen` | boolean |  | 전체 화면으로 시작, 기본 false |
| `height` | integer |  | 창 높이, 320~7680, 기본 720 |
| `icon` | string |  | 아이콘 (PNG), 기본 "" |
| `id` | string |  | 앱 id, 기본 "" |
| `name` | string |  | 게임 이름, 기본 "" |
| `scene` | string |  | 첫 씬, 기본 "" |
| `version` | string |  | 버전, 기본 "1.0.0" |
| `width` | integer |  | 창 너비, 320~7680, 기본 1280 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `fullscreen` | boolean | 전체 화면으로 시작 |
| `height` | integer | 창 높이 |
| `icon` | string | 정사각형 PNG 파일 경로 (512×512 권장). 비우면 Prism 아이콘 |
| `id` | string | com.example.game 꼴. 저장 자료가 이 이름의 자리에 남으니 한 번 내면 바꾸지 않는다. 비우면 프로젝트마다 저절로 정한다 |
| `name` | string | 창 제목과 앱 파일 이름. 비우면 프로젝트 파일 이름 |
| `scene` | string | 켜면 처음 여는 씬 이름. 비우면 저장할 때 보던 씬 |
| `version` | string | 1.2.3 꼴 |
| `width` | integer | 창 너비 |

### `game.settings.set` — 게임 설정

MCP 도구 `game_settings_set`

게임 설정을 바꾼다. 준 칸만 바뀌고 프로젝트 파일(.prism)에 저장된다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `fullscreen` | boolean |  | 전체 화면으로 시작, 기본 false |
| `height` | integer |  | 창 높이, 320~7680, 기본 720 |
| `icon` | string |  | 아이콘 (PNG), 기본 "" |
| `id` | string |  | 앱 id, 기본 "" |
| `name` | string |  | 게임 이름, 기본 "" |
| `scene` | string |  | 첫 씬, 기본 "" |
| `version` | string |  | 버전, 기본 "1.0.0" |
| `width` | integer |  | 창 너비, 320~7680, 기본 1280 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `fullscreen` | boolean | 전체 화면으로 시작 |
| `height` | integer | 창 높이 |
| `icon` | string | 정사각형 PNG 파일 경로 (512×512 권장). 비우면 Prism 아이콘 |
| `id` | string | com.example.game 꼴. 저장 자료가 이 이름의 자리에 남으니 한 번 내면 바꾸지 않는다. 비우면 프로젝트마다 저절로 정한다 |
| `name` | string | 창 제목과 앱 파일 이름. 비우면 프로젝트 파일 이름 |
| `scene` | string | 켜면 처음 여는 씬 이름. 비우면 저장할 때 보던 씬 |
| `version` | string | 1.2.3 꼴 |
| `width` | integer | 창 너비 |

## help

### `help.command` — 명령 도움말

MCP 도구 `help_command` · 읽기만

명령 하나의 도움말: 제목, 설명, 단축키, 인자 표 (에디터 도움말과 MCP 도구 설명이 같은 글)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `name` | string | 예 |  |

| 결과 | 형식 | 설명 |
|---|---|---|
| `description` | string | 설명 |
| `human_only` | boolean | 사람만 |
| `irreversible` | string | 되돌릴 수 없는 까닭 |
| `keys` | string[] | 단축키 |
| `markdown` | string | 도움말 글 |
| `name` | string | 명령 |
| `readonly` | boolean | 읽기만 |
| `schema` | any | 입력 칸 정의 |
| `title` | string | 제목 |
| `tool` | string | MCP 도구 |

### `help.docs` — 명령 문서

MCP 도구 `help_docs` · 읽기만

모든 명령의 문서(마크다운). plugin을 주면 그 플러그인 것만, groups를 주면 그 묶음(scene, file 등)만 (패널의 ? 단추)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `groups` | string[] |  |  |
| `plugin` | string |  |  |

| 결과 | 형식 | 설명 |
|---|---|---|
| `markdown` | string | 문서 |

## inspector

### `inspector.check` — 값 검사

MCP 도구 `inspector_check` · 읽기만

값을 넣기 전에 컴포넌트 스키마에 맞는지 본다. 안 맞으면 이유

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `component` | string | 예 |  |
| `key` | string | 예 |  |
| `value` | any | 예 |  |

| 결과 | 형식 | 설명 |
|---|---|---|
| `issues` | object[] | 문제 |
| `ok` | boolean | 맞음 |

### `inspector.get` — 인스펙터 값

MCP 도구 `inspector_get` · 읽기만

고른 노드(또는 ids)의 컴포넌트와 값. 노드마다 다른 값은 mixed로 알린다. 스키마에 안 맞는 값은 issues에 이유

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |

| 결과 | 형식 | 설명 |
|---|---|---|
| `components` | object[] | 컴포넌트 |
| `count` | integer | 고른 수 |
| `ids` | number[] | 노드 |
| `name` | string | 이름 |
| `partial` | string[] | 일부 노드에만 있는 컴포넌트 |

## kernel

### `kernel.commands` — kernel.commands

MCP 도구 `kernel_commands` · 읽기만

등록된 명령 목록(이름, MCP 도구 이름, 설명, 플러그인, 입력 스키마)

인자 없음.

### `kernel.plugins` — kernel.plugins

MCP 도구 `kernel_plugins` · 읽기만

올라온 플러그인 목록(이름, 버전, 출처, 활성)

인자 없음.

## layer

### `layer.add` — 레이어 만들기

MCP 도구 `layer_add`

레이어를 만든다. assign이면 고른 노드를 넣는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `assign` | boolean |  | 고른 것을 넣기, 기본 false |
| `color` | number[] |  | 색, 3개 |
| `name` | string | 예 | 이름 |

### `layer.assign` — 레이어에 넣기

MCP 도구 `layer_assign`

노드를 레이어에 넣는다 (빈 이름이면 기본 레이어로)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |
| `layer` | string | 예 | 레이어 (비면 기본) |

### `layer.get` — 레이어 표 읽기

MCP 도구 `layer_get` · 읽기만

지금 씬의 레이어 표 (되돌리기용 날것)

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `layers` | object[] | 레이어 |
| `scene` | string | 씬 |

### `layer.list` — 레이어 목록

MCP 도구 `layer_list` · 읽기만

레이어 목록: 이름, 보이기, 잠금, 색, 노드 수 (기본 레이어 포함)

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `layers` | object[] | 레이어 |

### `layer.put` — 레이어 표 쓰기

MCP 도구 `layer_put` · 기록 안 남김

씬의 레이어 표를 통째로 쓴다 (되돌리기용 날것, 기록 안 함)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `layers` | object[] | 예 |  |
| `scene` | string | 예 |  |

### `layer.remove` — 레이어 지우기

MCP 도구 `layer_remove`

레이어를 지운다. 그 안의 노드는 기본 레이어로 간다 (노드는 지우지 않음)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `name` | string | 예 | 레이어 |

### `layer.set` — 레이어 바꾸기

MCP 도구 `layer_set`

레이어를 한꺼번에 보이거나 숨기고, 잠그고, 색·이름을 바꾼다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `color` | number[] |  | 색, 3개 |
| `locked` | boolean |  | 잠금 |
| `name` | string | 예 | 레이어 |
| `rename` | string |  | 새 이름 |
| `visible` | boolean |  | 보이기 |

## layout

### `layout.make` — 오토 레이아웃 만들기

MCP 도구 `layout_make`

고른 노드를 오토 레이아웃 그룹으로 묶는다: 한 방향으로 간격을 두고 늘어놓고, 넣거나 빼면 다시 자리 잡는다 (Figma 오토 레이아웃처럼)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `align` | `"start"` \\| `"center"` \\| `"end"` |  | 옆 맞춤, 기본 "center" |
| `direction` | `"x"` \\| `"y"` \\| `"z"` |  | 방향 (축), 기본 "x" |
| `gap` | number |  | 간격(m), 0~100000, 기본 0.5, 단위 length |
| `ids` | integer[] |  |  |
| `justify` | `"start"` \\| `"center"` \\| `"end"` |  | 줄 맞춤, 기본 "start" |
| `name` | string |  | 이름, 기본 "오토 레이아웃" |
| `padding` | number |  | 여백(m), 0~100000, 기본 0, 단위 length |

## light

### `light.aim` — 광원 비추기

MCP 도구 `light_aim`

광원이 target(월드 점) 쪽이나 direction 쪽을 비추게 돌린다 (노드의 -Y를 그쪽으로)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `direction` | number[] |  | 비출 쪽, 3개 |
| `ids` | integer[] |  |  |
| `target` | number[] |  | 비출 점, 3개, 단위 length |

### `light.list` — 광원 목록

MCP 도구 `light_list` · 읽기만

씬의 광원 모두: 종류, 색(색온도를 곱한 실제 색), 세기와 단위, 닿는 거리, 스포트 각, 그림자, 월드 자리와 비추는 쪽. 도시 가로등 수와 켜짐·밝기도 준다

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `lights` | object[] | 광원 |
| `max_per_frame` | integer | 한 프레임 최대 광원 |
| `street` | object | 도시 가로등 |

### `light.unit` — 광원 단위 바꾸기

MCP 도구 `light_unit`

광원 세기 단위를 바꾼다: lm(루멘), cd(칸델라), lux(럭스). keep이 참이면(기본) 밝기는 그대로 두고 숫자만 바꾼다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |
| `keep` | boolean |  | 밝기 그대로, 기본 true |
| `unit` | `"lm"` \\| `"cd"` \\| `"lux"` | 예 | 단위 |

## material

### `decal.place` — 데칼 놓기

MCP 도구 `decal_place`

낙서·얼룩·도로 표시(데칼)를 표면에 놓는다. origin·direction 광선이 처음 맞은 메시나 땅, 또는 position·normal 자리. 데칼의 위(+y)를 면의 법선에, 그림 위쪽을 광선이 가는 쪽에 맞춘다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `color` | number[] |  | 색, 3개 |
| `direction` | number[] |  | 광선 방향, 3개 |
| `material` | string |  | 재질, 기본 "" |
| `name` | string |  | 이름 |
| `normal` | number[] |  | 면 법선, 3개 |
| `opacity` | number |  | 불투명도, 0~1 |
| `origin` | number[] |  | 광선 시작, 3개 |
| `position` | number[] |  | 자리, 3개, 단위 length |
| `select` | boolean |  | 만든 뒤 고르기, 기본 true |
| `size` | number[] |  | 가로·세로(m), 2개 |

### `material.assign` — 재질 입히기

MCP 도구 `material_assign`

재질을 노드에 입힌다. slot을 주면 그 슬롯만(면 하나에 놓으면 그 면의 슬롯), 없으면 모든 슬롯. material이 빈 글이면 메시 자체 색으로 되돌린다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  | 노드 (없으면 고른 것) |
| `material` | string | 예 | 재질 (빈 글은 빼기) |
| `slot` | integer |  | 슬롯 (없으면 모두), 0~255 |

### `material.create` — 새 재질

MCP 도구 `material_create` · 기록 안 남김

새 재질 에셋을 만든다 (작업 폴더 assets에 .pmat). from을 주면 그 재질을 복사하고, 준 칸으로 바꾼다. node를 주면 그 노드 메시 색·거칠기·금속도에서 시작한다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `acoustic` | object |  | 소리 |
| `alpha_cutoff` | number |  | 오려 내기 문턱 (바탕색 그림 알파가 이보다 작으면 안 그림, 0 끔), 0~1 |
| `alpha_mode` | `"opaque"` \\| `"cutout"` \\| `"blend"` |  | 비침 (불투명, 오려 내기, 반투명) |
| `ao_map` | string |  | 가림(AO) 그림 파일 (R 채널. 둘레 빛에만 곱함) |
| `ao_strength` | number |  | 가림 그림 세기, 0~1 |
| `base_color` | number[] |  | 바탕색, 3개 |
| `base_map` | string |  | 바탕색 그림 파일 |
| `emissive` | number[] |  | 빛 색, 3개 |
| `emissive_strength` | number |  | 빛 세기, 0~100000 |
| `from` | string |  | 복사할 재질 |
| `ior` | number |  | 굴절률 (유리 1.5, 물 1.33), 1~2.5 |
| `metallic` | number |  | 금속도 (그림이 있으면 그 값에 곱함), 0~1 |
| `metallic_map` | string |  | 금속도 그림 파일 (B 채널) |
| `name` | string |  | 이름 |
| `node` | integer |  | 값을 가져올 노드, 1~ |
| `normal_map` | string |  | 법선 그림 파일 |
| `normal_strength` | number |  | 법선 세기, 0~4 |
| `opacity` | number |  | 불투명도 (반투명일 때 바탕색 그림 알파에 곱함. 불투명한 재질을 1보다 낮추면 반투명이 됨), 0~1 |
| `roughness` | number |  | 거칠기 (그림이 있으면 그 값에 곱함), 0~1 |
| `roughness_map` | string |  | 거칠기 그림 파일 (G 채널. glTF ORM·ARM처럼 묶은 그림이면 세 칸에 같은 파일) |
| `thin` | boolean |  | 얇은 유리 (창유리처럼 안 꺾임. 끄면 속이 찬 덩어리로 굴절) |
| `transmission` | number |  | 빛 투과 (유리: 0 불투명, 1 맑음. 지나간 빛에 바탕색을 곱함), 0~1 |
| `uv_scale` | number[] |  | 되풀이 (가로·세로), 2개 |

### `material.drop` — 재질 끌어 놓기

MCP 도구 `material_drop`

화면에서 재질을 끌어 놓은 자리의 노드에 입힌다. face가 참이면 맞은 면의 슬롯만, 아니면 노드 전체. origin·direction은 월드 광선

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `direction` | number[] | 예 | 광선 방향, 3개 |
| `face` | boolean |  | 면 하나만, 기본 false |
| `material` | string | 예 | 재질 |
| `origin` | number[] | 예 | 광선 시작, 3개 |

### `material.get` — 재질 보기

MCP 도구 `material_get` · 읽기만

재질 값 하나 (그림 파일의 실제 경로와 쓰는 노드 수도)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | string | 예 | 재질 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `acoustic` | any | 소리 값 |
| `alpha_cutoff` | number | 알파 오려내기 |
| `alpha_mode` | string | 비침(opaque·cutout·blend) |
| `ao_map` | string | 가림 그림 |
| `ao_map_file` | string | 가림 그림 파일 |
| `ao_strength` | number | 가림 그림 세기 |
| `base_color` | number[] | 바탕색 |
| `base_map` | string | 바탕색 그림 |
| `base_map_file` | string | 바탕색 그림 파일 |
| `emissive` | number[] | 스스로 내는 빛 |
| `emissive_strength` | number | 내는 빛 세기 |
| `id` | string | 재질 id |
| `ior` | number | 굴절률 |
| `metallic` | number | 금속도 |
| `metallic_map` | string | 금속도 그림 |
| `metallic_map_file` | string | 금속도 그림 파일 |
| `name` | string | 이름 |
| `nodes` | integer | 쓰는 노드 수 |
| `normal_map` | string | 법선 그림 |
| `normal_map_file` | string | 법선 그림 파일 |
| `normal_strength` | number | 법선 세기 |
| `opacity` | number | 불투명도 |
| `path` | string | 파일 |
| `roughness` | number | 거칠기 |
| `roughness_map` | string | 거칠기 그림 |
| `roughness_map_file` | string | 거칠기 그림 파일 |
| `thin` | boolean | 얇은 유리 |
| `transmission` | number | 빛 투과 |
| `uv_scale` | number[] | 그림 반복 |
| `version` | integer | 형식 버전 |

### `material.poll` — 재질 파일 다시 읽기

MCP 도구 `material_poll` · 읽기만

밖에서 고친 재질 파일을 다시 읽는다 (그리개가 자주 부른다). 다시 읽은 재질 id

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `reloaded` | string[] | 다시 읽은 재질 |

### `material.restore` — 재질 상태 쓰기

MCP 도구 `material_restore` · 기록 안 남김

재질 값을 통째로 쓴다 (되돌리기용 날것, 기록 안 함). 준 재질만 바꾼다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `materials` | object | 예 |  |

### `material.set` — 재질 바꾸기

MCP 도구 `material_set`

재질 값을 바꾼다 (준 칸만). 그 재질을 쓰는 모든 곳이 바로 바뀐다. 되돌릴 수 있다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `acoustic` | object |  | 소리 |
| `alpha_cutoff` | number |  | 오려 내기 문턱 (바탕색 그림 알파가 이보다 작으면 안 그림, 0 끔), 0~1 |
| `alpha_mode` | `"opaque"` \\| `"cutout"` \\| `"blend"` |  | 비침 (불투명, 오려 내기, 반투명) |
| `ao_map` | string |  | 가림(AO) 그림 파일 (R 채널. 둘레 빛에만 곱함) |
| `ao_strength` | number |  | 가림 그림 세기, 0~1 |
| `base_color` | number[] |  | 바탕색, 3개 |
| `base_map` | string |  | 바탕색 그림 파일 |
| `emissive` | number[] |  | 빛 색, 3개 |
| `emissive_strength` | number |  | 빛 세기, 0~100000 |
| `id` | string | 예 | 재질 |
| `ior` | number |  | 굴절률 (유리 1.5, 물 1.33), 1~2.5 |
| `metallic` | number |  | 금속도 (그림이 있으면 그 값에 곱함), 0~1 |
| `metallic_map` | string |  | 금속도 그림 파일 (B 채널) |
| `name` | string |  | 이름 |
| `normal_map` | string |  | 법선 그림 파일 |
| `normal_strength` | number |  | 법선 세기, 0~4 |
| `opacity` | number |  | 불투명도 (반투명일 때 바탕색 그림 알파에 곱함. 불투명한 재질을 1보다 낮추면 반투명이 됨), 0~1 |
| `roughness` | number |  | 거칠기 (그림이 있으면 그 값에 곱함), 0~1 |
| `roughness_map` | string |  | 거칠기 그림 파일 (G 채널. glTF ORM·ARM처럼 묶은 그림이면 세 칸에 같은 파일) |
| `thin` | boolean |  | 얇은 유리 (창유리처럼 안 꺾임. 끄면 속이 찬 덩어리로 굴절) |
| `transmission` | number |  | 빛 투과 (유리: 0 불투명, 1 맑음. 지나간 빛에 바탕색을 곱함), 0~1 |
| `uv_scale` | number[] |  | 되풀이 (가로·세로), 2개 |

### `material.slots` — 재질 슬롯

MCP 도구 `material_slots` · 읽기만

메시 노드의 재질 슬롯 목록: 슬롯마다 이름, 삼각형 수, 입힌 재질 (없으면 메시 자체 색)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer |  | 노드 id (없으면 고른 것), 1~ |

| 결과 | 형식 | 설명 |
|---|---|---|
| `id` | integer | 노드 |
| `slots` | object[] | 재질 슬롯 |

### `material.state` — 재질 상태 읽기

MCP 도구 `material_state` · 읽기만

모든 재질 값 (되돌리기용 날것). 폴더의 재질을 모두 읽어 둔다

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `materials` | any | 재질 값 원본 |

## mcp

### `mcp.activity` — AI가 바꾼 노드

MCP 도구 `mcp_activity` · 읽기만

AI가 최근에 바꾼 노드 (뷰포트에 표시하는 것)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `seconds` | number |  | 0~3600, 기본 10 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `nodes` | object[] | AI가 바꾼 노드 |

### `mcp.approve` — AI 요청 적용

MCP 도구 `mcp_approve` · 사람만 (MCP 불가) · 기록 안 남김

기다리는 AI 요청을 적용한다 (사람만)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer | 예 | 1~ |

### `mcp.pending` — 기다리는 AI 요청

MCP 도구 `mcp_pending` · 읽기만

사람의 확인을 기다리는 AI 요청

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `pending` | object[] | 기다리는 요청 |

### `mcp.reject` — AI 요청 거절

MCP 도구 `mcp_reject` · 사람만 (MCP 불가) · 기록 안 남김

기다리는 AI 요청을 버린다 (사람만)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer | 예 | 1~ |

### `mcp.set` — MCP 설정

MCP 도구 `mcp_set` · 사람만 (MCP 불가) · 기록 안 남김

MCP를 켜고 끄거나, AI를 읽기 전용으로 두거나, AI 명령을 사람이 확인한 뒤 적용하게 한다 (사람만)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `approval` | boolean |  | 확인 뒤 적용 |
| `enabled` | boolean |  | 켜기 |
| `readonly` | boolean |  | 읽기만 |

### `mcp.status` — MCP 상태

MCP 도구 `mcp_status` · 읽기만

MCP 서버 상태: 켜짐, 읽기 전용, 사람 확인, 연결 방식(localhost 전용), 기다리는 요청 수

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `approval` | boolean | 사람 확인 받기 |
| `calls` | integer | 부른 횟수 |
| `client` | string | 연결한 프로그램 |
| `enabled` | boolean | 켜짐 |
| `localhost_only` | boolean | 이 컴퓨터만 |
| `pending` | integer | 기다리는 요청 |
| `readonly` | boolean | AI는 읽기만 |
| `transport` | string | 연결 방식 |

## mesh

### `mesh.batch` — 셀·재질로 묶기

MCP 도구 `mesh_batch`

같은 셀·같은 재질(색·그림)의 메시를 하나로 합쳐 그리기 횟수를 줄인다. 자식 없는 보이는 메시만, 원래 조각은 mesh.unmerge로 되돌린다. dry_run이면 계획만

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `cell` | string |  | 셀 (scope가 cell일 때) |
| `dry_run` | boolean |  | 계획만 보기, 기본 false |
| `min` | integer |  | 이만큼 모여야 묶기, 2~, 기본 2 |
| `scope` | `"scene"` \\| `"selection"` \\| `"cell"` |  | 어디서, 기본 "scene" |

### `mesh.detach` — 면 떼어 내기

MCP 도구 `mesh_detach`

메시에서 고른 면(삼각형 번호)만 떼어 새 노드로 만든다. 나머지는 원래 노드에 남는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `faces` | integer[] | 예 | 면(삼각형) 번호 |
| `id` | integer |  | 노드 id (없으면 고른 것), 1~ |
| `name` | string |  | 새 노드 이름 |

### `mesh.edit.elements` — 메시 요소

MCP 도구 `mesh_edit_elements` · 읽기만

요소 편집용 점·선·면 목록 (월드 좌표). 같은 자리 정점은 점 하나다. 번호는 mesh.edit.move·mesh.detach가 쓴다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer |  | 노드 id (없으면 고른 것), 1~ |
| `limit` | integer |  | 최대 개수, 1~200000, 기본 20000 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `edges` | any | 선 |
| `faces` | any | 면 |
| `truncated` | boolean | 다 싣지 못함 |
| `vertices` | any | 점 |

### `mesh.edit.move` — 요소 옮기기

MCP 도구 `mesh_edit_move`

메시의 점·선·면(mesh.edit.elements 번호)을 offset(월드 m)만큼 옮긴다. 같은 자리 정점은 같이 움직인다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `elements` | integer[] | 예 | 번호 |
| `id` | integer |  | 노드 id (없으면 고른 것), 1~ |
| `mode` | `"vertex"` \\| `"edge"` \\| `"face"` | 예 | 요소 (점·선·면) |
| `offset` | number[] | 예 | 옮길 거리(월드, m), 3개, 단위 length |

### `mesh.flip` — 법선 뒤집기

MCP 도구 `mesh_flip`

메시의 면 방향(법선)을 뒤집는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |

### `mesh.info` — 메시 정보

MCP 도구 `mesh_info` · 읽기만

메시 노드의 정점·삼각형·재질 슬롯·떨어진 덩어리 수, 합친 메시면 원래 조각 수

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer |  | 노드 id (없으면 고른 것), 1~ |

| 결과 | 형식 | 설명 |
|---|---|---|
| `asset` | string | 메시 에셋 |
| `loose_parts` | integer | 떨어진 덩어리 |
| `materials` | string[] | 재질 슬롯 이름 |
| `merged_parts` | integer | 합친 조각 |
| `slots` | integer | 재질 슬롯 수 |
| `triangles` | integer | 삼각형 |
| `vertices` | integer | 정점 |

### `mesh.lod.generate` — LOD 단계 만들기

MCP 도구 `mesh_lod_generate`

메시를 줄인 LOD 단계를 만들고 바꿀 거리를 정한다 (노드 lod 성분). 단계마다 남는 삼각형 수를 돌려준다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |
| `levels` | object[] |  | 단계, 기본 [{"distance":30,"ratio":0.5},{"distance":80,"ratio":0.25}] |
| `remove` | boolean |  | LOD 단계 지우기, 기본 false |

### `mesh.merge` — 메시 합치기

MCP 도구 `mesh_merge`

고른 메시 노드(아래 포함)를 메시 하나로 합친다. 재질은 슬롯으로 남고, 원래 조각 정보를 남겨 mesh.unmerge로 되돌린다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |
| `name` | string |  | 합친 노드 이름 |

### `mesh.separate` — 메시 나누기

MCP 도구 `mesh_separate`

메시를 떨어진 덩어리마다(loose) 또는 재질 슬롯마다(material) 따로 노드로 나눈다. 첫 조각은 원래 노드에 남는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `by` | `"loose"` \\| `"material"` |  | 무엇으로 (떨어진 덩어리·재질), 기본 "loose" |
| `ids` | integer[] |  |  |
| `weld` | number |  | 같은 점으로 볼 거리(m), 0~1, 기본 0.00001 |

### `mesh.unmerge` — 합친 것 풀기

MCP 도구 `mesh_unmerge`

합친 메시를 합치기 전의 노드들로 되돌린다 (합친 뒤 옮긴 만큼 같이 옮긴다)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |

## nav

### `nav.agents` — 에이전트 보기

MCP 도구 `nav_agents` · 읽기만

게임(플레이)에서 길을 따라 걷는 에이전트: 상태(idle·searching·moving·arrived·failed), 자리, 목표, 남은 길

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `agents` | object[] | 에이전트 |

### `nav.area` — 칸 보기

MCP 도구 `nav_area` · 읽기만

한 점의 칸: walk(걸을 수 있음)·road(차도)·steep(너무 가파름)·blocked(막힘 또는 범위 밖)와 땅 높이

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `x` | number | 예 | x |
| `z` | number | 예 | z |

| 결과 | 형식 | 설명 |
|---|---|---|
| `area` | string | 칸 종류 |
| `y` | number | 땅 높이(m) |

### `nav.build` — 길 찾기 다시 만들기

MCP 도구 `nav_build` · 기록 안 남김

걸을 수 있는 곳을 지금 씬·도시에 맞춘다 (300·301). 보통은 바뀐 타일만 다시 재고, all이면 모두. rebuilt·kept로 몇 타일을 다시 쟀는지 알려 준다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `all` | boolean |  | 모두 다시, 기본 false |

### `nav.info` — 길 찾기 상태

MCP 도구 `nav_info` · 읽기만

길 찾기 상태: 설정, 범위, 칸 통계, 차로 수, 돌려 보는 중이면 사람·차 수

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `lanes` | object | 차로 |
| `node` | integer | 설정 노드 |
| `range` | number[] | 범위(m) |
| `settings` | object | 설정 |
| `sim` | object | 군중 |
| `stats` | object | 칸 통계 |
| `walk_edges` | integer | 걷는 길 연결 |

### `nav.lanes` — 차로 보기

MCP 도구 `nav_lanes` · 읽기만

차로 연결 목록 (302): 도시 도로에서 저절로 만든 방향 차로와 손으로 더한 것. key로 끄고 켜고 지운다. near {x, z, radius}로 가까운 것만, limit개까지

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `limit` | integer |  | 최대 개수, 1~20000, 기본 500 |
| `near` | object |  | 가까운 것만 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `added` | integer | 손으로 더한 것 |
| `automatic` | integer | 저절로 만든 것 |
| `count` | integer | 차로 수 |
| `edges` | object[] | 차로 |
| `off` | integer | 끈 것 |

### `nav.lanes.add` — 차로 더하기

MCP 도구 `nav_lanes_add`

차로 연결을 손으로 더한다 (302): a에서 b로 (two_way면 양쪽). 끝점이 기존 노드 1.5 m 안이면 그 노드에 붙는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `a` | number[] | 예 | 시작, 3개 |
| `b` | number[] | 예 | 끝, 3개 |
| `two_way` | boolean |  | 양쪽, 기본 false |

### `nav.lanes.remove` — 더한 차로 지우기

MCP 도구 `nav_lanes_remove`

손으로 더한 차로를 지운다 (302). 저절로 만든 차로는 nav.lanes.set으로 끈다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `keys` | string[] | 예 | 차로 |

### `nav.lanes.reset` — 차로 손질 되돌리기

MCP 도구 `nav_lanes_reset`

차로 손질을 모두 되돌린다 (302): 끈 차로를 켜고 더한 차로를 지운다

인자 없음.

### `nav.lanes.set` — 차로 끄고 켜기

MCP 도구 `nav_lanes_set`

차로 연결을 끄거나 켠다 (302). keys는 nav.lanes의 key. 끈 차로로는 차가 들어가지 않는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `keys` | string[] | 예 | 차로 |
| `on` | boolean | 예 | 켬 |

### `nav.path` — 길 찾기

MCP 도구 `nav_path` · 읽기만

두 점 사이 걷는 길을 찾는다 (300). 막힌 칸은 피하고 차도는 되도록 피한다 (avoid_road 거짓이면 그냥 지난다). 점은 [x, y, z] 또는 [x, z]. 찾은 길은 꺾이는 점 목록과 길이

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `avoid_road` | boolean |  | 차도 피하기, 기본 true |
| `from` | number[] | 예 | 출발 |
| `to` | number[] | 예 | 도착 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `length` | number | 길이(m) |
| `points` | any | 꺾이는 점 |

### `nav.set` — 길 찾기 설정

MCP 도구 `nav_set`

길 찾기 설정을 바꾼다 (300). 처음이면 '길 찾기' 노드를 만든다 (범위 가운데는 3D 커서). 준 칸만 바꾸고, 바꾼 뒤 칸을 다시 잰다 (바뀐 타일만). center는 [x, z], size는 범위 한 변(m)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `agent_height` | number |  | 사람 키(m), 0.2~10 |
| `agent_radius` | number |  | 사람 반지름(m), 0~5 |
| `cell` | number |  | 칸 크기(m), 0.1~4 |
| `center` | number[] |  | 범위 가운데 (x, z), 2개 |
| `max_slope` | number |  | 오를 수 있는 기울기, 0~10 |
| `max_step` | number |  | 넘는 턱 높이(m), 0~5 |
| `size` | number |  | 범위 한 변(m), 8~2048 |
| `use_city` | boolean |  | 도시 땅·도로·건물 쓰기 |

### `nav.sim.info` — 군중 상태

MCP 도구 `nav_sim_info` · 읽기만

돌려 보는 군중: 사람·차 수, 멈춘 차, 평균 차 속도. agents면 각자 자리(최대 limit)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `agents` | boolean |  | 각자 자리, 기본 false |
| `limit` | integer |  | 최대, 1~5000, 기본 200 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `agents` | object[] | 사람과 차 |
| `cars` | integer | 차 |
| `mean_car_speed` | number | 평균 차 빠르기(m/s) |
| `people` | integer | 사람 |
| `running` | boolean | 돌고 있음 |
| `stopped_cars` | integer | 멈춘 차 |
| `time` | number | 시각(초) |

### `nav.sim.start` — 군중 돌려 보기

MCP 도구 `nav_sim_start` · 기록 안 남김

에디터 안에서 사람과 차를 돌려 본다 (303). 사람은 보도(없으면 걸을 수 있는 칸)를, 차는 켜진 차로를 따라 다닌다. 기록에 남지 않고 씬을 바꾸지 않는다. 같은 seed면 같게 움직인다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `cars` | integer |  | 차, 0~2000, 기본 40 |
| `people` | integer |  | 사람, 0~5000, 기본 100 |
| `seed` | integer |  | 씨앗, 0~4294967295, 기본 1 |

### `nav.sim.step` — 군중 앞으로

MCP 도구 `nav_sim_step` · 기록 안 남김

돌려 보는 군중을 seconds초 앞으로 (0.05초씩). 에이전트 MCP나 테스트가 프레임 없이 돌릴 때

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `seconds` | number |  | 초, 0~600, 기본 1 |

### `nav.sim.stop` — 군중 멈추기

MCP 도구 `nav_sim_stop` · 기록 안 남김

군중 돌려 보기를 멈추고 사람·차를 치운다 (303)

인자 없음.

## net

### `net.info` — 연결 상태

MCP 도구 `net_info` · 읽기만

방과 연결의 모습: 상태, 방 번호, 사람들, 주고받은 양

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `error` | string | 끊긴 까닭 |
| `me` | integer | 내 번호 (방장 0) |
| `peers` | integer[] | 다른 사람 |
| `phase` | `"off"` \\| `"opening"` \\| `"host"` \\| `"guest"` | 상태 |
| `received` | integer | 받은 글 |
| `received_bytes` | integer | 받은 바이트 |
| `room` | string | 방 번호 |
| `sent` | integer | 보낸 글 |
| `sent_bytes` | integer | 보낸 바이트 |
| `sim` | object | 흉내 |
| `url` | string | wss://이름[:포트][/길]. 이 컴퓨터나 집 안이면 ws://도 된다. 비면 온라인을 쓰지 않는다 |

### `net.pump` — 글 바꾸기

MCP 도구 `net_pump` · 사람만 (MCP 불가) · 기록 안 남김

앱의 페이지가 연 웹소켓과 글을 바꾼다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `in` | string[][] |  | 들어온 일 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `close` | boolean | 닫기 |
| `hello` | string | 첫 글 |
| `on` | boolean | 연결을 쓰는 중 |
| `open` | string | 열 주소 |
| `send` | string[] | 보낼 글 |

### `net.server.get` — 게임 서버

MCP 도구 `net_server_get` · 읽기만

이 프로젝트의 게임 서버(중계) 주소

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `url` | string | wss://이름[:포트][/길]. 이 컴퓨터나 집 안이면 ws://도 된다. 비면 온라인을 쓰지 않는다 |

### `net.server.set` — 게임 서버 정하기

MCP 도구 `net_server_set` · 사람만 (MCP 불가)

게임 서버(중계) 주소를 정한다. 게임은 이 서버에만 연결한다. 사람만 할 수 있다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `url` | string |  | 서버 주소, 기본 "" |

| 결과 | 형식 | 설명 |
|---|---|---|
| `url` | string | wss://이름[:포트][/길]. 이 컴퓨터나 집 안이면 ws://도 된다. 비면 온라인을 쓰지 않는다 |

### `net.sim.set` — 느린 연결 흉내

MCP 도구 `net_sim_set` · 기록 안 남김

느린 연결을 흉내 낸다: 이 컴퓨터에 들어오는 글을 늦춘다. 잃은 글은 웹소켓처럼 다시 와서 뒤의 글까지 늦어진다. 저장하지 않는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `jitter` | number |  | 들쭉날쭉 (ms), 0~2000 |
| `latency` | number |  | 늦음 (ms), 0~2000 |
| `loss` | number |  | 잃음 (%), 0~50 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `jitter` | number | 들쭉날쭉 (ms) |
| `latency` | number | 늦음 (ms) |
| `loss` | number | 잃음 (%) |

## outliner

### `node.hide` — 숨기기

MCP 도구 `node_hide`

노드를 숨기거나 다시 보인다 (H). hidden이 없으면 첫 노드의 반대로. 숨긴 노드는 고르기에서도 빠진다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `hidden` | boolean |  | 숨김 |
| `ids` | integer[] |  |  |

### `node.lock` — 잠그기

MCP 도구 `node_lock`

노드를 잠그거나 푼다. 잠긴 노드는 골라지지만 옮기거나 지울 수 없다. locked가 없으면 첫 노드의 반대로

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |
| `locked` | boolean |  | 잠금 |

### `node.pickable` — 클릭으로 고르기

MCP 도구 `node_pickable`

3D 뷰에서 클릭으로 골라지게 하거나 안 되게 한다 (보이기는 그대로, 아웃라이너에서는 골라짐)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |
| `pickable` | boolean |  | 클릭으로 골라짐 |

### `node.state` — 편집 상태 보기

MCP 도구 `node_state` · 읽기만

노드의 숨김·잠금·클릭·레이어 상태 (조상과 레이어까지 따진 것과 자기 것)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |

| 결과 | 형식 | 설명 |
|---|---|---|
| `nodes` | object[] | 노드 |

### `node.unhide.all` — 모두 보이기

MCP 도구 `node_unhide_all`

지금 씬에서 숨긴 노드를 모두 다시 보인다 (Alt+H)

인자 없음.

### `scene.find` — 노드 찾기

MCP 도구 `scene_find` · 기록 안 남김

노드를 찾는다. 낱말은 이름, t:종류(mesh·light·camera·decal·folder), tag:태그, mat:재질 이름이나 기본 도형 색(#rrggbb), layer:레이어, comp:컴포넌트(예: comp:script). select면 찾은 것을 고른다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `limit` | integer |  | 1~1000000, 기본 1000 |
| `query` | string | 예 | 찾을 말 |
| `select` | boolean |  | 찾은 것 고르기, 기본 false |

## particles

### `particles.burst` — 입자 한꺼번에 내기

MCP 도구 `particles_burst` · 기록 안 남김

방출기(ids, 없으면 고른 것)에서 다음 프레임에 입자를 한꺼번에 더 낸다 (최대 수까지). 되돌리기 기록에 남지 않는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `count` | integer |  | 수, 1~65536, 기본 100 |
| `ids` | integer[] |  |  |

| 결과 | 형식 | 설명 |
|---|---|---|
| `ids` | integer[] | 번호 목록 |

### `particles.info` — 입자 정보

MCP 도구 `particles_info` · 읽기만

씬의 입자 방출기 목록: id, 이름, 미리 설정, 내는 중인지, 1초 수, 수명, 최대 수, 산 입자 어림(1초 수 × 수명, 최대 수까지), GPU 버퍼 크기(최대 수 × 48바이트)와 합계

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `count` | integer | 개수 |
| `drawn` | object | 지난 프레임에 3D 뷰가 그린 값 (그리기가 없으면 0) |
| `emitters` | object[] | 방출기 |
| `gpu_bytes` | integer | 입자 버퍼 합 (바이트) |
| `particles_estimate` | integer | 산 입자 어림 합 |

### `particles.preset` — 입자 미리 설정

MCP 도구 `particles_preset`

노드(ids, 없으면 고른 것)의 입자 방출기를 미리 설정 값으로 바꾼다. 방출기가 없으면 붙인다. smoke 연기, fire 불, sparks 불꽃(땅에 튐), dust 먼지(상자), steam 김, fountain 분수, leaves 낙엽, embers 불티. 켜짐 여부는 그대로 둔다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |
| `name` | `"smoke"` \\| `"fire"` \\| `"sparks"` \\| `"dust"` \\| `"steam"` \\| `"fountain"` \\| `"leaves"` \\| `"embers"` | 예 | 미리 설정 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `ids` | integer[] | 번호 목록 |

### `particles.presets` — 입자 미리 설정 목록

MCP 도구 `particles_presets` · 읽기만

입자 미리 설정 목록과 각 값 (particle_emitter 컴포넌트 값 모양)

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `presets` | object[] | 미리 설정 |

### `particles.restart` — 입자 처음부터

MCP 도구 `particles_restart` · 기록 안 남김

방출기(ids, 없으면 씬의 모두)의 산 입자를 지우고 처음부터 낸다. 되돌리기 기록에 남지 않는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |

| 결과 | 형식 | 설명 |
|---|---|---|
| `ids` | integer[] | 번호 목록 |

## physics

### `physics.collider.fit` — 충돌체 맞추기

MCP 도구 `physics_collider_fit`

고른 노드의 충돌체를 메시에 맞춘다 (316): box는 감싸는 상자, sphere는 감싸는 구, convex는 메시 점의 볼록 껍질, mesh는 삼각형 그대로(움직이지 않는 몸체만, 움직이면 볼록). collider 컴포넌트를 새로 채운다 (가운데·크기는 노드 안 좌표)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |
| `shape` | `"box"` \\| `"sphere"` \\| `"convex"` \\| `"mesh"` |  | 모양, 기본 "box" |

### `physics.get` — 물리 설정 원본 읽기

MCP 도구 `physics_get` · 읽기만

지금 씬의 물리 설정 원본 (되돌리기용 날것). 없으면 physics는 null

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `physics` | any | 물리 설정 원본 |
| `scene` | string | 씬 |

### `physics.info` — 물리 상태

MCP 도구 `physics_info` · 읽기만

물리 몸체 상태 (315·319): ids를 주면 그 노드, 없으면 고른 것(없으면 모두, 200개까지). 몸체마다 종류(dynamic·kinematic·static), 실제 모양과 월드 가운데·반 크기·반지름·껍질 점 수, 무게·마찰·튀기, 플레이 중이면 속도·잠. 씬 전체 몸체 수, 플레이 중이면 접촉 수

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |

| 결과 | 형식 | 설명 |
|---|---|---|
| `awake` | integer | 깨어 있음 |
| `bodies` | object[] | 몸체 |
| `contacts` | integer | 닿은 곳 |
| `dynamic` | integer | 움직이는 몸체 |
| `joints` | object[] | 관절 |
| `kinematic` | integer | 스스로 가는 몸체 |
| `playing` | boolean | 플레이 중 |
| `show_colliders` | boolean | 충돌체 보이기 |
| `sleeping` | integer | 잠듦 |
| `static` | integer | 멈춘 몸체 |

### `physics.joint.connect` — 관절로 잇기

MCP 도구 `physics_joint_connect`

고른 두 몸체 사이에 관절을 놓는다. 첫 노드 아래에 빈 노드 '관절'을 만들고 joint 컴포넌트를 붙인다. 하나만 고르면 월드에 맨다. 자리는 at(월드), 없으면 둘의 가운데(하나면 그 노드의 자리). 자세한 값은 joint 컴포넌트에서 고친다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `at` | number[] |  | 자리 (월드, m), 3개, 단위 length |
| `axis` | number[] |  | 축 (월드), 3개, 기본 [0,1,0] |
| `ids` | integer[] |  | 이을 노드 (하나나 둘) |
| `type` | `"hinge"` \\| `"ball"` \\| `"fixed"` \\| `"slider"` \\| `"spring"` |  | 종류 (경첩·공·고정·미끄럼·스프링), 기본 "hinge" |

| 결과 | 형식 | 설명 |
|---|---|---|
| `a` | integer | 매인 몸체 |
| `b` | integer | 상대 몸체 (0이면 월드) |
| `id` | integer | 만든 관절 노드 |

### `physics.layer.add` — 충돌 층 더하기

MCP 도구 `physics_layer_add`

충돌 층을 더한다 (31개까지). 노드의 collider.layer에 이름을 적으면 그 층이 된다. 새 층은 모두와 부딪힌다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `name` | string | 예 | 이름 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `layers` | string[] | 층 이름 (맨 앞은 늘 있는 기본) |
| `off` | string[][] | 부딪히지 않는 짝 |

### `physics.layer.list` — 충돌 층 목록

MCP 도구 `physics_layer_list` · 읽기만

충돌 층의 이름과 서로 부딪히지 않는 짝

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `layers` | string[] | 층 이름 (맨 앞은 늘 있는 기본) |
| `off` | string[][] | 부딪히지 않는 짝 |

### `physics.layer.pair` — 충돌 층 짝

MCP 도구 `physics_layer_pair`

두 충돌 층이 서로 부딪힐지 정한다 (같은 층끼리도 된다). 광선과 모양 질의는 층을 직접 고르므로 바뀌지 않는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `a` | string | 예 | 층, 기본 "기본" |
| `b` | string | 예 | 다른 층, 기본 "기본" |
| `collide` | boolean | 예 | 부딪힘, 기본 true |

| 결과 | 형식 | 설명 |
|---|---|---|
| `layers` | string[] | 층 이름 (맨 앞은 늘 있는 기본) |
| `off` | string[][] | 부딪히지 않는 짝 |

### `physics.layer.remove` — 충돌 층 없애기

MCP 도구 `physics_layer_remove`

충돌 층을 없앤다. 그 층이던 노드는 기본 층으로 다룬다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `name` | string | 예 | 이름 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `layers` | string[] | 층 이름 (맨 앞은 늘 있는 기본) |
| `off` | string[][] | 부딪히지 않는 짝 |

### `physics.put` — 물리 설정 원본 쓰기

MCP 도구 `physics_put` · 기록 안 남김

씬의 물리 설정 원본을 통째로 쓴다 (되돌리기용 날것, 기록 안 함). physics가 null이면 기본값으로

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `physics` | any | 예 |  |
| `scene` | string | 예 |  |

### `physics.query` — 모양으로 찾기

MCP 도구 `physics_query` · 읽기만

모양이 겹치거나 쓸면서 닿는 몸체를 찾는다 (편집 중에는 씬의 몸체, 플레이 중에는 움직인 자리 그대로). motion이 없으면 겹친 것, 있으면 그만큼 옮기며 닿는 것을 가까운 차례로. node가 0이면 땅이나 건물. 스크립트는 physics.overlapSphere, sweepSphere 같은 것을 쓴다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `all` | boolean |  | 모두 (끄면 처음 것만), 기본 true |
| `at` | number[] | 예 | 가운데 (캡슐은 한 끝, 광선은 시작점), 3개 |
| `ignore` | integer |  | 지나갈 노드, 0~, 기본 0 |
| `layers` | string[] |  | 볼 충돌 층 (없으면 모두) |
| `motion` | number[] |  | 옮기는 거리 (m), 3개, 기본 [0,0,0] |
| `radius` | number |  | 반지름 (m), ~10000, 기본 0.5 |
| `rotation` | number[] |  | 상자 돌림 (도), 3개, 기본 [0,0,0] |
| `shape` | `"sphere"` \\| `"box"` \\| `"capsule"` \\| `"ray"` | 예 | 모양 (구, 상자, 캡슐, 광선), 기본 "sphere" |
| `size` | number[] |  | 상자 크기 (m), 3개, 기본 [1,1,1] |
| `to` | number[] |  | 캡슐의 다른 끝, 3개 |
| `triggers` | boolean |  | 트리거도, 기본 false |

| 결과 | 형식 | 설명 |
|---|---|---|
| `count` | integer | 찾은 수 |
| `hits` | object[] | 가까운 차례 |

### `physics.raycast` — 광선 쏘기

MCP 도구 `physics_raycast` · 읽기만

광선을 쏴 처음 맞는 몸체를 찾는다 (편집 중에는 씬의 몸체, 플레이 중에는 움직인 자리 그대로). node가 0이면 땅이나 건물. ignore 노드와 그 아래는 지나간다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `direction` | number[] | 예 | 방향, 3개 |
| `distance` | number |  | 닿는 거리 (m), ~100000, 기본 1000 |
| `from` | number[] | 예 | 시작점 (m), 3개 |
| `ignore` | integer |  | 지나갈 노드, 0~, 기본 0 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `distance` | number | 거리 (m) |
| `hit` | boolean | 맞음 |
| `name` | string | 이름 |
| `node` | integer | 맞은 노드 |
| `normal` | number[] | 면 방향 |
| `point` | number[] | 맞은 자리 |

## play

### `input.send` — 게임 입력 넣기

MCP 도구 `input_send` · 기록 안 남김

게임에 키·마우스·패드 입력을 넣는다 (play.start mode game에서). 창은 프레임마다 한 번 묶어 부르고, AI도 이것으로 게임을 해 볼 수 있다. events의 항목: ["key", "KeyW", 1] (뗄 때 0. 이름은 KeyboardEvent.code), ["button", 0, 1] (0 왼쪽·1 가운데·2 오른쪽), ["move", dx, dy] (픽셀), ["wheel", dy], ["pad", 번호, 0~1, 패드], ["axis", 번호, -1~1, 패드], ["plug", 패드, 1] (뽑힐 때 0), ["action", "jump", 0~1, 플레이어] (화면의 스틱과 단추. 플레이어는 1~4, 없으면 1), ["release"] (모두 떼기). 패드는 0~3이고 플레이어 1~4의 것이다 (없으면 0). 눌린 키는 뗄 때까지 눌려 있다. 결과의 mouse_lock은 게임이 마우스를 가두고 싶어 하는지, rumble은 떨 패드 [패드, 센 쪽, 여린 쪽, 초]

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `events` | any[][] | 예 | 입력 사건 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `active` | boolean | 게임이 도는가 |
| `mouse_lock` | boolean | 마우스 가두기 |
| `rumble` | number[][] | 패드 진동 [패드, 센 쪽, 여린 쪽, 초] |

### `play.changes` — 플레이에서 바뀐 것

MCP 도구 `play_changes` · 읽기만

플레이를 시작한 뒤 바뀐 노드 (411): kind changed·added·removed, 바뀐 것(name, parent, 컴포넌트 이름), 시뮬레이션이 옮겼는지(by_play), 플레이 중 고쳤는지(by_edit)

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `changes` | object[] | 바뀐 노드 |
| `count` | integer | 바뀐 수 |

### `play.pause` — 플레이 멈춤

MCP 도구 `play_pause` · 기록 안 남김

플레이를 멈추거나 다시 돌린다 (412). on이 없으면 바꾼다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `on` | boolean |  | 멈춤 |

### `play.start` — 플레이

MCP 도구 `play_start` · 기록 안 남김

지금 자리에서 플레이를 시작한다 (410): from camera는 3D 뷰 카메라 아래 땅(걷기) 또는 카메라 자리(날기), point는 준 발 자리. mode walk(WASD·스페이스 점프), fly(날기), none(플레이어 없이 몸체만), game(게임: 노드의 script 컴포넌트가 움직인다. 스크립트는 에디터나 내보낸 앱이 돌린다). paused면 멈춘 채 시작해 play.step으로 넘긴다. 플레이 중 고친 것과 시뮬레이션이 옮긴 것은 play.stop에서 남길지 고른다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `from` | `"camera"` \\| `"point"` |  | 시작 자리, 기본 "camera" |
| `mode` | `"walk"` \\| `"fly"` \\| `"none"` \\| `"game"` |  | 방식, 기본 "walk" |
| `paused` | boolean |  | 멈춘 채 시작, 기본 false |
| `point` | number[] |  | 발 자리 (m), 3개 |

### `play.state` — 플레이 상태

MCP 도구 `play_state` · 읽기만

플레이 상태: 돌고 있는지, 멈췄는지, 시뮬레이션 시간·프레임, 플레이어 자리, 몸체 수, 바뀐 노드 수

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `active` | boolean | 플레이 중 |
| `bodies` | integer | 몸체 수 |
| `changes` | integer | 바뀐 노드 |
| `frames` | integer | 프레임 수 |
| `mode` | string | 플레이 방식 |
| `paused` | boolean | 멈춤 |
| `player` | object | 플레이어 |
| `scene` | string | 씬 |
| `time` | number | 시각(초) |

### `play.step` — 한 프레임 넘기기

MCP 도구 `play_step` · 기록 안 남김

멈춘 플레이를 고정 단계(1/60초)로 frames만큼 넘긴다 (412). 돌던 중이면 먼저 멈춘다. input을 주면 그동안 플레이어를 움직인다(사람의 W·A·S·D·Space·Shift·E·Q와 같다): move는 월드 방향 [x, z] 또는 [x, y, z](길이 1까지), up은 날기에서 위(+1)·아래(-1), jump는 첫 프레임에만 뛴다, run은 달리기. input이 없으면 플레이어는 서 있다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `frames` | integer |  | 프레임 수, 1~600, 기본 1 |
| `input` | object |  | 플레이어 입력 |

### `play.stop` — 플레이 끝

MCP 도구 `play_stop` · 기록 안 남김

플레이를 끝내고 편집 상태로 돌아간다 (411). keep none은 바뀐 것을 모두 버리고, all은 플레이 씬의 마지막 상태를 남기고, ids는 고른 노드의 값(이름·컴포넌트)만 남긴다. 남긴 것은 되돌리기 한 번으로 풀리는 기록 하나가 된다. 플레이 중 다른 씬에서 고친 것은 버린다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  | 남길 노드 |
| `keep` | `"none"` \\| `"all"` \\| `"ids"` |  | 남길 것, 기본 "none" |

## plugin

### `plugin.enable` — 플러그인 켜기·끄기

MCP 도구 `plugin_enable` · 기록 안 남김

플러그인을 켜거나 끈다. 끄면 그것에 기대는 플러그인도 함께 꺼진다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `enabled` | boolean | 예 |  |
| `name` | string | 예 |  |

### `plugin.list` — 플러그인 목록

MCP 도구 `plugin_list` · 읽기만

설치된 플러그인: 이름, 버전, 켜짐, 의존, 등록한 명령

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `hot_reload` | boolean | 실행 중 다시 불러오기 |
| `plugins` | object[] | 플러그인 |

### `plugin.reload` — 플러그인 다시 불러오기

MCP 도구 `plugin_reload` · 기록 안 남김

개발 중 플러그인을 다시 불러온다. 공유 라이브러리면 파일을 다시 연다. 상태는 플러그인이 state_put으로 넘긴 만큼 남는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `name` | string | 예 |  |

### `plugin.scaffold` — 새 플러그인 만들기

MCP 도구 `plugin_scaffold` · 되돌릴 수 없음: 새 폴더와 파일을 디스크에 만든다(실행 취소로 지워지지 않음) · 기록 안 남김

plugins/_template를 복사해 새 C++ 플러그인 폴더(editor/, mcp/ 포함)를 만든다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `confirm` | boolean |  |  |
| `dir` | string |  | 만들 폴더 (없으면 틀 옆) |
| `name` | string | 예 | 플러그인 이름 (예: acme.trees) |

## render

### `post.at` — 후처리 구역 보기

MCP 도구 `post_at` · 읽기만

한 점(없으면 지금 카메라 눈)에서 어느 후처리 구역이 얼마나 먹는지와, 장면 설정에 차례로 섞은 블룸·노출·채도·대비·색온도·색 곱하기·비네트

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `point` | number[] |  | 점 (m), 3개 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `active` | object[] | 먹는 구역 |
| `grade` | object | 섞은 색 보정 |
| `point` | number[] | 본 자리 |
| `volumes` | integer | 후처리 구역 수 |

### `probe.bake` — 프로브 다시 굽기

MCP 도구 `probe_bake`

프로브 볼륨을 다시 굽는다 (장면을 고친 뒤 튕긴 빛·가림을 맞출 때). 그리기가 프레임마다 몇 개씩 굽고, 다 구우면 probe.info의 ready가 참, bakes가 하나 는다

인자 없음.

### `probe.info` — 프로브 상태

MCP 도구 `probe_info` · 읽기만

프로브 볼륨 상태: 켜진 볼륨 수, 쓰는 볼륨(격자 첫 점·수·간격), 굽는 프로브 수와 받은 수, 셰이더가 쓰는지(ready), 다 구운 횟수·시간

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `active` | object | 쓰는 볼륨 |
| `bake_ms` | number | 굽는 시간(ms) |
| `baked` | integer | 구운 프로브 |
| `bakes` | integer | 다 구운 횟수 |
| `probes` | integer | 프로브 수 |
| `rays` | boolean | 광선으로 굽기 |
| `ready` | boolean | 쓸 수 있음 |
| `request` | integer | 굽기 요청 횟수 |
| `total` | integer | 구울 프로브 |
| `volumes` | integer | 프로브 볼륨 수 |

### `render.get` — 그리기 설정 원본 읽기

MCP 도구 `render_get` · 읽기만

지금 씬의 그리기 설정 원본 (되돌리기용 날것). 없으면 render는 null

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `render` | any | 그리기 설정 원본 |
| `scene` | string | 씬 |

### `render.info` — 그리기 정보

MCP 도구 `render_info` · 읽기만

지난 프레임을 어떻게 그렸는지(내부 해상도, PBR·TAA 여부, 블룸 단계, 환경광 굽기, 셰이딩한 광원 수, 그림자 단계·그린 수·누가 드리웠는지, 해·달과 하늘 때)와 지금 그리기 설정·품질을 합친 실제 값

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `batch_draws` | integer | 묶음 그리기 수 |
| `batched_nodes` | integer | 묶어 그리는 노드 수 |
| `bloom_levels` | integer | 블룸 단계 |
| `effective` | object | 품질까지 합친 실제 값 |
| `env_bake_ms` | number | 환경광 굽기(ms) |
| `env_bakes` | integer | 환경광 구운 횟수 |
| `height` | integer | 그린 세로(픽셀) |
| `lights` | integer | 그린 광원 |
| `lights_total` | integer | 모든 광원 |
| `local_shadow_draws` | integer | 광원 그림자 그리기 수 |
| `local_shadows` | integer | 그림자를 드리운 점·스포트·면광 수 |
| `pbr` | boolean | PBR로 그림 |
| `post` | object | 후처리 |
| `probes` | object | 프로브 간접광 |
| `quality` | string | 품질 |
| `reflections` | object | 반사 |
| `rt` | object | 레이트레이싱 |
| `settings` | object | 그리기 설정 |
| `shadow_cascades` | integer | 그림자 단계 |
| `shadow_draws` | integer | 그림자 그리기 수 |
| `shadow_from` | string | 그림자를 만든 빛 |
| `sky` | object | 하늘 |
| `taa` | boolean | TAA(시간 안티에일리어싱) |
| `width` | integer | 그린 가로(픽셀) |

### `render.mode` — 그리기 방식

MCP 도구 `render_mode`

그리기 방식을 고른다: raster(래스터, 가장 빠름), raytracing(레이트레이싱: 화소마다 간접광·광선 그림자·반사·가림), path_tracing(경로 추적 레퍼런스, 멈춰 있으면 표본이 쌓임). mode를 안 주면 읽기만 한다. 돌려준 active는 품질 단계와 그리기 경로를 따진 실제 방식이다 (web·low 품질이나 classic 경로면 raster)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `mode` | `"raster"` \\| `"raytracing"` \\| `"path_tracing"` |  | 그리기 방식 (래스터, 레이트레이싱, 경로 추적) |

| 결과 | 형식 | 설명 |
|---|---|---|
| `active` | `"raster"` \\| `"raytracing"` \\| `"path_tracing"` | 실제로 그리는 방식 |
| `mode` | `"raster"` \\| `"raytracing"` \\| `"path_tracing"` | 고른 방식 (씬에 저장) |
| `quality` | string | 지금 품질 단계 |
| `reason` | string | active가 mode와 다를 때 그 이유 |

### `render.put` — 그리기 설정 원본 쓰기

MCP 도구 `render_put` · 기록 안 남김

씬의 그리기 설정 원본을 통째로 쓴다 (되돌리기용 날것, 기록 안 함). render가 null이면 기본값으로

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `render` | any | 예 |  |
| `scene` | string | 예 |  |

### `render.quality` — 그리기 품질

MCP 도구 `render_quality` · 기록 안 남김

그리기 품질 단계를 바꾼다: low(예전 모습, 반 해상도), medium, high, web. 에디터 설정 render_profile에 저장한다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `profile` | `"low"` \\| `"medium"` \\| `"high"` \\| `"web"` |  | 품질 단계 |

### `render.settings` — 그리기 설정

MCP 도구 `render_settings`

씬의 그리기 설정을 바꾼다 (준 칸만): 경로, 톤매핑, 노출, 자동 노출 범위·속도, 블룸, TAA, FXAA, 후처리 보기, 해, 환경광, 도시 가로등(한꺼번에 켜기·밝기·색온도), 하늘(간단·물리·HDR 그림), 구름, 안개(거리·높이·색), 그리기 방식(mode: raster 래스터, raytracing 레이트레이싱, path_tracing 경로 추적 레퍼런스)과 레이트레이싱 세부(rt_*, path_bounces). 아무 칸도 안 주면 지금 값과 품질 단계를 합친 실제 값을 돌려준다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `adapt_down` | number |  | 어두워질 때 적응 속도(초당), 0.01~50 |
| `adapt_up` | number |  | 밝아질 때 적응 속도(초당), 0.01~50 |
| `atmo_aerial` | number |  | 물리 하늘: 먼 곳이 하늘빛으로 바래는 정도 (실제 공기의 배수, 0 끔), 0~1000 |
| `atmo_mie` | number |  | 물리 하늘: 뿌연 정도 (미 배율), 0~50 |
| `atmo_rayleigh` | number |  | 물리 하늘: 파란 정도 (레일리 배율), 0~10 |
| `aurora` | number |  | 오로라, 0~1 |
| `auto_batch` | boolean |  | 자동 묶기 (조각이 많은 모델을 적은 명령으로 그리기, 멀면 모양 줄이기) |
| `auto_exposure` | boolean |  | 자동 노출 |
| `auto_key` | number |  | 자동 노출이 맞출 중간 회색, 0.01~1 |
| `auto_max_ev` | number |  | 자동 노출 범위: 가장 밝게(EV), -16~16 |
| `auto_min_ev` | number |  | 자동 노출 범위: 가장 어둡게(EV), -16~16 |
| `bloom` | number |  | 블룸 세기 (0이면 끔), 0~1 |
| `bloom_radius` | number |  | 블룸 퍼짐, 0~2 |
| `camera_shake` | boolean |  | 가까운 폭발에 화면 흔들림 |
| `chromatic_aberration` | number |  | 색수차 (가장자리 색 번짐), 0~1 |
| `cloud_cover` | number |  | 구름 양 (0 맑음, 1 흐림), 0~1 |
| `cloud_density` | number |  | 구름 짙기, 0~1 |
| `cloud_detail` | number |  | 구름 가장자리 침식, 0~1 |
| `cloud_height` | number |  | 구름 높이(m), 100~20000, 단위 length |
| `cloud_scale` | number |  | 구름 덩어리 크기(km), 0.1~50 |
| `cloud_shadow` | number |  | 구름 그림자 (땅·안개, 0이면 고르게 어둡게), 0~1 |
| `cloud_speed` | number |  | 바람 빠르기(m/s), 0~200 |
| `cloud_steps` | integer |  | 볼륨 구름 걸음 수 (품질 단계 최대까지), 16~128 |
| `cloud_thickness` | number |  | 구름 두께(m), 50~15000, 단위 length |
| `cloud_type` | `"cumulus"` \\| `"stratocumulus"` \\| `"stratus"` \\| `"cumulonimbus"` \\| `"altocumulus"` \\| `"cirrus"` |  | 구름 종류 (적운, 층적운, 층운, 적란운, 고적운, 권운) |
| `cloud_volumetric` | boolean |  | 볼륨 구름 (끄면 판 구름, 품질 low는 늘 판) |
| `cloud_wind` | number |  | 바람 방향(도), -360~360 |
| `clouds` | boolean |  | 구름 |
| `env_intensity` | number |  | 하늘 환경광 세기, 0~10 |
| `exposure_ev` | number |  | 노출 보정(EV), -10~10 |
| `fog` | boolean |  | 안개 |
| `fog_color` | number[] |  | 안개 색, 3개 |
| `fog_distance_density` | number |  | 거리 안개 짙기 (1 km당 소광), 0~1000 |
| `fog_height` | number |  | 높이 안개 기준 높이(m), -10000~10000, 단위 length |
| `fog_height_density` | number |  | 높이 안개 짙기 (기준 높이에서 1 km당 소광), 0~1000 |
| `fog_height_falloff` | number |  | 높이 안개가 옅어지는 높이(m), 0.5~10000, 단위 length |
| `fog_light_scatter` | number |  | 광원 안개 빛 세기, 0~10 |
| `fog_lights` | boolean |  | 광원이 안개에 빛을 남김 (가로등·스포트 빛 원뿔) |
| `fog_max` | number |  | 안개가 가장 짙어도 가리는 정도, 0~1 |
| `fog_noise` | number |  | 안개 덩어리 세기, 0~1 |
| `fog_noise_size` | number |  | 안개 덩어리 크기(m), 1~1000, 단위 length |
| `fog_start` | number |  | 거리 안개 시작 거리(m), 0~100000, 단위 length |
| `fog_steps` | integer |  | 볼륨 안개 걸음 수 (품질 단계 최대까지), 8~64 |
| `fog_sun_scatter` | number |  | 안개 해 쪽 빛무리 (0 고르게), 0~0.95 |
| `fog_vol_distance` | number |  | 볼륨 안개 거리(m, 그 뒤는 닫힌 식), 10~5000, 단위 length |
| `fog_volumetric` | boolean |  | 볼륨 안개 (빛줄기·광원 빛 원뿔, 끄면 닫힌 식, 품질 low는 늘 닫힌 식) |
| `fxaa` | boolean |  | FXAA 계단 줄이기 |
| `grade_contrast` | number |  | 대비 (1 그대로), 0.5~2 |
| `grade_saturation` | number |  | 채도 (0 흑백, 1 그대로), 0~2 |
| `grade_temperature` | number |  | 색온도 (-1 차갑게, 1 따뜻하게), -1~1 |
| `grade_tint` | number[] |  | 색 곱하기, 3개 |
| `heat_haze` | number |  | 먼 땅 위 열 아지랑이 (불·폭발 둘레는 저절로), 0~1 |
| `lens_blades` | integer |  | 조리개 날 수 (짝수면 갈래가 그만큼, 홀수면 두 배), 5~9 |
| `lens_dirt` | number |  | 렌즈 먼지 (밝은 빛에 뜬다), 0~2 |
| `lens_flare` | number |  | 렌즈 플레어 (해), 0~2 |
| `lens_rain` | boolean |  | 렌즈에 빗방울 (비가 올 때) |
| `lens_starburst` | number |  | 스타버스트 (해에서 뻗는 빛 갈래), 0~2 |
| `light_pollution` | number |  | 빛 공해 (도시 불빛에 흐린 별부터 사라진다), 0~1 |
| `lightning_bolts` | boolean |  | 번개 줄기 |
| `local_shadows` | integer |  | 그림자를 드리우는 점·스포트·면광 최대 수 (가깝고 센 것부터, 0 끔), 0~8 |
| `milky_way` | number |  | 은하수 세기, 0~2 |
| `mode` | `"raster"` \\| `"raytracing"` \\| `"path_tracing"` |  | 그리기 방식 (래스터, 레이트레이싱, 경로 추적) |
| `moon_size` | number |  | 달 크기 (1이 진짜 크기), 0.5~10 |
| `night_key` | number |  | 밤 노출 (어두울 때 맞출 회색 배율, 1이면 낮과 같다), 0.05~1 |
| `particle_collision` | boolean |  | 입자가 건물·지형에 부딪히기 |
| `path` | `"classic"` \\| `"pbr"` |  | 그리기 경로 (예전 모습, PBR) |
| `path_bounces` | integer |  | 경로 추적 튕김 수, 1~8 |
| `path_denoise` | boolean |  | 경로 추적 잡티 거르기 (표본이 쌓일수록 저절로 약해진다) |
| `path_mirror_bounces` | integer |  | 경로 추적: 거울 튕김 수 (보통 튕김과 따로), 0~32 |
| `planar_reflections` | boolean |  | 평면 반사 (거울 노드 하나를 장면을 다시 그려 비춘다) |
| `planar_resolution` | number |  | 평면 반사 해상도 (장면 대비), 0.25~1 |
| `planets` | boolean |  | 행성 (시간대를 켰을 때) |
| `precip_kind` | `"auto"` \\| `"rain"` \\| `"sleet"` \\| `"snow"` |  | 내리는 것 못 박기 (기온으로, 비, 진눈깨비, 눈) |
| `puddle_size` | number |  | 웅덩이 크기(m), 0.2~50, 단위 length |
| `puddles` | number |  | 웅덩이 물 높이 (평평한 위 면에 고인다), 0~1 |
| `rain` | number |  | 강수 세기 (무엇이 내릴지는 기온이 정한다), 0~1 |
| `rain_cover` | boolean |  | 지붕 밑 비 가림 |
| `rain_splashes` | boolean |  | 땅에 튀는 물방울 |
| `rain_streaks` | boolean |  | 빗줄기·눈송이 그리기 |
| `rainbow` | number |  | 무지개 (날씨가 더 크면 날씨 값), 0~1 |
| `reset` | boolean |  | 모두 기본값으로 |
| `rt_ao` | boolean |  | 레이트레이싱 가림 (구석 어둡게) |
| `rt_ao_radius` | number |  | 가림 반지름(m), 0.05~100, 단위 length |
| `rt_ao_rays` | integer |  | 가림 광선 수 (화소마다), 1~16 |
| `rt_gi` | boolean |  | 프로브 GI를 광선으로 굽기 (여러 번 튕김) |
| `rt_gi_history` | integer |  | 픽셀 GI 시간 쌓기 프레임 수, 1~128 |
| `rt_gi_resolution` | number |  | 픽셀 GI 해상도 (장면 대비), 0.25~1 |
| `rt_hardware` | boolean |  | 하드웨어 광선 추적 (장치가 받을 때만, 아니면 소프트웨어) |
| `rt_reflection_bounces` | integer |  | 레이트레이싱: 반사 이어 가기 (마주 본 거울 겹 수), 1~16 |
| `rt_reflection_distance` | number |  | 반사 광선 거리(m), 1~100000, 단위 length |
| `rt_reflection_roughness` | number |  | 반사하는 거칠기 한계, 0~1 |
| `rt_reflections` | boolean |  | 레이트레이싱 반사 |
| `rt_sun_angle` | number |  | 해 원반 지름(도, 그림자 가장자리 흐림), 0~10 |
| `shadow_cascades` | integer |  | 그림자 단계 수, 1~4 |
| `shadow_distance` | number |  | 그림자 거리(m), 5~5000, 단위 length |
| `shadow_resolution` | `512` \\| `1024` \\| `2048` \\| `4096` |  | 그림자 해상도(단계 한 칸, px) |
| `shadow_split` | number |  | 단계 나누기 (0 고르게, 1 가까이 촘촘), 0~1 |
| `shadow_strength` | number |  | 그림자 진하기, 0~1 |
| `sky_image` | string |  | HDR 하늘 그림 파일 (.hdr·.exr, 등장방형) |
| `sky_image_intensity` | number |  | HDR 하늘 밝기 배율, 0~1000 |
| `sky_image_rotation` | number |  | HDR 하늘 돌리기(도), -360~360 |
| `sky_mode` | `"simple"` \\| `"physical"` \\| `"image"` |  | 하늘 (간단, 물리 대기 산란, HDR 그림) |
| `smoke_shadows` | boolean |  | 연기 그림자 |
| `snow_cover` | number |  | 눈 덮임 (위를 보는 면부터 하얗게, 날씨가 더 크면 날씨 값), 0~1 |
| `snow_depth` | number |  | 눈 깊이 (덮임 1일 때, m), 0~1, 단위 length |
| `ssr` | boolean |  | 화면 반사 (매끈한 면에 화면에 보이는 것이 비친다) |
| `ssr_roughness` | number |  | 화면 반사를 하는 거칠기 한계, 0~1 |
| `ssr_steps` | integer |  | 화면 반사 걸음 수 (품질 단계 최대까지), 8~64 |
| `star_brightness` | number |  | 별 밝기 배율, 0~4 |
| `stars` | boolean |  | 밤하늘 (별·은하수·달 위상) |
| `street_light_kelvin` | number |  | 가로등 색온도(K), 1000~20000 |
| `street_light_lm` | number |  | 가로등 하나 밝기(lm), 0~200000 |
| `street_lights` | boolean |  | 도시 가로등 모두 켜기 |
| `sun_azimuth` | number |  | 해 방위(도), -360~360 |
| `sun_elevation` | number |  | 해 높이(도, 0 아래는 밤: 달이 뜬다), -90~90 |
| `sun_intensity` | number |  | 해 세기, 0~100 |
| `sun_shadows` | boolean |  | 해 그림자 |
| `sun_size` | number |  | 해 크기 (1이 진짜 크기), 0.5~10 |
| `surface_wetness` | number |  | 젖음 (면이 어둡고 매끈해진다, 날씨가 더 크면 날씨 값), 0~1 |
| `taa` | boolean |  | TAA 시간 계단 줄이기 (원근만) |
| `taa_feedback` | number |  | TAA 이전 프레임 비율, 0~0.98 |
| `tonemap` | `"aces"` \\| `"agx"` \\| `"neutral"` \\| `"reinhard"` \\| `"none"` |  | 톤매핑 방법 (ACES, AgX, 중립, Reinhard, 끔) |
| `underwater` | boolean |  | 물 밑 안개 (카메라가 바다 밑일 때) |
| `vegetation_wind` | boolean |  | 바람에 흔들림 (메시의 wind_sway) |
| `view` | `"final"` \\| `"hdr"` \\| `"bloom"` \\| `"luminance"` |  | 후처리 보기 (최종, HDR, 블룸만, 휘도) |
| `vignette` | number |  | 비네트 (가장자리 어둡게), 0~1 |
| `water` | boolean |  | 물 그리기 (바다·호수·강·폭포) |
| `water_caustics` | boolean |  | 물빛 무늬 (바다 밑 면) |
| `water_fft` | boolean |  | FFT 바다 파도 (끄면 파도 12개) |
| `water_ripples` | boolean |  | 배·사람이 만드는 물결 |

## scene

### `scene.clone` — 씬 복제본 만들기

MCP 도구 `scene_clone`

씬을 통째로 복제한 새 씬을 만들고 연다 (파일 경로는 따라가지 않음)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `name` | string |  | 새 씬 이름 |
| `source` | string |  | 복제할 씬(없으면 지금 씬) |

### `scene.copy` — 복사

MCP 도구 `scene_copy` · 기록 안 남김

노드를 복사해 둔다(다른 씬에 붙여 넣을 수 있다)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |

### `scene.copyto` — 다른 씬으로 복사

MCP 도구 `scene_copyto`

노드를 다른 씬으로 바로 복사한다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |
| `scene` | string | 예 | 넣을 씬 |

### `scene.create` — 노드 만들기

MCP 도구 `scene_create`

노드를 만든다. shape로 기본 도형·광원·카메라를 고르고, 만든 노드를 고른다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `components` | object |  | 더 넣을 컴포넌트 |
| `name` | string |  | 이름 |
| `parent` | integer |  | 부모 id(0이면 맨 위), 0~ |
| `position` | number[] |  | 위치, 3개 |
| `select` | boolean |  | 만든 뒤 고르기, 기본 true |
| `shape` | `"empty"` \\| `"box"` \\| `"sphere"` \\| `"plane"` \\| `"cylinder"` \\| `"cone"` \\| `"stairs"` \\| `"ramp"` \\| `"block"` \\| `"light"` \\| `"camera"` \\| `"sound"` \\| `"curve"` \\| `"decal"` \\| `"post_volume"` \\| `"probe_volume"` \\| `"weather_zone"` \\| `"particle_emitter"` \\| `"water"` \\| `"fire"` \\| `"cloth"` \\| `"rope"` |  | 종류, 기본 "box" |

### `scene.delete` — 지우기

MCP 도구 `scene_delete`

노드를 아래 노드까지 지운다(되돌리기 가능). ids가 없으면 고른 것 (도시를 골랐으면 도시를 통째로)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  | 노드 id |

### `scene.duplicate` — 복제

MCP 도구 `scene_duplicate`

노드를 같은 자리(또는 offset만큼 옮긴 자리)에 복사하고, 복사본을 고른다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |
| `offset` | number[] |  | 옮길 거리, 3개 |

### `scene.group` — 그룹 만들기

MCP 도구 `scene_group`

고른 노드를 새 그룹(빈 노드) 아래로 묶는다 (Ctrl+G). 그룹의 피벗은 묶은 것의 바닥 가운데, 월드 자리는 그대로

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |
| `name` | string |  | 이름, 기본 "그룹" |

### `scene.list` — 씬 목록

MCP 도구 `scene_list` · 읽기만

씬 목록과 각 씬의 노드 수, 지금 연 씬

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `active` | string | 지금 연 씬 |
| `scenes` | object[] | 씬 목록 |

### `scene.new` — 새 씬

MCP 도구 `scene_new`

새 빈 씬을 만들고 연다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `name` | string | 예 | 씬 이름 |

### `scene.node` — 노드 보기

MCP 도구 `scene_node` · 읽기만

노드 하나의 모든 값(이름, 부모, 자식, 컴포넌트)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer | 예 | 노드 id, 1~ |
| `scene` | string |  |  |

| 결과 | 형식 | 설명 |
|---|---|---|
| `children` | number[] | 자식 |
| `components` | any | 컴포넌트 |
| `id` | integer | 번호 |
| `name` | string | 이름 |
| `parent` | integer | 부모 |

### `scene.open` — 씬 열기

MCP 도구 `scene_open` · 기록 안 남김

다른 씬으로 바꿔 연다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `name` | string | 예 | 씬 이름 |

### `scene.paste` — 붙여넣기

MCP 도구 `scene_paste`

복사해 둔 노드를 붙여 넣는다. scene을 주면 그 씬에 넣는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `offset` | number[] |  | 3개 |
| `parent` | integer |  | 0~ |
| `scene` | string |  | 넣을 씬(없으면 지금 씬) |

### `scene.remove` — 씬 지우기

MCP 도구 `scene_remove`

씬을 지운다(되돌리기 가능). 마지막 씬은 지울 수 없다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `name` | string | 예 | 씬 이름 |

### `scene.rename` — 이름 바꾸기

MCP 도구 `scene_rename`

노드 이름을 바꾼다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer | 예 | 1~ |
| `name` | string | 예 | 새 이름 |

### `scene.reparent` — 부모 바꾸기

MCP 도구 `scene_reparent`

노드를 다른 부모 아래로 옮긴다(0이면 맨 위). 자기 아래로는 못 옮긴다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |
| `index` | integer |  | 형제 사이 자리, 0~ |
| `keep_world` | boolean |  | 월드 자리 지키기, 기본 false |
| `parent` | integer | 예 | 0~ |

### `scene.replace` — 같은 자리 교체

MCP 도구 `scene_replace`

고른 노드를 같은 자리에서 다른 것으로 바꾼다: 다른 노드(with_node, 그 아래까지 복사), 메시 에셋(with_asset), 기본 도형(with_shape)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |
| `keep_scale` | boolean |  | 크기는 원래 것대로, 기본 true |
| `with_asset` | string |  | 바꿀 메시 에셋 id |
| `with_node` | integer |  | 바꿀 노드 id, 1~ |
| `with_shape` | `"box"` \\| `"sphere"` \\| `"plane"` \\| `"cylinder"` \\| `"cone"` \\| `"stairs"` \\| `"ramp"` |  | 바꿀 기본 도형 |

### `scene.set` — 값 바꾸기

MCP 도구 `scene_set`

노드들의 컴포넌트 값을 바꾼다. key를 주면 그 칸만, 없으면 value 객체의 칸들을 합친다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `component` | string | 예 |  |
| `ids` | integer[] |  |  |
| `key` | string |  |  |
| `value` | any | 예 |  |

### `scene.tree` — 노드 나무

MCP 도구 `scene_tree` · 읽기만

씬의 노드 나무: id, 이름, 컴포넌트 이름, 자식. city는 씬에 도시가 있는지

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `depth` | integer |  | 깊이, 1~64, 기본 64 |
| `flags` | boolean |  | 노드마다 자기 숨김·잠금·클릭 막기(hidden, locked, unpickable)도 넣기, 기본 false |
| `scene` | string |  | 씬 이름(없으면 지금 씬) |

| 결과 | 형식 | 설명 |
|---|---|---|
| `city` | boolean | 도시가 있음 |
| `nodes` | object[] | 노드 |
| `scene` | string | 씬 |

### `scene.ungroup` — 그룹 풀기

MCP 도구 `scene_ungroup`

그룹을 푼다 (Ctrl+Shift+G): 자식을 그룹의 부모로 옮기고(월드 자리 그대로), 모양 없는 빈 그룹은 지운다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |
| `keep_group` | boolean |  | 빈 그룹 남기기, 기본 false |

## script

### `input.get` — 입력 표 보기

MCP 도구 `input_get` · 읽기만

입력 표: 동작 이름마다 키 이름들. changed는 기본 표에서 바꾼 것만

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `actions` | object | 동작 → 키 이름들 |
| `changed` | object | 기본 표에서 바꾼 것 |

### `input.set` — 입력 표

MCP 도구 `input_set`

입력 표를 바꾼다. 넣은 동작만 바뀌고, null이면 기본값으로 돌아가고(새 동작이면 없어지고), reset이면 먼저 모두 기본값으로 돌린다. 키 이름은 KeyW·Space·ShiftLeft(KeyboardEvent.code), Mouse0~2, Pad0~16, PadAxis0-·PadAxis0+

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `actions` | object | 예 | 동작 → 키 이름들 |
| `reset` | boolean |  | 기본값으로, 기본 false |

| 결과 | 형식 | 설명 |
|---|---|---|
| `actions` | object | 동작 → 키 이름들 |
| `changed` | object | 기본 표에서 바꾼 것 |

### `script.add` — 스크립트 만들기

MCP 도구 `script_add`

새 스크립트를 만든다. template: empty 빈 틀, third-person 3인칭 캐릭터, first-person 1인칭 캐릭터, collect 모으는 물건, platform 오가는 발판. 노드에는 scene.create나 component.add로 script 컴포넌트를 붙이고 file에 이름을 넣는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `path` | string | 예 | 파일 |
| `template` | `"empty"` \\| `"third-person"` \\| `"first-person"` \\| `"collect"` \\| `"platform"` |  | 틀, 기본 "empty" |

| 결과 | 형식 | 설명 |
|---|---|---|
| `path` | string | 파일 |
| `text` | string | 글 |

### `script.allow` — 받은 스크립트 켜기

MCP 도구 `script_allow` · 사람만 (MCP 불가) · 기록 안 남김

받은 파일의 스크립트를 켜거나 막는다. 사람만 할 수 있다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `on` | boolean |  | 켜기, 기본 true |

| 결과 | 형식 | 설명 |
|---|---|---|
| `blocked` | boolean | 막힘 |

### `script.debug.break` — 중단점

MCP 도구 `script_debug_break` · 기록 안 남김

중단점을 건다(on이 false면 뺀다). 게임이 그 줄에 오면 그 프레임이 끝날 때 멈추고, 그 줄부터 지나간 줄과 변수를 script.debug.state로 본다. 문장이 없는 줄이면 그 아래 첫 문장에 걸린다. 중단점 없이 시작한 게임에는 다시 시작해야 걸린다(armed가 false). 프로젝트에는 저장하지 않는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `line` | integer | 예 | 줄, 1~1000000 |
| `on` | boolean |  | 걸기, 기본 true |
| `path` | string | 예 | 파일 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `armed` | boolean | 중단점이 듣는 게임 |
| `breakpoints` | object[] | 중단점 |
| `running` | boolean | 도는 중 |
| `stopped` | object \\| null | 멈춘 자리 |

### `script.debug.clear` — 중단점 모두 빼기

MCP 도구 `script_debug_clear` · 기록 안 남김

중단점을 모두 뺀다

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `armed` | boolean | 중단점이 듣는 게임 |
| `breakpoints` | object[] | 중단점 |
| `running` | boolean | 도는 중 |
| `stopped` | object \\| null | 멈춘 자리 |

### `script.debug.state` — 디버거 상태

MCP 도구 `script_debug_state` · 읽기만

디버거의 모습: 중단점과 멈춘 자리(파일, 줄, 부른 차례, 변수). step/steps는 적어 둔 줄 가운데 몇 번째인지. 값은 그 줄을 돌리기 바로 전의 것이다

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `armed` | boolean | 중단점이 듣는 게임 |
| `breakpoints` | object[] | 중단점 |
| `running` | boolean | 도는 중 |
| `stopped` | object \\| null | 멈춘 자리 |

### `script.debug.step` — 한 줄씩

MCP 도구 `script_debug_step` · 기록 안 남김

멈춘 자리에서 옮긴다. over 다음 줄, into 부르는 함수 안으로, out 함수 밖으로, back 앞 줄로, continue 다음 중단점까지. 적어 둔 프레임이 끝나면 게임을 다음 문장이 나올 때까지(2초까지) 넘기고, continue는 게임을 다시 돌린다. 이미 지나간 프레임을 되짚는 것이라 변수는 바꿀 수 없다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `kind` | `"over"` \\| `"into"` \\| `"out"` \\| `"back"` \\| `"continue"` |  | 옮기기, 기본 "over" |

| 결과 | 형식 | 설명 |
|---|---|---|
| `armed` | boolean | 중단점이 듣는 게임 |
| `breakpoints` | object[] | 중단점 |
| `running` | boolean | 도는 중 |
| `stopped` | object \\| null | 멈춘 자리 |

### `script.event` — 스크립트에 알리기

MCP 도구 `script_event` · 기록 안 남김

도는 게임의 스크립트에 일을 알린다. 스크립트는 ui.on(name, fn)으로 받는다. 2D 화면의 단추가 prism.call('script.event', {name, data})로 부른다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `data` | any |  | 값 |
| `name` | string | 예 | 이름 |

### `script.file.compiled` — 스크립트의 JS 넣기

MCP 도구 `script_file_compiled` · 사람만 (MCP 불가) · 기록 안 남김

TS를 바꾼 JS를 넣는다 (짝 .ts가 있는 .js만, 기록 안 함)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `path` | string | 예 | 파일 |
| `text` | string | 예 | 글 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `changed` | boolean | 바뀜 |
| `path` | string | 파일 |
| `size` | integer | 크기(바이트) |

### `script.file.get` — 스크립트 읽기

MCP 도구 `script_file_get` · 읽기만

스크립트 글을 읽는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `path` | string | 예 | 파일 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `path` | string | 파일 |
| `text` | string | 글 |

### `script.file.set` — 스크립트 쓰기

MCP 도구 `script_file_set`

스크립트를 쓴다 (없으면 만든다). TS나 JS, 512KB까지. export default class extends Script 하나에 start·update(dt)·fixedUpdate(dt)·onContact(other, contact)·onContactEnd·stop을 두고, export const values로 인스펙터에서 바꿀 값을 낸다. 쓸 수 있는 것은 docs/guide/game.md와 engine/bindings/ts/prism-game.d.ts. 도는 게임에는 다시 시작할 때 들어간다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `path` | string | 예 | 파일 |
| `text` | string | 예 | 글 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `changed` | boolean | 바뀜 |
| `path` | string | 파일 |
| `size` | integer | 크기(바이트) |

### `script.get` — 스크립트 모두 읽기

MCP 도구 `script_get` · 읽기만

스크립트와 입력 표 전체 (되돌리기용 날것)

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `files` | object | 파일 (경로 → 글) |
| `input` | any | 입력 표 |

### `script.list` — 스크립트 목록

MCP 도구 `script_list` · 읽기만

게임 스크립트 파일 목록. values는 파일의 공개 값(export const values), blocked면 사람이 켜기 전에는 돌지 않는다

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `blocked` | boolean | 막힘 |
| `files` | object[] | 파일 |

### `script.put` — 스크립트 모두 쓰기

MCP 도구 `script_put` · 기록 안 남김

스크립트와 입력 표를 통째로 쓴다 (되돌리기용 날것, 기록 안 함)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `files` | object | 예 | 파일 (경로 → 글) |
| `input` | any |  | 입력 표 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `files` | integer | 파일 수 |

### `script.remove` — 스크립트 빼기

MCP 도구 `script_remove`

스크립트를 프로젝트에서 뺀다 (폴더에 이미 쓴 파일은 지우지 않는다)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `path` | string | 예 | 파일 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `path` | string | 파일 |

### `script.root.get` — 스크립트 폴더 읽기

MCP 도구 `script_root_get` · 읽기만

스크립트 폴더

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `path` | string | 폴더 |

### `script.root.set` — 스크립트 폴더

MCP 도구 `script_root_set` · 사람만 (MCP 불가) · 기록 안 남김

스크립트 폴더를 정한다. load(기본)면 폴더에서 읽고(읽은 스크립트는 사람이 켤 때까지 막힌다), 아니면 지금 것을 폴더에 쓴다. 빈 글이면 메모리에만 둔다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `load` | boolean |  | 폴더에서 읽기, 기본 true |
| `path` | string | 예 | 폴더 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `blocked` | boolean | 막힘 |
| `files` | integer | 파일 수 |
| `path` | string | 폴더 |

### `script.status` — 스크립트 상태

MCP 도구 `script_status` · 읽기만

게임 스크립트가 도는 모습: 스크립트 수, 지난 프레임에 쓴 시간, 오류 (끝난 뒤에는 마지막 게임의 오류)

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `blocked` | boolean | 막힘 |
| `errors` | object[] | 오류 |
| `frame_ms` | number | 프레임 시간 (ms) |
| `memory` | integer | JS 메모리 (바이트) |
| `running` | boolean | 도는 중 |
| `scripts` | integer | 스크립트 수 |

## selection

### `selection.all` — 모두 고르기

MCP 도구 `selection_all` · 기록 안 남김

지금 씬의 노드를 모두 고른다

인자 없음.

### `selection.clear` — 선택 비우기

MCP 도구 `selection_clear` · 기록 안 남김

선택을 비운다

인자 없음.

### `selection.get` — 선택 보기

MCP 도구 `selection_get` · 읽기만

고른 노드 id와 이름. city가 참이면 도시를 통째로 골랐다

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `city` | boolean | 도시를 고름 |
| `ids` | number[] | 고른 번호 |
| `nodes` | object[] | 고른 노드 |

### `selection.invert` — 선택 뒤집기

MCP 도구 `selection_invert` · 기록 안 남김

고른 것과 안 고른 것을 뒤바꾼다

인자 없음.

### `selection.set` — 고르기

MCP 도구 `selection_set` · 기록 안 남김

노드를 고른다. mode: replace(바꾸기), add(더하기), remove(빼기), toggle(뒤집기)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] | 예 |  |
| `mode` | `"replace"` \\| `"add"` \\| `"remove"` \\| `"toggle"` |  | 기본 "replace" |

### `selection.similar` — 같은 것 모두 고르기

MCP 도구 `selection_similar` · 기록 안 남김

고른 것과 같은 메시(도형)·재질(색)·프리팹·태그를 가진 노드를 모두 고른다. id가 없으면 지금 고른 것을 기준으로

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `add` | boolean |  | 지금 선택에 더하기, 기본 false |
| `by` | `"mesh"` \\| `"material"` \\| `"prefab"` \\| `"tag"` | 예 | 기준 |
| `id` | integer |  | 기준 노드, 1~ |

## settings

### `settings.get` — 설정 보기

MCP 도구 `settings_get` · 읽기만

에디터 설정: 단위, 자동 저장 간격, 카메라 속도, 툴팁, 화면 배율, 스냅, 기즈모, 고르기, 보기 방식, 단축키

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `schema` | any | 입력 칸 정의 |
| `settings` | object | 설정 |

### `settings.set` — 설정 바꾸기

MCP 도구 `settings_set` · 기록 안 남김

에디터 설정을 바꾼다 (준 칸만). 파일이 있으면 저장한다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `autosave_minutes` | integer |  | 자동 저장 간격(분, 0이면 끔), 0~120 |
| `budget_warn` | boolean |  | 예산을 넘으면 알리기 (셀 폴리곤·메모리, GPU 메모리) |
| `camera_speed` | number |  | 카메라 속도, 0.1~10 |
| `city_paint_radius` | number |  | 칠하기 붓 반지름(m), 1~200 |
| `city_paint_use` | `"residential"` \\| `"commercial"` \\| `"office"` \\| `"industrial"` \\| `"civic"` \\| `"park"` \\| `"nature"` \\| `"farm"` \\| `"water"` |  | 칠할 구역 쓰임 (주거, 상업, 업무, 공업, 공공, 공원, 자연, 농지, 물) |
| `city_parcel_width` | number |  | 필지 폭(m), 4~200 |
| `city_road_profile` | `"2lane"` \\| `"4lane"` \\| `"oneway"` \\| `"alley"` |  | 새 도로 단면 (2차선, 4차선, 일방통행, 골목) |
| `city_snap_mode` | `"any"` \\| `"center"` \\| `"lane"` \\| `"edge"` \\| `"walk"` |  | 도로 붙이기 방식 (가장 가까운 것, 도로 가운데 선, 차로 가운데, 도로 가장자리, 보도) |
| `culling` | boolean |  | 컬링: 시야 밖·가려진 것을 그리지 않기 |
| `culling_occlusion` | boolean |  | 가림 컬링 (건물·큰 상자 뒤에 가려진 것) |
| `culling_show` | boolean |  | 컬링이 뺀 것을 색으로 보기 (빨강 시야 밖, 파랑 가려짐) |
| `frame_budget_ms` | number |  | 프레임 예산(ms). 성능 그래프의 기준선 (16.7이면 60fps), 1~1000 |
| `gizmo_pivot` | `"median"` \\| `"individual"` |  | 여럿을 돌리고 키울 때 기준 (공통 중심, 각자 피벗) |
| `gizmo_space` | `"world"` \\| `"local"` |  | 기즈모 방향 |
| `import_ask` | boolean |  | 파일을 끌어 놓으면 가져오기 설정을 먼저 묻기 |
| `language` | `"ko"` \\| `"en"` |  | 화면 언어 (한국어, English) |
| `layout` | string |  | 패널 배치 |
| `layouts` | object |  | 저장한 패널 배치 |
| `memory_budget_geometry_mb` | number |  | 메시 GPU 메모리 예산(MB, 노드·도시·합친 메시), 1~1000000 |
| `memory_budget_textures_mb` | number |  | 재질 그림 GPU 메모리 예산(MB), 1~1000000 |
| `nav_lane_edit` | boolean |  | 3D 뷰에서 차로 고치기 (누르면 끄고 켜기, 노드에서 노드로 끌면 더하기) |
| `pick_filter` | `"all"` \\| `"mesh"` \\| `"light"` \\| `"camera"` \\| `"collider"` \\| `"sound"` \\| `"empty"` |  | 고를 대상 |
| `place_density` | number |  | 칠해 놓기 밀도 (100m²마다), 0.01~100 |
| `place_node` | integer |  | 칠해 놓을 노드 id, 0~ |
| `place_source` | `"tree"` \\| `"bush"` \\| `"rock"` \\| `"box"` \\| `"node"` |  | 칠해 놓을 것 |
| `play_keep` | `"ask"` \\| `"all"` \\| `"none"` |  | 플레이를 끝낼 때 바뀐 값: 묻기, 모두 남기기, 모두 버리기 |
| `render_profile` | `"low"` \\| `"medium"` \\| `"high"` \\| `"web"` |  | 그리기 품질 (낮음, 보통, 높음, 웹) |
| `select_mode` | `"object"` \\| `"group"` |  | 클릭하면 고를 것 (오브젝트, 그룹 전체. 그룹은 더블클릭으로 들어간다) |
| `show_cells` | boolean |  | 셀 경계와 번호 보이기 |
| `show_colliders` | boolean |  | 충돌체 선 보이기 (몸체 종류마다 색) |
| `show_dimensions` | boolean |  | 고른 것의 크기 보이기 |
| `show_lanes` | boolean |  | 차로 연결 보이기 |
| `show_nav` | boolean |  | 걸을 수 있는 곳 색으로 보이기 |
| `show_sounds` | boolean |  | 모든 소리의 범위 보이기 (끄면 고른 소리만) |
| `show_tooltips` | boolean |  | 툴팁 보이기 |
| `snap` | boolean |  | 스냅 켜기 (Ctrl을 누르는 동안 반대로) |
| `snap_city` | boolean |  | 끌어 옮길 때 도로에 붙이기 |
| `snap_move` | number |  | 이동 스냅(m), 0~1000 |
| `snap_points` | boolean |  | 다른 물체의 점·모서리·면에 붙이기 |
| `snap_rotate` | number |  | 회전 스냅(도), 0~180 |
| `snap_scale` | number |  | 크기 스냅, 0~10 |
| `snap_surface` | boolean |  | 끌 때 표면에 놓고 법선으로 세우기 |
| `stats_overlay` | boolean |  | 3D 뷰 구석에 화면 통계 보이기 (프레임, 그리기 호출, 삼각형) |
| `terrain_cut` | number |  | 지형 길 깎는 비탈, 0~50 |
| `terrain_density` | number |  | 풀·나무 밀도 (100m²마다), 0~100 |
| `terrain_erase` | boolean |  | 풀·나무·칠해 놓기 지우개 |
| `terrain_fill` | number |  | 지형 길 메우는 비탈, 0~50 |
| `terrain_foliage` | `"grass"` \\| `"tree"` |  | 칠할 풀·나무 |
| `terrain_layer` | `"dirt"` \\| `"grass"` \\| `"rock"` \\| `"clear"` |  | 칠할 땅 층 |
| `terrain_mode` | `"raise"` \\| `"lower"` \\| `"flatten"` \\| `"smooth"` \\| `"path"` \\| `"layer"` \\| `"foliage"` \\| `"place"` |  | 지형 붓 |
| `terrain_paint_strength` | number |  | 땅 층 붓 세기, 0~1 |
| `terrain_radius` | number |  | 지형 붓 반경(m), 0.5~200 |
| `terrain_strength` | number |  | 지형 붓 세기 (올리기·내리기는 누르고 있는 1초에 m), 0~50 |
| `terrain_width` | number |  | 지형 길 폭(m), 0.5~200 |
| `theme` | `"dark"` \\| `"light"` \\| `"classic"` |  | 화면 밝기 테마 (어둡게, 밝게, 고전) |
| `trackpad_speed` | number |  | 3D 뷰 트랙패드 빠르기, 0.1~5 |
| `ui_scale` | number |  | 화면 크기 배율, 0.5~3 |
| `units` | `"m"` \\| `"cm"` \\| `"ft"` |  | 길이 단위 |
| `view_bookmarks` | object |  | 카메라 책갈피 (1~9, Ctrl+숫자로 남김) |
| `view_mode` | `"lit"` \\| `"unlit"` \\| `"wireframe"` \\| `"normals"` \\| `"lod"` |  | 보기 방식 |
| `view_pointer` | `"auto"` \\| `"trackpad"` \\| `"mouse"` |  | 3D 뷰 스크롤 장치 (자동으로 가리기, 트랙패드, 마우스 휠) |
| `world_budget_mb` | number |  | 셀 하나의 메모리 예산(MB), 1~100000 |
| `world_budget_triangles` | number |  | 셀 하나의 폴리곤 예산, 1000~100000000 |
| `world_hlod` | boolean |  | 멀리 있는 셀을 합친 메시로 그리기 |
| `world_hlod_cluster` | number |  | 합친 메시 LOD 1 모으기 칸(m), 0.25~64 |
| `world_hlod_grid` | integer |  | LOD 2 기둥 임포스터 칸 수(한 변), 2~64 |
| `world_load_radius` | number |  | 셀을 올리는 반경(m), 64~100000 |
| `world_loads_per_frame` | integer |  | 한 프레임에 올리는 셀 수, 1~1000 |
| `world_lod1` | number |  | LOD 1이 되는 거리(m), 0~100000 |
| `world_lod2` | number |  | LOD 2(멀리, 임포스터)가 되는 거리(m), 0~100000 |
| `world_origin_notice` | boolean |  | 원점(카메라가 든 셀)이 옮겨지면 알리기 |
| `world_streaming` | boolean |  | 카메라 둘레 셀만 올리기 (끄면 모든 셀) |

## shader

### `shader.edit` — 셰이더 고칠 파일 만들기

MCP 도구 `shader_edit` · 기록 안 남김

셰이더를 고칠 파일을 만든다 (작업 폴더/shaders/<이름>.wgsl, 없으면 빌드 판을 복사). 고치고 저장하면 바로 다시 불러온다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `name` | string | 예 | 셰이더 이름 |

### `shader.list` — 셰이더 목록

MCP 도구 `shader_list` · 읽기만

셰이더 목록: 상태(builtin 빌드 판, ok 고친 파일 판, error, checking), 고칠 파일 자리, 마지막 오류와 줄

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `compiler` | string | 컴파일러 |
| `dir` | string | 고칠 폴더 |
| `shaders` | object[] | 셰이더 |

### `shader.reload` — 셰이더 다시 불러오기

MCP 도구 `shader_reload` · 기록 안 남김

셰이더 파일을 다시 읽어 컴파일한다 (이름이 없으면 모두)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `name` | string |  | 셰이더 이름 (비면 모두) |

### `shader.revert` — 셰이더 되돌리기

MCP 도구 `shader_revert` · 기록 안 남김

고친 셰이더 파일을 지우고 빌드에 넣은 판으로 돌아간다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `name` | string | 예 | 셰이더 이름 |

### `shader.source` — 셰이더 원문

MCP 도구 `shader_source` · 읽기만

셰이더 원문(WGSL): 고친 파일이 있으면 그것, 없으면 빌드에 넣은 판

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `builtin` | boolean |  | 빌드 판을 보기, 기본 false |
| `name` | string | 예 | 셰이더 이름 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `column` | integer | 오류 칸 |
| `error` | string | 오류 |
| `file` | boolean | 고친 파일 씀 |
| `line` | integer | 오류 줄 |
| `name` | string | 이름 |
| `path` | string | 파일 |
| `revision` | integer | 고친 횟수 |
| `source` | string | 원문 |
| `status` | string | 상태 |

### `shader.write` — 셰이더 쓰기

MCP 도구 `shader_write` · 기록 안 남김

셰이더 파일에 원문을 쓰고 다시 불러온다. 컴파일이 안 되면 오류와 줄을 돌려주고 앞의 판을 계속 쓴다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `name` | string | 예 | 셰이더 이름 |
| `source` | string | 예 | WGSL 원문 |

## sockets

### `attach.clear` — 소켓에서 떼기

MCP 도구 `attach_clear`

소켓에서 떼어 낸다. 기본은 월드 자리를 두고 소켓 노드의 부모 아래로 옮긴다. keep_parent면 자식으로 둔 채 따라가기만 멈춘다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  | 뗄 노드 |
| `keep_parent` | boolean |  | 부모 그대로 두기, 기본 false |

### `attach.set` — 소켓에 붙이기

MCP 도구 `attach_set`

노드를 다른 노드(target)의 소켓에 붙인다. 붙은 노드는 target의 자식이 되고 소켓 자리(겉면)를 따라간다. position·rotation은 소켓 자리에서 덧붙인 위치(m)·회전(도). ids가 없으면 고른 노드 (target은 뺀다)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  | 붙일 노드 |
| `position` | number[] |  | 덧붙인 위치, 3개, 기본 [0,0,0], 단위 length |
| `rotation` | number[] |  | 덧붙인 회전(도), 3개, 기본 [0,0,0] |
| `socket` | string | 예 | 소켓 이름 |
| `target` | integer | 예 | 소켓 노드, 1~ |

| 결과 | 형식 | 설명 |
|---|---|---|
| `ids` | integer[] | 붙인 노드 |

### `socket.add` — 소켓 두기

MCP 도구 `socket_add`

노드 메시 겉면에 소켓을 둔다. point(월드, 없으면 3D 커서)에 가장 가까운 겉면 점이나 vertex(정점 번호)에. 같은 이름이 있으면 바꾼다. 뼈대 메시면 지금 포즈에서 찾고, 그 뒤로 포즈를 따라간다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `align` | boolean |  | 겉면 따라 돌리기, 기본 true |
| `id` | integer |  | 노드 (없으면 고른 것), 1~ |
| `name` | string | 예 | 이름 |
| `offset` | number |  | 띄움(m), -100~100, 기본 0, 단위 length |
| `point` | number[] |  | 월드 자리 (없으면 3D 커서), 3개, 단위 length |
| `vertex` | integer |  | 정점 번호 (point 대신), 0~ |

| 결과 | 형식 | 설명 |
|---|---|---|
| `align` | boolean | 겉면 따라 돌리기 |
| `attached` | integer[] | 붙은 노드 |
| `bary` | number[] | 무게중심 좌표 |
| `name` | string | 이름 |
| `normal` | number[] | 법선 |
| `offset` | number | 띄움(m) |
| `point` | number[] | 월드 자리 |
| `triangle` | integer | 삼각형 |
| `valid` | boolean | 메시 위에 있음 |

### `socket.list` — 소켓 목록

MCP 도구 `socket_list` · 읽기만

소켓 목록. id를 주면 그 노드만, 없으면 씬에서 소켓이 있는 모든 노드. 소켓마다 월드 자리·법선·붙은 노드

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer |  | 노드, 1~ |

| 결과 | 형식 | 설명 |
|---|---|---|
| `nodes` | object[] | 소켓 노드 |

### `socket.remove` — 소켓 지우기

MCP 도구 `socket_remove`

노드의 소켓을 지운다. 거기 붙은 노드는 그 자리에 남고 attach가 떨어진다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer |  | 노드 (없으면 고른 것), 1~ |
| `name` | string | 예 | 이름 |

## terrain

### `place.paint` — 칠해 놓기

MCP 도구 `place_paint`

붓 한 획으로 나무(tree)·덤불(bush)·바위(rock)·상자(box)나 고른 노드(node)를 땅 위에 밀도대로 놓는다. 자리는 세상에 고정된 흔들린 격자라 같은 곳을 다시 칠하면 빈자리만 채운다. erase는 획 반경 안의 칠해 놓은 것(같은 붓만, all이면 모두)을 지운다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `all` | boolean |  | 지우개가 붓 종류를 가리지 않는다, 기본 false |
| `density` | number |  | 밀도 (100m²마다 개수), 0.01~100, 기본 4 |
| `erase` | boolean |  | 지우개, 기본 false |
| `node` | integer |  | 놓을 노드 id (source가 node일 때), 0~, 기본 0 |
| `pts` | number[][] | 예 | 점 [x, z] |
| `radius` | number |  | 반경(m), 0.5~200, 기본 8 |
| `rotate` | boolean |  | 제자리에서 아무렇게나 돌리기, 기본 true |
| `scale_jitter` | number |  | 크기 흔들기, 0~0.9, 기본 0.25 |
| `seed` | integer |  | 씨앗, 0~2147483647, 기본 1 |
| `source` | `"tree"` \\| `"bush"` \\| `"rock"` \\| `"box"` \\| `"node"` |  | 놓을 것, 기본 "tree" |

### `terrain.brush` — 지형 붓

MCP 도구 `terrain_brush`

지형 붓 한 획: 점들을 지나며 반경 안의 땅을 올리거나(raise) 내리거나(lower) 평평하게(flatten, 획이 지난 곳의 평균 높이로, times를 주면 시작한 자리의 높이로) 부드럽게(smooth) 한다. 도로를 깎기 전에 들어간다. times로 점마다 머문 시간을 주면 누르고 있는 붓처럼 시간만큼 쌓인다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `mode` | `"raise"` \\| `"lower"` \\| `"flatten"` \\| `"smooth"` |  | 붓, 기본 "raise" |
| `pts` | number[][] | 예 | 점 [x, z] |
| `radius` | number |  | 반경(m), 0.5~200, 기본 15 |
| `strength` | number |  | 세기 (올리기·내리기는 m, times를 주면 1초에 m. 평평하게·부드럽게는 0..1), 0~50, 기본 2 |
| `times` | number[] |  | 점마다 머문 시간(초) |

### `terrain.edit.remove` — 지형 편집 지우기

MCP 도구 `terrain_edit_remove`

지형 편집 하나를 지운다 (붓·길·평지·도로 깎기·층·풀나무)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | string | 예 | 편집 id |

### `terrain.edits` — 지형 편집 목록

MCP 도구 `terrain_edits` · 읽기만

지형 편집 목록: 평지(pad)·도로 깎기(corridor)·붓(brush)·길(path)·층 칠하기(paint)·풀나무(foliage). grass·trees는 지금 심긴 칠한 풀 포기·나무 수

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `capped` | boolean | 너무 많아 줄임 |
| `cell` | number | 칸 크기(m) |
| `edits` | object[] | 지형 편집 |
| `grass` | integer | 풀 포기 |
| `grid` | number[] | 격자 칸 수 |
| `origin` | number[] | 격자 첫 점 |
| `trees` | integer | 나무 |

### `terrain.foliage` — 풀·나무 칠하기

MCP 도구 `terrain_foliage`

풀이나 나무를 밀도로 칠한다. 획이 지난 곳에 100m²마다 density 그루쯤 심고 (같은 곳을 다시 칠하면 새 밀도로 바뀐다), erase는 그 자리를 비운다. 도로와 건물 자리는 비운다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `density` | number |  | 밀도 (100m²마다 그루 수), 0~100, 기본 40 |
| `erase` | boolean |  | 지우개 (획 안의 풀·나무를 뺀다), 기본 false |
| `kind` | `"grass"` \\| `"tree"` |  | 풀 / 나무, 기본 "grass" |
| `pts` | number[][] | 예 | 점 [x, z] |
| `radius` | number |  | 반경(m), 0.5~200, 기본 10 |

### `terrain.height` — 땅 높이

MCP 도구 `terrain_height` · 읽기만

한 점의 땅 높이(m). 붓·길·평지와 도로 깎기를 모두 지난 높이

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `x` | number | 예 |  |
| `z` | number | 예 |  |

| 결과 | 형식 | 설명 |
|---|---|---|
| `inside` | boolean | 지형 안 |
| `y` | number | 땅 높이(m) |

### `terrain.import` — 높이 지도 가져오기

MCP 도구 `terrain_import`

높이 지도(PNG 8·16비트, EXR, RAW 8·16·32비트, JPEG·TGA·HDR)를 지형 높이 격자로 가져온다. 그림의 오른쪽이 +x, 아래쪽이 +z다. 도로는 그대로 두고 다시 깎는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `clear_edits` | boolean |  | 붓·길 편집도 지운다, 기본 false |
| `fit` | `"grid"` \\| `"image"` |  | 크기 (grid: 지금 땅 넓이에 맞춘다, image: 화소 하나를 5m 칸 하나로), 기본 "grid" |
| `max_height` | number |  | 흰색의 높이(m), -400~400, 기본 100 |
| `min_height` | number |  | 검정의 높이(m), -400~400, 기본 0 |
| `path` | string | 예 | 파일 (PNG·EXR·RAW·JPEG·TGA·HDR) |
| `raw_bits` | `8` \\| `16` \\| `32` |  | RAW 비트 (16은 부호 없는 리틀엔디언, 32는 float), 기본 16 |
| `raw_height` | integer |  | RAW 세로, 0~16384, 기본 0 |
| `raw_width` | integer |  | RAW 가로 (0이면 정사각형), 0~16384, 기본 0 |
| `values` | `"auto"` \\| `"normalized"` \\| `"metres"` |  | 값 (auto: EXR·HDR·32비트 RAW는 미터, 나머지는 0..1), 기본 "auto" |

### `terrain.paint` — 땅 층 칠하기

MCP 도구 `terrain_paint`

흙(dirt)·풀(grass)·바위(rock) 층을 붓으로 칠한다. 획 가운데일수록 세게 덮고, clear는 칠한 층을 걷어 높이에 따른 바탕색으로 돌린다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `layer` | `"dirt"` \\| `"grass"` \\| `"rock"` \\| `"clear"` |  | 층 (흙·풀·바위·지우기), 기본 "grass" |
| `pts` | number[][] | 예 | 점 [x, z] |
| `radius` | number |  | 반경(m), 0.5~200, 기본 10 |
| `strength` | number |  | 세기 (0..1), 0~1, 기본 0.6 |

### `terrain.path` — 길 따라 깎고 메우기

MCP 도구 `terrain_path`

점을 잇는 길을 따라 땅을 평평하게 깎고 메운다. 길 높이는 시작에서 끝까지 곧게 바뀌고, 길 밖은 cut·fill 비탈로 원래 땅에 이어진다. 도로는 만들지 않는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `cut` | number |  | 깎는 비탈 (가로/세로), 0~50, 기본 2 |
| `fill` | number |  | 메우는 비탈 (가로/세로), 0~50, 기본 2 |
| `pts` | number[][] | 예 | 점 [x, z] |
| `shoulder` | number |  | 길섶(m), 0~100, 기본 1 |
| `width` | number |  | 길 폭(m), 0.5~200, 기본 8 |
| `y0` | number |  | 시작 높이(m, 없으면 그 자리 땅), -400~400 |
| `y1` | number |  | 끝 높이(m, 없으면 그 자리 땅), -400~400 |

## texlib

### `texlib.catalog` — 재질 라이브러리 목록

MCP 도구 `texlib_catalog` · 기록 안 남김

재질 목록 (찾기·분류·쪽). 처음 부르면 목록을 받기 시작하고 state가 loading이다. 항목마다 id, 이름, 분류, 태그, 출처 페이지, 받아 둔 미리보기 경로(preview), 원본을 받았는지(cached), 앞으로 받을 바이트 수(bytes, 크기를 모르면 없음), 만든 재질 id(material). sizes_pending이 참이면 크기 표를 받는 중이라 조금 뒤 다시 부르면 bytes가 생긴다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `category` | string |  | 분류 (앞부분이 같으면 포함) |
| `limit` | integer |  | 최대 수 (기본 60), 1~500 |
| `offset` | integer |  | 건너뛸 수, 0~ |
| `query` | string |  | 찾기 (이름·태그·분류) |

### `texlib.configure` — 재질 라이브러리 주소

MCP 도구 `texlib_configure` · 기록 안 남김

재질 라이브러리 주소를 바꾼다 (https:// 또는 file://, 끝은 /). 바꾸면 목록을 다시 받는다. 기본은 kusbeoms/prism-material-library

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `base_url` | string | 예 | 데이터셋 주소 (resolve/main/까지) |

### `texlib.fetch` — 재질 받기

MCP 도구 `texlib_fetch` · 기록 안 남김

재질 원본(바탕색·법선·ARM 그림)을 받아 캐시에 두고 재질(.pmat)을 만든다. 이미 받았으면 바로 재질 id를 준다(state ready). 아니면 state downloading: 다 받으면 재질이 생기고 알림이 뜬다 (texlib.status의 recent나 texlib.catalog의 material로 확인)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | string | 예 | 재질 id |

### `texlib.preview` — 재질 미리보기 받기

MCP 도구 `texlib_preview` · 기록 안 남김

재질 미리보기 그림을 받는다 (데이터셋의 previews/<id>.jpg, 없으면 바탕색 그림). 이미 받은 것의 경로를 ready에 준다. data가 참이면 경로 대신 화면에 바로 쓰는 그림 데이터 주소를 준다. 받지 못한 것은 failed에 넣고, 나머지는 조금 뒤 같은 id로 다시 부른다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `data` | boolean |  | 그림 데이터 주소로 받기, 기본 false |
| `ids` | string[] | 예 | 재질 id들 |

### `texlib.status` — 재질 라이브러리 상태

MCP 도구 `texlib_status` · 읽기만

온라인 재질 라이브러리 상태: 주소, 캐시 폴더, 목록 상태, 받는 중인 재질, 최근에 받은 재질과 만든 재질 id

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `available` | boolean | 받을 수 있음 |
| `base_url` | string | 주소 |
| `cache_dir` | string | 캐시 폴더 |
| `count` | integer | 재질 수 |
| `error` | string | 오류 |
| `fetching` | string[] | 받는 중 |
| `pending` | integer | 기다리는 파일 |
| `previews_in_dataset` | boolean | 미리보기 있음 |
| `recent` | object[] | 최근에 받은 것 |
| `skipped` | integer | 건너뛴 줄 |
| `state` | string | 목록 상태 |

## time

### `time.get` — 시간대 읽기

MCP 도구 `time_get` · 읽기만

시간대를 읽는다: 설정(날짜·시각·위치·흐름)과 지금 장면 시각, 해와 달·행성의 자리(고도·방위, 도), 달 위상, 밤인지

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `auto_street_lights` | boolean | 가로등 저절로 |
| `clock` | boolean | 시간대가 해 자리를 정하는가 |
| `date` | string | 설정한 날짜 YYYY-MM-DD |
| `hour` | number | 설정한 시각 (0..24) |
| `latitude` | number | 위도 |
| `longitude` | number | 경도 |
| `moon` | object | 달 |
| `night` | boolean | 해가 지평선 6도 아래 |
| `north_azimuth` | number | 북쪽 방위각(도) |
| `now` | object | 지금 장면 시각 (흐르는 중이면 설정과 다르다) |
| `planets` | object[] | 맨눈 행성 (수성·금성·화성·목성·토성·천왕성) |
| `running` | boolean | 시간이 흐르는가 |
| `sun` | object | 해 |
| `time_scale` | number | 실제 1초에 흐르는 장면 초 |
| `utc_offset` | number | 시간대(UTC와 차이) |

### `time.set` — 시간대 바꾸기

MCP 도구 `time_set`

시간대를 바꾼다 (준 칸만): 날짜·시각·위도·경도·시차로 해와 달 자리를 정하고(clock), 시간을 흐르게 한다(running, time_scale). 시각이나 날짜를 주면 흐르던 장면 시각도 거기서 다시 시작한다. 결과는 time.get과 같다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `auto_street_lights` | boolean |  | 해가 지면 가로등 켜기 |
| `clock` | boolean |  | 시간대가 해 자리를 정하기 (끄면 그리기 설정의 해 높이·방위) |
| `date` | string |  | 날짜 (YYYY-MM-DD) |
| `hour` | number |  | 시각 (0~24, 소수는 분), 0~24 |
| `latitude` | number |  | 위도(도, 북 +), -90~90 |
| `longitude` | number |  | 경도(도, 동 +), -180~180 |
| `north_azimuth` | number |  | 북쪽 방향 (엔진 방위, 도), -360~360 |
| `running` | boolean |  | 시간 흐르기 |
| `time_scale` | number |  | 실제 1초에 흐르는 장면 초 (60이면 1분), 0~86400 |
| `utc_offset` | number |  | UTC와의 시차(시간), -14~14 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `auto_street_lights` | boolean | 가로등 저절로 |
| `clock` | boolean | 시간대가 해 자리를 정하는가 |
| `date` | string | 설정한 날짜 YYYY-MM-DD |
| `hour` | number | 설정한 시각 (0..24) |
| `latitude` | number | 위도 |
| `longitude` | number | 경도 |
| `moon` | object | 달 |
| `night` | boolean | 해가 지평선 6도 아래 |
| `north_azimuth` | number | 북쪽 방위각(도) |
| `now` | object | 지금 장면 시각 (흐르는 중이면 설정과 다르다) |
| `planets` | object[] | 맨눈 행성 (수성·금성·화성·목성·토성·천왕성) |
| `running` | boolean | 시간이 흐르는가 |
| `sun` | object | 해 |
| `time_scale` | number | 실제 1초에 흐르는 장면 초 |
| `utc_offset` | number | 시간대(UTC와 차이) |

## transform

### `transform.drop` — 바닥에 떨어뜨리기

MCP 도구 `transform_drop`

고른 것을 바로 아래 바닥·지형·다른 물체 위까지 떨어뜨린다 (모양의 바닥이 닿게)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |

### `transform.mirror` — 거울 복사

MCP 도구 `transform_mirror`

고른 노드를 축 기준으로 거울처럼 뒤집는다. copy면 뒤집은 복사본을 만든다 (기본). 메시는 뒤집힌 모양으로 새 에셋이 된다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `axis` | `"x"` \\| `"y"` \\| `"z"` |  | 뒤집는 축, 기본 "x" |
| `copy` | boolean |  | 복사본을 만듦, 기본 true |
| `ids` | integer[] |  |  |
| `pivot` | `"selection"` \\| `"each"` \\| `"origin"` \\| `"value"` |  | 거울 면 자리 (고른 것 가운데·각자·원점·값), 기본 "selection" |
| `value` | number |  | 거울 면 자리 (pivot이 value일 때, 월드), 기본 0, 단위 length |

### `transform.pivot` — 피벗 옮기기

MCP 도구 `transform_pivot`

피벗(노드 원점)을 옮긴다. 모양과 자식은 제자리에 있다. mode: center(가운데), bottom(바닥 가운데), corner(상자 모서리, corner 0~7), cursor(3D 커서), point(월드 점, 꼭짓점 붙이기에 씀)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `corner` | integer |  | 모서리 번호(x·y·z 비트), 0~7, 기본 0 |
| `ids` | integer[] |  |  |
| `mode` | `"center"` \\| `"bottom"` \\| `"corner"` \\| `"cursor"` \\| `"point"` | 예 | 어디로 |
| `point` | number[] |  | 월드 점, 3개 |

### `transform.reset` — 변형 기본값으로

MCP 도구 `transform_reset`

위치·회전·크기를 기본값(0, 0, 1)으로 되돌린다. parts로 하나씩 고른다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |
| `parts` | `"position"` \\| `"rotation"` \\| `"scale"`[] |  | 되돌릴 것, 기본 ["position","rotation","scale"] |

### `transform.set` — 변형 바꾸기

MCP 도구 `transform_set`

노드마다 위치·회전(도)·크기를 준다 (준 칸만 바뀜). 기즈모 끌기와 G/R/S가 쓴다. 한 번 부른 것이 기록 하나

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `items` | object[] | 예 |  |
| `label` | string |  |  |

## ui

### `context.commands` — 오른쪽 클릭 메뉴

MCP 도구 `context_commands` · 읽기만

오른쪽 클릭 메뉴: 그 자리(고른 노드, 고른 도시 또는 빈 곳)에서 쓸 수 있는 명령. 고른 노드에 맞지 않는 명령(광원이 아닌데 광원 단위 등)은 뺀다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |

| 결과 | 형식 | 설명 |
|---|---|---|
| `commands` | object[] | 명령 |
| `on` | string | 누른 곳 |

### `keymap.list` — 단축키 보기

MCP 도구 `keymap_list` · 읽기만

모든 단축키(명령 → 키). 맥에서는 Ctrl이 Cmd

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `bindings` | object[] | 단축키 |

### `keymap.reset` — 단축키 기본값

MCP 도구 `keymap_reset` · 기록 안 남김

단축키를 기본값으로 되돌린다. command가 없으면 모두

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `command` | string |  |  |

### `keymap.set` — 단축키 바꾸기

MCP 도구 `keymap_set` · 기록 안 남김

명령에 키를 지정한다(빈 배열이면 키를 뺀다). 다른 명령과 겹치면 conflicts에 알린다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `command` | string | 예 |  |
| `keys` | string[] | 예 |  |

### `log.add` — 알림 남기기

MCP 도구 `log_add` · 기록 안 남김

알림을 남긴다 (플러그인·스크립트용). node를 주면 누를 때 그 오브젝트로 간다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `level` | `"info"` \\| `"warn"` \\| `"error"` | 예 |  |
| `message` | string | 예 |  |
| `node` | integer |  | 1~ |
| `source` | string |  |  |

### `log.clear` — 알림 비우기

MCP 도구 `log_clear` · 기록 안 남김

알림 목록을 비운다

인자 없음.

### `log.list` — 알림 목록

MCP 도구 `log_list` · 읽기만

경고·오류·알림 목록 (최근 것이 뒤). node가 있으면 원인 오브젝트

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `level` | `"info"` \\| `"warn"` \\| `"error"` |  |  |
| `limit` | integer |  | 1~500, 기본 100 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `entries` | object[] | 알림 |

### `palette.search` — 명령 찾기

MCP 도구 `palette_search` · 읽기만

명령을 이름으로 찾는다 (명령 팔레트, Ctrl+K). 제목·명령 이름·설명에서 찾는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `limit` | integer |  | 1~200, 기본 30 |
| `query` | string |  |  |

| 결과 | 형식 | 설명 |
|---|---|---|
| `commands` | object[] | 명령 |

### `status.get` — 상태 보기

MCP 도구 `status_get` · 읽기만

상태 막대 값: 선택 수, 노드·폴리곤 수, 셀, 프레임 시간, 저장 상태, 경고·오류 수, MCP

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `cell` | number[] | 셀 |
| `dirty` | boolean | 저장 안 한 것 있음 |
| `draws` | integer | 그리기 호출 |
| `errors` | integer | 오류 |
| `fps` | number | 초당 프레임 |
| `frame_ms` | number | 프레임 시간(ms) |
| `history` | object | 기록 수 |
| `mcp` | object | MCP |
| `nodes` | integer | 노드 수 |
| `precision_mm` | number | 위치 정밀도(mm) |
| `precision_warn` | boolean | 정밀도 경고 |
| `saved` | string | 저장 상태 |
| `scene` | string | 씬 |
| `selection` | integer | 고른 수 |
| `shader_errors` | boolean | 셰이더 오류 있음 |
| `triangles` | integer | 삼각형 |
| `warnings` | integer | 경고 |

### `ui.file.compiled` — TS를 바꾼 JS 넣기

MCP 도구 `ui_file_compiled` · 사람만 (MCP 불가) · 기록 안 남김

TS를 바꾼 JS를 넣는다 (짝 .ts가 있는 .js만, 기록 안 함)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `name` | string | 예 | 이름 |
| `path` | string | 예 | 파일 |
| `text` | string | 예 | 글 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `changed` | boolean | 바뀜 |
| `name` | string | 화면 |
| `path` | string | 파일 |
| `size` | integer | 크기(바이트) |

### `ui.file.get` — 2D 화면 파일 읽기

MCP 도구 `ui_file_get` · 읽기만

2D 화면 파일의 글을 읽는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `name` | string | 예 | 이름 |
| `path` | string | 예 | 파일 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `name` | string | 화면 |
| `path` | string | 파일 |
| `text` | string | 글 |

### `ui.file.list` — 2D 화면 파일 목록

MCP 도구 `ui_file_list` · 읽기만

2D 화면의 파일 목록 (경로, 크기)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `name` | string | 예 | 이름 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `entry` | string | 진입 파일 |
| `files` | object[] | 파일 |
| `name` | string | 화면 |

### `ui.file.set` — 2D 화면 파일 쓰기

MCP 도구 `ui_file_set`

2D 화면 파일을 쓴다 (없으면 만든다). html·css·ts·js·json·svg·txt·md, 512KB까지. 에디터는 .ts를 고치면 같은 이름 .js로 바꿔 넣는다. 앱은 보이는 화면을 다시 읽는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `name` | string | 예 | 이름 |
| `path` | string | 예 | 파일 |
| `text` | string | 예 | 글 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `changed` | boolean | 바뀜 |
| `name` | string | 화면 |
| `path` | string | 파일 |
| `size` | integer | 크기(바이트) |

### `ui.get` — 2D 화면 표 읽기

MCP 도구 `ui_get` · 읽기만

2D 화면 표 전체와 파일 글 (되돌리기용 날것)

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `screens` | object[] | 화면 |

### `ui.preview.capture` — 2D 화면 미리보기 그림 뜨기

MCP 도구 `ui_preview_capture` · 기록 안 남김

2D 화면 미리보기 그림을 요청한다. 에디터가 그리면 ui.preview.get으로 PNG를 받는다 (AI가 화면을 본다)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `height` | integer |  | 높이, 64~2160, 기본 720 |
| `name` | string | 예 | 이름 |
| `width` | integer |  | 너비, 64~3840, 기본 1280 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `id` | integer | 요청 |
| `name` | string | 화면 |
| `note` | string | 안내 |

### `ui.preview.get` — 2D 화면 미리보기 그림 받기

MCP 도구 `ui_preview_get` · 읽기만

2D 화면 미리보기 그림 (PNG). ready가 거짓이면 조금 뒤 다시 부른다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `name` | string | 예 | 이름 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `data` | string | PNG (base64) |
| `height` | integer | 높이 |
| `id` | integer | 요청 |
| `mimeType` | string | 그림 형식 |
| `name` | string | 화면 |
| `note` | string | 안내 |
| `ready` | boolean | 그림 있음 |
| `width` | integer | 너비 |

### `ui.preview.pending` — 미리보기 그림 요청

MCP 도구 `ui_preview_pending` · 읽기만 · 사람만 (MCP 불가)

에디터가 그릴 미리보기 요청

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `requests` | object[] | 요청 |

### `ui.preview.put` — 미리보기 그림 넣기

MCP 도구 `ui_preview_put` · 사람만 (MCP 불가) · 기록 안 남김

에디터가 그린 미리보기 그림을 넣는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `data` | string | 예 | PNG (base64) |
| `id` | integer | 예 | 요청, 1~ |

### `ui.put` — 2D 화면 표 쓰기

MCP 도구 `ui_put` · 기록 안 남김

2D 화면 표를 파일 글까지 통째로 쓴다 (되돌리기용 날것, 기록 안 함)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `screens` | object[] | 예 | 화면 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `screens` | object[] | 화면 |

### `ui.root.get` — 2D 화면 폴더 읽기

MCP 도구 `ui_root_get` · 읽기만

2D 화면 폴더

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `path` | string | 폴더 |

### `ui.root.set` — 2D 화면 폴더

MCP 도구 `ui_root_set` · 사람만 (MCP 불가) · 기록 안 남김

2D 화면 폴더를 정한다. load(기본)면 폴더의 screens.json과 파일을 읽고(없으면 빈 표), 아니면 지금 화면을 폴더에 쓴다. 빈 글이면 메모리에만 둔다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `load` | boolean |  | 폴더에서 읽기, 기본 true |
| `path` | string | 예 | 폴더 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `loaded` | boolean | 읽음 |
| `path` | string | 폴더 |
| `screens` | integer | 화면 수 |

### `ui.screen.add` — 2D 화면 만들기

MCP 도구 `ui_screen_add`

2D 화면을 만든다. template(기본 참)이면 진입 HTML·style.css·app.ts(와 바꾼 app.js)를 만든다. kind가 touch면 터치 스틱·단추 화면이다. 진입 파일은 화면 폴더 안 상대 경로(기본 index.html). 앱은 보이는 화면을 웹뷰에 띄운다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `entry` | string |  | 진입 파일, 기본 "index.html" |
| `kind` | `"basic"` \\| `"touch"` |  | 처음 파일의 종류, 기본 "basic" |
| `name` | string | 예 | 이름 |
| `template` | boolean |  | 처음 파일 만들기, 기본 true |
| `visible` | boolean |  | 바로 보이기, 기본 true |

| 결과 | 형식 | 설명 |
|---|---|---|
| `screens` | object[] | 화면 |

### `ui.screen.list` — 2D 화면 목록

MCP 도구 `ui_screen_list` · 읽기만

게임의 2D 화면(HTML·CSS·TS 페이지) 목록: 이름, 진입 파일, 보이는지

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `screens` | object[] | 화면 |

### `ui.screen.remove` — 2D 화면 빼기

MCP 도구 `ui_screen_remove`

2D 화면을 목록에서 뺀다 (폴더의 파일은 지우지 않는다)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `name` | string | 예 | 이름 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `screens` | object[] | 화면 |

### `ui.screen.show` — 2D 화면 보이기·숨기기

MCP 도구 `ui_screen_show`

2D 화면을 보이거나 숨긴다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `name` | string | 예 | 이름 |
| `visible` | boolean |  | 보이기, 기본 true |

| 결과 | 형식 | 설명 |
|---|---|---|
| `screens` | object[] | 화면 |

### `ui.state.get` — 게임 상태 값 읽기

MCP 도구 `ui_state_get` · 읽기만

게임 상태 값을 읽는다 (key가 없으면 전부)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `key` | string |  | 키 (비우면 전부) |

| 결과 | 형식 | 설명 |
|---|---|---|
| `key` | string | 키 |
| `value` | any | 값 |
| `values` | object | 값 전부 |

### `ui.state.set` — 게임 상태 값 넣기

MCP 도구 `ui_state_set` · 기록 안 남김

게임 상태 값을 넣는다. 2D 화면은 prism.on('state')로 바뀐 값을 프레임마다 한 번 묶어 받는다 (되돌리기 기록 없음)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `key` | string | 예 | 키 |
| `value` | any |  | 값 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `key` | string | 키 |
| `value` | any | 값 |

## view

### `measure.distance` — 거리 재기

MCP 도구 `measure_distance` · 읽기만

두 자리 사이 거리를 잰다 (3D 뷰 거리 재기 M과 같다). 끝마다 월드 점(from·to) 또는 노드(from_id·to_id)를 준다. 노드는 at이 origin이면 피벗, center면 상자 가운데, bottom이면 바닥 가운데. 거리와 축마다 차이(m)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `at` | `"origin"` \\| `"center"` \\| `"bottom"` |  | 노드의 어느 자리, 기본 "origin" |
| `from` | number[] |  | 시작 점 (월드), 3개 |
| `from_id` | integer |  | 시작 노드, 1~ |
| `to` | number[] |  | 끝 점 (월드), 3개 |
| `to_id` | integer |  | 끝 노드, 1~ |

| 결과 | 형식 | 설명 |
|---|---|---|
| `delta` | number[] | 축마다 차이(m) |
| `distance` | number | 거리(m) |
| `from` | number[] | 시작점 |
| `horizontal` | number | 수평 거리(m) |
| `to` | number[] | 끝점 |

### `perf.frames` — 프레임 시간

MCP 도구 `perf_frames` · 읽기만

최근 프레임 시간(ms)과 예산: 평균·최대·95%·예산을 넘은 프레임 수. count는 최근 몇 개(기본 모두)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `count` | integer |  | 최근 몇 개, 1~240 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `avg_ms` | number | 평균(ms) |
| `budget_ms` | number | 예산(ms) |
| `fps` | number | 초당 프레임 |
| `frames` | number[] | 프레임 시간(ms) |
| `max_ms` | number | 최대(ms) |
| `over` | integer | 예산 넘은 프레임 |
| `p95_ms` | number | 느린 5% 기준(ms) |

### `perf.gpu` — GPU 패스 시간

MCP 도구 `perf_gpu` · 읽기만

패스 이름마다 GPU 시간(ms, 부드럽게 한 값). 장치가 못 재면 supported가 거짓

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `passes` | object[] | 패스 |
| `supported` | boolean | 잴 수 있음 |
| `total_ms` | number | 모두(ms) |

### `perf.memory` — 메모리와 예산

MCP 도구 `perf_memory` · 읽기만

메모리와 예산: GPU에 올린 재질 그림·노드 메시·도시 칸·합친 메시(바이트, MB), 장치에 잡힌 모두(device: 화면 그림·그림자 지도까지), 메시 에셋(CPU), 셀마다 삼각형·메모리·예산 넘음 (메모리 큰 순, sort=triangles면 삼각형 순). GPU 값은 지난 프레임 것 (머리 없는 실행은 0)

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `limit` | integer |  | 셀 몇 개까지, 1~10000, 기본 20 |
| `sort` | `"bytes"` \\| `"triangles"` |  | 셀 순서, 기본 "bytes" |

| 결과 | 형식 | 설명 |
|---|---|---|
| `budgets` | object | 예산 |
| `cells` | object[] | 셀 |
| `cells_mb` | number | 셀 메모리(MB) |
| `cells_over` | integer | 예산 넘은 셀 |
| `cells_total` | integer | 모든 셀 |
| `gpu` | object | GPU 메모리 |
| `mesh_assets` | object | 메시 에셋(CPU) |
| `over` | object | 예산 넘음 |

### `perf.plugins` — 플러그인별 시간

MCP 도구 `perf_plugins` · 읽기만

플러그인마다 시간: 명령 CPU 시간(ms·호출 수), 메시지 받기 CPU 시간(ms·메시지 수), GPU 패스 시간(ms). reset이면 CPU 누적을 0으로

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `reset` | boolean |  | 누적을 0으로 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `gpu_supported` | boolean | GPU 시간을 잴 수 있음 |
| `plugins` | object[] | 플러그인 |

### `perf.rate` — 초당 프레임

MCP 도구 `perf_rate` · 읽기만

지난 0.5초의 초당 프레임(엔진이 끝까지 그린 것만)과 프레임·CPU·GPU 시간. uncapped가 거짓이면 화면 주사율에 묶인 값이라 최대가 아니다. fps가 0이면 아직 재는 중

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `can_uncap` | boolean | 제한을 풀 수 있음 |
| `cpu_ms` | number | CPU(ms) |
| `fps` | number | 초당 프레임 |
| `frame_ms` | number | 프레임 시간(ms) |
| `gpu_ms` | number | GPU(ms) |
| `gpu_supported` | boolean | GPU 시간을 잴 수 있음 |
| `uncapped` | boolean | 제한을 풀었음 |

### `perf.slow` — 느린 명령

MCP 도구 `perf_slow` · 읽기만

화면을 오래(500 ms 이상) 막은 명령: 이름, 걸린 시간(ms), 몇 초 전. 최근 64개까지, 새것부터

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `commands` | object[] | 느린 명령(새것부터) |
| `threshold_ms` | number | 느리다고 보는 시간(ms) |

### `perf.stats` — 화면 통계

MCP 도구 `perf_stats` · 읽기만

화면 통계: 프레임 시간, 그리기 호출, 정점·삼각형, 노드(보이는 것·모두), 컬링, 셀 스트리밍(올라온·기다리는 셀, 올린 도시 칸 수와 시간), 3D 뷰 크기

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `culling` | object | 컬링 |
| `draw_calls` | integer | 그리기 호출 |
| `fps` | number | 초당 프레임 |
| `frame_ms` | number | 프레임 시간(ms) |
| `nodes` | integer | 모든 노드 |
| `scene` | string | 씬 |
| `streaming` | object | 셀 스트리밍 |
| `triangles` | integer | 삼각형 |
| `vertices` | integer | 정점 |
| `view` | number[] | 3D 뷰 크기(픽셀) |
| `visible_nodes` | integer | 보이는 노드 |

### `perf.uncap` — 프레임 제한 풀기

MCP 도구 `perf_uncap` · 기록 안 남김

최대 FPS 재기: 켜면 화면 주사율을 기다리지 않고 쉬지 않고 그린다. 게임 빠르기는 그대로다. 전기와 열이 늘어 이번 실행에만 켜지고 저장하지 않는다. 잰 값은 perf.rate. 제한을 풀 수 없는 실행(창 없는 MCP, prism_viewer 창)에서는 켜지지 않고 까닭을 알린다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `on` | boolean | 예 | 제한 풀기 |

## viewer

### `viewer.camera.get` — viewer.camera.get

MCP 도구 `viewer_camera_get` · 읽기만

뷰어 카메라 상태(방위각, 올려본 각, 거리, 바라보는 점, 화각)

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `distance` | number | 거리(m) |
| `fov` | number | 화각(도) |
| `pitch` | number | 올려본 각(도) |
| `target` | number[] | 바라보는 점(m) |
| `yaw` | number | 방위각(도) |

### `viewer.camera.reset` — viewer.camera.reset

MCP 도구 `viewer_camera_reset`

뷰어 카메라를 처음 자리로

인자 없음.

### `viewer.camera.set` — viewer.camera.set

MCP 도구 `viewer_camera_set`

뷰어 카메라를 바꾼다. 준 값만 바뀐다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `distance` | number |  | 거리(m), 0.5~3000 |
| `eye` | number[] |  | 눈 자리(m, 도시 기준). 주면 눈에서 target을 보도록 방위·각·거리를 잰다, 3개 |
| `fov` | number |  | 화각(도), 10~120 |
| `pitch` | number |  | 올려본 각(도), -89~89 |
| `target` | number[] |  | 바라보는 점(m, 도시 기준), 3개 |
| `yaw` | number |  | 방위각(도) |

### `viewer.stats` — viewer.stats

MCP 도구 `viewer_stats` · 읽기만

뷰어 상태(백엔드, 장치, 하드웨어 광선 지원, 크기, 그린 프레임 수, 도시 삼각형·건물·소품·나무 수, 3D 뷰 글꼴과 글꼴에 없는 글자)

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `adapter` | string | 그래픽 장치 |
| `backend` | string | 그래픽 방식 |
| `buildings` | integer | 건물 |
| `frames` | integer | 그린 프레임 |
| `hardware_rays` | boolean | 장치가 받으면 참. 거짓이면 레이트레이싱을 소프트웨어로 계산한다 |
| `height` | integer | 세로(픽셀) |
| `missing_glyphs` | string | 쓰려고 했지만 글꼴에 없어 ?로 보인 글자들 |
| `props` | integer | 소품 |
| `trees` | integer | 나무 |
| `triangles` | integer | 도시 삼각형 |
| `ui_font` | string | 비어 있으면 영문만 있는 기본 글꼴 |
| `width` | integer | 가로(픽셀) |

## water

### `water.height` — 수면 높이

MCP 도구 `water_height` · 읽기만

점 (x, z)(에디터 좌표, m)의 수면 높이. 3D 뷰가 그리는 수면과 같은 파도 식(바람·시각)을 CPU에서 푼다. time을 주지 않으면 지금 장면 시각. 물이 덮지 않으면 found가 거짓

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `time` | number |  | 장면 시각 (초, 없으면 지금), 0~ |
| `x` | number | 예 | x (m) |
| `z` | number | 예 | z (m) |

| 결과 | 형식 | 설명 |
|---|---|---|
| `found` | boolean | 찾음 |
| `height` | number | 수면 높이 (m) |
| `id` | integer | 덮는 물 노드 |
| `level` | number | 파도 없는 수면 높이 (m) |
| `time` | number | 시각(초) |

### `water.info` — 물 정보

MCP 도구 `water_info` · 읽기만

씬의 물 목록: id, 이름, 종류(ocean 바다, lake 호수, river 강, waterfall 폭포), 수면 높이(파도 없는 높이), 크기 [폭, 길이](바다는 없음), 곡선을 따라 흐르는지, 바람이 정한 유의 파고(m)와 지금 바람. 바다는 씬에 하나만 그린다 (여럿이면 첫째)

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `bodies` | object[] | 물 판 |
| `count` | integer | 개수 |
| `drawn` | object | 지난 프레임에 3D 뷰가 그린 값 |
| `ocean` | boolean | 바다가 있다 |
| `wind` | object | 바람 |

### `water.preset` — 물 미리 설정

MCP 도구 `water_preset`

노드(ids, 없으면 고른 것)의 물을 미리 설정 값으로 바꾼다. 물이 없으면 붙인다. ocean 맑은 바다(끝없는 수면), lake 녹색 호수, river 흙탕 강(흐름 1.5 m/s), waterfall 폭포(흰 물살, 흐름 6 m/s). 켜짐 여부는 그대로 둔다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `ids` | integer[] |  |  |
| `name` | `"ocean"` \\| `"lake"` \\| `"river"` \\| `"waterfall"` | 예 | 미리 설정 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `ids` | integer[] | 번호 목록 |

### `water.presets` — 물 미리 설정 목록

MCP 도구 `water_presets` · 읽기만

물 미리 설정 목록과 각 값 (water 컴포넌트 값 모양)

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `presets` | object[] | 미리 설정 |

### `water.river` — 곡선 강

MCP 도구 `water_river`

곡선을 따라 흐르는 강. points(월드 좌표 [x, y, z], 둘 이상, 물은 첫 점에서 끝 점으로 흐른다)로 새 강 노드를 만들고 고른다. id를 주면 그 물 노드를 곡선 강으로 바꾼다: points가 없으면 지금 판의 폭·길이·흐름 쪽을 그대로 옮긴다. 점은 curve.point로, 폭은 scene.set water width로 고친다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `id` | integer |  | 바꿀 물 노드 id, 1~ |
| `name` | string |  | 이름 (새 강) |
| `points` | number[][] |  | 점 (월드 좌표), 단위 length |
| `width` | number |  | 폭 (m), 0.2~2000, 단위 length |

| 결과 | 형식 | 설명 |
|---|---|---|
| `id` | integer | 번호 |
| `length` | number | 가운데 선 길이 (m) |
| `points` | integer | 점 수 |
| `width` | number | 가로 |

### `water.splash` — 물결 일으키기

MCP 도구 `water_splash` · 기록 안 남김

점 (x, z)(에디터 좌표, m)의 수면을 눌렀다 놓아 물결 고리와 물에 빠지는 소리를 일으킨다 (돌·물고기·총알이 물에 떨어진 자리). 노드가 지나며 저절로 물결을 남기려면 wake 컴포넌트를 붙인다. 씬에 남지 않는다. 물이 없으면 실패한다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `height` | number |  | 누르는 깊이 (m), 0.01~2, 기본 0.4, 단위 length |
| `radius` | number |  | 반지름 (m), 0.05~20, 기본 0.6, 단위 length |
| `x` | number | 예 | x (m) |
| `z` | number | 예 | z (m) |

| 결과 | 형식 | 설명 |
|---|---|---|
| `id` | integer | 그 자리의 물 노드 |
| `position` | number[] | 물결이 인 자리 |

## weather

### `weather.get` — 날씨 읽기

MCP 도구 `weather_get` · 읽기만

날씨를 읽는다: 설정한 값(state), 지금 값(current: 바뀌는 중이면 섞는 중, 쌓인 젖음·웅덩이·눈), 카메라 자리의 값(at_view: 날씨 구역을 섞은 값), 바뀌는 진행, 날씨 구역 목록

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `accumulation` | object | 쌓이고 마르는 빠르기 |
| `at_view` | object | 카메라 자리의 값 |
| `changing` | boolean | 날씨가 바뀌는 중 |
| `current` | object | 지금 값 |
| `enabled` | boolean | 날씨가 그리기에 들어가는가 |
| `falling` | `"none"` \\| `"rain"` \\| `"sleet"` \\| `"snow"` | 카메라 자리에 지금 내리는 것 (기온이 정한다): 없음, 비, 진눈깨비, 눈 |
| `preset` | string | 고른 미리 설정 (값을 손으로 고치면 custom) |
| `progress` | number | 진행 |
| `seconds_left` | number | 남은 시간(초) |
| `seed` | number | 씨앗 |
| `state` | object | 목표 날씨 |
| `zones` | object[] | 날씨 구역 |

### `weather.preset` — 날씨 미리 설정

MCP 도구 `weather_preset`

미리 설정으로 날씨를 바꾼다: clear 맑음, partly_cloudy 구름 조금, overcast 흐림, fog 안개, drizzle 이슬비, rain 비, shower 소나기, thunderstorm 뇌우, snow 눈, blizzard 눈보라, sandstorm 모래바람. seconds에 걸쳐 바뀐다 (0이면 바로). 바람 방향은 그대로 둔다 (keep_wind가 거짓이면 미리 설정의 방향). 날씨를 켠다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `keep_wind` | boolean |  | 바람 방향 그대로, 기본 true |
| `name` | `"clear"` \\| `"partly_cloudy"` \\| `"overcast"` \\| `"fog"` \\| `"drizzle"` \\| `"rain"` \\| `"shower"` \\| `"thunderstorm"` \\| `"snow"` \\| `"blizzard"` \\| `"sandstorm"` | 예 | 날씨 |
| `seconds` | number |  | 바뀌는 데 걸리는 시간(초), 0~3600, 기본 10 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `accumulation` | object | 쌓이고 마르는 빠르기 |
| `at_view` | object | 카메라 자리의 값 |
| `changing` | boolean | 날씨가 바뀌는 중 |
| `current` | object | 지금 값 |
| `enabled` | boolean | 날씨가 그리기에 들어가는가 |
| `falling` | `"none"` \\| `"rain"` \\| `"sleet"` \\| `"snow"` | 카메라 자리에 지금 내리는 것 (기온이 정한다): 없음, 비, 진눈깨비, 눈 |
| `preset` | string | 고른 미리 설정 (값을 손으로 고치면 custom) |
| `progress` | number | 진행 |
| `seconds_left` | number | 남은 시간(초) |
| `seed` | number | 씨앗 |
| `state` | object | 목표 날씨 |
| `zones` | object[] | 날씨 구역 |

### `weather.presets` — 날씨 미리 설정 목록

MCP 도구 `weather_presets` · 읽기만

날씨 미리 설정 목록과 각 값

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `presets` | object[] | 미리 설정 |

### `weather.set` — 날씨 바꾸기

MCP 도구 `weather_set`

날씨 값을 바꾼다 (준 칸만). 강수(precipitation)가 비로 내릴지 눈으로 내릴지는 기온(temperature)이 정한다: 2°C 위는 비, -1°C 아래는 눈, 그 사이는 진눈깨비. 값을 바꾸면 미리 설정 이름은 custom이 된다. seconds를 주면 그 시간에 걸쳐 바뀐다. 젖음·웅덩이·눈 덮임을 주면 쌓인 값을 바로 그 값으로 한다. 결과는 weather.get과 같다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `accumulation` | object |  | 쌓이는 빠르기 (장면 1시간당) |
| `cloud_cover` | number |  | 구름 덮임 (0 맑음, 1 흐림), 0~1 |
| `cloud_type` | `"cumulus"` \\| `"stratocumulus"` \\| `"stratus"` \\| `"cumulonimbus"` \\| `"altocumulus"` \\| `"cirrus"` |  | 구름 종류 (적운, 층적운, 층운, 적란운, 고적운, 권운) |
| `dust` | number |  | 먼지·모래 짙기, 0~1 |
| `enabled` | boolean |  | 날씨 켜기 (구름·안개·해 세기에 들어간다) |
| `fog` | number |  | 안개 짙기, 0~1 |
| `gust` | number |  | 돌풍 세기 (바람 대비), 0~1 |
| `humidity` | number |  | 습도, 0~1 |
| `lightning_rate` | number |  | 번개 (1분에 몇 번), 0~120 |
| `precip_kind` | `"auto"` \\| `"rain"` \\| `"sleet"` \\| `"snow"` |  | 내리는 것 못 박기 (기온으로, 비, 진눈깨비, 눈) |
| `precipitation` | number |  | 강수 세기 (무엇이 내릴지는 기온이 정한다), 0~1 |
| `puddles` | number |  | 웅덩이 물 높이 (비가 오면 쌓인다), 0~1 |
| `seconds` | number |  | 바뀌는 데 걸리는 시간(초), 0~3600, 기본 0 |
| `seed` | integer |  | 씨앗 (돌풍 잡음), 0~4294967295 |
| `snow_cover` | number |  | 눈 덮임 (영하에 눈이 오면 쌓인다), 0~1 |
| `temperature` | number |  | 기온(°C, 2도 위는 비, -1도 아래는 눈, 그 사이는 진눈깨비), -60~60 |
| `wetness` | number |  | 땅 젖음 (비가 오면 쌓인다), 0~1 |
| `wind_direction` | number |  | 바람이 불어 가는 쪽(도), -360~360 |
| `wind_speed` | number |  | 바람 세기(m/s), 0~100 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `accumulation` | object | 쌓이고 마르는 빠르기 |
| `at_view` | object | 카메라 자리의 값 |
| `changing` | boolean | 날씨가 바뀌는 중 |
| `current` | object | 지금 값 |
| `enabled` | boolean | 날씨가 그리기에 들어가는가 |
| `falling` | `"none"` \\| `"rain"` \\| `"sleet"` \\| `"snow"` | 카메라 자리에 지금 내리는 것 (기온이 정한다): 없음, 비, 진눈깨비, 눈 |
| `preset` | string | 고른 미리 설정 (값을 손으로 고치면 custom) |
| `progress` | number | 진행 |
| `seconds_left` | number | 남은 시간(초) |
| `seed` | number | 씨앗 |
| `state` | object | 목표 날씨 |
| `zones` | object[] | 날씨 구역 |

### `weather.strike` — 번개 치기

MCP 도구 `weather_strike` · 기록 안 남김

번개를 지금 한 번 친다 (날씨를 꺼 두어도 된다): 하늘이 번쩍이고, 그쪽에 구름 밑에서 땅까지 줄기가 보이고, 거리만큼 늦게 천둥이 난다. azimuth를 안 주면 보는 쪽이다. 씬에 남지 않고 되돌리기 기록에도 남지 않는다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `azimuth` | number |  | 쪽 (엔진 방위, 도), -360~360 |
| `distance` | number |  | 거리 (m), 100~10000, 기본 2000 |
| `elevation` | number |  | 높이 (도), 1~80, 기본 20 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `azimuth` | number | 쪽(도) |
| `distance` | number | 거리(m) |
| `thunder_delay` | number | 천둥이 들릴 때까지(초) |

## wind

### `wind.get` — 바람 읽기

MCP 도구 `wind_get` · 읽기만

바람 방향·세기·돌풍을 읽는다 (날씨의 바람 값)

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `at_view` | object | 카메라 자리 (날씨 구역을 섞은 값) |
| `direction` | number | 바람이 불어 가는 쪽 (엔진 방위, 도) |
| `enabled` | boolean | 날씨가 켜져 있는가 (꺼져 있어도 값은 바람장에 쓴다) |
| `gust` | number | 돌풍 세기 0..1 |
| `speed` | number | m/s |

### `wind.sample` — 바람 재기

MCP 도구 `wind_sample` · 읽기만

한 점의 바람 속도(m/s, x·y·z)를 읽는다. 돌풍 잡음까지 넣은 값으로, 그리기(풀·입자)가 쓰는 식과 같다. time을 안 주면 지금 시각

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `position` | number[] | 예 | 자리 (에디터 좌표, m), 3개 |
| `time` | number |  | 시각(초) |

| 결과 | 형식 | 설명 |
|---|---|---|
| `direction` | number | 수평 방향 (엔진 방위, 도) |
| `speed` | number | m/s |
| `velocity` | number[] | m/s (x, y, z) |

### `wind.set` — 바람 바꾸기

MCP 도구 `wind_set`

바람을 바꾼다 (준 칸만): 불어 가는 쪽(엔진 방위, 도), 세기(m/s), 돌풍 세기. 풀·나무·천·입자·비·구름이 같은 바람을 읽는다. seconds에 걸쳐 바뀐다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `direction` | number |  | 불어 가는 쪽(도), -360~360 |
| `gust` | number |  | 돌풍 세기 (바람 대비), 0~1 |
| `seconds` | number |  | 바뀌는 데 걸리는 시간(초), 0~3600, 기본 0 |
| `speed` | number |  | 세기(m/s), 0~100 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `at_view` | object | 카메라 자리 (날씨 구역을 섞은 값) |
| `direction` | number | 바람이 불어 가는 쪽 (엔진 방위, 도) |
| `enabled` | boolean | 날씨가 켜져 있는가 (꺼져 있어도 값은 바람장에 쓴다) |
| `gust` | number | 돌풍 세기 0..1 |
| `speed` | number | m/s |

## world

### `world.cell.load` — 셀 올리기

MCP 도구 `world_cell_load` · 기록 안 남김

사람이 내린 셀을 다시 올린다 (반경 밖이면 스트리밍이 다시 내릴 수 있다). cells는 "x,z" 셀 열쇠

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `cells` | string[] | 예 | 셀 열쇠 |

### `world.cell.unload` — 셀 내리기

MCP 도구 `world_cell_unload` · 기록 안 남김

셀을 내린다: 그 셀의 노드와 도시를 그리지도 고르지도 않는다 (씬 자료는 그대로). cells는 "x,z" 셀 열쇠

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `cells` | string[] | 예 | 셀 열쇠 |

### `world.cells` — 월드 셀

MCP 도구 `world_cells` · 읽기만

월드 셀 표(256 m): 상태 loaded·queued·unloaded, LOD(0 가까움·1 중간·2 멀리), 카메라에서의 거리, 도시·노드 폴리곤, 노드 수, 메모리(바이트), 예산 넘음, 사람이 내림, 일하는 셀. state로 거른다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `state` | `"loaded"` \\| `"queued"` \\| `"unloaded"` |  | 이 상태만 |

| 결과 | 형식 | 설명 |
|---|---|---|
| `cells` | object[] | 셀 |
| `focus` | object[] | 따라가는 자리 |
| `loaded` | integer | 올린 셀 |
| `loaded_bytes` | integer | 올린 메모리(바이트) |
| `loaded_triangles` | integer | 올린 삼각형 |
| `origin` | object | 원점 |
| `radius` | number | 올리는 반경(m) |
| `streaming` | boolean | 스트리밍 |
| `total` | integer | 모든 셀 |

### `world.focus` — 일하는 셀만

MCP 도구 `world_focus` · 기록 안 남김

일하는 셀만 올린다: cells("x,z")나 selection(고른 것이 든 셀). margin은 둘레 몇 셀을 더할지. 나머지 셀은 내려간다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `cells` | string[] |  | 셀 열쇠 |
| `margin` | integer |  | 둘레 셀, 0~8, 기본 0 |
| `selection` | boolean |  | 고른 것이 든 셀, 기본 false |

### `world.focus.clear` — 일하는 셀 풀기

MCP 도구 `world_focus_clear` · 기록 안 남김

일하는 셀을 풀어 카메라 둘레 반경 규칙으로 돌아간다

인자 없음.

### `world.hlod.build` — 셀 합친 메시 만들기

MCP 도구 `world_hlod_build` · 기록 안 남김

멀리 보이는 셀의 합친 메시를 만든다: LOD 1은 셀의 도시와 메시 노드를 한데 모아 줄인 것(모으기 칸 cluster m), LOD 2는 2.5D 기둥 임포스터(grid×grid). cells가 비면 내용이 있는 모든 셀. 셀 내용이 바뀌면 낡음(stale)이 되어 원래 메시로 그린다

| 인자 | 형식 | 꼭 | 설명 |
|---|---|---|---|
| `cells` | string[] |  | 셀 열쇠 |
| `cluster` | number |  | LOD 1 모으기 칸(m), 0.25~64 |
| `grid` | integer |  | LOD 2 기둥 수(한 변), 2~64 |

### `world.hlod.clear` — 셀 합친 메시 지우기

MCP 도구 `world_hlod_clear` · 기록 안 남김

셀 합친 메시를 모두 지운다 (멀리 있는 셀도 원래 메시로 그린다)

인자 없음.

### `world.origin` — 원점

MCP 도구 `world_origin` · 읽기만

지금 원점(카메라가 든 셀)과 카메라 월드 좌표, 원점을 옮긴 횟수, 편집 원점에서 가장 먼 내용까지 거리와 float 정밀도(mm). 정밀도가 1mm보다 거칠면 precision_warn

인자 없음.

| 결과 | 형식 | 설명 |
|---|---|---|
| `active` | boolean | 원점 옮기기 켜짐 |
| `camera` | number[] | 카메라 자리(m) |
| `cell` | number[] | 원점 셀 |
| `farthest_m` | number | 가장 먼 내용(m) |
| `key` | string | 원점 셀 번호 |
| `moves` | integer | 원점 옮긴 횟수 |
| `precision_mm` | number | 위치 정밀도(mm) |
| `precision_warn` | boolean | 정밀도 경고 |
