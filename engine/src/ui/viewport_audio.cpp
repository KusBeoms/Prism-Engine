// 3D 뷰의 소리 범위 (C5-1 343): 고른 소리 노드의 가까운 거리(안쪽 원, 다 들림)·먼 거리(바깥 원, 안 들림)를
// 카메라를 마주 보는 원과 바닥 원으로 그린다. 원 위 손잡이를 끌면 scene.set sound로 거리를 바꾼다
// (끌기 한 번은 기록 하나, 오른쪽 클릭은 취소, 맞물림이면 0.5 m씩). 그래서 MCP와 같은 길이다.
// 설정 show_sounds를 켜면 고르지 않은 소리의 범위도 흐리게 그린다. 재생 중인 소리는 표시가 밝다.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "prism/editor/audio.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/ui/viewport.hpp"

namespace prism::ui {
namespace {

constexpr float kHandlePx = 7.0f;
constexpr ImU32 kMin = IM_COL32(90, 230, 210, 230);
constexpr ImU32 kMax = IM_COL32(90, 190, 230, 170);
constexpr ImU32 kFaint = IM_COL32(90, 210, 200, 70);
constexpr ImU32 kHot = IM_COL32(255, 255, 170, 255);
constexpr size_t kMaxSounds = 500;

float dist2(ImVec2 a, ImVec2 b) { return (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y); }

}  // namespace

bool Viewport::sound_handles_on() const { return tool_ == Tool::Select && !ed_.playing(); }

// 고른 소리 노드 하나 (아니면 0)
NodeId Viewport::sound_selected() const {
  const auto& sel = ed_.selection();
  if (sel.size() != 1 || selection_locked() || !node_visible(sel[0])) return 0;
  const editor::Node* n = ed_.scene().get(sel[0]);
  return n && n->components["sound"].is_obj() ? sel[0] : 0;
}

// 손잡이 1 = 가까운 거리, 2 = 먼 거리: 소리 자리에서 카메라 오른쪽으로 그 거리
std::optional<ImVec2> Viewport::sound_handle_screen(int handle) const {
  if (!sound_handles_on() || handle < 1 || handle > 2) return std::nullopt;
  const NodeId id = sound_selected();
  if (!id) return std::nullopt;
  const editor::Node* n = ed_.scene().get(id);
  const editor::audio::Spec s = editor::audio::spec_of(n->components["sound"]);
  const DVec3 c = editor::node_world(ed_.scene(), id).t;
  ImVec2 out;
  if (!to_screen(c + camera_.right() * (handle == 1 ? s.min_distance : s.max_distance), &out)) return std::nullopt;
  return out;
}

int Viewport::sound_hit(ImVec2 m) const {
  for (int h = 2; h >= 1; --h)  // 겹치면 안쪽 원을 먼저 (작은 원은 잡기 어렵다)
    if (const auto s = sound_handle_screen(3 - h); s && dist2(*s, m) <= (kHandlePx + 3) * (kHandlePx + 3)) return 3 - h;
  return 0;
}

void Viewport::sound_begin(int handle) {
  sound_node_ = sound_selected();
  if (!sound_node_) return;
  sound_handle_ = handle;
  begin_edit(handle == 1 ? "소리 가까운 거리 바꿈" : "소리 먼 거리 바꿈");
  drag_ = Drag::Sound;
}

void Viewport::sound_drag(ImVec2 m) {
  const editor::Scene& sc = ed_.scene();
  const editor::Node* n = sc.get(sound_node_);
  if (!n || !n->components["sound"].is_obj()) return;
  const DVec3 c = editor::node_world(sc, sound_node_).t;
  const xf::Ray ray = camera_.ray(m.x, m.y, view_);
  const DVec3 nrm = camera_.forward();
  const double den = xf::dot(ray.dir, nrm);
  if (std::abs(den) < 1e-9) return;
  const double t = xf::dot(c - ray.origin, nrm) / den;
  if (t <= 0) return;
  double r = xf::length(ray.at(t) - c);
  r = snapping() ? std::round(r * 2.0) / 2.0 : std::round(r * 1000.0) / 1000.0;
  Json v = n->components["sound"];
  // 저장된 값으로 맞춘다 (spec_of는 먼 거리를 가까운 거리보다 조금 크게 고쳐 읽어, 그걸로 막으면 끌수록 밀려난다)
  const double cur_min = std::max(0.0, v.num("min_distance", 2.0)), cur_max = v.num("max_distance", 25.0);
  char buf[96];
  if (sound_handle_ == 1) {
    r = std::clamp(r, 0.0, std::max(0.0, cur_max));
    v.set("min_distance", r);
    std::snprintf(buf, sizeof buf, "가까운 거리 %.2f m", r);
  } else {
    r = std::clamp(r, std::max(cur_min, 0.01), 100000.0);
    v.set("max_distance", r);
    std::snprintf(buf, sizeof buf, "먼 거리 %.2f m", r);
  }
  Json ids = Json::array();
  ids.push(double(sound_node_));
  Json a = Json::object();
  a.set("ids", std::move(ids));
  a.set("component", "sound");
  a.set("value", std::move(v));
  std::string error;
  if (!ed_.run("scene.set", a, "editor", &error).is_null()) changed_ = true;
  modal_text_ = buf;
}

void Viewport::sound_end(bool cancel) {
  end_edit(cancel);
  drag_ = Drag::None;
  sound_handle_ = 0;
  sound_node_ = 0;
  modal_text_.clear();
}

void Viewport::sound_draw(ImDrawList* dl) {
  const editor::Scene& sc = ed_.scene();
  const auto& sel = ed_.selection();
  const bool all = ed_.settings().flag("show_sounds", false);
  const DVec3 right = camera_.right(), up = camera_.up();
  auto ring = [&](DVec3 c, double r, DVec3 a, DVec3 b, ImU32 col, float th) {
    if (r <= 1e-6) return;
    constexpr int kSeg = 48;
    DVec3 prev = c + a * r;
    for (int i = 1; i <= kSeg; ++i) {
      const double ang = double(i) / kSeg * 6.283185307179586;
      const DVec3 p = c + (a * std::cos(ang) + b * std::sin(ang)) * r;
      draw_line(dl, prev, p, col, th);
      prev = p;
    }
  };
  const auto voices = ed_.audio().voices();
  auto playing = [&](NodeId id) {
    for (const auto& v : voices)
      if (v.id == id && v.playing) return true;
    return false;
  };
  size_t drawn = 0;
  for (const NodeId id : sc.with("sound")) {
    const editor::Node& n = *sc.get(id);
    if (!n.components["sound"].is_obj() || !node_visible(id)) continue;
    const bool picked = std::find(sel.begin(), sel.end(), id) != sel.end();
    if (!picked && !all) continue;
    if (++drawn > kMaxSounds) break;
    const editor::audio::Spec s = editor::audio::spec_of(n.components["sound"]);
    const DVec3 c = editor::node_world(sc, id).t;
    const bool on = playing(id);
    if (picked) {
      ring(c, s.min_distance, right, up, kMin, on ? 2.0f : 1.4f);
      ring(c, s.max_distance, right, up, kMax, on ? 1.8f : 1.2f);
      ring(c, s.max_distance, {1, 0, 0}, {0, 0, 1}, kFaint, 1.0f);  // 바닥 원
    } else {
      ring(c, s.max_distance, right, up, on ? kMax : kFaint, 1.0f);
    }
  }
  // 손잡이
  const int hot = drag_ == Drag::Sound ? sound_handle_ : sound_hover_;
  for (int h = 1; h <= 2; ++h) {
    const auto p = sound_handle_screen(h);
    if (!p) continue;
    const ImVec2 s = *p;
    const ImU32 col = hot == h ? kHot : (h == 1 ? kMin : kMax);
    dl->AddCircleFilled(s, kHandlePx * 0.7f, col);
    dl->AddCircle(s, kHandlePx * 0.7f + 1, IM_COL32(30, 30, 30, 200));
  }
}

}  // namespace prism::ui
