// 천과 밧줄: 점을 길이로 이은 것 (XPBD). 한 단계를 잘게 나눠(kSoftSubsteps) 풀고, 고정점에서 잰 길이로 늘어짐을 막는다.
// 몸체(구·상자·볼록·메시)·캐릭터 캡슐·땅에 밀려나지만 몸체를 밀지는 않는다. 천끼리와 천 스스로는 부딪히지 않는다.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "prism/editor/geometry.hpp"
#include "prism/editor/physics.hpp"
#include "prism/editor/scene.hpp"

namespace prism::editor {

inline constexpr int kSoftSubsteps = 8;

// 모양. 천은 노드 자리가 위쪽 변의 가운데이고 -Y로 늘어진다 (앞은 +Z). 밧줄은 노드 자리에서 -Y로
struct SoftShape {
  bool rope = false;
  double width = 2, height = 2;  // 밧줄은 height가 길이
  double radius = 0.03;          // 밧줄 반지름
  int cols = 17, rows = 17;      // 점 수. 밧줄은 cols = 1
  size_t points() const { return size_t(cols) * size_t(rows); }
  DVec3 rest(size_t i) const;    // 점의 처음 자리 (노드 안 좌표)
  bool operator==(const SoftShape&) const = default;
};
// cloth·rope 컴포넌트가 있는 노드인가
bool soft_shape(const Node& n, SoftShape* out = nullptr);
std::string soft_shape_name(const SoftShape& s);  // primitive()가 받는 이름
bool parse_soft_shape(std::string_view name, SoftShape* out);

// 그리는 정점: 천은 앞뒤 두 벌, 밧줄은 점마다 둥근 테. 점들의 자리에서 정점의 자리와 법선을 만든다
struct SoftSkin {
  std::vector<std::array<float, 3>> position, normal;
};
void soft_skin(const SoftShape& s, std::span<const DVec3> points, DVec3 origin, SoftSkin* out);
Primitive soft_primitive(const SoftShape& s);
std::vector<uint32_t> soft_corners(const SoftShape& s);  // soft_primitive의 꼭짓점마다 SoftSkin 정점 번호

// 그리개가 읽는 지금 모습 (월드 = 편집 좌표에서 origin만큼 옮긴 것. 돌림·크기는 없다)
struct SoftPose {
  SoftShape shape;
  DVec3 origin;
  SoftSkin skin;
  uint64_t serial = 0;
};

struct SoftCapsule {  // 캐릭터
  DVec3 a, b;         // 아래·위 구의 가운데
  DVec3 vel;
  double r = 0.3;
};

struct SoftBody {
  SoftShape shape;
  std::vector<DVec3> p, prev, vel;  // 월드
  struct Edge {
    uint32_t a = 0, b = 0;
    double rest = 0, slack = 0;  // slack: 무름 (m/N)
  };
  std::vector<Edge> edges;
  struct Pin {
    uint32_t point = 0;
    NodeId node = 0;  // 따라가는 노드. 0이면 at이 월드 자리
    DVec3 at;         // 노드 안 좌표
    DVec3 from, to;   // 이번 단계에 옮겨 갈 자리
  };
  std::vector<Pin> pins;
  double mass = 1;  // 점 하나의 무게 (kg)
  double stretch = 0, damping = 0.3, friction = 0.4, thickness = 0.02, wind = 1, gravity = 1;
  int still = 0;
  bool asleep = false;
  double speed = 0;  // 지난 단계에 가장 많이 옮긴 점의 빠르기 (m/s)
  uint64_t serial = 1;

  void reset(const SoftShape& s, const xf::Affine& world);  // 처음 모습으로
  void build(double bend);                                  // 이음 (모양·값이 바뀐 뒤)
  void pin(uint32_t point, NodeId node, DVec3 at);          // 있던 고정은 바꾼다
  void unpin(int point);                                    // 음수면 모두
  void retie();                                             // 고정점에서 잰 길이 (고정점을 바꾼 뒤)
  xf::Box bounds() const;
  DVec3 normal(size_t i) const;

private:
  friend void step_soft(SoftBody&, double, const struct SoftWorld&);
  struct Leash {
    uint32_t pin = 0;
    double length = 0;
  };
  std::vector<std::array<Leash, 2>> leash_;  // 점마다: 처음 거리로 묶인 고정점 둘까지 (length < 0이면 없음)
  std::vector<double> inv_;                  // 1/무게, 고정점은 0
  std::vector<DVec3> force_;                 // 바람
};

struct SoftWorld {
  DVec3 gravity{0, -9.81, 0};
  std::span<const phys::Body* const> bodies;  // 가까운 것만
  std::span<const SoftCapsule> capsules;
  std::function<double(double x, double z)> ground;  // NaN이면 땅 없음. 비면 땅 없음
  std::function<DVec3(DVec3)> wind;                  // 비면 바람 없음
};
void step_soft(SoftBody& b, double dt, const SoftWorld& w);

const char* cloth_schema();
const char* rope_schema();
// 컴포넌트 값을 옮긴다 (고정점은 따로). bend를 돌려준다
double soft_values(const Node& n, SoftBody* b);
// 컴포넌트가 고정하는 점들. 밧줄의 끝(to)은 -1
std::vector<int> soft_pins(const Node& n, const SoftShape& s);

}  // namespace prism::editor
