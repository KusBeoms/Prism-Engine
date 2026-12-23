#!/usr/bin/env python3
"""pbrt-v4 장면(.pbrt + PLY + PNG)을 Prism이 가져오는 glTF 2.0으로 바꾼다 (실사 시연 장면용).

쓰는 법:
  python3 tools/showcase/pbrt2gltf.py 장면.pbrt 출력.gltf [--glass real|hide|dark] [--skip 이름,…]

- 바깥 라이브러리 없이 파이썬 표준 라이브러리만 쓴다.
- 지오메트리는 출력.bin 하나에, 그림은 원래 파일을 상대 경로로 가리킨다 (출력은 장면 폴더 안에 두는 것이 좋다).
- 재질: diffuse·coateddiffuse·conductor·coatedconductor·dielectric·measured·diffusetransmission·mix를
  glTF 금속·거칠기 재질로 어림한다. pbrt 거칠기(다시 매김 켬)는 α = √r 이므로 glTF 거칠기 = r^¼.
  uscale·vscale·udelta·vdelta는 메시 UV에 구워 넣고, pbrt가 v를 뒤집어 읽는 것(1 − v)도 맞춘다.
- 알파 그림("texture alpha")은 MASK(문턱 0.5)로, "float alpha" 0은 뺀다.
- AreaLightSource는 그 메시 재질의 빛(emissive)으로, 그리고 출력.lights.json에 면광 목록(가운데·법선·크기·휘도)으로.
- LightSource "infinite"(하늘 그림·돌림·세기)와 카메라(LookAt·화각)도 출력.lights.json에 적는다.
  하늘 EXR(pbrt-v4의 같은 넓이 팔면체 또는 등장방형)은 돌림을 구워 Prism이 읽는 등장방형 .hdr로 바꾸고 해 방향을 적는다.
- 좌표: pbrt 장면은 카메라에 Scale -1 1 1을 곱해 오른손 장면처럼 찍는다. 월드 좌표를 그대로 두면 오른손·y 위 glTF와 같은 그림이 된다.
"""
import argparse
import gzip
import json
import math
import os
import re
import struct
import sys
from array import array

# ---------------------------------------------------------------- 읽기

TOKEN = re.compile(r'"[^"]*"|\[|\]|[^\s\[\]"#]+|#[^\n]*')


def tokens(path, base):
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    for m in TOKEN.finditer(text):
        t = m.group(0)
        if t.startswith("#"):
            continue
        if t in ("Include", "Import"):
            yield ("include", None)
            continue
        yield ("tok", t)


def all_tokens(path):
    """Include·Import를 풀어 낱말을 차례로 준다."""
    base = os.path.dirname(path)
    it = tokens(path, base)
    for kind, t in it:
        if kind == "include":
            _, name = next(it)
            yield from all_tokens(os.path.join(base, name.strip('"')))
        else:
            yield t


def is_directive(t):
    return t[0].isalpha() and t[0].isupper()


def parse_value(t):
    if t.startswith('"'):
        return t[1:-1]
    if t in ("true", "false"):
        return t == "true"
    try:
        return float(t)
    except ValueError:
        return t


class Stream:
    def __init__(self, toks):
        self.toks = list(toks)
        self.i = 0

    def peek(self):
        return self.toks[self.i] if self.i < len(self.toks) else None

    def next(self):
        t = self.toks[self.i]
        self.i += 1
        return t

    def args(self):
        """지시어 뒤 위치 인자(문자열·수)와 "type name" 매개변수를 읽는다."""
        pos, params = [], {}
        while True:
            t = self.peek()
            if t is None or is_directive(t):
                break
            if t == "[":
                self.next()
                vals = []
                while self.peek() != "]":
                    vals.append(parse_value(self.next()))
                self.next()
                pos.append(vals)
                continue
            self.next()
            if t.startswith('"') and " " in t.strip('"') and len(t.strip('"').split()) == 2:
                typ, name = t.strip('"').split()
                if self.peek() == "[":
                    self.next()
                    vals = []
                    while self.peek() != "]":
                        vals.append(parse_value(self.next()))
                    self.next()
                else:
                    vals = [parse_value(self.next())]
                params[name] = (typ, vals)
            else:
                pos.append(parse_value(t))
        return pos, params


# ---------------------------------------------------------------- 행렬 (4×4, 행 우선 리스트)

def ident():
    return [1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0]


def mul(a, b):
    return [sum(a[r * 4 + k] * b[k * 4 + c] for k in range(4)) for r in range(4) for c in range(4)]


def translate(x, y, z):
    m = ident()
    m[3], m[7], m[11] = x, y, z
    return m


def scale(x, y, z):
    m = ident()
    m[0], m[5], m[10] = x, y, z
    return m


def rotate(deg, x, y, z):
    l = math.sqrt(x * x + y * y + z * z) or 1.0
    x, y, z = x / l, y / l, z / l
    s, c = math.sin(math.radians(deg)), math.cos(math.radians(deg))
    t = 1 - c
    return [t * x * x + c, t * x * y - s * z, t * x * z + s * y, 0,
            t * x * y + s * z, t * y * y + c, t * y * z - s * x, 0,
            t * x * z - s * y, t * y * z + s * x, t * z * z + c, 0,
            0, 0, 0, 1.0]


def from_pbrt16(v):
    """pbrt Transform/ConcatTransform의 16개 수는 열 우선이다."""
    return [v[c * 4 + r] for r in range(4) for c in range(4)]


def xform_point(m, p):
    return [m[r * 4] * p[0] + m[r * 4 + 1] * p[1] + m[r * 4 + 2] * p[2] + m[r * 4 + 3] for r in range(3)]


def det3(m):
    return (m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) + m[2] * (m[4] * m[9] - m[5] * m[8]))


# ---------------------------------------------------------------- PLY

PLY_TYPES = {"char": "b", "int8": "b", "uchar": "B", "uint8": "B", "short": "h", "int16": "h", "ushort": "H",
             "uint16": "H", "int": "i", "int32": "i", "uint": "I", "uint32": "I", "float": "f", "float32": "f",
             "double": "d", "float64": "d"}


def read_ply(path):
    opener = gzip.open if path.endswith(".gz") else open
    with opener(path, "rb") as f:
        data = f.read()
    end = data.index(b"end_header") + len(b"end_header")
    end += 2 if data[end:end + 2] == b"\r\n" else 1  # 머리 끝 줄바꿈 하나만 (바로 뒤 바이트가 0x0a일 수 있다)
    header = data[:end].decode("ascii", "replace").splitlines()
    if not any(l.startswith("format binary_little_endian") for l in header):
        raise ValueError(path + ": binary_little_endian PLY만 읽는다")
    elements, cur = [], None
    for l in header:
        w = l.split()
        if not w:
            continue
        if w[0] == "element":
            cur = {"name": w[1], "count": int(w[2]), "props": []}
            elements.append(cur)
        elif w[0] == "property" and cur is not None:
            if w[1] == "list":
                cur["props"].append(("list", w[2], w[3], w[4]))
            else:
                cur["props"].append(("scalar", w[1], w[2]))
    off = end
    out = {"pos": None, "nrm": None, "uv": None, "idx": array("I")}
    for el in elements:
        if el["name"] == "vertex":
            fmt = "<" + "".join(PLY_TYPES[p[1]] for p in el["props"])
            size = struct.calcsize(fmt)
            names = [p[2] for p in el["props"]]
            n = el["count"]
            if fmt == "<" + "f" * len(names):
                flat = array("f")
                flat.frombytes(data[off:off + size * n])
                k = len(names)
                cols = {nm: flat[i::k] for i, nm in enumerate(names)}
            else:
                rows = list(struct.iter_unpack(fmt, data[off:off + size * n]))
                cols = {nm: array("f", (r[i] for r in rows)) for i, nm in enumerate(names)}
            off += size * n

            def inter(keys):
                if not all(k in cols for k in keys):
                    return None
                a = array("f", bytes(4 * len(keys) * n))
                for j, k in enumerate(keys):
                    a[j::len(keys)] = cols[k]
                return a
            out["pos"] = inter(("x", "y", "z"))
            out["nrm"] = inter(("nx", "ny", "nz"))
            out["uv"] = inter(("u", "v")) or inter(("s", "t")) or inter(("texture_u", "texture_v"))
        elif el["name"] == "face":
            props = el["props"]
            n = el["count"]
            simple = len(props) == 1 and props[0][0] == "list"
            if simple:
                cf, vf = PLY_TYPES[props[0][1]], PLY_TYPES[props[0][2]]
                cs, vs = struct.calcsize(cf), struct.calcsize(vf)
                first = struct.unpack_from("<" + cf, data, off)[0]
                uniform = first in (3, 4) and len(data) >= off + n * (cs + vs * first)
                if uniform:  # 모두 같은 꼭짓점 수라고 보고 빨리 읽고, 수 칸이 다르면 느린 길로
                    rec = "<" + cf + vf * first
                    rows = struct.iter_unpack(rec, data[off:off + n * struct.calcsize(rec)])
                    tmp = array("I")
                    good = True
                    for r in rows:
                        if r[0] != first:
                            good = False
                            break
                        if first == 3:
                            tmp.extend(r[1:])
                        else:
                            tmp.extend((r[1], r[2], r[3], r[1], r[3], r[4]))
                    if good:
                        out["idx"] = tmp
                        off += n * struct.calcsize(rec)
                        continue
            for _ in range(n):  # 느린 길
                vals = []
                for p in props:
                    if p[0] == "list":
                        c = struct.unpack_from("<" + PLY_TYPES[p[1]], data, off)[0]
                        off += struct.calcsize(PLY_TYPES[p[1]])
                        vf = PLY_TYPES[p[2]]
                        v = struct.unpack_from("<" + vf * c, data, off)
                        off += struct.calcsize(vf) * c
                        if p[3] == "vertex_indices":
                            vals = v
                    else:
                        off += struct.calcsize(PLY_TYPES[p[1]])
                for k in range(1, len(vals) - 1):
                    out["idx"].extend((vals[0], vals[k], vals[k + 1]))
        else:
            break
    return out


# ---------------------------------------------------------------- 재질

METALS = {"Ag": (0.97, 0.96, 0.91), "Au": (1.0, 0.78, 0.34), "Cu": (0.96, 0.64, 0.54), "Al": (0.91, 0.92, 0.92),
          "CuZn": (0.91, 0.78, 0.42), "Cr": (0.55, 0.56, 0.55), "Fe": (0.56, 0.57, 0.58), "Ti": (0.54, 0.5, 0.45)}


def blackbody_rgb(k):
    """흑체 온도(K) → 대략의 선형 sRGB (밝기 1로 맞춤)."""
    t = k / 100.0
    r = 255.0 if t <= 66 else 329.7 * (t - 60) ** -0.1332
    g = 99.47 * math.log(t) - 161.12 if t <= 66 else 288.12 * (t - 60) ** -0.0755
    b = 255.0 if t >= 66 else (0.0 if t <= 19 else 138.52 * math.log(t - 10) - 305.04)
    c = [min(max(x / 255.0, 0.0), 1.0) for x in (r, g, b)]
    lin = [x / 12.92 if x <= 0.04045 else ((x + 0.055) / 1.055) ** 2.4 for x in c]
    m = max(lin) or 1.0
    return [x / m for x in lin]


def perceptual(r, remap=True):
    r = max(0.0, float(r))
    return min(1.0, r ** 0.25 if remap else math.sqrt(r))


class Scene:
    def __init__(self):
        self.textures = {}   # 이름 → dict(file, scale, uv)
        self.materials = {}  # 이름 → (type, params)
        self.shapes = []     # dict
        self.area_lights = []
        self.infinite = []
        self.camera = None


def tex_info(scene, params, key):
    """재질 매개변수 key가 가리키는 그림 파일·곱 배수·UV 변환."""
    if key not in params:
        return None
    typ, vals = params[key]
    if typ != "texture":
        return None
    name = vals[0]
    seen = 0
    factor = 1.0
    while name in scene.textures and seen < 8:
        t = scene.textures[name]
        seen += 1
        if t["class"] == "imagemap":
            return {"file": t["file"], "factor": factor, "uv": t["uv"]}
        if t["class"] == "scale":
            factor *= t.get("scale", 1.0)
            name = t.get("tex")
            continue
        if t["class"] == "mix":
            name = t.get("tex1") or t.get("tex2")
            continue
        return None
    return None


def rgb_param(params, key, default=None):
    if key not in params:
        return default
    typ, vals = params[key]
    if typ in ("rgb", "color") and len(vals) >= 3:
        return [float(vals[0]), float(vals[1]), float(vals[2])]
    if typ == "float":
        return [float(vals[0])] * 3
    if typ == "spectrum" and vals and isinstance(vals[0], str):
        m = re.match(r"metal-([A-Za-z]+)-(eta|k)", vals[0])
        if m and m.group(1) in METALS:
            return list(METALS[m.group(1)])
    return default


def num_param(params, key, default):
    if key in params and params[key][1] and isinstance(params[key][1][0], (int, float)):
        return float(params[key][1][0])
    return default


def is_glass(scene, name):
    return scene.materials.get(name, ("diffuse", {}))[0] in ("dielectric", "thindielectric")


def closed_mesh(pos, idx):
    """모서리마다 삼각형이 둘씩 붙은 닫힌 덩어리인가 (같은 자리 정점은 합쳐 본다). 판 한 장이면 거짓."""
    ids, weld = {}, []
    for k in range(0, len(pos), 3):
        weld.append(ids.setdefault((round(pos[k], 5), round(pos[k + 1], 5), round(pos[k + 2], 5)), len(ids)))
    edges = {}
    for k in range(0, len(idx), 3):
        t = [weld[idx[k]], weld[idx[k + 1]], weld[idx[k + 2]]]
        if len(set(t)) < 3:
            continue
        for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
            e = (min(a, b), max(a, b))
            edges[e] = edges.get(e, 0) + 1
    return bool(edges) and sum(1 for c in edges.values() if c % 2) <= len(edges) * 0.01


def gltf_material(scene, name, glass):
    """pbrt 재질 → (glTF 재질 dict, 빼야 하나, UV 변환)."""
    mt, params = scene.materials.get(name, ("diffuse", {}))
    depth = 0
    while mt == "mix" and depth < 4:
        names = params.get("materials", ("string", []))[1]
        mt, params = scene.materials.get(names[0] if names else "", ("diffuse", {}))
        depth += 1
    if mt in ("interface", ""):
        return None, True, None
    remap = params.get("remaproughness", ("bool", [True]))[1][0] is not False
    rough_raw = num_param(params, "roughness", None)
    if rough_raw is None:
        ur, vr = num_param(params, "uroughness", None), num_param(params, "vroughness", None)
        rough_raw = (ur + vr) / 2 if ur is not None and vr is not None else None
    m = {"name": name, "pbrMetallicRoughness": {"metallicFactor": 0.0}}
    pbr = m["pbrMetallicRoughness"]
    uv = None
    base = None
    if mt in ("dielectric", "thindielectric", "conductor_glass"):
        if glass == "hide":
            return None, True, None
        if glass == "real":  # 빛 투과. 속이 찬 유리인지는 메시를 보고 정한다 (convert의 solid)
            pbr["baseColorFactor"] = [1.0, 1.0, 1.0, 1.0]
            pbr["roughnessFactor"] = max(0.03, perceptual(rough_raw, remap)) if rough_raw else 0.03
            m["extensions"] = {"KHR_materials_transmission": {"transmissionFactor": 1.0},
                               "KHR_materials_ior": {"ior": num_param(params, "eta", 1.5)}}
            m["name"] = name + " (유리)"
            m["_glass_thin"] = mt == "thindielectric"
            return m, False, None
        pbr["baseColorFactor"] = [0.02, 0.025, 0.03, 1.0]
        pbr["roughnessFactor"] = 0.04
        m["name"] = name + " (유리)"
        return m, False, None
    if mt in ("conductor", "coatedconductor"):
        pbr["metallicFactor"] = 1.0
        col = rgb_param(params, "reflectance") or rgb_param(params, "conductor.eta") or rgb_param(params, "eta") or [0.9, 0.9, 0.9]
        base = col
        r = rough_raw if rough_raw is not None else num_param(params, "conductor.roughness", 0.0)
        pbr["roughnessFactor"] = max(0.03, perceptual(r, remap))
    elif mt == "measured":
        base = [0.85, 0.85, 0.83]
        pbr["roughnessFactor"] = 0.3
    else:  # diffuse, coateddiffuse, diffusetransmission, 그 밖
        base = rgb_param(params, "reflectance", [0.5, 0.5, 0.5])
        if mt == "coateddiffuse":
            pbr["roughnessFactor"] = max(0.05, perceptual(rough_raw if rough_raw is not None else 0.0, remap))
        else:
            pbr["roughnessFactor"] = 0.9
    t = tex_info(scene, params, "reflectance")
    if t:
        m["_base_file"] = t["file"]
        base = [min(1.0, t["factor"])] * 3
        uv = t["uv"]
    pbr["baseColorFactor"] = [min(1.0, max(0.0, c)) for c in base] + [1.0]
    if "normalmap" in params:
        m["_normal_file"] = params["normalmap"][1][0]
    return m, False, uv


# ---------------------------------------------------------------- 장면 읽기

def load(path):
    sc = Scene()
    st = Stream(all_tokens(path))
    ctm = ident()
    stack = []
    attr = {"material": None, "area": None, "reverse": False}
    named_cs = {}
    anon = 0
    in_world = False
    base_dir = os.path.dirname(path)
    while st.peek() is not None:
        d = st.next()
        if not is_directive(d):
            continue
        pos, params = st.args()
        if d == "AttributeBegin" or d == "TransformBegin":
            stack.append((ctm[:], dict(attr)))
        elif d in ("AttributeEnd", "TransformEnd"):
            if stack:
                ctm, a = stack.pop()
                if d == "AttributeEnd":
                    attr = a
        elif d == "Identity":
            ctm = ident()
        elif d == "Translate":
            ctm = mul(ctm, translate(*pos[:3]))
        elif d == "Scale":
            ctm = mul(ctm, scale(*pos[:3]))
        elif d == "Rotate":
            ctm = mul(ctm, rotate(*pos[:4]))
        elif d == "Transform":
            ctm = from_pbrt16(pos[0] if isinstance(pos[0], list) else pos)
        elif d == "ConcatTransform":
            ctm = mul(ctm, from_pbrt16(pos[0] if isinstance(pos[0], list) else pos))
        elif d == "LookAt":
            v = pos if len(pos) == 9 else [x for x in pos]
            sc.camera = {"eye": v[0:3], "target": v[3:6], "up": v[6:9]}
            ctm = ident()
        elif d == "Camera":
            if sc.camera is None:
                sc.camera = {}
            sc.camera["fov"] = num_param(params, "fov", 90.0)
        elif d == "CoordinateSystem":
            named_cs[pos[0]] = ctm[:]
        elif d == "CoordSysTransform":
            ctm = named_cs.get(pos[0], ctm)[:]
        elif d == "WorldBegin":
            in_world = True
            ctm = ident()
        elif d == "ReverseOrientation":
            attr["reverse"] = not attr["reverse"]
        elif d == "Texture":
            name, _typ, cls = pos[0], pos[1], pos[2]
            t = {"class": cls}
            if cls == "imagemap":
                t["file"] = params.get("filename", ("string", [""]))[1][0]
                su, sv = num_param(params, "uscale", 1.0), num_param(params, "vscale", 1.0)
                du, dv = num_param(params, "udelta", 0.0), num_param(params, "vdelta", 0.0)
                t["uv"] = (su, sv, du, dv) if (su, sv, du, dv) != (1.0, 1.0, 0.0, 0.0) else None
            elif cls == "scale":
                t["scale"] = num_param(params, "scale", 1.0)
                if params.get("tex", ("", [None]))[0] == "texture":
                    t["tex"] = params["tex"][1][0]
                elif params.get("scale", ("", [None]))[0] == "texture":
                    t["tex"] = params["scale"][1][0]
                    t["scale"] = num_param(params, "tex", 1.0)
            elif cls == "mix":
                for k in ("tex1", "tex2"):
                    if params.get(k, ("", [None]))[0] == "texture":
                        t[k] = params[k][1][0]
            sc.textures[name] = t
        elif d == "MakeNamedMaterial":
            sc.materials[pos[0]] = (params.get("type", ("string", ["diffuse"]))[1][0], params)
        elif d == "Material":
            anon += 1
            nm = "__material_%d" % anon
            sc.materials[nm] = (pos[0] if pos else "diffuse", params)
            attr["material"] = nm
        elif d == "NamedMaterial":
            attr["material"] = pos[0]
        elif d == "AreaLightSource":
            L = rgb_param(params, "L")
            if L is None and "L" in params and params["L"][0] == "blackbody":
                L = blackbody_rgb(float(params["L"][1][0]))
            if L is None:
                L = [1.0, 1.0, 1.0]
            s = num_param(params, "scale", 1.0)
            attr["area"] = [c * s for c in L]
        elif d == "LightSource":
            if pos and pos[0] == "infinite":
                f = params.get("filename", ("string", [None]))[1][0]
                sc.infinite.append({"file": f, "scale": num_param(params, "scale", 1.0), "matrix": ctm[:]})
        elif d == "Shape":
            kind = pos[0] if pos else ""
            alpha = params.get("alpha")
            if alpha and alpha[0] == "float" and float(alpha[1][0]) <= 0.0:
                continue
            shape = {"kind": kind, "material": attr["material"], "matrix": ctm[:], "area": attr["area"],
                     "reverse": attr["reverse"]}
            if alpha and alpha[0] == "texture":
                shape["alpha_tex"] = alpha[1][0]
            if kind == "plymesh":
                shape["file"] = os.path.join(base_dir, params["filename"][1][0])
            elif kind == "trianglemesh":
                shape["P"] = [float(x) for x in params["P"][1]]
                shape["indices"] = [int(x) for x in params.get("indices", ("integer", list(range(len(params["P"][1]) // 3))))[1]]
                shape["N"] = [float(x) for x in params["N"][1]] if "N" in params else None
                shape["uv"] = [float(x) for x in params["uv"][1]] if "uv" in params else None
            elif kind == "bilinearmesh":
                P = [float(x) for x in params["P"][1]]
                quads = [int(x) for x in params.get("indices", ("integer", [0, 1, 2, 3]))[1]]
                idx = []
                for q in range(0, len(quads), 4):
                    a, b, c, e = quads[q:q + 4]  # pbrt 쌍선형: 0 1 / 2 3
                    idx += [a, b, e, a, e, c]
                shape["kind"] = "trianglemesh"
                shape["P"] = P
                shape["indices"] = idx
                shape["N"] = None
                shape["uv"] = [float(x) for x in params["uv"][1]] if "uv" in params else None
            else:
                continue
            sc.shapes.append(shape)
    return sc



# ---------------------------------------------------------------- 하늘 그림 (EXR → 등장방형 HDR)

def read_exr(path):
    """스캔라인 EXR (압축 없음·RLE 아님·ZIPS·ZIP, half·float RGB)을 읽어 (w, h, [r,g,b 줄 우선 float])."""
    import zlib
    data = open(path, "rb").read()
    if data[:4] != b"\x76\x2f\x31\x01":
        raise ValueError("EXR이 아님: " + path)
    i = 8
    hdr = {}
    while True:
        j = data.index(b"\0", i)
        name = data[i:j].decode()
        if not name:
            i = j + 1
            break
        k = data.index(b"\0", j + 1)
        size = struct.unpack_from("<i", data, k + 1)[0]
        hdr[name] = data[k + 5:k + 5 + size]
        i = k + 5 + size
    chans = []
    c = hdr["channels"]
    p = 0
    while c[p] != 0:
        q = c.index(b"\0", p)
        nm = c[p:q].decode()
        ptype = struct.unpack_from("<i", c, q + 1)[0]
        chans.append((nm, ptype))
        p = q + 17
    comp = hdr["compression"][0]
    x0, y0, x1, y1 = struct.unpack("<4i", hdr["dataWindow"])
    w, h = x1 - x0 + 1, y1 - y0 + 1
    lines = {0: 1, 2: 1, 3: 16}.get(comp)
    if lines is None:
        raise ValueError("못 읽는 EXR 압축 %d (없음·ZIPS·ZIP만)" % comp)
    nblocks = (h + lines - 1) // lines
    offsets = struct.unpack_from("<%dQ" % nblocks, data, i)
    rgb = array("f", bytes(4 * 3 * w * h))
    col = {"R": 0, "G": 1, "B": 2}
    for off in offsets:
        y, size = struct.unpack_from("<ii", data, off)
        raw = data[off + 8:off + 8 + size]
        n = min(lines, y1 + 1 - y)
        expect = sum(w * (2 if t == 1 else 4) for _, t in chans) * n
        if comp in (2, 3) and size < expect:
            t = bytearray(zlib.decompress(raw))
            for k in range(1, len(t)):  # 예측 되돌리기
                t[k] = (t[k - 1] + t[k] - 128) & 0xFF
            half = (len(t) + 1) // 2
            out = bytearray(len(t))
            out[0::2] = t[:half]
            out[1::2] = t[half:half + len(t) // 2]
            raw = bytes(out)
        pos = 0
        for line in range(n):
            row = y - y0 + line
            for nm, t in chans:
                fmt = "e" if t == 1 else "f"
                vals = struct.unpack_from("<%d%s" % (w, fmt), raw, pos)
                pos += w * (2 if t == 1 else 4)
                if nm in col:
                    base = row * w * 3 + col[nm]
                    rgb[base:base + 3 * w:3] = array("f", vals)
    return w, h, rgb


def equal_area_square_to_sphere(u, v):
    """pbrt-v4 EqualAreaSquareToSphere ([0,1]² → 단위 구, z 위)."""
    u, v = 2 * u - 1, 2 * v - 1
    up, vp = abs(u), abs(v)
    sd = 1 - (up + vp)
    d = abs(sd)
    r = 1 - d
    phi = (math.pi / 4) * ((vp - up) / r + 1) if r != 0 else math.pi / 4
    z = math.copysign(1 - r * r, sd)
    cphi = math.copysign(abs(math.cos(phi)), u)
    sphi = math.copysign(abs(math.sin(phi)), v)
    s = r * math.sqrt(max(0.0, 2 - r * r))
    return (cphi * s, sphi * s, z)


def equal_area_sphere_to_square(d):
    x, y, z = abs(d[0]), abs(d[1]), abs(d[2])
    r = math.sqrt(max(0.0, 1 - z))
    a, b = max(x, y), min(x, y)
    b = 0.0 if a == 0 else b / a
    phi = math.atan(b) * 2 / math.pi
    if x < y:
        phi = 1 - phi
    v = phi * r
    u = r - v
    if d[2] < 0:
        u, v = v, u
        u, v = 1 - u, 1 - v
    u = math.copysign(u, d[0])
    v = math.copysign(v, d[1])
    return (0.5 * (u + 1), 0.5 * (v + 1))


def write_hdr(path, w, h, rgb):
    out = bytearray(b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y %d +X %d\n" % (h, w))
    for k in range(w * h):
        r, g, b = rgb[3 * k], rgb[3 * k + 1], rgb[3 * k + 2]
        m = max(r, g, b)
        if m < 1e-32:
            out += b"\0\0\0\0"
            continue
        f, e = math.frexp(m)
        sc = f * 256.0 / m
        out += bytes((min(255, int(r * sc)), min(255, int(g * sc)), min(255, int(b * sc)), e + 128))
    open(path, "wb").write(out)


def convert_sky(src, dst, matrix, width=2048, clamp=None):
    """pbrt 무한 광원 그림을 Prism 등장방형(u = atan2(x, z)/2π + ½, v = acos(y)/π)으로 굽는다.
    정사각형이면 pbrt-v4의 같은 넓이 팔면체 그림, 아니면 등장방형으로 본다. 광원 돌림(matrix)도 굽는다.
    돌려주는 것: 가장 밝은 쪽(해) 방향 (월드)."""
    sw, sh, img = read_exr(src)
    square = sw == sh
    w, h = width, width // 2
    out = array("f", bytes(4 * 3 * w * h))
    best, best_dir = -1.0, (0.0, 1.0, 0.0)
    # 광원 공간 = matrix⁻¹ · 월드 (돌림만이라 전치)
    m = matrix
    for y in range(h):
        th = (y + 0.5) / h * math.pi
        st, ct = math.sin(th), math.cos(th)
        for x in range(w):
            ph = ((x + 0.5) / w - 0.5) * 2 * math.pi
            d = (st * math.sin(ph), ct, st * math.cos(ph))
            l = (m[0] * d[0] + m[4] * d[1] + m[8] * d[2], m[1] * d[0] + m[5] * d[1] + m[9] * d[2],
                 m[2] * d[0] + m[6] * d[1] + m[10] * d[2])
            if square:
                u, v = equal_area_sphere_to_square(l)
            else:  # pbrt 등장방형 (z 위)
                u = (math.atan2(l[1], l[0]) / (2 * math.pi)) % 1.0
                v = math.acos(max(-1.0, min(1.0, l[2]))) / math.pi
            px = min(sw - 1, max(0, int(u * sw)))
            py = min(sh - 1, max(0, int(v * sh)))
            k = (py * sw + px) * 3
            r, g, b = img[k], img[k + 1], img[k + 2]
            lum = 0.2126 * r + 0.7152 * g + 0.0722 * b
            if lum > best:
                best, best_dir = lum, d
            if clamp and lum > clamp:
                f = clamp / lum
                r, g, b = r * f, g * f, b * f
            o = (y * w + x) * 3
            out[o], out[o + 1], out[o + 2] = r, g, b
    write_hdr(dst, w, h, out)
    return best_dir, best


# ---------------------------------------------------------------- 쓰기

def convert(src, dst, glass, skip, sky_width=2048, sky_clamp=None):
    sc = load(src)
    out_dir = os.path.dirname(os.path.abspath(dst))
    src_dir = os.path.dirname(os.path.abspath(src))
    bin_name = os.path.splitext(os.path.basename(dst))[0] + ".bin"
    buf = bytearray()
    g = {"asset": {"version": "2.0", "generator": "Prism tools/showcase/pbrt2gltf.py"}, "scene": 0,
         "scenes": [{"nodes": []}], "nodes": [], "meshes": [], "materials": [], "accessors": [],
         "bufferViews": [], "buffers": [], "images": [], "textures": [], "samplers": [{"wrapS": 10497, "wrapT": 10497}],
         "extensionsUsed": []}
    images, mats = {}, {}
    lights = {"camera": sc.camera, "infinite": [], "area": []}
    for k, inf in enumerate(sc.infinite):
        f = inf["file"]
        entry = {"file": os.path.relpath(os.path.join(src_dir, f), out_dir) if f else None,
                 "scale": inf["scale"], "matrix": inf["matrix"]}
        if f and f.lower().endswith(".exr") and sky_width:
            hdr = os.path.splitext(dst)[0] + "_sky%d.hdr" % k
            sun, peak = convert_sky(os.path.join(src_dir, f), hdr, inf["matrix"], sky_width, sky_clamp)
            entry["hdr"] = os.path.relpath(hdr, out_dir)
            entry["sun_dir"] = list(sun)
            entry["sun_elevation"] = math.degrees(math.asin(max(-1.0, min(1.0, sun[1]))))
            entry["sun_azimuth"] = math.degrees(math.atan2(sun[0], sun[2]))
            entry["peak"] = peak
        lights["infinite"].append(entry)

    def image(path):
        full = os.path.normpath(os.path.join(src_dir, path))
        if full not in images:
            images[full] = len(g["images"])
            g["images"].append({"uri": os.path.relpath(full, out_dir).replace(os.sep, "/")})
            g["textures"].append({"source": images[full], "sampler": 0})
        return images[full]

    def view(data, target=None):
        while len(buf) % 4:
            buf.append(0)
        off = len(buf)
        buf.extend(data)
        bv = {"buffer": 0, "byteOffset": off, "byteLength": len(data)}
        if target:
            bv["target"] = target
        g["bufferViews"].append(bv)
        return len(g["bufferViews"]) - 1

    def accessor(arr, comps, ctype, target, minmax=False):
        data = arr.tobytes()
        acc = {"bufferView": view(data, target), "componentType": ctype, "count": len(arr) // comps,
               "type": {1: "SCALAR", 2: "VEC2", 3: "VEC3"}[comps]}
        if minmax:
            acc["min"] = [min(arr[i::comps]) for i in range(comps)]
            acc["max"] = [max(arr[i::comps]) for i in range(comps)]
        g["accessors"].append(acc)
        return len(g["accessors"]) - 1

    def material(name, area, alpha_tex, solid=False):
        key = (name, tuple(area) if area else None, alpha_tex, solid)
        if key in mats:
            return mats[key]
        m, hide, uv = gltf_material(sc, name, glass)
        if hide:
            mats[key] = (None, True, None)
            return mats[key]
        m = json.loads(json.dumps(m))
        if "_glass_thin" in m and not m.pop("_glass_thin") and solid:
            m["extensions"]["KHR_materials_volume"] = {"thicknessFactor": 1.0}
            m["name"] += " (속 참)"
        for ext in m.get("extensions", {}):
            if ext not in g["extensionsUsed"]:
                g["extensionsUsed"].append(ext)
        if "_base_file" in m:
            m["pbrMetallicRoughness"]["baseColorTexture"] = {"index": image(m.pop("_base_file"))}
        if "_normal_file" in m:
            m["normalTexture"] = {"index": image(m.pop("_normal_file"))}
        if alpha_tex and alpha_tex in sc.textures and sc.textures[alpha_tex].get("file"):
            afile = sc.textures[alpha_tex]["file"]
            bt = m["pbrMetallicRoughness"].get("baseColorTexture")
            if bt is None or g["images"][g["textures"][bt["index"]]["source"]]["uri"] != os.path.relpath(
                    os.path.normpath(os.path.join(src_dir, afile)), out_dir).replace(os.sep, "/"):
                # 바탕색 그림과 다른 알파 그림: 그 그림을 바탕색으로 쓴다 (색은 그 그림 RGB)
                m["pbrMetallicRoughness"]["baseColorTexture"] = {"index": image(afile)}
            m["alphaMode"] = "MASK"
            m["alphaCutoff"] = 0.5
            m["doubleSided"] = True
            m["name"] += " (오려 냄)"
        if area:
            peak = max(area)
            if peak > 0:
                m["emissiveFactor"] = [c / peak for c in area]
                if peak != 1.0:
                    m.setdefault("extensions", {})["KHR_materials_emissive_strength"] = {"emissiveStrength": peak}
                    if "KHR_materials_emissive_strength" not in g["extensionsUsed"]:
                        g["extensionsUsed"].append("KHR_materials_emissive_strength")
            m["name"] += " (빛)"
        g["materials"].append(m)
        mats[key] = (len(g["materials"]) - 1, False, uv)
        return mats[key]

    tri_total = 0
    skipped = 0
    for si, sh in enumerate(sc.shapes):
        mname = sh["material"] or ""
        if mname in skip:
            skipped += 1
            continue
        mi, hide, uvx = material(mname, sh["area"], sh.get("alpha_tex"))
        if hide:
            skipped += 1
            continue
        if sh["kind"] == "plymesh":
            try:
                ply = read_ply(sh["file"])
            except (OSError, ValueError) as e:
                print("건너뜀:", e, file=sys.stderr)
                continue
            pos, nrm, uv, idx = ply["pos"], ply["nrm"], ply["uv"], ply["idx"]
        else:
            pos = array("f", sh["P"])
            nrm = array("f", sh["N"]) if sh["N"] else None
            uv = array("f", sh["uv"]) if sh["uv"] else None
            idx = array("I", sh["indices"])
        if pos is None or not idx:
            continue
        if glass == "real" and is_glass(sc, mname) and closed_mesh(pos, idx):
            mi = material(mname, sh["area"], sh.get("alpha_tex"), True)[0]
        if uv is not None:
            uv = array("f", uv)
            su, sv, du, dv = uvx if uvx else (1.0, 1.0, 0.0, 0.0)
            for k in range(0, len(uv), 2):  # pbrt: st = (su·u + du, sv·v + dv), 그림은 1 − t로 읽는다
                uv[k] = su * uv[k] + du
                uv[k + 1] = 1.0 - (sv * uv[k + 1] + dv)
        if sh["reverse"] and nrm is None:
            for k in range(0, len(idx), 3):
                idx[k + 1], idx[k + 2] = idx[k + 2], idx[k + 1]
        prim = {"attributes": {"POSITION": accessor(pos, 3, 5126, 34962, True)}, "mode": 4, "material": mi}
        if nrm is not None:
            prim["attributes"]["NORMAL"] = accessor(nrm, 3, 5126, 34962)
        if uv is not None:
            prim["attributes"]["TEXCOORD_0"] = accessor(uv, 2, 5126, 34962)
        prim["indices"] = accessor(idx, 1, 5125, 34963)
        tri_total += len(idx) // 3
        g["meshes"].append({"name": "%s_%d" % (mname or "mesh", si), "primitives": [prim]})
        node = {"name": "%s_%d" % (mname or "mesh", si), "mesh": len(g["meshes"]) - 1}
        m = sh["matrix"]
        if m != ident():
            node["matrix"] = [m[r * 4 + c] for c in range(4) for r in range(4)]  # glTF는 열 우선
        g["nodes"].append(node)
        g["scenes"][0]["nodes"].append(len(g["nodes"]) - 1)
        if sh["area"] and max(sh["area"]) > 0:
            # 면광: 월드에서 가운데·넓이 가중 법선·크기
            acc_area, cx, cy, cz, nx, ny, nz = 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0
            lo, hi = [1e30] * 3, [-1e30] * 3
            for k in range(0, len(idx), 3):
                a = xform_point(m, pos[idx[k] * 3:idx[k] * 3 + 3])
                b = xform_point(m, pos[idx[k + 1] * 3:idx[k + 1] * 3 + 3])
                c = xform_point(m, pos[idx[k + 2] * 3:idx[k + 2] * 3 + 3])
                e1 = [b[i] - a[i] for i in range(3)]
                e2 = [c[i] - a[i] for i in range(3)]
                n = [e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]]
                ar = 0.5 * math.sqrt(sum(x * x for x in n))
                acc_area += ar
                cx += ar * (a[0] + b[0] + c[0]) / 3
                cy += ar * (a[1] + b[1] + c[1]) / 3
                cz += ar * (a[2] + b[2] + c[2]) / 3
                nx, ny, nz = nx + n[0] / 2, ny + n[1] / 2, nz + n[2] / 2
                for p in (a, b, c):
                    for i in range(3):
                        lo[i], hi[i] = min(lo[i], p[i]), max(hi[i], p[i])
            if acc_area > 0:
                nl = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
                lights["area"].append({"name": node["name"], "center": [cx / acc_area, cy / acc_area, cz / acc_area],
                                       "normal": [nx / nl, ny / nl, nz / nl], "area": acc_area,
                                       "min": lo, "max": hi, "radiance": sh["area"]})
    for k in list(g.keys()):
        if isinstance(g[k], list) and not g[k] and k not in ("scenes",):
            del g[k]
    if "samplers" in g and "textures" not in g:
        del g["samplers"]
    g["buffers"] = [{"uri": bin_name, "byteLength": len(buf)}]
    with open(os.path.join(out_dir, bin_name), "wb") as f:
        f.write(buf)
    with open(dst, "w", encoding="utf-8") as f:
        json.dump(g, f, ensure_ascii=False)
    with open(os.path.splitext(dst)[0] + ".lights.json", "w", encoding="utf-8") as f:
        json.dump(lights, f, ensure_ascii=False, indent=1)
    print("%s: 메시 %d, 삼각형 %d, 재질 %d, 그림 %d, 면광 %d, 뺀 모양 %d" % (
        dst, len(g.get("meshes", [])), tri_total, len(g.get("materials", [])), len(g.get("images", [])),
        len(lights["area"]), skipped))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("src")
    ap.add_argument("dst")
    ap.add_argument("--glass", choices=["real", "hide", "dark"], default="real",
                    help="유리(dielectric): real 빛 투과, hide 빼기, dark 어두운 반사면")
    ap.add_argument("--skip", default="", help="빼는 재질 이름 (쉼표로)")
    ap.add_argument("--sky-width", type=int, default=2048, help="하늘 HDR 가로 픽셀 (0이면 하늘을 굽지 않는다)")
    ap.add_argument("--sky-clamp", type=float, default=None, help="하늘 밝기 상한 (해를 따로 비출 때 하늘 속 해를 누른다)")
    a = ap.parse_args()
    convert(a.src, a.dst, a.glass, [s for s in a.skip.split(",") if s], a.sky_width, a.sky_clamp)


if __name__ == "__main__":
    main()
