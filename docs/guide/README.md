# Prism Engine 문서

처음 화면([README](../../README.md))은 엔진을 쓰는 사람이 보는 모습만 담는다. 기술 내용은 여기에 있다.

| 문서 | 내용 |
|---|---|
| [빌드하고 실행하기](build.md) | macOS·리눅스·Windows·웹(크롬) 빌드, C++ MCP 서버 `prism_mcp` |
| [에디터 쓰는 법](editor.md) | 3D 뷰 조작, 단축키, 패널, 가져오기·내보내기, 광원·하늘·레이트레이싱, 도시·지형, 월드 셀, 물리·애니메이션·소리·길 찾기, 성능 도구 |
| [새 에디터 (Electron)](../../editor-app/README.md) | Unity식 화면의 새 에디터, 실행법과 들어 있는 창 |
| [게임 코드용 API](../api/README.md) | 게임 코드에서 엔진 명령 부르기(TS·C++·C), 그리기 방식(래스터·레이트레이싱·경로 추적), [명령 목록](../api/commands.md) |
| [MCP로 AI 에이전트 붙이기](mcp.md) | 켜진 에디터에 AI 붙이기, 도구 목록 |
| [GPU 층 (RHI)](gpu.md) | 그리기·계산 셰이더·3D 텍스처·간접 그리기, 바인딩 규칙 |
| [렌더링 (TS 판)](rendering.md) | BRDF·HDR·TAA·밤 조명·환경광 세부 |
| [TS 판 구조와 게임에서 쓰기](ts-engine.md) | 폴더 역할, 게임에 넣는 코드와 주소 옵션, 검사 |
| [멈춘 TS 기능 패치](../ts-reference/) | C++로 옮길 때 참고하는 패치 |
| [작업 규칙](../../CLAUDE.md) · [기여 절차](../../CONTRIBUTING.md) | 플러그인·명령 층·PR 규칙 |
