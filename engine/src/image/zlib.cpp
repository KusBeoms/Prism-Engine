// deflate 풀기(RFC 1951)·zlib 머리(RFC 1950), 그리고 간단한 줄이기(LZ77 + 고정 허프만).
#include <algorithm>
#include <array>
#include <cstring>

#include "prism/image/image.hpp"

namespace prism::image {
namespace {

struct BitReader {
  std::span<const uint8_t> in;
  size_t pos = 0;
  uint64_t bits = 0;
  int count = 0;
  bool over = false;
  const InflateSource* more = nullptr;  // 조각으로 읽을 때: 다 쓰면 다음 조각을 받는다 (빈 조각이면 끝)

  void fill() {
    while (count <= 56) {
      uint64_t b = 0;
      if (more && pos >= in.size()) {
        in = (*more)();
        pos = 0;
        if (in.empty()) more = nullptr;
      }
      if (pos < in.size()) b = in[pos];
      else over = pos > in.size() + 8;
      ++pos;
      bits |= b << count;
      count += 8;
    }
  }
  uint32_t get(int n) {
    if (n == 0) return 0;
    if (count < n) fill();
    const uint32_t v = uint32_t(bits & ((1ull << n) - 1));
    bits >>= n;
    count -= n;
    return v;
  }
  void align() {
    const int r = count % 8;
    bits >>= r;
    count -= r;
  }
  // 읽은 바이트 수 (아직 쓰지 않은 비트는 돌려놓는다)
  size_t used() const { return pos - size_t(count / 8); }
};

// 길이 표로 만든 허프만 디코더 (빠른 표 9비트 + 느린 길)
struct Huffman {
  static constexpr int kFast = 9;
  std::array<uint16_t, 1 << kFast> fast{};  // (길이 << 12) | 기호, 0이면 느린 길
  std::array<uint16_t, 16> counts{};
  std::array<uint16_t, 320> symbols{};
  bool build(const uint8_t* lengths, int n) {
    counts.fill(0);
    for (int i = 0; i < n; ++i) ++counts[lengths[i]];
    counts[0] = 0;
    std::array<uint16_t, 16> offs{};
    int left = 1;
    for (int i = 1; i < 16; ++i) {
      left <<= 1;
      left -= counts[i];
      if (left < 0) return false;
      offs[i] = uint16_t(i == 1 ? 0 : offs[i - 1] + counts[i - 1]);
    }
    for (int i = 0; i < n; ++i)
      if (lengths[i]) symbols[offs[lengths[i]]++] = uint16_t(i);
    // 빠른 표
    fast.fill(0);
    int code = 0, k = 0;
    for (int len = 1; len <= kFast; ++len) {
      for (int c = 0; c < counts[len]; ++c, ++code, ++k) {
        // code를 뒤집어 표에 넣는다
        int rev = 0;
        for (int b = 0; b < len; ++b) rev |= ((code >> b) & 1) << (len - 1 - b);
        for (int f = rev; f < (1 << kFast); f += 1 << len) fast[size_t(f)] = uint16_t((len << 12) | symbols[size_t(k)]);
      }
      code <<= 1;
    }
    return true;
  }
  int decode(BitReader& br) const {
    if (br.count < 16) br.fill();
    const uint16_t f = fast[br.bits & ((1u << kFast) - 1)];
    if (f) {
      const int len = f >> 12;
      br.bits >>= len;
      br.count -= len;
      return f & 0xfff;
    }
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; ++len) {
      code |= int(br.get(1));
      const int c = counts[size_t(len)];
      if (code - c < first) return symbols[size_t(index + (code - first))];
      index += c;
      first += c;
      first <<= 1;
      code <<= 1;
    }
    return -1;
  }
};

constexpr uint16_t kLenBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr uint8_t kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr uint16_t kDistBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr uint8_t kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

uint32_t adler32(std::span<const uint8_t> d) {
  uint32_t a = 1, b = 0;
  size_t i = 0;
  while (i < d.size()) {
    const size_t end = std::min(d.size(), i + 5552);
    for (; i < end; ++i) {
      a += d[i];
      b += a;
    }
    a %= 65521;
    b %= 65521;
  }
  return (b << 16) | a;
}

}  // namespace

namespace {
// sink이 있으면 앞쪽을 흘려보내고 되짚을 32KB만 남긴다. 다 푼 크기가 max_out을 넘으면 멈춘다
bool inflate_core(BitReader& br, std::vector<uint8_t>* out, const InflateSink* sink, uint64_t max_out, std::string* error) {
  constexpr size_t kKeep = 32768, kFlush = size_t(1) << 20;
  uint64_t sent = 0;
  const char* stop = nullptr;
  auto room = [&] {
    if (sent + out->size() > max_out) {
      stop = "풀린 크기가 정한 것보다 큼";
      return false;
    }
    if (sink && out->size() >= kFlush) {
      const size_t n = out->size() - kKeep;
      if (!(*sink)({out->data(), n})) {
        stop = "받는 쪽이 멈춤";
        return false;
      }
      sent += n;
      out->erase(out->begin(), out->begin() + std::ptrdiff_t(n));
    }
    return true;
  };
  auto fail = [&](const char* why) {
    if (error) *error = std::string("deflate: ") + why;
    return false;
  };
  Huffman lit, dist;
  for (;;) {
    const uint32_t final = br.get(1);
    const uint32_t type = br.get(2);
    if (type == 0) {
      br.align();
      const uint32_t len = br.get(16), nlen = br.get(16);
      if ((len ^ 0xffff) != nlen) return fail("저장 블록 길이가 맞지 않음");
      for (uint32_t i = 0; i < len; ++i) out->push_back(uint8_t(br.get(8)));
      if (!room()) return fail(stop);
    } else if (type == 1 || type == 2) {
      if (type == 1) {
        uint8_t l[288];
        for (int i = 0; i < 144; ++i) l[i] = 8;
        for (int i = 144; i < 256; ++i) l[i] = 9;
        for (int i = 256; i < 280; ++i) l[i] = 7;
        for (int i = 280; i < 288; ++i) l[i] = 8;
        uint8_t d[30];
        std::fill(std::begin(d), std::end(d), uint8_t(5));
        lit.build(l, 288);
        dist.build(d, 30);
      } else {
        const int hlit = int(br.get(5)) + 257, hdist = int(br.get(5)) + 1, hclen = int(br.get(4)) + 4;
        static constexpr uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        uint8_t cl[19] = {};
        for (int i = 0; i < hclen; ++i) cl[kOrder[i]] = uint8_t(br.get(3));
        Huffman clh;
        if (!clh.build(cl, 19)) return fail("길이 부호표가 틀림");
        uint8_t lens[320] = {};
        int n = 0;
        while (n < hlit + hdist) {
          const int sym = clh.decode(br);
          if (sym < 0) return fail("길이 부호를 읽지 못함");
          if (sym < 16) lens[n++] = uint8_t(sym);
          else {
            int rep = 0;
            uint8_t v = 0;
            if (sym == 16) {
              if (n == 0) return fail("앞 길이가 없음");
              v = lens[n - 1];
              rep = 3 + int(br.get(2));
            } else if (sym == 17) rep = 3 + int(br.get(3));
            else rep = 11 + int(br.get(7));
            if (n + rep > hlit + hdist) return fail("길이가 넘침");
            while (rep--) lens[n++] = v;
          }
        }
        if (!lit.build(lens, hlit) || !dist.build(lens + hlit, hdist)) return fail("허프만 표가 틀림");
      }
      for (;;) {
        const int sym = lit.decode(br);
        if (sym < 0 || br.over) return fail("글자 부호가 틀림");
        if (!room()) return fail(stop);
        if (sym < 256) out->push_back(uint8_t(sym));
        else if (sym == 256) break;
        else {
          const int li = sym - 257;
          if (li >= 29) return fail("길이 부호가 틀림");
          const size_t len = kLenBase[li] + br.get(kLenExtra[li]);
          const int ds = dist.decode(br);
          if (ds < 0 || ds >= 30) return fail("거리 부호가 틀림");
          const size_t d = kDistBase[ds] + br.get(kDistExtra[ds]);
          if (d > out->size()) return fail("거리가 앞을 넘음");
          const size_t from = out->size() - d;
          for (size_t i = 0; i < len; ++i) out->push_back((*out)[from + i]);
        }
      }
    } else {
      return fail("모르는 블록 꼴");
    }
    if (br.over) return fail("데이터가 모자람");
    if (final) break;
  }
  if (!room()) return fail(stop);
  if (sink && !out->empty() && !(*sink)({out->data(), out->size()})) return fail("받는 쪽이 멈춤");
  return true;
}
}  // namespace

bool inflate_raw(std::span<const uint8_t> in, std::vector<uint8_t>* out, std::string* error, size_t* used) {
  BitReader br{in};
  if (!inflate_core(br, out, nullptr, UINT64_MAX, error)) return false;
  if (used) *used = std::min(br.used(), in.size());
  return true;
}

bool inflate_stream(const InflateSource& source, const InflateSink& sink, uint64_t max_out, std::string* error) {
  BitReader br;
  br.more = &source;
  std::vector<uint8_t> window;
  return inflate_core(br, &window, &sink, max_out, error);
}

bool inflate_zlib(std::span<const uint8_t> in, std::vector<uint8_t>* out, std::string* error) {
  if (in.size() < 2 || (in[0] & 0x0f) != 8 || ((in[0] << 8) | in[1]) % 31 != 0 || (in[1] & 0x20)) {
    if (error) *error = "zlib 머리가 틀림";
    return false;
  }
  return inflate_raw(in.subspan(2), out, error);
}

// ---------------------------------------------------------------- 줄이기

namespace {
struct BitWriter {
  std::vector<uint8_t>& out;
  uint64_t bits = 0;
  int count = 0;
  void put(uint32_t v, int n) {
    bits |= uint64_t(v) << count;
    count += n;
    while (count >= 8) {
      out.push_back(uint8_t(bits));
      bits >>= 8;
      count -= 8;
    }
  }
  // 허프만 부호는 높은 비트부터
  void code(uint32_t c, int n) {
    uint32_t r = 0;
    for (int i = 0; i < n; ++i) r |= ((c >> i) & 1) << (n - 1 - i);
    put(r, n);
  }
  void flush() {
    if (count) out.push_back(uint8_t(bits));
    bits = 0;
    count = 0;
  }
};

void fixed_lit(BitWriter& bw, int sym) {
  if (sym < 144) bw.code(uint32_t(0x30 + sym), 8);
  else if (sym < 256) bw.code(uint32_t(0x190 + sym - 144), 9);
  else if (sym < 280) bw.code(uint32_t(sym - 256), 7);
  else bw.code(uint32_t(0xc0 + sym - 280), 8);
}
}  // namespace

namespace {
void stored_blocks(BitWriter& bw, std::span<const uint8_t> in, bool last) {
  size_t i = 0;
  do {
    const size_t n = std::min<size_t>(65535, in.size() - i);
    bw.put(last && i + n >= in.size() ? 1 : 0, 1);
    bw.put(0, 2);
    bw.flush();
    for (const uint32_t v : {uint32_t(n), uint32_t(~n)}) {
      bw.out.push_back(uint8_t(v));
      bw.out.push_back(uint8_t(v >> 8));
    }
    bw.out.insert(bw.out.end(), in.begin() + std::ptrdiff_t(i), in.begin() + std::ptrdiff_t(i + n));
    i += n;
  } while (i < in.size());
}

// 블록 하나 (앞 블록을 되짚지 않는다). 줄지 않으면 그대로 담는다
void deflate_block(BitWriter& bw, std::span<const uint8_t> in, int level, bool last) {
  if (level <= 0) return stored_blocks(bw, in, last);
  const size_t start = bw.out.size();
  const uint64_t bits = bw.bits;
  const int count = bw.count;
  bw.put(last ? 1 : 0, 1);
  bw.put(1, 2);
  constexpr size_t kWindow = 32768, kHash = 1 << 15;
  std::vector<int32_t> head(kHash, -1), prev(in.size(), -1);
  const int chain = std::clamp(level * 8, 4, 128);
  auto hash = [&](size_t i) { return ((uint32_t(in[i]) << 10) ^ (uint32_t(in[i + 1]) << 5) ^ in[i + 2]) & uint32_t(kHash - 1); };
  size_t i = 0;
  while (i < in.size()) {
    size_t best = 0, best_d = 0;
    if (i + 3 <= in.size()) {
      const uint32_t h = hash(i);
      int32_t c = head[h];
      const size_t lim = std::min<size_t>(258, in.size() - i);
      for (int k = 0; k < chain && c >= 0 && i - size_t(c) <= kWindow; ++k, c = prev[size_t(c)]) {
        if (best && in[size_t(c) + best] != in[i + best]) continue;  // 더 길 수 없는 자리는 건너뛴다
        size_t l = 0;
        while (l < lim && in[size_t(c) + l] == in[i + l]) ++l;
        if (l > best) {
          best = l;
          best_d = i - size_t(c);
          if (l == lim) break;
        }
      }
    }
    size_t step = 1;
    if (best >= 3) {
      int li = 0;
      while (li < 28 && kLenBase[li + 1] <= best) ++li;
      fixed_lit(bw, 257 + li);
      bw.put(uint32_t(best - kLenBase[li]), kLenExtra[li]);
      int di = 0;
      while (di < 29 && kDistBase[di + 1] <= best_d) ++di;
      bw.code(uint32_t(di), 5);
      bw.put(uint32_t(best_d - kDistBase[di]), kDistExtra[di]);
      step = best;
    } else {
      fixed_lit(bw, in[i]);
    }
    for (size_t k = 0; k < step; ++k, ++i)
      if (i + 3 <= in.size()) {
        const uint32_t h = hash(i);
        prev[i] = head[h];
        head[h] = int32_t(i);
      }
  }
  fixed_lit(bw, 256);
  if (bw.out.size() - start > in.size() + in.size() / 65535 * 5 + 5) {
    bw.out.resize(start);
    bw.bits = bits;
    bw.count = count;
    stored_blocks(bw, in, last);
  }
}
}  // namespace

std::vector<uint8_t> deflate_zlib(std::span<const uint8_t> in, int level) {
  std::vector<uint8_t> out{0x78, 0x9c};
  BitWriter bw{out};
  deflate_block(bw, in, level, true);
  bw.flush();
  const uint32_t a = adler32(in);
  for (int s = 24; s >= 0; s -= 8) out.push_back(uint8_t(a >> s));
  return out;
}

void DeflateWriter::write(std::span<const uint8_t> chunk, bool last, std::vector<uint8_t>* out) {
  BitWriter bw{*out, bits_, count_};
  deflate_block(bw, chunk, level_, last);
  if (last) bw.flush();
  bits_ = bw.bits;
  count_ = bw.count;
}

}  // namespace prism::image
