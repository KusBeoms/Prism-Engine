# Prism Engine

3D 게임용 재사용 엔진 코드 (TypeScript, three.js). 게임 레포 `client/src/engine/` 에 submodule 로 마운트된다.
기능은 플러그인 단위로 나뉘고, 사람이 쓰는 웹 에디터와 AI 에이전트가 쓰는 MCP 서버가 같은 명령 층을 쓴다. 작업 규칙은 [CLAUDE.md](CLAUDE.md).

엔진은 C++23 한 벌로 옮겨 가는 중이다. 네이티브는 Vulkan, 웹은 같은 코드를 WebAssembly와 WebGPU로 빌드한다.
아래 TS 판은 게임이 C++ 판으로 넘어갈 때까지 지금처럼 쓰고, 새 기능은 C++ 판에만 더한다. 멈춘 TS 기능은 [docs/ts-reference/](docs/ts-reference/)에 있다.

| 경로 | 내용 |
|---|---|
| `kernel/` | 플러그인 로더, ECS, 스케줄러, 잡, 메시지 버스, 서비스, 명령·되돌리기, 프로파일러 |
| `plugins/` | 기능 플러그인(prism.kit, collision, city, gfx, world, bench, scene). `_template/`이 새 플러그인의 틀 |
| `editor/` | 웹 에디터 셸, 스키마로 만드는 입력 칸, MCP 브라우저 다리 |
| `editor-app/` | 새 에디터(Electron, HTML·CSS·TS, Unity식 화면 구조). 실행법은 [editor-app/README.md](editor-app/README.md) |
| `mcp/` | MCP 서버(`npm run mcp`) |
| `world/` | 셀 좌표, 원점 이동 |
| `city/` | 도시 JSON 계약(schema·compiled·validate·terrain-codec), `gen/` 빌더, `editor/` 도시 에디터 |
| `kit/` | 로우폴리 팔레트·프리미티브·rng·merge, 색 공간 |
| `collision/` | 정적/동적 충돌체·데크 |
| `gfx/` | 품질 프로필, 그림자·반사·블룸·계측·GPU 타이머, three 호환 층, 벤치, `pipeline.ts` |

규칙: 이 디렉터리는 게임 코드(`core/ game/ systems/ data/ render/ …`)를 import 하지 않는다. 게임 데이터는 인자로 주입받는다.
검사는 게임 레포의 `client/tools/check-boundaries.mjs`.

## C++ 판 빌드하고 써 보기

지금 C++ 판에서 써 볼 수 있는 것은 에디터 뷰어(`prism_viewer`)다. 표본 도시 위에 에디터 화면을 겹쳐 그린다.
창(네이티브)과 크롬 캔버스(웹)가 같은 C++ 코드다. 에디터 화면은 Dear ImGui(MIT)를 우리 RHI(Vulkan·WebGPU)로 직접 그린다.
처음 `cmake`를 돌릴 때 ImGui 소스(`v1.93.1-docking`)를 받으므로 인터넷이 필요하다(받아 둔 폴더는 `-DPRISM_IMGUI_DIR=`).

- 3D 뷰(가운데) 카메라: `Alt`+왼쪽 끌기 돌리기, 가운데 끌기(또는 `Alt+Shift`+왼쪽) 옮기기, 휠(또는 `Alt+Ctrl`+왼쪽) 마우스 쪽으로 확대·축소,
  오른쪽 버튼을 누른 채 마우스로 둘러보고 `WASD`·`QE`로 날기(`Shift` 빠르게, 날 때 휠은 빠르기). 높이·거리에 따라 빠르기가 바뀐다.
  `F` 고른 것 보기, `T` 평면도(위에서 직교), `Shift+H` 고른 것만 보기, `Ctrl+1~9` 카메라 책갈피 남기기, `1~9` 가기, 도구 막대의 `가기…`로 월드 좌표·셀 번호로 가기
- 고르기: 클릭(`Shift` 더하기, `Ctrl` 빼기, 빈 곳 클릭 해제), 빈 곳에서 끌어 사각형 고르기, `Ctrl+A` 모두, `Ctrl+I` 뒤집기, 팔레트의 `같은 것 고르기`(메시·재질·프리팹·태그).
  도구 막대에서 그룹 전체 고르기와 고를 대상(메시만·빛만·충돌체만) 선택. 마우스 아래는 하늘색, 고른 것은 주황 외곽선
- 옮기기: 물체를 끌면 바닥·다른 물체 위로 미끄러진다(`표면에 세우기`를 켜면 면 방향으로 선다). 기즈모 화살표는 한 축, 네모는 두 축, 고리는 회전(각도 표시), 정육면체는 크기.
  `G`/`R`/`S` 다음 `X`/`Y`/`Z`(두 번 누르면 지역 축)와 숫자, `Enter` 확정, `Esc`나 오른쪽 클릭 취소. `Alt+G/R/S` 위치·회전·크기 초기화, `End` 아래 바닥에 내려놓기
- 붙이기: 도구 막대에서 격자·각도·크기 단위, 점(다른 물체의 꼭짓점·모서리·면 가운데)에 붙이기. `Ctrl`을 누르는 동안만 붙이기를 뒤집는다.
  `M` 두 점 거리 재기, `치수`로 고른 것의 가로·깊이·높이, `셀`로 바닥에 셀 경계와 번호, `Shift`+오른쪽 클릭으로 3D 커서 놓기, 기준점 옮기기는 팔레트의 `피벗`
- 인스펙터 숫자 칸: 직접 치거나 식(`2*3`, `+5`는 지금 값에 더하기, `=5`는 그 값으로), 칸 왼쪽 손잡이를 좌우로 끌어 바꾸기(`Shift` 곱게, `Ctrl` 크게). 셀 번호·셀 안 좌표·월드 좌표 표시
- 보기 방식(빛·빛 없이·선·법선)과 `화면 저장…`(1280×720~3840×2160, 창은 PNG 파일, 웹은 내려받기)은 도구 막대에 있다
- 오른쪽 클릭: 그 자리에서 쓸 명령 메뉴
- 패널: 왼쪽 아웃라이너, 오른쪽 인스펙터, 아래 탭(기록·알림·MCP·플러그인·도움말·설정). 탭을 끌어 왼쪽·오른쪽·아래 자리에 놓거나 3D 뷰 가운데에 놓아 띄운다.
  패널 머리의 `…`로도 옮기고, `?`는 그 패널이 쓰는 명령(플러그인 패널이면 그 플러그인)의 도움말. 경계를 끌어 폭을 바꾼다.
  보기 > 배치에서 `편집`·`도시`·`조명` 배치로 바꾸고 지금 모양을 이름 붙여 남긴다(옮긴 모양은 저절로 남는다). 스키마에 `x-panel`이 있는 플러그인 명령은 보기 > 플러그인 패널에 저절로 나온다
- 아웃라이너: 노드 나무(수십만 개도 보이는 줄만 그린다), 찾기 칸(이름, `t:메시`·`tag:`·`mat:`·`layer:`), `셀로 묶기`(셀마다 저장됨·바뀜 표시).
  줄 오른쪽의 눈(숨기기, `H`·모두 보이기 `Alt+H`), 자물쇠(잠그기), 화살표(보이지만 클릭 안 되게). 끌어 놓으면 부모가 바뀌고 월드 자리는 그대로.
  `F2`나 두 번 눌러 이름 바꾸기, 위·아래 화살표로 고르기, 왼쪽·오른쪽으로 접기·펴기. 아래 `층`에서 층을 만들고 노드를 넣어 층째 숨기기·잠그기
- 그룹: `Ctrl+G` 묶기(빈 노드 아래로), `Ctrl+Shift+G` 풀기(월드 자리 그대로). 3D 뷰에서 그룹은 맨 위가 골라지고, 두 번 누르면 그 안으로 들어간다
- 파일: `Ctrl+S` 저장, `Ctrl+Shift+S` 다른 이름으로, `Ctrl+O` 열기. 씬 파일(`.pscene`)은 버전이 있는 JSON이고, 큰 씬은 셀마다 파일을 나눠 바뀐 셀만 쓴다.
  옛 버전 파일은 그대로 열리고 열 때 원본을 `<파일>.v1.bak`으로 남긴다. 몇 분마다 자동 저장하고, 저장 안 하고 꺼졌으면 다음에 켤 때 복구할지 묻는다
- 가져오기·내보내기: 파일 > `가져오기…`(또는 모델 파일을 3D 뷰에 끌어 놓기)로 glTF·GLB·FBX·OBJ·USD(USDA·USDZ)·STL·PLY·DAE(COLLADA)·3DS를 씬에 넣는다. 놓은 자리에 생기고, 단위(자동·m·cm·mm·in·ft)·위쪽 축(자동·Y·Z)·배율·법선 다시 계산을 고르는 칸이 먼저 뜬다(설정의 `끌어 놓으면 먼저 묻기`를 끄면 바로 넣는다).
  파일에 적힌 단위와 위쪽 축(glTF는 m·Y, FBX·DAE·USD는 파일의 단위·위쪽 축, 3DS는 Z 위, STL은 크면 mm·Z 등)을 읽어 엔진 기준(m·Y 위)으로 바꾼다. 빠진 텍스처, 뒤집힌 법선, 삼각형이 너무 많은 메시는 알림 탭에 목록으로 남는다.
  파일 > `내보내기…`로 고른 것·씬 전체·셀(`3_*` 같은 무늬)을 같은 형식으로 쓴다(위쪽 축·단위 선택. FBX는 이진 7.4, USD는 USDA, USDZ는 그림을 안에 넣음, 3DS는 늘 Z 위). 경로 칸 옆 `찾기`는 창 판에서 운영체제 파일 창을, 웹에서는 파일 고르기(가져오기)·이름 묻기(내보내기, 끝나면 내려받기)를 연다.
  가져온 메시는 `<씬>.assets`(월드는 `<월드>.pworld/assets`) 폴더에 `.pmesh`로 저장되어 씬과 함께 다닌다.
  아직 못 읽는 것: FBX 7.0 아래 버전·뼈대·애니메이션·블렌드 셰이프, USDC(이진 USD)·참조·페이로드·인스턴스·변형 세트·Cube 같은 기본 도형, DAE 스킨·애니메이션, 3DS 키프레임(이런 것이 있으면 알림 탭에 적는다).
  내보낸 파일은 노드 계층 없이 월드 위치로 구운 메시로 들어간다
- 메시 메뉴: `떨어진 덩어리로 나누기`, `재질별로 나누기`, `하나로 합치기`(재질은 슬롯으로 남음), `합친 것 풀기`(옮긴 뒤에도 조각이 따라옴), `셀·재질로 묶기`(같은 셀·같은 재질을 한 번에 그리게), `법선 뒤집기`. 3D 뷰에서 메시 하나를 고르고 Tab을 누르면 요소 편집: 1·2·3으로 점·선·면, 클릭(Shift 더하기, Ctrl 빼기)·Ctrl+A로 고르고, 끌거나 G(+X·Y·Z, 숫자, Enter)로 옮긴다. 면 모드의 `떼어 내기`는 고른 면을 새 오브젝트로. Tab이나 Esc로 끝
- 배치 메뉴: `오토 레이아웃으로 묶기`(자식을 한 방향으로 간격·여백·맞춤대로 늘어놓고, 넣거나 빼면 다시 자리 잡음. 값은 인스펙터의 오토 레이아웃 칸에서), `배열 만들기`(줄·격자·둥글게·곡선 따라·영역에 흩뿌리기. 첫 자식이 원본이고, 인스펙터에서 개수·간격을 고치면 다시 만든다. `규칙 굽기`로 보통 노드가 됨), `맞추기`(축마다 작은 쪽·가운데·큰 쪽), `간격 똑같이`, `거울 복사`(x·y·z), `같은 자리 교체`(다른 노드·메시 에셋·기본 도형으로). 곡선은 만들기 > 곡선으로 만들고 인스펙터에서 점을 고친다
- 프리팹과 에셋 브라우저: 고른 것을 `배치 > 프리팹 > 고른 것을 프리팹으로`로 저장하면 작업 폴더의 assets에 .pprefab 파일이 생기고 고른 것은 그 복사본이 된다(아웃라이너에 파란 이름). 복사본 하나를 고친 뒤 인스펙터의 `원본에 반영`을 누르면 모든 씬의 다른 복사본이 따라오고, 복사본에서 따로 바꾼 칸(인스펙터에 * 표시)은 그대로 남는다. 칸을 오른쪽 클릭하면 원본 값으로 되돌린다. 아래 자리의 `에셋` 탭은 폴더 나무·찾기·종류(메시·프리팹)·미리보기 그림을 보여 주고, 타일을 3D 뷰로 끌어 놓으면 그 자리 바닥에 놓고, 폴더에 놓으면 옮긴다. 오른쪽 클릭으로 이름 바꾸기·폴더로 옮기기·쓰는 곳 찾기. 씬은 에셋을 id로 잇기 때문에 파일을 옮기거나 이름을 바꿔도 링크가 남는다
- 광원: `패널 > 광원`에서 점·스포트·방향·사각 면광·원판 면광·하늘빛을 3D 커서 앞에 만든다. 광원은 보통 노드라서 고르기·옮기기·돌리기·묶기·복제·프리팹이 똑같이 된다.
  한 패널에서 색(또는 색온도 K, 견본과 1900K 촛불~10000K 맑은 하늘 기준), 세기와 단위(lm·cd·lux, 단위를 바꾸면 밝기는 그대로 두고 숫자만 바뀜), 닿는 거리, 스포트 각, 면광 크기, 그림자 켜기·해상도·거리를 고친다. 방향은 `아래`·`비스듬히`·`앞`·`뒤`·`3D 커서로` 단추로도 돌린다.
  광원 하나를 고르면 3D 뷰에 닿는 거리 원, 스포트 원뿔(바깥·안쪽), 면광 테두리, 방향 화살표가 보이고, 끝의 손잡이를 끌어 거리·각·방향을 바꾼다(`Ctrl` 붙이기, 오른쪽 클릭 취소, 끄면 회색 아이콘).
  같은 패널의 `도시 가로등 모두 켜기`로 도시의 가로등 수천 개를 한꺼번에 켜고 밝기(lm)·색온도를 정한다. 빛은 PBR 보기 방식에서만 보이고, 한 프레임에 가깝고 밝은 128개만 칠한다(성능 탭에 `셰이딩한 광원 (칠함/켜짐)`)
- 해와 달·그림자: `패널 > 광원`의 동그란 하늘 판에서 해(노란 점)를 끌면 해 높이·방위가 바뀐다. 가운데가 머리 위, 안쪽 원 테두리가 지평선이고 그 밖은 밤이다.
  해가 낮아지면 하늘과 햇빛이 노을빛이 되고, 지평선 아래로 내려가면 반대쪽에 달(흰 점)이 떠서 어두운 푸른 달빛과 밤하늘로 바뀐다(`render.settings`의 `sun_elevation` −90~90, `render.info`의 `sky`).
  해(밤에는 달)는 단계 그림자(cascaded shadow)를 드리운다. 같은 패널이나 `패널 > 그리기`에서 켜고 끄기, 해상도(단계 한 칸 512~4096 px, 품질 단계가 웹·보통은 1024까지로 깎는다), 거리, 단계 수(1~4), 나누기, 진하기를 고친다. 그림자를 켠 방향 광원 노드가 있으면 그 가운데 가장 센 하나가 해 대신 그림자를 맡는다. 성능 탭에 `그림자 (단계/그린 수)`
  그림자는 PBR 보기 방식의 원근 보기에서만 그리고(정사영·평면도·와이어·법선 보기는 없음), 점·스포트·면 광원 그림자는 값만 저장하고 아직 그리지 않는다
- 하늘·구름·안개: `패널 > 그리기`의 `하늘` 칸에서 하늘을 간단(예전 그라데이션)·물리(대기 산란)·그림(HDR 등장방형 .hdr·.exr·.png, 돌림·세기)으로 고른다. 물리 하늘은 해 높이를 따라 한낮의 파란 하늘, 노을, 밤으로 저절로 바뀌고, 해 빛 색·환경광도 같은 대기에서 나온다(레일리·미 배율로 파란 정도·뿌연 정도). 해가 −4도 아래로 가면 달로 바뀐다.
  `구름` 칸에서 구름을 켜고 양·높이·짙기·크기·바람 빠르기·방향을 고친다(하늘에만 그리고, 해 빛을 구름 양만큼 줄인다). `안개` 칸에서 거리 안개(1 km당 짙기, 시작 거리)와 높이 안개(기준 높이, 짙기, 위로 옅어지는 높이), 색, 해 쪽 밝아짐, 최대 짙기를 고친다. 물리 하늘에서는 먼 건물이 공기 색에 묻히는 공기 원근도 켤 수 있다. 안개·공기 원근은 PBR 원근 보기에서만 그린다. MCP는 `render.settings`(`sky_mode`, `clouds`, `fog` …)와 `render.info`의 `sky`
- 색 보정·후처리 구역: `패널 > 그리기`의 `색 보정` 칸에서 채도·대비·색온도·색 곱하기·비네트를 장면 전체에 준다. `만들기 > 후처리 구역`(또는 같은 칸의 `후처리 구역 만들기`)으로 상자를 놓으면, 카메라가 상자 안에 들어갔을 때 그 상자에서 `… 바꾸기`를 켠 값(블룸·노출·채도·대비·색온도·색 곱하기·비네트)만 덮어쓴다. 상자 밖 `밖으로 섞이는 거리` 안에서는 서서히 바뀌고, 여러 상자가 겹치면 `우선순위`가 높은 것이 나중에 덮는다. `어디서나`를 켜면 어디서나 먹는다. 뷰포트에 보라 선으로 상자가 보이고, 카메라가 안에 있으면 노랑으로 바뀐다. 칸 아래에 지금 먹는 구역과 비율이 보인다. MCP: `post.at {point?}`, `render.info`의 `post`.
- 프로브 GI: `만들기 > 프로브 볼륨`(또는 `패널 > 그리기`의 `프로브 GI` 칸에서 `프로브 볼륨 만들기`)으로 상자를 놓으면 상자 안에 축마다 2–32개씩 프로브를 깔고, 프로브마다 주변을 큐브 면 6장으로 그려 조도로 굽는다(한 프레임에 `프레임당 굽기` 개씩). 상자 안 표면은 하늘 환경광 대신 이 조도를 써서 지붕 밑·벽 사이가 어두워지고 밝은 바닥 빛이 튕겨 든다. 크기·수·세기·위치를 바꾸면 저절로 다시 굽고, 장면을 고친 뒤에는 `다시 굽기`를 누른다. 뷰포트에 청록 선으로 상자가 보이고, 고르면 프로브 자리마다 작은 십자가 보인다. 켜진 볼륨이 여럿이면 첫째만 쓰고, 상자는 돌리지 않은 축 정렬 상자로 본다(한 번 튕긴 빛). PBR 그리기에서만 굽는다. MCP: `probe.bake`, `probe.info`, `render.info`의 `probes`.
- 레이트레이싱: `패널 > 그리기`의 `레이트레이싱` 칸에서 켠다(MCP `render.settings {"raytracing": true}`). 장면 삼각형으로 BVH를 짓고 셰이더가 광선을 직접 추적한다. 하드웨어 광선 추적 확장(VK_KHR_ray_query)을 쓰지 않는 소프트웨어 방식이라 맥(MoltenVK)·윈도·리눅스·웹(WebGPU)에서 같은 WGSL로 돈다. 켜면 해·방향 광원 그림자(`rt_shadows`, 해 원반 지름 `rt_sun_angle`만큼 가장자리가 흐려지고 TAA가 섞는다), 반사(`rt_reflections`, 거칠기 `rt_reflection_roughness` 아래 면은 환경 지도 대신 광선이 닿은 건물을 비춘다), 가림(`rt_ao`, 반지름·광선 수), 프로브 GI 광선 굽기(`rt_gi`: 프로브 볼륨을 큐브 면 래스터 대신 광선으로 굽고, 앞 결과를 읽어 두 번 더 구워 여러 번 튕긴 빛을 모으며, 해가 움직이면 다시 굽는다)를 쓴다. 픽셀 GI(`rt_pixel_gi`, 기본 켬)는 화소마다 간접광 광선을 쏴 하늘 가림과 두 번 튕긴 빛까지 구하고(닿은 곳에서 광선을 하나 더 쏜다. 프로브 GI는 칸이 성겨 골목에서 빛이 새므로 쓰지 않는다), 지난 프레임 자리로 되짚어 쌓은 뒤(`rt_gi_history` 프레임까지) 법선·거리를 지키는 à-trous 필터로 잡티를 지운다. 반 해상도 결과는 이 조각의 평면 위에 있는 이웃만 섞어 키우고, 주변 반사는 광선으로 구한 하늘 가림으로 줄인다(Lagarde 반사 가림, 거친 면은 광선 조도로). 장면 해상도의 `rt_gi_resolution`배(기본 반)로 계산하고, 켜면 해 그림자도 광선으로 한다. `path_trace`를 켜면 카메라가 멈춰 있는 동안 표본을 쌓는 경로 추적 레퍼런스로 그린다(정답 비교용, 재질은 바탕색만, 해는 그림자 광선으로 잇는다). BVH는 도시 칸·메시 노드마다 따로 짓고 프레임마다 위층만 새로 지으므로 한 칸을 고치면 그 칸만 다시 짓는다. 바탕색은 삼각형마다 하나(정점색·재질 색·재질 그림의 삼각형 가운데 색)라 반사·튕긴 빛에서 그림의 잔무늬는 안 보인다. 점·스포트·면광의 그림자, 뼈대 메시의 움직인 자세, 반투명은 아직 광선에 넣지 않는다. 품질 `web`·`low`에서는 끈다(`high`로 올리면 브라우저에서도 켤 수 있다). MCP: `render.settings`(`raytracing`, `rt_*`, `path_trace`, `path_bounces`), `render.info`의 `rt`(삼각형·인스턴스·메시 수, GPU 바이트, 위층 짓기 ms, 경로 추적 표본 수), `probe.info`의 `rays`.
- 재질 라이브러리(온라인): `보기 > 재질 라이브러리`(또는 `배치 > 프리팹 > 재질 라이브러리 (온라인)`)에서 Hugging Face 데이터셋 [kusbeoms/prism-material-library](https://huggingface.co/datasets/kusbeoms/prism-material-library)의 CC0 PBR 재질(Poly Haven 873개, 1K)을 미리보기 격자로 본다. 찾기·분류·쪽을 고르고, 타일을 누르면 바탕색·법선·ARM 그림을 받아 작업 폴더의 `assets/texlib/<id>/`에 두고 재질(.pmat)을 만들어 재질 패널에서 연다. 이미 받은 재질은 바로 연다. 받기는 메인 루프를 막지 않는다(네이티브는 `curl` 프로그램, 웹은 브라우저 fetch). 거칠기·금속도는 아직 픽셀마다 쓰지 않고 ARM 그림의 평균을 값으로 넣는다. 미리보기 그림은 `tools/texlib/make_previews.py`로 만들어 올린다(없으면 바탕색 그림을 받아 미리보기로 쓴다). MCP: `texlib.catalog {query, category, offset, limit}`, `texlib.preview {ids}`, `texlib.fetch {id}`(다 받으면 `texlib.status`의 `recent`에 재질 id), `texlib.status`, `texlib.configure {base_url}`.
- 충돌체·물리: 메시가 있는 노드는 저절로 고정 충돌체(메시 크기의 상자)를 갖는다. `패널 > 물리`에서 몸 종류(고정·움직임·키네마틱), 질량·마찰·튕김·중력·처음 속도를 고치고, `상자`·`구`·`볼록`·`메시` 버튼으로 충돌체를 메시에 맞춘다. 뷰포트 위 `충돌체`를 켜면 모든 충돌체가 선으로 보이고(고정 파랑, 움직임 초록, 키네마틱 주황, 고른 것 노랑), 고른 상자의 면 손잡이·구의 반지름 손잡이를 끌어 크기를 바꾼다(반대 면은 그대로, 0.1 단위). `물리 돌려 보기`로 편집기 안에서 떨어뜨려 보고, 멈춤·한 프레임·`결과 남기기`(되돌리기 한 번으로 풀림)·`되돌리기`를 고른다. 도시 건물은 고정 상자로 함께 부딪친다. 메시 충돌체는 고정 몸에만 쓰고(움직이는 몸은 볼록 껍질로 바꿈), 볼록 몸의 관성은 경계 상자로 어림한다. MCP: `physics.collider.fit {ids, shape}`, `physics.info`, `scene.set`의 `body`·`collider` 컴포넌트, `settings.set {show_colliders}`.
- 애니메이션: 노드를 고르고 `패널 > 애니메이션`(또는 배치 `애니메이션`)에서 `애니메이터 만들기`를 누르면 그 노드와 아래 노드가 관절이 되고 지금 자세가 기본자세가 된다. 뼈대·동작이 든 glTF(.gltf·.glb)를 가져오면 저절로 애니메이터가 되고 뼈대 메시는 자세를 따라 휜다. 3D 뷰에 뼈 선과 관절 점이 보이고, 점을 누르면 그 관절을 고른다. `IK`를 켜면 손발 끝 점을 끌어 팔꿈치·무릎까지 함께 굽힌다.
  키: 패널의 `◆ 키`나 인스펙터 위치·회전·크기 옆 ◆를 누르면 재생 헤드 자리에 키를 찍는다(그 시각에 키가 있으면 빨간 ◆). `자동 키`를 켜면 관절을 옮기거나 돌릴 때마다 찍힌다. 키 줄의 ◆를 오른쪽 클릭해 `완만-급격-완만`·`일정하게`·`키 지우기`를 고른다. `재생`·`멈춤`·`되풀이`, 눈금자를 끌어 미리보기, 눈금자 오른쪽 클릭으로 재생 범위.
  타임라인: `타임라인` 보기에서 왼쪽 위 클립 목록의 클립을 끌어 트랙 줄에 놓는다. 끝끼리 가까우면 자석처럼 붙고 겹치면 뒤로 밀린다. 클립 덩이를 끌어 옮기거나 다른 줄로 올린다. 두 줄에 쌓으면 관절마다 한쪽만 기본자세가 아니면 그쪽, 둘 다 움직이면 평균으로 합친다(`섞기`·`덮기`·`끄기`). 같은 줄에서 떨어진 클립 사이는 완만-급격-완만으로 잇는다. `내보내기…`로 뼈대·메시·클립을 glTF로 낸다.
  MCP: `anim.setup`, `anim.info`, `anim.time.set`, `anim.set`, `anim.key.set`·`anim.key.remove`, `anim.pose.set {items | ik}`, `anim.clip.add`·`set`·`remove`·`place`·`move`·`unplace`, `anim.layer.set`, `anim.rest.set`, `anim.export`.
- 소리: `패널 > 소리`의 `소리 놓기`로 3D 커서 자리에 소리를 놓는다(만들기 메뉴나 `scene.create {"shape":"sound"}`도 같다). 3D 뷰에서 소리를 고르면 안쪽 원(이 안은 다 들림)과 바깥 원(이 밖은 안 들림)이 보이고, 원 위 손잡이를 끌어 거리를 바꾼다(맞물림이면 0.5m씩, 한 번 끌기가 되돌리기 하나). 패널 목록의 ▶·■로 하나씩, `모두 재생`·`모두 멈춤`으로 한꺼번에 듣는다. 듣는 자리는 3D 뷰 카메라라 카메라를 돌리면 좌우가 바뀐다. 소리 파일은 .wav(8·16·24·32비트, float) 또는 내장 `tone:440`·`noise`·`hum`·`chime`이고, `플레이할 때 저절로 재생`을 켜면 플레이를 시작할 때 돈다. 웹에서는 브라우저가 첫 클릭 전에는 소리를 막아서, 화면을 한 번 누른 뒤부터 들린다.
  MCP: `audio.play {ids | all}`, `audio.stop`, `audio.set {master}`, `audio.info`(재생 중인지·지금 크기·좌우·거리), `audio.clip.check`, 값은 `scene.set` sound.
- 길 찾기·군중: `패널 > 길 찾기·군중`에서 `걸을 수 있는 곳 보이기`를 켜면 3D 뷰 바닥에 칸이 색으로 보인다(초록 걸을 수 있음, 파랑 차도, 주황 너무 가파름, 빨강 막힘). 범위는 `여기에 길 찾기 범위 만들기`(또는 `범위를 3D 커서로`)로 3D 커서 둘레에 잡고, 설정에서 칸 크기·사람 반지름·키·오를 수 있는 기울기·넘는 턱 높이·범위 한 변을 고친다. 건물·소품·나무와 씬의 메시·충돌체 노드가 막고, 낮은 판은 밟고 지나며 키보다 높이 뜬 것 아래는 지나간다. 무언가를 옮기거나 도시를 고치면 그 자리 32m 타일만 다시 잰다(패널에 다시 잰 타일 수가 나온다). `차로 보이기`는 도시 도로에서 저절로 만든 방향 차로를 화살표로 보이고, `3D 뷰에서 차로 고치기`를 켜면 연결을 눌러 끄고 켜며(빨강이 끈 것), 노드에서 노드로 끌어 새 연결을 더한다(보라, Shift면 양쪽, 다시 누르면 지운다). 모두 되돌리기가 되고 씬에 저장된다. `돌려 보기`는 사람(주황 점)을 보도로, 차(흰 상자, 멈추면 빨강)를 켜진 차로로 움직이고 `멈추기`로 치운다(씬은 바뀌지 않는다).
  MCP: `nav.set`, `nav.build {all}`, `nav.info`, `nav.area {x,z}`, `nav.path {from,to,avoid_road}`, `nav.lanes {near,limit}`, `nav.lanes.set {keys,on}`, `nav.lanes.add {a,b,two_way}`, `nav.lanes.remove {keys}`, `nav.lanes.reset`, `nav.sim.start {people,cars,seed}`, `nav.sim.step {seconds}`, `nav.sim.info {agents}`, `nav.sim.stop`.
- 도시: `패널 > 도시`(또는 3D 뷰 도구 막대의 `도시` 줄)에서 도구를 고른다. 도로는 점을 찍고 Enter(또는 더블클릭)로 짓고(단면 2차선·4차선·일방통행·골목, 만나면 교차로가 저절로), 칠하기는 끌어 구역 쓰임을 바꾸고, 필지는 블록 안을 누르고, 건물은 눌러 고르고 끌어 옮기고 R로 돌리고 Delete로 없앤다. 손으로 고친 건물은 다시 생성해도 남는다. 패널에서 구역 규칙(층수·쓰임·스타일·밀도), 도로 따라 소품, 검사 목록, OSM·GeoJSON·Shapefile 가져오기를 한다
- 지형: 도시 도구의 `지형`으로 3D 뷰에서 땅을 끌어 올리기·내리기·평평하게·부드럽게 한다(한 획이 되돌리기 하나). 붓을 `길 깎고 메우기`로 바꾸면 점을 찍고 Enter로 그 길을 따라 평평한 길을 내고, 둘레는 정한 비탈로 깎고 메운다.
  `패널 > 도시`의 `지형`에서 반경·높이·세기·길 폭·비탈을 고치고, 높이 지도(PNG 8·16비트, EXR, RAW 8·16·32비트)를 가져오고, 편집 목록에서 하나씩 지운다. 높이 지도는 지금 땅 넓이에 맞추거나 화소 하나를 5m 칸 하나로 쓰고, 검정·흰색 높이를 정한다(EXR·32비트 RAW는 값이 곧 미터). 그림의 오른쪽이 +x, 아래가 +z
  붓을 `땅 층 칠하기`로 두면 흙·풀·바위 층을 칠하고(`층 지우기`로 걷는다), `풀·나무 칠하기`는 100m²마다 그루 수(밀도)로 풀이나 나무를 심고 `지우개`로 비운다. 도로와 건물 자리는 비워 둔다. `칠해 놓기`는 나무·덤불·바위·상자나 고른 노드를 땅 위에 밀도대로 보통 노드로 놓고(맨 위 `칠해 놓은 것` 묶음 아래), 같은 곳을 다시 칠하면 빈자리만 채우며, 지우개는 같은 붓으로 놓은 것만 걷는다
- 월드 셀: `패널 > 월드`의 셀 지도(256m 셀)가 카메라 둘레에 올라온 셀을 LOD 단계 색(초록 0, 노랑 1, 주황 2)으로, 기다리는 셀은 파랑, 내린 셀은 회색으로 보인다. 셀을 누르면 내리고 다시 누르면 올린다(내린 셀은 그리지도 고르지도 않고 씬 자료는 그대로). `고른 것이 든 셀만`이나 Shift+누르기로 일하는 셀만 올리고 `일하는 셀 풀기`로 돌아간다. 올리는 반경·LOD 거리·셀 예산은 `스트리밍 설정`에서 바꾼다. 카메라가 다른 셀로 가면 원점을 옮겼다고 알리고, 편집 원점에서 먼 셀 때문에 정점 위치가 1mm보다 거칠어지면 경고한다. 3D 뷰의 `셀`을 켜면 바닥 셀 번호에 LOD와 상태가 붙는다. MCP는 `world.cells`, `world.cell.load`·`unload`, `world.focus`, `world.origin`
- 멀리 셀과 LOD: `패널 > 월드`의 `합친 메시 만들기`가 셀마다 도시와 메시 노드를 한데 모아 줄인 메시(LOD 1)와 기둥 임포스터(LOD 2)를 만들고, LOD 1·2 거리 밖 셀은 이것으로 그린다(셀을 고치면 낡음으로 표시되고 원래 메시로 돌아간다). 메시 노드는 오른쪽 클릭이나 명령 찾기의 `LOD 단계 만들기`로 줄인 단계와 바꿀 거리를 정한다. 3D 뷰 보기 방식 `LOD`는 도시 칸·합친 메시·메시 노드를 단계 색(초록 0, 노랑 1, 주황 2, 빨강 3)으로 그린다. MCP는 `world.hlod.build`·`clear`, `mesh.lod.generate`
- 성능: 아래 자리의 `성능` 탭은 최근 240프레임의 시간을 막대로 그리고 예산 선(기본 16.7ms, 60fps)을 긋는다. 예산을 넘은 막대는 빨강. 그리기 호출·정점·삼각형·그린 노드·3D 뷰 크기도 보인다. `3D 뷰에 통계 겹쳐 보이기`를 켜면 뷰 오른쪽 위에 늘 보인다. 상태 막대의 ms를 누르면 이 탭이 열린다
- 메모리와 예산: `성능` 탭의 `메모리와 예산`이 재질 그림과 메시(노드·도시·합친 것)의 GPU 메모리를 예산 막대로 보이고, 예산(MB)을 그 자리에서 고친다. 셀이나 GPU 메모리가 예산을 처음 넘으면 기록에 한 번 알린다(가까운 셀부터 셋까지). 화면 그림 같은 렌더 타깃은 세지 않는다. MCP는 `perf.memory`
- 비행 기록: `성능` 탭의 `비행 기록`이 책갈피를 차례로 지나거나 한 바퀴 돌며 프레임 시간(평균·p95·최소 fps)과 메모리를 재고, 가장 느린 자리를 알린다. Esc로 멈춘다. MCP는 `perf.flythrough.start`·`stop`·`result`
- 컬링: 시야 밖 메시 노드·도시 칸·합친 메시는 그리지 않고, 건물과 한 변 1m 넘는 상자 노드 뒤에 가려진 것도 뺀다(작은 CPU 깊이 그림으로 판정, 직교 보기에서는 가림 컬링을 하지 않는다). 성능 탭에 `컬링 (시험/시야 밖/가려짐)`. MCP `view.cull`로 끄고 켜기, 뺀 것을 색으로 보기(빨강 시야 밖, 파랑 가려짐), 지금 카메라로 얼려 두고 둘러보기
- 플레이: 3D 뷰 아래 가운데 `플레이` 단추(또는 Alt+P)로 지금 카메라 자리에서 실행한다. 걷기는 WASD·스페이스 점프·Shift 달리기와 끌어서 둘러보기, 날기는 E/Q로 위아래. `멈춤`(Alt+Shift+P) 뒤 `한 프레임`으로 1/60초씩 넘긴다. `body` 컴포넌트가 dynamic인 노드는 중력으로 떨어져 땅·지붕·메시 위에 멈춘다(상자 모양, 돌지 않음). Esc나 `끝`을 누르면 바뀐 노드 목록이 떠서 모두 남기기·고른 것만 남기기·모두 버리기를 고르고, 남긴 값은 되돌리기 한 번에 풀린다(설정 `play_keep`으로 묻지 않게 할 수 있다). 플레이 중에는 자동 저장을 쉰다. MCP는 `play.start`·`pause`·`step`·`state`·`changes`·`stop`
- 셰이더 고쳐 보기: `패널 > 셰이더`에서 mesh 셰이더(WGSL)를 고치고 `저장하고 다시 불러오기`를 누르면 바로 다시 컴파일해 도시와 노드에 쓴다. 파일은 작업 폴더의 `shaders/mesh.wgsl`이라 다른 편집기로 고쳐 저장해도 0.5초 안에 다시 불러온다. 틀리면 알림(콘솔·토스트)과 3D 뷰 위 빨간 띠에 오류와 줄이 나오고, 고칠 때까지 앞의 판으로 그린다. 네이티브는 빌드에 쓴 naga로 컴파일하고(`PRISM_NAGA` 환경 변수로 바꿀 수 있다), 웹은 브라우저의 WebGPU가 검사한다
- 설정: 테마(어두움·밝음·고전), 화면 배율, 화면 언어(한국어·English, 메뉴·패널 이름만 바뀌고 명령 이름은 한국어). 바로 반영된다
- 키보드: `F6`/`Shift+F6`로 패널(3D 뷰 포함)을 돌고, 패널 안에서는 `Tab`·화살표·`Enter`·`Space`
- 단축키(설정 탭에서 바꿈, 맥은 `Cmd`가 `Ctrl`): `Ctrl+K` 명령 팔레트, `Ctrl+Z`/`Ctrl+Shift+Z` 되돌리기·다시, `Ctrl+D` 복제, `Delete` 지우기, `Ctrl+C`/`Ctrl+V` 복사·붙이기, `F1` 도움말, `F2` 이름 바꾸기, `H` 숨기기, `Ctrl+G` 묶기, `Ctrl+S` 저장, `Esc` 선택 해제
- 창은 닫기 단추(맥은 `Cmd+Q`)로 끝낸다
- 설정·자동 저장·복구 파일 자리: 맥 `~/Library/Application Support/Prism`, 리눅스 `~/.config/prism`, Windows `%APPDATA%\Prism`, 웹은 브라우저 IndexedDB(사이트 데이터를 지우면 사라진다). `PRISM_HOME=<폴더>`로 바꾼다

### macOS (Apple Silicon)

```sh
xcode-select --install   # 처음 한 번
brew install cmake ninja rust molten-vk vulkan-loader vulkan-headers vulkan-validationlayers spirv-tools sdl3
cargo install naga-cli --version 31.0.1 --locked   # WGSL 셰이더를 SPIR-V로 바꾼다
cmake -S . -B build/mac -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$(brew --prefix)"
cmake --build build/mac

# Vulkan 로더가 MoltenVK와 검증 레이어를 찾게 한다(터미널을 새로 열면 다시)
export VK_DRIVER_FILES="$(brew --prefix)/etc/vulkan/icd.d/MoltenVK_icd.json"
export VK_LAYER_PATH="$(brew --prefix)/share/vulkan/explicit_layer.d"
export DYLD_FALLBACK_LIBRARY_PATH="$(brew --prefix)/lib"

./build/mac/engine/apps/viewer/prism_viewer
ctest --test-dir build/mac --output-on-failure   # 검사(삼각형·장면·화면 표시·뷰어·에디터 화면·커널·kit·도시)
```

에디터 화면 글꼴은 맥 기본 한글 글꼴(Apple SD Gothic Neo)을 쓴다. 다른 글꼴은 `PRISM_FONT=<.ttf 경로>`로 고른다.
화면 크기는 설정 탭의 `ui_scale`(바로 반영). 검증 레이어를 못 찾으면 뷰어는 검증 없이 그대로 뜬다. CI(`native.yml`의 macos 작업)가 Apple Silicon에서 같은 단계를 돈다.

### 빌드한 앱 시험판 (`prism_app`, 맥)

게임을 빌드했을 때의 모양을 미리 보는 앱이다. C++ 엔진이 3D 화면을 그리고, 그 위에 투명한 맥 웹뷰(WKWebView)가 HTML·CSS·JS로 만든 2D 화면을 겹친다. 창은 하나로 보인다.

```sh
./build/mac/engine/apps/app/prism_app                    # 실행 파일 옆 ui/index.html을 띄운다
./build/mac/engine/apps/app/prism_app --ui ~/my-ui/index.html
```

페이지에서는 `window.prism.call('viewer.camera.reset')`으로 에디터·MCP와 같은 엔진 명령을 부르고, `window.prism.on('frame', fn)`으로 FPS 같은 프레임 정보를 받는다(타입은 `engine/apps/app/ui/prism.d.ts`).
단추·입력 칸과 `data-prism-ui`가 붙은 요소만 마우스를 받고, 나머지 자리는 3D 화면이 받는다(끌어서 돌리기, 휠로 당기기).
투명 배경은 애플의 비공개 설정(`drawsBackground`)을 쓴다. 앞으로 macOS가 바뀌면 배경이 흰색이 될 수 있다. 윈도·리눅스는 아직 3D 화면만 뜬다.

### 웹 (크롬)

```sh
# Emscripten 4.0.10 이상(CI는 7.0.5)
git clone https://github.com/emscripten-core/emsdk.git ~/emsdk
~/emsdk/emsdk install 7.0.5 && ~/emsdk/emsdk activate 7.0.5 && source ~/emsdk/emsdk_env.sh
emcmake cmake -S . -B build/web -G Ninja -DCMAKE_BUILD_TYPE=Release
brew install --cask font-nanum-gothic   # 웹 에디터 화면의 한글 글꼴(OFL). 빌드가 찾아 wasm 옆에 넣는다
cmake --build build/web   # 다른 글꼴은 -DPRISM_WEB_FONT=<.ttf 경로>. 없으면 맥 기본 글꼴(크다)을 넣는다
python3 -m http.server 8080 --directory build/web/engine/apps/viewer
```

크롬에서 `http://localhost:8080`을 연다(WebGPU는 크롬 113 이상에서 기본으로 켜져 있다). 같은 C++ 코드가 캔버스에 같은 도시와 에디터 화면을 그린다.
웹에서는 아직 한글 입력기(조합)로 칸에 글자를 칠 수 없다(영문·숫자는 된다). 창 판은 된다.
페이지의 `window.prismModule`이 C++ 명령 API를 내보내고, `editor/native-bridge.ts`의 `registerNativeCommands`가 그 명령(`viewer.camera.get/set/reset`, `viewer.stats`)을 에디터 명령 등록부와 MCP 도구에 올린다.

### C++ MCP 서버 (`prism_mcp`)

같은 빌드에 화면 없는 에디터 코어 `prism_mcp`가 들어 있다. Claude Desktop이나 Claude Code의 MCP 설정에 실행 파일 경로를 넣으면,
에디터 명령(노드 만들기·지우기·복제·값 바꾸기, 실행 취소, 명령 찾기, 인스펙터, 플러그인 관리, 도움말 등 60여 개)이 같은 이름의 도구가 된다.

```sh
./build/mac/engine/apps/mcp/prism_mcp              # stdio MCP 서버 (localhost 전용, 네트워크 포트를 열지 않음)
./build/mac/engine/apps/mcp/prism_mcp --readonly   # AI는 읽기만
./build/mac/engine/apps/mcp/prism_mcp --docs       # 모든 명령 문서(마크다운)
```

AI가 바꾼 것은 사람과 같은 실행 취소 기록에 남는다(`edit_undo`). 새 C++ 플러그인은 `plugin.scaffold`(또는 `engine/plugins/_template` 복사)로 만든다.

### 리눅스, Windows

- 리눅스: `apt install ninja-build clang libvulkan-dev mesa-vulkan-drivers vulkan-validationlayers spirv-tools`, naga 설치 후 `cmake --preset native -DPRISM_FETCH_SDL3=ON && cmake --build --preset native`.
- Windows: Vulkan 헤더·로더(vcpkg `vulkan-headers vulkan-loader` 또는 LunarG SDK)와 naga를 깔고 `cmake -S . -B build/win -A x64 -DPRISM_FETCH_SDL3=ON` 후 `cmake --build build/win --config Release`. 그래픽 드라이버가 Vulkan을 지원해야 창이 뜬다.

## 게임에서 쓰기

지금까지의 코드는 그대로 동작한다. 아래는 고를 때만 켜진다.

```ts
import {createEngine} from './engine/kernel/index.js';
import {builtinPlugins} from './engine/plugins/index.js';
import {maybeOpenEditor} from './engine/editor/shell.js';

const engine = createEngine({plugins: builtinPlugins, host: {
  renderer, scene, camera: () => activeCamera,
  pipeline,                 // createGraphicsPipeline(...)의 반환값(측정·벤치용)
  bench,                    // {shots(), apply(shotId, 'day'|'dusk'|'night')} 벤치 카메라 자리
  floatingOrigin: false,    // true면 카메라를 따라 원점을 옮긴다(카메라가 scene 자식이어야 함)
}});
maybeOpenEditor(engine);    // 주소에 ?editor=1이 있을 때만 에디터를 연다(F2로 숨기기)
// requestAnimationFrame 안에서: engine.frame(now)
```

주소 옵션: `?editor=1` 에디터, `?bench=1` 벤치 바로 시작, `?color=srgb` 올바른 색 관리(팔레트 hex를 sRGB로 읽음), `?mat=prism` 엔진 BRDF(PrismMaterial)로 그리기, `?gallery=materials` 재질 구 갤러리, `?hdr=1` HDR 후처리(반정밀 렌더 타깃, 블룸, 톤매핑, 자동 노출, FXAA), `?tonemap=agx|aces|neutral|reinhard|none`, `?ev=1.5` 노출 보정, `?autoexp=1` 자동 노출, `?postview=hdr|bloom|luminance` 후처리 디버그 화면, `?ibl=1` 환경광(IBL), `?sky=1` 하늘 돔, `?taa=1` TAA(HDR 켰을 때), `?path=pbr` 엔진 렌더 경로 한꺼번에 켜기, `?lights=glow` 빛나는 메시에서 밤 조명 뽑기(`?mat=prism`과 함께).

## MCP로 에이전트 붙이기

1. `npm run mcp` (또는 `node mcp/server.mjs --read-only`). stderr에 토큰과 게임 주소에 붙일 값이 찍힌다.
2. 게임을 `?editor=1&mcpToken=<토큰>`으로 연다. 에디터가 `ws://127.0.0.1:7357`로 붙는다.
3. 에이전트 설정 예(Claude Code): `claude mcp add prism -- node /경로/mcp/server.mjs --token <고정 토큰>`

새 에디터(Electron, `editor-app/`)에 붙이기: 에이전트 설정을 `claude mcp add prism -- node /경로/mcp/server.mjs --token-file ~/.prism/mcp-token`으로 하고 에디터를 켜면,
에디터가 같은 토큰 파일을 읽어 붙는다(툴바에 "MCP 연결됨"). 도구는 C++ 엔진 명령 그대로이고 사람과 같은 되돌리기 기록에 쌓인다. 툴바의 "읽기만"을 누르면 바꾸는 도구가 막힌다.

서버는 127.0.0.1에서만 열고, 토큰과 Origin(localhost, 새 에디터의 `prism://app`)을 확인한다. 도구는 엔진 명령 그대로이고, 상태를 바꾼 도구는 `history_undo`로 되돌린다.

### 도구 목록

| 플러그인 | 도구 |
|---|---|
| 커널 | `history_undo`, `history_redo`, `history_list`, `profiler_get` 등 커널 명령 |
| prism.gfx | `gfx_getEffects`, `gfx_setEffects`, `gfx_setQuality`, `gfx_setColorMode`, `gfx_metrics`, `gfx_furnace`(BRDF 백색로 검사), `gfx_getPost`, `gfx_setPost`(톤매핑·노출·블룸·FXAA·TAA) |
| prism.material | `material_list`, `material_get`, `material_set`, `material_reset`, `material_apply`, `material_debugView`, `material_status` |
| prism.render | `render_getPath`, `render_setPath`(classic, pbr: 품질 프로필에 맞춰 효과를 한꺼번에 켜고 끈다) |
| prism.lights | `lights_status`, `lights_list`, `lights_add`, `lights_clear`, `lights_fromGlow`(빛나는 메시에서 광원 뽑기), `lights_setNight`(밤 배율 자동·수동) |
| prism.env | `env_get`, `env_set`, `env_rebuild`, `env_probe`(한 방향의 조도·사전 필터 휘도) |
| prism.scene | `scene_list`, `scene_get`, `object_create`, `object_transform`, `object_setVisible`, `object_delete`, `camera_get`, `camera_set`, `render_screenshot` |
| prism.world | `world_origin`, `world_toCell`, `world_setRebaseThreshold` |
| prism.bench | `bench_run`, `bench_status`, `bench_result`, `bench_compare` |

정확한 목록과 입력 스키마는 MCP `tools/list`가 돌려준다(명령에서 자동으로 만든다). 각 플러그인의 `plugin.json`에도 적혀 있다.

## 렌더링: BRDF와 재질

- `gfx/glsl/brdf.ts`(GLSL)와 `gfx/brdf.ts`(CPU)는 같은 식이다: GGX 분포, 높이 상관 Smith 가시성, Schlick 프레넬, Lambert 디퓨즈, DFG LUT를 쓴 다중 산란 에너지 보정. 브라우저 테스트가 둘의 값을 비교한다.
- 재질은 팔레트 색마다 거칠기·금속도·반사율·발광을 정하는 표(`gfx/material-table.ts`)로 정한다. 지오메트리는 지금처럼 정점색으로 굽고, PrismMaterial이 정점색에서 팔레트 칸을 찾는다.
- 에디터의 "재질" 탭이나 `material_set`으로 값을 바꾸면 다시 굽지 않고 바로 화면이 바뀐다.

## 렌더링: HDR 후처리

`?hdr=1`이나 `gfx_setEffects {hdr: true}`로 켠다. 장면을 반정밀(HalfFloat) 타깃에 선형으로 그리고, 13탭 다운샘플과 텐트 업샘플 블룸 사슬(최대 6단), 로그 휘도 64→1 축소와 시간 적응 자동 노출, 톤매핑(ACES, AgX, Khronos PBR Neutral, Reinhard), sRGB 변환, FXAA 순서로 마친다. 톤매핑 함수는 `gfx/post/tonemap.ts`에 GLSL과 CPU 두 벌이 있고, 브라우저 테스트가 둘의 값을 맞춘다. 설정은 `gfx_setPost`로 바꾸고 되돌릴 수 있다. 기본은 꺼져 있어 기존 화면은 그대로다.

## 렌더링: TAA

HDR 경로에서 `?taa=1`이나 `gfx_setPost {taa: true}`로 켠다. 매 프레임 투영 행렬을 할턴(2,3) 8점으로 반 픽셀 안쪽만큼 흔들어 그리고, 깊이로 이전 프레임 위치를 되짚어 기록 버퍼(반정밀, 핑퐁)에서 캐트멀롬 5탭으로 읽는다. 3×3 이웃의 YCoCg 평균·분산 상자로 기록을 잘라 유령 자국을 줄이고, 움직임이 크면 기록 비중(`taaFeedback`, 기본 0.9)을 낮춘다. 크기가 바뀌거나 카메라가 순간 이동하면 기록을 버린다. 블룸·노출·톤매핑은 TAA가 끝난 버퍼에서 한다. 물체 움직임 벡터는 아직 없어서 움직이는 물체에는 약간 번짐이 남는다.

## 렌더링: 렌더 경로

`render_setPath {path: "pbr"}`나 `?path=pbr`로 엔진 BRDF, HDR 후처리, 환경광, 밤 조명, TAA를 한꺼번에 켠다. 품질 프로필에 따라 묶음이 다르다: desktop은 TAA와 밤 조명 1024개, mobile은 TAA 대신 FXAA와 밤 조명 256개, power는 classic과 같다. 프로필이 바뀌면 같은 경로로 다시 맞춘다. 묶음 전체가 되돌리기 한 번에 돌아간다(명령 안에서 부른 명령의 되돌리기를 커널이 하나로 묶는다). 기본 경로는 classic이라 게임 화면은 그대로다.

## 렌더링: 밤 조명

가로등 머리, 창문, 네온처럼 빛나는 정점색 메시를 3m 칸으로 묶어 칸마다 점광원 하나(무게중심, 평균 색)를 둔다(`lights_fromGlow`). 손으로 더할 수도 있다(`lights_add`). 광원은 최대 1024개이고, 월드 XZ 격자(기본 16m 칸, 한 축 최대 128칸)에 칸마다 16개까지 담아 텍스처 두 장으로 PrismMaterial에 넘긴다. 픽셀은 자기 칸의 광원만 돌아서 광원 수가 늘어도 비용이 칸당 16개로 묶인다. 칸이 넘치면 칸 중심에서 가깝고 밝은 것부터 남기고 빠진 수를 `lights_status`가 알려 준다. 감쇠는 반경에서 0이 되는 창 함수(UE4와 같은 꼴)다. 밤 배율은 자동이면 하늘·안개 밝기에서 정해서 낮에는 꺼지고 밤에는 켜진다(`lights_setNight`로 고정 가능). 그림자는 아직 없다.

## 렌더링: 환경광(IBL)

`?ibl=1`이나 `env_set {on: true}`로 켠다. 장면의 반구광·방향광·안개에서 해석적 하늘(`gfx/ibl/sky-model.ts`)을 만들고, 위·아래 반구 조도가 반구광 색과 같도록 크기를 맞춘다. 그래서 켜도 전체 밝기는 그대로고 방향에 따른 분포만 바뀐다. 해 원반은 방향광이 맡으므로 하늘에는 달무리만 넣는다.

- 디퓨즈: 하늘을 SH 9계수로 투영하고 코사인 합성곱한 조도(`gfx/ibl/sh.ts`).
- 스펙큘러: 팔면체 사상 아틀라스에 거칠기 6단계로 GGX 사전 필터(`gfx/ibl/prefilter.ts`)하고, DFG LUT와 곱한다(split-sum). 큐브맵·PMREM을 쓰지 않아 r128과 최신 three에서 같게 돈다.
- 광원이 바뀔 때만 CPU에서 다시 굽는다(시간은 `env_get`의 buildMs). `?sky=1`은 같은 하늘을 배경 돔으로 그려 반사와 배경이 맞는다.

## 검사

`npm install && npm run check` (타입 검사, 테스트, plugin.json 일치).
