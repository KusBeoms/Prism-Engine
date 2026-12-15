#pragma once
// 시드 난수와 값 노이즈. kit/rng.ts와 같은 수열을 낸다(같은 시드 → 같은 도시).
// JS의 Math.imul·>>>0 규칙을 uint32 연산으로 그대로 옮겼다.
#include <cstddef>
#include <cmath>
#include <cstdint>
#include <span>

namespace prism::kit {

// JS ToInt32: 실수를 32비트 정수로 감싼다(x|0).
inline int32_t to_int32(double v) {
  if (!std::isfinite(v)) return 0;
  double t = std::trunc(v);
  double m = std::fmod(t, 4294967296.0);
  if (m < 0) m += 4294967296.0;
  return static_cast<int32_t>(static_cast<uint32_t>(m));
}

// JS Math.round: .5는 위로 올린다.
inline double js_round(double v) { return std::floor(v + 0.5); }

// 32비트 시드 PRNG. 부를 때마다 [0,1)을 돌려준다.
class Mulberry32 {
 public:
  explicit Mulberry32(uint32_t seed) : a_(seed) {}
  double operator()() {
    a_ += 0x6d2b79f5u;
    uint32_t t = (a_ ^ (a_ >> 15)) * (1u | a_);
    t = (t + ((t ^ (t >> 7)) * (61u | t))) ^ t;
    return static_cast<double>(t ^ (t >> 14)) / 4294967296.0;
  }

 private:
  uint32_t a_;
};

inline double range(Mulberry32& r, double a, double b) { return a + (b - a) * r(); }

template <class T>
const T& pick(Mulberry32& r, std::span<const T> list) {
  return list[static_cast<std::size_t>(std::floor(r() * static_cast<double>(list.size())))];
}
template <class T, std::size_t N>
const T& pick(Mulberry32& r, const T (&list)[N]) {
  return pick(r, std::span<const T>(list, N));
}

// 정수 격자점 (x,z)의 해시 난수 [0,1)
inline double hash2(int32_t x, int32_t z, int32_t seed = 0) {
  uint32_t h = (static_cast<uint32_t>(x) * 374761393u) ^ (static_cast<uint32_t>(z) * 668265263u) ^
               (static_cast<uint32_t>(seed) * 1442695041u);
  h = (h ^ (h >> 13)) * 1274126177u;
  return static_cast<double>(h ^ (h >> 16)) / 4294967296.0;
}

// 값 노이즈 [0,1): 격자점 해시를 smoothstep으로 쌍선형 보간
double noise2(double x, double z, int32_t seed = 0);
// 옥타브 합성 노이즈 [0,1): 옥타브마다 주파수 ×2, 진폭 ×0.5
double fbm(double x, double z, int octaves = 4, int32_t seed = 0);

}  // namespace prism::kit
