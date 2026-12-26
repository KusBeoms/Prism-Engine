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
  uint8_t layer = 0;  // 0~31. 부딪힐지는 World::masks가 정한다
  bool dynamic = true;
  bool kinematic = false;  // dynamic이 아니면서 vel·ang으로 스스로 움직인다 (무게는 무한)
  DVec3 pos{0, 0, 0};
  xf::M3 rot;  // 돌림만 (크기는 충돌체에 굽는다)
  DVec3 vel{0, 0, 0}, ang{0, 0, 0};  // m/s, rad/s (월드)
  double mass = 1;
  double friction = 0.5, restitution = 0, gravity = 1;
  Collider col;
  bool off = false;  // 게임이 잠깐 치워 둔 몸체 (오브젝트 풀): 부딪히지도 찾아지지도 움직이지도 않는다. 바꾼 뒤 World::touch
  bool sleeping = false;
  int still = 0;  // 거의 멈춘 단계 수
  DVec3 force{0, 0, 0}, torque{0, 0, 0};  // 다음 단계 한 번에 주고 비운다 (N, N·m, 월드)
  bool jointed = false;  // 관절에 매였다 (prepare가 채운다)
  DVec3 rest_pos{0, 0, 0};  // 매인 것이 멈췄는지는 빠르기가 아니라 이 자리에서 벗어난 만큼으로 본다 (제자리 떨림은 멈춘 것)
  xf::M3 rest_rot;
  double settle = 1;        // 매인 것을 멈춘 것으로 보는 너그러움 (래그돌이 오래 누워 있으면 키운다)
  // 풀이가 채운다
  DVec3 from{0, 0, 0};  // 지난 단계를 시작한 자리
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

// 관절: 두 몸체(b = -1이면 월드)의 자리와 틀을 맞춘다. 틀의 x축이 도는 축·미끄러지는 축이다.
enum class JointType { Fixed, Hinge, Ball, Slider, Spring };
struct Joint {
  uint64_t id = 0;
  JointType type = JointType::Fixed;
  int a = -1, b = -1;
  DVec3 at_a{0, 0, 0}, at_b{0, 0, 0};  // 관절 자리 (몸체 가운데 기준, 몸체 축). b = -1이면 월드
  xf::M3 frame_a, frame_b;             // 관절 틀 (몸체 축 기준). 만들 때의 모습이 0이다
  bool limited = false;
  double lo = 0, hi = 0;               // 경첩은 rad, 미끄럼은 m, 공은 hi가 축이 벌어지는 각(rad)
  double twist = -1;                   // 공: 축 둘레로 도는 각 (rad, 음수면 끝없이)
  double motor = 0, motor_max = 0;     // 경첩 rad/s와 N·m, 미끄럼 m/s와 N. motor_max가 0이면 끔
  double rest = 0, stiffness = 0, damping = 0;  // 스프링: 두 자리 사이 거리(m), N/m, N·s/m
  double pose = 0, pose_damping = 0;   // 공·경첩: 처음 모습으로 되돌리려는 힘 (N·m/rad, N·m·s/rad)
  double break_force = 0;              // N. 0이면 안 끊어진다
  bool collide = false;                // 이은 둘이 서로 부딪히는가
  bool broken = false;
  // 풀이가 채운다
  double value = 0, speed = 0;         // 경첩 각(rad)·미끄럼 거리(m)·스프링 길이(m)·공이 벌어진 각(rad)
  double force = 0;                    // 지난 단계에 자리를 붙드는 데 든 힘 (N)
  std::array<double, 9> warm{};        // 지난 단계의 충격량
};
// 지금 두 몸체의 자리에서 관절 틀을 잡는다. point와 frame은 월드
void attach(Joint& j, const Body* a, const Body* b, DVec3 point, const xf::M3& frame);

// 몸체 상자의 나무: 가까운 짝, 광선, 겹침을 몸체 수만큼 훑지 않고 찾는다. 상자는 조금 부풀려 두어 조금 움직인 것은 고치지 않는다.
class BodyTree {
public:
  void build(std::span<const xf::Box> boxes);
  void move(uint32_t item, const xf::Box& box);  // 빼 둔 것이면 다시 넣는다
  void remove(uint32_t item);                    // 찾아지지 않게 뺀다 (move로 돌아온다)
  size_t size() const { return leaf_.size(); }
  // 상자에 걸치는 번호들을 out에 더한다 (부풀린 상자 기준이라 조금 넉넉하다)
  void query(const xf::Box& box, std::vector<uint32_t>& out) const;
  // 선분에 걸치는 번호들
  void query(DVec3 from, DVec3 dir, double max, std::vector<uint32_t>& out) const;

private:
  static constexpr int kOut = -2;
  struct Item {
    xf::Box box;
    int up = -1, a = -1, b = -1;  // 잎이면 a = -1, item이 번호. 빼 둔 잎은 up = kOut
    uint32_t item = 0;
  };
  int split(std::vector<uint32_t>& ids, size_t lo, size_t hi, std::span<const xf::Box> boxes, int up);
  void insert(int leaf);
  void take(int leaf);
  std::vector<Item> nodes_;
  std::vector<int> leaf_, free_;
  int root_ = -1;
  mutable std::vector<int> stack_;
};

struct World {
  std::vector<Body> bodies;
  // 층마다 부딪히는 층 (비트). 두 쪽이 모두 허락해야 부딪힌다
  std::array<uint32_t, 32> masks = [] {
    std::array<uint32_t, 32> m;
    m.fill(~0u);
    return m;
  }();
  bool meets(const Body& a, const Body& b) const { return (masks[a.layer & 31] >> (b.layer & 31) & 1) && (masks[b.layer & 31] >> (a.layer & 31) & 1); }
  std::vector<xf::Box> boxes;  // 몸체마다 (prepare와 step이 채운다)
  BodyTree tree;
  void touch(size_t i);  // 단계 밖에서 몸체를 옮긴 뒤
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
  std::vector<Joint> joints;      // 넣거나 빼거나 상대를 바꾼 뒤에는 prepare
  std::vector<std::pair<int, int>> apart;  // 서로 부딪히지 않는 짝 (둘 다 관절에 매인 것만. 바꾼 뒤 prepare)
  int joint_iterations = 24;
  void wake(size_t i);            // 관절로 이어진 것까지 깨운다

private:
  bool recut_ = false;
  struct Touch {  // 지난 단계의 접촉 (관절에 매인 것만)
    uint64_t key;
    DVec3 point, normal;
    double jn, jt1, jt2;
    bool used = false;
  };
  std::vector<Touch> was_;
  std::vector<uint64_t> apart_;   // 서로 부딪히지 않는 짝 (작은 번호 << 32 | 큰 번호, 차례대로)
  std::vector<int> island_;       // 몸체 → 관절로 이어진 무리의 대표 (매이지 않았으면 자기)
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

// ---- 모양 질의. 모양은 점 여덟까지의 볼록 껍질을 r만큼 부풀린 것: 구(점 하나), 캡슐(둘), 상자(여덟)
struct Probe {
  std::array<DVec3, 8> points{};
  int count = 1;
  double r = 0;
  static Probe sphere(DVec3 center, double r);
  static Probe capsule(DVec3 a, DVec3 b, double r);
  static Probe box(DVec3 center, DVec3 half, const xf::M3& rot);
};
// 몸체와 겹치는가
bool overlaps(const Probe& p, const Body& b);
// p를 motion만큼 옮길 때 처음 닿는 때(t는 간 거리, m). 처음부터 겹쳤으면 t = 0. slack만큼 파고든 자리를 닿은 것으로 본다
bool sweep(const Probe& p, DVec3 motion, const Body& b, RayHit* hit, double slack = 0);
// 땅에
bool sweep_ground(const World& w, const Probe& p, DVec3 motion, RayHit* hit);

// 충돌체의 월드 상자
xf::Box world_bounds(const Body& b);
// 와이어 선분 (월드)
std::vector<std::pair<DVec3, DVec3>> wire_lines(const Body& b, int sphere_segments = 24);

}  // namespace prism::editor::phys
