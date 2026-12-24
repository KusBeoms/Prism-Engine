# MCP에서 쓰는 법

1. 설정: `game_settings_set {name: "별 모으기", version: "1.0.0", scene: "마당"}`
2. 부탁: `game_export {targets: ["mac-arm64", "web"]}`. 에디터에 내보내기 창이 열린다
3. 사람이 폴더를 고르고 시작하면 `game_export_status`가 `running`에서 `done`(만든 파일 이름과 주의할 점)이나 `failed`(까닭)로 바뀐다

AI가 디스크 자리를 고르거나 시작할 수는 없다. 에디터 없이 도는 `prism_mcp`에서는 부탁이 `asked`에 머문다. 그때는 사람이 `tools/export-game.mjs`를 쓴다.
