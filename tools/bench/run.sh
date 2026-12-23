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
# 품질 단계와 4K (2 km 도시)
for size in 1920x1080 3840x2160; do
  for q in low medium high web; do
    printf '\n## %s %s\n' "$size" "$q"
    python3 tools/bench/city_bench.py --sizes "${MATRIX_SIZE:-2000}" --size "$size" --quality "$q" --out "$out/quality/$size-$q"
  done
done | tee "$out/quality.md"
uptime | tee -a "$out/uptime.txt"
# 시연 장면(욕실·파리 거리)의 4K와 광선 방식. 에셋이 있을 때만 (tools/showcase/fetch_assets.sh)
assets="${SHOWCASE:-$HOME/prism-showcase}"
if [ -d "$assets/bistro" ]; then
  python3 tools/bench/scene_bench.py --assets "$assets" --out "$out/scenes" | tee "$out/scenes.md"
else
  echo "시연 장면은 건너뜀: $assets 가 없다" | tee "$out/scenes.md"
fi
uptime | tee -a "$out/uptime.txt"
# 소리 CPU 시간 (GPU를 쓰지 않는다)
build/native-release/engine/tests/prism_audio_bench | tee "$out/audio.md"
uptime | tee -a "$out/uptime.txt"
# 브라우저 판: 웹 빌드와 playwright가 있을 때만
web=build/web/engine/apps/viewer
pw="${PLAYWRIGHT:-editor-app/node_modules/playwright}"
if [ -f "$web/prism_viewer.wasm" ] && [ -d "$pw" ]; then
  for size in ${WEB_SIZES:-400 1000 2000 4000}; do
    for q in web high; do
      ${PRISM_GPU_LOCK:-} node tools/bench/web_bench.mjs --sizes "$size" --quality "$q" --playwright "$pw" --out "$out/web/$size-$q"
    done
  done | tee "$out/web.md"
else
  echo "브라우저 판은 건너뜀: 웹 빌드($web)나 playwright($pw)가 없다" | tee "$out/web.md"
fi
uptime | tee -a "$out/uptime.txt"
