#!/usr/bin/env python3
"""맨눈 별 목록(engine/src/gfx/star_catalog.inc)을 다시 만든다.

자료: Wikidata의 별 항목 (적경 P6257, 적위 P6258, 겉보기 등급 P1215: V 띠 Q4892529와 B 띠 Q6746395).
라이선스: CC0 1.0. "All structured data ... is released into the public domain under Creative Commons Zero"
(https://www.wikidata.org/wiki/Wikidata:Licensing). 상표나 이름은 담지 않고 자리·밝기·색 지수만 쓴다.

쓰는 법: python3 tools/stars/build_star_catalog.py [받아 둔.csv]   (csv를 안 주면 query.wikidata.org에서 받는다)
"""
import csv, io, math, os, statistics, sys, urllib.parse, urllib.request

LIMIT = 6.5
QUERY = """SELECT ?s ?ra ?dec ?mag ?b ?sp WHERE {
  ?s p:P1215 ?m . ?m ps:P1215 ?mag . hint:Prior hint:rangeSafe true . FILTER(?mag < 6.55)
  ?m pq:P1227 wd:Q4892529 .
  ?s wdt:P6257 ?ra ; wdt:P6258 ?dec .
  OPTIONAL { ?s p:P1215 ?n . ?n ps:P1215 ?b ; pq:P1227 wd:Q6746395 . }
  OPTIONAL { ?s wdt:P215 ?sp } }"""


def download():
    req = urllib.request.Request("https://query.wikidata.org/sparql", urllib.parse.urlencode({"query": QUERY}).encode(),
                                 {"Accept": "text/csv", "User-Agent": "StarCatalogBuilder/1.0"})
    with urllib.request.urlopen(req, timeout=120) as r:
        return r.read().decode()


def number(text):
    try:
        return float(text)
    except ValueError:
        return None


def main():
    text = open(sys.argv[1], encoding="utf-8").read() if len(sys.argv) > 1 else download()
    items = {}
    for r in csv.DictReader(io.StringIO(text)):
        ra, dec, v = number(r["ra"]), number(r["dec"]), number(r["mag"])
        if ra is None or dec is None or v is None:
            continue
        e = items.setdefault(r["s"], {"pos": (ra, dec), "v": set(), "b": set(), "sp": r["sp"]})
        e["v"].add(v)
        if (b := number(r["b"])) is not None:
            e["b"].add(b)
    stars = []
    for e in items.values():
        # 은하·성단·초신성: B 등급이 없거나 분광형이 SN으로 시작한다
        if not e["b"] or e["sp"].startswith("SN"):
            continue
        v, b = statistics.median(e["v"]), statistics.median(e["b"])
        if v > LIMIT or v < -1.5:
            continue
        ra, dec = (math.radians(x) for x in e["pos"])
        stars.append((v, b - v, (math.cos(dec) * math.cos(ra), math.cos(dec) * math.sin(ra), math.sin(dec))))
    # 같은 별이 겹별계와 구성 별 항목으로 두 번 나온다: 1분각 안이고 어두운 쪽은 밝은 것 하나에 들어간 것으로 친다
    stars.sort(key=lambda s: (s[0], s[2]))
    cells, kept, near = {}, [], math.cos(math.radians(1 / 60))
    for s in stars:
        c = tuple(int(math.floor(x * 200)) for x in s[2])
        around = [cells.get((c[0] + i, c[1] + j, c[2] + k), []) for i in (-1, 0, 1) for j in (-1, 0, 1) for k in (-1, 0, 1)]
        if any(sum(a * b for a, b in zip(s[2], o)) > near for group in around for o in group):
            continue
        cells.setdefault(c, []).append(s[2])
        kept.append(s)
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../engine/src/gfx/star_catalog.inc")
    if "--out" in sys.argv:
        out = sys.argv[sys.argv.index("--out") + 1]
    with open(out, "w", encoding="utf-8") as f:
        f.write("// 맨눈 별 목록 (V 6.5등까지, 밝은 것부터). tools/stars/build_star_catalog.py가 만든다. 손으로 고치지 않는다.\n"
                "// 자료: Wikidata (P6257 적경, P6258 적위, P1215 V·B 등급), CC0 1.0. https://www.wikidata.org/wiki/Wikidata:Licensing\n"
                "// 칸: J2000 적도 방향 x, y, z (× 32767), V 등급 × 100, 색 지수 B−V × 100\n")
        for v, bv, d in kept:
            f.write("{%s,%d,%d},\n" % (",".join(str(round(x * 32767)) for x in d), round(v * 100), round(max(-0.5, min(3, bv)) * 100)))
    print(len(kept), "개", [sum(s[0] < m for s in kept) for m in range(0, 7)])


if __name__ == "__main__":
    main()
