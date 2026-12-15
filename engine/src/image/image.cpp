// 그림 꼴 알아내기, 파일 읽기, 8비트·float 바꾸기, BC 블록 풀기.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>

#include "prism/image/image.hpp"

namespace prism::image {
namespace {
bool starts(std::span<const uint8_t> d, const char* s, size_t at = 0) {
  const size_t n = std::strlen(s);
  return d.size() >= at + n && std::memcmp(d.data() + at, s, n) == 0;
}

std::string lower_ext(std::string_view path) {
  const size_t dot = path.rfind('.');
  const size_t slash = path.find_last_of("/\\");
  if (dot == std::string_view::npos || (slash != std::string_view::npos && dot < slash)) return {};
  std::string e(path.substr(dot + 1));
  for (char& c : e) c = char(std::tolower(static_cast<unsigned char>(c)));
  return e;
}

float srgb_to_linear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }
float linear_to_srgb(float c) {
  c = std::clamp(c, 0.0f, 1.0f);
  return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
}

// 565 → 8비트 RGB
void rgb565(uint16_t v, uint8_t* o) {
  const int r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
  o[0] = uint8_t((r << 3) | (r >> 2));
  o[1] = uint8_t((g << 2) | (g >> 4));
  o[2] = uint8_t((b << 3) | (b >> 2));
}

// BC1 색 블록 (8바이트) → 16화소 RGBA. bc1_alpha면 c0<=c1일 때 3번이 투명이다.
void bc1_color(const uint8_t* b, uint8_t (*px)[4], bool bc1_alpha) {
  const uint16_t c0 = uint16_t(b[0] | (b[1] << 8)), c1 = uint16_t(b[2] | (b[3] << 8));
  uint8_t pal[4][4];
  rgb565(c0, pal[0]);
  rgb565(c1, pal[1]);
  pal[0][3] = pal[1][3] = 255;
  if (c0 > c1 || !bc1_alpha) {
    for (int k = 0; k < 3; ++k) {
      pal[2][k] = uint8_t((2 * pal[0][k] + pal[1][k] + 1) / 3);
      pal[3][k] = uint8_t((pal[0][k] + 2 * pal[1][k] + 1) / 3);
    }
    pal[2][3] = pal[3][3] = 255;
  } else {
    for (int k = 0; k < 3; ++k) {
      pal[2][k] = uint8_t((pal[0][k] + pal[1][k]) / 2);
      pal[3][k] = 0;
    }
    pal[2][3] = 255;
    pal[3][3] = 0;
  }
  const uint32_t bits = uint32_t(b[4]) | (uint32_t(b[5]) << 8) | (uint32_t(b[6]) << 16) | (uint32_t(b[7]) << 24);
  for (int i = 0; i < 16; ++i) std::memcpy(px[i], pal[(bits >> (2 * i)) & 3], 4);
}

// BC4 한 채널 블록 (8바이트) → 16 값
void bc4_channel(const uint8_t* b, uint8_t* v) {
  const int a0 = b[0], a1 = b[1];
  int pal[8] = {a0, a1};
  if (a0 > a1) {
    for (int i = 1; i < 7; ++i) pal[i + 1] = ((7 - i) * a0 + i * a1 + 3) / 7;
  } else {
    for (int i = 1; i < 5; ++i) pal[i + 1] = ((5 - i) * a0 + i * a1 + 2) / 5;
    pal[6] = 0;
    pal[7] = 255;
  }
  uint64_t bits = 0;
  for (int i = 0; i < 6; ++i) bits |= uint64_t(b[2 + i]) << (8 * i);
  for (int i = 0; i < 16; ++i) v[i] = uint8_t(pal[(bits >> (3 * i)) & 7]);
}
}  // namespace

bool decode(std::span<const uint8_t> d, Image* out, std::string* error) {
  *out = Image{};
  if (d.size() >= 8 && d[0] == 137 && starts(d, "PNG", 1)) return decode_png(d, out, error);
  if (d.size() >= 3 && d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF) return decode_jpeg(d, out, error);
  if (starts(d, "#?RADIANCE") || starts(d, "#?RGBE")) return decode_hdr(d, out, error);
  if (d.size() >= 4 && d[0] == 0x76 && d[1] == 0x2F && d[2] == 0x31 && d[3] == 0x01) return decode_exr(d, out, error);
  if (d.size() >= 12 && d[0] == 0xAB && starts(d, "KTX 20", 1)) return decode_ktx2(d, out, error);
  if (starts(d, "RIFF") && starts(d, "WEBP", 8)) return decode_webp(d, out, error);
  // TGA는 머리 표지가 없다: 꼴 번호로 짐작한다
  if (d.size() >= 18 && (d[2] == 1 || d[2] == 2 || d[2] == 3 || d[2] == 9 || d[2] == 10 || d[2] == 11) && d[1] <= 1)
    return decode_tga(d, out, error);
  if (error) *error = "모르는 그림 꼴";
  return false;
}

bool load(const std::string& path, Image* out, std::string* error) {
  std::ifstream f(path, std::ios::binary);
  if (!f) {
    if (error) *error = "파일을 열 수 없음: " + path;
    return false;
  }
  std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  if (!decode(bytes, out, error)) return false;
  if (out->format.empty()) out->format = lower_ext(path);
  return true;
}

const std::vector<std::string>& extensions() {
  static const std::vector<std::string> e = {"png", "jpg", "jpeg", "ktx2", "hdr", "exr", "tga", "webp"};
  return e;
}

bool is_image_path(std::string_view path) {
  const std::string e = lower_ext(path);
  const auto& all = extensions();
  return std::find(all.begin(), all.end(), e) != all.end();
}

void to_rgba8(Image& img) {
  if (img.rgbaf.empty()) return;
  const size_t n = size_t(img.width) * img.height;
  img.rgba8.resize(n * 4);
  for (size_t i = 0; i < n; ++i) {
    for (int k = 0; k < 3; ++k)
      img.rgba8[i * 4 + size_t(k)] = uint8_t(std::lround(linear_to_srgb(img.rgbaf[i * 4 + size_t(k)]) * 255.0f));
    img.rgba8[i * 4 + 3] = uint8_t(std::lround(std::clamp(img.rgbaf[i * 4 + 3], 0.0f, 1.0f) * 255.0f));
  }
  img.rgbaf.clear();
  img.rgbaf.shrink_to_fit();
  img.srgb = true;
}

void to_rgbaf(Image& img) {
  if (img.rgba8.empty()) return;
  const size_t n = size_t(img.width) * img.height;
  img.rgbaf.resize(n * 4);
  for (size_t i = 0; i < n; ++i) {
    for (int k = 0; k < 3; ++k) {
      const float c = img.rgba8[i * 4 + size_t(k)] / 255.0f;
      img.rgbaf[i * 4 + size_t(k)] = img.srgb ? srgb_to_linear(c) : c;
    }
    img.rgbaf[i * 4 + 3] = img.rgba8[i * 4 + 3] / 255.0f;
  }
  img.rgba8.clear();
  img.rgba8.shrink_to_fit();
}

bool decompress_blocks(Image& img, std::string* error) {
  if (img.block == Block::None) return true;
  if (img.block == Block::BC7) {
    if (error) *error = "BC7 블록은 CPU에서 풀지 못함 (GPU로 바로 올린다)";
    return false;
  }
  const uint32_t bw = (img.width + 3) / 4, bh = (img.height + 3) / 4;
  const uint32_t bb = block_bytes(img.block);
  if (img.blocks.size() < size_t(bw) * bh * bb) {
    if (error) *error = "블록 자료가 모자람";
    return false;
  }
  std::vector<uint8_t> rgba(size_t(img.width) * img.height * 4);
  for (uint32_t by = 0; by < bh; ++by) {
    for (uint32_t bx = 0; bx < bw; ++bx) {
      const uint8_t* b = img.blocks.data() + (size_t(by) * bw + bx) * bb;
      uint8_t px[16][4];
      switch (img.block) {
        case Block::BC1: bc1_color(b, px, true); break;
        case Block::BC3: {
          bc1_color(b + 8, px, false);
          uint8_t a[16];
          bc4_channel(b, a);
          for (int i = 0; i < 16; ++i) px[i][3] = a[i];
          break;
        }
        case Block::BC4: {
          uint8_t r[16];
          bc4_channel(b, r);
          for (int i = 0; i < 16; ++i) px[i][0] = px[i][1] = px[i][2] = r[i], px[i][3] = 255;
          break;
        }
        case Block::BC5: {
          uint8_t r[16], g[16];
          bc4_channel(b, r);
          bc4_channel(b + 8, g);
          for (int i = 0; i < 16; ++i) {
            px[i][0] = r[i];
            px[i][1] = g[i];
            // 노멀맵: z를 되살린다
            const float x = r[i] / 127.5f - 1.0f, y = g[i] / 127.5f - 1.0f;
            const float z = std::sqrt(std::max(0.0f, 1.0f - x * x - y * y));
            px[i][2] = uint8_t(std::lround((z * 0.5f + 0.5f) * 255.0f));
            px[i][3] = 255;
          }
          break;
        }
        default: break;
      }
      for (uint32_t i = 0; i < 16; ++i) {
        const uint32_t x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
        if (x < img.width && y < img.height) std::memcpy(&rgba[(size_t(y) * img.width + x) * 4], px[i], 4);
      }
    }
  }
  img.rgba8 = std::move(rgba);
  img.blocks.clear();
  img.block = Block::None;
  return true;
}

}  // namespace prism::image
