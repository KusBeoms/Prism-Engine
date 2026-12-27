#include "prism/gfx/atmosphere.hpp"

#include <algorithm>
#include <cmath>

namespace prism::gfx {
namespace {

constexpr double kPi = 3.14159265358979323846;
// 대기 상수 (km)
constexpr double kGround = 6360, kTop = 6460;
constexpr double kRayleigh[3] = {5.802e-3, 13.558e-3, 33.1e-3};
constexpr double kRayleighH = 8;
constexpr double kMieScatter = 3.996e-3, kMieExtinct = 4.4e-3, kMieH = 1.2, kMieG = 0.8;
constexpr double kOzone[3] = {0.65e-3, 1.881e-3, 0.085e-3};
constexpr double kOzoneCenter = 25, kOzoneWidth = 15;

struct Density {
  double r, m, o;
};
Density density(double h, const AtmoParams& p) {
  return {std::exp(-h / kRayleighH) * p.rayleigh, std::exp(-h / kMieH) * p.mie,
          std::max(0.0, 1 - std::fabs(h - kOzoneCenter) / kOzoneWidth)};
}
V3 extinction(double h, const AtmoParams& p) {
  const Density d = density(h, p);
  V3 e;
  for (size_t k = 0; k < 3; ++k) e[k] = kRayleigh[k] * d.r + kMieExtinct * d.m + kOzone[k] * d.o;
  return e;
}

// 반지름 r에서 천정 코사인 mu로 쏜 빛이 대기 꼭대기(또는 땅)까지 가는 거리
double ray_length(double r, double mu, bool* hit_ground) {
  const double disc = r * r * (mu * mu - 1) + kGround * kGround;
  if (mu < 0 && disc >= 0) {
    const double t = -r * mu - std::sqrt(disc);
    if (t > 0) {
      *hit_ground = true;
      return t;
    }
  }
  *hit_ground = false;
  return std::max(0.0, -r * mu + std::sqrt(std::max(0.0, r * r * (mu * mu - 1) + kTop * kTop)));
}

V3 sample_tr(const std::vector<float>& lut, double h, double mu) {
  const double fj = std::sqrt(std::clamp(h / (kTop - kGround), 0.0, 1.0)) * (kTransH - 1);
  const double fi = (std::clamp(mu, -1.0, 1.0) + 1) / 2 * (kTransW - 1);
  const int i0 = std::min(kTransW - 2, int(fi)), j0 = std::min(kTransH - 2, int(fj));
  const double a = fi - i0, b = fj - j0;
  V3 o;
  for (size_t k = 0; k < 3; ++k) {
    auto v = [&](int ii, int jj) { return double(lut[(size_t(jj) * kTransW + size_t(ii)) * 3 + k]); };
    o[k] = (v(i0, j0) * (1 - a) + v(i0 + 1, j0) * a) * (1 - b) + (v(i0, j0 + 1) * (1 - a) + v(i0 + 1, j0 + 1) * a) * b;
  }
  return o;
}

double rayleigh_phase(double c) { return 3 / (16 * kPi) * (1 + c * c); }
double mie_phase(double c, double g) {  // Cornette-Shanks
  const double g2 = g * g;
  return 3 / (8 * kPi) * ((1 - g2) * (1 + c * c)) / ((2 + g2) * std::pow(1 + g2 - 2 * g * c, 1.5));
}

}  // namespace

std::vector<float> transmittance_lut(const AtmoParams& p) {
  std::vector<float> out(size_t(kTransW) * kTransH * 3, 0.0f);
  for (int j = 0; j < kTransH; ++j) {
    const double f = double(j) / (kTransH - 1);
    const double r = kGround + f * f * (kTop - kGround);
    for (int i = 0; i < kTransW; ++i) {
      const double mu = -1 + 2.0 * i / (kTransW - 1);
      bool ground = false;
      const double t = ray_length(r, mu, &ground);
      if (ground) continue;
      constexpr int N = 40;
      const double dt = t / N;
      double tau[3] = {0, 0, 0};
      for (int s = 0; s < N; ++s) {
        const double x = (s + 0.5) * dt, hh = std::sqrt(r * r + x * x + 2 * r * mu * x) - kGround;
        const V3 e = extinction(std::max(0.0, hh), p);
        for (size_t k = 0; k < 3; ++k) tau[k] += e[k] * dt;
      }
      const size_t o = (size_t(j) * kTransW + size_t(i)) * 3;
      for (size_t k = 0; k < 3; ++k) out[o + k] = float(std::exp(-tau[k]));
    }
  }
  return out;
}

V3 sun_transmittance(const std::vector<float>& tr, double sun_y, const AtmoParams& p) {
  return sample_tr(tr, p.altitude, sun_y);
}

V3 disc_transmittance(double elevation, const AtmoParams& p) {
  const double r = kGround + p.altitude, mu = std::sin(std::max(elevation, 0.0));
  const double t = -r * mu + std::sqrt(r * r * (mu * mu - 1) + kTop * kTop);
  constexpr int N = 48;
  double tau[3] = {0, 0, 0}, prev = 0;
  for (int s = 0; s < N; ++s) {
    const double q = double(s + 1) / N, end = t * q * q, x = (prev + end) / 2, dt = end - prev;  // 땅 가까이를 촘촘히
    prev = end;
    const V3 e = extinction(std::max(0.0, std::sqrt(r * r + x * x + 2 * r * mu * x) - kGround), p);
    for (size_t k = 0; k < 3; ++k) tau[k] += e[k] * dt;
  }
  return {std::exp(-tau[0]), std::exp(-tau[1]), std::exp(-tau[2])};
}

SkyDisc sky_disc(double elevation, double radius, const AtmoParams& p) {
  SkyDisc d;
  d.transmittance = disc_transmittance(elevation, p);
  const double lo = std::max(elevation - radius, 0.0), hi = std::max(elevation + radius, 0.0);
  if (hi - lo > 1e-6)
    d.slope = std::log(std::max(disc_transmittance(hi, p)[2], 1e-30) / std::max(disc_transmittance(lo, p)[2], 1e-30)) / (hi - lo);
  return d;
}

std::array<double, 2> sky_view_uv(V3 d, V3 sun) {
  const double l = std::asin(std::clamp(d[1], -1.0, 1.0));
  const double v = 0.5 + 0.5 * (l < 0 ? -1.0 : 1.0) * std::sqrt(std::fabs(l) / (kPi / 2));
  const double a = std::hypot(d[0], d[2]), s = std::hypot(sun[0], sun[2]);
  double c = 1;
  if (a > 1e-5 && s > 1e-5) c = (d[0] * sun[0] + d[2] * sun[2]) / (a * s);
  return {std::acos(std::clamp(c, -1.0, 1.0)) / kPi, v};
}

std::vector<float> sky_view_lut(V3 sun, const AtmoParams& p, const std::vector<float>& tr) {
  std::vector<float> out(size_t(kSkyViewW) * kSkyViewH * 3, 0.0f);
  const double sy = sun[1], sh = std::sqrt(std::max(0.0, 1 - sy * sy));
  const double r0 = kGround + p.altitude;
  for (int j = 0; j < kSkyViewH; ++j) {
    const double x = 2.0 * j / (kSkyViewH - 1) - 1, l = (x < 0 ? -1 : 1) * x * x * (kPi / 2);
    for (int i = 0; i < kSkyViewW; ++i) {
      const double phi = double(i) / (kSkyViewW - 1) * kPi;
      const V3 d{std::cos(l) * std::cos(phi), std::sin(l), std::cos(l) * std::sin(phi)};
      const V3 s{sh, sy, 0};
      const double cos_t = d[0] * s[0] + d[1] * s[1];
      const double pr = rayleigh_phase(cos_t), pm = mie_phase(cos_t, kMieG);
      bool ground = false;
      const double t = ray_length(r0, d[1], &ground);
      constexpr int N = 32;
      double L[3] = {0, 0, 0}, T[3] = {1, 1, 1}, prev = 0;
      for (int k = 0; k < N; ++k) {
        const double q = (k + 0.5) / N, tk = t * q * q, dt = tk - prev;
        prev = tk;
        const double px = d[0] * tk, py = r0 + d[1] * tk, pz = d[2] * tk;
        const double rr = std::sqrt(px * px + py * py + pz * pz), hh = std::max(0.0, rr - kGround);
        const Density den = density(hh, p);
        const V3 e = extinction(hh, p);
        const double mu_s = (px * s[0] + py * s[1] + pz * s[2]) / rr;
        const V3 trs = sample_tr(tr, hh, mu_s);
        for (size_t c = 0; c < 3; ++c) {
          const double scat = kRayleigh[c] * den.r * pr + kMieScatter * den.m * pm;
          const double step_t = std::exp(-e[c] * dt);
          // 구간 안에서 투과율이 지수로 줄어드는 것을 적분한 꼴 (에너지 보존)
          const double inte = e[c] > 1e-9 ? (1 - step_t) / e[c] : dt;
          L[c] += T[c] * trs[c] * scat * inte;
          T[c] *= step_t;
        }
      }
      const size_t o = (size_t(j) * kSkyViewW + size_t(i)) * 3;
      for (size_t c = 0; c < 3; ++c) out[o + c] = float(L[c]);
    }
  }
  return out;
}

V3 sample_sky_view(const std::vector<float>& lut, V3 d, V3 sun) {
  const auto [u, v] = sky_view_uv(d, sun);
  const double fi = u * (kSkyViewW - 1), fj = v * (kSkyViewH - 1);
  const int i0 = std::min(kSkyViewW - 2, int(fi)), j0 = std::min(kSkyViewH - 2, int(fj));
  const double a = fi - i0, b = fj - j0;
  V3 o;
  for (size_t k = 0; k < 3; ++k) {
    auto g = [&](int ii, int jj) { return double(lut[(size_t(jj) * kSkyViewW + size_t(ii)) * 3 + k]); };
    o[k] = (g(i0, j0) * (1 - a) + g(i0 + 1, j0) * a) * (1 - b) + (g(i0, j0 + 1) * (1 - a) + g(i0 + 1, j0 + 1) * a) * b;
  }
  return o;
}

V3 ground_extinction(const AtmoParams& p) { return extinction(p.altitude, p); }

V3 Atmosphere::radiance(V3 d) const {
  if (lut.empty()) return {0, 0, 0};
  const V3 sky = sample_sky_view(lut, {d[0], std::max(d[1], 0.0), d[2]}, sun);
  if (d[1] >= 0) return {sky[0] * E[0], sky[1] * E[1], sky[2] * E[2]};
  const V3 t = sun_transmittance(tr, sun[1], params), up = sample_sky_view(lut, {0, 1, 0}, sun);
  const double albedo = 0.2, k = std::min(1.0, -d[1] * 8);
  V3 o;
  for (size_t c = 0; c < 3; ++c) {
    const double g = albedo / kPi * E[c] * (std::max(sun[1], 0.0) * t[c] + kPi * up[c]);
    o[c] = sky[c] * E[c] * (1 - k) + g * k;
  }
  return o;
}

V3 Atmosphere::direct() const {
  const V3 t = sun_transmittance(tr, sun[1], params);
  return {t[0] * E[0], t[1] * E[1], t[2] * E[2]};
}

Atmosphere build_atmosphere(V3 sun, V3 E, const AtmoParams& p) {
  Atmosphere a;
  a.params = p;
  a.sun = normalize3(sun);
  a.E = E;
  a.tr = transmittance_lut(p);
  a.lut = sky_view_lut(a.sun, p, a.tr);
  return a;
}

PhysicalLight physical_light(double elevation_deg, double azimuth_deg, double sun_intensity) {
  PhysicalLight l;
  const double e = std::clamp(elevation_deg, -90.0, 90.0);
  if (e >= -4) {
    l.dir = sun_direction(e, azimuth_deg);
    l.E = {sun_intensity, sun_intensity, sun_intensity};
    return l;
  }
  l.moon = true;
  l.dir = sun_direction(-e, azimuth_deg + 180);
  const double t = std::clamp((-4 - e) / 6, 0.0, 1.0), k = 0.02 * sun_intensity * t * t * (3 - 2 * t);
  l.E = {0.55 * k, 0.65 * k, 1.0 * k};
  return l;
}

}  // namespace prism::gfx
