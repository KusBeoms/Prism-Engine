# MCP에서 쓰는 법

- 지금 서버와 방: `net_info` (`phase`가 off·opening·host·guest, `peers`가 다른 사람, 끊긴 까닭은 `error`), `net_server_get`
- 느린 연결 흉내: `net_sim_set {latency: 100, loss: 2}` (들어오는 쪽만, 저장하지 않음)
- 게임 서버를 정하는 `net.server.set`은 사람 전용이라 도구로 나오지 않는다. 스크립트에서 온라인을 쓰는 법은 `prism-game.d.ts`의 `net`
