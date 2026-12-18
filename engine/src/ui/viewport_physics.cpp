// 3D 뷰의 충돌체 (C5-1 315·317):
//   설정 show_colliders를 켜면 모든 몸체의 충돌체를 선으로 그린다 (static 파랑, dynamic 초록, kinematic 주황, 고른 것은 노랑).
//   끄면 고른 노드의 충돌체만. 켠 채 몸체 하나를 고르면 상자는 면마다, 구는 반지름에 손잡이를 주고, 끌면 scene.set collider로
//   크기·가운데를 바꾼다 (맞은편 면은 그대로, 끌기 한 번은 기록 하나, 오른쪽 클릭은 취소). 그래서 MCP와 같은 길이다.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "prism/editor/colliders.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/ui/viewport.hpp"

namespace prism::ui {
namespace {

constexpr float kHandlePx = 7.0f;
constexpr ImU32 kStatic = IM_COL32(110, 160, 255, 150);
constexpr ImU32 kDynamic = IM_COL32(110, 240, 140, 210);
constexpr ImU32 kKinematic = IM_COL32(255, 170, 70, 210);
constexpr ImU32 kSelected = IM_COL32(255, 230, 90, 255);
constexpr ImU32 kHot = IM_COL32(255, 255, 170, 255);
constexpr size_t kMaxBodies = 4000;

ImU32 kind_color(editor::BodyKind k) {
  switch (k) {
    case editor::BodyKind::Dynamic: return kDynamic;
    case editor::BodyKind::Kinematic: return kKinematic;
    default: return kStatic;
  }
}
float dist2(ImVec2 a, ImVec2 b) { return (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y); }
Json num3(DVec3 v) {
  auto r = [](double x) { return std::round(x * 10000.0) / 10000.0; };
  const double xyz[3] = {r(v.x), r(v.y), r(v.z)};
  return Json::numbers(std::begin(xyz), std::end(xyz));
}

}  // namespace

bool Viewport::collider_handles_on() const {
  return ed_.settings().flag("show_colliders", false) && tool_ == Tool::Select && !ed_.playing();
}

// 손잡이 자리 (월드): 1..6 = 축 (h-1)/2의 +(홀수)·−(짝수) 면, 7 = 구 반지름 (카메라 오른쪽)
static std::optional<DVec3> handle_point(const editor::NodeBody& nb, int h, DVec3 cam_right) {
  const editor::phys::Body& b = nb.body;
  if (h == 7) {
    if (b.col.shape != editor::phys::Shape::Sphere) return std::nullopt;
    return b.pos + cam_right * b.col.radius;
  }
  if (b.col.shape != editor::phys::Shape::Box || nb.spec.shape != "box") return std::nullopt;
  const int axis = (h - 1) / 2;
  const double sg = (h % 2) ? 1.0 : -1.0;
  return b.pos + b.rot * (xf::axis(axis) * (sg * xf::get(b.col.half, axis)));
}

int Viewport::collider_hit(ImVec2 m) const {
  if (!collider_handles_on()) return 0;
  const auto& sel = ed_.selection();
  if (sel.size() != 1 || selection_locked() || !node_visible(sel[0])) return 0;
  const auto nb = editor::node_body(ed_.scene(), sel[0]);
  if (!nb) return 0;
  for (int h = 1; h <= 7; ++h) {
    const auto p = handle_point(*nb, h, camera_.right());
    ImVec2 s;
    if (p && to_screen(*p, &s) && dist2(s, m) <= (kHandlePx + 3) * (kHandlePx + 3)) return h;
  }
  return 0;
}

std::optional<ImVec2> Viewport::collider_handle_screen(int handle) const {
  if (!collider_handles_on()) return std::nullopt;
  const auto& sel = ed_.selection();
  if (sel.size() != 1 || !node_visible(sel[0])) return std::nullopt;
  const auto nb = editor::node_body(ed_.scene(), sel[0]);
  if (!nb) return std::nullopt;
  const auto p = handle_point(*nb, handle, camera_.right());
  ImVec2 s;
  if (!p || !to_screen(*p, &s)) return std::nullopt;
  return s;
}

void Viewport::collider_begin(int handle) {
  const auto& sel = ed_.selection();
  if (sel.size() != 1) return;
  const editor::Node* n = ed_.scene().get(sel[0]);
  if (!n) return;
  const editor::ColliderSpec s = editor::collider_spec(*n);
  collider_node_ = sel[0];
  collider_handle_ = handle;
  collider_center0_ = s.center;
  collider_size0_ = s.size;
  collider_radius0_ = s.radius;
  collider_shape0_ = s.shape;
  begin_edit(handle == 7 ? "충돌체 반지름 바꿈" : "충돌체 크기 바꿈");
  drag_ = Drag::Collider;
}

void Viewport::collider_drag(ImVec2 m) {
  const editor::Scene& sc = ed_.scene();
  if (!sc.get(collider_node_)) return;
  const xf::Affine w = editor::node_world(sc, collider_node_);
  const xf::Ray ray = camera_.ray(m.x, m.y, view_);
  DVec3 center = collider_center0_, size = collider_size0_;
  double radius = collider_radius0_;
  char buf[96];
  if (collider_handle_ == 7) {
    const DVec3 c = w.point(center);
    const DVec3 nrm = camera_.forward();
    const double den = xf::dot(ray.dir, nrm);
    if (std::abs(den) < 1e-9) return;
    const double t = xf::dot(c - ray.origin, nrm) / den;
    if (t <= 0) return;
    const double smax = std::max({xf::length(w.vector({1, 0, 0})), xf::length(w.vector({0, 1, 0})), xf::length(w.vector({0, 0, 1})), 1e-9});
    double r = xf::length(ray.at(t) - c);
    if (snapping()) r = std::round(r * 10.0) / 10.0;
    radius = std::clamp(r / smax, 0.005, 100000.0);
    std::snprintf(buf, sizeof buf, "반지름 %.2f m", radius * smax);
  } else {
    const int axis = (collider_handle_ - 1) / 2;
    const double sg = (collider_handle_ % 2) ? 1.0 : -1.0;
    const DVec3 e = xf::axis(axis);
    const double s = std::max(1e-9, xf::length(w.vector(e)));
    const DVec3 d = xf::normalize(w.vector(e)) * sg;
    const double h0 = xf::get(collider_size0_, axis) * 0.5;
    const DVec3 p0 = w.point(collider_center0_ + e * (sg * h0));
    // 면 선(p0 + d·t)과 마우스 광선이 가장 가까운 t
    const DVec3 w0 = p0 - ray.origin;
    const double b = xf::dot(d, ray.dir), dd = xf::dot(d, w0), ee = xf::dot(ray.dir, w0);
    const double den = 1.0 - b * b;
    if (den < 1e-9) return;
    double t = (b * ee - dd) / den;
    const double c0 = xf::get(collider_center0_, axis);
    const double face0 = c0 + sg * h0, opp = c0 - sg * h0;
    double face = face0 + sg * t / s;
    if (snapping()) face = opp + std::round((face - opp) / 0.1) * 0.1;
    if ((face - opp) * sg < 0.01) face = opp + sg * 0.01;  // 맞은편 면을 넘지 않는다
    xf::set(size, axis, std::abs(face - opp));
    xf::set(center, axis, (face + opp) * 0.5);
    std::snprintf(buf, sizeof buf, "충돌체 %s %.2f m", axis == 0 ? "X" : axis == 1 ? "Y" : "Z", std::abs(face - opp) * s);
  }
  Json v = Json::object();
  v.set("shape", collider_shape0_);
  v.set("center", num3(center));
  v.set("size", num3(size));
  v.set("radius", std::round(radius * 10000.0) / 10000.0);
  Json ids = Json::array();
  ids.push(double(collider_node_));
  Json a = Json::object();
  a.set("ids", std::move(ids));
  a.set("component", "collider");
  a.set("value", std::move(v));
  std::string error;
  if (!ed_.run("scene.set", a, "editor", &error).is_null()) changed_ = true;
  modal_text_ = buf;
}

void Viewport::collider_end(bool cancel) {
  end_edit(cancel);
  drag_ = Drag::None;
  collider_handle_ = 0;
  collider_node_ = 0;
  modal_text_.clear();
}

void Viewport::collider_draw(ImDrawList* dl) {
  const editor::Scene& sc = ed_.scene();
  const auto& sel = ed_.selection();
  const bool all = ed_.settings().flag("show_colliders", false);
  auto draw_one = [&](const editor::NodeBody& nb, bool on) {
    const ImU32 col = on ? kSelected : kind_color(nb.kind);
    for (const auto& [a, b] : editor::phys::wire_lines(nb.body, 24)) draw_line(dl, a, b, col, on ? 1.8f : 1.0f);
  };
  if (all) {
    size_t drawn = 0;
    for (const editor::NodeBody& nb : editor::scene_bodies(sc)) {
      if (!node_visible(nb.id)) continue;
      if (++drawn > kMaxBodies) break;
      draw_one(nb, std::find(sel.begin(), sel.end(), nb.id) != sel.end());
    }
  } else {
    // 고른 것 가운데 몸체·충돌체가 붙은 것만
    for (NodeId id : sel) {
      const editor::Node* n = sc.get(id);
      if (!n || (!n->components["body"].is_obj() && !n->components["collider"].is_obj()) || !node_visible(id)) continue;
      if (const auto nb = editor::node_body(sc, id)) draw_one(*nb, true);
    }
  }
  // 손잡이
  if (!collider_handles_on() || sel.size() != 1) return;
  const auto nb = editor::node_body(sc, sel[0]);
  if (!nb || !node_visible(sel[0])) return;
  const int hot = drag_ == Drag::Collider ? collider_handle_ : collider_hover_;
  for (int h = 1; h <= 7; ++h) {
    const auto p = handle_point(*nb, h, camera_.right());
    ImVec2 s;
    if (!p || !to_screen(*p, &s)) continue;
    const ImU32 c = hot == h ? kHot : kSelected;
    dl->AddRectFilled({s.x - kHandlePx * 0.6f, s.y - kHandlePx * 0.6f}, {s.x + kHandlePx * 0.6f, s.y + kHandlePx * 0.6f}, c);
    dl->AddRect({s.x - kHandlePx * 0.6f - 1, s.y - kHandlePx * 0.6f - 1}, {s.x + kHandlePx * 0.6f + 1, s.y + kHandlePx * 0.6f + 1},
                IM_COL32(30, 30, 30, 200));
  }
}

}  // namespace prism::ui
