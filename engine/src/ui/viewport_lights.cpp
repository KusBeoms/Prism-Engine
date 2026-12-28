// 3D 뷰의 광원 표시와 손잡이 (C3a 178):
//   모든 광원 자리에 작은 표시를 그린다(꺼진 것은 회색). 광원 하나를 고르면 범위 구, 스포트 원뿔, 면광 모양, 방향 화살표를 그리고
//   손잡이 셋을 준다: 범위(구 위의 점), 원뿔 각도(원뿔 가장자리 점), 방향(화살표 끝). 끌면 scene.set·light.aim 명령으로 바꾼다
//   (끌기 한 번은 기록 하나, 오른쪽 클릭은 취소). 그래서 MCP와 같은 길이고 되돌리기가 된다.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "prism/editor/geometry.hpp"
#include "prism/editor/lights.hpp"
#include "prism/ui/viewport.hpp"

namespace prism::ui {
namespace {

constexpr float kHandlePx = 8.0f;
constexpr ImU32 kLightOn = IM_COL32(255, 225, 120, 235);
constexpr ImU32 kLightOff = IM_COL32(150, 150, 150, 200);
constexpr ImU32 kLightSel = IM_COL32(255, 180, 60, 255);
constexpr ImU32 kLightHot = IM_COL32(255, 255, 140, 255);

float dist2(ImVec2 a, ImVec2 b) { return (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y); }

// v에 수직인 두 단위 벡터
void basis(DVec3 v, DVec3* u, DVec3* w) {
  const DVec3 a = std::abs(v.y) < 0.9 ? DVec3{0, 1, 0} : DVec3{1, 0, 0};
  *u = xf::normalize(xf::cross(v, a));
  *w = xf::cross(v, *u);
}

Json num3(DVec3 v) {
  const double xyz[3] = {v.x, v.y, v.z};
  return Json::numbers(std::begin(xyz), std::end(xyz));
}

}  // namespace

std::optional<Viewport::LightFrame> Viewport::light_frame(NodeId id) const {
  const editor::Scene& sc = ed_.scene();
  const editor::Node* n = sc.get(id);
  if (!n || !n->components["light"].is_obj()) return std::nullopt;
  LightFrame f;
  f.id = id;
  f.s = editor::light_settings(n->components["light"]);
  const xf::Affine w = node_world(sc, id);
  f.pos = w.point({0, 0, 0});
  f.forward = xf::normalize(w.vector({0, -1, 0}));
  f.right = xf::normalize(w.vector({1, 0, 0}));
  if (xf::length(f.forward) < 0.5) f.forward = {0, -1, 0};
  if (xf::length(f.right) < 0.5) f.right = {1, 0, 0};
  return f;
}

// 고른 것이 광원 하나면 그 광원 (손잡이를 준다)
std::optional<Viewport::LightFrame> Viewport::light_selected() const {
  const auto& sel = ed_.selection();
  if (sel.size() != 1 || selection_locked() || !node_visible(sel[0])) return std::nullopt;
  return light_frame(sel[0]);
}

DVec3 Viewport::light_handle_point(const LightFrame& f, int handle) const {
  using gfx::LightType;
  const double L = gizmo_world_size();
  if (handle == kLightRange) return f.pos + camera_.right() * f.s.range;
  if (handle == kLightCone) {
    const double half = f.s.cone_deg * 0.5 * xf::kDeg;
    const double d = std::min(f.s.range, L * 3.0);
    DVec3 u, w;
    basis(f.forward, &u, &w);
    // 카메라 쪽에서 잘 보이는 가장자리 (카메라 오른쪽에 가까운 쪽)
    DVec3 side = camera_.right() - f.forward * xf::dot(camera_.right(), f.forward);
    side = xf::length(side) > 1e-6 ? xf::normalize(side) : u;
    return f.pos + f.forward * (d * std::cos(half)) + side * (d * std::sin(half));
  }
  // 방향 화살표 끝
  const bool directional = f.s.type == LightType::Directional;
  return f.pos + f.forward * (directional ? L * 1.6 : std::min(L * 1.6, std::max(f.s.range * 0.5, L * 0.8)));
}

bool Viewport::light_has_handle(const LightFrame& f, int handle) const {
  using gfx::LightType;
  const LightType t = f.s.type;
  if (t == LightType::Sky) return false;
  if (handle == kLightRange) return t != LightType::Directional;
  if (handle == kLightCone) return t == LightType::Spot;
  return t != LightType::Point;  // 점광원은 방향이 없다
}

std::optional<ImVec2> Viewport::light_handle_screen(int handle) const {
  const auto f = light_selected();
  if (!f || !light_has_handle(*f, handle)) return std::nullopt;
  ImVec2 p;
  if (!to_screen(light_handle_point(*f, handle), &p)) return std::nullopt;
  return p;
}

int Viewport::light_hit(ImVec2 m) const {
  if (tool_ != Tool::Select) return 0;
  const auto f = light_selected();
  if (!f) return 0;
  for (int h : {kLightAim, kLightCone, kLightRange}) {
    if (!light_has_handle(*f, h)) continue;
    ImVec2 p;
    if (to_screen(light_handle_point(*f, h), &p) && dist2(p, m) <= (kHandlePx + 3) * (kHandlePx + 3)) return h;
  }
  return 0;
}

void Viewport::light_begin(int handle, ImVec2) {
  const auto f = light_selected();
  if (!f) return;
  light_drag_node_ = f->id;
  light_handle_ = handle;
  begin_edit(handle == kLightRange ? "광원 범위 바꿈" : handle == kLightCone ? "스포트 각도 바꿈" : "광원 방향 바꿈");
  drag_ = Drag::Light;
}

void Viewport::light_drag(ImVec2 m) {
  const auto f = light_frame(light_drag_node_);
  if (!f) return;
  const xf::Ray ray = camera_.ray(m.x, m.y, view_);
  std::string error;
  Json ids = Json::array();
  ids.push(double(f->id));
  auto set = [&](const char* key, double v) {
    Json a = Json::object();
    a.set("ids", ids);
    a.set("component", "light");
    a.set("key", key);
    a.set("value", v);
    if (!ed_.run("scene.set", a, "editor", &error).is_null()) changed_ = true;
  };
  if (light_handle_ == kLightRange) {
    // 광원을 지나고 카메라를 바라보는 평면 위에서 광원까지 거리
    const DVec3 n = camera_.forward();
    const double den = xf::dot(ray.dir, n);
    if (std::abs(den) < 1e-9) return;
    const double t = xf::dot(f->pos - ray.origin, n) / den;
    if (t <= 0) return;
    double r = xf::length(ray.at(t) - f->pos);
    if (snapping()) r = std::round(r);
    r = std::clamp(r, 0.1, 100000.0);
    set("range", std::round(r * 100) / 100);
    char buf[64];
    std::snprintf(buf, sizeof buf, "범위 %.2f m", r);
    modal_text_ = buf;
  } else if (light_handle_ == kLightCone) {
    // 광선과 원뿔 축(광원 forward) 사이 가장 가까운 점에서 각도
    const DVec3 a = f->pos, u = f->forward, w0 = ray.origin - a;
    const double B = xf::dot(u, ray.dir), D = xf::dot(u, w0), E = xf::dot(ray.dir, w0);
    // 광선 위 매개변수 (축과 가장 가까운 점)
    const double den = 1.0 - B * B;
    const double tr = den > 1e-9 ? (D * B - E) / den : 0.0;
    const DVec3 q = ray.at(std::max(0.0, tr));
    const double along = xf::dot(q - a, u);
    const double perp = xf::length((q - a) - u * along);
    double cone = 2.0 * std::atan2(perp, std::max(1e-6, along)) / xf::kDeg;
    if (snapping()) cone = std::round(cone / 5.0) * 5.0;
    cone = std::clamp(cone, 1.0, 179.0);
    set("cone_deg", std::round(cone * 10) / 10);
    if (f->s.inner_deg > cone) set("inner_deg", std::round(cone * 10) / 10);
    char buf[64];
    std::snprintf(buf, sizeof buf, "원뿔 %.1f°", cone);
    modal_text_ = buf;
  } else {
    // 방향: 광원을 지나고 카메라를 바라보는 평면에 마우스를 놓고 그쪽으로 돌린다
    const DVec3 n = camera_.forward();
    const double den = xf::dot(ray.dir, n);
    DVec3 dir;
    if (std::abs(den) > 1e-9 && xf::dot(f->pos - ray.origin, n) / den > 0) {
      const DVec3 p = ray.at(xf::dot(f->pos - ray.origin, n) / den);
      dir = p - f->pos;
      // 화면 깊이는 처음 방향의 깊이를 둔다 (평면 위에서만 움직이면 앞뒤로 못 돌린다)
      const double depth = xf::dot(f->forward, n);
      const double len = xf::length(dir);
      if (len < 1e-6) return;
      dir = xf::normalize(dir) * std::sqrt(std::max(0.0, 1.0 - depth * depth)) + n * depth;
    } else {
      return;
    }
    if (xf::length(dir) < 1e-6) return;
    Json a = Json::object();
    a.set("ids", ids);
    a.set("direction", num3(xf::normalize(dir)));
    if (!ed_.run("light.aim", a, "editor", &error).is_null()) changed_ = true;
    const DVec3 d = xf::normalize(dir);
    char buf[96];
    std::snprintf(buf, sizeof buf, "방향 %.2f, %.2f, %.2f", d.x, d.y, d.z);
    modal_text_ = buf;
  }
}

void Viewport::light_end(bool cancel) {
  end_edit(cancel);
  drag_ = Drag::None;
  light_handle_ = 0;
  light_drag_node_ = 0;
  modal_text_.clear();
}

void Viewport::light_draw(ImDrawList* dl) {
  using gfx::LightType;
  const editor::Scene& sc = ed_.scene();
  const auto& sel = ed_.selection();
  const double L = gizmo_world_size();
  for (const NodeId id : sc.with("light")) {
    const editor::Node& n = *sc.get(id);
    if (!n.components["light"].is_obj() || !node_visible(id)) continue;
    const auto f = light_frame(id);
    if (!f) continue;
    ImVec2 p;
    if (!to_screen(f->pos, &p)) continue;
    const bool on = std::find(sel.begin(), sel.end(), id) != sel.end();
    const ImU32 col = !f->s.enabled ? kLightOff : on ? kLightSel : kLightOn;
    // 표시: 동그라미와 빛살 (종류마다 조금 다르게)
    const DVec3 c = editor::light_color(f->s);
    const float mx = float(std::max({c.x, c.y, c.z, 1e-6}));
    const ImU32 fill = f->s.enabled ? IM_COL32(int(255 * c.x / mx), int(255 * c.y / mx), int(255 * c.z / mx), 220)
                                    : IM_COL32(90, 90, 90, 200);
    dl->AddCircleFilled(p, 6.0f, fill);
    dl->AddCircle(p, 7.0f, col, 16, on ? 2.0f : 1.2f);
    if (f->s.type == LightType::Sky) {
      dl->AddCircle(p, 11.0f, col, 24, 1.0f);
    } else {
      for (int k = 0; k < 8; ++k) {
        const float a = float(k) * 3.14159265f / 4.0f;
        dl->AddLine({p.x + std::cos(a) * 9.0f, p.y + std::sin(a) * 9.0f}, {p.x + std::cos(a) * 13.0f, p.y + std::sin(a) * 13.0f},
                    col, 1.2f);
      }
    }
    if (!on || f->s.type == LightType::Sky) continue;
    const ImU32 line = (kLightSel & 0x00FFFFFF) | 0xB0000000;
    // 범위 구: 큰 원 셋
    if (f->s.type != LightType::Directional) {
      const DVec3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
      for (int i = 0; i < 3; ++i) {
        const DVec3 u = axes[(i + 1) % 3], v = axes[(i + 2) % 3];
        for (int k = 0; k < 48; ++k) {
          const double a0 = k * 2.0 * xf::kPiD / 48, a1 = (k + 1) * 2.0 * xf::kPiD / 48;
          draw_line(dl, f->pos + (u * std::cos(a0) + v * std::sin(a0)) * f->s.range,
                    f->pos + (u * std::cos(a1) + v * std::sin(a1)) * f->s.range, (line & 0x00FFFFFF) | 0x60000000, 1.0f);
        }
      }
    }
    DVec3 u, w;
    basis(f->forward, &u, &w);
    // 스포트 원뿔 (바깥과 안쪽)
    if (f->s.type == LightType::Spot) {
      const double d = std::min(f->s.range, L * 3.0);
      for (double deg : {f->s.cone_deg, std::min(f->s.inner_deg, f->s.cone_deg)}) {
        const double half = deg * 0.5 * xf::kDeg;
        const DVec3 c0 = f->pos + f->forward * (d * std::cos(half));
        const double r = d * std::sin(half);
        const bool outer = deg == f->s.cone_deg;
        const ImU32 cc = outer ? line : (line & 0x00FFFFFF) | 0x70000000;
        for (int k = 0; k < 40; ++k) {
          const double a0 = k * 2.0 * xf::kPiD / 40, a1 = (k + 1) * 2.0 * xf::kPiD / 40;
          draw_line(dl, c0 + (u * std::cos(a0) + w * std::sin(a0)) * r, c0 + (u * std::cos(a1) + w * std::sin(a1)) * r, cc,
                    outer ? 1.5f : 1.0f);
        }
        if (outer)
          for (int k = 0; k < 4; ++k) {
            const double a = k * xf::kPiD / 2;
            draw_line(dl, f->pos, c0 + (u * std::cos(a) + w * std::sin(a)) * r, cc, 1.2f);
          }
      }
    }
    // 면광 모양
    if (f->s.type == LightType::Rect || f->s.type == LightType::Disk) {
      const DVec3 r = f->right, up = xf::normalize(xf::cross(f->forward, f->right));
      const double hw = f->s.width * 0.5, hh = (f->s.type == LightType::Disk ? f->s.width : f->s.height) * 0.5;
      if (f->s.type == LightType::Rect) {
        const DVec3 q[4] = {f->pos + r * hw + up * hh, f->pos - r * hw + up * hh, f->pos - r * hw - up * hh,
                            f->pos + r * hw - up * hh};
        for (int k = 0; k < 4; ++k) draw_line(dl, q[k], q[(k + 1) % 4], kLightSel, 2.0f);
      } else {
        for (int k = 0; k < 40; ++k) {
          const double a0 = k * 2.0 * xf::kPiD / 40, a1 = (k + 1) * 2.0 * xf::kPiD / 40;
          draw_line(dl, f->pos + (r * std::cos(a0) + up * std::sin(a0)) * hw, f->pos + (r * std::cos(a1) + up * std::sin(a1)) * hw,
                    kLightSel, 2.0f);
        }
      }
    }
    // 방향 화살표 (점광원 말고)
    if (f->s.type != LightType::Point) {
      const DVec3 tip = light_handle_point(*f, kLightAim);
      draw_line(dl, f->pos, tip, kLightSel, 2.0f);
      if (f->s.type == LightType::Directional)
        for (int k = 0; k < 4; ++k) {
          const DVec3 off = (k % 2 ? u : w) * ((k < 2 ? 1.0 : -1.0) * L * 0.25);
          draw_line(dl, f->pos + off, tip + off, (kLightSel & 0x00FFFFFF) | 0x90000000, 1.2f);
        }
    }
    // 손잡이 (고른 광원 하나일 때만)
    if (sel.size() != 1 || tool_ != Tool::Select) continue;
    const int hot = drag_ == Drag::Light ? light_handle_ : light_hover_;
    for (int h : {kLightRange, kLightCone, kLightAim}) {
      if (!light_has_handle(*f, h)) continue;
      ImVec2 hp;
      if (!to_screen(light_handle_point(*f, h), &hp)) continue;
      const ImU32 hc = hot == h ? kLightHot : kLightSel;
      if (h == kLightAim) {
        // 화살촉
        ImVec2 base;
        if (to_screen(f->pos, &base)) {
          const float dx = hp.x - base.x, dy = hp.y - base.y, len = std::max(1.0f, std::sqrt(dx * dx + dy * dy));
          const float ux = dx / len, uy = dy / len;
          dl->AddTriangleFilled({hp.x + ux * 12, hp.y + uy * 12}, {hp.x - uy * 6, hp.y + ux * 6}, {hp.x + uy * 6, hp.y - ux * 6}, hc);
        }
      } else if (h == kLightCone) {
        dl->AddQuadFilled({hp.x, hp.y - kHandlePx}, {hp.x + kHandlePx, hp.y}, {hp.x, hp.y + kHandlePx}, {hp.x - kHandlePx, hp.y}, hc);
      } else {
        dl->AddCircleFilled(hp, kHandlePx * 0.8f, hc);
        dl->AddCircle(hp, kHandlePx * 0.8f + 1.5f, IM_COL32(30, 30, 30, 200), 16, 1.0f);
      }
    }
  }
}

}  // namespace prism::ui
