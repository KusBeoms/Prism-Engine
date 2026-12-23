// 불 번짐 (자연현상 9단계): 칸 격자 위에서 타는 상태가 바람·젖음을 따라 번진다. GPU를 쓰지 않는 결정적 계산이라
// 에디터·게임·시험이 같이 쓴다. 칸은 셋 중 하나다: 탈 것(0), 타는 중(1), 다 탐(2).
//   - 타는 칸은 burn_time초 뒤 다 탄다.
//   - 타는 칸은 1초에 spread 몫의 확률로 이웃 8칸에 옮긴다. 바람이 부는 쪽 이웃은 더 잘, 반대쪽은 덜 옮는다.
//   - 젖음이 옮는 확률을 줄이고, 비(내리는 것 세기)가 타는 칸을 끈다.
// 확률은 씨앗·걸음 번호·칸으로 만든 해시라 같은 입력이면 같은 결과다.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace prism::gfx {

struct FireParams {
  double burn_time = 40;    // 칸 하나가 타는 시간 (초)
  double spread = 0.3;      // 1초에 이웃으로 옮을 확률 (바람 없이, 마른 땅)
  double wind_factor = 1;   // 바람이 번짐을 미는 정도 (0 바람 무시)
};

struct FireStep {
  int burning = 0, burnt = 0;        // 걸음 뒤 타는 칸·다 탄 칸 수
  int ignited = 0, extinguished = 0; // 이번 걸음에 새로 붙은·꺼진 칸
  std::vector<int> newly_burnt;      // 이번 걸음에 다 탄 칸 번호 (그을음 자국을 남긴다)
};

class FireGrid {
public:
  enum : uint8_t { kFuel = 0, kBurning = 1, kBurnt = 2 };
  void reset(int nx, int nz);
  int nx() const { return nx_; }
  int nz() const { return nz_; }
  uint8_t state(int x, int z) const { return state_[size_t(z * nx_ + x)]; }
  // 칸에 불을 붙인다 (탈 것일 때만). 붙였으면 참
  bool ignite(int x, int z);
  // 타는 칸을 모두 끈다 (탈 것으로 돌아간다)
  void extinguish();
  // dt초 걷는다. wind_x·wind_z는 격자 축(칸 x·z 쪽)으로 본 바람 (m/s), wetness 0..1, rain 0..1
  FireStep step(double dt, const FireParams& p, double wind_x, double wind_z, double wetness, double rain, uint32_t seed);
  int count(uint8_t s) const;
  uint64_t steps() const { return steps_; }

private:
  int nx_ = 0, nz_ = 0;
  std::vector<uint8_t> state_;
  std::vector<float> timer_;
  uint64_t steps_ = 0;
};

// 메시·건물 겉면을 타고 번지는 불: 겉면에 고르게 뿌린 점마다 상태를 두고, 가까운 점끼리 옮는다.
// 불길은 위로 솟으므로 위쪽 이웃에 더 잘, 아래쪽에 덜 옮는다. 확률은 FireGrid처럼 해시라 결정적이다.
struct FirePoint {
  std::array<double, 3> p{};           // 자리 (만든 쪽 좌표, 미터)
  std::array<double, 3> n{0, 1, 0};    // 겉면 법선
};

// 세모꼴 목록(꼭짓점 셋씩)에 spacing 간격으로 점을 뿌린다. 칸(한 변 spacing)마다 하나, 많아야 limit개
// (넘치면 간격을 넓힌다. 쓴 간격을 spacing에 돌려준다)
std::vector<FirePoint> fire_surface_points(std::span<const std::array<double, 3>> triangles, double& spacing, size_t limit);

class FireSurface {
public:
  void reset(std::vector<FirePoint> points, double spacing);
  size_t size() const { return points_.size(); }
  double spacing() const { return spacing_; }
  const FirePoint& point(size_t i) const { return points_[i]; }
  uint8_t state(size_t i) const { return state_[i]; }
  bool ignite(size_t i);
  void extinguish();
  int count(uint8_t s) const;
  // 한 걸음. wind는 점과 같은 좌표 축의 바람(m/s), up은 그 좌표의 위쪽(단위)
  FireStep step(double dt, const FireParams& p, const std::array<double, 3>& wind, const std::array<double, 3>& up,
                double wetness, double rain, uint32_t seed);
  // 바깥 불(자리 at, 닿는 거리 reach)에서 옮아 붙는다. 새로 붙은 수
  int catch_from(const std::array<double, 3>& at, double reach, double dt, const FireParams& p, const std::array<double, 3>& wind,
                 const std::array<double, 3>& up, double wetness, uint32_t seed);

private:
  std::vector<FirePoint> points_;
  std::vector<std::vector<uint16_t>> near_;
  std::vector<uint8_t> state_;
  std::vector<float> timer_;
  double spacing_ = 1;
  uint64_t steps_ = 0, catches_ = 0;
};

}  // namespace prism::gfx
