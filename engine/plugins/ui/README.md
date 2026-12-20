# ui 플러그인 (2D 화면)

게임의 메뉴·HUD 같은 2D 화면을 HTML·CSS·JS/TS로 만든다. 빌드한 앱(`prism_app`)은 3D 화면 위에 투명한 웹뷰로 이 화면을 겹친다.

| 명령 | 하는 일 |
|---|---|
| `ui.screen.list` | 화면 목록: 이름, 진입 파일(화면 폴더 안 상대 경로), 보이는지 |
| `ui.screen.add` | 화면을 더한다. `template`(기본 참)이면 진입 HTML·`style.css`·`app.ts`(와 바꾼 `app.js`)를 만든다 (되돌리기 됨) |
| `ui.screen.remove` | 화면을 뺀다. 파일은 지우지 않는다 (되돌리기 됨) |
| `ui.screen.show` | 화면을 보이거나 숨긴다 (되돌리기 됨) |
| `ui.state.set` | 게임 상태 값(점수, 체력 등)을 넣는다. 되돌리기 기록 없음 |
| `ui.state.get` | 게임 상태 값을 읽는다 |
| `ui.file.list`, `ui.file.get` | 화면 파일 목록과 글 |
| `ui.file.set` | 화면 파일을 쓴다 (html·css·ts·js·json·svg·txt·md, 512KB까지, 되돌리기 됨). 파일을 지우는 명령은 없다 |
| `ui.file.compiled` | 에디터가 `.ts`를 바꾼 `.js`를 넣는다 (사람 전용, 기록 없음) |
| `ui.root.set`, `ui.root.get` | 화면 폴더. 에디터는 씬 옆 `<씬>.assets/ui`로 정해 씬과 같이 저장한다 (`ui.root.set`은 사람 전용) |
| `ui.preview.capture`, `ui.preview.get` | 미리보기 그림: 요청을 남기면 에디터가 게임 화면 위에 그려 넣고, `get`이 PNG를 낸다 (MCP는 그림으로 받는다) |
| `ui.preview.pending`, `ui.preview.put` | 에디터가 그림 요청을 가져가고 돌려주는 길 (사람 전용) |
| `ui.get`, `ui.put` | 되돌리기용 날것 (파일 글까지) |

## 화면 폴더

```
<씬>.assets/ui/
  screens.json          # [{"name","entry","visible"}]
  hud/index.html        # 화면마다 폴더 하나
  hud/style.css
  hud/app.ts            # 고치는 원본
  hud/app.js            # 에디터가 바꾼 것 (앱 웹뷰가 읽는다)
```

빌드한 앱은 `prism_app --screens <씬>.assets/ui`로 이 폴더를 띄운다. 보이는 화면의 파일이 바뀌면(`ui.screen` 토픽에 `"changed":true`) 다시 읽는다.

## 토픽 (엔진 안, 프레임 끝에 한 번에 전달)

- `ui.screen`: `{"name","entry","visible"}`(파일이 바뀌었으면 `"changed":true`도) 또는 `{"name","removed":true}` — 앱이 웹뷰에 그 화면을 띄우거나 숨기거나 다시 읽는다
- `ui.state`: `{"key","value"}` — 앱이 프레임마다 바뀐 값만 묶어 페이지에 한 번 보낸다

## 페이지에서

```ts
/// <reference path="<prism-engine>/engine/apps/app/ui/prism.d.ts" />
prism.on('state', (changed) => { if ('score' in changed) score.textContent = String(changed.score); });
await prism.call('viewer.camera.reset');     // 이름과 인자가 자동완성된다(엔진 API 타입)
```

게임 로직은 엔진(명령)에 두고, 페이지는 보여 주기와 입력만 맡는다.
