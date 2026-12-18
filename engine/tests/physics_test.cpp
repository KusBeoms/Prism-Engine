// C5-1 강체 물리 (315–319): 상자·구·볼록·메시 충돌체가 떨어져 멈추고, 튀고, 미끄러지다 서고, 쌓인다.
#include <cmath>
#include <memory>
#include <random>

#include "check.hpp"
#include "prism/editor/physics.hpp"

using namespace prism;
using namespace prism::editor::phys;

namespace {

Body box_body(DVec3 pos, DVec3 half, bool dynamic = true) {
  Body b;
  b.pos = pos;
  b.dynamic = dynamic;
  b.col.shape = Shape::Box;
  b.col.half = half;
  return b;
}
Body sphere_body(DVec3 pos, double r) {
  Body b;
  b.pos = pos;
  b.col.shape = Shape::Sphere;
  b.col.radius = r;
  return b;
}
void run(World& w, double seconds) {
  w.prepare();
  for (int i = 0; i < int(seconds * 60); ++i) w.step(1.0 / 60);
}
double up_dot(const Body& b) {
  double best = 0;
  for (int k = 0; k < 3; ++k) best = std::max(best, std::abs(b.rot.col(k).y));
  return best;
}

}  // namespace

TEST_CASE("물리: 상자가 땅에 떨어져 바로 서고 잠든다") {
  World w;
  w.bodies.push_back(box_body({0, 3, 0}, {0.5, 0.5, 0.5}));
  run(w, 4);
  const Body& b = w.bodies[0];
  CHECK(std::abs(b.pos.y - 0.5) < 0.02);
  CHECK(up_dot(b) > 0.999);
  CHECK(b.sleeping);
}

TEST_CASE("물리: 기운 상자가 굴러 면으로 눕는다") {
  World w;
  Body b = box_body({0, 2, 0}, {0.5, 0.25, 0.4});
  b.rot = xf::euler_deg({20, 0, 35});
  w.bodies.push_back(b);
  run(w, 6);
  const Body& r = w.bodies[0];
  CHECK(up_dot(r) > 0.995);
  CHECK(r.pos.y < 0.55);
  CHECK(r.pos.y > 0.2);
}

TEST_CASE("물리: 튀기 0.8인 공은 높이 튄다, 0이면 안 튄다") {
  for (double e : {0.8, 0.0}) {
    World w;
    Body s = sphere_body({0, 3, 0}, 0.25);
    s.restitution = e;
    w.bodies.push_back(s);
    w.prepare();
    bool landed = false;
    double peak = 0;
    for (int i = 0; i < 240; ++i) {
      w.step(1.0 / 60);
      const double y = w.bodies[0].pos.y;
      if (!landed && y < 0.3) landed = true;
      if (landed) peak = std::max(peak, y);
    }
    if (e > 0) CHECK(peak > 1.4);
    else CHECK(peak < 0.35);
  }
}

TEST_CASE("물리: 미끄러지는 상자는 마찰로 선다") {
  World w;
  Body b = box_body({0, 0.5, 0}, {0.5, 0.5, 0.5});
  b.vel = {3, 0, 0};
  b.friction = 0.5;
  w.bodies.push_back(b);
  run(w, 3);
  const Body& r = w.bodies[0];
  CHECK(std::abs(r.vel.x) < 0.05);
  // v²/(2μg) ≈ 0.92 m (땅 마찰 0.6과 섞어 μ≈0.55 → 0.83 m)
  CHECK(r.pos.x > 0.5);
  CHECK(r.pos.x < 1.4);
}

TEST_CASE("물리: 상자 위에 상자가 쌓이고, 구는 움직이지 않는 상자 위에 선다") {
  World w;
  w.bodies.push_back(box_body({0, 0.5, 0}, {0.5, 0.5, 0.5}));
  w.bodies.push_back(box_body({0.1, 2.0, 0}, {0.4, 0.4, 0.4}));
  w.bodies.push_back(box_body({5, 0.5, 0}, {1, 0.5, 1}, false));
  w.bodies.push_back(sphere_body({5, 3, 0.2}, 0.3));
  run(w, 5);
  CHECK(std::abs(w.bodies[0].pos.y - 0.5) < 0.03);
  CHECK(std::abs(w.bodies[1].pos.y - 1.4) < 0.04);
  CHECK(std::abs(w.bodies[1].pos.x - 0.1) < 0.15);
  CHECK(std::abs(w.bodies[3].pos.y - 1.3) < 0.03);
  CHECK(w.bodies[2].pos.y == 0.5);  // 움직이지 않는다
}

TEST_CASE("물리: 볼록 껍질 (정육면체 꼭짓점 + 안쪽 점)") {
  std::vector<DVec3> pts;
  for (int i = 0; i < 8; ++i) pts.push_back({i & 1 ? 1.0 : -1.0, i & 2 ? 1.0 : -1.0, i & 4 ? 1.0 : -1.0});
  std::mt19937 rng(7);
  std::uniform_real_distribution<double> u(-0.9, 0.9);
  for (int i = 0; i < 200; ++i) pts.push_back({u(rng), u(rng), u(rng)});
  const Hull h = convex_hull(pts);
  CHECK(h.points.size() == 8);
  CHECK(h.faces.size() == 12);
  CHECK(h.edges.size() == 12);  // 면 대각선은 뺀다
  for (const DVec3& q : pts)
    for (size_t f = 0; f < h.normals.size(); ++f) CHECK(xf::dot(h.normals[f], q) - h.offsets[f] < 1e-9);
  // 납작하면 빈 껍질
  std::vector<DVec3> flat{{0, 0, 0}, {1, 0, 0}, {0, 0, 1}, {1, 0, 1}};
  CHECK(convex_hull(flat).faces.empty());
}

TEST_CASE("물리: 볼록 몸체가 떨어져 멈추고 메시 바닥 위에 구가 선다") {
  World w;
  w.has_ground = false;
  // 움직이지 않는 메시 바닥 (두 삼각형, y = 1)
  auto mesh = std::make_shared<TriMesh>();
  mesh->v = {{-5, 1, -5}, {5, 1, -5}, {5, 1, 5}, {-5, 1, 5}};
  mesh->idx = {0, 2, 1, 0, 3, 2};
  for (const DVec3& v : mesh->v) mesh->bounds.add(v);
  Body floor;
  floor.dynamic = false;
  floor.col.shape = Shape::Mesh;
  floor.col.mesh = mesh;
  w.bodies.push_back(floor);
  // 팔면체 볼록
  std::vector<DVec3> oct{{0.5, 0, 0}, {-0.5, 0, 0}, {0, 0.5, 0}, {0, -0.5, 0}, {0, 0, 0.5}, {0, 0, -0.5}};
  Body c;
  c.pos = {-2, 3, 0};
  c.col.shape = Shape::Convex;
  c.col.hull = std::make_shared<Hull>(convex_hull(oct));
  w.bodies.push_back(c);
  w.bodies.push_back(sphere_body({2, 3, 0}, 0.4));
  run(w, 5);
  CHECK(w.bodies[1].pos.y > 1.1);
  CHECK(w.bodies[1].pos.y < 1.55);
  CHECK(std::abs(w.bodies[2].pos.y - 1.4) < 0.03);
  // 와이어: 팔면체 모서리 12개, 구는 원 셋
  CHECK(wire_lines(w.bodies[1]).size() == 12);
  CHECK(wire_lines(w.bodies[2], 16).size() == 48);
}
