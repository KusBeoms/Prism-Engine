#include "image.hpp"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace prism::image {

Rgba at(std::span<const uint8_t> rgba, uint32_t width, uint32_t x, uint32_t y) {
  size_t i = (size_t(y) * width + x) * 4;
  return {rgba[i], rgba[i + 1], rgba[i + 2], rgba[i + 3]};
}

std::array<uint32_t, 2> to_pixel(float nx, float ny, uint32_t width, uint32_t height) {
  float px = (nx * 0.5f + 0.5f) * float(width);
  float py = (0.5f - ny * 0.5f) * float(height);
  auto clamp = [](float v, uint32_t n) { return uint32_t(std::clamp(v, 0.0f, float(n - 1))); };
  return {clamp(px, width), clamp(py, height)};
}

std::string describe(const char* what, Rgba c) {
  char buf[160];
  std::snprintf(buf, sizeof buf, "%s: (%u,%u,%u,%u)", what, c[0], c[1], c[2], c[3]);
  return buf;
}

bool dominant(Rgba c, int channel, int v_min, float ratio) {
  int v = c[size_t(channel)];
  int o1 = c[size_t((channel + 1) % 3)], o2 = c[size_t((channel + 2) % 3)];
  return v >= v_min && float(v) > float(o1) * ratio && float(v) > float(o2) * ratio;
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

}  // namespace prism::image
