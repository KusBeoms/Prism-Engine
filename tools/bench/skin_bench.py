#!/usr/bin/env python3
"""뼈대 캐릭터 벤치마크: 관절 60개짜리 캐릭터를 여럿 세우고 게임 방식으로 클립을 재생하며 잰다.

  python3 tools/bench/skin_bench.py [--count 100] [--verts 10000] [--mode raster]
      [--render build/native-release/engine/apps/viewer/prism_render] [--out bench-results/skin]

캐릭터 모델은 여기서 만든다(기둥 모양, 관절 60개가 저마다 돈다). 창은 뜨지 않는다.
멈춰 있을 때와 재생할 때를 따로 재서, 움직이는 데 드는 값을 본다. 결과 표는 stdout, 원본은 <out>/.
"""
import argparse
import base64
import json
import math
import os
import struct
import subprocess

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
JOINTS = 60


def quat_x(deg):
    a = math.radians(deg) / 2
    return (math.sin(a), 0.0, 0.0, math.cos(a))


def model(path, verts):
    """관절 여섯 줄기(줄기마다 10마디). 줄기마다 원기둥 하나"""
    ring, rows = 16, max(2, verts // (6 * 16))
    pos, nrm, joi, wei, idx = [], [], [], [], []
    for limb in range(6):
        ox, base = (limb % 3 - 1) * 0.25, limb // 3 * 0.9
        start = len(pos)
        for r in range(rows):
            h = r / (rows - 1)
            at = h * 9
            j = min(8, int(at))
            for k in range(ring):
                a = 2 * math.pi * k / ring
                pos.append((ox + math.cos(a) * 0.08, base + h * 0.9, math.sin(a) * 0.08))
                nrm.append((math.cos(a), 0.0, math.sin(a)))
                joi.append((limb * 10 + j, limb * 10 + j + 1, 0, 0))
                wei.append((1 - (at - j), at - j, 0.0, 0.0))
        for r in range(rows - 1):
            for k in range(ring):
                a, b = start + r * ring + k, start + r * ring + (k + 1) % ring
                idx += [a, a + ring, b, b, a + ring, b + ring]
    rest = [((limb % 3 - 1) * 0.25, limb // 3 * 0.9 + m * 0.1, 0.0) for limb in range(6) for m in range(10)]
    blob, views, acc = b"", [], []

    def put(data, fmt, comp, kind, bounds=None):
        nonlocal blob
        raw = b"".join(struct.pack("<" + fmt, *d) for d in data)
        views.append({"buffer": 0, "byteOffset": len(blob), "byteLength": len(raw)})
        a = {"bufferView": len(views) - 1, "componentType": comp, "count": len(data), "type": kind}
        if bounds:
            a["min"], a["max"] = [min(c) for c in zip(*data)], [max(c) for c in zip(*data)]
        acc.append(a)
        blob += raw + b"\0" * (-len(raw) % 4)
        return len(acc) - 1

    prim = {"attributes": {"POSITION": put(pos, "3f", 5126, "VEC3", True), "NORMAL": put(nrm, "3f", 5126, "VEC3"),
                           "JOINTS_0": put(joi, "4H", 5123, "VEC4"), "WEIGHTS_0": put(wei, "4f", 5126, "VEC4")},
            "indices": put([(i,) for i in idx], "I", 5125, "SCALAR")}
    ibm = put([(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -x, -y, -z, 1) for x, y, z in rest], "16f", 5126, "MAT4")
    times = put([(0.0,), (0.25,), (0.5,), (0.75,), (1.0,)], "f", 5126, "SCALAR", True)
    nodes = [{"name": "캐릭터", "children": [1] + [2 + limb * 10 for limb in range(6)]}, {"name": "몸", "mesh": 0, "skin": 0}]
    chans, samp = [], []
    for limb in range(6):
        for m in range(10):
            n = {"name": "j%d_%d" % (limb, m), "translation": list(rest[limb * 10]) if m == 0 else [0, 0.1, 0]}
            if m < 9:
                n["children"] = [2 + limb * 10 + m + 1]
            nodes.append(n)
            out = put([quat_x(s * 6 * (1 if limb % 2 else -1)) for s in (0, 1, 0, -1, 0)], "4f", 5126, "VEC4")
            samp.append({"input": times, "output": out, "interpolation": "LINEAR"})
            chans.append({"sampler": len(samp) - 1, "target": {"node": 2 + limb * 10 + m, "path": "rotation"}})
    doc = {"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0]}], "nodes": nodes, "meshes": [{"primitives": [prim]}],
           "skins": [{"joints": list(range(2, 2 + JOINTS)), "inverseBindMatrices": ibm}],
           "animations": [{"name": "walk", "channels": chans, "samplers": samp}], "accessors": acc, "bufferViews": views,
           "buffers": [{"byteLength": len(blob), "uri": "data:application/octet-stream;base64," + base64.b64encode(blob).decode()}]}
    json.dump(doc, open(path, "w"), ensure_ascii=False)
    return len(pos)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--count", type=int, default=100)
    ap.add_argument("--verts", type=int, default=10000)
    ap.add_argument("--size", default="1920x1080")
    ap.add_argument("--mode", default="raster", choices=["raster", "raytracing"])
    ap.add_argument("--quality", default="high")
    ap.add_argument("--frames", type=int, default=120)
    ap.add_argument("--render", default=os.path.join(ROOT, "build/native-release/engine/apps/viewer/prism_render"))
    ap.add_argument("--out", default=os.path.join(ROOT, "bench-results/skin"))
    a = ap.parse_args()
    a.out = os.path.abspath(a.out)
    os.makedirs(a.out, exist_ok=True)
    gltf = os.path.join(a.out, "character.gltf")
    verts = model(gltf, a.verts)
    side = math.ceil(math.sqrt(a.count))
    cmds = [{"command": "city.new", "args": {"from": "empty", "size": 200}},
            {"command": "render.quality", "args": {"profile": a.quality}}, {"command": "render.settings", "args": {"mode": a.mode}}]
    for i in range(a.count):
        cmds.append({"command": "file.import", "args": {"path": gltf, "position": [(i % side - side / 2) * 1.5, 0, (i // side - side / 2) * 1.5]}})
    cmds += [{"command": "viewer.camera.set", "args": {"target": [0, 1, 0], "yaw": 30, "pitch": 25, "distance": side * 2.2}},
             {"frames": 40}, {"measure": a.frames, "label": "멈춤"}, {"command": "perf.gpu", "args": {}}]
    w, h = map(int, a.size.split("x"))
    path = os.path.join(a.out, "script.json")

    def run(more):
        json.dump({"width": w, "height": h, "full_view": True, "commands": cmds + more}, open(path, "w"), ensure_ascii=False)
        r = subprocess.run([a.render, path], cwd=ROOT, capture_output=True, text=True, timeout=600)
        rows = [json.loads(x) for x in r.stdout.splitlines() if x.startswith("{")]
        if r.returncode:
            raise SystemExit("prism_render 실패 (%d)\n%s\n%s" % (r.returncode, r.stdout[-800:], r.stderr[-800:]))
        return rows

    rows = run([])
    roots = [x.get("result", x)["nodes"][0] for x in rows if x.get("command") == "file.import"]
    rows = run([{"command": "anim.set", "args": {"id": int(n), "autoplay": "walk"}} for n in roots] +
               [{"command": "play.start", "args": {"mode": "game"}}, {"frames": 40}, {"measure": a.frames, "label": "재생"},
                {"command": "perf.gpu", "args": {}}, {"command": "perf.plugins", "args": {}},
                {"command": "view.screenshot", "args": {"path": os.path.join(a.out, "skin-%s.png" % a.mode), "width": w, "height": h}}])
    json.dump(rows, open(os.path.join(a.out, "%s-%d.json" % (a.mode, a.count)), "w"), ensure_ascii=False)
    print("캐릭터 %d명 × 정점 %d × 관절 %d, %s, %s %s" % (a.count, verts, JOINTS, a.size, a.mode, a.quality))
    for x in rows:
        if "measure" in x:
            print(json.dumps({k: v for k, v in x.items() if k != "frames_ms"}, ensure_ascii=False))
        elif x.get("command") == "perf.gpu":
            got = x.get("result", x)
            print("  GPU:", ", ".join("%s %.2f" % (p["name"], p["ms"]) for p in got.get("passes", []) if p["ms"] > 0.05 or "skin" in p["name"]))


if __name__ == "__main__":
    main()
