<div align="center">

# Prism Engine

**넓은 오픈월드와 촘촘한 도시를 만드는 엔진.**<br>
사람은 에디터로, AI는 MCP로 같은 장면을 함께 고친다.

[![native](https://github.com/kusbeoms/prism-engine/actions/workflows/native.yml/badge.svg)](https://github.com/kusbeoms/prism-engine/actions/workflows/native.yml)
[![web](https://github.com/kusbeoms/prism-engine/actions/workflows/web.yml/badge.svg)](https://github.com/kusbeoms/prism-engine/actions/workflows/web.yml)
[![check](https://github.com/kusbeoms/prism-engine/actions/workflows/check.yml/badge.svg)](https://github.com/kusbeoms/prism-engine/actions/workflows/check.yml)
![license](https://img.shields.io/badge/license-MIT-blue)

<img src="docs/media/city.jpg" alt="Prism Engine으로 그린 절차 생성 도시" width="100%">

<sub>엔진이 직접 그린 표본 도시. 건물·도로 타일은 <a href="https://github.com/KenneyNL/Starter-Kit-City-Builder">Kenney City Builder</a>(CC0)</sub>

</div>

## 한눈에

| | 할 수 있는 것 |
|:-:|---|
| 🏙️ | 도로를 그으면 교차로가 저절로 생기고 구역 규칙대로 건물이 서는 **도시 도구**, 지형 붓, OSM·GeoJSON 가져오기 |
| 🧭 | 256 m **셀 단위 월드**: 카메라 둘레만 올리고, 멀리는 합친 메시·임포스터로 그린다 |
| 💡 | 해·달이 도는 물리 하늘, 구름·안개, 단계 그림자, 프로브 GI, **소프트웨어 레이트레이싱** |
| 🤖 | 에디터 명령이 그대로 **MCP 도구**: AI가 고친 것도 사람과 같은 되돌리기 기록에 |
| 🧱 | 물리 돌려 보기, 뼈대 애니메이션 타임라인, 3D 소리, 길 찾기·군중 미리 돌리기 |
| 🖼️ | 게임의 2D 화면은 **HTML·CSS·JS**로: 3D 화면 위에 투명 웹뷰를 겹친다(시험판, 지금은 맥) |
| 🎨 | Hugging Face의 CC0 **재질 라이브러리**(873개)를 미리 보고 한 번 눌러 받기 |

## 에디터: 익숙한 자리, 빠른 손

<img src="docs/media/editor-tour.gif" alt="새 에디터 화면을 차례로 보여 주는 움직이는 그림" width="100%">

- **Unity식 배치**: 위 메뉴·툴바, 왼쪽 아웃라이너, 가운데 3D 뷰, 오른쪽 인스펙터, 아래 에셋·기록. 탭은 끌어서 옮긴다.
- **명령 찾기 `Ctrl+K`**: 메뉴를 몰라도 이름으로 찾아 바로 실행한다. 입력이 필요한 명령은 칸이 같이 뜬다.
- **노드 수십만 개도 매끈하게**: 아웃라이너는 보이는 줄만 그린다(노드 13만 개에서 화면 줄 42개).
- **키보드로 빠르게**: `G`·`R`·`S` 다음 축과 숫자, 표면에 붙여 끌기, 꼭짓점에 붙이기, 숫자 칸에 식(`2*3`, `+5`) 넣기.
- 에디터 화면은 HTML·CSS·TypeScript(Electron)라 웹 기술로 고치고 늘리기 쉽다. 브라우저 판도 같은 코드라 설치 없이 크롬에서 연다.
- 엔진 창 안에는 성능·알림 같은 디버그 화면만 겹쳐 그려, 게임 화면을 가리지 않는다.

## 사람과 AI가 한 장면을 같이 고친다

<img src="docs/media/one-command-layer.svg" alt="에디터와 MCP 도구가 같은 명령을 거쳐 엔진 플러그인을 바꾸는 흐름도" width="100%">

에디터 단추 하나, 인스펙터 칸 하나가 모두 이름과 입력 스키마를 가진 **명령**이다. MCP 서버는 그 명령을 같은 이름의 도구로 내놓는다.
그래서 Claude 같은 AI에게 "가로등을 모두 3000 K로 바꿔 줘"라고 하면 사람이 누르는 것과 똑같은 명령이 돌고, 마음에 들지 않으면 `Ctrl+Z` 한 번이면 된다.
서버는 내 컴퓨터(localhost)에서만 열리고, 툴바의 **읽기만**을 누르면 AI는 보기만 한다.

## 레이트레이싱: 특별한 그래픽 카드 없이

<img src="docs/media/raytracing.gif" alt="레이트레이싱을 끄고 켜고 경로 추적 레퍼런스와 견주는 움직이는 그림" width="100%">

광선 추적을 하드웨어 RT 코어 없이 셰이더로 직접 한다. 그래서 **맥(Apple Silicon)·윈도·리눅스·크롬에서 같은 셰이더**가 같은 그림을 낸다.
광선 그림자(해 크기만큼 부드러운 가장자리), 건물이 비치는 반사, 화소마다 광선을 쏘는 픽셀 GI(지붕 밑·골목의 어둠과 튕긴 빛)를 켜고 끈다.
카메라를 멈추면 표본을 쌓는 **경로 추적 레퍼런스**로 바꿔 "정답"과 바로 견줄 수 있다.

## 도시와 월드

<img src="docs/media/editor-imgui.jpg" alt="에디터에서 도시를 편집하는 화면" width="100%">

도로·구역 규칙(층수·쓰임·밀도)을 정하면 건물이 채워지고, 손으로 고친 건물은 다시 생성해도 남는다.
월드는 셀마다 저장해서 한 셀만 고치면 그 셀만 다시 쓴다. 성능 탭에서 프레임 시간·메모리 예산을 막대로 보고, 비행 기록으로 가장 느린 자리를 찾는다.

## 한 벌의 코드, 네 곳에서

<img src="docs/media/one-code-everywhere.svg" alt="C++ 엔진 한 벌이 Windows·Linux·macOS·크롬·Electron 에디터에서 도는 그림" width="100%">

## 기존 엔진과 다른 점

| Prism이 고른 길 | 쓰는 사람이 느끼는 것 |
|---|---|
| 에디터의 모든 편집이 MCP 도구와 같은 명령 | AI 연결이 덧붙인 기능이 아니라 기본. AI가 한 일도 기록에 남고 되돌려진다 |
| 레이트레이싱을 하드웨어 확장 없이 소프트웨어로 | RT 코어가 없는 맥·노트북·브라우저에서도 같은 기능을 켜 본다 |
| 도시 생성기와 셀 스트리밍이 엔진에 들어 있음 | 넓은 도시를 처음부터 만들거나 지도 자료로 바로 시작한다 |
| 에디터 화면이 HTML·CSS·TypeScript | 웹을 아는 사람이면 창을 고치고 새 패널을 붙인다 |
| 기능마다 플러그인, 한 프로세스 | 필요한 기능만 넣는다. 나누어도 느려지지 않게 메모리를 함께 쓴다 |
| MIT 라이선스, 엔진 코드 C++23 한 벌 | 로열티 없이 쓰고 고친다 |

> 다른 엔진들은 훨씬 넓은 생태계와 오래 다듬은 도구를 가졌다. Prism은 아직 젊은 엔진이고, 넓은 도시와 사람·AI 공동 편집에 집중한다.

## 시작하기

1. [빌드하고 실행하기](docs/guide/build.md)를 따라 엔진을 빌드한다(맥은 Homebrew, 웹은 Emscripten).
2. 웹 엔진을 빌드한 뒤 [editor-app](editor-app/README.md)에서 새 에디터를 띄운다.
3. AI를 붙이려면 [MCP 연결](docs/guide/mcp.md)의 명령 한 줄을 에이전트 설정에 넣는다.
4. 게임 코드에서 엔진을 다루려면 [게임 코드용 API](docs/api/README.md)를 본다.

모든 기술 문서는 [docs/guide](docs/guide/README.md)에 있다. 단축키와 패널은 [에디터 쓰는 법](docs/guide/editor.md)에서 찾는다.

## 사양

실제 GPU에서 잰 프레임 시간은 아직 없다. ✅는 코드·CI로 확인한 값, ≈는 추정이다.

| | 최소 | 권장 |
|---|---|---|
| 운영체제 | ≈ Windows 10 64비트 · Ubuntu 22.04 · macOS 13 (Apple Silicon) | ≈ Windows 11 · Ubuntu 24.04 · macOS 15 (CI는 Windows Server 2025·Ubuntu 24.04·macOS 15에서 돈다 ✅) |
| CPU | ≈ 4코어 x86-64 · Apple M1 | ≈ 8코어 이상 · Apple M2 Pro 이상 |
| 그래픽 API | ✅ Vulkan 1.3 드라이버 (맥은 MoltenVK). RT 코어 필요 없음 | ✅ Vulkan 1.3 |
| GPU | ≈ 내장 그래픽, 레이트레이싱 끔 | ≈ GeForce RTX 3060 · Radeon RX 6600 · Apple M2 Pro급, 레이트레이싱 켬 |
| 메모리 | ≈ 8 GB | ≈ 16 GB 이상 (셀 하나 기본 예산 256 MB ✅) |
| 저장 공간 | ≈ 2 GB (소스 14 MB와 빌드·도구) | ≈ 10 GB (가져온 에셋·재질 라이브러리 포함) |
| 브라우저 | ✅ 크롬 113 이상 (WebGPU). 품질 `web`은 레이트레이싱 끔 | ✅ 최신 크롬, 품질 `high`면 레이트레이싱 켬 |
| 빌드 도구 | ✅ CMake 3.25, Ninja, clang 18 · gcc 13 · MSVC, naga 31, Emscripten 4.0.10 | ✅ Node 22 (에디터), Emscripten 7.0.5 (CI 판) |

<div align="center"><sub>MIT · <a href="CONTRIBUTING.md">기여 절차</a> · <a href="CLAUDE.md">작업 규칙</a> · 도시 타일은 Kenney(CC0) · 재질은 Poly Haven(CC0)</sub></div>
