#include "prism/gfx/probes.hpp"

#include <algorithm>
#include <cmath>

#include "prism/gpu/half.hpp"

namespace prism::gfx {
namespace {

V3 add(V3 a, V3 b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
V3 scale(V3 a, double k) { return {a[0] * k, a[1] * k, a[2] * k}; }
V3 cross(V3 a, V3 b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
V3 normalize(V3 a) {
  const double l = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
  return l > 0 ? scale(a, 1 / l) : a;
}

CubeFace face(V3 dir, V3 up) { return {dir, up, cross(dir, up)}; }

}  // namespace

std::array<int, 3> clamp_probe_counts(std::array<int, 3> counts) {
  for (int& c : counts) c = std::clamp(c, 2, kProbeAxisMax);
  while (counts[0] * counts[1] * counts[2] > kProbeMax) --*std::max_element(counts.begin(), counts.end());
  return counts;
}

ProbeGrid grid_in_box(V3 center, V3 size, std::array<int, 3> counts) {
  ProbeGrid g;
  g.counts = clamp_probe_counts(counts);
  for (size_t i = 0; i < 3; ++i) {
    const double s = std::max(std::abs(size[i]), 0.01);
    g.origin[i] = center[i] - s / 2;
    g.spacing[i] = s / (g.counts[i] - 1);
  }
  return g;
}

int probe_total(const ProbeGrid& g) { return g.counts[0] * g.counts[1] * g.counts[2]; }

V3 probe_position(const ProbeGrid& g, int index) {
  const int nx = g.counts[0], ny = g.counts[1];
  const int ix = index % nx, iy = (index / nx) % ny, iz = index / (nx * ny);
  return {g.origin[0] + ix * g.spacing[0], g.origin[1] + iy * g.spacing[1], g.origin[2] + iz * g.spacing[2]};
}

const std::array<CubeFace, 6>& cube_faces() {
  static const std::array<CubeFace, 6> f{face({1, 0, 0}, {0, 1, 0}),  face({-1, 0, 0}, {0, 1, 0}),
                                         face({0, 1, 0}, {0, 0, 1}),  face({0, -1, 0}, {0, 0, -1}),
                                         face({0, 0, 1}, {0, 1, 0}),  face({0, 0, -1}, {0, 1, 0})};
  return f;
}

V3 cube_texel_dir(int f, int x, int y, int size) {
  const CubeFace& c = cube_faces()[size_t(f)];
  const double u = 2 * (x + 0.5) / size - 1, v = 1 - 2 * (y + 0.5) / size;
  return normalize(add(add(c.dir, scale(c.right, u)), scale(c.up, v)));
}

SH9 cube_irradiance_sh(std::span<const float> rgb, int size) {
  SH9 sh{};
  if (size <= 0 || rgb.size() < size_t(6) * size_t(size) * size_t(size) * 3) return sh;
  double wsum = 0;
  for (int f = 0; f < 6; ++f)
    for (int y = 0; y < size; ++y)
      for (int x = 0; x < size; ++x) {
        const double u = 2 * (x + 0.5) / size - 1, v = 1 - 2 * (y + 0.5) / size;
        // 화소 하나의 입체각 ≈ (2/size)² / (u²+v²+1)^1.5
        const double w = 4.0 / (double(size) * size) / std::pow(u * u + v * v + 1, 1.5);
        const auto b = sh_basis(cube_texel_dir(f, x, y, size));
        const size_t at = ((size_t(f) * size_t(size) + size_t(y)) * size_t(size) + size_t(x)) * 3;
        for (size_t k = 0; k < 9; ++k)
          for (size_t c = 0; c < 3; ++c) sh[k * 3 + c] += double(rgb[at + c]) * b[k] * w;
        wsum += w;
      }
  // 입체각 합을 4π로 맞춘다
  for (double& v : sh) v *= 4 * kPiD / wsum;
  return irradiance_sh(sh);
}

std::vector<uint16_t> pack_probe_texture(const ProbeGrid& g, std::span<const SH9> sh) {
  const size_t nx = size_t(g.counts[0]), ny = size_t(g.counts[1]), nz = size_t(g.counts[2]);
  const size_t w = 9 * nx;
  std::vector<uint16_t> out(w * ny * nz * 4, 0);
  for (size_t i = 0; i < nx * ny * nz && i < sh.size(); ++i) {
    const size_t ix = i % nx, iy = (i / nx) % ny, iz = i / (nx * ny);
    for (size_t k = 0; k < 9; ++k) {
      const size_t at = ((iz * ny + iy) * w + ix * 9 + k) * 4;
      for (size_t c = 0; c < 3; ++c) out[at + c] = gpu::to_half(float(sh[i][k * 3 + c]));
      out[at + 3] = gpu::to_half(1.0f);
    }
  }
  return out;
}

bool sample_probes(const ProbeGrid& g, std::span<const SH9> sh, V3 p, V3 n, double bias, V3* out) {
  const V3 q = add(p, scale(n, bias));
  double gc[3];
  for (size_t i = 0; i < 3; ++i) {
    gc[i] = (q[i] - g.origin[i]) / g.spacing[i];
    if (gc[i] < 0 || gc[i] > g.counts[i] - 1) return false;
  }
  int base[3];
  for (size_t i = 0; i < 3; ++i) base[i] = std::min(int(std::floor(gc[i])), g.counts[i] - 2);
  const auto b = sh_basis(n);
  V3 acc{0, 0, 0};
  double sum = 0;
  for (int c = 0; c < 8; ++c) {
    const int o[3] = {c & 1, (c >> 1) & 1, (c >> 2) & 1};
    int idx[3];
    double w = 1;
    for (size_t i = 0; i < 3; ++i) {
      idx[i] = base[i] + o[i];
      const double t = gc[i] - base[i];
      w *= o[i] ? t : 1 - t;
    }
    const V3 pp{g.origin[0] + idx[0] * g.spacing[0], g.origin[1] + idx[1] * g.spacing[1],
                g.origin[2] + idx[2] * g.spacing[2]};
    const V3 dv{pp[0] - q[0], pp[1] - q[1], pp[2] - q[2]};
    const double len = std::sqrt(dv[0] * dv[0] + dv[1] * dv[1] + dv[2] * dv[2]);
    const double facing = (dv[0] * n[0] + dv[1] * n[1] + dv[2] * n[2]) / std::max(len, 1e-4);
    w *= (facing + 1) * (facing + 1) * 0.25 + 0.2;
    const size_t at = size_t(idx[0] + idx[1] * g.counts[0] + idx[2] * g.counts[0] * g.counts[1]);
    if (at >= sh.size()) continue;
    for (size_t k = 0; k < 9; ++k)
      for (size_t ch = 0; ch < 3; ++ch) acc[ch] += w * sh[at][k * 3 + ch] * b[k];
    sum += w;
  }
  for (double& v : acc) v = std::max(v / std::max(sum, 1e-5), 0.0);
  *out = acc;
  return true;
}

}  // namespace prism::gfx
