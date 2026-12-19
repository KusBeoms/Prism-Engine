"""재질 라이브러리 미리보기 만들기 (Prism Engine texlib).

Hugging Face 데이터셋(기본 kusbeoms/prism-material-library)의 material-index.jsonl을 읽어
재질마다 바탕색 그림(1K)을 받고, 256픽셀 정사각 JPG 미리보기를 만들어 데이터셋의 previews/<id>.jpg로 올린다.
에디터의 재질 라이브러리 패널은 이 그림을 미리보기로 쓰고, 없으면 1K 바탕색 그림을 대신 받는다.

미리보기는 CC0 재질 그림에서 직접 만든다 (Poly Haven 사이트의 썸네일·렌더는 CC0가 아니라 쓰지 않는다).

쓰는 법 (Windows 11 PowerShell, 자세한 것은 같은 폴더 README.md):
    py -m pip install --upgrade huggingface_hub pillow
    hf auth login                      # 쓰기(write) 권한 토큰
    py tools\\texlib\\make_previews.py   # --dry-run 이면 만들기만 하고 올리지 않는다
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

SAFE = re.compile(r"^[A-Za-z0-9_.\-]+(/[A-Za-z0-9_.\-]+)*$")


def main() -> int:
    try:
        from huggingface_hub import HfApi, hf_hub_download
        from PIL import Image
    except ImportError:
        print("먼저 설치하세요:  py -m pip install --upgrade huggingface_hub pillow")
        return 1

    ap = argparse.ArgumentParser(description="재질 라이브러리 미리보기 만들기")
    ap.add_argument("--repo", default="kusbeoms/prism-material-library", help="데이터셋 (주인/이름)")
    ap.add_argument("--size", type=int, default=256, help="미리보기 한 변 (픽셀)")
    ap.add_argument("--out", default="texlib-previews", help="미리보기를 만들 폴더")
    ap.add_argument("--workers", type=int, default=8, help="동시에 받을 수")
    ap.add_argument("--force", action="store_true", help="데이터셋에 이미 있는 미리보기도 다시 만든다")
    ap.add_argument("--dry-run", action="store_true", help="만들기만 하고 올리지 않는다")
    args = ap.parse_args()

    api = HfApi()
    if not args.dry_run:
        try:
            who = api.whoami()["name"]
        except Exception:
            print("Hugging Face에 로그인되어 있지 않아요. 먼저:  hf auth login  (write 권한 토큰)")
            return 1
        print(f"로그인: {who}")

    index_path = hf_hub_download(args.repo, "material-index.jsonl", repo_type="dataset")
    entries = []
    for line in Path(index_path).read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if not line:
            continue
        e = json.loads(line)
        base = (e.get("textures", {}).get("baseColor") or [None])[0]
        mid = e.get("id", "")
        if base and SAFE.match(base) and SAFE.match(mid) and "/" not in mid and ".." not in base:
            entries.append((mid, base))
    print(f"재질 {len(entries)}개")

    existing = set()
    if not args.force:
        existing = {f for f in api.list_repo_files(args.repo, repo_type="dataset") if f.startswith("previews/")}
    todo = [(mid, base) for mid, base in entries if f"previews/{mid}.jpg" not in existing]
    print(f"만들 미리보기 {len(todo)}개 (이미 있는 것 {len(entries) - len(todo)}개)")
    if not todo:
        return 0

    out = Path(args.out) / "previews"
    out.mkdir(parents=True, exist_ok=True)

    def make(mid: str, base: str) -> str:
        dest = out / f"{mid}.jpg"
        if dest.exists():
            return mid
        src = hf_hub_download(args.repo, base, repo_type="dataset")
        with Image.open(src) as im:
            im = im.convert("RGB")
            side = min(im.size)  # 가운데를 정사각으로
            left, top = (im.width - side) // 2, (im.height - side) // 2
            im = im.crop((left, top, left + side, top + side)).resize((args.size, args.size), Image.LANCZOS)
            im.save(dest, "JPEG", quality=85, optimize=True)
        return mid

    failed = []
    with ThreadPoolExecutor(max_workers=max(1, args.workers)) as pool:
        jobs = {pool.submit(make, mid, base): mid for mid, base in todo}
        for i, job in enumerate(as_completed(jobs), 1):
            try:
                job.result()
            except Exception as exc:  # 하나가 실패해도 나머지는 계속
                failed.append(jobs[job])
                print(f"  실패 {jobs[job]}: {exc}")
            if i % 50 == 0 or i == len(todo):
                print(f"  {i}/{len(todo)}")
    if failed:
        print(f"실패 {len(failed)}개: 다시 돌리면 그것만 다시 만든다")

    if args.dry_run:
        print(f"올리지 않음 (--dry-run). 만든 그림: {out.resolve()}")
        return 0
    api.upload_folder(
        repo_id=args.repo,
        repo_type="dataset",
        folder_path=str(out),
        path_in_repo="previews",
        allow_patterns=["*.jpg"],
        commit_message=f"미리보기 {len(todo) - len(failed)}장 (256px, CC0 바탕색 그림에서 만듦)",
    )
    print(f"올림: https://huggingface.co/datasets/{args.repo}/tree/main/previews")
    return 0 if not failed else 2


if __name__ == "__main__":
    sys.exit(main())
