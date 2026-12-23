#!/bin/bash
# 문서(docs/guide/performance.md)에 넣을 측정을 한 번에 돌린다. 다른 프로그램을 끄고 조용할 때 돌린다.
#   tools/bench/run.sh [결과 폴더]
# GPU를 여럿이 나눠 쓰면 PRISM_GPU_LOCK에 자물쇠 명령을 준다 (prism_render마다 앞에 붙는다).
set -euo pipefail
cd "$(dirname "$0")/../.."
out="${1:-bench-results/$(date +%Y%m%d-%H%M)}"
[ -x build/native-release/engine/apps/viewer/prism_render ] || { echo "먼저 빌드: cmake --preset native-release && cmake --build --preset native-release" >&2; exit 1; }
mkdir -p "$out"
uptime | tee "$out/uptime.txt"
python3 tools/bench/city_bench.py --sizes "${SIZES:-400,1000,2000,4000}" --repeat "${REPEAT:-2}" --jitter --out "$out/city" | tee "$out/city.md"
uptime | tee -a "$out/uptime.txt"
