// 3D 뷰의 관절·탈것 바퀴·래그돌. 고른 노드의 것을 그리고, 설정 show_colliders를 켜면 모두 그린다.
//   관절: 자리(십자), 축, 매인 두 몸체로 가는 선, 한계(경첩은 부채꼴, 공은 벌어지는 원뿔, 미끄럼은 갈 수 있는 길)
//   바퀴: 바퀴 테두리와 서스펜션이 움직이는 폭
//   래그돌: 고른 애니메이터에 ragdoll 컴포넌트가 있으면 뼈가 될 상자들
#include <algorithm>
#include <cmath>

#include "prism/editor/game_anim.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/joints.hpp"
#include "prism/editor/ragdoll.hpp"
#include "prism/editor/vehicle.hpp"
#include "prism/ui/viewport.hpp"

namespace prism::ui {
namespace {

constexpr ImU32 kJoint = IM_COL32(230, 130, 255, 230);
constexpr ImU32 kLimit = IM_COL32(255, 200, 90, 220);
constexpr ImU32 kBroken = IM_COL32(255, 90, 90, 240);
constexpr ImU32 kWheel = IM_COL32(90, 230, 230, 220);
constexpr ImU32 kBone = IM_COL32(255, 170, 200, 220);
constexpr size_t kMaxDrawn = 2000;

}  // namespace

void Viewport::joint_draw(ImDrawList* dl) {
  const editor::Scene& sc = ed_.scene();
  const auto& sel = ed_.selection();
  const bool all = ed_.settings().flag("show_colliders", false);
  using T = editor::phys::JointType;
  const auto joint = [&](NodeId id) {
    const editor::JointEnds e = editor::joint_ends(sc, id);
    const auto a = e.a ? editor::node_body(sc, e.a) : std::nullopt, b = e.b ? editor::node_body(sc, e.b) : std::nullopt;
    const editor::phys::Joint j = editor::make_joint(sc, id, e, a ? &a->body : nullptr, b ? &b->body : nullptr);
    const xf::Affine w = editor::node_world(sc, id);
    const Json& c = sc.get(id)->components["joint"];
    const auto vec = [](const Json& v, DVec3 d) { return v.is_arr() && v.size() == 3 ? DVec3{v[0].as_num(), v[1].as_num(), v[2].as_num()} : d; };
    const DVec3 at = w.point(vec(c["anchor"], {0, 0, 0}));
    DVec3 x = w.vector(vec(c["axis"], {0, 1, 0}));
    x = xf::length(x) > 1e-9 ? xf::normalize(x) : DVec3{0, 1, 0};
    const DVec3 y = xf::normalize(xf::cross(std::abs(x.y) < 0.9 ? DVec3{0, 1, 0} : DVec3{1, 0, 0}, x)), z = xf::cross(x, y);
    const double r = std::clamp(xf::length(at - camera_.eye()) * 0.06, 0.05, 5.0);  // 멀어도 보이게
    const bool bad = !e.a || e.missing;
    const ImU32 col = bad ? kBroken : kJoint;
    for (const DVec3& d : {x, y, z}) draw_line(dl, at - d * (r * 0.25), at + d * (r * 0.25), col, 2.0f);
    if (a) draw_line(dl, at, a->body.pos, col, 1.0f);
    if (b) draw_line(dl, at, b->body.pos, col, 1.0f);
    if (j.type == T::Spring) {
      const DVec3 end = b ? b->body.pos + b->body.rot * j.at_b : j.at_b;
      DVec3 last = at;
      for (int i = 1; i <= 16; ++i) {  // 지그재그
        const DVec3 p = at + (end - at) * (i / 16.0) + (i < 16 ? y * (i % 2 ? r * 0.15 : -r * 0.15) : DVec3{0, 0, 0});
        draw_line(dl, last, p, col, 1.5f);
        last = p;
      }
      return;
    }
    if (j.type == T::Fixed) return;
    draw_line(dl, at - x * r, at + x * r, col, 2.5f);
    if (!j.limited) return;
    if (j.type == T::Slider) {
      draw_line(dl, at + x * j.lo, at + x * j.hi, kLimit, 3.0f);
      for (const double v : {j.lo, j.hi}) draw_line(dl, at + x * v - y * (r * 0.3), at + x * v + y * (r * 0.3), kLimit, 2.0f);
      return;
    }
    const bool hinge = j.type == T::Hinge;
    DVec3 last = at;
    constexpr int kSteps = 24;
    for (int i = 0; i <= kSteps; ++i) {
      const double u = double(i) / kSteps, t = hinge ? j.lo + (std::min(j.hi, j.lo + 2 * xf::kPiD) - j.lo) * u : 2 * xf::kPiD * u;
      const DVec3 around = y * std::cos(t) + z * std::sin(t);
      const DVec3 p = hinge ? at + around * r : at + (x * std::cos(j.hi) + around * std::sin(j.hi)) * r;
      if (i || hinge) draw_line(dl, last, p, kLimit, 1.5f);
      if (!hinge && i % 6 == 0) draw_line(dl, at, p, kLimit, 1.0f);
      last = p;
    }
    if (hinge) draw_line(dl, last, at, kLimit, 1.5f);
  };
  const auto wheel = [&](NodeId id) {
    editor::Wheel k;
    editor::wheel_values(sc.get(id)->components["wheel"], &k);
    NodeId car = 0;
    for (const editor::Node* n = sc.get(id); n && !car; n = n->parent ? sc.get(n->parent) : nullptr)
      if (n->components["vehicle"].is_obj()) car = n->id;
    const DVec3 at = editor::node_world(sc, id).t;
    const xf::Affine w = car ? editor::node_world(sc, car) : xf::Affine{};
    const DVec3 up = xf::normalize(w.vector({0, 1, 0})), front = xf::normalize(w.vector({0, 0, -1}));
    const ImU32 col = car ? kWheel : kBroken;
    DVec3 last = at + front * k.radius;
    for (int i = 1; i <= 24; ++i) {
      const double t = 2 * xf::kPiD * i / 24;
      const DVec3 p = at + (front * std::cos(t) + up * std::sin(t)) * k.radius;
      draw_line(dl, last, p, col, 1.5f);
      last = p;
    }
    draw_line(dl, at - up * (k.travel / 2), at + up * (k.travel / 2), col, 3.0f);
  };
  size_t drawn = 0;
  const auto one = [&](const editor::Node& n) {
    const bool j = n.components["joint"].is_obj(), w = n.components["wheel"].is_obj();
    if ((!j && !w) || !node_visible(n.id) || ++drawn > kMaxDrawn) return;
    if (j) joint(n.id);
    if (w) wheel(n.id);
  };
  if (all) {
    std::set<NodeId> ids = sc.with("joint");
    ids.insert(sc.with("wheel").begin(), sc.with("wheel").end());
    for (const NodeId id : ids) one(*sc.get(id));
  } else {
    std::vector<NodeId> ids;  // 고른 것과 그 아래 (몸체 아래 빈 노드에 단 관절, 차의 바퀴)
    for (NodeId id : sel)
      if (sc.has(id))
        for (NodeId s : sc.subtree(id)) ids.push_back(s);
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    for (NodeId id : ids) one(*sc.get(id));
  }
  // 래그돌 미리 보기: 씬이 바뀔 때만 다시 만든다
  const editor::Node* n = sel.size() == 1 ? sc.get(sel[0]) : nullptr;
  if (!n || ed_.playing() || !n->components["ragdoll"].is_obj() || !n->components["animator"].is_obj()) return;
  if (ragdoll_node_ != n->id || ragdoll_rev_ != sc.revision()) {
    ragdoll_node_ = n->id;
    ragdoll_rev_ = sc.revision();
    ragdoll_lines_.clear();
    std::vector<NodeId> bones;
    for (const std::string& p : editor::compile_anim(editor::anim::parse(n->components["animator"]))->paths) bones.push_back(editor::anim::resolve(sc, n->id, p).value_or(0));
    for (const editor::RagdollPart& p : editor::build_ragdoll(sc, n->id, bones).parts)
      for (const auto& l : editor::phys::wire_lines(p.body.body, 24)) ragdoll_lines_.push_back({l.first, l.second});
  }
  for (const auto& [a, b] : ragdoll_lines_) draw_line(dl, a, b, kBone, 1.5f);
}

}  // namespace prism::ui
