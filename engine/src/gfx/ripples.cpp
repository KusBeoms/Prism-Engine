#include "prism/gfx/ripples.hpp"

#include <algorithm>
#include <cmath>

namespace prism::gfx {

void Ripples::add(RipplePush p) {
  p.serial = next_++;
  pushes_.push_back(p);
  while (pushes_.size() > 512) pushes_.pop_front();
}

RippleEntry Ripples::move(RippleWalker& w, const RippleBody& b, double water, double time, double dt) {
  RippleEntry e;
  float push = 0;
  if (!std::isnan(water)) {
    const double depth = std::min(water - (b.center.y - b.half_height), 2 * b.half_height);  // 잠긴 깊이
    // 수면 밑으로 깊이 들어가면 물결이 일지 않는다
    const double under = std::max(0.0, water - (b.center.y + b.half_height)) / std::max(0.2, double(std::min(b.half_length, b.half_width)));
    // 좁은 것(사람)은 물이 옆으로 비켜 덜 솟는다
    const double most = std::min(0.8, 0.9 * double(std::min(b.half_length, b.half_width)));
    if (depth > 0) push = float(std::min(depth, most) * 1.2 * std::clamp(b.strength, 0.0, 4.0) * std::exp(-under));
    if (push < 1e-3f) push = 0;
  }
  const DVec3 d{b.center.x - w.last.x, b.center.y - w.last.y, b.center.z - w.last.z};
  const double dist = std::hypot(d.x, d.z);
  const bool jumped = !w.seen_before || dist > std::max(4.0, 60 * dt);  // 처음이거나 순간이동
  if (jumped) {
    // 물 위에 이미 떠 있던 것은 물결 없이 시작한다
  } else if ((push > 0 || w.push > 0) && (dist > 1e-3 || std::abs(push - w.push) > 2e-3f)) {
    RipplePush p;
    p.time = time;
    p.from = w.last;
    p.to = b.center;
    p.dir_x = b.dir_x;
    p.dir_z = b.dir_z;
    p.half_length = b.half_length;
    p.half_width = b.half_width;
    p.push_from = w.push;
    p.push_to = push;
    const double speed = dt > 0 ? std::sqrt(dist * dist + d.y * d.y) / dt : 0;
    p.foam = push > 0 ? float(std::clamp((speed - 0.6) / 4, 0.0, 1.0) * std::clamp(b.foam, 0.0, 1.0)) : 0.0f;
    add(p);
    if (w.push <= 0 && push > 0 && dt > 0 && -d.y / dt > 0.5) {
      e = {true, -d.y / dt};
      // 튄 자리에 패였다 되돌아오는 고리
      splash({b.center.x, water, b.center.z}, 1.3 * std::max(b.half_length, b.half_width), std::min(0.8, 0.1 * e.speed) * std::clamp(b.strength, 0.0, 4.0), time);
    }
  } else if (push > 0 || w.push > 0) {
    return e;  // 거의 서 있다: 앞 자리를 그대로 두어 느린 움직임도 쌓이게 한다
  }
  w.seen_before = true;
  w.last = b.center;
  w.push = push;
  return e;
}

void Ripples::splash(const DVec3& at, double radius, double height, double time) {
  RipplePush p;
  p.time = time;
  p.from = p.to = at;
  p.half_length = p.half_width = float(std::clamp(radius, 0.05, 20.0));
  p.push_from = float(std::clamp(height, 0.0, 2.0));
  p.foam = float(std::clamp(height * 2, 0.0, 1.0));
  add(p);
}

void Ripples::forget(double time) {
  while (!pushes_.empty() && (time - pushes_.front().time > 1.5 || pushes_.front().time > time + 1)) pushes_.pop_front();
}

}  // namespace prism::gfx
