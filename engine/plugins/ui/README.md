# ui 플러그인 (2D 화면)

게임의 메뉴·HUD 같은 2D 화면을 HTML·CSS·JS/TS로 만든다. 빌드한 앱(`prism_app`)은 3D 화면 위에 투명한 웹뷰로 이 화면을 겹친다.

| 명령 | 하는 일 |
|---|---|
| `ui.screen.list` | 화면 목록: 이름, 진입 파일(화면 폴더 안 상대 경로), 보이는지 |
| `ui.screen.add` | 화면을 더한다 (되돌리기 됨) |
| `ui.screen.remove` | 화면을 뺀다. 파일은 지우지 않는다 (되돌리기 됨) |
| `ui.screen.show` | 화면을 보이거나 숨긴다 (되돌리기 됨) |
| `ui.state.set` | 게임 상태 값(점수, 체력 등)을 넣는다. 되돌리기 기록 없음 |
| `ui.state.get` | 게임 상태 값을 읽는다 |
| `ui.get`, `ui.put` | 되돌리기용 날것 |

## 토픽 (엔진 안, 프레임 끝에 한 번에 전달)

- `ui.screen`: `{"name","entry","visible"}` 또는 `{"name","removed":true}` — 앱이 웹뷰에 그 화면을 띄우거나 숨긴다
- `ui.state`: `{"key","value"}` — 앱이 프레임마다 바뀐 값만 묶어 페이지에 한 번 보낸다

## 페이지에서

```ts
/// <reference path="<prism-engine>/engine/apps/app/ui/prism.d.ts" />
prism.on('state', (changed) => { if ('score' in changed) score.textContent = String(changed.score); });
await prism.call('viewer.camera.reset');     // 이름과 인자가 자동완성된다(엔진 API 타입)
```

게임 로직은 엔진(명령)에 두고, 페이지는 보여 주기와 입력만 맡는다.
