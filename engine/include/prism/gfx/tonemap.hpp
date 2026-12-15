// 톤매핑 연산자의 CPU 판 (gfx/post/tonemap.ts 이식). shaders/post.wgsl과 같은 식이다(테스트가 둘을 비교한다).
// 입력은 노출을 곱한 선형 장면 값, 출력은 선형 디스플레이 값(0..1). sRGB 인코딩은 따로 한다.
#pragma once

#include <array>
#include <string_view>

namespace prism::gfx {

// TS의 TONEMAPS 순서 (셰이더의 번호와 같다)
enum class ToneMap { Aces = 0, Agx = 1, Neutral = 2, Reinhard = 3, None = 4 };
inline constexpr std::array<std::string_view, 5> kToneMapNames{"aces", "agx", "neutral", "reinhard", "none"};
ToneMap tone_map_from_name(std::string_view name);  // 모르는 이름은 Aces

using RGB = std::array<double, 3>;
RGB tone_map(ToneMap op, RGB c);
double linear_to_srgb(double c);
double luminance(RGB c);

}  // namespace prism::gfx
