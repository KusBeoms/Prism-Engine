#pragma once
// 시드 난수 (city/gen/rng.ts 이식). 같은 (seed, 키들) → 같은 수열.
#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <variant>

#include "prism/city/js.hpp"
#include "prism/city/json.hpp"

namespace prism::city {
/** 문자열 32비트 FNV-1a (UTF-16 코드 단위) */
inline std::uint32_t hash32(std::string_view s) {
  std::uint32_t h = 0x811c9dc5u;
  for_utf16(s, [&](std::uint32_t c) { h = static_cast<std::uint32_t>(js::imul(h ^ c, 0x01000193)); });
  return h;
}
/** 키: 문자열 또는 숫자(String(k) 로 바뀐다) */
struct Key {
  std::string s;
  Key(std::string v) : s(std::move(v)) {}
  Key(const char* v) : s(v) {}
  Key(std::string_view v) : s(v) {}
  Key(double v) : s(js::num(v)) {}
  Key(int v) : s(js::num(v)) {}
  Key(long v) : s(js::num(static_cast<double>(v))) {}
  Key(std::size_t v) : s(js::num(static_cast<double>(v))) {}
};
inline std::uint32_t sub_seed(double seed, std::initializer_list<Key> keys) {
  std::uint32_t h = static_cast<std::uint32_t>(static_cast<std::int64_t>(seed)) ^ 0x9e3779b9u;
  for (const auto& k : keys) {
    h = static_cast<std::uint32_t>(js::imul(h ^ hash32(k.s), 0x85ebca6b));
    h ^= h >> 13;
    h = static_cast<std::uint32_t>(js::imul(h, 0xc2b2ae35));
    h ^= h >> 16;
  }
  return h;
}
class Rng {
 public:
  explicit Rng(std::uint32_t seed) : a_(seed) {}
  double next() {
    a_ = a_ + 0x6d2b79f5u;
    std::uint32_t t = static_cast<std::uint32_t>(js::imul(a_ ^ (a_ >> 15), 1u | a_));
    t = (t + static_cast<std::uint32_t>(js::imul(t ^ (t >> 7), 61u | t))) ^ t;
    return static_cast<double>(t ^ (t >> 14)) / 4294967296.0;
  }
  double range(double lo, double hi) { return lo + (hi - lo) * next(); }
  double integer(double lo, double hi) { return lo + std::floor(next() * (hi - lo + 1)); }
  bool chance(double p) { return next() < p; }
  template <class T>
  const T& pick(std::span<const T> a) {
    const double i = js::min(static_cast<double>(a.size()) - 1, std::floor(next() * static_cast<double>(a.size())));
    return a[static_cast<std::size_t>(i)];
  }
  template <class T>
  const T& weighted(std::span<const T> a, std::span<const double> w) {
    double sum = 0;
    for (double v : w) sum += v;
    double r = next() * sum;
    for (std::size_t i = 0; i < a.size(); ++i) {
      r -= w[i];
      if (r < 0) return a[i];
    }
    return a[a.size() - 1];
  }

 private:
  std::uint32_t a_;
};
inline Rng rng_for(double seed, std::initializer_list<Key> keys) { return Rng(sub_seed(seed, keys)); }
}  // namespace prism::city
