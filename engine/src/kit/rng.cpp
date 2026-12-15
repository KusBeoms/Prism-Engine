#include "prism/kit/rng.hpp"

namespace prism::kit {

namespace {
double smooth(double t) { return t * t * (3 - 2 * t); }
}  // namespace

double noise2(double x, double z, int32_t seed) {
  const double ix = std::floor(x), iz = std::floor(z), fx = smooth(x - ix), fz = smooth(z - iz);
  const int32_t xi = to_int32(ix), zi = to_int32(iz);
  const double a = hash2(xi, zi, seed), b = hash2(to_int32(ix + 1), zi, seed), c = hash2(xi, to_int32(iz + 1), seed),
               d = hash2(to_int32(ix + 1), to_int32(iz + 1), seed);
  return a + (b - a) * fx + (c - a) * fz + (a - b - c + d) * fx * fz;
}

double fbm(double x, double z, int octaves, int32_t seed) {
  double sum = 0, amp = 0.5, norm = 0, f = 1;
  for (int i = 0; i < octaves; ++i) {
    sum += amp * noise2(x * f, z * f, to_int32(static_cast<double>(seed) + i * 101.0));
    norm += amp;
    amp *= 0.5;
    f *= 2;
  }
  return sum / norm;
}

}  // namespace prism::kit
