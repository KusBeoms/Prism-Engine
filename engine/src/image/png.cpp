// PNG 읽기: 모든 색 꼴(회색·RGB·팔레트·회색+알파·RGBA), 비트 깊이 1·2·4·8·16, tRNS 투명, Adam7 엇갈림.
// 16비트는 8비트로 줄인다 (재질 그림용).
#include <cstdlib>
#include <cstring>

#include "prism/image/image.hpp"

namespace prism::image {
namespace {
uint32_t be32(const uint8_t* p) { return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3]; }

uint8_t paeth(int a, int b, int c) {
  const int p = a + b - c;
  const int pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
  return uint8_t(pa <= pb && pa <= pc ? a : pb <= pc ? b : c);
}
}  // namespace

bool decode_png(std::span<const uint8_t> d, Image* out, std::string* error) {
  auto fail = [&](const std::string& why) {
    if (error) *error = "PNG: " + why;
    return false;
  };
  static constexpr uint8_t kSig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  if (d.size() < 8 || std::memcmp(d.data(), kSig, 8) != 0) return fail("PNG 머리가 아님");
  uint32_t w = 0, h = 0;
  int depth = 0, ctype = 0, interlace = 0;
  std::vector<uint8_t> idat, plte;
  std::vector<uint8_t> trns;
  size_t p = 8;
  bool got_ihdr = false;
  while (p + 12 <= d.size()) {
    const uint32_t len = be32(&d[p]);
    if (len > d.size() - p - 12) return fail("덩어리 길이가 파일을 넘음");
    const char* type = reinterpret_cast<const char*>(&d[p + 4]);
    const uint8_t* body = &d[p + 8];
    if (std::memcmp(type, "IHDR", 4) == 0 && len >= 13) {
      w = be32(body);
      h = be32(body + 4);
      depth = body[8];
      ctype = body[9];
      interlace = body[12];
      got_ihdr = true;
    } else if (std::memcmp(type, "PLTE", 4) == 0) {
      plte.assign(body, body + len);
    } else if (std::memcmp(type, "tRNS", 4) == 0) {
      trns.assign(body, body + len);
    } else if (std::memcmp(type, "IDAT", 4) == 0) {
      idat.insert(idat.end(), body, body + len);
    } else if (std::memcmp(type, "IEND", 4) == 0) {
      break;
    }
    p += 12 + len;
  }
  if (!got_ihdr || w == 0 || h == 0) return fail("IHDR가 없음");
  if (w > 32768 || h > 32768) return fail("그림이 너무 큼");
  const int channels = ctype == 0 ? 1 : ctype == 2 ? 3 : ctype == 3 ? 1 : ctype == 4 ? 2 : ctype == 6 ? 4 : 0;
  if (!channels) return fail("모르는 색 꼴 " + std::to_string(ctype));
  if (depth != 1 && depth != 2 && depth != 4 && depth != 8 && depth != 16) return fail("모르는 비트 깊이");
  if (ctype == 3 && plte.empty()) return fail("팔레트가 없음");
  std::vector<uint8_t> raw;
  std::string zerr;
  if (!inflate_zlib(idat, &raw, &zerr)) return fail(zerr);
  const int bpp_bits = channels * depth;
  const size_t bpp = size_t(std::max(1, bpp_bits / 8));  // 필터가 쓰는 바이트 간격
  out->width = w;
  out->height = h;
  out->rgba8.assign(size_t(w) * h * 4, 255);
  out->rgbaf.clear();
  out->gray16.clear();
  if (depth == 16 && ctype != 3) out->gray16.assign(size_t(w) * h, 0);
  out->block = Block::None;
  out->srgb = true;
  out->format = "png";

  // 줄 하나(필터를 푼 바이트)를 RGBA로
  auto sample = [&](const uint8_t* row, uint32_t x, int c) -> uint32_t {
    if (depth == 8) return row[x * size_t(channels) + size_t(c)];
    if (depth == 16) return (uint32_t(row[(x * size_t(channels) + size_t(c)) * 2]) << 8) | row[(x * size_t(channels) + size_t(c)) * 2 + 1];
    const size_t bit = size_t(x) * size_t(depth);
    return (row[bit / 8] >> (8 - depth - int(bit % 8))) & ((1u << depth) - 1);
  };
  auto to8 = [&](uint32_t v) -> uint8_t {
    if (depth == 16) return uint8_t(v >> 8);
    if (depth == 8) return uint8_t(v);
    return uint8_t(v * 255 / ((1u << depth) - 1));
  };
  auto put_row = [&](const uint8_t* row, uint32_t rw, uint32_t y, uint32_t x0, uint32_t dx) {
    for (uint32_t i = 0; i < rw; ++i) {
      uint8_t* o = &out->rgba8[(size_t(y) * w + x0 + size_t(i) * dx) * 4];
      if (!out->gray16.empty()) out->gray16[size_t(y) * w + x0 + size_t(i) * dx] = uint16_t(sample(row, i, 0));
      if (ctype == 3) {
        const uint32_t idx = sample(row, i, 0);
        if (idx * 3 + 2 < plte.size()) {
          o[0] = plte[idx * 3];
          o[1] = plte[idx * 3 + 1];
          o[2] = plte[idx * 3 + 2];
        }
        o[3] = idx < trns.size() ? trns[idx] : 255;
      } else if (ctype == 0 || ctype == 4) {
        const uint32_t g = sample(row, i, 0);
        o[0] = o[1] = o[2] = to8(g);
        o[3] = ctype == 4 ? to8(sample(row, i, 1)) : 255;
        if (ctype == 0 && trns.size() >= 2 && g == ((uint32_t(trns[0]) << 8) | trns[1])) o[3] = 0;
      } else {
        const uint32_t r = sample(row, i, 0), g = sample(row, i, 1), b = sample(row, i, 2);
        o[0] = to8(r);
        o[1] = to8(g);
        o[2] = to8(b);
        o[3] = ctype == 6 ? to8(sample(row, i, 3)) : 255;
        if (ctype == 2 && trns.size() >= 6 && r == ((uint32_t(trns[0]) << 8) | trns[1]) &&
            g == ((uint32_t(trns[2]) << 8) | trns[3]) && b == ((uint32_t(trns[4]) << 8) | trns[5]))
          o[3] = 0;
      }
    }
  };
  // 하위 그림 하나 (엇갈림이 아니면 전체)
  size_t at = 0;
  auto pass = [&](uint32_t pw, uint32_t ph, uint32_t x0, uint32_t y0, uint32_t dx, uint32_t dy) -> bool {
    if (pw == 0 || ph == 0) return true;
    const size_t stride = (size_t(pw) * size_t(bpp_bits) + 7) / 8;
    std::vector<uint8_t> prev(stride, 0), cur(stride);
    for (uint32_t y = 0; y < ph; ++y) {
      if (at + 1 + stride > raw.size()) return false;
      const uint8_t f = raw[at++];
      for (size_t i = 0; i < stride; ++i) {
        const int a = i >= bpp ? cur[i - bpp] : 0, b = prev[i], c = i >= bpp ? prev[i - bpp] : 0;
        const uint8_t x = raw[at + i];
        switch (f) {
          case 0: cur[i] = x; break;
          case 1: cur[i] = uint8_t(x + a); break;
          case 2: cur[i] = uint8_t(x + b); break;
          case 3: cur[i] = uint8_t(x + ((a + b) >> 1)); break;
          case 4: cur[i] = uint8_t(x + paeth(a, b, c)); break;
          default: return false;
        }
      }
      at += stride;
      put_row(cur.data(), pw, y0 + y * dy, x0, dx);
      std::swap(prev, cur);
    }
    return true;
  };
  if (interlace == 0) {
    if (!pass(w, h, 0, 0, 1, 1)) return fail("그림 데이터가 모자라거나 필터가 틀림");
  } else {
    static constexpr uint32_t kX0[7] = {0, 4, 0, 2, 0, 1, 0}, kY0[7] = {0, 0, 4, 0, 2, 0, 1};
    static constexpr uint32_t kDx[7] = {8, 8, 4, 4, 2, 2, 1}, kDy[7] = {8, 8, 8, 4, 4, 2, 2};
    for (int i = 0; i < 7; ++i) {
      const uint32_t pw = w > kX0[i] ? (w - kX0[i] + kDx[i] - 1) / kDx[i] : 0;
      const uint32_t ph = h > kY0[i] ? (h - kY0[i] + kDy[i] - 1) / kDy[i] : 0;
      if (!pass(pw, ph, kX0[i], kY0[i], kDx[i], kDy[i])) return fail("엇갈린 그림 데이터가 틀림");
    }
  }
  return true;
}

std::vector<uint8_t> encode_png(std::span<const uint8_t> rgba, uint32_t width, uint32_t height) {
  const size_t stride = size_t(width) * 4;
  if (!width || !height || rgba.size() < stride * height) return {};
  std::vector<uint8_t> raw;  // 줄마다 필터 1(왼쪽 차이): 그림에 무난하고 짧다
  raw.reserve((stride + 1) * height);
  for (uint32_t y = 0; y < height; ++y) {
    const uint8_t* row = rgba.data() + stride * y;
    raw.push_back(1);
    for (size_t i = 0; i < stride; ++i) raw.push_back(uint8_t(row[i] - (i >= 4 ? row[i - 4] : 0)));
  }
  std::vector<uint8_t> out{137, 'P', 'N', 'G', 13, 10, 26, 10};
  auto put32 = [&out](uint32_t v) {
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back(uint8_t(v >> shift));
  };
  auto chunk = [&](const char* type, std::span<const uint8_t> data) {
    put32(uint32_t(data.size()));
    const size_t start = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data.begin(), data.end());
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = start; i < out.size(); ++i) {
      crc ^= out[i];
      for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (crc & 1u ? 0xEDB88320u : 0u);
    }
    put32(~crc);
  };
  const uint8_t head[13] = {uint8_t(width >> 24), uint8_t(width >> 16), uint8_t(width >> 8), uint8_t(width),
                            uint8_t(height >> 24), uint8_t(height >> 16), uint8_t(height >> 8), uint8_t(height), 8, 6, 0, 0, 0};
  chunk("IHDR", head);
  chunk("IDAT", deflate_zlib(raw));
  chunk("IEND", {});
  return out;
}

}  // namespace prism::image
