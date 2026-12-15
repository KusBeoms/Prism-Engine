// JPEG 읽기: 기본(baseline)·확장 순차·점진(progressive) 허프만 JPEG, 성분 1·3·4개(4개는 CMYK/YCCK),
// 아무 크기의 성분 비율(4:4:4, 4:2:2, 4:2:0 …), 재시작 표시. 산술 부호화와 무손실 JPEG는 못 읽는다.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#include "prism/image/image.hpp"

namespace prism::image {
namespace {

constexpr uint8_t kZigzag[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
                                 41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
                                 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

struct Huff {
  std::array<uint8_t, 17> bits{};   // 길이마다 부호 수 (1..16)
  std::array<uint8_t, 256> vals{};
  std::array<int32_t, 18> maxcode{};
  std::array<int32_t, 17> valptr{};
  std::array<int32_t, 17> mincode{};
  std::array<uint16_t, 512> fast{};  // 9비트 빠른 표: (길이<<8)|값, 0이면 느린 길
  bool ok = false;
  void build() {
    int code = 0, k = 0;
    fast.fill(0);
    for (int l = 1; l <= 16; ++l) {
      valptr[size_t(l)] = k;
      mincode[size_t(l)] = code;
      for (int i = 0; i < bits[size_t(l)]; ++i, ++code, ++k)
        if (l <= 9)
          for (int f = code << (9 - l); f < (code + 1) << (9 - l); ++f) fast[size_t(f)] = uint16_t((l << 8) | vals[size_t(k)]);
      maxcode[size_t(l)] = bits[size_t(l)] ? code - 1 : -1;
      code <<= 1;
    }
    maxcode[17] = 0x7fffffff;
    ok = true;
  }
};

struct Comp {
  int id = 0, h = 1, v = 1, tq = 0;
  int td = 0, ta = 0;
  int bw = 0, bh = 0;  // 블록 수 (MCU에 맞춰 채운 것)
  std::vector<int16_t> coef;
  int dc_pred = 0;
  int eobrun = 0;
};

struct Decoder {
  std::span<const uint8_t> d;
  size_t pos = 0;
  std::string err;
  std::array<std::array<uint16_t, 64>, 4> q{};
  std::array<Huff, 4> dc{}, ac{};
  std::vector<Comp> comps;
  int width = 0, height = 0, hmax = 1, vmax = 1, mcux = 0, mcuy = 0;
  bool progressive = false;
  int restart = 0;
  int adobe = -1;  // Adobe 머리의 변환 (0 없음, 1 YCbCr, 2 YCCK)
  bool jfif = false;
  // 비트
  uint32_t bitbuf = 0;
  int bitcnt = 0;
  bool marker_hit = false;

  uint8_t byte() { return pos < d.size() ? d[pos++] : 0; }
  uint16_t word() {
    const uint16_t a = byte();
    return uint16_t((a << 8) | byte());
  }
  void fill() {
    while (bitcnt <= 24) {
      uint32_t b = 0;
      if (!marker_hit && pos < d.size()) {
        b = d[pos];
        if (b == 0xff) {
          const uint8_t n = pos + 1 < d.size() ? d[pos + 1] : 0;
          if (n == 0) pos += 2;
          else {
            marker_hit = true;
            b = 0;
          }
        } else {
          ++pos;
        }
      }
      bitbuf |= b << (24 - bitcnt);
      bitcnt += 8;
    }
  }
  int bit() {
    if (bitcnt < 1) fill();
    const int v = int(bitbuf >> 31);
    bitbuf <<= 1;
    --bitcnt;
    return v;
  }
  int bits(int n) {
    if (n == 0) return 0;
    if (bitcnt < n) fill();
    const int v = int(bitbuf >> (32 - n));
    bitbuf <<= n;
    bitcnt -= n;
    return v;
  }
  static int extend(int v, int n) { return n == 0 ? 0 : v < (1 << (n - 1)) ? v - (1 << n) + 1 : v; }
  int decode(const Huff& h) {
    if (bitcnt < 16) fill();
    const uint16_t f = h.fast[bitbuf >> 23];
    if (f) {
      const int l = f >> 8;
      bitbuf <<= l;
      bitcnt -= l;
      return f & 0xff;
    }
    int code = 0;
    for (int l = 1; l <= 16; ++l) {
      code = (code << 1) | bit();
      if (h.maxcode[size_t(l)] >= code && h.bits[size_t(l)] && code >= h.mincode[size_t(l)])
        return h.vals[size_t(h.valptr[size_t(l)] + code - h.mincode[size_t(l)])];
    }
    return 0;  // 틀린 부호: 0으로 넘어간다 (망가진 파일도 끝까지)
  }
  void reset_bits() {
    bitbuf = 0;
    bitcnt = 0;
    marker_hit = false;
  }
  // 재시작 표시를 넘는다
  void restart_marker() {
    reset_bits();
    while (pos + 1 < d.size() && !(d[pos] == 0xff && d[pos + 1] >= 0xd0 && d[pos + 1] <= 0xd7)) ++pos;
    if (pos + 1 < d.size()) pos += 2;
    for (Comp& c : comps) {
      c.dc_pred = 0;
      c.eobrun = 0;
    }
  }

  bool sof(bool prog) {
    progressive = prog;
    const size_t start = pos;
    const size_t end = start + word();
    if (byte() != 8) {
      err = "8비트 정밀도만 읽는다";
      return false;
    }
    height = word();
    width = word();
    const int n = byte();
    if (width <= 0 || height <= 0 || width > 32768 || height > 32768) {
      err = "크기가 틀림";
      return false;
    }
    if (n != 1 && n != 3 && n != 4) {
      err = "성분 수 " + std::to_string(n) + "은 못 읽는다";
      return false;
    }
    comps.assign(size_t(n), {});
    for (Comp& c : comps) {
      c.id = byte();
      const int hv = byte();
      c.h = std::max(1, hv >> 4);
      c.v = std::max(1, hv & 15);
      c.tq = byte() & 3;
      hmax = std::max(hmax, c.h);
      vmax = std::max(vmax, c.v);
    }
    mcux = (width + 8 * hmax - 1) / (8 * hmax);
    mcuy = (height + 8 * vmax - 1) / (8 * vmax);
    for (Comp& c : comps) {
      c.bw = mcux * c.h;
      c.bh = mcuy * c.v;
      c.coef.assign(size_t(c.bw) * size_t(c.bh) * 64, 0);
    }
    pos = end;
    return true;
  }

  void dht() {
    const size_t start = pos;
    const size_t end = start + word();
    while (pos < end && pos < d.size()) {
      const int tc = byte();
      Huff& h = (tc >> 4) ? ac[size_t(tc & 3)] : dc[size_t(tc & 3)];
      int total = 0;
      h.bits[0] = 0;
      for (int i = 1; i <= 16; ++i) total += (h.bits[size_t(i)] = byte());
      for (int i = 0; i < total && i < 256; ++i) h.vals[size_t(i)] = byte();
      h.build();
    }
    pos = end;
  }

  void dqt() {
    const size_t start = pos;
    const size_t end = start + word();
    while (pos < end && pos < d.size()) {
      const int pq = byte();
      auto& t = q[size_t(pq & 3)];
      for (int i = 0; i < 64; ++i) t[kZigzag[i]] = (pq >> 4) ? word() : byte();
    }
    pos = end;
  }

  // 블록 하나 (순차)
  void block_baseline(Comp& c, int16_t* blk) {
    const int t = decode(dc[size_t(c.td)]);
    c.dc_pred += extend(bits(t), t);
    blk[0] = int16_t(c.dc_pred);
    for (int k = 1; k < 64;) {
      const int rs = decode(ac[size_t(c.ta)]);
      const int r = rs >> 4, s = rs & 15;
      if (s == 0) {
        if (r != 15) break;
        k += 16;
        continue;
      }
      k += r;
      if (k > 63) break;
      blk[kZigzag[k]] = int16_t(extend(bits(s), s));
      ++k;
    }
  }
  void dc_first(Comp& c, int16_t* blk, int al) {
    const int t = decode(dc[size_t(c.td)]);
    c.dc_pred += extend(bits(t), t);
    blk[0] = int16_t(c.dc_pred * (1 << al));
  }
  void dc_refine(int16_t* blk, int al) {
    if (bit()) blk[0] = int16_t(blk[0] | (1 << al));
  }
  void ac_first(Comp& c, int16_t* blk, int ss, int se, int al) {
    if (c.eobrun > 0) {
      --c.eobrun;
      return;
    }
    for (int k = ss; k <= se;) {
      const int rs = decode(ac[size_t(c.ta)]);
      const int r = rs >> 4, s = rs & 15;
      if (s == 0) {
        if (r < 15) {
          c.eobrun = (1 << r) - 1 + bits(r);
          break;
        }
        k += 16;
        continue;
      }
      k += r;
      if (k > 63) break;
      blk[kZigzag[k]] = int16_t(extend(bits(s), s) * (1 << al));
      ++k;
    }
  }
  void ac_refine(Comp& c, int16_t* blk, int ss, int se, int al) {
    const int p1 = 1 << al, m1 = -1 * (1 << al);
    int k = ss;
    auto refine = [&](int16_t& v) {
      if (bit() && (v & p1) == 0) v = int16_t(v >= 0 ? v + p1 : v + m1);
    };
    if (c.eobrun <= 0) {
      for (; k <= se;) {
        const int rs = decode(ac[size_t(c.ta)]);
        int r = rs >> 4;
        const int s = rs & 15;
        int val = 0;
        if (s == 0) {
          if (r < 15) {
            c.eobrun = (1 << r) + bits(r);
            break;
          }
        } else {
          val = bit() ? p1 : m1;
        }
        while (k <= se) {
          int16_t& z = blk[kZigzag[k]];
          if (z != 0) {
            refine(z);
          } else {
            if (r == 0) {
              if (val) z = int16_t(val);
              ++k;
              break;
            }
            --r;
          }
          ++k;
        }
      }
    }
    if (c.eobrun > 0) {
      for (; k <= se; ++k) {
        int16_t& z = blk[kZigzag[k]];
        if (z != 0) refine(z);
      }
      --c.eobrun;
    }
  }

  bool sos() {
    const size_t start = pos;
    const size_t end = start + word();
    const int n = byte();
    std::vector<Comp*> sc;
    for (int i = 0; i < n; ++i) {
      const int id = byte(), t = byte();
      for (Comp& c : comps)
        if (c.id == id) {
          c.td = (t >> 4) & 3;
          c.ta = t & 3;
          sc.push_back(&c);
        }
    }
    const int ss = byte(), se = byte(), a = byte();
    const int ah = a >> 4, al = a & 15;
    pos = end;
    if (sc.empty()) {
      err = "스캔 성분이 없음";
      return false;
    }
    reset_bits();
    for (Comp& c : comps) {
      c.dc_pred = 0;
      c.eobrun = 0;
    }
    auto one = [&](Comp& c, int bx, int by) {
      int16_t* blk = &c.coef[(size_t(by) * size_t(c.bw) + size_t(bx)) * 64];
      if (!progressive) block_baseline(c, blk);
      else if (ss == 0) {
        if (ah == 0) dc_first(c, blk, al);
        else dc_refine(blk, al);
      } else if (ah == 0) {
        ac_first(c, blk, ss, se, al);
      } else {
        ac_refine(c, blk, ss, se, al);
      }
    };
    int todo = restart;
    if (sc.size() == 1) {
      Comp& c = *sc[0];
      const int w = ((width * c.h + hmax - 1) / hmax + 7) / 8, h = ((height * c.v + vmax - 1) / vmax + 7) / 8;
      for (int by = 0; by < h; ++by)
        for (int bx = 0; bx < w; ++bx) {
          if (restart && todo-- == 0) {
            restart_marker();
            todo = restart - 1;
          }
          one(c, bx, by);
        }
    } else {
      for (int my = 0; my < mcuy; ++my)
        for (int mx = 0; mx < mcux; ++mx) {
          if (restart && todo-- == 0) {
            restart_marker();
            todo = restart - 1;
          }
          for (Comp* c : sc)
            for (int y = 0; y < c->v; ++y)
              for (int x = 0; x < c->h; ++x) one(*c, mx * c->h + x, my * c->v + y);
        }
    }
    // 다음 표시까지 넘는다
    reset_bits();
    while (pos + 1 < d.size() && !(d[pos] == 0xff && d[pos + 1] != 0 && !(d[pos + 1] >= 0xd0 && d[pos + 1] <= 0xd7))) ++pos;
    return true;
  }
};

// 8×8 역 DCT (부동소수, 분리형)
void idct8x8(const int16_t* in, const uint16_t* qt, uint8_t* out, int stride) {
  static const std::array<float, 64> kCos = [] {
    std::array<float, 64> t{};
    for (int x = 0; x < 8; ++x)
      for (int u = 0; u < 8; ++u)
        t[size_t(x * 8 + u)] = float((u == 0 ? std::sqrt(0.125) : 0.5) * std::cos((2 * x + 1) * u * 3.14159265358979 / 16));
    return t;
  }();
  float tmp[64], f[64];
  for (int i = 0; i < 64; ++i) f[i] = float(in[i]) * float(qt[i]);
  for (int y = 0; y < 8; ++y)
    for (int x = 0; x < 8; ++x) {
      float s = 0;
      for (int u = 0; u < 8; ++u) s += kCos[size_t(x * 8 + u)] * f[y * 8 + u];
      tmp[y * 8 + x] = s;
    }
  for (int x = 0; x < 8; ++x)
    for (int y = 0; y < 8; ++y) {
      float s = 0;
      for (int v = 0; v < 8; ++v) s += kCos[size_t(y * 8 + v)] * tmp[v * 8 + x];
      out[y * stride + x] = uint8_t(std::clamp(int(std::lround(s + 128.0f)), 0, 255));
    }
}

}  // namespace

bool decode_jpeg(std::span<const uint8_t> bytes, Image* out, std::string* error) {
  Decoder j;
  j.d = bytes;
  auto fail = [&](const std::string& why) {
    if (error) *error = "JPEG: " + why;
    return false;
  };
  if (bytes.size() < 4 || bytes[0] != 0xff || bytes[1] != 0xd8) return fail("JPEG 머리가 아님");
  j.pos = 2;
  bool frame = false;
  while (j.pos + 4 <= bytes.size()) {
    if (bytes[j.pos] != 0xff) {
      ++j.pos;
      continue;
    }
    const uint8_t m = bytes[j.pos + 1];
    j.pos += 2;
    if (m == 0xff || m == 0x01 || (m >= 0xd0 && m <= 0xd7)) {
      if (m == 0xff) --j.pos;
      continue;
    }
    if (m == 0xd9) break;
    if (m == 0xc0 || m == 0xc1 || m == 0xc2) {
      if (!j.sof(m == 0xc2)) return fail(j.err);
      frame = true;
    } else if ((m >= 0xc3 && m <= 0xcf) && m != 0xc4 && m != 0xc8 && m != 0xcc) {
      return fail("산술 부호·무손실 JPEG는 못 읽는다");
    } else if (m == 0xc4) {
      j.dht();
    } else if (m == 0xdb) {
      j.dqt();
    } else if (m == 0xdd) {
      j.pos += 2;
      j.restart = j.word();
    } else if (m == 0xda) {
      if (!frame) return fail("SOF 전에 스캔이 나옴");
      if (!j.sos()) return fail(j.err);
    } else {
      const size_t len = j.word();
      if (m == 0xee && len >= 14 && std::memcmp(&bytes[j.pos], "Adobe", 5) == 0) j.adobe = bytes[j.pos + 11];
      if (m == 0xe0 && len >= 7 && std::memcmp(&bytes[j.pos], "JFIF", 4) == 0) j.jfif = true;
      j.pos += len - 2;
    }
  }
  if (!frame) return fail("그림(SOF)이 없음");
  // 성분마다 화소로
  std::vector<std::vector<uint8_t>> planes(j.comps.size());
  for (size_t ci = 0; ci < j.comps.size(); ++ci) {
    Comp& c = j.comps[ci];
    const int pw = c.bw * 8;
    planes[ci].assign(size_t(pw) * size_t(c.bh) * 8, 0);
    for (int by = 0; by < c.bh; ++by)
      for (int bx = 0; bx < c.bw; ++bx)
        idct8x8(&c.coef[(size_t(by) * size_t(c.bw) + size_t(bx)) * 64], j.q[size_t(c.tq)].data(),
                &planes[ci][size_t(by) * 8 * size_t(pw) + size_t(bx) * 8], pw);
  }
  const int w = j.width, h = j.height;
  out->width = uint32_t(w);
  out->height = uint32_t(h);
  out->rgba8.assign(size_t(w) * size_t(h) * 4, 255);
  out->rgbaf.clear();
  out->block = Block::None;
  out->srgb = true;
  out->format = "jpg";
  auto at = [&](size_t ci, int x, int y) -> float {
    const Comp& c = j.comps[ci];
    // 가운데 맞춘 선형 보간으로 늘린다
    const float sx = (float(x) + 0.5f) * float(c.h) / float(j.hmax) - 0.5f;
    const float sy = (float(y) + 0.5f) * float(c.v) / float(j.vmax) - 0.5f;
    const int pw = c.bw * 8, ph = c.bh * 8;
    const int x0 = std::clamp(int(std::floor(sx)), 0, pw - 1), y0 = std::clamp(int(std::floor(sy)), 0, ph - 1);
    const int x1 = std::min(x0 + 1, pw - 1), y1 = std::min(y0 + 1, ph - 1);
    const float fx = std::clamp(sx - float(x0), 0.0f, 1.0f), fy = std::clamp(sy - float(y0), 0.0f, 1.0f);
    const auto& p = planes[ci];
    auto g = [&](int xx, int yy) { return float(p[size_t(yy) * size_t(pw) + size_t(xx)]); };
    if (c.h == j.hmax && c.v == j.vmax) return g(std::min(x, pw - 1), std::min(y, ph - 1));
    return (g(x0, y0) * (1 - fx) + g(x1, y0) * fx) * (1 - fy) + (g(x0, y1) * (1 - fx) + g(x1, y1) * fx) * fy;
  };
  const size_t n = j.comps.size();
  // 3성분: Adobe 변환 0이면 RGB, 아니면 YCbCr. 4성분: Adobe 2면 YCCK, 아니면 CMYK (Adobe는 뒤집혀 저장)
  const bool rgb3 = n == 3 && j.adobe == 0;
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      uint8_t* o = &out->rgba8[(size_t(y) * size_t(w) + size_t(x)) * 4];
      if (n == 1) {
        o[0] = o[1] = o[2] = uint8_t(at(0, x, y));
        continue;
      }
      float r, g, b;
      const float c0 = at(0, x, y), c1 = at(1, x, y), c2 = at(2, x, y);
      if (rgb3) {
        r = c0;
        g = c1;
        b = c2;
      } else {
        const float cb = c1 - 128, cr = c2 - 128;
        r = c0 + 1.402f * cr;
        g = c0 - 0.344136f * cb - 0.714136f * cr;
        b = c0 + 1.772f * cb;
      }
      if (n == 4) {
        const float k = at(3, x, y);
        if (j.adobe == 2 || j.adobe == 0) {
          // YCCK 또는 Adobe CMYK: 값이 뒤집혀 있다
          if (j.adobe == 0) {
            r = c0;
            g = c1;
            b = c2;
          }
          r = r * k / 255.0f;
          g = g * k / 255.0f;
          b = b * k / 255.0f;
        } else {
          r = (255 - c0) * (255 - k) / 255.0f;
          g = (255 - c1) * (255 - k) / 255.0f;
          b = (255 - c2) * (255 - k) / 255.0f;
        }
      }
      o[0] = uint8_t(std::clamp(int(std::lround(r)), 0, 255));
      o[1] = uint8_t(std::clamp(int(std::lround(g)), 0, 255));
      o[2] = uint8_t(std::clamp(int(std::lround(b)), 0, 255));
    }
  return true;
}

}  // namespace prism::image
