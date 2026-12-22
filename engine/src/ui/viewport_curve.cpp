// 3D 뷰의 곡선 점 끌기: 고른 곡선 노드(곡선 강, 배열 경로)의 점을 잡고 끌면 curve.point로 옮긴다.
// 그냥 끌면 그 점 높이의 수평면 위로, Shift를 누르면 위아래로 움직인다. 끌기 한 번은 기록 하나, 오른쪽 클릭은 취소,
// 맞물림이면 0.5 m씩. 점 끼우기·빼기는 물 패널이나 같은 명령(MCP)으로 한다.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "prism/editor/geometry.hpp"
#include "prism/ui/viewport.hpp"

namespace prism::ui {
namespace {

constexpr float kPointPx = 7.0f;
constexpr ImU32 kPoint = IM_COL32(255, 170, 40, 255);
constexpr ImU32 kFirst = IM_COL32(120, 220, 120, 255);  // 강이 시작하는 점
constexpr ImU32 kHot = IM_COL32(255, 255, 170, 255);

}  // namespace

// 고른 곡선 노드 하나 (아니면 0)
NodeId Viewport::curve_selected() const {
  const auto& sel = ed_.selection();
  if (tool_ != Tool::Select || ed_.playing() || sel.size() != 1 || selection_locked() || !node_visible(sel[0])) return 0;
  const editor::Node* n = ed_.scene().get(sel[0]);
  return n && n->components["curve"].is_obj() ? sel[0] : 0;
}

std::vector<DVec3> Viewport::curve_control_points(NodeId id) const {
  std::vector<DVec3> out;
  const editor::Node* n = ed_.scene().get(id);
  if (!n) return out;
  const xf::Affine w = editor::node_world(ed_.scene(), id);
  const Json& pts = n->components["curve"]["points"];
  if (!pts.is_arr()) return out;
  for (const Json& q : pts.arr())
    out.push_back(q.is_arr() && q.size() == 3 ? w.point({q[0].as_num(), q[1].as_num(), q[2].as_num()}) : w.t);
  return out;
}

std::optional<ImVec2> Viewport::curve_point_screen(int index) const {
  const NodeId id = curve_selected();
  if (!id || index < 0) return std::nullopt;
  const auto pts = curve_control_points(id);
  ImVec2 s;
  if (size_t(index) >= pts.size() || !to_screen(pts[size_t(index)], &s)) return std::nullopt;
  return s;
}

int Viewport::curve_hit(ImVec2 m) const {
  const NodeId id = curve_selected();
  if (!id) return -1;
  int best = -1;
  float best_d = (kPointPx + 3) * (kPointPx + 3);
  const auto pts = curve_control_points(id);
  for (size_t i = 0; i < pts.size(); ++i) {
    ImVec2 s;
    if (!to_screen(pts[i], &s)) continue;
    const float d = (s.x - m.x) * (s.x - m.x) + (s.y - m.y) * (s.y - m.y);
    if (d > best_d) continue;
    best_d = d;
    best = int(i);
  }
  return best;
}

void Viewport::curve_begin(int index) {
  curve_node_ = curve_selected();
  if (!curve_node_) return;
  curve_point_ = index;
  begin_edit("곡선 점 옮기기");
  drag_ = Drag::Curve;
}

void Viewport::curve_drag(ImVec2 m, bool vertical) {
  const auto pts = curve_control_points(curve_node_);
  if (curve_point_ < 0 || size_t(curve_point_) >= pts.size()) return;
  DVec3 p = pts[size_t(curve_point_)];
  const xf::Ray ray = camera_.ray(m.x, m.y, view_);
  auto snap = [&](double v) { return snapping() ? std::round(v * 2.0) / 2.0 : std::round(v * 1000.0) / 1000.0; };
  if (vertical) {
    p.y = snap(p.y + (xf::closest_on_line(ray, p, {0, 1, 0})));
  } else {
    if (std::abs(ray.dir.y) < 1e-4) return;  // 수평선 쪽: 끝없이 멀어진다
    const double t = (p.y - ray.origin.y) / ray.dir.y;
    if (t <= 0 || t > 20000) return;
    const DVec3 q = ray.at(t);
    p.x = snap(q.x);
    p.z = snap(q.z);
  }
  Json a = Json::object();
  a.set("id", double(curve_node_));
  a.set("index", double(curve_point_));
  const double v[3] = {p.x, p.y, p.z};
  a.set("at", Json::numbers(v, v + 3));
  std::string error;
  if (!ed_.run("curve.point", a, "editor", &error).is_null()) changed_ = true;
  char buf[96];
  std::snprintf(buf, sizeof buf, "점 %d  %.2f, %.2f, %.2f", curve_point_ + 1, p.x, p.y, p.z);
  modal_text_ = buf;
}

void Viewport::curve_end(bool cancel) {
  end_edit(cancel);
  drag_ = Drag::None;
  curve_node_ = 0;
  curve_point_ = -1;
  modal_text_.clear();
}

void Viewport::curve_draw(ImDrawList* dl) {
  const NodeId id = curve_selected();
  if (!id) return;
  const auto pts = curve_control_points(id);
  const int hot = drag_ == Drag::Curve ? curve_point_ : curve_hover_;
  for (size_t i = 0; i < pts.size(); ++i) {
    ImVec2 s;
    if (!to_screen(pts[i], &s)) continue;
    dl->AddCircleFilled(s, kPointPx * 0.8f, int(i) == hot ? kHot : i == 0 ? kFirst : kPoint);
    dl->AddCircle(s, kPointPx * 0.8f + 1, IM_COL32(30, 30, 30, 200));
  }
}

}  // namespace prism::ui
