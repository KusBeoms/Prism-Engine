#include "prism/city/bytes.hpp"

#include <cmath>
#include <stdexcept>

#include "prism/city/js.hpp"

namespace prism::city {
std::string fnv_hex(std::string_view s) {
  std::uint32_t h1 = 0x811c9dc5u, h2 = 0x9747b28cu;
  for_utf16(s, [&](std::uint32_t c) {
    h1 = static_cast<std::uint32_t>(js::imul(h1 ^ c, 0x01000193));
    h2 = static_cast<std::uint32_t>(js::imul(h2 ^ c, 0x01000193)) ^ (h2 >> 13);
  });
  static const char* hex = "0123456789abcdef";
  std::string o(16, '0');
  for (int k = 0; k < 8; ++k) {
    o[static_cast<std::size_t>(7 - k)] = hex[(h1 >> (4 * k)) & 15];
    o[static_cast<std::size_t>(15 - k)] = hex[(h2 >> (4 * k)) & 15];
  }
  return o;
}

std::string bytes_to_b64(const std::vector<std::uint8_t>& b) {
  static const char* T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string o;
  o.reserve((b.size() + 2) / 3 * 4);
  std::size_t i = 0;
  for (; i + 2 < b.size(); i += 3) {
    const std::uint32_t v = (static_cast<std::uint32_t>(b[i]) << 16) | (static_cast<std::uint32_t>(b[i + 1]) << 8) | b[i + 2];
    o.push_back(T[v >> 18]); o.push_back(T[(v >> 12) & 63]); o.push_back(T[(v >> 6) & 63]); o.push_back(T[v & 63]);
  }
  if (i + 1 == b.size()) {
    const std::uint32_t v = static_cast<std::uint32_t>(b[i]) << 16;
    o.push_back(T[v >> 18]); o.push_back(T[(v >> 12) & 63]); o += "==";
  } else if (i + 2 == b.size()) {
    const std::uint32_t v = (static_cast<std::uint32_t>(b[i]) << 16) | (static_cast<std::uint32_t>(b[i + 1]) << 8);
    o.push_back(T[v >> 18]); o.push_back(T[(v >> 12) & 63]); o.push_back(T[(v >> 6) & 63]); o.push_back('=');
  }
  return o;
}
std::vector<std::uint8_t> b64_to_bytes(std::string_view s) {
  auto val = [](char c) -> int {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
  };
  std::vector<std::uint8_t> o;
  std::uint32_t acc = 0;
  int bits = 0;
  for (const char c : s) {
    if (c == '=' || c == ' ' || c == '\n' || c == '\r' || c == '\t') continue;
    const int v = val(c);
    if (v < 0) throw std::runtime_error("citygen: base64 글자가 아니다");
    acc = (acc << 6) | static_cast<std::uint32_t>(v);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      o.push_back(static_cast<std::uint8_t>((acc >> bits) & 255));
    }
  }
  return o;
}

std::string encode_bytes_rle(const std::vector<std::uint8_t>& a) {
  std::vector<std::uint8_t> out;
  std::size_t i = 0;
  while (i < a.size()) {
    const std::uint8_t v = a[i];
    std::size_t j = i + 1;
    while (j < a.size() && a[j] == v) ++j;
    out.push_back(v);
    std::size_t run = j - i;
    while (run >= 0x80) { out.push_back(static_cast<std::uint8_t>((run & 0x7f) | 0x80)); run /= 128; }
    out.push_back(static_cast<std::uint8_t>(run));
    i = j;
  }
  return bytes_to_b64(out);
}
std::vector<std::uint8_t> decode_bytes_rle(std::string_view b64, std::size_t n) {
  const auto b = b64_to_bytes(b64);
  std::vector<std::uint8_t> out(n, 0);
  std::size_t p = 0, i = 0;
  while (p < b.size()) {
    const std::uint8_t v = b[p++];
    std::size_t run = 0, m = 1;
    for (;;) {
      if (p >= b.size()) throw std::runtime_error("citygen: RLE 가 잘렸다");
      const std::uint8_t c = b[p++];
      run += (c & 0x7fu) * m;
      if (c < 0x80) break;
      m *= 128;
    }
    if (i + run > n) throw std::runtime_error("citygen: RLE 길이가 예상보다 길다");
    for (std::size_t k = 0; k < run; ++k) out[i + k] = v;
    i += run;
  }
  if (i != n) throw std::runtime_error("citygen: RLE 길이가 예상과 다르다");
  return out;
}

double rnd(double v, int d) {
  double m = 1;
  for (int k = 0; k < d; ++k) m *= 10;
  const double r = js::round(v * m) / m;
  return r == 0 ? 0.0 : r;
}
}  // namespace prism::city
