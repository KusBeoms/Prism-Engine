// 그림을 GPU에 올리기 좋게 바꾼다 (C2, 기능 8): 밉맵 사슬과 BC1·BC3·BC4·BC5 블록 압축.
// 밉은 2×2 상자 평균이다. 색은 sRGB를 선형으로 풀어 평균하고(어두워지지 않게), 법선은 벡터로 평균해 다시 길이 1로.
// BC1 끝점은 블록 색의 주축(공분산 거듭제곱법)에서 잡고 최소제곱으로 한 번 다듬는다. BC4·BC5는 최솟값·최댓값.
#include <algorithm>
#include <array>
#include <cmath>

#include "prism/image/image.hpp"

namespace prism::image {
namespace {

float srgb_to_linear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }
float linear_to_srgb(float c) { return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f; }

const std::array<float, 256>& srgb_table() {
  static const std::array<float, 256> t = [] {
    std::array<float, 256> a{};
    for (int i = 0; i < 256; ++i) a[size_t(i)] = srgb_to_linear(float(i) / 255.0f);
    return a;
  }();
  return t;
}

uint8_t to_u8(float v) { return uint8_t(std::clamp(int(std::lround(v * 255.0f)), 0, 255)); }

// ---------------- BC1 ----------------
uint16_t pack565(const float c[3]) {
  const int r = std::clamp(int(std::lround(c[0] * 31.0f / 255.0f)), 0, 31);
  const int g = std::clamp(int(std::lround(c[1] * 63.0f / 255.0f)), 0, 63);
  const int b = std::clamp(int(std::lround(c[2] * 31.0f / 255.0f)), 0, 31);
  return uint16_t((r << 11) | (g << 5) | b);
}
void unpack565(uint16_t v, float c[3]) {
  const int r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
  c[0] = float((r << 3) | (r >> 2));
  c[1] = float((g << 2) | (g >> 4));
  c[2] = float((b << 3) | (b >> 2));
}

// 4색 팔레트에서 가장 가까운 것을 골라 인덱스와 오차
uint32_t bc1_indices(const float px[16][3], uint16_t c0, uint16_t c1, float* err) {
  float pal[4][3];
  unpack565(c0, pal[0]);
  unpack565(c1, pal[1]);
  for (int k = 0; k < 3; ++k) {
    pal[2][k] = (2 * pal[0][k] + pal[1][k]) / 3;
    pal[3][k] = (pal[0][k] + 2 * pal[1][k]) / 3;
  }
  uint32_t idx = 0;
  float total = 0;
  for (int i = 0; i < 16; ++i) {
    int best = 0;
    float bd = 1e30f;
    for (int p = 0; p < 4; ++p) {
      float d = 0;
      for (int k = 0; k < 3; ++k) {
        const float e = px[i][k] - pal[p][k];
        d += e * e;
      }
      if (d < bd) {
        bd = d;
        best = p;
      }
    }
    total += bd;
    idx |= uint32_t(best) << (2 * i);
  }
  if (err) *err = total;
  return idx;
}

void encode_bc1_block(const float px[16][3], uint8_t* out) {
  // 평균과 공분산
  float mean[3] = {0, 0, 0};
  for (int i = 0; i < 16; ++i)
    for (int k = 0; k < 3; ++k) mean[k] += px[i][k] / 16;
  float cov[6] = {0, 0, 0, 0, 0, 0};
  for (int i = 0; i < 16; ++i) {
    const float d[3] = {px[i][0] - mean[0], px[i][1] - mean[1], px[i][2] - mean[2]};
    cov[0] += d[0] * d[0];
    cov[1] += d[0] * d[1];
    cov[2] += d[0] * d[2];
    cov[3] += d[1] * d[1];
    cov[4] += d[1] * d[2];
    cov[5] += d[2] * d[2];
  }
  float axis[3] = {1, 1, 1};
  for (int it = 0; it < 8; ++it) {
    const float x = cov[0] * axis[0] + cov[1] * axis[1] + cov[2] * axis[2];
    const float y = cov[1] * axis[0] + cov[3] * axis[1] + cov[4] * axis[2];
    const float z = cov[2] * axis[0] + cov[4] * axis[1] + cov[5] * axis[2];
    const float m = std::max({std::fabs(x), std::fabs(y), std::fabs(z)});
    if (m < 1e-6f) break;
    axis[0] = x / m;
    axis[1] = y / m;
    axis[2] = z / m;
  }
  float lo = 1e30f, hi = -1e30f;
  for (int i = 0; i < 16; ++i) {
    const float t = (px[i][0] - mean[0]) * axis[0] + (px[i][1] - mean[1]) * axis[1] + (px[i][2] - mean[2]) * axis[2];
    lo = std::min(lo, t);
    hi = std::max(hi, t);
  }
  const float len2 = axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2];
  float e0[3], e1[3];
  for (int k = 0; k < 3; ++k) {
    e0[k] = mean[k] + axis[k] * hi / std::max(len2, 1e-12f);
    e1[k] = mean[k] + axis[k] * lo / std::max(len2, 1e-12f);
  }
  uint16_t c0 = pack565(e0), c1 = pack565(e1);
  float err = 0;
  uint32_t idx = bc1_indices(px, c0, c1, &err);
  // 최소제곱으로 끝점을 한 번 다듬는다 (나아지면 쓴다)
  {
    static const float w0[4] = {1, 0, 2.0f / 3, 1.0f / 3};
    float aa = 0, bb = 0, ab = 0, ax[3] = {0, 0, 0}, bx[3] = {0, 0, 0};
    for (int i = 0; i < 16; ++i) {
      const float a = w0[(idx >> (2 * i)) & 3], b = 1 - a;
      aa += a * a;
      bb += b * b;
      ab += a * b;
      for (int k = 0; k < 3; ++k) {
        ax[k] += a * px[i][k];
        bx[k] += b * px[i][k];
      }
    }
    const float det = aa * bb - ab * ab;
    if (std::fabs(det) > 1e-6f) {
      float n0[3], n1[3];
      for (int k = 0; k < 3; ++k) {
        n0[k] = (ax[k] * bb - bx[k] * ab) / det;
        n1[k] = (bx[k] * aa - ax[k] * ab) / det;
      }
      const uint16_t d0 = pack565(n0), d1 = pack565(n1);
      float err2 = 0;
      const uint32_t idx2 = bc1_indices(px, d0, d1, &err2);
      if (err2 < err) {
        c0 = d0;
        c1 = d1;
        idx = idx2;
      }
    }
  }
  // 4색 꼴은 c0 > c1이어야 한다: 바꾸면 인덱스도 (0↔1, 2↔3)
  if (c0 < c1) {
    std::swap(c0, c1);
    idx ^= 0x55555555u;
  } else if (c0 == c1) {
    idx = 0;  // 같으면 모두 0번 (3색 꼴이어도 0번은 c0)
  }
  out[0] = uint8_t(c0);
  out[1] = uint8_t(c0 >> 8);
  out[2] = uint8_t(c1);
  out[3] = uint8_t(c1 >> 8);
  for (int i = 0; i < 4; ++i) out[4 + i] = uint8_t(idx >> (8 * i));
}

// ---------------- BC4 (한 채널) ----------------
void encode_bc4_block(const uint8_t v[16], uint8_t* out) {
  uint8_t lo = 255, hi = 0;
  for (int i = 0; i < 16; ++i) {
    lo = std::min(lo, v[i]);
    hi = std::max(hi, v[i]);
  }
  out[0] = hi;
  out[1] = lo;
  uint64_t bits = 0;
  if (hi > lo) {
    // 8값 꼴: 0 = hi, 1 = lo, 2..7 = 사이
    int pal[8];
    pal[0] = hi;
    pal[1] = lo;
    for (int k = 1; k <= 6; ++k) pal[k + 1] = ((7 - k) * hi + k * lo) / 7;
    for (int i = 0; i < 16; ++i) {
      int best = 0, bd = 1 << 30;
      for (int p = 0; p < 8; ++p) {
        const int d = std::abs(int(v[i]) - pal[p]);
        if (d < bd) {
          bd = d;
          best = p;
        }
      }
      bits |= uint64_t(best) << (3 * i);
    }
  }
  for (int i = 0; i < 6; ++i) out[2 + i] = uint8_t(bits >> (8 * i));
}

// 블록 (bx, by)의 16 화소 (가장자리 밖은 마지막 화소를 되풀이)
void gather(std::span<const uint8_t> rgba, uint32_t w, uint32_t h, uint32_t bx, uint32_t by, uint8_t px[16][4]) {
  for (uint32_t y = 0; y < 4; ++y)
    for (uint32_t x = 0; x < 4; ++x) {
      const uint32_t sx = std::min(bx * 4 + x, w - 1), sy = std::min(by * 4 + y, h - 1);
      const uint8_t* p = &rgba[(size_t(sy) * w + sx) * 4];
      for (int k = 0; k < 4; ++k) px[y * 4 + x][k] = p[k];
    }
}

}  // namespace

std::vector<std::vector<uint8_t>> mip_chain(std::span<const uint8_t> rgba, uint32_t width, uint32_t height,
                                            MipKind kind) {
  std::vector<std::vector<uint8_t>> levels;
  if (width == 0 || height == 0 || rgba.size() != size_t(width) * height * 4) return levels;
  levels.emplace_back(rgba.begin(), rgba.end());
  const auto& lin = srgb_table();
  uint32_t w = width, h = height;
  while (w > 1 || h > 1) {
    const uint32_t nw = std::max(1u, w / 2), nh = std::max(1u, h / 2);
    const std::vector<uint8_t>& src = levels.back();
    std::vector<uint8_t> dst(size_t(nw) * nh * 4);
    for (uint32_t y = 0; y < nh; ++y)
      for (uint32_t x = 0; x < nw; ++x) {
        float acc[4] = {0, 0, 0, 0};
        int n = 0;
        for (uint32_t dy = 0; dy < 2; ++dy)
          for (uint32_t dx = 0; dx < 2; ++dx) {
            const uint32_t sx = std::min(x * 2 + dx, w - 1), sy = std::min(y * 2 + dy, h - 1);
            const uint8_t* p = &src[(size_t(sy) * w + sx) * 4];
            for (int k = 0; k < 3; ++k)
              acc[k] += kind == MipKind::Srgb ? lin[p[k]] : kind == MipKind::Normal ? float(p[k]) / 127.5f - 1.0f
                                                                                     : float(p[k]) / 255.0f;
            acc[3] += float(p[3]) / 255.0f;
            ++n;
          }
        for (float& a : acc) a /= float(n);
        uint8_t* o = &dst[(size_t(y) * nw + x) * 4];
        if (kind == MipKind::Normal) {
          // 탄젠트 공간 법선: xy만 믿고 z는 다시 구한다 (BC5가 z를 버린다)
          const float len = std::sqrt(acc[0] * acc[0] + acc[1] * acc[1] + acc[2] * acc[2]);
          for (int k = 0; k < 3; ++k) {
            const float c = len > 1e-6f ? acc[k] / len : (k == 2 ? 1.0f : 0.0f);
            o[k] = uint8_t(std::clamp(int(std::lround((c * 0.5f + 0.5f) * 255.0f)), 0, 255));
          }
        } else {
          for (int k = 0; k < 3; ++k) o[k] = to_u8(kind == MipKind::Srgb ? linear_to_srgb(acc[k]) : acc[k]);
        }
        o[3] = to_u8(acc[3]);
      }
    levels.push_back(std::move(dst));
    w = nw;
    h = nh;
  }
  return levels;
}

std::vector<uint8_t> encode_blocks(std::span<const uint8_t> rgba, uint32_t width, uint32_t height, Block block) {
  std::vector<uint8_t> out;
  if (width == 0 || height == 0 || rgba.size() != size_t(width) * height * 4) return out;
  if (block != Block::BC1 && block != Block::BC3 && block != Block::BC4 && block != Block::BC5) return out;
  const uint32_t bw = (width + 3) / 4, bh = (height + 3) / 4, bb = block_bytes(block);
  out.resize(size_t(bw) * bh * bb);
  for (uint32_t by = 0; by < bh; ++by)
    for (uint32_t bx = 0; bx < bw; ++bx) {
      uint8_t px[16][4];
      gather(rgba, width, height, bx, by, px);
      uint8_t* o = &out[(size_t(by) * bw + bx) * bb];
      uint8_t ch[16];
      switch (block) {
        case Block::BC1:
        case Block::BC3: {
          if (block == Block::BC3) {
            for (int i = 0; i < 16; ++i) ch[i] = px[i][3];
            encode_bc4_block(ch, o);
            o += 8;
          }
          float c[16][3];
          for (int i = 0; i < 16; ++i)
            for (int k = 0; k < 3; ++k) c[i][k] = float(px[i][k]);
          encode_bc1_block(c, o);
          break;
        }
        case Block::BC4:
        case Block::BC5:
          for (int i = 0; i < 16; ++i) ch[i] = px[i][0];
          encode_bc4_block(ch, o);
          if (block == Block::BC5) {
            for (int i = 0; i < 16; ++i) ch[i] = px[i][1];
            encode_bc4_block(ch, o + 8);
          }
          break;
        default: break;
      }
    }
  return out;
}

bool has_alpha(std::span<const uint8_t> rgba) {
  for (size_t i = 3; i < rgba.size(); i += 4)
    if (rgba[i] != 255) return true;
  return false;
}

}  // namespace prism::image
