#pragma once
// 바이트·해시 도우미 (city/gen/bytes.ts 이식): 정규 JSON 해시, base64, 바이트 RLE, 반올림.
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "prism/city/json.hpp"

namespace prism::city {
/** FNV-1a 32bit 두 번(서로 다른 시작값) → 16자리 hex. 문자열은 UTF-16 코드 단위 기준 */
std::string fnv_hex(std::string_view s);
/** 원본 해시: 정규 JSON 의 FNV */
inline std::string source_hash(const Json& v) { return fnv_hex(v.canonical()); }
std::string bytes_to_b64(const std::vector<std::uint8_t>& b);
std::vector<std::uint8_t> b64_to_bytes(std::string_view s);
std::string encode_bytes_rle(const std::vector<std::uint8_t>& a);
std::vector<std::uint8_t> decode_bytes_rle(std::string_view b64, std::size_t n);
/** 숫자를 소수 d 자리로 반올림(-0 → 0) */
double rnd(double v, int d = 2);
}  // namespace prism::city
