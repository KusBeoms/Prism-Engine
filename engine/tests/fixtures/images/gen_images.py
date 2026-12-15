# 그림 읽기 테스트의 기준 파일을 만든다 (Pillow 필요: python3 gen_images.py).
# 각 꼴의 파일과, Pillow(libpng·libjpeg·libwebp)가 푼 결과를 *.ref.png로 남긴다.
import math, os, random
from PIL import Image

here = os.path.dirname(os.path.abspath(__file__))
W, H = 67, 45
random.seed(7)
img = Image.new("RGBA", (W, H))
px = img.load()
for y in range(H):
    for x in range(W):
        r = int(255 * x / (W - 1))
        g = int(255 * y / (H - 1))
        b = int(128 + 127 * math.sin(x * 0.3) * math.cos(y * 0.2))
        if (x - 40) ** 2 + (y - 20) ** 2 < 120:
            r, g, b = 250, 240, 20
        if 5 <= x < 20 and 30 <= y < 40:
            r, g, b = 10, 20, 200
        n = random.randint(-6, 6)
        a = 255 if x < 50 else int(255 * (66 - x) / 16)
        px[x, y] = (max(0, min(255, r + n)), max(0, min(255, g + n)), max(0, min(255, b + n)), a)

def out(name):
    return os.path.join(here, name)

img.save(out("rgba.png"))
img.convert("RGB").save(out("rgb.png"))
img.convert("L").save(out("gray.png"))
img.convert("P", palette=Image.ADAPTIVE, colors=16).save(out("palette.png"))
# 참 16비트 회색: L 값 v를 v*257로 (높은 바이트가 gray.png와 같다)
Image.eval(img.convert("L").convert("I"), lambda v: v * 257).convert("I;16").save(out("gray16.png"))
rgb = img.convert("RGB")
rgb.save(out("baseline.jpg"), quality=85)
rgb.save(out("progressive.jpg"), quality=85, progressive=True)
rgb.save(out("444.jpg"), quality=90, subsampling=0)
img.convert("L").save(out("gray.jpg"), quality=85)
img.save(out("rgba.tga"))
img.save(out("rle.tga"), compression="tga_rle")
rgb.save(out("lossy.webp"), quality=80, method=4)
img.save(out("lossy_alpha.webp"), quality=80, method=4)
img.save(out("lossless.webp"), lossless=True)
frames = [img, img.transpose(Image.FLIP_LEFT_RIGHT)]
frames[0].save(out("anim.webp"), save_all=True, append_images=frames[1:], duration=100, lossless=True)
for name in ["baseline.jpg", "progressive.jpg", "444.jpg", "gray.jpg", "lossy.webp", "lossy_alpha.webp",
             "lossless.webp", "anim.webp", "palette.png"]:
    Image.open(out(name)).convert("RGBA").save(out(name + ".ref.png"))
print("ok")
