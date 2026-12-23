#!/usr/bin/env python3
"""실사 시연 장면(욕실 실내, 파리 거리)을 prism_render 대본으로 만들고 돌린다.

  python3 tools/showcase/build_scenes.py --assets <받은 폴더> --out <사진 폴더> [--only bathroom|bistro]
      [--size 1920x1080] [--samples 64] [--pt-size 1280x720] [--pt-samples 256]
      [--modes raster,raytracing,path_tracing] [--cameras 이름,…] [--dry]

<받은 폴더>는 tools/showcase/fetch_assets.sh가 받고 pbrt2gltf.py로 바꾼 곳이다 (pbrt-v4-scenes 복제본).
대본은 에디터·MCP와 같은 명령(scene.new, file.import, scene.create, render.settings, viewer.camera.set,
view.screenshot)만 쓴다. 씬도 <받은 폴더>/<장면>.prism.json으로 남긴다(file.save.as).
"""
import argparse
import json
import math
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))


def light_node(name, typ, pos, rot, comp):
    light = {"type": typ}
    light.update(comp)
    return {"command": "scene.create", "args": {"name": name, "shape": "light", "position": pos, "select": False,
                                                 "components": {"light": light,
                                                                "transform": {"position": pos, "rotation": rot,
                                                                              "scale": [1, 1, 1]}}}}


def bathroom(assets):
    d = os.path.join(assets, "contemporary-bathroom")
    lights = json.load(open(os.path.join(d, "bathroom.lights.json")))
    cmds = [
        {"command": "scene.new", "args": {"name": "욕실"}},
        {"command": "file.import", "args": {"path": os.path.join(d, "bathroom.gltf"), "unit": "m", "up": "y"}},
        {"command": "view.isolate", "args": {"on": True}},
    ]
    # 창: pbrt 장면은 창 유리 자리에 빛나는 판(재질 light)을 두었다. 변환 때 그 판을 빼(--skip light) 하늘과 해가
    # 창으로 들어오게 하고, 하늘빛을 받쳐 주는 사각 면광을 창 안쪽에 둔다. 노드 -Y가 빛 쪽, +X가 가로 → z축 90°.
    cmds.append(light_node("창 하늘빛", "rect", [-2.45, 1.405, -1.393], [0, 0, 90],
                           {"width": 1.6, "height": 0.8, "intensity": 2500, "unit": "lm",
                            "use_temperature": True, "temperature": 7500, "range": 10}))
    for a in lights["area"]:  # 전구 필라멘트: 작은 점광원
        cmds.append(light_node("전구", "point", a["center"], [0, 0, 0],
                               {"intensity": 250, "unit": "lm", "use_temperature": True, "temperature": 2700,
                                "range": 6}))
    # 방 전체 프로브 (래스터 간접광)
    cmds.append({"command": "scene.create", "args": {
        "name": "프로브", "shape": "probe_volume", "position": [0, 1.4, -1.35], "select": False,
        "components": {"probe_volume": {"size": [5.2, 2.9, 2.5], "counts": [8, 4, 4], "intensity": 1}}}})
    cam = lights["camera"]
    settings = {"sky_mode": "physical", "sun_elevation": 38, "sun_azimuth": -75, "sun_intensity": 3,
                "auto_exposure": True, "auto_key": 0.3, "adapt_up": 50, "adapt_down": 50, "bloom": 0.05, "tonemap": "aces", "taa": True,
                "shadow_distance": 20, "shadow_resolution": 2048, "env_intensity": 1}
    return {"name": "bathroom", "title": "욕실", "commands": cmds, "settings": settings,
            "cameras": [{"name": "main", "eye": cam["eye"], "target": cam["target"], "fov": cam["fov"]},
                        {"name": "mirror", "eye": [1.6, 1.55, -0.45], "target": [-0.8, 1.1, -2.4], "fov": 60}]}


def bistro(assets):
    d = os.path.join(assets, "bistro")
    lights = json.load(open(os.path.join(d, "bistro.lights.json")))
    sky = lights["infinite"][0] if lights["infinite"] else {}
    cmds = [
        {"command": "scene.new", "args": {"name": "파리 거리"}},
        {"command": "file.import", "args": {"path": os.path.join(d, "bistro.gltf"), "unit": "m", "up": "y"}},
        {"command": "view.isolate", "args": {"on": True}},
    ]
    settings = {"sky_mode": "image" if sky.get("hdr") else "physical", "auto_exposure": True, "auto_key": 0.08,
                "adapt_up": 50, "adapt_down": 50,  # 표본 수와 상관없이 같은 노출
                "grade_contrast": 1.12, "grade_saturation": 1.06, "grade_temperature": 0.05,
                "bloom": 0.04, "tonemap": "aces", "taa": True, "shadow_distance": 120, "shadow_resolution": 2048,
                "sun_intensity": 3, "env_intensity": 0.85}
    if sky.get("hdr"):
        settings.update({"sky_image": os.path.join(d, sky["hdr"]), "sky_image_rotation": 0, "sky_image_intensity": 1.5,
                         "sun_elevation": round(sky["sun_elevation"], 2), "sun_azimuth": round(sky["sun_azimuth"], 2)})
    else:
        settings.update({"sun_elevation": 50, "sun_azimuth": 160})
    cam = lights["camera"]
    return {"name": "bistro", "title": "파리 거리", "commands": cmds, "settings": settings,
            "cameras": [{"name": "vespa", "eye": cam["eye"], "target": cam["target"], "fov": cam["fov"]},
                        {"name": "cafe", "eye": [-11.7, 2.5, 6.5], "target": [-8.5, 2.8, 8], "fov": 53},
                        {"name": "street", "eye": [8, 3.9, -35], "target": [9.6, 3.9, -25], "fov": 60}]}


MODES = {
    "raster": {"mode": "raster"},
    "raytracing": {"mode": "raytracing", "rt_reflections": True, "rt_ao": True, "rt_gi": True,
                   "rt_reflection_roughness": 0.6, "rt_ao_radius": 0.6, "rt_ao_rays": 4, "rt_sun_angle": 0.5,
                   "rt_gi_history": 64},
    "path_tracing": {"mode": "path_tracing", "path_bounces": 4},
}


def script(scene, out, size, samples, modes, cameras, save, pt_size=None, pt_samples=None):
    cmds = list(scene["commands"])
    cmds.append({"command": "render.settings", "args": scene["settings"]})
    cmds.append({"frames": 2})
    if save:
        cmds.append({"command": "file.save.as", "args": {"path": save}})
    for mode in modes:
        cmds.append({"command": "render.settings", "args": MODES[mode]})
        if mode != "path_tracing":
            cmds.append({"command": "probe.bake", "args": {}})
            cmds.append({"frames": 40})
        for cam in scene["cameras"]:
            if cameras and cam["name"] not in cameras:
                continue
            cmds.append({"command": "viewer.camera.set", "args": {"target": cam["target"], "eye": cam["eye"],
                                                                  "fov": cam["fov"]}})
            w, h = pt_size if mode == "path_tracing" and pt_size else size
            n = (pt_samples or samples) if mode == "path_tracing" else samples if mode != "raster" else max(8, samples // 8)
            cmds.append({"command": "view.screenshot", "args": {
                "width": w, "height": h, "samples": n,
                "path": os.path.join(out, "prism-real-%s-%s-%s.png" % (scene["name"], cam["name"], mode.replace("_", "")))}})
    return {"width": 640, "height": 360, "commands": cmds}


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--assets", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--only", default="")
    ap.add_argument("--size", default="1920x1080")
    ap.add_argument("--samples", type=int, default=64, help="레이트레이싱 프레임 수 (래스터는 1/8)")
    ap.add_argument("--pt-size", default="", help="경로 추적 사진 크기 (없으면 --size)")
    ap.add_argument("--pt-samples", type=int, default=0, help="경로 추적 표본 수 (없으면 --samples)")
    ap.add_argument("--modes", default="raster,raytracing,path_tracing")
    ap.add_argument("--cameras", default="")
    ap.add_argument("--render", default=os.path.join(ROOT, "build", "native", "engine", "apps", "viewer", "prism_render"))
    ap.add_argument("--dry", action="store_true", help="대본만 쓰고 돌리지 않는다")
    a = ap.parse_args()
    size = tuple(int(x) for x in a.size.split("x"))
    os.makedirs(a.out, exist_ok=True)
    scenes = [f(a.assets) for f in (bathroom, bistro) if not a.only or f.__name__ in a.only.split(",")]
    for sc in scenes:
        save = os.path.join(a.assets, sc["name"] + ".prism.json")
        pt_size = tuple(int(x) for x in a.pt_size.split("x")) if a.pt_size else None
        sc_script = script(sc, os.path.abspath(a.out), size, a.samples, a.modes.split(","),
                           [c for c in a.cameras.split(",") if c], save, pt_size, a.pt_samples or None)
        path = os.path.join(a.out, "script-%s.json" % sc["name"])
        json.dump(sc_script, open(path, "w"), ensure_ascii=False, indent=1)
        print("대본:", path)
        if not a.dry:
            r = subprocess.run([a.render, path])
            if r.returncode != 0:
                sys.exit(r.returncode)


if __name__ == "__main__":
    main()
