// 강체 물리 (C5-1 315–319): 상자·구·볼록 껍질·메시 충돌체와 도는 강체.
//
// 고정 단계마다 중력 → 접촉 찾기 → 순차 충격량(법선·마찰, 튀기)으로 속도 풀기 → 위치·회전 적분 → 겹침 밀어내기.
// 접촉: 구는 해석식, 상자·볼록은 두 껍질의 면 법선 가운데 가장 적게 겹친 축을 법선으로 고르고(분리 축),
// 상대 껍질 안에 든 꼭짓점을 접촉점으로 쓴다(모서리끼리만 엇갈리면 가운데 점 하나).
// 메시 충돌체는 움직이지 않는 몸체만 쓴다(움직이는 몸체가 메시를 고르면 볼록 껍질로 바꾼다).
// 땅은 높이 함수(없으면 y=0 평면)로 받는다. 오래 거의 멈춘 몸체는 잠들고, 부딪히면 깬다.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "prism/editor/xform.hpp"

namespace prism::editor::phys {

enum class Shape { Box, Sphere, Convex, Mesh };

// 볼록 껍질 (몸체 자리 기준 점, 바깥쪽 면 법선)
struct Hull {
  std::vector<DVec3> points;
  std::vector<std::array<int, 3>> faces;
  std::vector<DVec3> normals;   // 면마다
  std::vector<double> offsets;  // 면 평면: dot(n, p) = offset
  std::vector<std::pair<int, int>> edges;
};
// 점들의 볼록 껍질 (많으면 고르게 뽑아 max_points개 안으로). 점이 4개 미만이거나 납작하면 빈 껍질
Hull convex_hull(std::span<const DVec3> pts, int max_points = 256);

struct TriMesh {
  std::vector<DVec3> v;
  std::vector<uint32_t> idx;
  xf::Box bounds;
};

struct Collider {
  Shape shape = Shape::Box;
  DVec3 center{0, 0, 0};       // 몸체 자리 기준 (돌림 적용 전)
  DVec3 half{0.5, 0.5, 0.5};   // 상자 반 크기
  double radius = 0.5;         // 구
  std::shared_ptr<const Hull> hull;     // 볼록 (center 기준이 아닌 몸체 기준 점)
  std::shared_ptr<const TriMesh> mesh;  // 메시 (몸체 기준)
};

struct Body {
  uint64_t id = 0;
  bool dynamic = true;
  bool kinematic = false;  // dynamic이 아니면서 vel·ang으로 스스로 움직인다 (무게는 무한)
  DVec3 pos{0, 0, 0};
  xf::M3 rot;  // 돌림만 (크기는 충돌체에 굽는다)
  DVec3 vel{0, 0, 0}, ang{0, 0, 0};  // m/s, rad/s (월드)
  double mass = 1;
  double friction = 0.5, restitution = 0, gravity = 1;
  Collider col;
  bool sleeping = false;
  int still = 0;  // 거의 멈춘 단계 수
  // 풀이가 채운다
  double inv_mass = 0;
  DVec3 inv_inertia_local{0, 0, 0};  // 대각 (몸체 축)
};

struct Contact {
  int a = -1, b = -1;  // 몸체 번호 (b = -1이면 땅)
  DVec3 point, normal;  // normal은 b에서 a 쪽
  double depth = 0;
  // 풀이가 채운다 (소리·보기용): 법선 충격량(N·s), 풀기 전 다가오던 속도(m/s, 0 이상),
  // 풀고 난 뒤 미끄러지는 속도(접선, m/s), 굴러가는 표면 속도(m/s)
  double impulse = 0, approach = 0, slip = 0, roll = 0;
};

struct World {
  std::vector<Body> bodies;
  // 땅 높이 (NaN이면 땅 없음). 비면 y = 0 평면
  std::function<double(double x, double z)> ground;
  bool has_ground = true;
  DVec3 gravity{0, -9.81, 0};
  int iterations = 12;
  double sleep_speed = 0.08;
  int sleep_frames = 40;

  void prepare();  // 질량·관성 (몸체를 넣거나 바꾼 뒤)
  void step(double dt);
  std::vector<Contact> contacts;  // 마지막 단계의 접촉 (보기용)
};

// 광선이 맞은 자리
struct RayHit {
  double t = 0;  // 시작점에서 거리 (m)
  DVec3 point, normal;
};
// 몸체 하나에 광선 (dir은 길이 1). max보다 멀면 거짓. 시작점이 안에 든 볼록·상자·구는 맞지 않은 것으로 본다. 메시는 양면
bool raycast(const Body& b, DVec3 from, DVec3 dir, double max, RayHit* hit);
// 땅(높이 함수나 y=0)에 광선
bool raycast_ground(const World& w, DVec3 from, DVec3 dir, double max, RayHit* hit);
// a와 b의 접촉 (법선은 b에서 a). a가 구면 b는 아무 모양이나 된다. 메시끼리는 보지 않는다
void contacts_between(const Body& a, const Body& b, std::vector<Contact>& out);

// 충돌체의 월드 상자
xf::Box world_bounds(const Body& b);
// 와이어 선분 (월드)
std::vector<std::pair<DVec3, DVec3>> wire_lines(const Body& b, int sphere_segments = 24);

}  // namespace prism::editor::phys
