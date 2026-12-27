// 관절: 답을 아는 장면으로 본다 (진자의 주기, 한계, 모터, 스프링이 늘어난 길이, 사슬, 끊어짐, 함께 잠들기).
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <vector>

#include "check.hpp"
#include "prism/editor/physics.hpp"

using prism::DVec3;
namespace phys = prism::editor::phys;
namespace xf = prism::xf;

namespace {

constexpr double kDt = 1.0 / 60, kPi = std::numbers::pi;

int box(phys::World& w, DVec3 pos, DVec3 half, double mass = 1) {
  phys::Body b;
  b.pos = pos;
  b.dynamic = mass > 0;
  b.mass = mass;
  b.col.half = half;
  w.bodies.push_back(b);
  return int(w.bodies.size()) - 1;
}
// 틀의 x축을 축으로
xf::M3 frame(DVec3 x) {
  x = xf::normalize(x);
  const DVec3 y = xf::normalize(xf::cross(std::abs(x.y) < 0.9 ? DVec3{0, 1, 0} : DVec3{1, 0, 0}, x)), z = xf::cross(x, y);
  return {{{x.x, y.x, z.x}, {x.y, y.y, z.y}, {x.z, y.z, z.z}}};
}
phys::Joint& join(phys::World& w, phys::JointType type, int a, int b, DVec3 at, DVec3 axis = {1, 0, 0}) {
  phys::Joint j;
  j.type = type;
  j.a = a;
  j.b = b;
  phys::attach(j, &w.bodies[size_t(a)], b < 0 ? nullptr : &w.bodies[size_t(b)], at, frame(axis));
  w.joints.push_back(j);
  return w.joints.back();
}
double gap(const phys::World& w, const phys::Joint& j) {
  const phys::Body& a = w.bodies[size_t(j.a)];
  const DVec3 pa = a.pos + a.rot * j.at_a, pb = j.b < 0 ? j.at_b : w.bodies[size_t(j.b)].pos + w.bodies[size_t(j.b)].rot * j.at_b;
  return xf::length(pa - pb);
}
bool near(double a, double b, double eps) { return std::abs(a - b) <= eps; }

}  // namespace

TEST_CASE("관절: 경첩 진자의 주기가 이론과 맞고 축을 벗어나지 않는다") {
  phys::World w;
  w.has_ground = false;
  const int a = box(w, {0, 9, 0}, {0.05, 1, 0.05});  // 위끝에 매단 2 m 막대
  auto& j = join(w, phys::JointType::Hinge, a, -1, {0, 10, 0}, {0, 0, 1});
  w.prepare();
  w.bodies[0].ang = {0, 0, 0.6};
  w.bodies[0].vel = {0.6, 0, 0};
  double last = 0, t = 0;
  std::vector<double> cross;
  for (int i = 0; i < 800; ++i) {
    w.step(kDt);
    t += kDt;
    if (last < 0 && j.value >= 0) cross.push_back(t);
    last = j.value;
    CHECK(gap(w, j) < 0.003);
    CHECK(std::abs(w.bodies[0].pos.z) < 1e-6);
  }
  CHECK(cross.size() > 4);
  const double inertia = 1.0 / 12 * (4 + 0.01) + 1, period = 2 * kPi * std::sqrt(inertia / 9.81);  // 물리 진자
  CHECK(near((cross.back() - cross.front()) / double(cross.size() - 1), period, period * 0.02));
}

TEST_CASE("관절: 경첩의 한계에서 멈추고, 모터는 정한 빠르기로 돌고 힘이 모자라면 못 든다") {
  phys::World w;
  w.has_ground = false;
  const int door = box(w, {1, 5, 0}, {1, 0.5, 0.05}, 5);
  auto& j = join(w, phys::JointType::Hinge, door, -1, {0, 5, 0}, {0, 0, 1});
  j.limited = true, j.lo = -0.5, j.hi = 0.3;
  w.prepare();
  double low = 0;
  for (int i = 0; i < 600; ++i) w.step(kDt), low = std::min(low, j.value);
  CHECK(low > -0.53);
  CHECK(near(j.value, -0.5, 0.01));  // 제 무게로 아래 한계에 걸린다
  CHECK(near(std::atan2(w.bodies[0].rot.m[1][0], w.bodies[0].rot.m[0][0]), -0.5, 0.01));
  // 드는 데 5·9.81·1 = 49 N·m가 든다
  j.motor = 2, j.motor_max = 30;
  for (int i = 0; i < 300; ++i) w.step(kDt);
  CHECK(j.value < -0.45);
  j.motor_max = 200;
  for (int i = 0; i < 300; ++i) w.step(kDt);
  CHECK(near(j.value, 0.3, 0.01));
  j.limited = false;
  for (int i = 0; i < 300; ++i) w.step(kDt);
  CHECK(near(j.speed, 2, 0.05));
  CHECK(j.value > 2 * kPi);  // 한 바퀴를 넘겨 센다
}

TEST_CASE("관절: 고정은 한 몸처럼, 미끄럼은 축으로만, 스프링은 무게만큼 늘어난다") {
  phys::World w;
  w.has_ground = false;
  // 고정: 벽에 붙인 선반
  const int shelf = box(w, {1, 5, 0}, {1, 0.1, 0.5}, 10);
  const size_t fixed = 0, slide = 1, spring = 2;
  join(w, phys::JointType::Fixed, shelf, -1, {0, 5, 0});
  // 미끄럼: 45도 레일
  const int cart = box(w, {10, 5, 0}, {0.3, 0.3, 0.3}, 2);
  auto& s = join(w, phys::JointType::Slider, cart, -1, {10, 5, 0}, {1, -1, 0});
  s.limited = true, s.lo = 0, s.hi = 3;
  // 스프링: 2 kg, 200 N/m이면 0.0981 m
  const int bob = box(w, {20, 4, 0}, {0.2, 0.2, 0.2}, 2);
  phys::Joint k;
  k.type = phys::JointType::Spring;
  k.a = bob;
  k.at_a = {0, 0, 0};
  k.at_b = {20, 5, 0};
  k.rest = 1, k.stiffness = 200, k.damping = 4;
  w.joints.push_back(k);
  w.prepare();
  w.bodies[size_t(cart)].ang = {3, 3, 3};
  for (int i = 0; i < 600; ++i) {
    w.step(kDt);
    CHECK(gap(w, w.joints[fixed]) < 0.01);
    const DVec3 p = w.bodies[size_t(cart)].pos;
    CHECK(std::abs((p.x - 10) + (p.y - 5)) < 0.01);  // 레일 위
    CHECK(std::abs(p.z) < 0.01);
  }
  CHECK(near(w.bodies[size_t(shelf)].pos.y, 5, 0.01));
  CHECK(near(w.joints[slide].value, 3, 0.01));
  CHECK(w.bodies[size_t(cart)].rot.m[0][0] > 0.9999);
  CHECK(near(w.joints[spring].value, 1 + 2 * 9.81 / 200, 0.002));
}

TEST_CASE("관절: 10마디 사슬 끝에 무거운 추, 공 관절의 벌어짐, 이은 둘은 부딪히지 않는다") {
  phys::World w;
  w.has_ground = false;
  int last = -1;
  for (int i = 0; i < 10; ++i) {
    const int link = box(w, {0.25 + i * 0.5, 10, 0}, {0.27, 0.05, 0.05}, 0.5);  // 이웃과 겹치게
    join(w, phys::JointType::Ball, link, last, {i * 0.5, 10, 0});
    last = link;
  }
  const int ball = box(w, {5.3, 10, 0}, {0.3, 0.3, 0.3}, 10);
  join(w, phys::JointType::Ball, ball, last, {5, 10, 0});
  w.prepare();
  double worst = 0;
  double low = 1e9;
  for (int i = 0; i < 900; ++i) {
    w.step(kDt);
    low = std::min(low, w.bodies[size_t(ball)].pos.y);
    for (const auto& j : w.joints) worst = std::max(worst, gap(w, j));
    for (const auto& b : w.bodies) CHECK(std::isfinite(b.pos.y));
  }
  std::printf("  사슬: 이음매가 가장 벌어진 때 %.1f mm, 추가 가장 낮은 때 %.2f m\n", worst * 1000, low);
  CHECK(worst < 0.03);
  CHECK(w.contacts.empty());
  CHECK(near(low, 4.7, 0.2));  // 사슬 길이만큼 내려온다

  phys::World c;  // 벌어짐 한계: 위로 세운 막대가 30도까지만 눕는다
  c.has_ground = false;
  const int rod = box(c, {0, 6, 0}, {0.05, 1, 0.05});
  auto& j = join(c, phys::JointType::Ball, rod, -1, {0, 5, 0}, {0, 1, 0});
  j.limited = true, j.hi = 30 * kPi / 180, j.twist = 0.2;
  c.prepare();
  c.bodies[0].ang = {0.3, 5, 0.2};
  double open = 0;
  for (int i = 0; i < 900; ++i) c.step(kDt), open = std::max(open, j.value);
  CHECK(open < 32 * kPi / 180);
  CHECK(near(j.value, 30 * kPi / 180, 0.02));
}

TEST_CASE("관절: 힘을 넘으면 끊어지고, 이어진 것은 함께 자고 함께 깬다") {
  phys::World w;
  const int a = box(w, {0, 0.5, 0}, {0.5, 0.5, 0.5}), b = box(w, {1.2, 0.5, 0}, {0.5, 0.5, 0.5});
  join(w, phys::JointType::Hinge, a, b, {0.6, 0.5, 0}, {0, 0, 1});
  const int lone = box(w, {9, 5, 0}, {0.5, 0.5, 0.5}, 10);
  auto& weak = join(w, phys::JointType::Fixed, lone, -1, {9, 5.5, 0});
  weak.break_force = 150;  // 가만히 매달면 98 N
  w.prepare();
  for (int i = 0; i < 240; ++i) w.step(kDt);
  CHECK(w.bodies[size_t(a)].sleeping);
  CHECK(w.bodies[size_t(b)].sleeping);
  CHECK(!weak.broken);
  CHECK(near(weak.force, 98.1, 5) || w.bodies[size_t(lone)].sleeping);
  w.bodies[size_t(b)].force = {0, 600, 0};
  w.step(kDt);
  w.step(kDt);
  CHECK(!w.bodies[size_t(a)].sleeping);
  w.wake(size_t(lone));
  w.bodies[size_t(lone)].force = {0, -100, 0};
  w.step(kDt);
  CHECK(weak.broken);
  for (int i = 0; i < 120; ++i) w.step(kDt);
  CHECK(near(w.bodies[size_t(lone)].pos.y, 0.5, 0.05));
}

TEST_CASE("관절: 200개를 푸는 한 단계의 비용") {
  phys::World w;
  for (int c = 0; c < 20; ++c) {
    int last = -1;
    for (int i = 0; i < 10; ++i) {
      const int link = box(w, {0.25 + i * 0.5, 10, c * 2.0}, {0.2, 0.05, 0.05}, 0.5);
      join(w, phys::JointType::Ball, link, last, {i * 0.5, 10, c * 2.0});
      last = link;
    }
  }
  w.prepare();
  std::vector<double> ms;
  for (int i = 0; i < 300; ++i) {
    const auto t = std::chrono::steady_clock::now();
    w.step(kDt);
    ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count());
  }
  std::sort(ms.begin(), ms.end());
  std::printf("  공 관절 200개: 한 단계 가운데값 %.2f ms, 95%% %.2f ms\n", ms[150], ms[285]);
  // 시간은 기계마다 달라 적기만 한다 (느린 CI와 메모리 검사 빌드에서는 수십 배). 사슬이 끊기지 않고 매달려 있는지만 본다
  for (int c = 0; c < 20; ++c) {
    const DVec3 end = w.bodies[size_t(c * 10 + 9)].pos;
    CHECK(prism::xf::length(end - DVec3{0, 10, c * 2.0}) < 5.0);
  }
}

TEST_CASE("관절: 쓰러진 뼈대는 기어 다니지 않고 곧 멈춘다") {
  struct Part {
    int up;
    DVec3 at, mid, size;
  };
  const Part parts[] = {{-1, {0, 1, 0}, {0, 0.05, 0}, {0.34, 0.24, 0.22}},     {0, {0, 0.2, 0}, {0, 0.2, 0}, {0.4, 0.38, 0.24}},       {1, {0, 0.45, 0}, {0, 0.12, 0}, {0.2, 0.26, 0.22}},
                        {1, {-0.24, 0.34, 0}, {0, -0.15, 0}, {0.1, 0.28, 0.1}}, {3, {0, -0.3, 0}, {0, -0.15, 0}, {0.09, 0.28, 0.09}},  {1, {0.24, 0.34, 0}, {0, -0.15, 0}, {0.1, 0.28, 0.1}},
                        {5, {0, -0.3, 0}, {0, -0.15, 0}, {0.09, 0.28, 0.09}},  {0, {-0.1, -0.08, 0}, {0, -0.22, 0}, {0.15, 0.42, 0.15}}, {7, {0, -0.45, 0}, {0, -0.22, 0}, {0.12, 0.44, 0.12}},
                        {0, {0.1, -0.08, 0}, {0, -0.22, 0}, {0.15, 0.42, 0.15}}, {9, {0, -0.45, 0}, {0, -0.22, 0}, {0.12, 0.44, 0.12}}};
  double volume = 0, sum = 0, slow = 0, gap = 0;
  for (const Part& p : parts) volume += p.size.x * p.size.y * p.size.z;
  constexpr int kTries = 24;
  for (int s = 0; s < kTries; ++s) {
    phys::World w;
    const xf::M3 tilt = s < 4 ? xf::M3{} : xf::euler_deg({s * 37.0, s * 61.0, s * 23.0});
    const DVec3 lift{0, s < 4 ? 0 : 0.6, 0};
    std::vector<DVec3> at;
    for (const Part& p : parts) {
      at.push_back(p.up < 0 ? p.at : at[size_t(p.up)] + p.at);
      const int i = box(w, tilt * (at.back() + p.mid) + lift, p.size * 0.44, 70 * std::max(0.03, p.size.x * p.size.y * p.size.z / volume));
      w.bodies[size_t(i)].rot = tilt;
      w.bodies[size_t(i)].friction = 0.7;
      w.bodies[size_t(i)].vel = {3 * std::cos(s), 0, 3 * std::sin(s)};
      if (p.up < 0) continue;
      phys::Joint& j = join(w, phys::JointType::Ball, i, p.up, tilt * at.back() + lift, tilt * p.mid);
      j.limited = true;
      j.hi = 50 * xf::kDeg;
      j.twist = 25 * xf::kDeg;
      j.pose_damping = 2 * w.bodies[size_t(i)].mass * xf::dot(p.size * 0.44, p.size * 0.44);
    }
    for (int a = 0; a < 11; ++a)
      for (int b = a + 1; b < 11; ++b)
        if (const phys::Body& o = w.bodies[size_t(b)]; phys::overlaps(phys::Probe::box(o.pos, o.col.half, o.rot), w.bodies[size_t(a)])) w.apart.push_back({a, b});
    w.prepare();
    int f = 0;
    for (; f < 900 && !w.bodies[0].sleeping; ++f) {
      w.step(kDt);
      for (const phys::Joint& j : w.joints) {
        const phys::Body &a = w.bodies[size_t(j.a)], &b = w.bodies[size_t(j.b)];
        gap = std::max(gap, xf::length(a.pos + a.rot * j.at_a - b.pos - b.rot * j.at_b));
      }
    }
    sum += f * kDt;
    slow = std::max(slow, f * kDt);
    CHECK(w.bodies[0].sleeping);
    CHECK(w.bodies[0].pos.y < 0.7 && w.bodies[0].pos.y > 0.05);
  }
  std::printf("  쓰러지는 뼈대 %d번: 멈출 때까지 평균 %.1f초, 가장 길게 %.1f초, 이음매 %.1f mm\n", kTries, sum / kTries, slow, gap * 1000);
  CHECK(sum / kTries < 4);
  CHECK(gap < 0.02);
}
