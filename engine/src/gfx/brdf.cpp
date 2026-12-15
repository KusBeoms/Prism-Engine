#include "prism/gfx/brdf.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace prism::gfx {

double clamp_roughness(double r) { return std::min(1.0, std::max(kMinRoughness, r)); }

double d_ggx(double NoH, double a) {
  const double a2 = a * a, d = NoH * NoH * (a2 - 1) + 1;
  return a2 / (kPiD * d * d);
}

double v_smith_ggx_correlated(double NoV, double NoL, double a) {
  const double a2 = a * a;
  const double gv = NoL * std::sqrt(NoV * NoV * (1 - a2) + a2);
  const double gl = NoV * std::sqrt(NoL * NoL * (1 - a2) + a2);
  return 0.5 / (gv + gl);
}

double f_schlick(double f0, double f90, double VoH) {
  const double m = 1 - VoH, m2 = m * m;
  return f0 + (f90 - f0) * m2 * m2 * m;
}

double energy_compensation(double f0, double dfg_y) { return 1 + f0 * (1 / std::max(dfg_y, 1e-4) - 1); }

std::pair<double, double> hammersley(unsigned i, unsigned n) {
  uint32_t b = i;
  b = (b << 16) | (b >> 16);
  b = ((b & 0x55555555u) << 1) | ((b & 0xAAAAAAAAu) >> 1);
  b = ((b & 0x33333333u) << 2) | ((b & 0xCCCCCCCCu) >> 2);
  b = ((b & 0x0F0F0F0Fu) << 4) | ((b & 0xF0F0F0F0u) >> 4);
  b = ((b & 0x00FF00FFu) << 8) | ((b & 0xFF00FF00u) >> 8);
  return {double(i) / double(n), double(b) / 4294967296.0};
}

std::pair<double, double> integrate_dfg(double NoV, double roughness, unsigned samples) {
  const double vx = std::sqrt(1 - NoV * NoV), vz = NoV;
  const double a = std::pow(clamp_roughness(roughness), 2), a2 = a * a;
  double x = 0, y = 0;
  for (unsigned i = 0; i < samples; ++i) {
    const auto [u1, u2] = hammersley(i, samples);
    const double phi = 2 * kPiD * u1;
    const double cos_t = std::sqrt((1 - u2) / (1 + (a2 - 1) * u2)), sin_t = std::sqrt(1 - cos_t * cos_t);
    const double hx = sin_t * std::cos(phi), hz = cos_t;
    const double VoH = vx * hx + vz * hz;
    const double lz = 2 * VoH * hz - vz;
    const double NoL = lz, NoH = hz;
    if (NoL <= 0 || VoH <= 0) continue;
    const double w = v_smith_ggx_correlated(NoV, NoL, a) * NoL * 4 * VoH / NoH;
    const double fc = std::pow(1 - VoH, 5);
    x += w * fc;
    y += w;
  }
  return {x / samples, y / samples};
}

std::vector<float> build_dfg_lut(int size, unsigned samples) {
  std::vector<float> out(size_t(size) * size * 2);
  for (int j = 0; j < size; ++j)
    for (int i = 0; i < size; ++i) {
      const double NoV = std::max((i + 0.5) / size, 1e-3), r = (j + 0.5) / size;
      const auto [x, y] = integrate_dfg(NoV, r, samples);
      out[size_t(j * size + i) * 2] = float(std::min(x, 1.0));
      out[size_t(j * size + i) * 2 + 1] = float(std::min(y, 1.0));
    }
  return out;
}

std::pair<double, double> sample_dfg_lut(const std::vector<float>& lut, int size, double NoV, double roughness) {
  const double fx = std::min<double>(size - 1, std::max(0.0, NoV * size - 0.5));
  const double fy = std::min<double>(size - 1, std::max(0.0, roughness * size - 0.5));
  const int x0 = int(fx), y0 = int(fy), x1 = std::min(size - 1, x0 + 1), y1 = std::min(size - 1, y0 + 1);
  const double tx = fx - x0, ty = fy - y0;
  auto at = [&](int x, int y, int c) { return double(lut[size_t(y * size + x) * 2 + size_t(c)]); };
  auto lerp = [&](int c) {
    return (at(x0, y0, c) * (1 - tx) + at(x1, y0, c) * tx) * (1 - ty) + (at(x0, y1, c) * (1 - tx) + at(x1, y1, c) * tx) * ty;
  };
  return {lerp(0), lerp(1)};
}

double white_furnace(double NoV, double roughness, double f0, double diffuse, bool compensate, unsigned samples) {
  const double vx = std::sqrt(1 - NoV * NoV), vz = NoV;
  const double dfg_y = compensate ? integrate_dfg(NoV, roughness, 1024).second : -1;
  const double a = std::pow(clamp_roughness(roughness), 2), a2 = a * a;
  const double comp = compensate ? energy_compensation(f0, dfg_y) : 1;
  double spec = 0;
  for (unsigned i = 0; i < samples; ++i) {
    const auto [u1, u2] = hammersley(i, samples);
    const double phi = 2 * kPiD * u1;
    const double cos_t = std::sqrt((1 - u2) / (1 + (a2 - 1) * u2)), sin_t = std::sqrt(1 - cos_t * cos_t);
    const double hx = sin_t * std::cos(phi), hy = sin_t * std::sin(phi), hz = cos_t;
    const double VoH = vx * hx + vz * hz;
    if (VoH <= 0) continue;
    const double lx = 2 * VoH * hx - vx, ly = 2 * VoH * hy, lz = 2 * VoH * hz - vz;
    if (lz <= 0) continue;
    (void)lx;
    (void)ly;
    const double NoL = lz, NoH = hz, LoH = VoH;
    const double f = d_ggx(NoH, a) * v_smith_ggx_correlated(NoV, NoL, a) * f_schlick(f0, 1, LoH) * comp;
    const double pdf = d_ggx(NoH, a) * NoH / (4 * VoH);
    spec += f * NoL / pdf;
  }
  // 흰 Lambert는 고른 환경에서 정확히 반사율과 같다 (∫ ρ/π · cos = ρ)
  return spec / samples + diffuse;
}

double split_sum_furnace(const std::vector<float>& lut, int size, double NoV, double roughness, double f0, double diffuse) {
  const auto [x, y] = sample_dfg_lut(lut, size, NoV, clamp_roughness(roughness));
  const double comp = energy_compensation(f0, y);
  return (x + (y - x) * f0) * comp + diffuse;
}

}  // namespace prism::gfx
