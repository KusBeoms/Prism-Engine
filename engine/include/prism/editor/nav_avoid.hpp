// 걷는 것끼리 서로 피하기 (바닥 평면). 저마다 앞으로 몇 초 동안 부딪히지 않을 속도의 반평면을 이웃마다 하나씩 세우고,
// 그 안에서 바라는 속도에 가장 가까운 것을 고른다 (ORCA, van den Berg 외 2011의 방법을 새로 썼다).
#pragma once

#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace prism::editor::nav {

struct Mover {
  double x = 0, y = 0, z = 0;    // 발
  double vx = 0, vz = 0;         // 지금 빠르기
  double wx = 0, wz = 0;         // 바라는 빠르기
  double radius = 0.35, height = 1.75, max_speed = 4;
  uint8_t walls = 0;             // 막힌 쪽 (비트 k는 45°·k: 0 +x, 2 +z). 그리로는 길이 가리키는 만큼(gx, gz)만 간다
  double gx = 0, gz = 0;
  bool yields = true;            // 아니면 남이 다 비킨다 (사람이 모는 캐릭터)
  double ox = 0, oz = 0;         // 답
};

class Avoider {
 public:
  // ahead초 앞까지 본다. 메모리는 다시 쓴다
  void solve(std::span<Mover> list, double ahead = 1.5);

 private:
  struct Line {
    double px, pz, dx, dz;  // 왼쪽이 되는 쪽
  };
  bool along(size_t i, double r, double wx, double wz, bool direction, double& x, double& z) const;
  size_t inside(double r, double wx, double wz, bool direction, double& x, double& z) const;
  void least(size_t begin, double r, double& x, double& z);
  std::vector<std::pair<uint64_t, uint32_t>> grid_;
  std::vector<std::pair<double, uint32_t>> near_;
  std::vector<Line> lines_, all_;
};

}  // namespace prism::editor::nav
