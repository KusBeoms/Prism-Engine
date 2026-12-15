// TGA(무압축·RLE, 팔레트·회색·트루컬러 8/15/16/24/32비트)와 Radiance HDR(RGBE, 새·옛 RLE) 읽기.
#include <algorithm>
#include <cmath>
#include <array>
#include <cstdio>
#include <cstring>
#include <string>

#include "prism/image/image.hpp"

namespace prism::image {

bool decode_tga(std::span<const uint8_t> d, Image* out, std::string* error) {
  auto fail = [&](const std::string& why) {
    if (error) *error = "TGA: " + why;
    return false;
  };
  if (d.size() < 18) return fail("너무 짧음");
  const int idlen = d[0], cmtype = d[1], type = d[2];
  const int cmfirst = d[3] | (d[4] << 8), cmlen = d[5] | (d[6] << 8), cmbits = d[7];
  const int w = d[12] | (d[13] << 8), h = d[14] | (d[15] << 8), bits = d[16], desc = d[17];
  const bool rle = type >= 9;
  const int base = rle ? type - 8 : type;
  if (base != 1 && base != 2 && base != 3) return fail("모르는 꼴 " + std::to_string(type));
  if (w <= 0 || h <= 0) return fail("크기가 틀림");
  size_t p = 18 + size_t(idlen);
  std::vector<std::array<uint8_t, 4>> pal;
  auto px = [&](const uint8_t* s, int b, std::array<uint8_t, 4>& o) {
    if (b == 8) o = {s[0], s[0], s[0], 255};
    else if (b == 15 || b == 16) {
      const int v = s[0] | (s[1] << 8);
      o = {uint8_t(((v >> 10) & 31) * 255 / 31), uint8_t(((v >> 5) & 31) * 255 / 31), uint8_t((v & 31) * 255 / 31),
           uint8_t(b == 16 && !(v & 0x8000) && (desc & 15) ? 0 : 255)};
    } else if (b == 24) o = {s[2], s[1], s[0], 255};
    else o = {s[2], s[1], s[0], s[3]};
  };
  if (cmtype == 1) {
    const int eb = (cmbits + 7) / 8;
    pal.resize(size_t(cmfirst + cmlen));
    for (int i = 0; i < cmlen; ++i) {
      if (p + size_t(eb) > d.size()) return fail("팔레트가 모자람");
      px(&d[p], cmbits, pal[size_t(cmfirst + i)]);
      p += size_t(eb);
    }
  }
  const int bpp = (bits + 7) / 8;
  if (bpp < 1 || bpp > 4) return fail("모르는 비트 수");
  auto read = [&](std::array<uint8_t, 4>& o) -> bool {
    if (p + size_t(bpp) > d.size()) return false;
    if (base == 1) {
      const size_t idx = bpp == 1 ? d[p] : size_t(d[p] | (d[p + 1] << 8));
      o = idx < pal.size() ? pal[idx] : std::array<uint8_t, 4>{0, 0, 0, 255};
    } else if (base == 3) {
      o = {d[p], d[p], d[p], uint8_t(bpp == 2 ? d[p + 1] : 255)};
    } else {
      px(&d[p], bits, o);
    }
    p += size_t(bpp);
    return true;
  };
  const size_t n = size_t(w) * size_t(h);
  std::vector<std::array<uint8_t, 4>> pix(n);
  for (size_t i = 0; i < n;) {
    if (rle) {
      if (p >= d.size()) return fail("데이터가 모자람");
      const int c = d[p++];
      const size_t cnt = size_t(c & 127) + 1;
      if (c & 128) {
        std::array<uint8_t, 4> v{};
        if (!read(v)) return fail("데이터가 모자람");
        for (size_t k = 0; k < cnt && i < n; ++k) pix[i++] = v;
      } else {
        for (size_t k = 0; k < cnt && i < n; ++k)
          if (!read(pix[i++])) return fail("데이터가 모자람");
      }
    } else if (!read(pix[i++])) {
      return fail("데이터가 모자람");
    }
  }
  const bool top = desc & 0x20, right = desc & 0x10;
  out->width = uint32_t(w);
  out->height = uint32_t(h);
  out->rgba8.resize(n * 4);
  out->rgbaf.clear();
  out->block = Block::None;
  out->srgb = true;
  out->format = "tga";
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const int sy = top ? y : h - 1 - y, sx = right ? w - 1 - x : x;
      std::memcpy(&out->rgba8[(size_t(y) * size_t(w) + size_t(x)) * 4], pix[size_t(sy) * size_t(w) + size_t(sx)].data(), 4);
    }
  return true;
}

bool decode_hdr(std::span<const uint8_t> d, Image* out, std::string* error) {
  auto fail = [&](const std::string& why) {
    if (error) *error = "HDR: " + why;
    return false;
  };
  std::string text(reinterpret_cast<const char*>(d.data()), std::min<size_t>(d.size(), 4096));
  if (!text.starts_with("#?RADIANCE") && !text.starts_with("#?RGBE")) return fail("Radiance 머리가 아님");
  size_t p = 0;
  auto line = [&]() {
    std::string l;
    while (p < d.size() && d[p] != '\n') l += char(d[p++]);
    ++p;
    return l;
  };
  bool rgbe = false;
  for (;;) {
    if (p >= d.size()) return fail("머리가 끝나지 않음");
    const std::string l = line();
    if (l.empty()) break;
    if (l.find("FORMAT=32-bit_rle_rgbe") != std::string::npos) rgbe = true;
    if (l.find("FORMAT=32-bit_rle_xyze") != std::string::npos) return fail("XYZE는 못 읽는다");
  }
  (void)rgbe;
  const std::string res = line();
  int w = 0, h = 0;
  char a[3] = {}, b[3] = {};
  if (std::sscanf(res.c_str(), "%2s %d %2s %d", a, &h, b, &w) != 4 || std::string(a) != "-Y" || std::string(b) != "+X")
    return fail("-Y h +X w 꼴만 읽는다");
  if (w <= 0 || h <= 0 || w > 32768 || h > 32768) return fail("크기가 틀림");
  std::vector<uint8_t> row(size_t(w) * 4);
  out->width = uint32_t(w);
  out->height = uint32_t(h);
  out->rgbaf.assign(size_t(w) * size_t(h) * 4, 1.0f);
  out->rgba8.clear();
  out->block = Block::None;
  out->srgb = false;
  out->format = "hdr";
  for (int y = 0; y < h; ++y) {
    if (p + 4 > d.size()) return fail("데이터가 모자람");
    if (w >= 8 && w < 32768 && d[p] == 2 && d[p + 1] == 2 && !(d[p + 2] & 0x80)) {
      // 새 RLE: 성분마다 따로
      if (((d[p + 2] << 8) | d[p + 3]) != w) return fail("줄 길이가 틀림");
      p += 4;
      for (int c = 0; c < 4; ++c)
        for (int x = 0; x < w;) {
          if (p >= d.size()) return fail("데이터가 모자람");
          int cnt = d[p++];
          if (cnt > 128) {
            cnt -= 128;
            if (p >= d.size() || x + cnt > w) return fail("RLE가 넘침");
            const uint8_t v = d[p++];
            while (cnt--) row[size_t(x++) * 4 + size_t(c)] = v;
          } else {
            if (cnt == 0 || x + cnt > w || p + size_t(cnt) > d.size()) return fail("RLE가 틀림");
            while (cnt--) row[size_t(x++) * 4 + size_t(c)] = d[p++];
          }
        }
    } else {
      // 무압축 또는 옛 RLE (1,1,1,n이면 앞 화소를 되풀이)
      int shift = 0;
      for (int x = 0; x < w;) {
        if (p + 4 > d.size()) return fail("데이터가 모자람");
        if (d[p] == 1 && d[p + 1] == 1 && d[p + 2] == 1 && x > 0) {
          int cnt = d[p + 3] << shift;
          p += 4;
          while (cnt-- > 0 && x < w) {
            std::memcpy(&row[size_t(x) * 4], &row[size_t(x - 1) * 4], 4);
            ++x;
          }
          shift += 8;
          continue;
        }
        std::memcpy(&row[size_t(x) * 4], &d[p], 4);
        p += 4;
        ++x;
        shift = 0;
      }
    }
    for (int x = 0; x < w; ++x) {
      const uint8_t* e = &row[size_t(x) * 4];
      float* o = &out->rgbaf[(size_t(y) * size_t(w) + size_t(x)) * 4];
      if (e[3] == 0) {
        o[0] = o[1] = o[2] = 0;
      } else {
        const float f = std::ldexp(1.0f, int(e[3]) - 136);
        o[0] = float(e[0]) * f;
        o[1] = float(e[1]) * f;
        o[2] = float(e[2]) * f;
      }
      o[3] = 1.0f;
    }
  }
  return true;
}

}  // namespace prism::image
