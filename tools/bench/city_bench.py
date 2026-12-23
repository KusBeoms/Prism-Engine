#!/usr/bin/env python3
"""큰 도시 벤치마크: 도시를 여러 크기로 만들어 prism_render로 재고 표로 낸다.

  python3 tools/bench/city_bench.py [--sizes 400,1000,2000,4000] [--size 1920x1080] [--quality high]
      [--render build/native-release/engine/apps/viewer/prism_render] [--out bench-results/city] [--repeat 1]
      [--limit 1800] [--shots] [--jitter] [--wrap <GPU 자물쇠 같은 앞 명령>]

도시마다 따로 도는 프로세스라 앞 도시의 메모리가 섞이지 않는다. 스트리밍·컬링·합친 메시(LOD)를 켠다.
흔들리지 않는 값(삼각형·그리기 호출·셀 수·메모리)과 시간 값을 함께 적고, 재기 앞뒤의 부하(uptime)도 남긴다.
결과: <out>/<크기>.json(원본), <out>/summary.json, 표는 stdout.
"""
import argparse
import json
import os
import shlex
import signal
import struct
import subprocess
import sys
import time
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
import city_gen  # noqa: E402

FLY_FRAMES, FLY_STEP = 300, 2.0  # 프레임마다 2 m (60 fps면 120 m/s)


def views(size):
    far = min(2500, size)
    return [("street", {"target": [0, 8, 0], "yaw": 4, "pitch": 3, "distance": 60}),
            ("skyline", {"target": [0, 60, 0], "yaw": 30, "pitch": 12, "distance": min(900, size * 0.6)}),
            ("aerial", {"target": [0, 0, 0], "yaw": 30, "pitch": 35, "distance": far})]


def script(size, a, out):
    w, h = map(int, a.size.split("x"))
    cmds = [{"command": "settings.set", "args": {"world_streaming": True, "world_hlod": True, "culling": True,
                                                    "culling_occlusion": True, "budget_warn": False}},
            {"command": "render.quality", "args": {"profile": a.quality}},
            {"command": "render.settings", "args": {"sun_elevation": 45, "sun_azimuth": 140, "auto_exposure": False}},
            {"command": "city.put", "args": {"scene": "씬 1", "city": city_gen.city(size)}},
            {"command": "city.info", "args": {}},
            {"command": "world.hlod.build", "args": {}},
            {"command": "perf.gpu", "args": {}}]
    for name, cam in views(size):
        cmds += [{"command": "viewer.camera.set", "args": cam}, {"frames": 60}, {"measure": a.frames, "label": name}]
        if a.shots:
            cmds.append({"command": "view.screenshot", "args": {"path": os.path.join(out, "%d-%s.png" % (size, name)),
                                                                 "width": w, "height": h}})
    # 도시를 가로지르는 낮은 비행: 셀이 올라오고 LOD가 바뀌는 비용
    x0 = -min(size * 0.45, FLY_FRAMES * FLY_STEP / 2)
    x1 = x0 + min(size * 0.9, FLY_FRAMES * FLY_STEP)
    cam = {"yaw": 270, "pitch": 12, "distance": 80}
    cmds += [{"command": "viewer.camera.set", "args": dict(cam, target=[x0, 20, 0])}, {"frames": 60},
             {"measure": FLY_FRAMES, "label": "fly", "path": [dict(cam, target=[x0, 20, 0]), dict(cam, target=[x1, 20, 0])]}]
    # 순간 이동: 먼 구석으로 옮겨 셀이 다 올라올 때까지
    corner = size * 0.45
    cmds += [{"command": "viewer.camera.set", "args": {"target": [corner, 20, corner], "yaw": 45, "pitch": 15, "distance": 120}},
             {"measure": 60, "label": "jump"}]
    return {"width": w, "height": h, "full_view": True, "commands": cmds}


def run(a, script_path, log_path):
    """prism_render를 돌려 결과 줄들과 (끝난 꼴, 걸린 초, 앞뒤 부하)를 준다"""
    cmd = shlex.split(a.wrap) + [a.render, script_path]
    load0 = os.getloadavg()
    t0 = time.time()
    with open(log_path, "w") as log:
        # 새 묶음으로 띄워 시간이 넘으면 앞 명령(GPU 자물쇠)까지 함께 끝낸다. 자물쇠를 기다린 시간도 든다
        p = subprocess.Popen(cmd, cwd=ROOT, stdout=subprocess.PIPE, stderr=log, start_new_session=True)
        try:
            out, _ = p.communicate(timeout=a.limit)
            state = "ok" if p.returncode == 0 else "exit %d" % p.returncode
        except subprocess.TimeoutExpired:
            os.killpg(p.pid, signal.SIGTERM)
            out, _ = p.communicate()
            state = "timeout %ds" % a.limit
    rows = []
    for line in out.decode("utf-8", "replace").splitlines():
        try:
            rows.append(json.loads(line))
        except ValueError:
            pass
    return rows, {"state": state, "seconds": round(time.time() - t0, 1), "load_before": load0, "load_after": os.getloadavg()}


def digest(size, rows, meta):
    """원본 줄에서 표에 쓸 값만"""
    r = {"size": size, "run": meta, "views": {}}
    for x in rows:
        if x.get("command") == "city.info":
            i = x["result"]
            r["city"] = {k: i.get(k) for k in ("ok", "error", "buildings", "props", "roads", "junctions", "rejected", "cells", "ms") if k in i}
            r["build_total_ms"] = round(x["ms"], 1)
        elif x.get("command") == "world.hlod.build":
            r["hlod_ms"] = round(x["ms"], 1)
            r["hlod"] = {k: x["result"][k] for k in ("built", "source_triangles", "lod1_triangles", "lod2_triangles")}
        elif "measure" in x:
            st, mem = x["perf.stats"], x["perf.memory"]
            r["views"][x["measure"]] = {
                "frame_ms": x["frame_ms"], "update_ms": x["update_ms"], "scene_ms": x["scene_ms"],
                "gpu_ms": x["perf.gpu"].get("total_ms"),
                "gpu": {p["name"]: p["ms"] for p in x["perf.gpu"].get("passes", [])},
                "draws": st["draw_calls"], "triangles": st["vertices"] // 3, "culling": st["culling"],
                "streaming": st["streaming"], "uploaded": x["cells_uploaded"], "upload_ms": x["cells_upload_ms"],
                "device_mb": mem["gpu"]["device"]["mb"], "buffers": mem["gpu"]["device"]["buffers"]["count"],
                "city_mb": mem["gpu"]["city"]["mb"], "hlod_mb": mem["gpu"]["hlod"]["mb"],
                "process_mb": round(x["process_mb"]), "precision_mm": x["world.origin"]["precision_mm"]}
    return r


def table(results):
    print("\n| 도시 한 변 | 상태 | 건물 | 삼각형(원본) | 생성(초) | 합친 메시(초) | GPU 버퍼·그림(MB) | 프로세스(MB) |")
    print("|---|---|---:|---:|---:|---:|---:|---:|")
    for r in results:
        c, v = r.get("city", {}), r["views"].get("fly") or {}
        print("| %d m | %s | %s | %s | %.1f | %.1f | %s | %s |" % (
            r["size"], r["run"]["state"], c.get("buildings", "-"), r.get("hlod", {}).get("source_triangles", "-"),
            r.get("build_total_ms", 0) / 1000, r.get("hlod_ms", 0) / 1000, v.get("device_mb", "-"), v.get("process_mb", "-")))
    print("\n| 도시 한 변 | 보기 | 프레임 가운데값 | 95% | 최대 | 갱신(CPU) | GPU | 그리기 | 삼각형 | 올린 칸 | 올리기(ms) |")
    print("|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
    for r in results:
        for n, v in r["views"].items():
            f = v["frame_ms"]
            print("| %d m | %s | %.1f | %.1f | %.1f | %.1f | %.1f | %d | %d | %d | %.1f |" % (
                r["size"], n, f["median"], f["p95"], f["max"], v["update_ms"]["median"], v["gpu_ms"] or 0, v["draws"],
                v["triangles"], v["uploaded"], v["upload_ms"]))


def read_png(path):
    """RGBA8 PNG를 (가로, 세로, 화소 바이트)로 (image::write_png이 쓰는 꼴: 8비트, 알파 있거나 없거나)"""
    b = open(path, "rb").read()
    p, data, w, h, ch = 8, b"", 0, 0, 4
    while p < len(b):
        n, t = struct.unpack(">I4s", b[p:p + 8])
        d = b[p + 8:p + 8 + n]
        if t == b"IHDR":
            w, h, _, ct = struct.unpack(">IIBB", d[:10])
            ch = {2: 3, 6: 4}[ct]
        elif t == b"IDAT":
            data += d
        p += 12 + n
    raw, stride, out, prev = zlib.decompress(data), w * ch, [], bytearray(w * ch)
    for y in range(h):
        f = raw[y * (stride + 1)]
        row = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        if f:
            for i in range(stride):
                l = row[i - ch] if i >= ch else 0
                u, c = prev[i], prev[i - ch] if i >= ch else 0
                if f == 1: q = l
                elif f == 2: q = u
                elif f == 3: q = (l + u) >> 1
                else:
                    e = l + u - c
                    pa, pb, pc = abs(e - l), abs(e - u), abs(e - c)
                    q = l if pa <= pb and pa <= pc else u if pb <= pc else c
                row[i] = (row[i] + q) & 255
        out.append(bytes(row))
        prev = row
    return w, h, ch, b"".join(out)


def compare(a, b, step=8):
    """두 그림이 다른 화소의 비율(%)과 가장 큰 차이. step보다 크게 다른 것만 센다"""
    wa, ha, ca, da = read_png(a)
    wb, hb, cb, db = read_png(b)
    if (wa, ha, ca) != (wb, hb, cb):
        raise SystemExit("그림 크기가 다름: %s %s" % (a, b))
    bad = worst = 0
    if da != db:
        for i in range(0, len(da), ca):
            d = max(abs(da[i + k] - db[i + k]) for k in range(3))
            worst = max(worst, d)
            bad += d > step
    return round(100.0 * bad / (wa * ha), 3), worst


def jitter(a, out):
    """먼 곳의 떨림: 같은 400 m 도시를 원점과 먼 곳에 두고 같은 카메라로 찍어 화소로 견준다.
    카메라를 1 mm씩 옮기며 찍어, 가까운 곳에서 그 걸음이 바꾸는 화소보다 많이 바뀌면 떨린다고 본다."""
    dist = [0, 2000, 4000, 8000, 16000]
    rows = []
    for d in dist:
        cmds = [{"command": "settings.set", "args": {"world_hlod": False, "budget_warn": False, "world_load_radius": 100000}},
                {"command": "render.settings", "args": {"taa": False, "auto_exposure": False, "sun_elevation": 45, "fog": False,
                                                        "clouds": False}},
                {"command": "city.put", "args": {"scene": "씬 1", "city": city_gen.city(400, d)}}]
        shots = []
        for i in range(4):
            path = os.path.join(out, "jitter-%d-%d.png" % (d, i))
            shots.append(path)
            cmds += [{"command": "viewer.camera.set", "args": {"target": [d + 3 + i * 0.001, 3, d + 5], "yaw": 25, "pitch": 6, "distance": 12}},
                     {"frames": 40 if i == 0 else 1},
                     {"command": "view.screenshot", "args": {"path": path, "width": 960, "height": 540, "samples": 1}}]
        cmds.append({"command": "world.origin", "args": {}})
        sp = os.path.join(out, "jitter-%d.script.json" % d)
        json.dump({"width": 960, "height": 540, "full_view": True, "commands": cmds}, open(sp, "w"))
        res, meta = run(a, sp, os.path.join(out, "jitter-%d.log" % d))
        row = {"offset": d, "run": meta}
        org = [x["result"] for x in res if x.get("command") == "world.origin"]
        if meta["state"] == "ok" and org:
            row["precision_mm"] = org[0]["precision_mm"]
            row["step_changed_pct"] = [compare(shots[i], shots[i + 1])[0] for i in range(3)]
            row["vs_origin_pct"], row["vs_origin_max"] = compare(os.path.join(out, "jitter-0-0.png"), shots[0])
        rows.append(row)
    print("\n| 원점에서 | 정점 한 칸(mm) | 카메라 1 mm마다 바뀐 화소(%) | 원점 그림과 다른 화소(%) | 가장 큰 차이 |")
    print("|---:|---:|---|---:|---:|")
    for r in rows:
        print("| %d m | %s | %s | %s | %s |" % (r["offset"], r.get("precision_mm", r["run"]["state"]), r.get("step_changed_pct", "-"),
                                              r.get("vs_origin_pct", "-"), r.get("vs_origin_max", "-")))
    return rows


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--sizes", default="400,1000,2000,4000", help="도시 한 변(m)들")
    ap.add_argument("--size", default="1920x1080", help="그림 크기")
    ap.add_argument("--quality", default="high")
    ap.add_argument("--frames", type=int, default=60, help="멈춘 보기마다 재는 프레임 수")
    ap.add_argument("--repeat", type=int, default=1, help="크기마다 되풀이 (번갈아 돈다)")
    ap.add_argument("--render", default=os.path.join(ROOT, "build/native-release/engine/apps/viewer/prism_render"))
    ap.add_argument("--out", default=os.path.join(ROOT, "bench-results/city"))
    ap.add_argument("--limit", type=int, default=1800, help="도시 하나에 쓸 수 있는 초 (자물쇠를 기다린 시간도 든다)")
    ap.add_argument("--wrap", default=os.environ.get("PRISM_GPU_LOCK", ""), help="prism_render 앞에 붙일 명령")
    ap.add_argument("--shots", action="store_true", help="보기마다 사진도 남긴다")
    ap.add_argument("--jitter", action="store_true", help="먼 곳의 떨림도 잰다")
    ap.add_argument("--compare", nargs=2, metavar=("전", "후"), help="재지 않고 그림 둘(또는 폴더 둘의 같은 이름)만 견준다")
    a = ap.parse_args()
    if a.compare:
        x, y = a.compare
        names = sorted(n for n in os.listdir(x) if n.endswith(".png")) if os.path.isdir(x) else [""]
        for n in names:
            print(n or x, "다른 화소 %s%%, 가장 큰 차이 %s" % compare(os.path.join(x, n) if n else x, os.path.join(y, n) if n else y))
        return
    out = os.path.abspath(a.out)
    os.makedirs(out, exist_ok=True)
    a.render = os.path.abspath(a.render)
    results = []
    for rep in range(a.repeat):
        for size in [int(s) for s in a.sizes.split(",") if s]:
            sp = os.path.join(out, "%d.script.json" % size)
            json.dump(script(size, a, out), open(sp, "w"))
            rows, meta = run(a, sp, os.path.join(out, "%d.log" % size))
            json.dump(rows, open(os.path.join(out, "%d-%d.json" % (size, rep)), "w"))
            results.append(digest(size, rows, meta))
            print("%d m: %s, %.0f초, 부하 %.1f → %.1f" % (size, meta["state"], meta["seconds"], meta["load_before"][0],
                                                       meta["load_after"][0]), file=sys.stderr)
    table(results)
    summary = {"quality": a.quality, "size": a.size, "cities": results}
    if a.jitter:
        summary["jitter"] = jitter(a, out)
    json.dump(summary, open(os.path.join(out, "summary.json"), "w"), indent=1)


if __name__ == "__main__":
    main()
