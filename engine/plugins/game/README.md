# game 플러그인 (앱으로 내보내기)

내보낼 게임의 설정을 들고 있고, AI가 내보내기를 부탁하는 길을 연다. 쓰는 법은 [앱으로 내보내기](../../../docs/guide/export.md).

| 명령 | 하는 일 |
|---|---|
| `game.settings.get` | 이름, 앱 id, 버전, 첫 씬, 창 크기, 전체 화면, 아이콘 |
| `game.settings.set` | 준 칸만 바꾼다 (되돌리기 됨). 프로젝트 파일의 `project.json` `"game"` 칸에 저장된다 |
| `game.export` | 내보내기를 부탁한다. 에디터가 창을 열고, 폴더를 고르고 시작하는 것은 사람이다 |
| `game.export.status` | `none` `asked` `running` `done` `failed` `cancelled`와 안내 글 |
| `game.settings.put`, `game.export.report` | 되돌리기와 에디터가 쓰는 날것 (사람 전용) |

디스크에 앱을 쓰는 일은 엔진이 하지 않는다. `editor-app/src/export/`가 하고, 에디터 창(`editor/`)과 `tools/export-game.mjs`가 같이 쓴다.
