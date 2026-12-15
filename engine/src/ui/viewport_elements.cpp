// 3D 뷰의 요소 편집 (Tab): 고른 메시 노드의 점(1)·선(2)·면(3)을 클릭으로 고르고(Shift 더하기, Ctrl 빼기, Ctrl+A 모두),
// 끌거나 G 다음 X/Y/Z·숫자·Enter로 옮긴다. 도구 막대에서 숫자로 옮기기와 면 떼어 내기도 한다.
// 메시를 바꾸는 일은 모두 mesh.edit.move·mesh.detach 명령으로 하므로 되돌리기 하나씩이고 MCP와 같은 길이다.
#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <string>

#include "prism/ui/viewport.hpp"

namespace prism::ui {
namespace {

constexpr size_t kMaxDrawEdges = 60000;  // 이보다 많으면 선을 다 그리지 않는다
constexpr float kPickVertex = 10.0f, kPickEdge = 7.0f;

Json numbers3(DVec3 v) {
  const double xyz[3] = {v.x, v.y, v.z};
  return Json::numbers(std::begin(xyz), std::end(xyz));
}

float seg_dist(ImVec2 p, ImVec2 a, ImVec2 b) {
  const float dx = b.x - a.x, dy = b.y - a.y;
  const float len2 = dx * dx + dy * dy;
  float t = len2 > 0 ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2 : 0;
  t = std::clamp(t, 0.0f, 1.0f);
  const float x = a.x + dx * t - p.x, y = a.y + dy * t - p.y;
  return std::sqrt(x * x + y * y);
}

const char* mode_name(Viewport::ElemMode m) {
  return m == Viewport::ElemMode::Vertex ? "vertex" : m == Viewport::ElemMode::Edge ? "edge" : "face";
}

}  // namespace

std::string Viewport::set_elem_mode(ElemMode mode) {
  if (mode == ElemMode::Off) {
    if (elem_grab_) elem_finish_grab(true);
    elem_mode_ = ElemMode::Off;
    elem_node_ = 0;
    elem_sel_.clear();
    elem_.reset();
    return {};
  }
  NodeId id = elem_node_;
  if (!id || !ed_.scene().has(id)) {
    if (ed_.selection().size() != 1) return "메시 노드 하나를 고르고 켬";
    id = ed_.selection()[0];
  }
  const editor::Node* n = ed_.scene().get(id);
  if (!n || !n->components["mesh"].is_obj()) return "메시 노드가 아님";
  if (elem_mode_ != mode) elem_sel_.clear();  // 번호가 뜻하는 것이 바뀐다
  if (city_tool_ != CityTool::Off) set_city_tool(CityTool::Off);
  elem_mode_ = mode;
  elem_node_ = id;
  elem_.reset();
  if (!elem_sync()) return "메시 에셋을 찾지 못함";
  modal_ = Modal::None;
  return {};
}

bool Viewport::elem_sync() {
  if (elem_mode_ == ElemMode::Off) return false;
  const editor::Node* n = ed_.scene().get(elem_node_);
  if (!n || !n->components["mesh"].is_obj()) {
    set_elem_mode(ElemMode::Off);
    return false;
  }
  const std::string key = n->components["mesh"].stringify();
  if (!elem_ || elem_->key != key) {
    editor::MeshData d;
    if (!editor::node_edit_mesh(*n, &d)) {
      set_elem_mode(ElemMode::Off);
      return false;
    }
    auto c = std::make_unique<ElemCache>();
    c->key = key;
    c->topo = editor::mesh_topology(d);
    const size_t count = elem_mode_ == ElemMode::Vertex ? c->topo.verts.size()
                         : elem_mode_ == ElemMode::Edge ? c->topo.edges.size()
                                                         : c->topo.faces.size();
    for (auto it = elem_sel_.begin(); it != elem_sel_.end();) it = *it < count ? std::next(it) : elem_sel_.erase(it);
    elem_ = std::move(c);
  }
  elem_->to_world = node_world(ed_.scene(), elem_node_);
  elem_->world.resize(elem_->topo.verts.size());
  for (size_t i = 0; i < elem_->topo.verts.size(); ++i) elem_->world[i] = elem_->to_world.point(elem_->topo.verts[i]);
  return true;
}

int Viewport::elem_hit(ImVec2 m) const {
  if (!elem_) return -1;
  const auto& t = elem_->topo;
  const auto& w = elem_->world;
  if (elem_mode_ == ElemMode::Face) {
    const xf::Ray ray = camera_.ray(m.x, m.y, view_);
    double best = DBL_MAX;
    int hit = -1;
    for (size_t i = 0; i < t.faces.size(); ++i) {
      const double d = xf::ray_triangle(ray, w[t.faces[i][0]], w[t.faces[i][1]], w[t.faces[i][2]]);
      const double d2 = d >= 0 ? d : xf::ray_triangle(ray, w[t.faces[i][0]], w[t.faces[i][2]], w[t.faces[i][1]]);
      if (d2 >= 0 && d2 < best) {
        best = d2;
        hit = int(i);
      }
    }
    return hit;
  }
  // 점·선: 화면 거리 (가까운 것, 같으면 눈에 가까운 것)
  std::vector<ImVec2> s(w.size());
  std::vector<char> ok(w.size());
  for (size_t i = 0; i < w.size(); ++i) ok[i] = to_screen(w[i], &s[i]) ? 1 : 0;
  const DVec3 eye = camera_.eye();
  float best = elem_mode_ == ElemMode::Vertex ? kPickVertex : kPickEdge;
  double best_depth = DBL_MAX;
  int hit = -1;
  auto consider = [&](int i, float d, DVec3 p) {
    const double depth = xf::length(p - eye);
    if (d < best - 0.5f || (d <= best + 0.5f && depth < best_depth)) {
      best = std::min(best, d);
      best_depth = depth;
      hit = i;
    }
  };
  if (elem_mode_ == ElemMode::Vertex) {
    for (size_t i = 0; i < w.size(); ++i) {
      if (!ok[i]) continue;
      const float dx = s[i].x - m.x, dy = s[i].y - m.y;
      const float d = std::sqrt(dx * dx + dy * dy);
      if (d <= best + 0.5f) consider(int(i), d, w[i]);
    }
  } else {
    for (size_t i = 0; i < t.edges.size(); ++i) {
      const auto [a, b] = t.edges[i];
      if (!ok[a] || !ok[b]) continue;
      const float d = seg_dist(m, s[a], s[b]);
      if (d <= best + 0.5f) consider(int(i), d, (w[a] + w[b]) * 0.5);
    }
  }
  return hit;
}

DVec3 Viewport::elem_center() const {
  if (!elem_ || elem_sel_.empty()) return {0, 0, 0};
  const auto pts = elem_->topo.points_of(mode_name(elem_mode_), {elem_sel_.begin(), elem_sel_.end()});
  DVec3 c{0, 0, 0};
  for (uint32_t p : pts) c = c + elem_->world[p];
  return pts.empty() ? c : c * (1.0 / double(pts.size()));
}

DVec3 Viewport::elem_offset(ImVec2 m) const {
  // 숫자를 쳤고 축이 있으면 그 축으로 그만큼
  if (!elem_typed_.empty() && elem_axis_ >= 0) {
    DVec3 d{0, 0, 0};
    xf::set(d, elem_axis_, std::atof(elem_typed_.c_str()));
    return d;
  }
  const xf::Ray r0 = camera_.ray(elem_mouse0_.x, elem_mouse0_.y, view_), r1 = camera_.ray(m.x, m.y, view_);
  DVec3 d{0, 0, 0};
  if (elem_axis_ >= 0) {
    DVec3 axis{0, 0, 0};
    xf::set(axis, elem_axis_, 1);
    d = axis * (xf::closest_on_line(r1, elem_plane_p_, axis) - xf::closest_on_line(r0, elem_plane_p_, axis));
  } else {
    const double t0 = xf::ray_plane(r0, elem_plane_p_, elem_plane_n_), t1 = xf::ray_plane(r1, elem_plane_p_, elem_plane_n_);
    if (t0 < 0 || t1 < 0) return d;
    d = r1.at(t1) - r0.at(t0);
  }
  if (snapping()) {
    const double step = ed_.settings().num("snap_move", 1);
    d = {xf::snap(d.x, step), xf::snap(d.y, step), xf::snap(d.z, step)};
  }
  return d;
}

void Viewport::elem_apply(DVec3 offset) {
  if (elem_sel_.empty() || xf::length(offset) < 1e-9) return;
  Json a = Json::object();
  a.set("id", double(elem_node_));
  a.set("mode", mode_name(elem_mode_));
  Json els = Json::array();
  for (uint32_t e : elem_sel_) els.push(double(e));
  a.set("elements", els);
  a.set("offset", numbers3(offset));
  std::string error;
  ed_.run("mesh.edit.move", a, "editor", &error);
  if (!error.empty()) ed_.notify("warn", error, "mesh.edit.move");
  elem_sync();
}

void Viewport::elem_finish_grab(bool cancel) {
  if (!elem_grab_) return;
  const DVec3 d = elem_offset(ImGui::GetIO().MousePos);
  elem_grab_ = false;
  elem_dragging_ = false;
  elem_axis_ = -1;
  elem_typed_.clear();
  if (!cancel) elem_apply(d);
}

bool Viewport::elem_key(const std::string& key) {
  if (elem_mode_ == ElemMode::Off) return false;
  if (elem_grab_) {
    if (key == "Escape") elem_finish_grab(true);
    else if (key == "Enter") elem_finish_grab(false);
    else if (key == "X" || key == "Y" || key == "Z") elem_axis_ = elem_axis_ == key[0] - 'X' ? -1 : key[0] - 'X';
    else if (key.size() == 1 && (std::isdigit(static_cast<unsigned char>(key[0])) || key == "." || key == "-")) elem_typed_ += key;
    else if (key == "Backspace" && !elem_typed_.empty()) elem_typed_.pop_back();
    return true;
  }
  if (key == "1" || key == "2" || key == "3") {
    set_elem_mode(key == "1" ? ElemMode::Vertex : key == "2" ? ElemMode::Edge : ElemMode::Face);
    return true;
  }
  if (key == "Tab" || key == "Escape") {
    if (key == "Escape" && !elem_sel_.empty()) elem_sel_.clear();
    else set_elem_mode(ElemMode::Off);
    return true;
  }
  if (key == "Ctrl+A") {
    if (elem_sync()) {
      const size_t n = elem_mode_ == ElemMode::Vertex ? elem_->topo.verts.size()
                       : elem_mode_ == ElemMode::Edge ? elem_->topo.edges.size()
                                                       : elem_->topo.faces.size();
      for (size_t i = 0; i < n; ++i) elem_sel_.insert(uint32_t(i));
    }
    return true;
  }
  if (key == "G") {
    if (elem_sel_.empty()) ed_.notify("info", "옮길 요소를 먼저 고름", "view");
    else {
      elem_grab_ = true;
      elem_dragging_ = false;
      elem_mouse0_ = ImGui::GetIO().MousePos;
      elem_plane_p_ = elem_center();
      elem_plane_n_ = camera_.forward();
      elem_axis_ = -1;
      elem_typed_.clear();
    }
    return true;
  }
  // 노드를 지우거나 옮기는 키는 요소 편집 중에 쓰지 않는다
  static const std::set<std::string> blocked = {"Delete", "Backspace", "R", "S", "Ctrl+D", "Ctrl+G", "Ctrl+Shift+G", "End"};
  return blocked.count(key) > 0;
}

void Viewport::elem_mouse(bool hovered) {
  ImGuiIO& io = ImGui::GetIO();
  const ImVec2 m = io.MousePos;
  if (!elem_sync()) return;
  if (elem_grab_) {
    if (elem_dragging_) {
      if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) elem_finish_grab(false);
    } else if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
      elem_finish_grab(false);
    } else if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
      elem_finish_grab(true);
      rmb_used_ = true;
    }
    return;
  }
  if (io.KeyAlt) return;  // Alt+끌기는 카메라
  elem_hover_ = hovered ? elem_hit(m) : -1;
  if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
    press_ = m;
    const int h = elem_hover_;
    if (h < 0) {
      if (!io.KeyShift && !io.KeyCtrl) elem_sel_.clear();
      return;
    }
    const auto e = uint32_t(h);
    if (io.KeyCtrl) elem_sel_.erase(e);
    else if (io.KeyShift) elem_sel_.insert(e);
    else if (!elem_sel_.count(e)) elem_sel_ = {e};
    elem_dragging_ = !io.KeyCtrl && elem_sel_.count(e) > 0;
  }
  // 고른 요소를 누른 채 끌면 화면과 나란한 평면에서 옮긴다
  if (elem_dragging_ && !elem_grab_) {
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      elem_dragging_ = false;
    } else if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3.0f)) {
      elem_grab_ = true;
      elem_mouse0_ = press_;
      elem_plane_p_ = elem_center();
      elem_plane_n_ = camera_.forward();
      elem_axis_ = -1;
      elem_typed_.clear();
    }
  }
}

void Viewport::elem_draw(ImDrawList* dl) {
  if (!elem_sync()) return;
  const auto& t = elem_->topo;
  const auto& w = elem_->world;
  const ImU32 wire = IM_COL32(20, 20, 24, 200), pick = IM_COL32(255, 150, 40, 255), hover = IM_COL32(110, 210, 255, 255);
  // 옮기는 중이면 고른 점을 옮긴 자리에 그린다
  std::vector<DVec3> shown = w;
  if (elem_grab_) {
    const DVec3 d = elem_offset(ImGui::GetIO().MousePos);
    for (uint32_t p : t.points_of(mode_name(elem_mode_), {elem_sel_.begin(), elem_sel_.end()})) shown[p] = shown[p] + d;
  }
  if (elem_mode_ == ElemMode::Face) {
    auto fill = [&](size_t i, ImU32 col) {
      ImVec2 a, b, c;
      if (to_screen(shown[t.faces[i][0]], &a) && to_screen(shown[t.faces[i][1]], &b) && to_screen(shown[t.faces[i][2]], &c))
        dl->AddTriangleFilled(a, b, c, col);
    };
    for (uint32_t f : elem_sel_) fill(f, IM_COL32(255, 150, 40, 110));
    if (elem_hover_ >= 0 && !elem_grab_) fill(size_t(elem_hover_), IM_COL32(110, 210, 255, 80));
  }
  if (t.edges.size() <= kMaxDrawEdges)
    for (size_t i = 0; i < t.edges.size(); ++i) {
      const bool sel = elem_mode_ == ElemMode::Edge && elem_sel_.count(uint32_t(i));
      const bool hov = elem_mode_ == ElemMode::Edge && int(i) == elem_hover_ && !elem_grab_;
      draw_line(dl, shown[t.edges[i][0]], shown[t.edges[i][1]], sel ? pick : hov ? hover : wire, sel || hov ? 2.5f : 1.0f);
    }
  if (elem_mode_ == ElemMode::Vertex)
    for (size_t i = 0; i < shown.size(); ++i) {
      ImVec2 s;
      if (!to_screen(shown[i], &s)) continue;
      const bool sel = elem_sel_.count(uint32_t(i)) > 0, hov = int(i) == elem_hover_ && !elem_grab_;
      dl->AddCircleFilled(s, sel || hov ? 4.5f : 3.0f, sel ? pick : hov ? hover : IM_COL32(30, 30, 30, 230));
    }
  if (elem_grab_) {
    const DVec3 d = elem_offset(ImGui::GetIO().MousePos);
    char buf[160];
    std::snprintf(buf, sizeof buf, "옮기기 %s  %.3f, %.3f, %.3f m%s%s", elem_axis_ < 0 ? "" : elem_axis_ == 0 ? "X" : elem_axis_ == 1 ? "Y" : "Z",
                  d.x, d.y, d.z, elem_typed_.empty() ? "" : "  입력: ", elem_typed_.c_str());
    dl->AddText({view_.x + 12, view_.y + view_.h - 28}, IM_COL32(255, 255, 255, 255), buf);
  }
}

void Viewport::elem_toolbar() {
  const bool on = elem_mode_ != ElemMode::Off;
  if (!on) {
    const bool can = ed_.selection().size() == 1 && ed_.scene().get(ed_.selection()[0]) &&
                     ed_.scene().get(ed_.selection()[0])->components["mesh"].is_obj();
    ImGui::BeginDisabled(!can);
    if (ImGui::SmallButton("요소 편집")) {
      if (auto e = set_elem_mode(ElemMode::Vertex); !e.empty()) ed_.notify("warn", e, "view");
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("고른 메시의 점·선·면을 고쳐 옮긴다 (Tab)");
    return;
  }
  ImGui::SeparatorText("요소 편집");
  static const std::pair<ElemMode, const char*> kModes[] = {{ElemMode::Vertex, "점 1"}, {ElemMode::Edge, "선 2"}, {ElemMode::Face, "면 3"}};
  for (auto& [m, label] : kModes) {
    ImGui::SameLine();
    if (ImGui::RadioButton(label, elem_mode_ == m)) set_elem_mode(m);
  }
  ImGui::SameLine();
  if (ImGui::SmallButton("끝 (Tab)")) {
    set_elem_mode(ElemMode::Off);
    return;
  }
  ImGui::Text("고른 것 %zu개 · 끌기 또는 G·X/Y/Z·숫자·Enter", elem_sel_.size());
  ImGui::SetNextItemWidth(180);
  ImGui::InputFloat3("##elem_move", elem_move_, "%.3f");
  ImGui::SameLine();
  ImGui::BeginDisabled(elem_sel_.empty());
  if (ImGui::SmallButton("이만큼 옮기기")) elem_apply({elem_move_[0], elem_move_[1], elem_move_[2]});
  if (elem_mode_ == ElemMode::Face) {
    ImGui::SameLine();
    if (ImGui::SmallButton("떼어 내기")) {
      Json a = Json::object();
      a.set("id", double(elem_node_));
      Json fs = Json::array();
      for (uint32_t f : elem_sel_) fs.push(double(f));
      a.set("faces", fs);
      std::string error;
      ed_.run("mesh.detach", a, "editor", &error);
      if (!error.empty()) ed_.notify("warn", error, "mesh.detach");
      set_elem_mode(ElemMode::Off);
    }
  }
  ImGui::EndDisabled();
}

}  // namespace prism::ui
