#pragma once
// 색 팔레트 토큰(kit/palette.ts)과 색 공간 정책(kit/color-space.ts).
// 월드의 모든 색은 여기 이름 상수에서만 가져온다.
#include <cstddef>
#include <array>
#include <cstdint>

namespace prism::kit {

using Hex = uint32_t;  // 0xRRGGBB

namespace neutral {
inline constexpr Hex ink = 0x14161f, coal = 0x262a36, slate = 0x3b4152, steel = 0x5a6275, stone = 0x808899,
                     ash = 0xa4abb8, fog = 0xc6ccd6, cloud = 0xe4e8ef, white = 0xffffff, bone = 0xd9d0bd,
                     clay = 0x8a6a52, wood = 0x6b4a32;
}
namespace city {
inline constexpr Hex brick = 0xa4503c, plaster = 0xe8dcc4, tile_red = 0xc2453a, tile_blue = 0x3f6fa8,
                     glass = 0x7fb8d8, asphalt = 0x30343f, paving = 0x9a9fa8, awning = 0xe0a53a;
}
namespace accent {
inline constexpr Hex red = 0xe5483f, orange = 0xf08a3a, amber = 0xf5b73a, yellow = 0xf3e04a, lime = 0xa6d84a,
                     green = 0x4cb860, teal = 0x2fb5a0, cyan = 0x45c8e8, blue = 0x4a82e8, violet = 0x8b62dc,
                     magenta = 0xcc4ac0, pink = 0xf08cb4;
}

// legacy(기본): hex/255를 그대로 선형 값처럼 쓴다. srgb: hex를 sRGB로 보고 선형으로 바꿔 굽는다.
// 지오메트리를 굽기 전에 정해야 한다. 이미 구운 것은 바뀌지 않는다.
enum class ColorMode { Legacy, Srgb };
ColorMode color_mode();
void set_color_mode(ColorMode mode);

double srgb_to_linear(double c);
double linear_to_srgb(double c);

// 0xRRGGBB → 정점색으로 구울 [r,g,b]. 지금 색 모드를 따른다.
std::array<float, 3> rgb(Hex c);
// 두 색을 RGB로 보간한다(채널마다 반올림).
Hex mix(Hex a, Hex b, double t);

// 낮밤 틴트: 하늘/안개/반구광 하늘·땅/태양 색과 세기
struct Tint {
  Hex sky, fog, hemi_sky, hemi_ground, sun;
  double hemi_k, sun_k;
};
enum class TimeOfDay { Day, Dusk, Night, Dawn };
const Tint& tint(TimeOfDay time);
Tint mix_tint(const Tint& a, const Tint& b, double t);

}  // namespace prism::kit
