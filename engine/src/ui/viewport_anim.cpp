// 3D 뷰의 뼈대 (C5-1 486): 고른 노드를 품은 애니메이터 아래 관절을 뼈 선과 관절 점으로 그린다.
//  - 점을 누르면 그 관절을 고른다 (빈 변형 노드라 표면 고르기로는 안 잡힌다). 그 뒤 기즈모로 돌리고 옮긴다.
//  - 애니메이터의 IK를 켜면 손발 끝 관절(부모·조부모가 있는 것) 점을 끌어 anim.pose.set ik로 팔꿈치·무릎까지 굽힌다.
//    목표는 카메라를 마주 보는 평면 위. 끌기 한 번은 기록 하나, 오른쪽 클릭은 취소. 자동 키가 켜져 있으면 키도 찍힌다.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "prism/editor/anim.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/ui/viewport.hpp"

namespace prism::ui {
namespace {

constexpr float kDotPx = 5.0f;
constexpr size_t kMaxJoints = 2000;
constexpr ImU32 kBone = IM_COL32(200, 200, 215, 170);
constexpr ImU32 kDot = IM_COL32(230, 230, 240, 230);
constexpr ImU32 kEnd = IM_COL32(120, 220, 255, 240);  // IK로 끌 수 있는 끝
constexpr ImU32 kPicked = IM_COL32(255, 230, 90, 255);
constexpr ImU32 kHotDot = IM_COL32(255, 255, 170, 255);

float dist2(ImVec2 a, ImVec2 b) { return (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y); }

// 애니메이터 아래 관절 (뿌리 먼저, 깊이 순)
std::vector<NodeId> joints_of(const editor::Scene& sc, NodeId root) {
  std::vector<NodeId> out, stack{root};
  while (!stack.empty() && out.size() < kMaxJoints) {
    const NodeId id = stack.back();
    stack.pop_back();
    const editor::Node* n = sc.get(id);
    if (!n) continue;
    out.push_back(id);
    for (auto it = n->children.rbegin(); it != n->children.rend(); ++it) stack.push_back(*it);
  }
  return out;
}

}  // namespace

NodeId Viewport::bone_root() const {
  if (tool_ != Tool::Select || ed_.playing()) return 0;
  const editor::Scene& sc = ed_.scene();
  for (NodeId id : ed_.selection())
    if (const NodeId r = editor::anim::animator_of(sc, id)) return r;
  return 0;
}

bool Viewport::bone_ik_on(NodeId root) const {
  const editor::Node* n = ed_.scene().get(root);
  return n && n->components["animator"].is_obj() && n->components["animator"].flag("ik", false);
}

// IK 끝이 될 수 있나: 뿌리 아래에서 부모·조부모가 있다
static bool ik_end(const editor::Scene& sc, NodeId root, NodeId id) {
  const editor::Node* n = sc.get(id);
  if (!n || !n->parent || n->parent == root) return false;
  const editor::Node* p = sc.get(n->parent);
  return p && p->parent && sc.is_ancestor(root, p->parent);
}

NodeId Viewport::bone_hit(ImVec2 m) const {
  const NodeId root = bone_root();
  if (!root || selection_locked()) return 0;
  const editor::Scene& sc = ed_.scene();
  const bool ik = bone_ik_on(root);
  const auto& sel = ed_.selection();
  NodeId best = 0;
  float best_d = (kDotPx + 3) * (kDotPx + 3);
  for (NodeId id : joints_of(sc, root)) {
    if (!node_visible(id)) continue;
    const bool picked = std::find(sel.begin(), sel.end(), id) != sel.end();
    // 고른 관절은 기즈모가 쓴다. IK가 켜진 끝 관절만 점이 이긴다
    if (picked && !(ik && ik_end(sc, root, id))) continue;
    ImVec2 s;
    if (!to_screen(editor::node_world(sc, id).t, &s)) continue;
    const float d = dist2(s, m);
    if (d <= best_d) {
      best_d = d;
      best = id;
    }
  }
  return best;
}

void Viewport::bone_begin(NodeId id) {
  const NodeId root = bone_root();
  if (!root) return;
  const editor::Scene& sc = ed_.scene();
  if (!(bone_ik_on(root) && ik_end(sc, root, id))) {
    Json ids = Json::array();
    ids.push(double(id));
    Json a = Json::object();
    a.set("ids", std::move(ids));
    std::string error;
    ed_.run("selection.set", a, "editor", &error);
    return;
  }
  bone_node_ = id;
  bone_root_ = root;
  bone_plane_ = editor::node_world(sc, id).t;
  begin_edit("IK로 포즈 잡음");
  drag_ = Drag::Bone;
}

void Viewport::bone_drag(ImVec2 m) {
  if (!ed_.scene().get(bone_node_)) return;
  const xf::Ray ray = camera_.ray(m.x, m.y, view_);
  const DVec3 nrm = camera_.forward();
  const double den = xf::dot(ray.dir, nrm);
  if (std::abs(den) < 1e-9) return;
  const double t = xf::dot(bone_plane_ - ray.origin, nrm) / den;
  if (t <= 0) return;
  const DVec3 p = ray.at(t);
  Json target = Json::array();
  target.push(p.x);
  target.push(p.y);
  target.push(p.z);
  Json ik = Json::object();
  ik.set("node", double(bone_node_));
  ik.set("target", std::move(target));
  Json a = Json::object();
  a.set("id", double(bone_root_));
  a.set("ik", std::move(ik));
  std::string error;
  const Json r = ed_.run("anim.pose.set", a, "editor", &error);
  if (!r.is_null()) changed_ = true;
  char buf[96];
  std::snprintf(buf, sizeof buf, "IK %s", ed_.scene().get(bone_node_)->name.c_str());
  modal_text_ = error.empty() ? buf : error;
}

void Viewport::bone_end(bool cancel) {
  end_edit(cancel);
  drag_ = Drag::None;
  bone_node_ = bone_root_ = 0;
  modal_text_.clear();
}

void Viewport::bone_draw(ImDrawList* dl) {
  const NodeId root = bone_root();
  if (!root) return;
  const editor::Scene& sc = ed_.scene();
  const bool ik = bone_ik_on(root);
  const auto& sel = ed_.selection();
  const NodeId hot = drag_ == Drag::Bone ? bone_node_ : bone_hover_;
  const std::vector<NodeId> js = joints_of(sc, root);
  // 뼈 선: 부모 관절에서 자식 관절로
  for (NodeId id : js) {
    const editor::Node* n = sc.get(id);
    if (id == root || !n || !n->parent || !node_visible(id)) continue;
    ImVec2 a, b;
    if (to_screen(editor::node_world(sc, n->parent).t, &a) && to_screen(editor::node_world(sc, id).t, &b))
      dl->AddLine(a, b, kBone, 2.0f);
  }
  for (NodeId id : js) {
    if (!node_visible(id)) continue;
    ImVec2 s;
    if (!to_screen(editor::node_world(sc, id).t, &s)) continue;
    const bool picked = std::find(sel.begin(), sel.end(), id) != sel.end();
    const ImU32 c = id == hot ? kHotDot : picked ? kPicked : (ik && ik_end(sc, root, id)) ? kEnd : kDot;
    dl->AddCircleFilled(s, id == root ? kDotPx + 1.5f : kDotPx, c);
    dl->AddCircle(s, id == root ? kDotPx + 1.5f : kDotPx, IM_COL32(20, 20, 20, 220), 0, 1.0f);
  }
}

}  // namespace prism::ui
