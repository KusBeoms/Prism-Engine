// OpenEXR(줄 단위, 압축 없음·RLE·ZIPS·ZIP, half·float·uint 채널)와 KTX2(무압축·BC 블록, 초압축 없음) 읽기.
// EXR의 PIZ·PXR24·B44·DWA 압축과 타일 EXR, KTX2의 zstd·Basis 초압축은 못 읽는다(오류로 알린다).
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

#include "prism/gpu/half.hpp"
#include "prism/image/image.hpp"

namespace prism::image {
namespace {
uint32_t le32(const uint8_t* p) { return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24); }
uint64_t le64(const uint8_t* p) { return uint64_t(le32(p)) | (uint64_t(le32(p + 4)) << 32); }

float half_to_float(uint16_t h) { return gpu::from_half(h); }

}  // namespace

bool decode_exr(std::span<const uint8_t> d, Image* out, std::string* error) {
  auto fail = [&](const std::string& why) {
    if (error) *error = "EXR: " + why;
    return false;
  };
  if (d.size() < 8 || le32(d.data()) != 20000630u) return fail("EXR 머리가 아님");
  const uint32_t ver = le32(&d[4]);
  if (ver & 0x200) return fail("타일 EXR은 못 읽는다");
  if (ver & 0x1000) return fail("여러 부분 EXR은 못 읽는다");
  struct Ch {
    std::string name;
    int type = 1;  // 0 uint, 1 half, 2 float
    int xs = 1, ys = 1;
  };
  std::vector<Ch> chans;
  int compression = 0;
  int32_t box[4] = {0, 0, -1, -1};
  size_t p = 8;
  auto cstr = [&](std::string* s) {
    s->clear();
    while (p < d.size() && d[p]) *s += char(d[p++]);
    ++p;
    return p <= d.size();
  };
  for (;;) {
    std::string name, type;
    if (!cstr(&name)) return fail("머리가 끝나지 않음");
    if (name.empty()) break;
    if (!cstr(&type) || p + 4 > d.size()) return fail("머리가 틀림");
    const uint32_t size = le32(&d[p]);
    p += 4;
    if (size > d.size() - p) return fail("속성 크기가 틀림");
    const uint8_t* v = &d[p];
    if (name == "channels" && type == "chlist") {
      size_t q = 0;
      while (q < size && v[q]) {
        Ch c;
        while (q < size && v[q]) c.name += char(v[q++]);
        ++q;
        if (q + 16 > size) return fail("채널 목록이 틀림");
        c.type = int(le32(v + q));
        c.xs = int(le32(v + q + 8));
        c.ys = int(le32(v + q + 12));
        q += 16;
        chans.push_back(c);
      }
    } else if (name == "compression" && size >= 1) {
      compression = v[0];
    } else if (name == "dataWindow" && size >= 16) {
      for (int i = 0; i < 4; ++i) box[i] = int32_t(le32(v + 4 * i));
    }
    p += size;
  }
  if (chans.empty()) return fail("채널이 없음");
  for (const Ch& c : chans)
    if (c.xs != 1 || c.ys != 1) return fail("성분 솎아내기(subsampling)는 못 읽는다");
  const int w = box[2] - box[0] + 1, h = box[3] - box[1] + 1;
  if (w <= 0 || h <= 0 || w > 32768 || h > 32768) return fail("크기가 틀림");
  int lines = 1;
  if (compression == 3) lines = 16;
  else if (compression > 3) {
    static const char* kNames[] = {"", "", "", "", "PIZ", "PXR24", "B44", "B44A", "DWAA", "DWAB"};
    return fail(std::string(compression < 10 ? kNames[compression] : "?") + " 압축은 못 읽는다");
  }
  // 채널 → RGBA 칸 (이름 끝 글자로, 층 이름 무시). Y만 있으면 회색.
  auto slot = [](const std::string& n) {
    const size_t dot = n.rfind('.');
    const std::string b = dot == std::string::npos ? n : n.substr(dot + 1);
    if (b == "R" || b == "r") return 0;
    if (b == "G" || b == "g") return 1;
    if (b == "B" || b == "b") return 2;
    if (b == "A" || b == "a") return 3;
    if (b == "Y" || b == "y") return 4;
    return -1;
  };
  size_t pixel_bytes = 0;
  for (const Ch& c : chans) pixel_bytes += c.type == 1 ? 2 : 4;
  const size_t row_bytes = pixel_bytes * size_t(w);
  const size_t nchunks = size_t((h + lines - 1) / lines);
  if (p + nchunks * 8 > d.size()) return fail("조각 표가 모자람");
  out->width = uint32_t(w);
  out->height = uint32_t(h);
  out->rgbaf.assign(size_t(w) * size_t(h) * 4, 0.0f);
  for (size_t i = 3; i < out->rgbaf.size(); i += 4) out->rgbaf[i] = 1.0f;
  out->rgba8.clear();
  out->block = Block::None;
  out->srgb = false;
  out->format = "exr";
  std::vector<uint8_t> buf, tmp;
  for (size_t ci = 0; ci < nchunks; ++ci) {
    const uint64_t off64 = le64(&d[p + ci * 8]);
    if (off64 + 8 > d.size()) return fail("조각 자리가 틀림");
    const size_t off = size_t(off64);  // 위에서 파일 크기 안인지 봤다 (wasm32에서도 맞다)
    const int y0 = int32_t(le32(&d[off])) - box[1];
    const uint32_t size = le32(&d[off + 4]);
    if (size > d.size() - off - 8) return fail("조각 크기가 틀림");
    const std::span<const uint8_t> src(&d[off + 8], size);
    const int nl = std::min(lines, h - y0);
    if (y0 < 0 || nl <= 0) continue;
    const size_t want = row_bytes * size_t(nl);
    if (compression == 0 || size == want) {
      buf.assign(src.begin(), src.end());
    } else {
      tmp.clear();
      if (compression == 1) {
        for (size_t i = 0; i < src.size();) {
          const int8_t c = int8_t(src[i++]);
          if (c < 0) {
            for (int k = 0; k < -c && i < src.size(); ++k) tmp.push_back(src[i++]);
          } else if (i < src.size()) {
            tmp.insert(tmp.end(), size_t(c) + 1, src[i++]);
          }
        }
      } else {
        std::string zerr;
        if (!inflate_zlib(src, &tmp, &zerr)) return fail(zerr);
      }
      if (tmp.size() < want) return fail("풀린 조각이 모자람");
      for (size_t i = 1; i < tmp.size(); ++i) tmp[i] = uint8_t(tmp[i - 1] + tmp[i] - 128);
      buf.resize(tmp.size());
      const size_t half = (tmp.size() + 1) / 2;
      for (size_t i = 0; i < tmp.size(); ++i) buf[i] = (i & 1) ? tmp[half + i / 2] : tmp[i / 2];
    }
    if (buf.size() < want) return fail("조각 데이터가 모자람");
    for (int l = 0; l < nl; ++l) {
      const uint8_t* row = &buf[size_t(l) * row_bytes];
      size_t at = 0;
      float* line = &out->rgbaf[size_t(y0 + l) * size_t(w) * 4];
      for (const Ch& c : chans) {
        const int s = slot(c.name);
        const size_t bytes = c.type == 1 ? 2 : 4;
        for (int x = 0; x < w; ++x) {
          const uint8_t* v = row + at + size_t(x) * bytes;
          float f;
          if (c.type == 1) f = half_to_float(uint16_t(v[0] | (v[1] << 8)));
          else if (c.type == 2) {
            const uint32_t b = le32(v);
            std::memcpy(&f, &b, 4);
          } else f = float(le32(v));
          if (s == 4) line[x * 4] = line[x * 4 + 1] = line[x * 4 + 2] = f;
          else if (s >= 0) line[x * 4 + s] = f;
        }
        at += bytes * size_t(w);
      }
    }
  }
  return true;
}

bool decode_ktx2(std::span<const uint8_t> d, Image* out, std::string* error) {
  auto fail = [&](const std::string& why) {
    if (error) *error = "KTX2: " + why;
    return false;
  };
  static constexpr uint8_t kId[12] = {0xAB, 'K', 'T', 'X', ' ', '2', '0', 0xBB, '\r', '\n', 0x1A, '\n'};
  if (d.size() < 80 + 24 || std::memcmp(d.data(), kId, 12) != 0) return fail("KTX2 머리가 아님");
  const uint32_t vk = le32(&d[12]);
  const uint32_t w = le32(&d[20]), h = le32(&d[24]);
  const uint32_t depth = le32(&d[28]), faces = le32(&d[36]);
  const uint32_t super = le32(&d[44]);
  if (super != 0) return fail(super == 1 ? "Basis 초압축은 못 읽는다" : super == 2 ? "zstd 초압축은 못 읽는다" : "모르는 초압축");
  if (depth > 1 || faces > 1) return fail("3D·큐브 KTX2는 못 읽는다");
  if (w == 0 || h == 0 || w > 32768 || h > 32768) return fail("크기가 틀림");
  const uint64_t off64 = le64(&d[80]), len64 = le64(&d[88]);
  if (off64 > d.size() || len64 > d.size() - off64) return fail("단계 0 자리가 틀림");
  const size_t off = size_t(off64), len = size_t(len64);
  const uint8_t* src = &d[off];
  out->width = w;
  out->height = h;
  out->rgba8.clear();
  out->rgbaf.clear();
  out->blocks.clear();
  out->block = Block::None;
  out->srgb = false;
  out->format = "ktx2";
  const size_t n = size_t(w) * h;
  auto need = [&](size_t bytes) { return len >= bytes; };
  switch (vk) {
    case 37: case 43: case 44: case 50:  // RGBA8 / BGRA8 (UNORM, SRGB)
      if (!need(n * 4)) return fail("데이터가 모자람");
      out->rgba8.assign(src, src + n * 4);
      if (vk == 44 || vk == 50)
        for (size_t i = 0; i < n; ++i) std::swap(out->rgba8[i * 4], out->rgba8[i * 4 + 2]);
      out->srgb = vk == 43 || vk == 50;
      return true;
    case 23: case 29:  // RGB8
      if (!need(n * 3)) return fail("데이터가 모자람");
      out->rgba8.resize(n * 4);
      for (size_t i = 0; i < n; ++i) {
        std::memcpy(&out->rgba8[i * 4], src + i * 3, 3);
        out->rgba8[i * 4 + 3] = 255;
      }
      out->srgb = vk == 29;
      return true;
    case 9: case 16:  // R8, RG8
    {
      const size_t c = vk == 9 ? 1 : 2;
      if (!need(n * c)) return fail("데이터가 모자람");
      out->rgba8.assign(n * 4, 0);
      for (size_t i = 0; i < n; ++i) {
        out->rgba8[i * 4] = src[i * c];
        out->rgba8[i * 4 + 1] = c == 2 ? src[i * c + 1] : src[i * c];
        out->rgba8[i * 4 + 2] = c == 1 ? src[i * c] : 0;
        out->rgba8[i * 4 + 3] = 255;
      }
      return true;
    }
    case 97:  // RGBA16F
      if (!need(n * 8)) return fail("데이터가 모자람");
      out->rgbaf.resize(n * 4);
      for (size_t i = 0; i < n * 4; ++i) out->rgbaf[i] = half_to_float(uint16_t(src[i * 2] | (src[i * 2 + 1] << 8)));
      return true;
    case 109:  // RGBA32F
      if (!need(n * 16)) return fail("데이터가 모자람");
      out->rgbaf.resize(n * 4);
      std::memcpy(out->rgbaf.data(), src, n * 16);
      return true;
    default: break;
  }
  Block b = Block::None;
  if (vk >= 131 && vk <= 134) b = Block::BC1;
  else if (vk == 137 || vk == 138) b = Block::BC3;
  else if (vk == 139) b = Block::BC4;
  else if (vk == 141) b = Block::BC5;
  else if (vk == 145 || vk == 146) b = Block::BC7;
  if (b == Block::None) return fail("못 읽는 VkFormat " + std::to_string(vk) + " (ETC2·ASTC 포함)");
  const size_t bytes = size_t((w + 3) / 4) * size_t((h + 3) / 4) * block_bytes(b);
  if (!need(bytes)) return fail("블록 데이터가 모자람");
  out->block = b;
  out->blocks.assign(src, src + bytes);
  out->srgb = vk == 132 || vk == 134 || vk == 138 || vk == 146;
  return true;
}

}  // namespace prism::image
