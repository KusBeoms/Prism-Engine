# Prism Engine

넓은 오픈월드와 촘촘한 도시를 만드는 엔진. 사람은 에디터로, AI는 MCP로 같은 장면을 함께 고칩니다.

![Prism Engine의 레이트레이싱으로 그린 파리 거리](docs/media/paris.jpg)

## 도시와 월드

- 도로를 그으면 교차로가 생기고, 구역 규칙대로 건물 배치
- 손으로 고친 건물은 다시 생성해도 유지
- 지형 붓, OSM·GeoJSON 지도 가져오기
- 256 m 셀 단위로 카메라 둘레만 불러오기

## 빛과 자연

- 해·달이 도는 하늘, 구름, 안개, 비, 눈, 번개
- 별, 은하수, 무지개, 오로라
- 바다, 호수, 강, 폭포
- 불, 연기, 폭발
- 머리카락과 얇은 천이 비치는 반투명 재질
- 레이트레이싱: 그림자, 반사, 간접광. 하드웨어 가속을 쓰고, RT 코어가 없어도 동작

![레이트레이싱 끄기, 켜기, 경로 추적 비교](docs/media/raytracing.gif)

## 에디터

- 아웃라이너, 3D 뷰, 인스펙터, 에셋을 갖춘 Unity식 배치
- Ctrl+K로 모든 명령 찾기
- 부품이 만 개인 건물에서도 끊김 없이 부품 옮기기
- 물리, 애니메이션, 3D 소리, 길 찾기
- 게임 2D 화면을 HTML·CSS·TS로 제작
- TypeScript로 게임을 만들어 맥·윈도우·리눅스·브라우저 앱으로 내보내기
- 온라인 방, 탈것과 래그돌, 세이브, 화면 나누기까지 갖춘 게임 기능
- 설치 없이 크롬에서 여는 브라우저 판

![에디터 둘러보기](docs/media/editor-tour.gif)

## AI와 함께 편집

에디터의 명령이 그대로 MCP 도구입니다. 모델 파일도 경로만 알려 주면 AI가 가져옵니다. AI가 고친 것도 Ctrl+Z로 되돌립니다.

```sh
# 맥 기본 설치 경로
claude mcp add --scope user prism -- node "/Applications/Prism Engine.app/Contents/Resources/mcp/server.mjs" --token-file ~/.prism/mcp-token
```

- 명령 대신 툴바의 **AI** 표시를 눌러 단추로 추가: Claude Code, Codex, Claude 데스크톱, Cursor, VS Code, Gemini 등
- 오른쪽 **터미널** 탭에서 AI CLI를 프로젝트 폴더에 바로 띄우기
- 내 컴퓨터(localhost)에서만 연결
- 툴바의 **읽기만**을 누르면 AI는 보기만 가능

## 시작하기

1. [엔진 빌드](docs/guide/build.md)
2. [에디터 실행](editor-app/README.md)
3. [AI 연결](docs/guide/mcp.md)

게임 코드에서 쓰려면 [API 문서](docs/api/README.md)를 보세요.

## 단축키

| 키 | 동작 |
|---|---|
| Ctrl+K | 명령 찾기 |
| G / R / S | 이동 / 회전 / 크기 |
| F | 고른 것 보기 |
| Tab | 점·선·면 편집 |
| Ctrl+D | 복제 |
| Ctrl+G | 묶기 |
| Ctrl+Z / Ctrl+Shift+Z | 되돌리기 / 다시 하기 |
| Ctrl+S | 저장 |

맥은 Ctrl 대신 Cmd. 전체 목록은 [에디터 쓰는 법](docs/guide/editor.md)에 있습니다.

## 권장 사양

실제 GPU로 잰 값이 아닌 추정치입니다.

| 항목 | 최소 | 권장 |
|---|---|---|
| OS | Windows 10, Ubuntu 22.04, macOS 13 | Windows 11, Ubuntu 24.04, macOS 15 |
| CPU | 4코어, Apple M1 | 8코어, Apple M2 Pro |
| GPU | Vulkan 1.3 지원 내장 그래픽 | RTX 3060, RX 6600, Apple M2 Pro |
| 메모리 | 8GB | 16GB |
| 저장 공간 | 2GB | 10GB |
| 브라우저 | 크롬 113 (WebGPU) | 최신 크롬 |

## 라이선스

[MIT](LICENSE). 도시 타일은 [Kenney](https://github.com/KenneyNL/Starter-Kit-City-Builder)(CC0), 재질은 Poly Haven(CC0).

사진 속 파리 거리는 [Amazon Lumberyard Bistro](http://developer.nvidia.com/orca/amazon-lumberyard-bistro)(ORCA, Amazon Lumberyard, 2017, [CC-BY 4.0](https://creativecommons.org/licenses/by/4.0/))를 glTF로 바꾸어 그렸습니다. 만드는 법은 [실사 시연 장면](docs/guide/showcase.md)에 있습니다.

기술 문서: [docs/guide](docs/guide/README.md) · 기여: [CONTRIBUTING.md](CONTRIBUTING.md)
