// 광원 (C3a): 종류·단위·색온도를 물리 단위로 받아 셰이더가 읽는 한 칸(80바이트)으로 바꾼다.
//   종류: 점(point), 스포트(spot), 방향(directional), 사각 면광(rect), 원판 면광(disk), 하늘(sky)
//   단위: 루멘(lm, 전체 빛), 칸델라(cd, 한 방향 세기), 럭스(lx, 받는 면의 밝기)
//   바꾸는 식 (Unreal과 같은 약속):
//     점·스포트  lm → cd = lm / 4π   (스포트도 원뿔 각과 상관없이 같다: 원뿔을 좁혀도 밝아지지 않는다)
//     면광       lm → cd = lm / π    (한쪽 반구로 내는 람베르트 면, 정면 세기)
//     럭스       점·스포트·면광은 1 m 앞에서 그 밝기 (cd 값이 같다), 방향광은 그대로 lx
//     방향광     lm·cd를 주면 lx로 본다 (방향광은 거리가 없다)
//     하늘       세기는 하늘 환경광에 곱하는 배수다 (단위 없음)
//   셰이더 값: 해(render.settings sun_intensity 3)와 같은 자로 잰다. 1 lx = kLuxScale.
// 색온도(K)는 플랑크 곡선 근사(Kim 등 2002)로 xy를 구해 선형 sRGB로 바꾸고, 휘도가 1이 되게 맞춘다.
//   그래서 같은 lm이면 2700 K와 6500 K의 밝기가 같고 색만 다르다. 색 칸은 그 위에 곱하는 거름 색이다.
#pragma once

#include <array>
#include <cstddef>
#include <string_view>
#include <vector>

#include "prism/gfx/sky.hpp"
#include "prism/gfx/tonemap.hpp"

namespace prism::gfx {

enum class LightType { Point = 0, Spot = 1, Directional = 2, Rect = 3, Disk = 4, Sky = 5 };
inline constexpr std::array<std::string_view, 6> kLightTypeNames{"point", "spot", "directional", "rect", "disk", "sky"};
enum class LightUnit { Lumen = 0, Candela = 1, Lux = 2 };
inline constexpr std::array<std::string_view, 3> kLightUnitNames{"lm", "cd", "lux"};

// 셰이더 값 1 = 1000 lx (해 세기 3 ≈ 3000 lx). 실제 한낮 해(약 10만 lx)보다 약하게 잡아 에디터에서 등이 보이게 한다.
inline constexpr double kLuxScale = 1.0 / 1000.0;
// 한 프레임에 셰이더로 보내는 광원 수 (가까우면서 센 것부터)
inline constexpr size_t kMaxFrameLights = 128;

LightType light_type(std::string_view name);  // 모르는 이름은 점
LightUnit light_unit(std::string_view name);  // 모르는 이름은 lm

// 색온도(K, 1000~25000으로 묶음) → 선형 sRGB, 휘도(0.2126 r + 0.7152 g + 0.0722 b) 1
V3 kelvin_to_rgb(double kelvin);
// 휘도는 tonemap.hpp의 luminance를 쓴다

// 세기를 셰이더가 쓰는 값으로: 점·스포트·면광은 cd, 방향광은 lx, 하늘은 배수 그대로
double to_candela(LightType type, double intensity, LightUnit unit);
// 거꾸로: cd(또는 lx) 값을 그 단위로 (패널에서 단위를 바꿀 때 밝기를 그대로 둔다)
double from_candela(LightType type, double candela, LightUnit unit);

// 월드 광원 하나 (위치는 double)
struct Light {
  LightType type = LightType::Point;
  std::array<double, 3> position{0, 0, 0};
  V3 forward{0, -1, 0};  // 빛이 나가는 쪽 (노드의 -Y)
  V3 right{1, 0, 0};     // 사각 면광의 가로 쪽 (노드의 +X)
  V3 color{1, 1, 1};     // 선형, 색온도를 곱한 뒤
  double candela = 0;    // to_candela 결과 (방향광은 lx, 하늘은 배수)
  double range = 20;     // m
  double inner_deg = 30, outer_deg = 45;  // 스포트 원뿔 온각 (안쪽은 다 밝고 바깥으로 갈수록 어두워진다)
  double width = 1, height = 1;           // 면광 크기 (원판은 width가 지름)
  bool cast_shadow = false;
  int shadow_resolution = 1024;
  double shadow_distance = 100;
  bool street = false;  // 도시 가로등에서 온 것
};

// 셰이더 한 칸 (shaders/pbr.wgsl·material.wgsl의 Light와 같은 배치)
struct PackedLight {
  float pos[4];    // xyz 카메라 상대 위치, w 닿는 거리 (방향광은 0)
  float color[4];  // rgb 색 × 세기 × kLuxScale, w 종류
  float dir[4];    // xyz 빛이 나가는 쪽, w 바깥 원뿔 cos(반각)
  float shape[4];  // x 안쪽 원뿔 cos(반각), y 반 가로, z 반 세로, w 그림자 칸 번호(없으면 -1)
  float right[4];  // xyz 가로 쪽
};
static_assert(sizeof(PackedLight) == 80);

PackedLight pack_light(const Light& l, const std::array<double, 3>& camera);

// 이 카메라에서 얼마나 중요한가: 받는 밝기 크기 (세기 / 거리², 닿는 거리 밖이면 0, 방향광은 아주 크게)
double light_importance(const Light& l, const std::array<double, 3>& camera);
// 중요한 것부터 많아야 max개 (하늘은 빼고). 같은 중요도는 들어온 순서대로.
std::vector<size_t> select_lights(const std::vector<Light>& lights, const std::array<double, 3>& camera,
                                  size_t max = kMaxFrameLights);

// 점 p가 받는 조도(lx): 셰이더 식의 CPU 판 (기울기 없이 정면으로 받을 때, 거리 창 포함)
double illuminance_at(const Light& l, const std::array<double, 3>& p);

}  // namespace prism::gfx
