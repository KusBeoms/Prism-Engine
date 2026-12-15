// WebP 읽기: 무손실(VP8L), 손실(VP8 키프레임), 확장 머리(VP8X)의 알파(ALPH)와 움직이는 그림의 첫 장.
// 스펙: WebP Lossless Bitstream, RFC 6386(VP8). 손실 판은 libwebp와 같은 정수 계산을 따른다.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <cstring>

#include "prism/image/image.hpp"
#include "vp8_tables.hpp"

namespace prism::image {
namespace {

uint32_t le16(const uint8_t* p) { return uint32_t(p[0]) | (uint32_t(p[1]) << 8); }
uint32_t le24(const uint8_t* p) { return le16(p) | (uint32_t(p[2]) << 16); }
uint32_t le32(const uint8_t* p) { return le24(p) | (uint32_t(p[3]) << 24); }

// ───────────────────────────── VP8L (무손실) ─────────────────────────────

struct LBits {
  std::span<const uint8_t> in;
  size_t pos = 0;
  uint64_t bits = 0;
  int count = 0;
  bool eos = false;

  void fill() {
    while (count <= 56) {
      uint64_t b = 0;
      if (pos < in.size()) b = in[pos];
      else if (pos > in.size() + 8) eos = true;
      ++pos;
      bits |= b << count;
      count += 8;
    }
  }
  uint32_t peek(int n) {
    if (count < n) fill();
    return uint32_t(bits & ((1ull << n) - 1));
  }
  void skip(int n) {
    bits >>= n;
    count -= n;
  }
  uint32_t get(int n) {
    if (n == 0) return 0;
    const uint32_t v = peek(n);
    skip(n);
    return v;
  }
};

// 표준 허프만(길이로 만든다): 짧은 부호는 10비트 표, 긴 부호는 한 비트씩
struct LHuff {
  static constexpr int kTable = 10;
  std::vector<uint32_t> table;  // (길이 << 16) | 기호, 0이면 긴 부호
  std::vector<uint16_t> counts, symbols, first_code, first_index;
  int single = -1;  // 기호 하나뿐이면 비트를 읽지 않는다
  int max_len = 0;

  bool build(const std::vector<uint8_t>& lengths) {
    const int n = int(lengths.size());
    int nonzero = 0, last = 0;
    for (int i = 0; i < n; ++i)
      if (lengths[size_t(i)]) ++nonzero, last = i;
    if (nonzero == 0) {  // 빈 부호: 기호 0 하나로 본다
      single = 0;
      return true;
    }
    if (nonzero == 1) {
      single = last;
      return true;
    }
    counts.assign(16, 0);
    for (uint8_t l : lengths) ++counts[l];
    counts[0] = 0;
    int left = 1;
    for (int i = 1; i < 16; ++i) {
      left = left * 2 - counts[size_t(i)];
      if (left < 0) return false;
      if (counts[size_t(i)]) max_len = i;
    }
    if (left != 0) return false;  // 가득 찬 나무여야 한다
    first_code.assign(16, 0);
    first_index.assign(16, 0);
    std::vector<uint16_t> offs(16, 0);
    int code = 0, idx = 0;
    for (int len = 1; len < 16; ++len) {
      code = (code + (len > 1 ? counts[size_t(len - 1)] : 0)) << (len > 1 ? 1 : 0);
      first_code[size_t(len)] = uint16_t(code);
      first_index[size_t(len)] = uint16_t(idx);
      offs[size_t(len)] = uint16_t(idx);
      idx += counts[size_t(len)];
    }
    symbols.assign(size_t(idx), 0);
    for (int i = 0; i < n; ++i)
      if (lengths[size_t(i)]) symbols[offs[lengths[size_t(i)]]++] = uint16_t(i);
    table.assign(1u << kTable, 0);
    for (int len = 1; len <= std::min(max_len, kTable); ++len) {
      for (int c = 0; c < counts[size_t(len)]; ++c) {
        const int cd = first_code[size_t(len)] + c;
        int rev = 0;
        for (int b = 0; b < len; ++b) rev |= ((cd >> b) & 1) << (len - 1 - b);
        const uint32_t e = (uint32_t(len) << 16) | symbols[size_t(first_index[size_t(len)] + c)];
        for (int f = rev; f < (1 << kTable); f += 1 << len) table[size_t(f)] = e;
      }
    }
    return true;
  }

  int read(LBits& br) const {
    if (single >= 0) return single;
    const uint32_t e = table[br.peek(kTable)];
    if (e) {
      br.skip(int(e >> 16));
      return int(e & 0xffff);
    }
    int code = 0;
    for (int len = 1; len <= max_len; ++len) {
      code = (code << 1) | int(br.get(1));
      const int d = code - first_code[size_t(len)];
      if (d >= 0 && d < counts[size_t(len)]) return symbols[size_t(first_index[size_t(len)] + d)];
    }
    return -1;
  }
};

constexpr int8_t kDistMap[120][2] = {
    {0, 1},  {1, 0},  {1, 1},  {-1, 1}, {0, 2},  {2, 0},  {1, 2},  {-1, 2}, {2, 1},  {-2, 1}, {2, 2},  {-2, 2},
    {0, 3},  {3, 0},  {1, 3},  {-1, 3}, {3, 1},  {-3, 1}, {2, 3},  {-2, 3}, {3, 2},  {-3, 2}, {0, 4},  {4, 0},
    {1, 4},  {-1, 4}, {4, 1},  {-4, 1}, {3, 3},  {-3, 3}, {2, 4},  {-2, 4}, {4, 2},  {-4, 2}, {0, 5},  {3, 4},
    {-3, 4}, {4, 3},  {-4, 3}, {5, 0},  {1, 5},  {-1, 5}, {5, 1},  {-5, 1}, {2, 5},  {-2, 5}, {5, 2},  {-5, 2},
    {4, 4},  {-4, 4}, {3, 5},  {-3, 5}, {5, 3},  {-5, 3}, {0, 6},  {6, 0},  {1, 6},  {-1, 6}, {6, 1},  {-6, 1},
    {2, 6},  {-2, 6}, {6, 2},  {-6, 2}, {4, 5},  {-4, 5}, {5, 4},  {-5, 4}, {3, 6},  {-3, 6}, {6, 3},  {-6, 3},
    {0, 7},  {7, 0},  {1, 7},  {-1, 7}, {5, 5},  {-5, 5}, {7, 1},  {-7, 1}, {4, 6},  {-4, 6}, {6, 4},  {-6, 4},
    {2, 7},  {-2, 7}, {7, 2},  {-7, 2}, {3, 7},  {-3, 7}, {7, 3},  {-7, 3}, {5, 6},  {-5, 6}, {6, 5},  {-6, 5},
    {8, 0},  {4, 7},  {-4, 7}, {7, 4},  {-7, 4}, {8, 1},  {8, 2},  {6, 6},  {-6, 6}, {8, 3},  {5, 7},  {-5, 7},
    {7, 5},  {-7, 5}, {8, 4},  {6, 7},  {-6, 7}, {7, 6},  {-7, 6}, {8, 5},  {7, 7},  {-7, 7}, {8, 6},  {8, 7}};

uint32_t div_up(uint32_t a, uint32_t b) { return (a + b - 1) / b; }

struct Lossless {
  LBits br;
  std::string err;

  bool fail(const std::string& why) {
    if (err.empty()) err = why;
    return false;
  }

  bool read_code(int alphabet, LHuff* h) {
    std::vector<uint8_t> lengths(size_t(alphabet), 0);
    if (br.get(1)) {  // 단순 부호
      const int num = int(br.get(1)) + 1;
      const int first8 = int(br.get(1));
      const int s0 = int(br.get(first8 ? 8 : 1));
      if (s0 >= alphabet) return fail("기호가 범위를 넘음");
      lengths[size_t(s0)] = 1;
      if (num == 2) {
        const int s1 = int(br.get(8));
        if (s1 >= alphabet) return fail("기호가 범위를 넘음");
        lengths[size_t(s1)] = 1;
      }
    } else {
      static constexpr int kOrder[19] = {17, 18, 0, 1, 2, 3, 4, 5, 16, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
      std::vector<uint8_t> cl(19, 0);
      const int n = 4 + int(br.get(4));
      for (int i = 0; i < n; ++i) cl[size_t(kOrder[i])] = uint8_t(br.get(3));
      LHuff clh;
      if (!clh.build(cl)) return fail("길이 부호가 틀림");
      int max_symbol = alphabet;
      if (br.get(1)) {
        const int nbits = 2 + 2 * int(br.get(3));
        max_symbol = 2 + int(br.get(nbits));
        if (max_symbol > alphabet) return fail("max_symbol이 큼");
      }
      int prev = 8, sym = 0;
      while (sym < alphabet) {
        if (max_symbol-- == 0) break;
        const int c = clh.read(br);
        if (c < 0) return fail("길이 부호를 읽지 못함");
        if (c < 16) {
          lengths[size_t(sym++)] = uint8_t(c);
          if (c) prev = c;
        } else {
          const int extra = c == 16 ? 2 : c == 17 ? 3 : 7;
          const int base = c == 18 ? 11 : 3;
          const int rep = base + int(br.get(extra));
          if (sym + rep > alphabet) return fail("되풀이가 넘침");
          const uint8_t v = c == 16 ? uint8_t(prev) : 0;
          for (int r = 0; r < rep; ++r) lengths[size_t(sym++)] = v;
        }
      }
    }
    if (!h->build(lengths)) return fail("허프만 나무가 틀림");
    return true;
  }

  uint32_t lz_value(int prefix) {
    if (prefix < 4) return uint32_t(prefix + 1);
    const int extra = (prefix - 2) >> 1;
    const uint32_t offset = uint32_t(2 + (prefix & 1)) << extra;
    return offset + br.get(extra) + 1;
  }

  // 엔트로피로 줄인 그림 하나를 푼다 (level0이면 메타 부호를 쓸 수 있다)
  bool image_data(uint32_t w, uint32_t h, bool level0, std::vector<uint32_t>* out) {
    int cache_bits = 0;
    if (br.get(1)) {
      cache_bits = int(br.get(4));
      if (cache_bits < 1 || cache_bits > 11) return fail("색 캐시 크기가 틀림");
    }
    int prefix_bits = 0;
    uint32_t pw = 0;
    std::vector<uint32_t> meta;
    int groups = 1;
    if (level0 && br.get(1)) {
      prefix_bits = int(br.get(3)) + 2;
      pw = div_up(w, 1u << prefix_bits);
      if (!image_data(pw, div_up(h, 1u << prefix_bits), false, &meta)) return false;
      for (uint32_t& m : meta) {
        m = (m >> 8) & 0xffff;
        groups = std::max(groups, int(m) + 1);
      }
    }
    const int cache_size = cache_bits ? 1 << cache_bits : 0;
    std::vector<std::array<LHuff, 5>> codes(static_cast<size_t>(groups));
    for (auto& g : codes) {
      static constexpr int kAlpha[5] = {256 + 24, 256, 256, 256, 40};
      for (int k = 0; k < 5; ++k)
        if (!read_code(kAlpha[k] + (k == 0 ? cache_size : 0), &g[size_t(k)])) return false;
    }
    std::vector<uint32_t> cache(size_t(cache_size), 0);
    auto put_cache = [&](uint32_t argb) {
      if (cache_bits) cache[(0x1e35a7bdu * argb) >> (32 - cache_bits)] = argb;
    };
    const size_t total = size_t(w) * h;
    out->assign(total, 0);
    uint32_t* px = out->data();
    size_t i = 0;
    while (i < total) {
      const uint32_t x = uint32_t(i % w), y = uint32_t(i / w);
      const auto& g = codes[meta.empty() ? 0 : meta[(y >> prefix_bits) * pw + (x >> prefix_bits)]];
      const int s = g[0].read(br);
      if (s < 0 || br.eos) return fail("자료가 모자람");
      if (s < 256) {
        const int r = g[1].read(br), b = g[2].read(br), a = g[3].read(br);
        if (r < 0 || b < 0 || a < 0) return fail("기호를 읽지 못함");
        px[i] = (uint32_t(a) << 24) | (uint32_t(r) << 16) | (uint32_t(s) << 8) | uint32_t(b);
        put_cache(px[i]);
        ++i;
      } else if (s < 256 + 24) {
        const uint32_t len = lz_value(s - 256);
        const int ds = g[4].read(br);
        if (ds < 0) return fail("거리를 읽지 못함");
        const uint32_t dcode = lz_value(ds);
        int64_t dist;
        if (dcode > 120) {
          dist = int64_t(dcode) - 120;
        } else {
          dist = kDistMap[dcode - 1][0] + int64_t(kDistMap[dcode - 1][1]) * w;
          if (dist < 1) dist = 1;
        }
        if (dist > int64_t(i) || i + len > total) return fail("뒤로 가리킴이 범위를 넘음");
        for (uint32_t k = 0; k < len; ++k, ++i) {
          px[i] = px[i - size_t(dist)];
          put_cache(px[i]);
        }
      } else {
        const int idx = s - 280;
        if (idx >= cache_size) return fail("색 캐시 번호가 넘침");
        px[i] = cache[size_t(idx)];
        put_cache(px[i]);
        ++i;
      }
    }
    return true;
  }

  struct Transform {
    int type = 0;
    int bits = 0;
    uint32_t xsize = 0;  // 이 변환을 풀 때의 너비
    std::vector<uint32_t> data;
  };

  static uint32_t add_px(uint32_t a, uint32_t b) {
    const uint32_t ag = (a & 0xff00ff00u) + (b & 0xff00ff00u);
    const uint32_t rb = (a & 0x00ff00ffu) + (b & 0x00ff00ffu);
    return (ag & 0xff00ff00u) | (rb & 0x00ff00ffu);
  }
  static uint32_t avg2(uint32_t a, uint32_t b) {
    return (((a ^ b) & 0xfefefefeu) >> 1) + (a & b);
  }
  static int ch(uint32_t c, int s) { return int((c >> s) & 0xff); }
  static uint32_t select(uint32_t l, uint32_t t, uint32_t tl) {
    int pl = 0, pt = 0;
    for (int s = 0; s < 32; s += 8) {
      const int p = ch(l, s) + ch(t, s) - ch(tl, s);
      pl += std::abs(p - ch(l, s));
      pt += std::abs(p - ch(t, s));
    }
    return pl < pt ? l : t;
  }
  static int clamp255(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
  static uint32_t full(uint32_t a, uint32_t b, uint32_t c) {
    uint32_t r = 0;
    for (int s = 0; s < 32; s += 8) r |= uint32_t(clamp255(ch(a, s) + ch(b, s) - ch(c, s))) << s;
    return r;
  }
  static uint32_t half(uint32_t a, uint32_t b) {
    uint32_t r = 0;
    for (int s = 0; s < 32; s += 8) r |= uint32_t(clamp255(ch(a, s) + (ch(a, s) - ch(b, s)) / 2)) << s;
    return r;
  }
  static uint32_t predict(int mode, uint32_t l, uint32_t t, uint32_t tr, uint32_t tl) {
    switch (mode) {
      case 0: return 0xff000000u;
      case 1: return l;
      case 2: return t;
      case 3: return tr;
      case 4: return tl;
      case 5: return avg2(avg2(l, tr), t);
      case 6: return avg2(l, tl);
      case 7: return avg2(l, t);
      case 8: return avg2(tl, t);
      case 9: return avg2(t, tr);
      case 10: return avg2(avg2(l, tl), avg2(t, tr));
      case 11: return select(l, t, tl);
      case 12: return full(l, t, tl);
      case 13: return half(avg2(l, t), tl);
      default: return 0xff000000u;
    }
  }
  static int8_t delta(int8_t t, int8_t c) { return int8_t((int(t) * int(c)) >> 5); }

  bool decode_stream(uint32_t w, uint32_t h, std::vector<uint32_t>* out) {
    std::vector<Transform> tf;
    uint32_t xsize = w;
    bool seen[4] = {};
    while (br.get(1)) {
      Transform t;
      t.type = int(br.get(2));
      if (seen[t.type]) return fail("같은 변환이 두 번");
      seen[t.type] = true;
      t.xsize = xsize;
      if (t.type == 0 || t.type == 1) {
        t.bits = int(br.get(3)) + 2;
        if (!image_data(div_up(xsize, 1u << t.bits), div_up(h, 1u << t.bits), false, &t.data)) return false;
      } else if (t.type == 3) {
        const uint32_t n = br.get(8) + 1;
        if (!image_data(n, 1, false, &t.data)) return false;
        for (size_t i = 1; i < t.data.size(); ++i) t.data[i] = add_px(t.data[i], t.data[i - 1]);
        t.data.resize(256, 0);  // 넘는 번호는 투명 검정
        t.bits = n <= 2 ? 3 : n <= 4 ? 2 : n <= 16 ? 1 : 0;
        xsize = div_up(xsize, 1u << t.bits);
      }
      tf.push_back(std::move(t));
    }
    std::vector<uint32_t> px;
    if (!image_data(xsize, h, true, &px)) return false;
    // 거꾸로 푼다
    for (auto it = tf.rbegin(); it != tf.rend(); ++it) {
      const Transform& t = *it;
      const uint32_t tw = t.xsize;
      if (t.type == 2) {
        for (uint32_t& c : px) {
          const uint32_t g = (c >> 8) & 0xff;
          c = (c & 0xff00ff00u) | ((((c >> 16) + g) & 0xff) << 16) | (((c & 0xff) + g) & 0xff);
        }
      } else if (t.type == 0) {
        const uint32_t bw = div_up(tw, 1u << t.bits);
        for (uint32_t y = 0; y < h; ++y) {
          for (uint32_t x = 0; x < tw; ++x) {
            uint32_t* p = &px[size_t(y) * tw + x];
            uint32_t pred;
            if (y == 0) pred = x == 0 ? 0xff000000u : p[-1];
            else if (x == 0) pred = p[-std::ptrdiff_t(tw)];
            else {
              const int mode = int((t.data[(y >> t.bits) * bw + (x >> t.bits)] >> 8) & 0xf);
              const uint32_t l = p[-1], tt = p[-std::ptrdiff_t(tw)], tl = p[-std::ptrdiff_t(tw) - 1];
              // 맨 오른쪽 칸의 TR은 같은 줄의 맨 왼쪽 화소다
              const uint32_t tr = x + 1 < tw ? p[-std::ptrdiff_t(tw) + 1] : px[size_t(y) * tw];
              pred = predict(mode, l, tt, tr, tl);
            }
            *p = add_px(*p, pred);
          }
        }
      } else if (t.type == 1) {
        const uint32_t bw = div_up(tw, 1u << t.bits);
        for (uint32_t y = 0; y < h; ++y) {
          for (uint32_t x = 0; x < tw; ++x) {
            const uint32_t e = t.data[(y >> t.bits) * bw + (x >> t.bits)];
            const auto g2r = int8_t(e & 0xff), g2b = int8_t((e >> 8) & 0xff), r2b = int8_t((e >> 16) & 0xff);
            uint32_t& c = px[size_t(y) * tw + x];
            const auto g = int8_t((c >> 8) & 0xff);
            int r = int((c >> 16) & 0xff), b = int(c & 0xff);
            r = (r + delta(g2r, g)) & 0xff;
            b = (b + delta(g2b, g)) & 0xff;
            b = (b + delta(r2b, int8_t(r))) & 0xff;
            c = (c & 0xff00ff00u) | (uint32_t(r) << 16) | uint32_t(b);
          }
        }
      } else if (t.type == 3) {
        // 묶인 화소를 펼쳐 팔레트로 바꾼다
        const uint32_t packed_w = div_up(tw, 1u << t.bits);
        std::vector<uint32_t> outp(size_t(tw) * h);
        const int per = 1 << t.bits;
        const int bits_per = 8 >> t.bits;
        const uint32_t mask = (1u << bits_per) - 1;
        for (uint32_t y = 0; y < h; ++y) {
          for (uint32_t x = 0; x < tw; ++x) {
            const uint32_t src = px[size_t(y) * packed_w + x / uint32_t(per)];
            const uint32_t g = (src >> 8) & 0xff;
            const uint32_t idx = t.bits ? (g >> (uint32_t(bits_per) * (x % uint32_t(per)))) & mask : g;
            outp[size_t(y) * tw + x] = t.data[idx];
          }
        }
        px = std::move(outp);
      }
    }
    *out = std::move(px);
    return true;
  }
};

bool argb_to_image(const std::vector<uint32_t>& px, uint32_t w, uint32_t h, Image* out) {
  out->width = w;
  out->height = h;
  out->rgba8.resize(size_t(w) * h * 4);
  for (size_t i = 0; i < px.size(); ++i) {
    const uint32_t c = px[i];
    out->rgba8[i * 4 + 0] = uint8_t(c >> 16);
    out->rgba8[i * 4 + 1] = uint8_t(c >> 8);
    out->rgba8[i * 4 + 2] = uint8_t(c);
    out->rgba8[i * 4 + 3] = uint8_t(c >> 24);
  }
  return true;
}

bool decode_vp8l(std::span<const uint8_t> d, Image* out, std::string* error) {
  if (d.size() < 5 || d[0] != 0x2f) {
    if (error) *error = "WebP: VP8L 표지가 아님";
    return false;
  }
  Lossless L;
  L.br.in = d.subspan(1);
  const uint32_t w = L.br.get(14) + 1, h = L.br.get(14) + 1;
  L.br.get(1);  // 알파 씀
  if (L.br.get(3) != 0) {
    if (error) *error = "WebP: 모르는 VP8L 판";
    return false;
  }
  std::vector<uint32_t> px;
  if (!L.decode_stream(w, h, &px)) {
    if (error) *error = "WebP(무손실): " + L.err;
    return false;
  }
  return argb_to_image(px, w, h, out);
}

// ───────────────────────────── VP8 (손실, RFC 6386) ─────────────────────────────

struct BoolDec {
  const uint8_t* p = nullptr;
  const uint8_t* end = nullptr;
  uint32_t value = 0;
  uint32_t range = 255;
  int bit_count = 0;

  void init(const uint8_t* b, size_t n) {
    p = b;
    end = b + n;
    value = 0;
    for (int i = 0; i < 2; ++i) value = (value << 8) | next();
    range = 255;
    bit_count = 0;
  }
  uint32_t next() { return p < end ? *p++ : 0u; }
  int get(int prob) {
    const uint32_t split = 1 + (((range - 1) * uint32_t(prob)) >> 8);
    const uint32_t big = split << 8;
    int bit;
    if (value >= big) {
      bit = 1;
      range -= split;
      value -= big;
    } else {
      bit = 0;
      range = split;
    }
    while (range < 128) {
      value <<= 1;
      range <<= 1;
      if (++bit_count == 8) {
        bit_count = 0;
        value |= next();
      }
    }
    return bit;
  }
  int bit() { return get(128); }
  int value_bits(int n) {
    int v = 0;
    while (n-- > 0) v = (v << 1) | bit();
    return v;
  }
  int signed_bits(int n) {
    const int v = value_bits(n);
    return bit() ? -v : v;
  }
};

constexpr int kBPS = 32;  // 작업 버퍼 줄 폭
constexpr uint8_t kZigzag[16] = {0, 1, 4, 8, 5, 2, 3, 6, 9, 12, 13, 10, 7, 11, 14, 15};
constexpr uint8_t kBands[17] = {0, 1, 2, 3, 6, 4, 5, 6, 6, 6, 6, 6, 6, 6, 6, 7, 0};
constexpr uint8_t kCat3[] = {173, 148, 140, 0};
constexpr uint8_t kCat4[] = {176, 155, 140, 135, 0};
constexpr uint8_t kCat5[] = {180, 157, 141, 134, 130, 0};
constexpr uint8_t kCat6[] = {254, 254, 243, 230, 196, 177, 153, 140, 133, 130, 129, 0};
constexpr const uint8_t* kCat3456[] = {kCat3, kCat4, kCat5, kCat6};
// 4×4 모드: 0 DC, 1 TM, 2 VE, 3 HE, 4 RD, 5 VR, 6 LD, 7 VL, 8 HD, 9 HU. 16×16·색: DC 0, TM 1, V 2, H 3.
enum { kDC = 0, kTM = 1, kVE = 2, kHE = 3, kRD = 4, kVR = 5, kLD = 6, kVL = 7, kHD = 8, kHU = 9 };

uint8_t clip8(int v) { return uint8_t(v < 0 ? 0 : v > 255 ? 255 : v); }

struct Lossy {
  // 머리
  int mb_w = 0, mb_h = 0;
  uint32_t width = 0, height = 0;
  bool use_segment = false, update_map = false, absolute_delta = true;
  int seg_quant[4] = {}, seg_filter[4] = {};
  uint8_t seg_prob[3] = {255, 255, 255};
  int filter_simple = 0, filter_level = 0, sharpness = 0;
  bool use_lf_delta = false;
  int ref_lf_delta[4] = {}, mode_lf_delta[4] = {};
  int filter_type = 0;
  struct Quant {
    int y1[2], y2[2], uv[2];
  } dq[4];
  uint8_t proba[4][8][3][11];
  bool use_skip = false;
  int skip_p = 0;
  BoolDec br;
  std::vector<BoolDec> parts;
  // 평면 (마크로블록 크기로 맞춘다)
  std::vector<uint8_t> Y, U, V;
  int ys = 0, uvs = 0;
  // 마크로블록마다
  struct MbInfo {
    int segment = 0;
    bool i4x4 = false;
    bool inner = false;
  };
  std::vector<MbInfo> info;

  void parse_quant() {
    const int base = br.value_bits(7);
    auto opt = [&] { return br.bit() ? br.signed_bits(4) : 0; };
    const int y1dc = opt(), y2dc = opt(), y2ac = opt(), uvdc = opt(), uvac = opt();
    auto clip = [](int v, int m) { return v < 0 ? 0 : v > m ? m : v; };
    for (int s = 0; s < 4; ++s) {
      int q = base;
      if (use_segment) q = seg_quant[s] + (absolute_delta ? 0 : base);
      Quant& m = dq[s];
      m.y1[0] = vp8::kDcTable[clip(q + y1dc, 127)];
      m.y1[1] = vp8::kAcTable[clip(q, 127)];
      m.y2[0] = vp8::kDcTable[clip(q + y2dc, 127)] * 2;
      m.y2[1] = (vp8::kAcTable[clip(q + y2ac, 127)] * 101581) >> 16;
      if (m.y2[1] < 8) m.y2[1] = 8;
      m.uv[0] = vp8::kDcTable[clip(q + uvdc, 117)];
      m.uv[1] = vp8::kAcTable[clip(q + uvac, 127)];
    }
  }

  static int large_value(BoolDec& b, const uint8_t* p) {
    int v;
    if (!b.get(p[3])) {
      v = !b.get(p[4]) ? 2 : 3 + b.get(p[5]);
    } else if (!b.get(p[6])) {
      if (!b.get(p[7])) {
        v = 5 + b.get(159);
      } else {
        v = 7 + 2 * b.get(165);
        v += b.get(145);
      }
    } else {
      const int bit1 = b.get(p[8]);
      const int bit0 = b.get(p[9 + bit1]);
      const int cat = 2 * bit1 + bit0;
      v = 0;
      for (const uint8_t* t = kCat3456[cat]; *t; ++t) v += v + b.get(*t);
      v += 3 + (8 << cat);
    }
    return v;
  }

  // 한 블록의 계수를 읽는다. 마지막 0 아닌 계수 다음 자리를 돌려준다.
  int coeffs(BoolDec& b, int type, int ctx, const int* q, int n, int* out) const {
    const uint8_t* p = proba[type][kBands[n]][ctx];
    for (; n < 16; ++n) {
      if (!b.get(p[0])) return n;
      while (!b.get(p[1])) {
        ++n;
        if (n == 16) return 16;
        p = proba[type][kBands[n]][0];
      }
      int v;
      if (!b.get(p[2])) {
        v = 1;
        p = proba[type][kBands[n + 1]][1];
      } else {
        v = large_value(b, p);
        p = proba[type][kBands[n + 1]][2];
      }
      const int s = b.bit() ? -v : v;
      out[kZigzag[n]] = s * q[n > 0 ? 1 : 0];
    }
    return 16;
  }

  static void idct_add(const int* in, uint8_t* dst) {
    auto mul1 = [](int a) { return ((a * 20091) >> 16) + a; };
    auto mul2 = [](int a) { return (a * 35468) >> 16; };
    int tmp[16];
    for (int i = 0; i < 4; ++i) {
      const int a = in[i] + in[8 + i];
      const int b = in[i] - in[8 + i];
      const int c = mul2(in[4 + i]) - mul1(in[12 + i]);
      const int d = mul1(in[4 + i]) + mul2(in[12 + i]);
      tmp[i * 4 + 0] = a + d;
      tmp[i * 4 + 1] = b + c;
      tmp[i * 4 + 2] = b - c;
      tmp[i * 4 + 3] = a - d;
    }
    for (int i = 0; i < 4; ++i) {
      const int dc = tmp[i] + 4;
      const int a = dc + tmp[8 + i];
      const int b = dc - tmp[8 + i];
      const int c = mul2(tmp[4 + i]) - mul1(tmp[12 + i]);
      const int d = mul1(tmp[4 + i]) + mul2(tmp[12 + i]);
      uint8_t* row = dst + i * kBPS;
      row[0] = clip8(row[0] + ((a + d) >> 3));
      row[1] = clip8(row[1] + ((b + c) >> 3));
      row[2] = clip8(row[2] + ((b - c) >> 3));
      row[3] = clip8(row[3] + ((a - d) >> 3));
    }
  }

  static void wht(const int* in, int* out) {
    int tmp[16];
    for (int i = 0; i < 4; ++i) {
      const int a0 = in[0 + i] + in[12 + i];
      const int a1 = in[4 + i] + in[8 + i];
      const int a2 = in[4 + i] - in[8 + i];
      const int a3 = in[0 + i] - in[12 + i];
      tmp[0 + i] = a0 + a1;
      tmp[8 + i] = a0 - a1;
      tmp[4 + i] = a3 + a2;
      tmp[12 + i] = a3 - a2;
    }
    for (int i = 0; i < 4; ++i) {
      const int dc = tmp[0 + i * 4] + 3;
      const int a0 = dc + tmp[3 + i * 4];
      const int a1 = tmp[1 + i * 4] + tmp[2 + i * 4];
      const int a2 = tmp[1 + i * 4] - tmp[2 + i * 4];
      const int a3 = dc - tmp[3 + i * 4];
      out[(i * 4 + 0) * 16] = (a0 + a1) >> 3;
      out[(i * 4 + 1) * 16] = (a3 + a2) >> 3;
      out[(i * 4 + 2) * 16] = (a0 - a1) >> 3;
      out[(i * 4 + 3) * 16] = (a3 - a2) >> 3;
    }
  }

  // ── 예측 (dst는 작업 버퍼 안, 위·왼쪽 화소가 채워져 있다) ──
  static void true_motion(uint8_t* dst, int size) {
    const uint8_t* top = dst - kBPS;
    const int tl = top[-1];
    for (int y = 0; y < size; ++y) {
      const int l = dst[y * kBPS - 1];
      for (int x = 0; x < size; ++x) dst[y * kBPS + x] = clip8(l + top[x] - tl);
    }
  }
  static void fill(uint8_t* dst, int size, int v) {
    for (int y = 0; y < size; ++y) std::memset(dst + y * kBPS, v, size_t(size));
  }
  static void pred_block(uint8_t* dst, int size, int mode, bool has_top, bool has_left) {
    switch (mode) {
      case kTM: true_motion(dst, size); break;
      case kVE:
        for (int y = 0; y < size; ++y) std::memcpy(dst + y * kBPS, dst - kBPS, size_t(size));
        break;
      case kHE:
        for (int y = 0; y < size; ++y) std::memset(dst + y * kBPS, dst[y * kBPS - 1], size_t(size));
        break;
      default: {  // DC
        const int shift = size == 16 ? 4 : 3;
        int sum = 0;
        if (has_top && has_left) {
          for (int i = 0; i < size; ++i) sum += dst[i - kBPS] + dst[i * kBPS - 1];
          fill(dst, size, (sum + size) >> (shift + 1));
        } else if (has_top) {
          for (int i = 0; i < size; ++i) sum += dst[i - kBPS];
          fill(dst, size, (sum + size / 2) >> shift);
        } else if (has_left) {
          for (int i = 0; i < size; ++i) sum += dst[i * kBPS - 1];
          fill(dst, size, (sum + size / 2) >> shift);
        } else {
          fill(dst, size, 0x80);
        }
      }
    }
  }
  static uint8_t avg3(int a, int b, int c) { return uint8_t((a + 2 * b + c + 2) >> 2); }
  static uint8_t avg2(int a, int b) { return uint8_t((a + b + 1) >> 1); }
  static void pred4(uint8_t* dst, int mode) {
    auto D = [&](int x, int y) -> uint8_t& { return dst[x + y * kBPS]; };
    const uint8_t* top = dst - kBPS;
    const int I = dst[-1], J = dst[-1 + kBPS], K = dst[-1 + 2 * kBPS], L = dst[-1 + 3 * kBPS];
    const int X = top[-1], A = top[0], B = top[1], C = top[2], Dd = top[3];
    const int E = top[4], F = top[5], G = top[6], H = top[7];
    switch (mode) {
      case kDC: {
        int dc = 4;
        for (int i = 0; i < 4; ++i) dc += top[i] + dst[-1 + i * kBPS];
        fill(dst, 4, dc >> 3);
        break;
      }
      case kTM: true_motion(dst, 4); break;
      case kVE: {
        const uint8_t v[4] = {avg3(X, A, B), avg3(A, B, C), avg3(B, C, Dd), avg3(C, Dd, E)};
        for (int y = 0; y < 4; ++y) std::memcpy(dst + y * kBPS, v, 4);
        break;
      }
      case kHE: {
        std::memset(dst, avg3(X, I, J), 4);
        std::memset(dst + kBPS, avg3(I, J, K), 4);
        std::memset(dst + 2 * kBPS, avg3(J, K, L), 4);
        std::memset(dst + 3 * kBPS, avg3(K, L, L), 4);
        break;
      }
      case kRD:
        D(0, 3) = avg3(J, K, L);
        D(1, 3) = D(0, 2) = avg3(I, J, K);
        D(2, 3) = D(1, 2) = D(0, 1) = avg3(X, I, J);
        D(3, 3) = D(2, 2) = D(1, 1) = D(0, 0) = avg3(A, X, I);
        D(3, 2) = D(2, 1) = D(1, 0) = avg3(B, A, X);
        D(3, 1) = D(2, 0) = avg3(C, B, A);
        D(3, 0) = avg3(Dd, C, B);
        break;
      case kLD:
        D(0, 0) = avg3(A, B, C);
        D(1, 0) = D(0, 1) = avg3(B, C, Dd);
        D(2, 0) = D(1, 1) = D(0, 2) = avg3(C, Dd, E);
        D(3, 0) = D(2, 1) = D(1, 2) = D(0, 3) = avg3(Dd, E, F);
        D(3, 1) = D(2, 2) = D(1, 3) = avg3(E, F, G);
        D(3, 2) = D(2, 3) = avg3(F, G, H);
        D(3, 3) = avg3(G, H, H);
        break;
      case kVR:
        D(0, 0) = D(1, 2) = avg2(X, A);
        D(1, 0) = D(2, 2) = avg2(A, B);
        D(2, 0) = D(3, 2) = avg2(B, C);
        D(3, 0) = avg2(C, Dd);
        D(0, 3) = avg3(K, J, I);
        D(0, 2) = avg3(J, I, X);
        D(0, 1) = D(1, 3) = avg3(I, X, A);
        D(1, 1) = D(2, 3) = avg3(X, A, B);
        D(2, 1) = D(3, 3) = avg3(A, B, C);
        D(3, 1) = avg3(B, C, Dd);
        break;
      case kVL:
        D(0, 0) = avg2(A, B);
        D(1, 0) = D(0, 2) = avg2(B, C);
        D(2, 0) = D(1, 2) = avg2(C, Dd);
        D(3, 0) = D(2, 2) = avg2(Dd, E);
        D(0, 1) = avg3(A, B, C);
        D(1, 1) = D(0, 3) = avg3(B, C, Dd);
        D(2, 1) = D(1, 3) = avg3(C, Dd, E);
        D(3, 1) = D(2, 3) = avg3(Dd, E, F);
        D(3, 2) = avg3(E, F, G);
        D(3, 3) = avg3(F, G, H);
        break;
      case kHU:
        D(0, 0) = avg2(I, J);
        D(2, 0) = D(0, 1) = avg2(J, K);
        D(2, 1) = D(0, 2) = avg2(K, L);
        D(1, 0) = avg3(I, J, K);
        D(3, 0) = D(1, 1) = avg3(J, K, L);
        D(3, 1) = D(1, 2) = avg3(K, L, L);
        D(3, 2) = D(2, 2) = D(0, 3) = D(1, 3) = D(2, 3) = D(3, 3) = uint8_t(L);
        break;
      case kHD:
        D(0, 0) = D(2, 1) = avg2(I, X);
        D(0, 1) = D(2, 2) = avg2(J, I);
        D(0, 2) = D(2, 3) = avg2(K, J);
        D(0, 3) = avg2(L, K);
        D(3, 0) = avg3(A, B, C);
        D(2, 0) = avg3(X, A, B);
        D(1, 0) = D(3, 1) = avg3(I, X, A);
        D(1, 1) = D(3, 2) = avg3(J, I, X);
        D(1, 2) = D(3, 3) = avg3(K, J, I);
        D(1, 3) = avg3(L, K, J);
        break;
      default: break;
    }
  }

  // ── 고리 필터 ──
  static int sclip1(int v) { return v < -128 ? -128 : v > 127 ? 127 : v; }
  static int sclip2(int v) { return v < -16 ? -16 : v > 15 ? 15 : v; }
  static void filter2(uint8_t* p, int s) {
    const int p1 = p[-2 * s], p0 = p[-s], q0 = p[0], q1 = p[s];
    const int a = 3 * (q0 - p0) + sclip1(p1 - q1);
    const int a1 = sclip2((a + 4) >> 3);
    const int a2 = sclip2((a + 3) >> 3);
    p[-s] = clip8(p0 + a2);
    p[0] = clip8(q0 - a1);
  }
  static void filter4(uint8_t* p, int s) {
    const int p1 = p[-2 * s], p0 = p[-s], q0 = p[0], q1 = p[s];
    const int a = 3 * (q0 - p0);
    const int a1 = sclip2((a + 4) >> 3);
    const int a2 = sclip2((a + 3) >> 3);
    const int a3 = (a1 + 1) >> 1;
    p[-2 * s] = clip8(p1 + a3);
    p[-s] = clip8(p0 + a2);
    p[0] = clip8(q0 - a1);
    p[s] = clip8(q1 - a3);
  }
  static void filter6(uint8_t* p, int s) {
    const int p2 = p[-3 * s], p1 = p[-2 * s], p0 = p[-s], q0 = p[0], q1 = p[s], q2 = p[2 * s];
    const int a = sclip1(3 * (q0 - p0) + sclip1(p1 - q1));
    const int a1 = (27 * a + 63) >> 7;
    const int a2 = (18 * a + 63) >> 7;
    const int a3 = (9 * a + 63) >> 7;
    p[-3 * s] = clip8(p2 + a3);
    p[-2 * s] = clip8(p1 + a2);
    p[-s] = clip8(p0 + a1);
    p[0] = clip8(q0 - a1);
    p[s] = clip8(q1 - a2);
    p[2 * s] = clip8(q2 - a3);
  }
  static bool hev(const uint8_t* p, int s, int t) {
    return std::abs(p[-2 * s] - p[-s]) > t || std::abs(p[s] - p[0]) > t;
  }
  static bool needs(const uint8_t* p, int s, int t) {
    return 4 * std::abs(p[-s] - p[0]) + std::abs(p[-2 * s] - p[s]) <= t;
  }
  static bool needs2(const uint8_t* p, int s, int t, int it) {
    if (4 * std::abs(p[-s] - p[0]) + std::abs(p[-2 * s] - p[s]) > t) return false;
    return std::abs(p[-4 * s] - p[-3 * s]) <= it && std::abs(p[-3 * s] - p[-2 * s]) <= it &&
           std::abs(p[-2 * s] - p[-s]) <= it && std::abs(p[3 * s] - p[2 * s]) <= it &&
           std::abs(p[2 * s] - p[s]) <= it && std::abs(p[s] - p[0]) <= it;
  }
  // hs: 가장자리를 가로지르는 걸음, vs: 가장자리를 따라가는 걸음
  static void simple_edge(uint8_t* p, int hs, int vs, int thresh) {
    const int t2 = 2 * thresh + 1;
    for (int i = 0; i < 16; ++i)
      if (needs(p + i * vs, hs, t2)) filter2(p + i * vs, hs);
  }
  static void loop(uint8_t* p, int hs, int vs, int size, int thresh, int ithresh, int hev_t, bool mb_edge) {
    const int t2 = 2 * thresh + 1;
    for (int i = 0; i < size; ++i, p += vs) {
      if (!needs2(p, hs, t2, ithresh)) continue;
      if (hev(p, hs, hev_t)) filter2(p, hs);
      else if (mb_edge) filter6(p, hs);
      else filter4(p, hs);
    }
  }

  void filter_frame() {
    if (filter_type == 0) return;
    struct FInfo {
      int limit = 0, ilevel = 0, hev = 0;
    } fs[4][2];
    for (int s = 0; s < 4; ++s) {
      int base = filter_level;
      if (use_segment) base = seg_filter[s] + (absolute_delta ? 0 : filter_level);
      for (int i4 = 0; i4 < 2; ++i4) {
        int level = base;
        if (use_lf_delta) {
          level += ref_lf_delta[0];
          if (i4) level += mode_lf_delta[0];
        }
        level = std::clamp(level, 0, 63);
        FInfo& f = fs[s][i4];
        if (level > 0) {
          int il = level;
          if (sharpness > 0) {
            il >>= sharpness > 4 ? 2 : 1;
            if (il > 9 - sharpness) il = 9 - sharpness;
          }
          if (il < 1) il = 1;
          f.ilevel = il;
          f.limit = 2 * level + il;
          f.hev = level >= 40 ? 2 : level >= 15 ? 1 : 0;
        }
      }
    }
    for (int my = 0; my < mb_h; ++my) {
      for (int mx = 0; mx < mb_w; ++mx) {
        const MbInfo& m = info[size_t(my * mb_w + mx)];
        const FInfo& f = fs[m.segment][m.i4x4 ? 1 : 0];
        if (f.limit == 0) continue;
        uint8_t* y = &Y[size_t(my * 16) * size_t(ys) + size_t(mx * 16)];
        if (filter_type == 1) {
          if (mx > 0) simple_edge(y, 1, ys, f.limit + 4);
          if (m.inner)
            for (int k = 4; k < 16; k += 4) simple_edge(y + k, 1, ys, f.limit);
          if (my > 0) simple_edge(y, ys, 1, f.limit + 4);
          if (m.inner)
            for (int k = 4; k < 16; k += 4) simple_edge(y + k * ys, ys, 1, f.limit);
        } else {
          uint8_t* u = &U[size_t(my * 8) * size_t(uvs) + size_t(mx * 8)];
          uint8_t* v = &V[size_t(my * 8) * size_t(uvs) + size_t(mx * 8)];
          if (mx > 0) {
            loop(y, 1, ys, 16, f.limit + 4, f.ilevel, f.hev, true);
            loop(u, 1, uvs, 8, f.limit + 4, f.ilevel, f.hev, true);
            loop(v, 1, uvs, 8, f.limit + 4, f.ilevel, f.hev, true);
          }
          if (m.inner) {
            for (int k = 4; k < 16; k += 4) loop(y + k, 1, ys, 16, f.limit, f.ilevel, f.hev, false);
            loop(u + 4, 1, uvs, 8, f.limit, f.ilevel, f.hev, false);
            loop(v + 4, 1, uvs, 8, f.limit, f.ilevel, f.hev, false);
          }
          if (my > 0) {
            loop(y, ys, 1, 16, f.limit + 4, f.ilevel, f.hev, true);
            loop(u, uvs, 1, 8, f.limit + 4, f.ilevel, f.hev, true);
            loop(v, uvs, 1, 8, f.limit + 4, f.ilevel, f.hev, true);
          }
          if (m.inner) {
            for (int k = 4; k < 16; k += 4) loop(y + k * ys, ys, 1, 16, f.limit, f.ilevel, f.hev, false);
            loop(u + 4 * uvs, uvs, 1, 8, f.limit, f.ilevel, f.hev, false);
            loop(v + 4 * uvs, uvs, 1, 8, f.limit, f.ilevel, f.hev, false);
          }
        }
      }
    }
  }

  bool decode(std::span<const uint8_t> d, std::string* err) {
    auto fail = [&](const char* why) {
      if (err) *err = std::string("WebP(손실): ") + why;
      return false;
    };
    if (d.size() < 10) return fail("자료가 짧음");
    const uint32_t bits = le24(d.data());
    if (bits & 1) return fail("키프레임이 아님");
    if (!((bits >> 4) & 1)) return fail("보이지 않는 프레임");
    const uint32_t part0 = bits >> 5;
    if (d[3] != 0x9d || d[4] != 0x01 || d[5] != 0x2a) return fail("시작 부호가 틀림");
    width = le16(&d[6]) & 0x3fff;
    height = le16(&d[8]) & 0x3fff;
    if (!width || !height) return fail("크기가 0");
    mb_w = int((width + 15) >> 4);
    mb_h = int((height + 15) >> 4);
    const uint8_t* buf = d.data() + 10;
    size_t left = d.size() - 10;
    if (part0 > left) return fail("첫 조각 길이가 틀림");
    br.init(buf, part0);
    buf += part0;
    left -= part0;
    br.bit();  // 색 공간
    br.bit();  // 자르기
    use_segment = br.bit();
    if (use_segment) {
      update_map = br.bit();
      if (br.bit()) {
        absolute_delta = br.bit();
        for (int& q : seg_quant) q = br.bit() ? br.signed_bits(7) : 0;
        for (int& f : seg_filter) f = br.bit() ? br.signed_bits(6) : 0;
      }
      if (update_map)
        for (uint8_t& p : seg_prob) p = uint8_t(br.bit() ? br.value_bits(8) : 255);
    }
    filter_simple = br.bit();
    filter_level = br.value_bits(6);
    sharpness = br.value_bits(3);
    use_lf_delta = br.bit();
    if (use_lf_delta && br.bit()) {
      for (int& v : ref_lf_delta)
        if (br.bit()) v = br.signed_bits(6);
      for (int& v : mode_lf_delta)
        if (br.bit()) v = br.signed_bits(6);
    }
    filter_type = filter_level == 0 ? 0 : filter_simple ? 1 : 2;
    const int nparts = 1 << br.value_bits(2);
    if (left < size_t(3 * (nparts - 1))) return fail("조각 크기를 읽지 못함");
    const uint8_t* sz = buf;
    const uint8_t* pstart = buf + 3 * (nparts - 1);
    size_t pleft = left - size_t(3 * (nparts - 1));
    parts.resize(size_t(nparts));
    for (int p = 0; p < nparts - 1; ++p) {
      size_t ps = le24(sz + 3 * p);
      if (ps > pleft) ps = pleft;
      parts[size_t(p)].init(pstart, ps);
      pstart += ps;
      pleft -= ps;
    }
    parts[size_t(nparts - 1)].init(pstart, pleft);
    parse_quant();
    br.bit();  // refresh_entropy_probs (키프레임은 무시)
    for (int t = 0; t < 4; ++t)
      for (int b = 0; b < 8; ++b)
        for (int c = 0; c < 3; ++c)
          for (int p = 0; p < 11; ++p) {
            const size_t i = size_t(((t * 8 + b) * 3 + c) * 11 + p);
            proba[t][b][c][p] =
                uint8_t(br.get(vp8::kCoeffsUpdateProba[i]) ? br.value_bits(8) : vp8::kCoeffsProba0[i]);
          }
    use_skip = br.bit();
    if (use_skip) skip_p = br.value_bits(8);

    ys = mb_w * 16;
    uvs = mb_w * 8;
    Y.assign(size_t(ys) * size_t(mb_h * 16), 0);
    U.assign(size_t(uvs) * size_t(mb_h * 8), 0);
    V.assign(U.size(), 0);
    info.assign(size_t(mb_w * mb_h), {});

    std::vector<uint8_t> intra_t(size_t(mb_w * 4), kDC);
    std::vector<uint8_t> nz_top_y(size_t(mb_w * 4)), nz_top_u(size_t(mb_w * 2)), nz_top_v(size_t(mb_w * 2)),
        nz_top_dc(static_cast<size_t>(mb_w));
    // 작업 버퍼: 위 한 줄 + 16줄, 왼쪽 8칸 여유
    std::array<uint8_t, kBPS * 17> ywork{};
    std::array<uint8_t, kBPS * 9> uwork{}, vwork{};
    uint8_t* yd = ywork.data() + kBPS + 8;
    uint8_t* ud = uwork.data() + kBPS + 8;
    uint8_t* vd = vwork.data() + kBPS + 8;

    for (int my = 0; my < mb_h; ++my) {
      uint8_t intra_l[4] = {kDC, kDC, kDC, kDC};
      uint8_t nz_left_y[4] = {}, nz_left_u[2] = {}, nz_left_v[2] = {};
      uint8_t nz_left_dc = 0;
      BoolDec& tb = parts[size_t(my % nparts)];
      for (int mx = 0; mx < mb_w; ++mx) {
        MbInfo& mi = info[size_t(my * mb_w + mx)];
        // ── 모드 ──
        if (update_map)
          mi.segment = !br.get(seg_prob[0]) ? br.get(seg_prob[1]) : br.get(seg_prob[2]) + 2;
        const bool skip = use_skip ? br.get(skip_p) != 0 : false;
        mi.i4x4 = !br.get(145);
        uint8_t modes[16];
        int ymode = kDC;
        uint8_t* top = &intra_t[size_t(mx * 4)];
        if (!mi.i4x4) {
          ymode = br.get(156) ? (br.get(128) ? kTM : kHE) : (br.get(163) ? kVE : kDC);
          std::memset(top, ymode, 4);
          std::memset(intra_l, ymode, 4);
        } else {
          for (int y = 0; y < 4; ++y) {
            int m = intra_l[y];
            for (int x = 0; x < 4; ++x) {
              const uint8_t* pr = &vp8::kBModesProba[(size_t(top[x]) * 10 + size_t(m)) * 9];
              m = !br.get(pr[0])   ? kDC
                  : !br.get(pr[1]) ? kTM
                  : !br.get(pr[2]) ? kVE
                  : !br.get(pr[3]) ? (!br.get(pr[4]) ? kHE : (!br.get(pr[5]) ? kRD : kVR))
                                   : (!br.get(pr[6]) ? kLD : (!br.get(pr[7]) ? kVL : (!br.get(pr[8]) ? kHD : kHU)));
              top[x] = uint8_t(m);
              modes[y * 4 + x] = uint8_t(m);
            }
            intra_l[y] = uint8_t(m);
          }
        }
        const int uvmode = !br.get(142) ? kDC : !br.get(114) ? kVE : br.get(183) ? kTM : kHE;

        // ── 계수 ──
        int coef[384] = {};
        bool any = false;
        const Quant& q = dq[mi.segment];
        if (!skip) {
          int first = 0, ac_type = 3;
          if (!mi.i4x4) {
            int dc[16] = {};
            const int ctx = nz_top_dc[size_t(mx)] + nz_left_dc;
            const int nz = coeffs(tb, 1, ctx, q.y2, 0, dc);
            nz_top_dc[size_t(mx)] = nz_left_dc = nz > 0;
            wht(dc, coef);
            first = 1;
            ac_type = 0;
          }
          for (int y = 0; y < 4; ++y) {
            for (int x = 0; x < 4; ++x) {
              int* blk = coef + (y * 4 + x) * 16;
              const int ctx = nz_top_y[size_t(mx * 4 + x)] + nz_left_y[y];
              const int nz = coeffs(tb, ac_type, ctx, q.y1, first, blk);
              nz_top_y[size_t(mx * 4 + x)] = nz_left_y[y] = nz > first;
            }
          }
          for (int c = 0; c < 2; ++c) {
            uint8_t* tnz = c == 0 ? &nz_top_u[size_t(mx * 2)] : &nz_top_v[size_t(mx * 2)];
            uint8_t* lnz = c == 0 ? nz_left_u : nz_left_v;
            for (int y = 0; y < 2; ++y) {
              for (int x = 0; x < 2; ++x) {
                int* blk = coef + (16 + c * 4 + y * 2 + x) * 16;
                const int nz = coeffs(tb, 2, tnz[x] + lnz[y], q.uv, 0, blk);
                tnz[x] = lnz[y] = nz > 0;
              }
            }
          }
          for (int v : coef)
            if (v) {
              any = true;
              break;
            }
        } else {
          std::memset(&nz_top_y[size_t(mx * 4)], 0, 4);
          std::memset(nz_left_y, 0, 4);
          std::memset(&nz_top_u[size_t(mx * 2)], 0, 2);
          std::memset(&nz_top_v[size_t(mx * 2)], 0, 2);
          std::memset(nz_left_u, 0, 2);
          std::memset(nz_left_v, 0, 2);
          if (!mi.i4x4) nz_top_dc[size_t(mx)] = nz_left_dc = 0;
        }
        mi.inner = mi.i4x4 || any;

        // ── 작업 버퍼에 이웃 화소를 채운다 (거르기 전 값) ──
        const int px0 = mx * 16, py0 = my * 16;
        for (int j = 0; j < 16; ++j) yd[j * kBPS - 1] = mx > 0 ? Y[size_t(py0 + j) * size_t(ys) + size_t(px0 - 1)] : 129;
        for (int j = 0; j < 8; ++j) {
          ud[j * kBPS - 1] = mx > 0 ? U[size_t(my * 8 + j) * size_t(uvs) + size_t(mx * 8 - 1)] : 129;
          vd[j * kBPS - 1] = mx > 0 ? V[size_t(my * 8 + j) * size_t(uvs) + size_t(mx * 8 - 1)] : 129;
        }
        if (my == 0) {
          std::memset(yd - kBPS - 1, 127, 21);
          std::memset(ud - kBPS - 1, 127, 9);
          std::memset(vd - kBPS - 1, 127, 9);
        } else {
          const uint8_t* yrow = &Y[size_t(py0 - 1) * size_t(ys)];
          const uint8_t* urow = &U[size_t(my * 8 - 1) * size_t(uvs)];
          const uint8_t* vrow = &V[size_t(my * 8 - 1) * size_t(uvs)];
          std::memcpy(yd - kBPS, yrow + px0, 16);
          std::memcpy(ud - kBPS, urow + mx * 8, 8);
          std::memcpy(vd - kBPS, vrow + mx * 8, 8);
          yd[-kBPS - 1] = mx > 0 ? yrow[px0 - 1] : 129;
          ud[-kBPS - 1] = mx > 0 ? urow[mx * 8 - 1] : 129;
          vd[-kBPS - 1] = mx > 0 ? vrow[mx * 8 - 1] : 129;
          for (int k = 0; k < 4; ++k) yd[-kBPS + 16 + k] = mx + 1 < mb_w ? yrow[px0 + 16 + k] : yrow[px0 + 15];
        }

        // ── 예측과 나머지 더하기 ──
        if (mi.i4x4) {
          for (int r = 1; r < 4; ++r) std::memcpy(yd + (4 * r - 1) * kBPS + 16, yd - kBPS + 16, 4);
          for (int n = 0; n < 16; ++n) {
            uint8_t* dst = yd + (n & 3) * 4 + (n >> 2) * 4 * kBPS;
            pred4(dst, modes[n]);
            idct_add(coef + n * 16, dst);
          }
        } else {
          pred_block(yd, 16, ymode, my > 0, mx > 0);
          for (int n = 0; n < 16; ++n) idct_add(coef + n * 16, yd + (n & 3) * 4 + (n >> 2) * 4 * kBPS);
        }
        pred_block(ud, 8, uvmode, my > 0, mx > 0);
        pred_block(vd, 8, uvmode, my > 0, mx > 0);
        for (int n = 0; n < 4; ++n) {
          idct_add(coef + (16 + n) * 16, ud + (n & 1) * 4 + (n >> 1) * 4 * kBPS);
          idct_add(coef + (20 + n) * 16, vd + (n & 1) * 4 + (n >> 1) * 4 * kBPS);
        }
        for (int j = 0; j < 16; ++j) std::memcpy(&Y[size_t(py0 + j) * size_t(ys) + size_t(px0)], yd + j * kBPS, 16);
        for (int j = 0; j < 8; ++j) {
          std::memcpy(&U[size_t(my * 8 + j) * size_t(uvs) + size_t(mx * 8)], ud + j * kBPS, 8);
          std::memcpy(&V[size_t(my * 8 + j) * size_t(uvs) + size_t(mx * 8)], vd + j * kBPS, 8);
        }
      }
    }
    filter_frame();
    return true;
  }

  static uint8_t yuv_clip(int v) {
    return uint8_t((v & ~16383) == 0 ? v >> 6 : v < 0 ? 0 : 255);
  }

  // YUV420 → RGBA (색은 9-3-3-1 쌍선형으로 늘린다)
  void to_rgba(Image* out) const {
    out->width = width;
    out->height = height;
    out->rgba8.resize(size_t(width) * height * 4);
    const int cw = int((width + 1) / 2), chh = int((height + 1) / 2);
    auto cu = [&](const std::vector<uint8_t>& P, int x, int y) {
      x = std::clamp(x, 0, cw - 1);
      y = std::clamp(y, 0, chh - 1);
      return int(P[size_t(y) * size_t(uvs) + size_t(x)]);
    };
    for (uint32_t y = 0; y < height; ++y) {
      // 이 줄에 가까운 색 줄과 먼 색 줄
      const int cy = int(y) >> 1;
      const int cy2 = (y & 1) ? cy + 1 : cy - 1;
      for (uint32_t x = 0; x < width; ++x) {
        const int cx = int(x) >> 1;
        const int cx2 = (x & 1) ? cx + 1 : cx - 1;
        auto up = [&](const std::vector<uint8_t>& P) {
          return (9 * cu(P, cx, cy) + 3 * cu(P, cx2, cy) + 3 * cu(P, cx, cy2) + cu(P, cx2, cy2) + 8) >> 4;
        };
        const int u = up(U), v = up(V);
        const int yy = Y[size_t(y) * size_t(ys) + x];
        const int yv = (yy * 19077) >> 8;
        uint8_t* o = &out->rgba8[(size_t(y) * width + x) * 4];
        o[0] = yuv_clip(yv + ((v * 26149) >> 8) - 14234);
        o[1] = yuv_clip(yv - ((u * 6419) >> 8) - ((v * 13320) >> 8) + 8708);
        o[2] = yuv_clip(yv + ((u * 33050) >> 8) - 17685);
        o[3] = 255;
      }
    }
  }
};

// ALPH 덩어리 → 알파 평면
bool decode_alpha(std::span<const uint8_t> a, uint32_t w, uint32_t h, std::vector<uint8_t>* alpha, std::string* err) {
  if (a.empty()) return false;
  const int method = a[0] & 3, filter = (a[0] >> 2) & 3;
  alpha->assign(size_t(w) * h, 255);
  if (method == 0) {
    if (a.size() - 1 < size_t(w) * h) {
      if (err) *err = "WebP: 알파 자료가 모자람";
      return false;
    }
    std::memcpy(alpha->data(), a.data() + 1, size_t(w) * h);
  } else if (method == 1) {
    Lossless L;
    L.br.in = a.subspan(1);
    std::vector<uint32_t> px;
    if (!L.decode_stream(w, h, &px)) {
      if (err) *err = "WebP(알파): " + L.err;
      return false;
    }
    for (size_t i = 0; i < px.size(); ++i) (*alpha)[i] = uint8_t(px[i] >> 8);
  } else {
    if (err) *err = "WebP: 모르는 알파 압축";
    return false;
  }
  uint8_t* p = alpha->data();
  for (uint32_t y = 0; y < h && filter; ++y) {
    uint8_t* row = p + size_t(y) * w;
    const uint8_t* up = y ? row - w : nullptr;
    for (uint32_t x = 0; x < w; ++x) {
      int pred;
      if (y == 0) pred = x ? row[x - 1] : 0;
      else if (x == 0) pred = up[0];
      else if (filter == 1) pred = row[x - 1];
      else if (filter == 2) pred = up[x];
      else pred = std::clamp(int(row[x - 1]) + up[x] - up[x - 1], 0, 255);
      row[x] = uint8_t(row[x] + pred);
    }
  }
  return true;
}

bool decode_frame(std::span<const uint8_t> vp8, bool lossless, std::span<const uint8_t> alph, Image* out,
                  std::string* error) {
  if (lossless) return decode_vp8l(vp8, out, error);
  Lossy L;
  if (!L.decode(vp8, error)) return false;
  L.to_rgba(out);
  if (!alph.empty()) {
    std::vector<uint8_t> a;
    if (!decode_alpha(alph, out->width, out->height, &a, error)) return false;
    for (size_t i = 0; i < a.size(); ++i) out->rgba8[i * 4 + 3] = a[i];
  }
  return true;
}
}  // namespace

bool decode_webp(std::span<const uint8_t> d, Image* out, std::string* error) {
  auto fail = [&](const char* why) {
    if (error) *error = std::string("WebP: ") + why;
    return false;
  };
  if (d.size() < 20 || std::memcmp(d.data(), "RIFF", 4) != 0 || std::memcmp(d.data() + 8, "WEBP", 4) != 0)
    return fail("RIFF/WEBP 머리가 아님");
  const size_t riff_end = std::min(d.size(), size_t(le32(&d[4])) + 8);
  std::span<const uint8_t> vp8, alph;
  bool lossless = false;
  uint32_t canvas_w = 0, canvas_h = 0;
  bool anim = false;
  uint32_t fx = 0, fy = 0;
  // 덩어리를 훑는다 (움직이는 그림은 첫 ANMF 안을 본다)
  auto scan = [&](auto&& self, size_t p, size_t end) -> void {
    while (p + 8 <= end) {
      const char* tag = reinterpret_cast<const char*>(&d[p]);
      const size_t len = le32(&d[p + 4]);
      const size_t body = p + 8;
      if (len > end - body) break;
      if (std::memcmp(tag, "VP8 ", 4) == 0 && vp8.empty()) {
        vp8 = d.subspan(body, len);
      } else if (std::memcmp(tag, "VP8L", 4) == 0 && vp8.empty()) {
        vp8 = d.subspan(body, len);
        lossless = true;
      } else if (std::memcmp(tag, "ALPH", 4) == 0 && alph.empty()) {
        alph = d.subspan(body, len);
      } else if (std::memcmp(tag, "VP8X", 4) == 0 && len >= 10) {
        anim = (d[body] & 2) != 0;
        canvas_w = le24(&d[body + 4]) + 1;
        canvas_h = le24(&d[body + 7]) + 1;
      } else if (std::memcmp(tag, "ANMF", 4) == 0 && vp8.empty() && len >= 16) {
        fx = le24(&d[body]) * 2;
        fy = le24(&d[body + 3]) * 2;
        self(self, body + 16, body + len);
      }
      p = body + len + (len & 1);
    }
  };
  scan(scan, 12, riff_end);
  if (vp8.empty()) return fail("그림 덩어리(VP8/VP8L)가 없음");
  Image frame;
  if (!decode_frame(vp8, lossless, alph, &frame, error)) return false;
  if (anim && canvas_w && canvas_h && (canvas_w != frame.width || canvas_h != frame.height || fx || fy)) {
    // 첫 장을 바탕(투명) 위 제자리에 놓는다
    out->width = canvas_w;
    out->height = canvas_h;
    out->rgba8.assign(size_t(canvas_w) * canvas_h * 4, 0);
    for (uint32_t y = 0; y < frame.height && fy + y < canvas_h; ++y) {
      const uint32_t n = std::min(frame.width, canvas_w > fx ? canvas_w - fx : 0u);
      std::memcpy(&out->rgba8[(size_t(fy + y) * canvas_w + fx) * 4], &frame.rgba8[size_t(y) * frame.width * 4],
                  size_t(n) * 4);
    }
  } else {
    *out = std::move(frame);
  }
  out->format = "webp";
  out->srgb = true;
  return true;
}

}  // namespace prism::image
