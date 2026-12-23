# GPU 입자

자연현상 2단계. 노드에 `particle_emitter` 컴포넌트를 붙이면 그 자리에서 입자가 나온다.
입자는 GPU 저장 버퍼에만 있고, 계산 셰이더가 움직인 뒤 같은 버퍼를 정점 셰이더가 읽어 그린다.
CPU는 프레임마다 방출기마다 몇 개를 낼지만 정하므로, 입자 수가 늘어도 CPU 시간은 거의 그대로다.

## 쓰는 법

- 만들기: 새 에디터 `만들기 > 입자 방출기`, ImGui 판 `만들기 > 입자 방출기` 또는 그리기 패널의 `입자` 묶음.
  MCP는 `scene_create {shape: "particle_emitter"}`.
- 미리 설정: `particles.preset {ids, name}`. smoke(연기), fire(불), sparks(불꽃, 땅에 튐), dust(먼지, 상자 안), steam(김),
  fountain(분수), leaves(낙엽), embers(불티). 노드 오른쪽 클릭 메뉴에도 있다.
- `입자` 창: 고른 방출기를 따라가는 값 칸, 미리 설정 단추, `터뜨리기`·`다시 시작` 단추. 여럿을 고르면 함께 바뀌고 서로 다른 값은 —로 보인다.
- 값 하나하나: 인스펙터의 입자 방출기 칸, MCP는 `scene_set {component: "particle_emitter", key, value}`.
- 한꺼번에 내기: `particles.burst {ids, count}` (폭발·불꽃 튀기). 처음부터: `particles.restart`. 둘 다 되돌리기 기록에 남지 않는다.
- 상태: `particles.info`가 방출기 목록, 산 입자 어림(1초 수 × 수명), GPU 버퍼 크기, 지난 프레임에 그린 값을 준다.

## 값

| 칸 | 뜻 |
|---|---|
| `rate`, `lifetime`, `lifetime_jitter` | 1초에 나오는 수, 수명(초)과 들쭉날쭉한 비율 |
| `speed`, `speed_jitter`, `spread`, `direction` | 처음 빠르기, 원뿔 반각(도), 노드 좌표의 나오는 쪽 |
| `shape`, `shape_size` | 나오는 자리: 점, 구, 상자, 원판과 그 크기(노드 크기도 곱한다) |
| `size_start`, `size_end`, `size_jitter` | 네모 한 변(m)이 수명 동안 바뀌는 값 |
| `color_start`·`opacity_start`, `color_end`·`opacity_end` | 선형 색과 불투명도가 수명 동안 바뀌는 값 |
| `emissive` | 스스로 내는 빛 (불·불꽃) |
| `gravity`, `drag`, `wind` | 중력 배수(음수면 뜬다), 공기 저항, 바람(`wind.*`)을 따르는 정도 |
| `spin` | 네모가 도는 빠르기(도/s) |
| `collide`, `bounce` | 장면(건물·지형·메시)에 부딪혀 튀기 |
| `blend`, `lit` | 알파 섞기(연기·먼지) 또는 더하기(불·불꽃), 해·하늘빛을 받을지 |
| `max_particles` | 풀 크기(1~65536). GPU 버퍼는 이 수 × 48바이트 |

## 그리기

- 패스 `prism.fx/particles`: 계산(방출기마다 64개 묶음 Dispatch 하나)과 그리기. 프로파일러에 따로 보인다.
- 장면 깊이로 가리되 깊이는 쓰지 않는다. 알파 섞기 방출기는 먼 것부터 그린다(방출기 안의 입자는 정렬하지 않는다).
- 부딪히기(`collide`): 화면에 보이는 자리는 그 프레임의 화면 거리로 벽·천장·지붕 밑까지 부딪히고, 화면 밖이나 앞 물체에 가린 자리는
  카메라 둘레 128 m를 위에서 본 높이 지도(패스 `prism.fx/particle_ground`)로 땅과 지붕에만 부딪힌다. 충돌체가 아니라 그려진 모습에 부딪힌다.
  지도 밖이면 월드 y = 0 판을 쓴다. 경로 추적에서는 높이 지도만 쓴다. 튀는 입자는 그 자리 면의 법선으로 튄다.
  그리기 설정 `particle_collision`으로 끄고, 품질 낮음에서는 저절로 꺼진다. `particles.info`의 `drawn.colliding`이 부딪히는 방출기 수다.
- 바람은 `wind.sample`과 같은 잡음이다. GPU 판(float)과 CPU 판(`gfx::particle_step`)이 같은 식이라
  `gpu.compute.vulkan`과 웹 검사(Chrome WebGPU)가 GPU 결과를 CPU 판과 견준다.
- 입자 자리는 방출기 닻(월드 double)에서 잰 float 값이다. 방출기가 닻에서 1 km 넘게 가면 풀을 비우고 닻을 옮긴다.
- 방출기를 숨기거나 지우면 그 풀은 다음 프레임에 버린다. 씬에는 방출기 값만 저장하고 입자는 저장하지 않는다.

## 아직 없는 것

- 부드러운 입자(장면 깊이와 섞기), 방출기 안 정렬, 그림 텍스처.
