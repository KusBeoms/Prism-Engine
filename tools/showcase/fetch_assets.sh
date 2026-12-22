#!/usr/bin/env bash
# 실사 시연 장면 에셋을 받는다 (저장소에는 넣지 않는다, 약 1.3 GB).
#   tools/showcase/fetch_assets.sh [받을 폴더, 기본 ~/prism-showcase]
# 받는 것: github.com/mmp/pbrt-v4-scenes 의 bistro(Amazon Lumberyard Bistro, CC-BY 4.0)와
#          contemporary-bathroom(Mareck, Blend Swap, CC0). 출처는 docs/guide/showcase.md.
# 받은 뒤 pbrt 장면을 glTF로 바꾼다 (tools/showcase/pbrt2gltf.py).
set -euo pipefail
DIR="${1:-$HOME/prism-showcase}"
COMMIT=30cf4a0346ae5a80a2d7a530a3ef7d0fa4f70572
HERE="$(cd "$(dirname "$0")" && pwd)"
if [ ! -d "$DIR/.git" ]; then
  git clone --filter=blob:none --no-checkout https://github.com/mmp/pbrt-v4-scenes "$DIR"
fi
cd "$DIR"
git sparse-checkout init --no-cone
printf '/README.md\n/bistro/\n/contemporary-bathroom/\n' > .git/info/sparse-checkout
git checkout -q "$COMMIT"
python3 "$HERE/pbrt2gltf.py" contemporary-bathroom/contemporary-bathroom.pbrt contemporary-bathroom/bathroom.gltf \
  --glass real --skip light
python3 "$HERE/pbrt2gltf.py" bistro/bistro_vespa.pbrt bistro/bistro.gltf --glass real --sky-width 2048 --sky-clamp 1.0
echo "받음: $DIR"
