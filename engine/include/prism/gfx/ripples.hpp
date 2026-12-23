// 물결 (자연현상 7단계): 물을 지나는 것이 미는 물. 여기는 무엇이 어디를 얼마나 미는지만 셈하고(GPU를 쓰지 않는다),
// 파동은 shaders/ripples.wgsl이 카메라 둘레 격자에서 푼다.
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>

#include "prism/math.hpp"

namespace prism::gfx {

inline constexpr double kRippleStep = 1.0 / 60;   // 격자 한 걸음 (초)
inline constexpr double kRippleSpeed = 2.5;       // 파동 빠르기 (m/s, 파장 4 m쯤의 깊은 물 물결)
inline constexpr double kRippleRest = 20;         // 미는 것이 없으면 이 뒤에 셈을 멈춘다 (초)
inline constexpr int kMaxRipplePushes = 32;       // 한 걸음에 넣는 것 (많아야)

// 물을 민 것 하나: 있던 자리의 물은 돌아오고(−push_from) 새 자리의 물은 밀려난다(+push_to)
struct RipplePush {
  uint64_t serial = 0;
  double time = 0;             // 장면 초
  DVec3 from, to;              // 가운데 (수면 위)
  float dir_x = 0, dir_z = 1;  // 앞뒤 쪽 (단위)
  float half_length = 0.5f, half_width = 0.5f;  // m
  float push_from = 0, push_to = 0;             // 밀린 물 높이 (m)
  float foam = 0;                               // 남기는 거품 0..1
};

// 물에 닿는 것의 이번 모습
struct RippleBody {
  DVec3 center;                // 상자 가운데
  double half_height = 0.5;
  float dir_x = 0, dir_z = 1, half_length = 0.5f, half_width = 0.5f;
  double strength = 1, foam = 1;
};
struct RippleWalker {
  bool seen_before = false;
  DVec3 last;                  // 앞 걸음의 상자 가운데
  float push = 0;              // 앞 걸음에 밀고 있던 물
  uint64_t seen = 0;
};
// 물로 떨어진 때 (물에 빠지는 소리가 쓴다)
struct RippleEntry {
  bool fell = false;
  double speed = 0;            // 수면에 닿은 빠르기 (m/s)
};

class Ripples {
public:
  // water: 그 자리 수면 높이 (물이 없으면 NaN). 앞 걸음보다 움직였거나 잠긴 깊이가 바뀌었으면 민 것을 남긴다
  RippleEntry move(RippleWalker& w, const RippleBody& body, double water, double time, double dt);
  // 자리에 물결 고리 하나 (height m만큼 눌렀다 놓는다)
  void splash(const DVec3& at, double radius, double height, double time);
  void clear() { pushes_.clear(); }
  void forget(double time);    // 오래된 것을 버린다
  const std::deque<RipplePush>& pushes() const { return pushes_; }

private:
  void add(RipplePush p);
  std::deque<RipplePush> pushes_;
  uint64_t next_ = 1;
};

}  // namespace prism::gfx
