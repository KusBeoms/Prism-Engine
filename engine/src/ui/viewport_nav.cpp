// 3D 뷰의 길 찾기·차로·군중 (C5-1 300–303).
//  - show_nav: 카메라 가까이 칸을 색으로 (걸을 수 있음 초록, 차도 파랑, 가파름 주황, 막힘 빨강). 같은 색이 이어지면 한 띠로.
//  - show_lanes·nav_lane_edit: 차로 연결을 화살표로 (켜짐 하늘, 꺼짐 빨강, 더한 것 보라).
//    고치기를 켜면 연결을 눌러 끄고 켜고(더한 것은 지우고), 노드에서 노드로 끌어 새 연결을 더한다.
//    모두 nav.lanes.* 명령을 부른다 (MCP와 같은 길, 실행 취소된다).
//  - 돌려 보는 중이면 사람(점)과 차(돌린 상자)를 그린다.
#include <algorithm>
#include <cmath>
#include <string>

#include "prism/editor/nav.hpp"
#include "prism/ui/viewport.hpp"

namespace prism::ui {
namespace {

constexpr float kNodePx = 6.0f;
constexpr float kEdgePx = 5.0f;
constexpr size_t kMaxQuads = 24000;
constexpr size_t kMaxEdges = 6000;
constexpr double kNavRadius = 140;  // 카메라 표적에서 이만큼 안의 타일만

float dist2(ImVec2 a, ImVec2 b) { return (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y); }
float seg_dist2(ImVec2 p, ImVec2 a, ImVec2 b) {
  const float dx = b.x - a.x, dy = b.y - a.y, l2 = dx * dx + dy * dy;
  const float t = l2 > 1e-6f ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / l2, 0.0f, 1.0f) : 0.0f;
  return dist2(p, {a.x + dx * t, a.y + dy * t});
}
ImU32 area_color(uint8_t a) {
  switch (a) {
    case editor::nav::kWalk: return IM_COL32(70, 210, 110, 70);
    case editor::nav::kRoad: return IM_COL32(80, 140, 240, 70);
    case editor::nav::kSteep: return IM_COL32(240, 160, 60, 80);
    default: return IM_COL32(230, 70, 70, 60);
  }
}
Json pt(DVec3 p) {
  Json j = Json::array();
  j.push(p.x);
  j.push(p.y);
  j.push(p.z);
  return j;
}

}  // namespace

bool Viewport::lane_edit_on() const {
  return ed_.settings().flag("nav_lane_edit", false) && tool_ == Tool::Select && !ed_.playing();
}

std::optional<ImVec2> Viewport::lane_node_screen(int node) const {
  const auto& g = ed_.nav().lanes;
  if (node < 0 || size_t(node) >= g.nodes.size()) return std::nullopt;
  ImVec2 s;
  if (!to_screen(g.nodes[size_t(node)].p + DVec3{0, 0.3, 0}, &s)) return std::nullopt;
  return s;
}

std::optional<ImVec2> Viewport::lane_edge_screen(int edge) const {
  const auto& g = ed_.nav().lanes;
  if (edge < 0 || size_t(edge) >= g.edges.size()) return std::nullopt;
  const auto a = lane_node_screen(g.edges[size_t(edge)].a), b = lane_node_screen(g.edges[size_t(edge)].b);
  if (!a || !b) return std::nullopt;
  return ImVec2{(a->x + b->x) * 0.5f, (a->y + b->y) * 0.5f};
}

void Viewport::lane_hit(ImVec2 m) {
  lane_node_hover_ = lane_edge_hover_ = -1;
  if (!lane_edit_on()) return;
  const auto& g = ed_.nav().lanes;
  float best = (kNodePx + 3) * (kNodePx + 3);
  for (size_t i = 0; i < g.nodes.size(); ++i)
    if (auto s = lane_node_screen(int(i)); s && dist2(*s, m) <= best) best = dist2(*s, m), lane_node_hover_ = int(i);
  if (lane_node_hover_ >= 0) return;
  best = kEdgePx * kEdgePx;
  for (size_t i = 0; i < g.edges.size(); ++i) {
    const auto a = lane_node_screen(g.edges[i].a), b = lane_node_screen(g.edges[i].b);
    if (!a || !b) continue;
    if (const float d = seg_dist2(m, *a, *b); d <= best) best = d, lane_edge_hover_ = int(i);
  }
}

void Viewport::lane_begin(ImVec2 m) {
  lane_from_node_ = lane_node_hover_;
  lane_from_edge_ = lane_edge_hover_;
  lane_press_ = m;
  drag_ = Drag::Lane;
}

void Viewport::lane_end(ImVec2 m, bool cancel) {
  drag_ = Drag::None;
  const int from_node = lane_from_node_, from_edge = lane_from_edge_;
  lane_from_node_ = lane_from_edge_ = -1;
  if (cancel) return;
  const auto& g = ed_.nav().lanes;
  std::string error;
  if (from_node >= 0 && dist2(m, lane_press_) > 36) {
    // 노드에서 노드로 끌기: 새 연결 (Shift면 양쪽)
    lane_hit(m);
    const int to = lane_node_hover_;
    if (to < 0 || to == from_node || size_t(to) >= g.nodes.size()) return;
    Json a = Json::object();
    a.set("a", pt(g.nodes[size_t(from_node)].p));
    a.set("b", pt(g.nodes[size_t(to)].p));
    a.set("two_way", ImGui::GetIO().KeyShift);
    ed_.run("nav.lanes.add", a, "editor", &error);
    return;
  }
  if (from_edge >= 0 && size_t(from_edge) < g.edges.size()) {
    const editor::nav::GEdge& e = g.edges[size_t(from_edge)];
    Json a = Json::object();
    Json keys = Json::array();
    keys.push(e.key);
    a.set("keys", std::move(keys));
    if (e.added) {
      ed_.run("nav.lanes.remove", a, "editor", &error);
    } else {
      a.set("on", !e.on);
      ed_.run("nav.lanes.set", a, "editor", &error);
    }
  }
}

void Viewport::nav_draw(ImDrawList* dl) {
  const editor::nav::Runtime& rt = ed_.nav();
  const Json& st = ed_.settings();
  const DVec3 tg = camera_.target;
  // 칸
  const editor::nav::NavMesh& mesh = ed_.shown_nav();
  if (st.flag("show_nav", false) && !mesh.empty()) {
    const double c = mesh.settings().cell;
    size_t quads = 0;
    for (const auto& [key, t] : mesh.tiles()) {
      const double ts = t.n * c;
      if (t.x0 + ts < tg.x - kNavRadius || t.x0 > tg.x + kNavRadius || t.z0 + ts < tg.z - kNavRadius || t.z0 > tg.z + kNavRadius) continue;
      for (int j = 0; j < t.n && quads < kMaxQuads; ++j) {
        int i = 0;
        while (i < t.n) {
          const size_t k0 = size_t(j) * size_t(t.n) + size_t(i);
          const uint8_t a = t.area[k0];
          int e = i + 1;
          while (e < t.n && t.area[size_t(j) * size_t(t.n) + size_t(e)] == a) ++e;
          const double y0 = double(t.y[k0]) + 0.06, y1 = double(t.y[size_t(j) * size_t(t.n) + size_t(e - 1)]) + 0.06;
          const double xa = t.x0 + i * c, xb = t.x0 + e * c, za = t.z0 + j * c, zb = za + c;
          ImVec2 p[4];
          if (to_screen({xa, y0, za}, &p[0]) && to_screen({xb, y1, za}, &p[1]) && to_screen({xb, y1, zb}, &p[2]) &&
              to_screen({xa, y0, zb}, &p[3])) {
            dl->AddQuadFilled(p[0], p[1], p[2], p[3], area_color(a));
            ++quads;
          }
          i = e;
        }
      }
      for (size_t i = 0; i < t.upper.size() && quads < kMaxQuads;) {  // 물체 위: 옆으로 이어지는 같은 높이를 한 띠로
        const auto& u = t.upper[i];
        size_t e = i + 1;
        while (e < t.upper.size() && t.upper[e].cell == u.cell + (e - i) && t.upper[e].cell % uint32_t(t.n) != 0 && t.upper[e].y == u.y) ++e;
        const double y = double(u.y) + 0.06, xa = t.x0 + (u.cell % uint32_t(t.n)) * c, xb = xa + double(e - i) * c, za = t.z0 + (u.cell / uint32_t(t.n)) * c;
        ImVec2 p[4];
        if (to_screen({xa, y, za}, &p[0]) && to_screen({xb, y, za}, &p[1]) && to_screen({xb, y, za + c}, &p[2]) && to_screen({xa, y, za + c}, &p[3])) {
          dl->AddQuadFilled(p[0], p[1], p[2], p[3], area_color(editor::nav::kWalk));
          ++quads;
        }
        i = e;
      }
    }
    for (const editor::AgentInfo& a : ed_.nav_agents()) {  // 게임 에이전트가 갈 길
      DVec3 from = a.feet;
      for (const DVec3& p : a.path) {
        draw_line(dl, from + DVec3{0, 0.1, 0}, p + DVec3{0, 0.1, 0}, IM_COL32(255, 220, 90, 230), 2.0f);
        from = p;
      }
    }
  }
  // 차로
  const bool editing = lane_edit_on();
  if (st.flag("show_lanes", false) || editing) {
    const auto& g = rt.lanes;
    size_t drawn = 0;
    const int hot_edge = drag_ == Drag::Lane ? lane_from_edge_ : lane_edge_hover_;
    for (size_t i = 0; i < g.edges.size() && drawn < kMaxEdges; ++i) {
      const auto& e = g.edges[i];
      const DVec3 a = g.nodes[size_t(e.a)].p + DVec3{0, 0.3, 0}, b = g.nodes[size_t(e.b)].p + DVec3{0, 0.3, 0};
      if (std::hypot(a.x - tg.x, a.z - tg.z) > kNavRadius * 2 && std::hypot(b.x - tg.x, b.z - tg.z) > kNavRadius * 2) continue;
      ++drawn;
      ImU32 col = !e.on ? IM_COL32(230, 80, 80, 200) : e.added ? IM_COL32(190, 120, 250, 230) : IM_COL32(90, 200, 240, 190);
      if (int(i) == hot_edge) col = IM_COL32(255, 255, 170, 255);
      draw_line(dl, a, b, col, int(i) == hot_edge ? 3.0f : 1.6f);
      // 화살촉 (한 방향이면 b쪽, 양쪽이면 둘 다)
      ImVec2 sa, sb;
      if (!to_screen(a, &sa) || !to_screen(b, &sb)) continue;
      auto head = [&](ImVec2 from, ImVec2 to) {
        const float dx = to.x - from.x, dy = to.y - from.y, l = std::sqrt(dx * dx + dy * dy);
        if (l < 14) return;
        const float ux = dx / l, uy = dy / l;
        const ImVec2 tip{from.x + dx * 0.7f, from.y + dy * 0.7f};
        dl->AddTriangleFilled(tip, {tip.x - ux * 8 - uy * 4, tip.y - uy * 8 + ux * 4}, {tip.x - ux * 8 + uy * 4, tip.y - uy * 8 - ux * 4}, col);
      };
      head(sa, sb);
      if (!e.one_way) head(sb, sa);
    }
    if (editing) {
      for (size_t i = 0; i < g.nodes.size(); ++i) {
        const auto s = lane_node_screen(int(i));
        if (!s) continue;
        const bool hot = int(i) == lane_node_hover_ || (drag_ == Drag::Lane && int(i) == lane_from_node_);
        dl->AddCircleFilled(*s, hot ? kNodePx : kNodePx * 0.55f, hot ? IM_COL32(255, 255, 170, 255) : IM_COL32(200, 230, 255, 200));
      }
      if (drag_ == Drag::Lane && lane_from_node_ >= 0)
        if (const auto s = lane_node_screen(lane_from_node_))
          dl->AddLine(*s, ImGui::GetIO().MousePos, IM_COL32(190, 120, 250, 230), 2.0f);
    }
  }
  // 사람·차
  if (rt.crowd.running()) {
    for (const auto& ag : rt.crowd.agents()) {
      if (ag.kind == 0) {
        ImVec2 s;
        if (to_screen(ag.pos + DVec3{0, 0.9, 0}, &s)) dl->AddCircleFilled(s, 3.0f, IM_COL32(255, 190, 90, 230));
        continue;
      }
      const DVec3 f{ag.dir.x * 2.2, 0, ag.dir.z * 2.2}, r{-ag.dir.z * 0.9, 0, ag.dir.x * 0.9};
      const DVec3 c = ag.pos + DVec3{0, 0.8, 0};
      ImVec2 p[4];
      if (to_screen(c + f + r, &p[0]) && to_screen(c + f - r, &p[1]) && to_screen(c - f - r, &p[2]) && to_screen(c - f + r, &p[3]))
        dl->AddQuadFilled(p[0], p[1], p[2], p[3], ag.speed < 0.1 ? IM_COL32(240, 90, 80, 230) : IM_COL32(240, 240, 250, 230));
    }
  }
}

}  // namespace prism::ui
