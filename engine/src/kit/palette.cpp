#include "prism/kit/palette.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>

#include "prism/kit/rng.hpp"

namespace prism::kit {

namespace {
std::atomic<ColorMode> g_mode{ColorMode::Legacy};

// 8비트 채널 256개를 미리 바꿔 둔다(TS의 Float32Array LUT와 같이 float에 담는다).
const std::array<float, 256>& srgb_lut() {
  static const std::array<float, 256> lut = [] {
    std::array<float, 256> t{};
    for (int i = 0; i < 256; ++i) t[i] = static_cast<float>(srgb_to_linear(i / 255.0));
    return t;
  }();
  return lut;
}

double clamp01(double t) { return std::min(1.0, std::max(0.0, t)); }

constexpr Tint kTints[] = {
    {0x8cc8f0, 0xbcdcf0, 0xdcecff, 0x7a8a6a, 0xfff2d8, 0.95, 0.85},  // day
    {0xe88a5a, 0xd8a080, 0xffc8a0, 0x5a4a58, 0xff9a5a, 0.75, 0.7},   // dusk
    {0x070a18, 0x0c1128, 0x6078c0, 0x181c30, 0x8aa0ff, 0.55, 0.25},  // night
    {0xf0b0a0, 0xe0b8b0, 0xffd8d0, 0x586070, 0xffc8a0, 0.8, 0.6},    // dawn
};
}  // namespace

ColorMode color_mode() { return g_mode.load(); }
void set_color_mode(ColorMode mode) { g_mode.store(mode); }

double srgb_to_linear(double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); }
double linear_to_srgb(double c) { return c <= 0.0031308 ? c * 12.92 : 1.055 * std::pow(c, 1 / 2.4) - 0.055; }

std::array<float, 3> rgb(Hex c) {
  const unsigned r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
  if (color_mode() == ColorMode::Srgb) {
    const auto& lut = srgb_lut();
    return {lut[r], lut[g], lut[b]};
  }
  return {static_cast<float>(r / 255.0), static_cast<float>(g / 255.0), static_cast<float>(b / 255.0)};
}

Hex mix(Hex a, Hex b, double t) {
  const double k = clamp01(t);
  auto ch = [&](int s) {
    return static_cast<Hex>(js_round(((a >> s) & 255) * (1 - k) + ((b >> s) & 255) * k));
  };
  return (ch(16) << 16) | (ch(8) << 8) | ch(0);
}

const Tint& tint(TimeOfDay time) { return kTints[static_cast<int>(time)]; }

Tint mix_tint(const Tint& a, const Tint& b, double t) {
  return {mix(a.sky, b.sky, t),
          mix(a.fog, b.fog, t),
          mix(a.hemi_sky, b.hemi_sky, t),
          mix(a.hemi_ground, b.hemi_ground, t),
          mix(a.sun, b.sun, t),
          a.hemi_k + (b.hemi_k - a.hemi_k) * clamp01(t),
          a.sun_k + (b.sun_k - a.sun_k) * clamp01(t)};
}

}  // namespace prism::kit
