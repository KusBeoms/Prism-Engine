// 탈것: 몸체 하나와 바퀴들. 바퀴는 몸체가 아니라 아래로 쏘는 광선이다. 닿은 바퀴마다 서스펜션 힘을 주고,
// 옆으로 미끄러지는 것과 구동·제동을 마찰원(누르는 힘 × 접지력) 안에서 함께 푼다. 고정 단계마다 World::step 앞에서 부른다.
// 앞은 몸체의 -z, 위는 +y다.
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "prism/editor/physics.hpp"
#include "prism/editor/scene.hpp"

namespace prism::editor {

struct Wheel {
  NodeId node = 0;
  DVec3 at{0, 0, 0};       // 짐을 실은 채 서 있을 때의 바퀴 가운데 (몸체 가운데 기준, 몸체 축)
  double radius = 0.35, travel = 0.25;
  double hertz = 1.8, damping = 0.5;  // 서스펜션: 출렁이는 빠르기(Hz)와 잦아드는 정도(1이면 안 출렁임)
  double grip = 1.2;
  bool steer = false, drive = true, handbrake = false;
  // 풀이가 채운다
  double lift = 0;         // at에서 위로 밀려 올라간 만큼 (m)
  double spin = 0, turn = 0;  // 굴러간 각, 꺾은 각 (rad)
  double rate = 0;         // 도는 빠르기 (rad/s)
  double load = 0, slip = 0;  // 누르는 힘 (N), 땅에 대해 미끄러지는 빠르기 (m/s)
  int ground = -2;         // 밟은 몸체 번호, -1 땅, -2 공중
};

struct Vehicle {
  int body = -1;
  double accel = 6, max_speed = 40, reverse = 10, brake = 10;  // m/s², m/s
  double steer = 0.6, steer_fade = 20, steer_rate = 4;         // 가장 크게 꺾는 각(rad), 절반만 꺾게 되는 빠르기(m/s), 꺾는 빠르기(rad/s)
  double roll = 0.25;  // 옆 힘이 몸체를 기울이는 정도 (0이면 안 기울고 1이면 그대로)
  std::vector<Wheel> wheels;
  // 조종: throttle -1~1 (음수는 먼저 멈추고 뒤로), steer -1(왼쪽)~1(오른쪽), 나머지는 0~1
  double in_throttle = 0, in_steer = 0, in_brake = 0, in_hand = 0;
  double turned = 0;   // 지금 꺾은 각 (rad, 왼쪽이 +)
  double speed = 0;    // 앞으로 가는 빠르기 (m/s)
  bool grounded = false;
};

// 광선: 맞은 몸체 번호(땅이면 -1)를 준다. 탈것 자신은 지나가야 한다
using VehicleCast = std::function<bool(DVec3 from, DVec3 dir, double max, phys::RayHit* hit, int* body)>;
void step_vehicle(Vehicle& v, phys::World& w, double dt, const VehicleCast& cast);

const char* vehicle_schema();
const char* wheel_schema();
void vehicle_values(const Json& comp, Vehicle* v);
void wheel_values(const Json& comp, Wheel* w);

}  // namespace prism::editor
