#include "prism/gfx/ocean_fft.hpp"

#include <algorithm>
#include <cmath>

namespace prism::gfx {
namespace {

constexpr double kPi = 3.14159265358979323846;

uint32_t mix(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352du;
  x ^= x >> 15;
  x *= 0x846ca68bu;
  x ^= x >> 16;
  return x;
}

// 파수 칸(조각, x, z)마다 정해진 표준 정규 난수 둘
std::complex<double> gauss(uint32_t seed, int c, int ix, int iz) {
  const uint32_t h = mix(mix(mix(seed * 977u + uint32_t(c) * 131u) + uint32_t(ix + 4096)) + uint32_t(iz + 4096) * 7919u);
  const double a = (double(mix(h)) + 1) / 4294967297.0, b = double(mix(h + 0x9e3779b9u)) / 4294967296.0;
  const double r = std::sqrt(-2 * std::log(a));
  return {r * std::cos(2 * kPi * b), r * std::sin(2 * kPi * b)};
}

struct Shape {
  double peak, dir_x, dir_z;
  // 파수 (kx, kz)의 에너지 (맞추기 전)
  double operator()(double kx, double kz) const {
    const double k = std::hypot(kx, kz), kk = k / peak;
    const double c = (kx * dir_x + kz * dir_z) / k;
    const double spread = c > 0 ? 0.04 + 0.96 * c * c * c * c : 0.04;  // 바람 거슬러 가는 파도는 아주 작게
    return std::exp(-1.25 / (kk * kk)) / (k * k * k * k) * spread * std::exp(-k * k * 0.0025);
  }
};

template <class F>
void each_mode(int n, F f) {
  for (int c = 0; c < kOceanCascades; ++c) {
    const double dk = 2 * kPi / kOceanSize[size_t(c)];
    for (int z = 0; z < n; ++z)
      for (int x = 0; x < n; ++x) {
        const int mx = x < n / 2 ? x : x - n, mz = z < n / 2 ? z : z - n;
        if (mx == -n / 2 || mz == -n / 2) continue;  // 짝이 없는 칸은 비운다
        const double k = std::hypot(double(mx), double(mz)) * dk;
        if (k <= 0 || k < kOceanBand[size_t(c)] || k >= kOceanBand[size_t(c) + 1]) continue;
        f(c, x, z, mx, mz, dk);
      }
  }
}

double omega_of(double k) {
  const double w0 = 2 * kPi / kOceanPeriod;
  return std::floor(std::sqrt(kWaterGravity * k) / w0 + 0.5) * w0;
}

// 역변환 Σ X[m] e^{+2πi mj/n} (2의 거듭제곱, 제자리)
void fft(std::complex<float>* a, int n, int stride) {
  for (int i = 1, j = 0; i < n; ++i) {
    int bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(a[i * stride], a[j * stride]);
  }
  for (int len = 2; len <= n; len <<= 1) {
    const float ang = float(2 * kPi / len);
    for (int k = 0; k < len / 2; ++k) {
      const std::complex<float> w(std::cos(ang * float(k)), std::sin(ang * float(k)));
      for (int i = k; i < n; i += len) {
        std::complex<float>&p = a[i * stride], &q = a[(i + len / 2) * stride];
        const std::complex<float> t(q.real() * w.real() - q.imag() * w.imag(), q.real() * w.imag() + q.imag() * w.real());
        q = p - t;
        p += t;
      }
    }
  }
}

}  // namespace

OceanSea ocean_sea(const WaterParams& p, double wind_speed, double wind_direction_deg, uint32_t seed) {
  const double u = std::clamp(wind_speed, 0.0, 40.0);
  OceanSea s;
  s.height = water_waves(p, wind_speed, wind_direction_deg, seed).significant_height;
  // 가장 센 파장은 water_waves와 같은 2π U² / g / 0.77² (1 m보다 짧지 않게)
  s.peak = 2 * kPi / std::max(2 * kPi * u * u / kWaterGravity / (0.77 * 0.77), 1.0);
  s.direction = wind_direction_deg * kPi / 180;
  s.chop = std::clamp(p.choppiness, 0.0, 1.0) * std::clamp(u / 8.0, 0.15, 1.0) * 1.3;
  s.seed = seed;
  return s;
}

double whitecap_level(double wind_speed) {
  if (wind_speed < 4) return 100;
  const double part = std::min(3.84e-6 * std::pow(wind_speed, 3.41), 0.4);
  // 표준 정규분포 윗꼬리의 어림 (Abramowitz & Stegun 26.2.22, 오차 0.003)
  const double t = std::sqrt(-2 * std::log(part));
  return t - (2.30753 + 0.27061 * t) / (1 + 0.99229 * t + 0.04481 * t * t);
}

void ocean_spectrum(const OceanSea& sea, int n, std::vector<float>& out, std::array<double, kOceanCascades>* variance) {
  out.assign(size_t(kOceanCascades) * size_t(n) * size_t(n) * 4, 0.0f);
  if (variance) variance->fill(0);
  if (sea.height <= 0) return;
  const Shape shape{sea.peak, std::sin(sea.direction), std::cos(sea.direction)};
  // 높이 제곱 평균이 (유의 파고/4)²이 되게 맞춘다. 칸 수가 달라도 같은 파도가 같은 높이를 갖게 늘 64칸으로 잰다
  double total = 0;
  each_mode(kOceanCpuN, [&](int, int, int, int mx, int mz, double dk) { total += shape(mx * dk, mz * dk) * dk * dk; });
  if (total <= 0) return;
  const double scale = sea.height * sea.height / 16 / total;
  each_mode(n, [&](int c, int x, int z, int mx, int mz, double dk) {
    const double e = shape(mx * dk, mz * dk) * dk * dk * scale, back = shape(-mx * dk, -mz * dk) * dk * dk * scale;
    // E|h0|² = e / 2: h0(k)e^{−iωt} + conj(h0(−k))e^{iωt}의 제곱 평균을 모두 더하면 Σ e
    const std::complex<double> a = gauss(sea.seed, c, mx, mz) * std::sqrt(e / 4), b = gauss(sea.seed, c, -mx, -mz) * std::sqrt(back / 4);
    float* o = &out[(size_t(c) * size_t(n) * size_t(n) + size_t(z) * size_t(n) + size_t(x)) * 4];
    o[0] = float(a.real());
    o[1] = float(a.imag());
    o[2] = float(b.real());
    o[3] = float(-b.imag());
    if (variance) (*variance)[size_t(c)] += e * (mx * mx + mz * mz) * dk * dk;
  });
}

void OceanSurface::update(const OceanSea& sea, double t) {
  constexpr int n = kOceanCpuN;
  const bool same = !h0_.empty() && sea == sea_;
  if (same && t == time_) return;
  if (!same) ocean_spectrum(sea, n, h0_);
  sea_ = sea;
  time_ = t;
  constexpr size_t cells = size_t(n) * size_t(n);
  flat_.assign(cells * kOceanCascades, {});
  up_.assign(cells * kOceanCascades, {});
  const double when = t - kOceanPeriod * std::floor(t / kOceanPeriod);
  each_mode(n, [&](int c, int x, int z, int mx, int mz, double dk) {
    const size_t i = size_t(c) * cells + size_t(z) * size_t(n) + size_t(x);
    const double l = std::hypot(double(mx), double(mz)), ph = omega_of(l * dk) * when;
    const std::complex<double> e(std::cos(ph), std::sin(ph));
    const std::complex<double> h = std::complex<double>(h0_[i * 4], h0_[i * 4 + 1]) * std::conj(e) +
                                   std::complex<double>(h0_[i * 4 + 2], h0_[i * 4 + 3]) * e;
    const std::complex<double> ih(-h.imag(), h.real());
    up_[i] = std::complex<float>(h);
    const std::complex<double> dx = ih * (mx / l), dz = ih * (mz / l);
    flat_[i] = std::complex<float>(float(dx.real() - dz.imag()), float(dx.imag() + dz.real()));
  });
  for (int c = 0; c < kOceanCascades; ++c)
    for (auto* f : {&flat_, &up_}) {
      std::complex<float>* a = f->data() + size_t(c) * cells;
      for (int i = 0; i < n; ++i) fft(a + i * n, n, 1);
      for (int i = 0; i < n; ++i) fft(a + i, n, n);
    }
}

std::array<double, 3> OceanSurface::displacement(double x0, double z0) const {
  constexpr int n = kOceanCpuN;
  std::array<double, 3> d{0, 0, 0};
  if (up_.empty()) return d;
  for (size_t c = 0; c < size_t(kOceanCascades); ++c) {
    const double u = (x0 / kOceanSize[c] - std::floor(x0 / kOceanSize[c])) * n, v = (z0 / kOceanSize[c] - std::floor(z0 / kOceanSize[c])) * n;
    const int x = int(u), z = int(v);
    const double fx = u - x, fz = v - z;
    for (int j = 0; j < 2; ++j)
      for (int i = 0; i < 2; ++i) {
        const double w = (i ? fx : 1 - fx) * (j ? fz : 1 - fz);
        const size_t at = c * size_t(n) * size_t(n) + size_t((z + j) % n) * size_t(n) + size_t((x + i) % n);
        d[0] += w * double(flat_[at].real()) * sea_.chop;
        d[1] += w * double(up_[at].real());
        d[2] += w * double(flat_[at].imag()) * sea_.chop;
      }
  }
  return d;
}

std::array<double, 3> OceanSurface::cell(int c, int x, int z) const {
  const size_t at = (size_t(c) * size_t(kOceanCpuN) + size_t(z)) * size_t(kOceanCpuN) + size_t(x);
  return {double(flat_[at].real()), double(up_[at].real()), double(flat_[at].imag())};
}

double OceanSurface::height(double x, double z) const {
  double x0 = x, z0 = z;
  for (int i = 0; i < 10; ++i) {
    const std::array<double, 3> d = displacement(x0, z0);
    x0 += (x - d[0] - x0) * 0.8;  // 물마루가 접힌 곳에서도 멈추게 조금 덜 간다
    z0 += (z - d[2] - z0) * 0.8;
  }
  return displacement(x0, z0)[1];
}

double ocean_height(const OceanSea& sea, double x, double z, double t) {
  thread_local OceanSurface surface;
  surface.update(sea, t);
  return surface.height(x, z);
}

}  // namespace prism::gfx
