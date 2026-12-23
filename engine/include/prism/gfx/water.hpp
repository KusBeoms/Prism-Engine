// 물 (자연현상 7단계): 바다·호수·강·폭포가 함께 쓰는 값과 파도 식.
// 파도는 Gerstner 파도 12개의 합이다. 파장과 방향은 정해져 있고 바람은 파도마다 높이만 바꾼다
// (바람이 바뀌어도 수면이 튀지 않는다). CPU의 water_height와 GPU의 수면(shaders/water.wgsl)이 같은 식을 쓴다:
// 셰이더는 카메라 상대 좌표에 water_phase가 접어 준 위상을 더해 먼 곳에서도 f32로 떨리지 않는다.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace prism::gfx {

enum class WaterKind : int { Ocean = 0, Lake = 1, River = 2, Waterfall = 3 };
inline constexpr std::array<std::string_view, 4> kWaterKindNames{"ocean", "lake", "river", "waterfall"};

struct WaterParams {
  WaterKind kind = WaterKind::Lake;
  std::array<double, 3> color{0.04, 0.16, 0.14};  // 깊은 물 색 (안에서 흩어져 나오는 빛, 선형)
  double clarity = 6;        // 보이는 깊이 (m): 빛이 이만큼 들어가면 5%로 준다
  double waves = 1;          // 파도 높이 배율 (바람이 정한 높이에 곱한다)
  double choppiness = 0.6;   // 0..1 파도 꼭대기가 뾰족한 정도
  double foam = 0.5;         // 0..1 거품 (파도 꼭대기, 얕은 곳, 흐름)
  double flow_speed = 0;     // 흐름 빠르기 (m/s, 노드 -Z 쪽). 강·폭포
  double roughness = 0.04;   // 수면 거칠기 (작을수록 해 반짝임이 날카롭다)
};

// 미리 설정: ocean 맑은 바다, lake 녹색 호수, river 흙탕 강, waterfall 폭포 (흰 물살)
bool water_preset(std::string_view name, WaterParams& out);
std::span<const std::string_view> water_preset_names();

inline constexpr int kWaterWaves = 12;
inline constexpr double kWaterGravity = 9.81;

struct WaterWave {
  double dir_x = 1, dir_z = 0;  // 나아가는 쪽 (단위 벡터)
  double k = 1;                 // 파수 2π/파장 (1/m)
  double amp = 0;               // 높이 진폭 (m)
  double omega = 1;             // 각진동수 √(g k) (1/s)
  double phase0 = 0;            // 처음 위상
  double q = 0;                 // 가로 밀림 (Gerstner 뾰족함, q·k·amp ≤ 1/파도 수)
};

struct WaterWaves {
  std::array<WaterWave, kWaterWaves> w{};
  double significant_height = 0;  // 유의 파고 어림 (m, 파도 높이 합의 2배 아님: 4·√(Σ amp²/2))
};

// 바람(m/s, 불어 가는 쪽 엔진 방위 도)과 물 값으로 파도 묶음을 만든다. 같은 값이면 늘 같다.
// 바다는 바람이 정한 높이 그대로, 호수는 짧은 파도만 작게, 강·폭포는 거의 잔잔하다 (흐름 무늬는 셰이더 법선)
WaterWaves water_waves(const WaterParams& p, double wind_speed, double wind_direction_deg, uint32_t seed = 1);
// 시각 t(초)에 원래 자리 (x0, z0)가 옮겨 간 양 (x, 높이, z). 수면 기준 높이 0
std::array<double, 3> water_displacement(const WaterWaves& waves, double x0, double z0, double t);
// 자리 (x, z)의 수면 높이 (수면 기준, m): 가로 밀림을 되짚어 그 자리에 온 점을 찾는다
double water_height(const WaterWaves& waves, double x, double z, double t);
// 파도 하나의 위상 k·(D·o) − ω·t + φ를 [0, 2π)로 접은 값. 셰이더는 k·(D·카메라 상대 자리) + 이것을 쓴다
double water_phase(const WaterWave& w, double ox, double oz, double t);

// 곡선 강: 점을 이은 가운데 선을 고른 간격으로 자른 띠. 물은 첫 점에서 끝 점 쪽으로 흐른다.
// 화면 격자, 수면 높이, 광선 추적 BVH가 모두 이 줄들을 쓴다. 좌표는 받은 점과 같은 공간이다
inline constexpr int kWaterStripRows = 16384;  // 줄 수 한계 (아주 긴 강은 간격이 넓어진다)
struct WaterStripRow {
  std::array<double, 3> p{0, 0, 0};       // 가운데 선
  std::array<double, 2> right{1, 0};      // 흐름 오른쪽 (수평 단위 벡터, x·z)
  std::array<double, 3> flow{0, 0, -1};   // 흐르는 쪽 (단위 벡터, 기울기 포함)
  double along = 0;                       // 첫 점부터의 길이 (m)
  // 왼쪽·오른쪽으로 뻗는 길이 (m). 보통 폭의 절반이고, 급하게 꺾인 안쪽은 옆 줄과 만나는 데서 멈춘다 (띠가 겹치지 않게)
  double left = 0, reach = 0;
  bool operator==(const WaterStripRow&) const = default;
};
struct WaterStrip {
  std::vector<WaterStripRow> rows;
  double width = 8, length = 0;
  bool closed = false;
  std::array<double, 2> lo{0, 0}, hi{0, 0};  // 띠를 감싸는 x·z 상자
  bool operator==(const WaterStrip&) const = default;
};
// 점이 둘보다 적거나 길이가 없으면 nullptr
std::shared_ptr<const WaterStrip> water_strip(std::span<const std::array<double, 3>> points, double width, bool closed);
// 띠 토막(줄 r0..r1, 줄마다 정점 nx + 1개)의 세모 인덱스. skip(1, 2, 4, 8)이 LOD: 안쪽 줄은 그만큼 성기게, 두 끝 줄은 늘
// 모든 정점을 써서 LOD가 다른 옆 토막과 틈이 생기지 않는다. out 뒤에 붙이고 붙인 수를 돌려준다
size_t water_strip_indices(int r0, int r1, int nx, int skip, std::vector<uint32_t>& out);
// (x, z)가 띠 안이면 그 자리의 파도 없는 수면 높이
std::optional<double> water_strip_at(const WaterStrip& s, double x, double z);
// 물결이 만드는 면 기울기 어림 (제곱 평균의 제곱근, 광선 추적의 물 법선이 쓴다)
double water_slope(const WaterWaves& waves);

}  // namespace prism::gfx
