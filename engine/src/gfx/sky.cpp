#include "prism/gfx/sky.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "prism/gfx/brdf.hpp"
#include "prism/gpu/half.hpp"

namespace prism::gfx {
namespace {

double dot3(V3 a, V3 b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V3 cross3(V3 a, V3 b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double smooth(double a, double b, double x) {
  const double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
  return t * t * (3 - 2 * t);
}
V3 mix3(V3 a, V3 b, double t) { return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t}; }

template <class F>
V3 prefilter_direction(F&& radiance, V3 n, double roughness, int samples) {
  if (roughness <= 0) return radiance(n);
  const double a = std::pow(clamp_roughness(roughness), 2), a2 = a * a;
  const V3 up = std::fabs(n[1]) < 0.999 ? V3{0, 1, 0} : V3{1, 0, 0};
  const V3 tx = normalize3(cross3(up, n)), ty = cross3(n, tx);
  V3 o{0, 0, 0};
  double w = 0;
  for (int i = 0; i < samples; ++i) {
    const auto [u1, u2] = hammersley(unsigned(i), unsigned(samples));
    const double phi = 2 * kPiD * u1;
    const double cos_t = std::sqrt((1 - u2) / (1 + (a2 - 1) * u2)), sin_t = std::sqrt(1 - cos_t * cos_t);
    const double hx = sin_t * std::cos(phi), hy = sin_t * std::sin(phi), hz = cos_t;
    const V3 h{tx[0] * hx + ty[0] * hy + n[0] * hz, tx[1] * hx + ty[1] * hy + n[1] * hz, tx[2] * hx + ty[2] * hy + n[2] * hz};
    const V3 l{2 * hz * h[0] - n[0], 2 * hz * h[1] - n[1], 2 * hz * h[2] - n[2]};
    const double NoL = dot3(l, n);
    if (NoL <= 0) continue;
    const V3 L = radiance(l);
    for (int c = 0; c < 3; ++c) o[size_t(c)] += L[size_t(c)] * NoL;
    w += NoL;
  }
  return w > 0 ? V3{o[0] / w, o[1] / w, o[2] / w} : radiance(n);
}

template <class F>
std::vector<float> build_atlas(F&& radiance, int samples) {
  std::vector<float> out(size_t(kEnvSize) * kEnvSize * kEnvLevels * 4);
  for (int lv = 0; lv < kEnvLevels; ++lv) {
    const double rough = kEnvLevels > 1 ? double(lv) / (kEnvLevels - 1) : 0;
    const int ns = lv == 0 ? 1 : std::max(16, int(std::lround(samples * rough)));
    for (int j = 0; j < kEnvSize; ++j)
      for (int i = 0; i < kEnvSize; ++i) {
        const V3 d = oct_decode((i + 0.5) / kEnvSize, (j + 0.5) / kEnvSize);
        const V3 c = prefilter_direction(radiance, d, rough, ns);
        const size_t o = (size_t(lv * kEnvSize + j) * kEnvSize + size_t(i)) * 4;
        out[o] = float(c[0]);
        out[o + 1] = float(c[1]);
        out[o + 2] = float(c[2]);
        out[o + 3] = 1;
      }
  }
  return out;
}

V3 sample_tile(const std::vector<float>& atlas, V3 d, int lv) {
  const auto uv = oct_encode(d);
  const double x = std::clamp(uv[0] * kEnvSize - 0.5, 0.0, double(kEnvSize - 1));
  const double y = std::clamp(uv[1] * kEnvSize - 0.5, 0.0, double(kEnvSize - 1));
  const int x0 = int(x), y0 = int(y), x1 = std::min(kEnvSize - 1, x0 + 1), y1 = std::min(kEnvSize - 1, y0 + 1);
  const double fx = x - x0, fy = y - y0;
  auto px = [&](int i, int j, int c) { return double(atlas[(size_t(lv * kEnvSize + j) * kEnvSize + size_t(i)) * 4 + size_t(c)]); };
  V3 o{};
  for (int c = 0; c < 3; ++c) {
    const double top = px(x0, y0, c) * (1 - fx) + px(x1, y0, c) * fx, bot = px(x0, y1, c) * (1 - fx) + px(x1, y1, c) * fx;
    o[size_t(c)] = top * (1 - fy) + bot * fy;
  }
  return o;
}

EnvBake pack(const std::vector<float>& atlas, const SH9& sh) {
  EnvBake b;
  b.sh = sh;
  b.half.assign(size_t(kEnvSize) * kEnvHeight * 4, 0);
  for (size_t i = 0; i < atlas.size(); ++i) b.half[i] = gpu::to_half(atlas[i]);
  const size_t row = size_t(kEnvHeight - 1) * kEnvSize * 4;
  for (int k = 0; k < 9; ++k)
    for (int c = 0; c < 4; ++c)
      b.half[row + size_t(k) * 4 + size_t(c)] = gpu::to_half(c < 3 ? float(sh[size_t(k) * 3 + size_t(c)]) : 1.0f);
  return b;
}

}  // namespace

V3 normalize3(V3 v) {
  const double l = std::sqrt(dot3(v, v));
  return l > 0 ? V3{v[0] / l, v[1] / l, v[2] / l} : V3{0, 1, 0};
}

V3 sun_direction(double elevation_deg, double azimuth_deg) {
  const double e = elevation_deg * kPiD / 180, a = azimuth_deg * kPiD / 180;
  return normalize3({std::cos(e) * std::sin(a), std::sin(e), std::cos(e) * std::cos(a)});
}

DirectLight direct_light(double elevation_deg, double azimuth_deg) {
  DirectLight l;
  const double e = std::clamp(elevation_deg, -90.0, 90.0);
  l.phase = e >= 8 ? "day" : (e > -8 ? "dusk" : "night");
  if (e >= 0) {
    // 낮은 해는 붉고 지평선에서 사그라든다
    l.dir = sun_direction(e, azimuth_deg);
    const double k = smooth(-1, 3, e);
    l.color = mix3({1.0 * k, 0.55 * k, 0.25 * k}, {1.0 * k, 0.96 * k, 0.9 * k}, smooth(0, 30, e));
  } else {
    // 달: 해 반대쪽, 해가 내려간 만큼 떠오른다. 해 직사광의 2% 남짓, 푸르스름하게
    l.moon = true;
    l.dir = sun_direction(-e, azimuth_deg + 180);
    const double k = 0.02 * smooth(-2, -10, e);
    l.color = {0.55 * k, 0.65 * k, 1.0 * k};
  }
  return l;
}

SkyParams sky_for_sun(double elevation_deg, double azimuth_deg) {
  const double e = std::clamp(elevation_deg, -90.0, 90.0);
  const SkyParams day;
  SkyParams dusk = day, night = day;
  dusk.zenith = {0.06, 0.08, 0.16};
  dusk.horizon = {0.42, 0.24, 0.12};
  dusk.ground = {0.06, 0.05, 0.05};
  dusk.halo = {0.5, 0.25, 0.08};
  night.zenith = {0.004, 0.006, 0.014};
  night.horizon = {0.008, 0.01, 0.018};
  night.ground = {0.003, 0.003, 0.004};
  night.halo = {0.008, 0.009, 0.012};
  night.halo_power = 220;  // 달 둘레 몇 도 (넓으면 달이 뿌연 공으로 보인다)
  const DirectLight l = direct_light(e, azimuth_deg);
  SkyParams p;
  if (e >= 2) {
    const double t = smooth(2, 20, e);
    p.zenith = mix3(dusk.zenith, day.zenith, t);
    p.horizon = mix3(dusk.horizon, day.horizon, t);
    p.ground = mix3(dusk.ground, day.ground, t);
    p.halo = mix3(dusk.halo, day.halo, t);
  } else {
    const double t = smooth(2, -12, e);
    p.zenith = mix3(dusk.zenith, night.zenith, t);
    p.horizon = mix3(dusk.horizon, night.horizon, t);
    p.ground = mix3(dusk.ground, night.ground, t);
    p.halo = mix3(dusk.halo, night.halo, t);
    p.halo_power = day.halo_power + (night.halo_power - day.halo_power) * t;
  }
  // 무리는 빛이 오는 쪽(낮엔 해, 밤엔 달) 둘레에 진다
  p.sun_dir = l.dir;
  return p;
}

V3 sky_radiance(const SkyParams& p, V3 d) {
  const double y = d[1];
  V3 c = y >= 0 ? mix3(p.horizon, p.zenith, std::pow(y, p.horizon_sharpness))
                : mix3(p.horizon, p.ground, std::min(1.0, std::pow(-y, 0.35) * 1.4));
  const double s = std::max(0.0, dot3(d, p.sun_dir));
  const double k = std::pow(s, p.halo_power) * smooth(-0.1, 0.15, p.sun_dir[1]) * (y >= 0 ? 1 : 0.25);
  return {c[0] + p.halo[0] * k, c[1] + p.halo[1] * k, c[2] + p.halo[2] * k};
}

std::array<double, 9> sh_basis(V3 d) {
  const double x = d[0], y = d[1], z = d[2];
  return {0.282095, 0.488603 * y, 0.488603 * z, 0.488603 * x, 1.092548 * x * y, 1.092548 * y * z,
          0.315392 * (3 * z * z - 1), 1.092548 * x * z, 0.546274 * (x * x - y * y)};
}

SH9 project_sh(const SkyParams& p, int samples) {
  return project_sh(RadianceFn([&](V3 d) { return sky_radiance(p, d); }), samples);
}

SH9 project_sh(const RadianceFn& radiance, int samples) {
  SH9 sh{};
  const int n = std::max(64, samples);
  const double golden = kPiD * (3 - std::sqrt(5.0));
  for (int i = 0; i < n; ++i) {
    const double y = 1 - (2 * (i + 0.5)) / n, r = std::sqrt(1 - y * y), phi = golden * i;
    const V3 d{r * std::cos(phi), y, r * std::sin(phi)};
    const V3 L = radiance(d);
    const auto b = sh_basis(d);
    for (size_t k = 0; k < 9; ++k)
      for (size_t c = 0; c < 3; ++c) sh[k * 3 + c] += L[c] * b[k];
  }
  const double w = 4 * kPiD / n;
  for (double& v : sh) v *= w;
  return sh;
}

SH9 irradiance_sh(const SH9& radiance) {
  static const double kCos[9] = {kPiD, 2 * kPiD / 3, 2 * kPiD / 3, 2 * kPiD / 3, kPiD / 4, kPiD / 4, kPiD / 4, kPiD / 4, kPiD / 4};
  SH9 out{};
  for (size_t k = 0; k < 9; ++k)
    for (size_t c = 0; c < 3; ++c) out[k * 3 + c] = radiance[k * 3 + c] * kCos[k];
  return out;
}

V3 eval_sh(const SH9& sh, V3 d) {
  const auto b = sh_basis(d);
  V3 o{};
  for (size_t k = 0; k < 9; ++k)
    for (size_t c = 0; c < 3; ++c) o[c] += sh[k * 3 + c] * b[k];
  return o;
}

V3 brute_irradiance(const SkyParams& p, V3 n, int samples) {
  V3 o{};
  const double golden = kPiD * (3 - std::sqrt(5.0));
  for (int i = 0; i < samples; ++i) {
    const double y = 1 - (2 * (i + 0.5)) / samples, r = std::sqrt(1 - y * y), phi = golden * i;
    const V3 d{r * std::cos(phi), y, r * std::sin(phi)};
    const double c = std::max(0.0, dot3(d, n));
    if (c <= 0) continue;
    const V3 L = sky_radiance(p, d);
    for (size_t k = 0; k < 3; ++k) o[k] += L[k] * c;
  }
  const double w = 4 * kPiD / samples;
  return {o[0] * w, o[1] * w, o[2] * w};
}

std::array<double, 2> oct_encode(V3 d) {
  double s = std::fabs(d[0]) + std::fabs(d[1]) + std::fabs(d[2]);
  if (s <= 0) s = 1;
  double x = d[0] / s, z = d[2] / s;
  if (d[1] < 0) {
    const double ox = x;
    x = (1 - std::fabs(z)) * (ox >= 0 ? 1 : -1);
    z = (1 - std::fabs(ox)) * (z >= 0 ? 1 : -1);
  }
  return {x * 0.5 + 0.5, z * 0.5 + 0.5};
}

V3 oct_decode(double u, double v) {
  double x = u * 2 - 1, z = v * 2 - 1;
  const double y = 1 - std::fabs(x) - std::fabs(z);
  if (y < 0) {
    const double ox = x;
    x = (1 - std::fabs(z)) * (ox >= 0 ? 1 : -1);
    z = (1 - std::fabs(ox)) * (z >= 0 ? 1 : -1);
  }
  return normalize3({x, y, z});
}

std::vector<float> prefilter_atlas(const SkyParams& p, int samples) {
  return build_atlas([&](V3 d) { return sky_radiance(p, d); }, samples);
}

V3 sample_atlas(const std::vector<float>& atlas, V3 d, double roughness) {
  const double lod = std::clamp(roughness * (kEnvLevels - 1), 0.0, double(kEnvLevels - 1));
  const int l0 = int(lod), l1 = std::min(kEnvLevels - 1, l0 + 1);
  const double t = lod - l0;
  const V3 a = sample_tile(atlas, d, l0), b = sample_tile(atlas, d, l1);
  return mix3(a, b, t);
}

EnvBake bake_environment(const SkyParams& p) {
  const auto t0 = std::chrono::steady_clock::now();
  EnvBake b = pack(prefilter_atlas(p, 64), irradiance_sh(project_sh(p, 2048)));
  b.sky = p;
  b.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  return b;
}

EnvBake bake_uniform_environment(double radiance) {
  std::vector<float> atlas(size_t(kEnvSize) * kEnvSize * kEnvLevels * 4);
  for (size_t i = 0; i < atlas.size(); ++i) atlas[i] = (i % 4 == 3) ? 1.0f : float(radiance);
  SH9 sh{};
  // 고른 휘도 L의 조도 SH: 0차만 L·√(4π)·π (기저 0.282095 = 1/√(4π))
  for (size_t c = 0; c < 3; ++c) sh[c] = radiance * std::sqrt(4 * kPiD) * kPiD;
  EnvBake b = pack(atlas, sh);
  b.sky.zenith = b.sky.horizon = b.sky.ground = {radiance, radiance, radiance};
  b.sky.halo = {0, 0, 0};
  return b;
}

EnvBake bake_environment(const RadianceFn& radiance) {
  const auto t0 = std::chrono::steady_clock::now();
  EnvBake b = pack(build_atlas(radiance, 64), irradiance_sh(project_sh(radiance, 2048)));
  b.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  return b;
}

std::array<double, 2> equirect_uv(V3 d, double rotation_deg) {
  double u = std::atan2(d[0], d[2]) / (2 * kPiD) + 0.5 + rotation_deg / 360.0;
  u -= std::floor(u);
  return {u, std::acos(std::clamp(d[1], -1.0, 1.0)) / kPiD};
}

V3 sample_equirect(const SkyImage& img, V3 d, double rotation_deg) {
  if (img.width <= 0 || img.height <= 0) return {0, 0, 0};
  const auto [u, v] = equirect_uv(d, rotation_deg);
  const double x = u * img.width - 0.5, y = std::clamp(v * img.height - 0.5, 0.0, double(img.height - 1));
  const int x0 = int(std::floor(x)), y0 = int(y), y1 = std::min(img.height - 1, y0 + 1);
  const double fx = x - x0, fy = y - y0;
  const int xa = (x0 % img.width + img.width) % img.width, xb = (xa + 1) % img.width;
  auto px = [&](int i, int j, size_t c) { return double(img.rgb[(size_t(j) * size_t(img.width) + size_t(i)) * 3 + c]); };
  V3 o{};
  for (size_t c = 0; c < 3; ++c)
    o[c] = (px(xa, y0, c) * (1 - fx) + px(xb, y0, c) * fx) * (1 - fy) + (px(xa, y1, c) * (1 - fx) + px(xb, y1, c) * fx) * fy;
  return o;
}

SkyImage downsample_equirect(const SkyImage& img, int max_width) {
  if (img.width <= max_width || max_width <= 0) return img;
  int f = 1;
  while (img.width / f > max_width) f *= 2;
  SkyImage out;
  out.width = std::max(1, img.width / f);
  out.height = std::max(1, img.height / f);
  out.rgb.assign(size_t(out.width) * size_t(out.height) * 3, 0.0f);
  for (int j = 0; j < out.height; ++j)
    for (int i = 0; i < out.width; ++i) {
      double acc[3] = {0, 0, 0};
      int n = 0;
      for (int y = j * f; y < std::min(img.height, (j + 1) * f); ++y)
        for (int x = i * f; x < std::min(img.width, (i + 1) * f); ++x, ++n)
          for (size_t c = 0; c < 3; ++c) acc[c] += img.rgb[(size_t(y) * size_t(img.width) + size_t(x)) * 3 + c];
      for (size_t c = 0; c < 3; ++c)
        out.rgb[(size_t(j) * size_t(out.width) + size_t(i)) * 3 + c] = float(acc[c] / std::max(1, n));
    }
  return out;
}

}  // namespace prism::gfx
