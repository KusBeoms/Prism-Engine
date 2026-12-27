// 노드 관절. 규칙은 prism/editor/joints.hpp 머리말에 있다.
#include "prism/editor/joints.hpp"

#include <algorithm>
#include <cmath>

#include "prism/editor/colliders.hpp"
#include "prism/editor/geometry.hpp"

namespace prism::editor {
namespace {

DVec3 vec3(const Json& j, DVec3 d) { return j.is_arr() && j.size() == 3 ? DVec3{j[0].as_num(), j[1].as_num(), j[2].as_num()} : d; }

// 이 노드이거나 가장 가까운 위쪽의 몸체 (body 컴포넌트가 있거나 메시가 있는 것)
NodeId body_above(const Scene& sc, NodeId id) {
  for (const Node* n = sc.get(id); n; n = n->parent ? sc.get(n->parent) : nullptr)
    if (body_kind(*n) != BodyKind::None && !n->components["collider"].flag("trigger", false)) return n->id;
  return 0;
}

NodeId below(const Scene& sc, NodeId root, NodeId skip, std::string_view name) {
  const Node* n = sc.get(root);
  if (!n || root == skip) return 0;
  if (n->name == name) return root;
  for (NodeId c : n->children)
    if (const NodeId f = below(sc, c, skip, name)) return f;
  return 0;
}

}  // namespace

NodeId find_near(const Scene& sc, NodeId from, std::string_view name) {
  if (name.empty()) return 0;
  if (name[0] == '#' && name.size() < 20) {  // 스크립트가 만든 것은 번호로 (복사본끼리 이름이 같다)
    NodeId id = 0;
    for (const char c : name.substr(1)) id = c >= '0' && c <= '9' ? id * 10 + NodeId(c - '0') : 0;
    if (id && sc.has(id)) return id;
  }
  NodeId seen = 0;
  for (const Node* n = sc.get(from); n; n = n->parent ? sc.get(n->parent) : nullptr) {
    if (const NodeId f = below(sc, n->id, seen, name)) return f;
    seen = n->id;
  }
  for (NodeId r : sc.roots())
    if (const NodeId f = below(sc, r, seen, name)) return f;
  return 0;
}

JointEnds joint_ends(const Scene& sc, NodeId id) {
  JointEnds e;
  const Node* n = sc.get(id);
  if (!n) return e;
  e.a = body_above(sc, id);
  const std::string to = n->components["joint"].str("to");
  if (to.empty()) return e;
  e.to = find_near(sc, id, to);
  e.b = e.to ? body_above(sc, e.to) : 0;
  e.missing = !e.b || e.b == e.a;
  return e;
}

void joint_values(const Json& c, phys::Joint* j) {
  using T = phys::JointType;
  const std::string type = c.str("type", "hinge");
  j->type = type == "fixed" ? T::Fixed : type == "ball" ? T::Ball : type == "slider" ? T::Slider : type == "spring" ? T::Spring : T::Hinge;
  const double unit = j->type == T::Hinge || j->type == T::Ball ? xf::kDeg : 1.0;
  j->limited = c.flag("limited", false);
  j->lo = c.num("min", 0) * unit;
  j->hi = std::max(c.num("max", 0) * unit, j->type == T::Ball ? 0.0 : j->lo);
  j->twist = j->type == T::Ball && j->limited ? c.num("twist", 45) * xf::kDeg : -1;
  j->motor = c.num("motor", 0) * unit;
  j->motor_max = c.num("motor_force", 0);
  j->stiffness = c.num("stiffness", 100);
  j->damping = c.num("damping", 5);
  if (j->type != T::Spring) {
    j->pose = c.num("hold", 0);
    j->pose_damping = j->pose > 0 ? c.num("damping", 5) : 0;
  }
  j->break_force = c.num("break_force", 0);
  j->collide = c.flag("collide", false);
}

phys::Joint make_joint(const Scene& sc, NodeId id, const JointEnds& e, const phys::Body* a, const phys::Body* b) {
  phys::Joint j;
  j.id = id;
  const Node* n = sc.get(id);
  const Json& c = n->components["joint"];
  joint_values(c, &j);
  const xf::Affine w = node_world(sc, id);
  const DVec3 at = w.point(vec3(c["anchor"], {0, 0, 0}));
  DVec3 x = w.vector(vec3(c["axis"], {0, 1, 0}));
  x = xf::length(x) > 1e-9 ? xf::normalize(x) : DVec3{0, 1, 0};
  const DVec3 y = xf::normalize(xf::cross(std::abs(x.y) < 0.9 ? DVec3{0, 1, 0} : DVec3{1, 0, 0}, x)), z = xf::cross(x, y);
  phys::attach(j, a, b, at, {{{x.x, y.x, z.x}, {x.y, y.y, z.y}, {x.z, y.z, z.z}}});
  if (j.type == phys::JointType::Spring) {
    // 다른 끝: 상대 노드 안의 자리, 월드에 매면 관절 자리에서 그만큼 떨어진 점
    const DVec3 far = vec3(c["to_anchor"], {0, 0, 0});
    const DVec3 end = e.to ? node_world(sc, e.to).point(far) : at + far;
    j.at_b = b ? b->rot.transposed() * (end - b->pos) : end;
    j.rest = c.num("rest", 0);
    if (j.rest <= 0) j.rest = xf::length(end - at);
  }
  return j;
}

const char* joint_schema() {
  return R"J({"type":"object","additionalProperties":false,"properties":{
    "type":{"type":"string","enum":["hinge","ball","fixed","slider","spring"],"default":"hinge","title":"종류 (경첩·공·고정·미끄럼·스프링)"},
    "to":{"type":"string","maxLength":200,"default":"","title":"잇는 노드 이름 (비면 월드. 가까운 가지부터 찾는다)"},
    "axis":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"default":[0,1,0],"title":"축 (노드 안. 경첩이 도는 축, 미끄러지는 쪽, 공이 벌어지는 가운데)"},
    "anchor":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"default":[0,0,0],"title":"관절 자리 (노드 안)","x-unit":"length"},
    "to_anchor":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"default":[0,0,0],"title":"스프링의 다른 끝 (상대 노드 안. 월드면 관절 자리에서 떨어진 만큼)","x-unit":"length"},
    "limited":{"type":"boolean","default":false,"title":"한계 두기"},
    "min":{"type":"number","minimum":-100000,"maximum":100000,"default":0,"title":"가장 작게 (경첩 도, 미끄럼·스프링 m)"},
    "max":{"type":"number","minimum":-100000,"maximum":100000,"default":90,"title":"가장 크게 (경첩 도, 공은 벌어지는 각, 미끄럼·스프링 m)"},
    "twist":{"type":"number","minimum":0,"maximum":180,"default":45,"title":"공: 축 둘레로 도는 한계 (도)"},
    "motor":{"type":"number","minimum":-100000,"maximum":100000,"default":0,"title":"모터 빠르기 (경첩 도/s, 미끄럼 m/s)"},
    "motor_force":{"type":"number","minimum":0,"maximum":1000000000,"default":0,"title":"모터 힘 (경첩 N·m, 미끄럼 N. 0이면 끔)"},
    "hold":{"type":"number","minimum":0,"maximum":1000000000,"default":0,"title":"경첩·공: 처음 모습으로 되돌리는 힘 (N·m/rad)"},
    "rest":{"type":"number","minimum":0,"maximum":100000,"default":0,"title":"스프링 길이 (m, 0이면 시작할 때 거리)","x-unit":"length"},
    "stiffness":{"type":"number","minimum":0,"maximum":1000000000,"default":100,"title":"스프링 세기 (N/m)"},
    "damping":{"type":"number","minimum":0,"maximum":1000000000,"default":5,"title":"출렁임 줄이기"},
    "break_force":{"type":"number","minimum":0,"maximum":1000000000,"default":0,"title":"끊어지는 힘 (N, 0이면 안 끊어짐)"},
    "collide":{"type":"boolean","default":false,"title":"이은 둘이 서로 부딪힘"},
    "enabled":{"type":"boolean","default":true,"title":"켜기"}}})J";
}

}  // namespace prism::editor
