#!/usr/bin/env python3
"""큰 도시 벤치마크용 도시 원본(city.source.json)을 만든다. 건물·차선·나무는 엔진의 도시 생성기가 채운다.

  python3 tools/bench/city_gen.py --size 2000 [--offset 0] [--seed 1234] --out city.json

격자 도로(100 m 마다, 400 m 마다 간선)와 400 m 구역을 깐다. 가운데일수록 높은 건물이다.
같은 크기·씨앗이면 늘 같은 파일이 나온다. --offset은 도시 전체를 x·z로 옮긴다(먼 곳 떨림 재기).
"""
import argparse
import base64
import json
import math

BLOCK = 100   # 도로 간격 (m)
DISTRICT = 400  # 구역 한 변 (m)


def terrain(half, off, size):
    """완만한 언덕. 높이는 cm 정수의 차이(지그재그 가변 길이)로 적는다 (engine/src/city/terrain.cpp encode_heights).
    칸은 5 m로 정해져 있고 200만 칸이 상한이라, 한 도시는 한 변 7 km까지다."""
    cell = 5
    n = int(round(2 * half / cell)) + 1
    out = bytearray()
    prev = 0
    for j in range(n):
        z = -half + j * cell
        for i in range(n):
            x = -half + i * cell
            h = int(round(100 * (4 * math.sin(x / 700.0) * math.cos(z / 900.0))))
            d = h - prev
            prev = h
            v = d * 2 if d >= 0 else -d * 2 - 1
            while v >= 0x80:
                out.append((v & 0x7F) | 0x80)
                v >>= 7
            out.append(v)
    return {"grid": {"cell": cell, "x0": off - half, "z0": off - half, "cols": n, "rows": n,
                     "encoding": "delta-cm-b64", "data": base64.b64encode(bytes(out)).decode()}, "edits": []}


def zone_rule(r):
    """중심에서의 거리 비율(0~1)로 쓰임·스타일·층수"""
    if r < 0.25:
        return "office", "highrise", [18, 40]
    if r < 0.5:
        return "commercial", "office", [6, 16]
    if r < 0.8:
        return "residential", "apartment", [5, 12]
    return "residential", "house", [2, 3]


def city(size, off=0, seed=1234):
    half = size / 2
    edge = half - 10
    p = lambda x, z: [round(x + off, 3), round(z + off, 3)]
    roads, zones = [], []
    count = int(size // BLOCK)
    for k in range(count + 1):
        c = -half + k * BLOCK
        if abs(c) > edge:  # 경계 위 도로는 두지 않는다
            continue
        cls = "arterial1" if k % 4 == 0 else "local"
        steps = max(1, int(size // 200))  # 점은 200 m 마다 (한 도로 400점 상한)
        line = [-edge + 2 * edge * s / steps for s in range(steps + 1)]
        roads.append({"id": "x%d" % k, "cls": cls, "curve": "line", "pts": [p(t, c) for t in line]})
        roads.append({"id": "z%d" % k, "cls": cls, "curve": "line", "pts": [p(c, t) for t in line]})
    n = max(1, int(size // DISTRICT))
    side = size / n
    for a in range(n):
        for b in range(n):
            x0, z0 = -half + a * side + 1, -half + b * side + 1
            x1, z1 = x0 + side - 2, z0 + side - 2
            r = max(abs(x0 + x1), abs(z0 + z1)) / 2 / half
            use, style, floors = zone_rule(r)
            zones.append({"id": "d%d-%d" % (a, b), "use": use, "style": style, "floors": floors, "density": 1,
                          "poly": [p(x0, z0), p(x1, z0), p(x1, z1), p(x0, z1)]})
    spacing = {"min": 8, "target": 12, "max": 16}
    return {"schemaVersion": 1, "cityRevision": 1, "generatorVersion": 1, "seed": seed,
            "bounds": [p(-half, -half), p(half, -half), p(half, half), p(-half, half)],
            "terrain": terrain(half, off, size), "roads": roads, "nodes": [], "ramps": [], "zones": zones,
            "parcels": [], "buildings": [], "anchors": [], "parking": [],
            "greenery": [{"id": "st-" + c, "kind": "streetTree", "roadClass": c, "species": ["round"],
                          "spacing": spacing, "clearance": 3} for c in ("local", "arterial1")],
            "props": [{"id": "lamp-" + c, "kind": "lamp", "roadClass": c, "side": "stagger",
                       "spacing": {"min": 20, "target": 30, "max": 40}, "offset": 0.5, "clearance": 1}
                      for c in ("local", "arterial1")],
            "exceptions": []}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--size", type=int, required=True, help="한 변 (m)")
    ap.add_argument("--offset", type=float, default=0, help="도시를 x·z로 옮길 거리 (m)")
    ap.add_argument("--seed", type=int, default=1234)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    with open(a.out, "w") as f:
        json.dump(city(a.size, a.offset, a.seed), f, separators=(",", ":"))


if __name__ == "__main__":
    main()
