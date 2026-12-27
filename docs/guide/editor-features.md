# 에디터에 기능 더하기 (UI API)

에디터 화면은 기능마다 폴더 하나로 나뉜다. 폴더를 두면 빌드가 찾아 붙이고, 지우면 빠진다. 등록하는 곳이 따로 없다.

| 자리 | 언제 |
|---|---|
| `editor-app/src/features/<이름>/index.ts` | 엔진에 들어 있는 기능의 화면 |
| `engine/plugins/<이름>/editor/index.ts` | C++ 플러그인의 화면 |

## 가장 짧은 기능

명령 이름 앞부분만 적으면 상태 값과 명령 칸이 있는 창이 된다. 칸은 엔진 명령 스키마에서 나오므로 MCP 도구와 늘 같다.

```ts
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';

export default defineFeature({
  id: 'acme.trees', api: EDITOR_API,
  panels: [commandPanel({id: 'acme.trees', title: '나무', prefixes: ['trees.'], status: ['trees.info']})],
});
```

`plugin.scaffold`로 플러그인을 만들면 이 파일이 함께 생긴다.
화면 코드를 두지 않은 플러그인도 명령 스키마에 `x-panel`이 있으면 창 메뉴에 저절로 만든 창이 나온다.

## 선언할 수 있는 것

| 칸 | 내용 |
|---|---|
| `panels` | 창. `commandPanel(...)`이거나 직접 그린 `{id, title, create(app)}`. `places`로 작업 공간의 자리(`right`·`bottom`·`center`)를 정한다 |
| `panels`의 `dock: 'right'`, `when(app)` | 모든 작업 공간의 오른쪽 묶음 맨 뒤 탭으로 두기, 이 판에 창이 있는지(예: 터미널은 Electron에만) |
| `workspaces` | 위 띠의 작업 공간 탭 |
| `menus` | 메뉴 한 칸. `command`(엔진 명령), `panel`(창 열기), `action` 가운데 하나. `order`의 백의 자리가 같으면 한 묶음이다 |
| `titlebar(app)` | 위 띠 오른쪽의 상태 표시나 단추 |
| `activate(app)` | 엔진이 뜬 뒤 한 번. 창이 닫혀 있어도 도는 뒷일 |

예: 물 기능은 창 하나와 만들기 메뉴 한 칸을 낸다([water/index.ts](../../editor-app/src/features/water/index.ts)).

## 창을 직접 그리기

`create(app)`은 `{element, dispose?}`를 돌려준다. `app`이 에디터에 닿는 길 전부다.

- `app.engine()`: 엔진. 뜨기 전에는 null. `tryCall(명령, 인자)`로만 상태를 바꾼다
- `app.topics`: 바뀜 알림. `subscribe(app, ['nodes', 'selection'], 다시그리기)`를 쓰고 `dispose`에서 끊는다
- `app.run`, `app.notify`, `app.showPanel`, `app.syncFiles`

그리는 도구도 `@prism/editor`에 있다: `controlRows`(명령 칸 막대·숫자·고르기), `nodePanel`(노드 컴포넌트 하나를 다루는 창), `kvTable`, `buildForm`, `viewFrame`·`fit`(그림 창), `openContextMenu`, `icon`, `h`.

## 지킬 것

- 기능은 `@prism/editor`, 자기 폴더 안의 파일, npm 패키지만 가져다 쓴다. 다른 기능과는 엔진 명령과 토픽으로만 이어진다. `tests/features.test.ts`가 막는다
- 창 `id`는 사용자의 배치 파일에 남는다. 정한 뒤에는 바꾸지 않는다
- `@prism/editor`에서 내보낸 것의 모양을 예전 기능과 맞지 않게 바꾸면 `EDITOR_API`를 올린다. 판이 다른 기능은 붙이지 않고 까닭을 알린다
- 한 기능이나 창이 실패해도 그것만 빠지고 나머지 에디터는 뜬다

확인: `cd editor-app && npm run check`, 그리고 `node tools/check-ui-coverage.mjs`(명령마다 사람이 부를 자리가 있는지).
