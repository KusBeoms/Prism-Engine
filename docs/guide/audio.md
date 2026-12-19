# 소리: 재질과 공간이 정하는 물리 소리

소리는 단계별로 바뀌는 중이다 ([소리 개편 계획](#단계)). 이 문서는 지금 들어간 것만 적는다.

## 재질 소리 값

모든 재질(.pmat)은 소리 값을 가진다. 값은 프리셋 하나에서 오고, 바꾼 칸만 재질 파일의 `acoustic`에 적힌다.

| 칸 | 뜻 | 단위 |
|---|---|---|
| `preset` | 기본값을 가져올 프리셋 (`audio.material.presets`로 목록) | 이름 |
| `absorption` | 흡음 계수. 잔향 길이와 반사 소리 색 | 0~1, 옥타브 7칸 (125, 250, 500, 1k, 2k, 4k, 8k Hz) |
| `scattering` | 반사가 흩어지는 정도 | 0~1 |
| `transmission_db` | 벽을 지날 때 줄어드는 크기. 비우면 밀도·두께로 질량 법칙 계산 | dB, 옥타브 7칸 |
| `density`, `young`, `poisson` | 부딪혔을 때 울리는 높이 | kg/m³, Pa, 비율 |
| `damping_alpha`, `damping_beta` | 울림이 줄어드는 빠르기 (레일리 감쇠 ½(α + βω²)) | 1/s, s |
| `hardness`, `roughness` | 부딪힘의 날카로움, 긁힘·굴림 잡음 | 0~1 |
| `thickness` | 질량 법칙 투과 계산에 쓰는 두께 | m |
| `impact_clips`, `scrape_clip`, `roll_clip` | 녹음(.wav). 있으면 합성 대신 쓴다 | 파일 경로 |

물체가 실제로 쓰는 소리 재질은 이 차례로 정한다.

1. 물리 몸체(body)의 `sound_material` (프리셋 이름이나 재질 id)
2. 메시 슬롯 0 재질의 `acoustic`
3. 재질 이름(한·영 낱말: 유리, wood, 벽돌 …)과 금속도로 짐작
4. `generic`

에디터: 새 에디터의 `소리` 창에서 `재질 소리 값 바꾸기`(프리셋 고르기, 칸 하나씩)와 `노드의 소리 재질`(어디서 왔는지)을 쓴다.

MCP·게임 코드: `audio.material.presets`, `audio.material.of {id}`, `audio.material.set {material, preset, …, reset}`,
또는 `material.set {id, acoustic:{…}}`. 둘 다 되돌릴 수 있다.

### 값의 출처

흡음 계수는 pyroomacoustics 재질 표(MIT)와 Resonance Audio 표(Apache-2.0)에서 옮겼고, 투과 손실은 질량 법칙으로 계산했다.
울림 감쇠 일부는 Sterling·Lin의 실제 물체 측정에서 시작했고 나머지는 추정이다. 프리셋마다 출처가
`audio.material.presets`의 `source`에 있고, 라이선스 문구는 [engine/third_party_notices/acoustics.md](../../engine/third_party_notices/acoustics.md)에 있다.

## 단계

1. 재질 소리 값 — 들어감
2. 부딪힘·긁힘·굴림 소리 (물리 접촉 → 모달 합성, 녹음이 있으면 녹음)
3. 공간 음향 (잔향, 초기 반사, 벽 너머 소리, 도플러, 머리 전달 함수)
4. 비·바람 소리 고리
