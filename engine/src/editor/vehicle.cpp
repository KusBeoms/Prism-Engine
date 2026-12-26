// 탈것. 규칙은 prism/editor/vehicle.hpp 머리말에 있다.
#include "prism/editor/vehicle.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace prism::editor {

using xf::cross;
using xf::dot;
using xf::length;
using xf::M3;
using xf::normalize;

void step_vehicle(Vehicle& v, phys::World& w, double dt, const VehicleCast& cast) {
  if (v.body < 0 || v.wheels.empty()) return;
  phys::Body& b = w.bodies[size_t(v.body)];
  if (!b.dynamic || b.off) return;
  const bool driven = std::abs(v.in_throttle) > 1e-3 || std::abs(v.in_steer) > 1e-3;
  if (b.sleeping && !driven) return;
  if (b.sleeping) w.wake(size_t(v.body));
  const DVec3 up = b.rot.col(1), ahead = b.rot.col(2) * -1;
  v.speed = dot(b.vel, ahead);
  // 꺾기: 빠를수록 덜
  const double most = v.steer / (1 + std::abs(v.speed) / std::max(0.1, v.steer_fade));
  const double want = -std::clamp(v.in_steer, -1.0, 1.0) * most, can = v.steer_rate * dt;
  v.turned += std::clamp(want - v.turned, -can, can);
  // 꺾이지 않는 바퀴들의 줄 위 한 점을 가운데로 모두가 돈다: 안쪽 바퀴가 더 꺾인다 (같은 각이면 두 바퀴가 서로 다툰다)
  double axle = 0, still = 0, reach_z = 0, steers = 0;
  for (const Wheel& k : v.wheels) (k.steer ? reach_z : axle) += k.at.z, (k.steer ? steers : still) += 1;
  axle = still > 0 ? axle / still : 0;
  const double base_l = steers > 0 ? std::max(0.2, std::abs(axle - reach_z / steers)) : 1;
  // 구동과 제동. 가는 쪽과 반대로 밟으면 먼저 선다
  double push = 0, stop = std::clamp(v.in_brake, 0.0, 1.0);
  const double t = std::clamp(v.in_throttle, -1.0, 1.0);
  if (t > 0 && v.speed < -0.5) stop = std::max(stop, t);
  else if (t < 0 && v.speed > 0.5) stop = std::max(stop, -t);
  else if (t != 0) {
    const double top = t > 0 ? v.max_speed : v.reverse, k = std::abs(v.speed) / std::max(0.1, top);
    push = t * v.accel * std::max(0.0, 1 - k * k);
  }
  const M3 inv = [&] {
    const DVec3 i = b.inv_inertia_local;
    const M3 d{{{i.x, 0, 0}, {0, i.y, 0}, {0, 0, i.z}}};
    return b.rot * d * b.rot.transposed();
  }();
  const double mass = 1 / b.inv_mass, share = mass / double(v.wheels.size());
  size_t drives = 0;
  for (const Wheel& k : v.wheels) drives += k.drive;
  const double g = std::max(0.1, length(w.gravity) * std::abs(b.gravity));

  struct Row {
    Wheel* k = nullptr;
    DVec3 arm, low, n, f, s, vg;  // low는 옆 힘을 주는 팔 (덜 기울게 올린 것)
    double mf = 0, ms = 0, limit = 0, jf = 0, js = 0, brake = 0, drive = 0;
  };
  static thread_local std::vector<Row> rows;
  rows.clear();
  const auto at = [&](DVec3 r) { return b.vel + cross(b.ang, r); };
  const auto give = [&](DVec3 r, DVec3 j) {
    b.vel = b.vel + j * b.inv_mass;
    b.ang = b.ang + inv * cross(r, j);
  };
  v.grounded = false;
  for (Wheel& k : v.wheels) {
    k.turn = k.steer && std::abs(v.turned) > 1e-6 ? std::atan((axle - k.at.z) / std::copysign(std::max(0.1, std::abs(k.at.x + base_l / std::tan(v.turned))), v.turned)) : 0;
    const DVec3 arm = b.rot * k.at;
    const double half = k.travel * 0.5;
    const DVec3 from = b.pos + arm + up * (half + 0.05);
    phys::RayHit hit;
    int ground = -2;
    const double reach = k.travel + 0.05 + k.radius;
    k.load = k.slip = 0;
    k.ground = -2;
    if (!cast(from, up * -1, reach, &hit, &ground) || dot(hit.normal, up) < 0.2) {
      k.lift = std::max(-half, k.lift - 2 * dt);  // 공중: 천천히 내려온다
      k.rate *= 1 - std::min(1.0, 0.5 * dt);
      if (k.drive && push != 0) k.rate += push / k.radius * dt * 2;
      if (stop > 0 || (k.handbrake && v.in_hand > 0)) k.rate = 0;
      k.spin = std::remainder(k.spin + k.rate * dt, 2 * std::numbers::pi);
      continue;
    }
    v.grounded = true;
    k.ground = ground;
    const double lift = half + 0.05 + k.radius - hit.t;
    k.lift = std::min(half, lift);
    Row r;
    r.k = &k;
    r.arm = hit.point - b.pos;
    r.n = hit.normal;
    if (ground >= 0) {
      const phys::Body& o = w.bodies[size_t(ground)];
      r.vg = o.vel + cross(o.ang, hit.point - o.pos);
    }
    // 서스펜션: lift가 0이면 제 몫의 무게를 든다. 끝까지 눌리면 훨씬 딱딱하다
    const double om = 2 * std::numbers::pi * k.hertz, stiff = share * om * om, c = 2 * k.damping * share * om;
    const double vn = dot(at(r.arm) - r.vg, r.n);
    double force = share * g + stiff * lift - c * vn;
    if (lift > half) force += stiff * 6 * (lift - half) - c * 2 * std::min(0.0, vn);
    force = std::clamp(force, 0.0, share * g * 12);
    k.load = force;
    give(r.arm, r.n * (force * dt));
    if (ground >= 0 && w.bodies[size_t(ground)].dynamic) {
      phys::Body& o = w.bodies[size_t(ground)];
      o.force = o.force - r.n * force;
      o.torque = o.torque - cross(hit.point - o.pos, r.n * force);
    }
    const double cs = std::cos(k.turn), sn = std::sin(k.turn);
    const DVec3 head = ahead * cs - b.rot.col(0) * sn;
    r.f = normalize(head - r.n * dot(head, r.n));
    r.s = cross(r.f, r.n);
    r.low = r.arm - up * (dot(r.arm, up) * (1 - v.roll));
    const auto eff = [&](DVec3 d) { return 1 / (b.inv_mass + dot(cross(inv * cross(r.low, d), r.low), d)); };
    r.mf = eff(r.f);
    r.ms = eff(r.s);
    r.limit = k.grip * force * dt;
    r.drive = k.drive && drives ? push * mass / double(drives) * dt : 0;
    r.brake = (stop * v.brake * share + (k.handbrake ? v.in_hand * 2 * v.brake * share : 0) + 0.15 * share) * dt;  // 끝은 구르는 저항
    rows.push_back(r);
  }
  // 옆과 앞뒤를 마찰원 안에서 함께. 바퀴끼리 나눠 갖도록 몇 번 돈다
  for (Row& r : rows) {
    const double j = std::clamp(r.drive, -r.limit, r.limit);
    r.jf = j;
    give(r.low, r.f * j);
  }
  for (int it = 0; it < 10; ++it)
    for (Row& r : rows) {
      const DVec3 vel = at(r.low) - r.vg;
      const double base = std::clamp(r.drive, -r.limit, r.limit);
      double jf = r.jf, js = r.js - dot(vel, r.s) * r.ms;
      if (r.drive == 0 || r.brake > 0.2 * share * dt) jf = base + std::clamp(r.jf - base - dot(vel, r.f) * r.mf, -r.brake, r.brake);
      const double l = std::hypot(jf, js);
      if (l > r.limit) jf *= r.limit / l, js *= r.limit / l;
      give(r.low, r.f * (jf - r.jf) + r.s * (js - r.js));
      r.jf = jf, r.js = js;
    }
  for (Row& r : rows) {
    Wheel& k = *r.k;
    const DVec3 vel = at(r.low) - r.vg;
    const double vf = dot(vel, r.f), vs = dot(vel, r.s);
    const bool spins = std::abs(r.drive) > r.limit * 1.05, locked = r.brake > r.limit * 0.98 && std::hypot(r.jf, r.js) > r.limit * 0.98;
    k.rate = locked ? 0 : vf / k.radius + (spins ? std::copysign(8.0 / k.radius, r.drive) : 0);
    k.slip = std::hypot(vs, locked ? vf : spins ? 8.0 : 0.0);
    k.spin = std::remainder(k.spin + k.rate * dt, 2 * std::numbers::pi);
  }
}

void vehicle_values(const Json& c, Vehicle* v) {
  v->accel = c.num("accel", 6);
  v->max_speed = c.num("max_speed", 140) / 3.6;
  v->reverse = c.num("reverse", 30) / 3.6;
  v->brake = c.num("brake", 10);
  v->steer = c.num("steer", 35) * xf::kDeg;
  v->steer_fade = c.num("steer_fade", 70) / 3.6;
  v->roll = c.num("roll", 0.25);
}
void wheel_values(const Json& c, Wheel* w) {
  w->radius = c.num("radius", 0.35);
  w->travel = c.num("travel", 0.25);
  w->hertz = c.num("spring", 1.8);
  w->damping = c.num("damping", 0.5);
  w->grip = c.num("grip", 1.2);
  w->steer = c.flag("steer", false);
  w->drive = c.flag("drive", true);
  w->handbrake = c.flag("handbrake", false);
}

const char* vehicle_schema() {
  return R"J({"type":"object","additionalProperties":false,"properties":{
    "accel":{"type":"number","minimum":0,"maximum":100,"default":6,"title":"가장 센 가속 (m/s²)"},
    "max_speed":{"type":"number","minimum":1,"maximum":1000,"default":140,"title":"가장 빠르게 (km/h)"},
    "reverse":{"type":"number","minimum":0,"maximum":1000,"default":30,"title":"뒤로 가장 빠르게 (km/h)"},
    "brake":{"type":"number","minimum":0,"maximum":100,"default":10,"title":"브레이크 (m/s²)"},
    "steer":{"type":"number","minimum":0,"maximum":80,"default":35,"title":"가장 크게 꺾는 각 (도)"},
    "steer_fade":{"type":"number","minimum":1,"maximum":1000,"default":70,"title":"꺾는 각이 절반이 되는 빠르기 (km/h)"},
    "roll":{"type":"number","minimum":0,"maximum":1,"default":0.25,"title":"옆 힘에 기우는 정도"},
    "enabled":{"type":"boolean","default":true,"title":"켜기"}}})J";
}
const char* wheel_schema() {
  return R"J({"type":"object","additionalProperties":false,"properties":{
    "radius":{"type":"number","exclusiveMinimum":0,"maximum":20,"default":0.35,"title":"반지름 (m)","x-unit":"length"},
    "travel":{"type":"number","exclusiveMinimum":0,"maximum":5,"default":0.25,"title":"위아래로 움직이는 폭 (m)","x-unit":"length"},
    "spring":{"type":"number","minimum":0.3,"maximum":6,"default":1.8,"title":"서스펜션 단단함 (Hz)"},
    "damping":{"type":"number","minimum":0,"maximum":2,"default":0.5,"title":"출렁임 줄이기 (1이면 안 출렁임)"},
    "grip":{"type":"number","minimum":0,"maximum":10,"default":1.2,"title":"접지력"},
    "steer":{"type":"boolean","default":false,"title":"꺾이는 바퀴"},
    "drive":{"type":"boolean","default":true,"title":"굴리는 바퀴"},
    "handbrake":{"type":"boolean","default":false,"title":"손 브레이크가 잡는 바퀴"}}})J";
}

}  // namespace prism::editor
