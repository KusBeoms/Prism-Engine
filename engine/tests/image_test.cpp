// 그림 읽기(기능 7): 꼴마다 Pillow(libpng·libjpeg·libwebp)가 푼 기준과 견주고, 단순한 꼴은 바이트를 직접 만들어 본다.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "check.hpp"
#include "prism/gpu/half.hpp"
#include "prism/image/image.hpp"

#ifndef PRISM_IMAGE_FIXTURES
#error "PRISM_IMAGE_FIXTURES가 정의되어야 한다"
#endif

using namespace prism::image;

namespace {

std::string fx(const char* name) { return std::string(PRISM_IMAGE_FIXTURES) + "/" + name; }

bool load_ok(const char* name, Image* img) {
  std::string err;
  if (!load(fx(name), img, &err)) {
    std::fprintf(stderr, "  %s: %s\n", name, err.c_str());
    return false;
  }
  return true;
}

struct Diff {
  int max = 0;
  double mean = 0;
};

Diff diff(const Image& a, const Image& b, bool alpha = true) {
  Diff d;
  if (a.width != b.width || a.height != b.height || a.rgba8.size() != b.rgba8.size()) {
    d.max = 999;
    return d;
  }
  double sum = 0;
  size_t n = 0;
  for (size_t i = 0; i < a.rgba8.size(); ++i) {
    if (!alpha && i % 4 == 3) continue;
    const int e = std::abs(int(a.rgba8[i]) - int(b.rgba8[i]));
    d.max = std::max(d.max, e);
    sum += e;
    ++n;
  }
  d.mean = n ? sum / double(n) : 0;
  return d;
}

// 파일을 풀어 Pillow 기준과 견준다
void against_ref(const char* name, int max_err, double mean_err, bool alpha = true) {
  Image img, ref;
  CHECK(load_ok(name, &img));
  CHECK(load_ok((std::string(name) + ".ref.png").c_str(), &ref));
  const Diff d = diff(img, ref, alpha);
  std::printf("  %s: %ux%u 최대 차 %d, 평균 %.3f\n", name, img.width, img.height, d.max, d.mean);
  CHECK(d.max <= max_err);
  CHECK(d.mean <= mean_err);
}

void put32(std::vector<uint8_t>& v, uint32_t x) {
  for (int i = 0; i < 4; ++i) v.push_back(uint8_t(x >> (8 * i)));
}
void put64(std::vector<uint8_t>& v, uint64_t x) {
  put32(v, uint32_t(x));
  put32(v, uint32_t(x >> 32));
}
void put_str(std::vector<uint8_t>& v, const char* s) { v.insert(v.end(), s, s + std::strlen(s) + 1); }

}  // namespace

TEST_CASE("image: PNG 모든 꼴") {
  Image rgba, rgb, gray, pal, g16;
  CHECK(load_ok("rgba.png", &rgba));
  CHECK_EQ(rgba.width, 67u);
  CHECK_EQ(rgba.height, 45u);
  CHECK(load_ok("rgb.png", &rgb));
  CHECK_EQ(diff(rgba, rgb, false).max, 0);
  CHECK(load_ok("gray.png", &gray));
  CHECK(gray.rgba8[0] == gray.rgba8[1] && gray.rgba8[1] == gray.rgba8[2]);
  against_ref("palette.png", 0, 0.0);
  // 16비트 회색은 v*257로 저장했으니 높은 바이트가 8비트 회색과 같아야 한다
  CHECK(load_ok("gray16.png", &g16));
  CHECK_EQ(diff(g16, gray).max, 0);
  // 16비트 값도 그대로 남긴다 (높이 지도용): v*257이니 높은 바이트와 낮은 바이트가 같다
  CHECK_EQ(g16.gray16.size(), size_t(g16.width) * g16.height);
  CHECK_EQ(int(g16.gray16[0]), 3598);
  CHECK_EQ(int(g16.gray16[1]), 4626);
  CHECK_EQ(int(gray.gray16.size()), 0);
}

TEST_CASE("image: PNG 되읽기와 deflate 둘레") {
  // 무작위에 가까운 자료와 되풀이 자료를 줄였다 풀어 같아야 한다
  std::vector<uint8_t> raw(70000);
  uint32_t s = 1;
  for (size_t i = 0; i < raw.size(); ++i) {
    s = s * 1103515245u + 12345u;
    raw[i] = i < 30000 ? uint8_t(s >> 16) : uint8_t(i % 7);
  }
  for (int level : {0, 6}) {
    const auto z = deflate_zlib(raw, level);
    std::vector<uint8_t> back;
    std::string err;
    CHECK(inflate_zlib(z, &back, &err));
    CHECK(back == raw);
    if (level == 6) CHECK(z.size() < raw.size());
  }
}

TEST_CASE("image: JPEG 기본·점진·4:4:4·회색") {
  // 역DCT(실수)와 색 늘리기가 libjpeg와 달라 조금 차이 난다
  against_ref("baseline.jpg", 4, 0.5, false);
  against_ref("progressive.jpg", 4, 0.5, false);
  against_ref("444.jpg", 4, 0.2, false);
  against_ref("gray.jpg", 2, 0.1, false);
}

TEST_CASE("image: TGA 무압축·RLE") {
  Image ref, a, b;
  CHECK(load_ok("rgba.png", &ref));
  CHECK(load_ok("rgba.tga", &a));
  CHECK(load_ok("rle.tga", &b));
  CHECK_EQ(diff(ref, a).max, 0);
  CHECK_EQ(diff(ref, b).max, 0);
}

TEST_CASE("image: WebP 무손실·손실·알파·움직이는 그림") {
  against_ref("lossless.webp", 0, 0.0);
  against_ref("anim.webp", 0, 0.0);
  // 손실 판도 정수 계산이라 libwebp와 똑같이 나온다
  against_ref("lossy.webp", 0, 0.0);
  against_ref("lossy_alpha.webp", 0, 0.0);
}

TEST_CASE("image: Radiance HDR (무압축·새 RLE)") {
  // 2×1 그림: (1, 0.5, 0.25), (4, 4, 4)를 RGBE로
  std::string head = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 1 +X 2\n";
  std::vector<uint8_t> f(head.begin(), head.end());
  const uint8_t px[8] = {128, 64, 32, 129, 128, 128, 128, 131};
  f.insert(f.end(), px, px + 8);
  Image img;
  std::string err;
  CHECK(decode(f, &img, &err));
  CHECK(img.hdr());
  CHECK(std::fabs(img.rgbaf[0] - 1.0f) < 1e-3f);
  CHECK(std::fabs(img.rgbaf[1] - 0.5f) < 1e-3f);
  CHECK(std::fabs(img.rgbaf[4] - 4.0f) < 1e-3f);
  // 새 RLE (폭 8 이상): 16×1, 모두 같은 화소 (2, 2, 2)
  std::string h2 = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 1 +X 16\n";
  std::vector<uint8_t> g(h2.begin(), h2.end());
  g.insert(g.end(), {2, 2, 0, 16});
  for (uint8_t v : {uint8_t(128), uint8_t(128), uint8_t(128), uint8_t(130)}) g.insert(g.end(), {uint8_t(128 + 16), v});
  Image img2;
  CHECK(decode(g, &img2, &err));
  CHECK_EQ(img2.width, 16u);
  CHECK(std::fabs(img2.rgbaf[15 * 4] - 2.0f) < 1e-3f);
  to_rgba8(img2);
  CHECK_EQ(int(img2.rgba8[0]), 255);
}

namespace {
// 줄 단위 EXR을 만든다 (채널 A·B·G·R half, compression 0 없음 / 3 ZIP)
std::vector<uint8_t> make_exr(uint32_t w, uint32_t h, int compression, const std::vector<float>& rgba) {
  std::vector<uint8_t> f;
  put32(f, 20000630u);
  put32(f, 2);
  put_str(f, "channels");
  put_str(f, "chlist");
  std::vector<uint8_t> cl;
  for (const char* n : {"A", "B", "G", "R"}) {
    put_str(cl, n);
    put32(cl, 1);  // half
    put32(cl, 0);  // pLinear + 예약
    put32(cl, 1);
    put32(cl, 1);
  }
  cl.push_back(0);
  put32(f, uint32_t(cl.size()));
  f.insert(f.end(), cl.begin(), cl.end());
  put_str(f, "compression");
  put_str(f, "compression");
  put32(f, 1);
  f.push_back(uint8_t(compression));
  for (const char* n : {"dataWindow", "displayWindow"}) {
    put_str(f, n);
    put_str(f, "box2i");
    put32(f, 16);
    put32(f, 0);
    put32(f, 0);
    put32(f, w - 1);
    put32(f, h - 1);
  }
  put_str(f, "lineOrder");
  put_str(f, "lineOrder");
  put32(f, 1);
  f.push_back(0);
  f.push_back(0);  // 머리 끝
  const uint32_t lines = compression == 3 ? 16 : 1;
  const uint32_t chunks = (h + lines - 1) / lines;
  const size_t table = f.size();
  for (uint32_t i = 0; i < chunks; ++i) put64(f, 0);
  for (uint32_t c = 0; c < chunks; ++c) {
    const uint32_t y0 = c * lines, nl = std::min(lines, h - y0);
    std::vector<uint8_t> raw;
    for (uint32_t l = 0; l < nl; ++l)
      for (int ch : {3, 2, 1, 0})
        for (uint32_t x = 0; x < w; ++x) {
          const uint16_t hv = prism::gpu::to_half(rgba[(size_t(y0 + l) * w + x) * 4 + size_t(ch)]);
          raw.push_back(uint8_t(hv));
          raw.push_back(uint8_t(hv >> 8));
        }
    std::vector<uint8_t> data = raw;
    if (compression == 3) {
      std::vector<uint8_t> t(raw.size());
      const size_t half = (raw.size() + 1) / 2;
      for (size_t i = 0; i < raw.size(); ++i) (i & 1 ? t[half + i / 2] : t[i / 2]) = raw[i];
      std::vector<uint8_t> pr(t.size());
      pr[0] = t[0];
      for (size_t i = 1; i < t.size(); ++i) pr[i] = uint8_t(t[i] - t[i - 1] + 128);
      data = deflate_zlib(pr, 6);
      if (data.size() >= raw.size()) data = raw;
    }
    const uint64_t off = f.size();
    for (int i = 0; i < 8; ++i) f[table + c * 8 + size_t(i)] = uint8_t(off >> (8 * i));
    put32(f, y0);
    put32(f, uint32_t(data.size()));
    f.insert(f.end(), data.begin(), data.end());
  }
  return f;
}
}  // namespace

TEST_CASE("image: OpenEXR 무압축·ZIP") {
  const uint32_t w = 37, h = 21;
  std::vector<float> rgba(size_t(w) * h * 4);
  for (uint32_t y = 0; y < h; ++y)
    for (uint32_t x = 0; x < w; ++x) {
      float* p = &rgba[(size_t(y) * w + x) * 4];
      p[0] = float(x) / 8.0f;
      p[1] = float(y) * 0.25f;
      p[2] = (x + y) % 3 == 0 ? 10.0f : 0.125f;
      p[3] = 1.0f;
    }
  for (int comp : {0, 3}) {
    Image img;
    std::string err;
    const auto f = make_exr(w, h, comp, rgba);
    CHECK(decode(f, &img, &err));
    if (!err.empty()) std::fprintf(stderr, "  %s\n", err.c_str());
    CHECK_EQ(img.width, w);
    CHECK(img.hdr());
    float worst = 0;
    for (size_t i = 0; i < rgba.size() && i < img.rgbaf.size(); ++i)
      worst = std::max(worst, std::fabs(img.rgbaf[i] - rgba[i]) / std::max(1.0f, rgba[i]));
    CHECK(worst < 2e-3f);
  }
}

namespace {
std::vector<uint8_t> make_ktx2(uint32_t vk, uint32_t w, uint32_t h, const std::vector<uint8_t>& level) {
  std::vector<uint8_t> f = {0xAB, 'K', 'T', 'X', ' ', '2', '0', 0xBB, '\r', '\n', 0x1A, '\n'};
  put32(f, vk);
  put32(f, 1);
  put32(f, w);
  put32(f, h);
  put32(f, 0);  // 깊이
  put32(f, 0);  // 층
  put32(f, 1);  // 면
  put32(f, 1);  // 단계
  put32(f, 0);  // 초압축
  for (int i = 0; i < 4; ++i) put32(f, 0);  // dfd·kvd
  put64(f, 0);
  put64(f, 0);  // sgd
  put64(f, 104);
  put64(f, level.size());
  put64(f, level.size());
  f.insert(f.end(), level.begin(), level.end());
  return f;
}
}  // namespace

TEST_CASE("image: KTX2 RGBA8·BC1") {
  std::vector<uint8_t> lv = {255, 0, 0, 255, 0, 255, 0, 128, 0, 0, 255, 255, 10, 20, 30, 40};
  Image img;
  std::string err;
  CHECK(decode(make_ktx2(43, 2, 2, lv), &img, &err));
  CHECK(img.srgb);
  CHECK(img.rgba8 == lv);
  // BC1: 색0 빨강(565 0xF800), 색1 파랑(0x001F), 화소 번호 0,1,2,3 되풀이
  std::vector<uint8_t> bc = {0x00, 0xF8, 0x1F, 0x00, 0xE4, 0xE4, 0xE4, 0xE4};
  Image b;
  CHECK(decode(make_ktx2(131, 4, 4, bc), &b, &err));
  CHECK(b.block == Block::BC1);
  CHECK(decompress_blocks(b, &err));
  CHECK_EQ(int(b.rgba8[0]), 255);       // 0번 = 빨강
  CHECK_EQ(int(b.rgba8[4 + 2]), 255);   // 1번 = 파랑
  CHECK_EQ(int(b.rgba8[8 + 0]), 170);   // 2번 = 2/3 빨강
  CHECK_EQ(int(b.rgba8[12 + 2]), 170);  // 3번 = 2/3 파랑
  // BC7은 CPU로 풀지 않는다
  Image b7;
  CHECK(decode(make_ktx2(145, 4, 4, std::vector<uint8_t>(16, 0)), &b7, &err));
  CHECK(b7.block == Block::BC7);
  CHECK(!decompress_blocks(b7, &err));
}

TEST_CASE("image: 꼴 알아내기와 틀린 파일") {
  CHECK(is_image_path("a/b/Wall.PNG"));
  CHECK(is_image_path("x.webp"));
  CHECK(!is_image_path("x.fbx"));
  CHECK(!is_image_path("png"));
  Image img;
  std::string err;
  const std::vector<uint8_t> junk = {1, 2, 3, 4, 5, 6, 7, 8};
  CHECK(!decode(junk, &img, &err));
  CHECK(!err.empty());
  // 잘린 파일은 죽지 않고 실패해야 한다
  for (const char* name : {"rgba.png", "baseline.jpg", "progressive.jpg", "lossy.webp", "lossless.webp"}) {
    std::ifstream f(fx(name), std::ios::binary);
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    for (size_t cut : {size_t(20), bytes.size() / 2}) {
      std::vector<uint8_t> part(bytes.begin(), bytes.begin() + long(cut));
      Image t;
      std::string e;
      (void)decode(part, &t, &e);  // 결과는 상관없다 (죽지만 않으면 된다)
    }
  }
}

TEST_CASE("image: 밉 사슬 (sRGB 평균·법선 다시 정규화)") {
  // 2×2: 검정·흰색 체커 → 1×1은 선형 평균 0.5 → sRGB 188
  const std::vector<uint8_t> px = {0, 0, 0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0, 0, 0, 255};
  auto m = prism::image::mip_chain(px, 2, 2, prism::image::MipKind::Srgb);
  CHECK_EQ(m.size(), size_t(2));
  CHECK_EQ(m[1].size(), size_t(4));
  CHECK(std::abs(int(m[1][0]) - 188) <= 1);
  auto l = prism::image::mip_chain(px, 2, 2, prism::image::MipKind::Linear);
  CHECK(std::abs(int(l[1][0]) - 128) <= 1);
  // 67×45 → 33×22 → … → 1×1 (단계 7개)
  Image img;
  CHECK(load_ok("rgba.png", &img));
  auto chain = prism::image::mip_chain(img.rgba8, img.width, img.height, prism::image::MipKind::Srgb);
  CHECK_EQ(chain.size(), size_t(7));
  CHECK_EQ(chain.back().size(), size_t(4));
  CHECK_EQ(chain[1].size(), size_t(33 * 22 * 4));
  // 법선: 서로 기운 두 법선의 평균은 길이 1로 돌아온다
  const std::vector<uint8_t> nrm = {218, 128, 218, 255, 37, 128, 218, 255, 218, 128, 218, 255, 37, 128, 218, 255};
  auto n = prism::image::mip_chain(nrm, 2, 2, prism::image::MipKind::Normal);
  CHECK(std::abs(int(n[1][0]) - 128) <= 1);
  CHECK(n[1][2] >= 253);
}

TEST_CASE("image: BC1·BC3·BC4·BC5로 줄였다 풀면 원본에 가깝다") {
  Image src;
  CHECK(load_ok("rgba.png", &src));
  for (Block b : {Block::BC1, Block::BC3, Block::BC4, Block::BC5}) {
    Image c;
    c.width = src.width;
    c.height = src.height;
    c.block = b;
    c.blocks = prism::image::encode_blocks(src.rgba8, src.width, src.height, b);
    CHECK_EQ(c.blocks.size(), size_t((67 + 3) / 4) * ((45 + 3) / 4) * prism::image::block_bytes(b));
    std::string err;
    CHECK(prism::image::decompress_blocks(c, &err));
    // 쓰는 채널만 견준다
    const int channels = b == Block::BC4 ? 1 : b == Block::BC5 ? 2 : 3;
    double sum = 0;
    int mx = 0;
    for (size_t i = 0; i < size_t(src.width) * src.height; ++i) {
      for (int k = 0; k < channels; ++k) {
        const int d = std::abs(int(src.rgba8[i * 4 + size_t(k)]) - int(c.rgba8[i * 4 + size_t(k)]));
        sum += d;
        mx = std::max(mx, d);
      }
      if (b == Block::BC3) {
        const int d = std::abs(int(src.rgba8[i * 4 + 3]) - int(c.rgba8[i * 4 + 3]));
        sum += d;
        mx = std::max(mx, d);
      }
    }
    const double mean = sum / double(size_t(src.width) * src.height * size_t(channels + (b == Block::BC3)));
    std::printf("  BC%d: 평균 차 %.2f, 최대 %d\n", b == Block::BC1 ? 1 : b == Block::BC3 ? 3 : b == Block::BC4 ? 4 : 5, mean,
                mx);
    CHECK(mean < (b == Block::BC1 ? 5.0 : b == Block::BC3 ? 4.0 : 2.0));
  }
  // 한 색 블록은 정확히
  std::vector<uint8_t> flat(8 * 8 * 4);
  for (size_t i = 0; i < flat.size(); i += 4) {
    flat[i] = 200;
    flat[i + 1] = 100;
    flat[i + 2] = 40;
    flat[i + 3] = 255;
  }
  Image c;
  c.width = c.height = 8;
  c.block = Block::BC1;
  c.blocks = prism::image::encode_blocks(flat, 8, 8, Block::BC1);
  std::string err;
  CHECK(prism::image::decompress_blocks(c, &err));
  CHECK(std::abs(int(c.rgba8[0]) - 200) <= 4 && std::abs(int(c.rgba8[1]) - 100) <= 2 && std::abs(int(c.rgba8[2]) - 40) <= 4);
  CHECK(!prism::image::has_alpha(flat));
}
