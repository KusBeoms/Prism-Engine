#!/usr/bin/env python3
"""달 앞면 그림(engine/apps/scene/moon_near.png)을 다시 만든다.

자료: NASA 과학 시각화 스튜디오 "CGI Moon Kit" (https://svs.gsfc.nasa.gov/4720)
  lroc_color_poles_4k.tif  LRO 광각 카메라(LROC WAC)의 색
  ldem_16_uint.tif         LRO 레이저 고도계(LOLA)의 높이 (0.5 m 단위, 반지름 1737.4 km 기준 + 10 km)
라이선스: NASA가 만든 자료라 미국에서 저작권이 없다 (https://www.nasa.gov/nasa-brand-center/images-and-media/).
출처 표기: NASA's Scientific Visualization Studio (LRO, LROC, LOLA).

결과: 지구에서 본 앞면의 정사영 512×512 RGBA8. 위가 달 북쪽, 오른쪽이 달 동경(위난의 바다 쪽).
  r  반사율 (sRGB 부호화, 앞면의 가장 밝은 곳 가까이가 1)
  g  법선의 동쪽 기울기, b 북쪽 기울기 (0.5가 평평, 기울기 ±SLOPE)
  a  색: 빨강/파랑 비 (0.5가 앞면 평균, 바다의 푸르고 붉은 차이)

쓰는 법: uv run --with numpy,tifffile,imagecodecs tools/moon/build_moon_map.py lroc_color_poles_4k.tif ldem_16_uint.tif
"""
import os, struct, sys, zlib

import numpy as np
import tifffile

SIZE = 512
SUPER = 4       # 칸마다 4×4 표본
SLOPE = 0.5     # shaders/night_sky.wgsl의 kMoonSlope와 같다
RADIUS_M = 1737400.0


def sample(img, lon, lat):
    """등장방형(가운데가 경도 0) 쌍선형"""
    h, w = img.shape
    x = (lon / (2 * np.pi) + 0.5) * w - 0.5
    y = np.clip((0.5 - lat / np.pi) * h - 0.5, 0, h - 1.001)
    x0, y0 = np.floor(x).astype(int), np.floor(y).astype(int)
    fx, fy = x - x0, y - y0
    a = img[y0, x0 % w] * (1 - fx) + img[y0, (x0 + 1) % w] * fx
    b = img[y0 + 1, x0 % w] * (1 - fx) + img[y0 + 1, (x0 + 1) % w] * fx
    return a * (1 - fy) + b * fy


def box(a, k):
    return a.reshape(a.shape[0] // k, k, a.shape[1] // k, k).mean((1, 3))


def png(path, rgba):
    h, w, _ = rgba.shape
    rows = bytearray()
    prev = np.zeros(w * 4, np.uint8)
    for r in rgba.reshape(h, -1):  # 위 줄과의 차 (필터 2)
        rows += b"\x02" + (r - prev).astype(np.uint8).tobytes()
        prev = r
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(bytes(rows), 9)) + chunk(b"IEND", b""))


def main():
    color = tifffile.imread(sys.argv[1])[..., :3].astype(np.float64) / 255
    height = tifffile.imread(sys.argv[2]).astype(np.float64) * 0.5
    linear = np.where(color <= 0.04045, color / 12.92, ((color + 0.055) / 1.055) ** 2.4)

    n = SIZE * SUPER
    g = (np.arange(n) + 0.5) / n * 2 - 1
    x, y = np.meshgrid(g, -g)
    r = np.hypot(x, y)
    k = np.where(r > 0.9995, 0.9995 / np.maximum(r, 1e-9), 1.0)  # 원반 밖은 가장자리 값을 늘인다 (밉이 번지지 않게)
    x, y = x * k, y * k
    z = np.sqrt(1 - x * x - y * y)
    lon, lat = np.arctan2(x, z), np.arcsin(y)

    rgb = np.stack([box(sample(linear[..., c], lon, lat), SUPER) for c in range(3)], -1)
    lum = rgb @ [0.2126, 0.7152, 0.0722]
    inside = box((r < 0.97).astype(float), SUPER) > 0.99
    albedo = np.clip(lum / np.percentile(lum[inside], 99.7), 0, 1)
    ratio = rgb[..., 0] / np.maximum(rgb[..., 2], 1e-4)
    tone = np.clip(0.5 * ratio / ratio[inside].mean(), 0, 1)

    # 높이의 동·북 기울기 (구면 위 거리로 나눈다)
    h, w = height.shape
    lats = (0.5 - (np.arange(h) + 0.5) / h) * np.pi
    east = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) / (4 * np.pi / w * RADIUS_M * np.maximum(np.cos(lats), 0.02))[:, None]
    north = -np.gradient(height, axis=0) / (np.pi / h * RADIUS_M)
    se, sn = (box(sample(s, lon, lat), SUPER) for s in (east, north))

    enc = np.where(albedo <= 0.0031308, albedo * 12.92, 1.055 * albedo ** (1 / 2.4) - 0.055)
    out = np.stack([enc, 0.5 + 0.5 * np.clip(se / SLOPE, -1, 1), 0.5 + 0.5 * np.clip(sn / SLOPE, -1, 1), tone], -1)
    path = os.path.join(os.path.dirname(__file__), "../../engine/apps/scene/moon_near.png")
    out = np.round(out * 255)
    out[..., 1:] = np.clip(np.round(out[..., 1:] / 4) * 4, 0, 255)  # 64단계면 넉넉하다 (파일이 줄어든다)
    png(path, out.astype(np.uint8))
    print(f"{os.path.getsize(path)} 바이트, 반사율 평균 {albedo[inside].mean():.3f}, "
          f"기울기 표준편차 {se[inside].std():.3f} {sn[inside].std():.3f}, 최대 {abs(se[inside]).max():.2f}")


main()
