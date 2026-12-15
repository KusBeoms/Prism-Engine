#include "triangle.hpp"

#include <array>
#include <cstdio>
#include <vector>

#include "prism/shaders/prism_shaders.hpp"

namespace prism::triangle {

gpu::TextureHandle draw(gpu::Device& device) {
  gpu::TextureHandle target = device.create_texture({kWidth, kHeight, gpu::Format::RGBA8Unorm});
  if (target.id == 0) return {};
  gpu::PipelineDesc pd;
  pd.shader = &shaders::triangle;
  gpu::PipelineHandle pipeline = device.create_pipeline(pd);
  if (pipeline.id == 0) return {};
  gpu::PassDesc pass;
  pass.color = target;
  const gpu::Draw draw{pipeline, 3};
  device.render(pass, std::span(&draw, 1));
  return target;
}

namespace {

std::array<uint8_t, 4> at(std::span<const uint8_t> rgba, uint32_t width, uint32_t x, uint32_t y) {
  size_t i = (size_t(y) * width + x) * 4;
  return {rgba[i], rgba[i + 1], rgba[i + 2], rgba[i + 3]};
}

// NDC (x 오른쪽, y 위쪽)를 픽셀 좌표로. 그림의 위쪽이 0번 줄이다.
std::array<uint32_t, 2> to_pixel(float nx, float ny, uint32_t width, uint32_t height) {
  float px = (nx * 0.5f + 0.5f) * float(width);
  float py = (0.5f - ny * 0.5f) * float(height);
  return {uint32_t(px), uint32_t(py)};
}

std::string describe(const char* what, std::array<uint8_t, 4> c) {
  char buf[128];
  std::snprintf(buf, sizeof buf, "%s: (%u,%u,%u,%u)", what, c[0], c[1], c[2], c[3]);
  return buf;
}

}  // namespace

std::string check(std::span<const uint8_t> rgba, uint32_t width, uint32_t height) {
  if (rgba.size() != size_t(width) * height * 4) return "픽셀 수가 맞지 않음";
  for (auto [x, y] : {std::array<uint32_t, 2>{2, 2}, {width - 3, 2}, {2, height - 3}, {width - 3, height - 3}}) {
    auto c = at(rgba, width, x, y);
    if (c[0] > 8 || c[1] > 8 || c[2] > 8) return describe("모서리가 검정이 아님", c);
  }
  auto center = at(rgba, width, width / 2, height / 2);
  if (int(center[0]) + center[1] + center[2] < 120) return describe("가운데가 칠해지지 않음", center);
  // 꼭짓점 (0,0.8) 빨강, (-0.8,-0.8) 초록, (0.8,-0.8) 파랑. 안쪽으로 조금 들어간 점을 본다.
  struct Probe { float x, y; int channel; const char* name; };
  for (Probe p : {Probe{0.0f, 0.70f, 0, "위 꼭짓점이 빨강이 아님"}, Probe{-0.70f, -0.75f, 1, "왼쪽 아래가 초록이 아님"},
                  Probe{0.70f, -0.75f, 2, "오른쪽 아래가 파랑이 아님"}}) {
    auto [x, y] = to_pixel(p.x, p.y, width, height);
    auto c = at(rgba, width, x, y);
    int v = c[size_t(p.channel)];
    int o1 = c[size_t((p.channel + 1) % 3)], o2 = c[size_t((p.channel + 2) % 3)];
    if (v < 128 || v <= o1 * 2 || v <= o2 * 2) return describe(p.name, c);
  }
  return {};
}

namespace {

uint32_t crc32(const uint8_t* data, size_t n, uint32_t crc = 0) {
  static uint32_t table[256];
  static bool ready = false;
  if (!ready) {
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      table[i] = c;
    }
    ready = true;
  }
  crc = ~crc;
  for (size_t i = 0; i < n; ++i) crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
  return ~crc;
}

void put32(std::vector<uint8_t>& out, uint32_t v) {
  for (int s = 24; s >= 0; s -= 8) out.push_back(uint8_t(v >> s));
}

void chunk(std::vector<uint8_t>& out, const char type[4], const std::vector<uint8_t>& data) {
  put32(out, uint32_t(data.size()));
  size_t start = out.size();
  out.insert(out.end(), type, type + 4);
  out.insert(out.end(), data.begin(), data.end());
  put32(out, crc32(out.data() + start, out.size() - start));
}

}  // namespace

bool write_png(const std::string& path, std::span<const uint8_t> rgba, uint32_t width, uint32_t height) {
  // 줄마다 필터 바이트 0을 붙인 원본 데이터
  std::vector<uint8_t> raw;
  raw.reserve(size_t(height) * (width * 4 + 1));
  for (uint32_t y = 0; y < height; ++y) {
    raw.push_back(0);
    const uint8_t* row = rgba.data() + size_t(y) * width * 4;
    raw.insert(raw.end(), row, row + width * 4);
  }
  // zlib: 압축 없는 블록들 + adler32
  std::vector<uint8_t> z = {0x78, 0x01};
  for (size_t off = 0; off < raw.size() || off == 0; off += 65535) {
    size_t len = std::min<size_t>(65535, raw.size() - off);
    z.push_back(off + len >= raw.size() ? 1 : 0);
    z.push_back(uint8_t(len));
    z.push_back(uint8_t(len >> 8));
    z.push_back(uint8_t(~len));
    z.push_back(uint8_t(~len >> 8));
    z.insert(z.end(), raw.begin() + long(off), raw.begin() + long(off + len));
    if (raw.empty()) break;
  }
  uint32_t a = 1, b = 0;
  for (uint8_t v : raw) {
    a = (a + v) % 65521;
    b = (b + a) % 65521;
  }
  put32(z, (b << 16) | a);

  std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  std::vector<uint8_t> ihdr;
  put32(ihdr, width);
  put32(ihdr, height);
  ihdr.insert(ihdr.end(), {8, 6, 0, 0, 0});  // 8비트, RGBA
  chunk(png, "IHDR", ihdr);
  chunk(png, "IDAT", z);
  chunk(png, "IEND", {});
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return false;
  bool ok = std::fwrite(png.data(), 1, png.size(), f) == png.size();
  return std::fclose(f) == 0 && ok;
}

}  // namespace prism::triangle
