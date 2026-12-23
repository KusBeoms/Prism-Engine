#!/usr/bin/env python3
"""시연 장면(욕실·파리 거리)의 프레임 시간을 해상도·품질 단계·그리기 방식별로 잰다.

  python3 tools/bench/scene_bench.py --assets ~/prism-showcase [--only bathroom] [--sizes 1920x1080,3840x2160]
      [--rays raytracing,path_tracing] [--out bench-results/scenes] [--wrap <GPU 자물쇠 같은 앞 명령>]

에셋은 tools/showcase/fetch_assets.sh가 받는다(읽기만 한다). 장면마다 첫 카메라로 잰다.
래스터는 네 품질 단계를 40프레임씩, 광선 방식은 high로 --ray-frames 프레임씩. 표는 stdout, 원본은 <out>/<장면>-<크기>-*.json.
"""
import argparse
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "showcase"))
import build_scenes  # noqa: E402
import city_bench  # noqa: E402


def script(scene, size, modes, quality, frames):
    w, h = map(int, size.split("x"))
    cam = scene["cameras"][0]
    cmds = list(scene["commands"]) + [
        {"command": "render.settings", "args": scene["settings"]}, {"frames": 2},
        {"command": "render.settings", "args": build_scenes.MODES["raster"]},
        {"command": "probe.bake", "args": {}}, {"frames": 60},  # 프로브를 굽는 동안은 느리다. 다 굽고 잰다
        {"command": "viewer.camera.set", "args": {k: cam[k] for k in ("target", "eye", "fov")}}, {"frames": 30}]
    for mode in modes:
        cmds.append({"command": "render.settings", "args": build_scenes.MODES[mode]})
        for q in quality:
            cmds += [{"command": "render.quality", "args": {"profile": q}}, {"frames": 20 if mode == "raster" else 2},
                     {"measure": frames, "label": "%s %s" % (mode, q)}]
    return {"width": w, "height": h, "full_view": True, "commands": cmds}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--assets", required=True)
    ap.add_argument("--only", default="bathroom,bistro")
    ap.add_argument("--sizes", default="1920x1080,3840x2160")
    ap.add_argument("--rays", default="raytracing,path_tracing", help="함께 잴 광선 방식 (비우면 래스터만)")
    ap.add_argument("--ray-frames", type=int, default=3)
    ap.add_argument("--render", default=os.path.join(city_bench.ROOT, "build/native-release/engine/apps/viewer/prism_render"))
    ap.add_argument("--out", default=os.path.join(city_bench.ROOT, "bench-results/scenes"))
    ap.add_argument("--limit", type=int, default=1800, help="한 판에 쓸 수 있는 초")
    ap.add_argument("--wrap", default=os.environ.get("PRISM_GPU_LOCK", ""))
    a = ap.parse_args()
    a.render, a.assets = os.path.abspath(a.render), os.path.abspath(os.path.expanduser(a.assets))
    os.makedirs(a.out, exist_ok=True)
    print("| 장면 | 크기 | 방식·품질 | 프레임 가운데값 | 95% | GPU | GPU 버퍼·그림(MB) |\n|---|---|---|---:|---:|---:|---:|")
    for f in (build_scenes.bathroom, build_scenes.bistro):
        if f.__name__ not in a.only.split(","):
            continue
        for size in a.sizes.split(","):
            runs = [("raster", ["raster"], ["low", "medium", "high", "web"], 40)]
            runs += [(m, [m], ["high"], a.ray_frames) for m in a.rays.split(",") if m]
            for name, modes, quality, frames in runs:
                base = os.path.join(a.out, "%s-%s-%s" % (f.__name__, size, name))
                json.dump(script(f(a.assets), size, modes, quality, frames), open(base + ".script.json", "w"), ensure_ascii=False)
                rows, meta = city_bench.run(a, base + ".script.json", base + ".log")
                json.dump({"run": meta, "rows": rows}, open(base + ".json", "w"), ensure_ascii=False)
                print("%s: %s, 부하 %.1f → %.1f" % (base, meta["state"], meta["load_before"][0], meta["load_after"][0]), file=sys.stderr)
                got = [x for x in rows if "measure" in x]
                for x in got:
                    if x.get("gpu_error"):
                        print("| %s | %s | %s | 실패: %s | | | |" % (f.__name__, size, x["measure"], x["gpu_error"]), flush=True)
                        continue
                    print("| %s | %s | %s | %.1f | %.1f | %.1f | %s |" % (
                        f.__name__, size, x["measure"], x["frame_ms"]["median"], x["frame_ms"]["p95"],
                        x["perf.gpu"].get("total_ms") or 0, x["perf.memory"]["gpu"]["device"]["mb"]), flush=True)
                if len(got) < len(modes) * len(quality):
                    print("| %s | %s | %s | %s | | | |" % (f.__name__, size, name, meta["state"]), flush=True)


if __name__ == "__main__":
    main()
