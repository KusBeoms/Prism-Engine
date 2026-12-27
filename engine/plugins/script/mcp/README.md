# MCP에서 쓰는 법

명령 이름의 `.`을 `_`로 바꾼 도구가 된다.

1. 스크립트 만들기: `script_add {path: "player.ts", template: "third-person"}`. 고치기: `script_file_get`, `script_file_set {path, text}`
2. 노드에 붙이기: `scene_create {name: "Player", components: {script: {file: "player.ts"}}}` 또는 `component_add` 뒤 `scene_set {component: "script", key: "file", value: "player.ts"}`
3. 해 보기: `play_start {mode: "game"}`, `input_send {events: [["key", "KeyW", 1]]}`, `play_state`, `script_status`(오류), `view_screenshot`, `play_stop {keep: "none"}`
4. 애니메이션: `anim_event_set {id, clip, time, name}`으로 사건을 두고 `anim_set {id, autoplay: "idle"}`로 처음 재생할 클립을 고른다. 스크립트는 `node.animator`를 쓴다
5. 상태 기계: `anim_graph_set {id}`로 처음 것을 만들고, `anim_graph_info {id}`로 읽어 고친 `graph`를 `anim_graph_set {id, graph}`로 넣는다. 틀린 이름이 있으면 까닭을 알리고 바꾸지 않는다. 플레이 중에는 `anim_graph_drive {id, name, value}`로 값을 넣고 `anim_graph_info`의 `now`로 상태를 본다. 루트 모션은 `anim_clip_set {id, clip, root: true}`, IK는 `animik` 컴포넌트
6. 표정: `morph_info {id}`, `morph_set {id, weights: {"웃음": 1}}`, `morph_key {id}`
7. 입력 표: `input_get`, `input_set {actions: {boost: ["KeyB"]}}`
8. 패드 여러 개: `input_send {events: [["plug", 1, 1], ["pad", 0, 1, 1]]}`는 2번 패드(0부터 세어 1)를 꽂고 그 첫 단추를 누른다
9. 길을 걷는 것: 노드에 `agent` 컴포넌트(`{speed, radius, height}`)를 붙이고 스크립트에서 `node.agent().goTo(...)`. 플레이 중 어디로 가는지는 `nav_agents`로 본다(상태, 자리, 목표, 남은 길). 걸을 수 있는 곳은 `nav_set`, `nav_build`, `nav_path`
10. 관절·탈것·래그돌: `physics_joint_connect {ids: [문, 기둥], type: "hinge", axis: [0, 1, 0]}`로 잇고 `scene_set {component: "joint"}`로 한계와 모터를 고친다. 차는 몸체 노드에 `vehicle`, 바퀴 노드에 `wheel` 컴포넌트를 붙이고 스크립트에서 `node.vehicle.drive(...)`. 래그돌은 애니메이터 노드의 `ragdoll` 컴포넌트로 무게와 한계를 정하고 `node.ragdoll()`로 쓰러뜨린다
11. 게임 저장: `game_save_list`, `game_save_get {slot: "main"}`, `game_save_put {slot, data}`. `put`은 플레이 중에는 거절되고 되돌리기에 들어가지 않는다
12. 온라인: 스크립트의 `net`. 서버와 방은 `net_info`, 느린 연결 흉내는 `net_sim_set`. 서버 주소는 사람만 정한다

에디터가 켜져 있으면 `.ts`를 저절로 JS로 바꾼다. 에디터 없이 도는 `prism_mcp`에는 변환기가 없어서 타입 표기가 없는 글만 바로 돈다.
디버거: `script_debug_break {path, line}`을 걸고 `play_start {mode: "game"}`. 멈추면 `play_state`의 paused가 켜지고 `script_debug_state`에 줄, 부른 차례, 변수가 나온다. `script_debug_step {kind: "over"}`로 옮기고 `continue`로 이어 간다. 걸린 프레임은 이미 끝까지 돌았고, 적어 둔 줄을 되짚는 것이다.

받은 파일의 스크립트를 켜는 `script.allow`는 사람 전용이라 도구로 나오지 않는다. 파일을 지우는 도구는 없다(`script_remove`는 프로젝트에서 뺄 뿐이다).
