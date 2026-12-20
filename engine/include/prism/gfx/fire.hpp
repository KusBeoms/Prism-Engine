// 불 번짐 (자연현상 9단계): 칸 격자 위에서 타는 상태가 바람·젖음을 따라 번진다. GPU를 쓰지 않는 결정적 계산이라
// 에디터·게임·시험이 같이 쓴다. 칸은 셋 중 하나다: 탈 것(0), 타는 중(1), 다 탐(2).
//   - 타는 칸은 burn_time초 뒤 다 탄다.
//   - 타는 칸은 1초에 spread 몫의 확률로 이웃 8칸에 옮긴다. 바람이 부는 쪽 이웃은 더 잘, 반대쪽은 덜 옮는다.
//   - 젖음이 옮는 확률을 줄이고, 비(내리는 것 세기)가 타는 칸을 끈다.
// 확률은 씨앗·걸음 번호·칸으로 만든 해시라 같은 입력이면 같은 결과다.
#pragma once

#include <cstdint>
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

}  // namespace prism::gfx
