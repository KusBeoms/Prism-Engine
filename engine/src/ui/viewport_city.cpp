// 3D 뷰의 도시 편집 도구. 땅 위를 눌러 도시 원본을 고친다:
//   도로: 점을 차례로 누르고 Enter(또는 마지막 점 더블클릭)로 짓는다. 차로·보도·교차로는 생성이 만든다. Backspace 한 점 빼기, Esc 그만.
//   칠하기: 끌어 지나간 구역의 쓰임을 바꾸거나(주거·상업·공원 …) 빈 땅이면 새 구역을 만든다.
//   필지: 도로로 둘러싸인 블록 안을 누르면 앞면을 따라 필지로 나눈다.
//   건물: 눌러 고르고, 끌어 옮기고, R로 15도 돌리고, Delete로 없앤다. 자동 건물은 손으로 고친 것으로 남는다.
//   붙이기: 도로 가운데 선·차로 가운데·도로 가장자리·보도에 붙인 점에 3D 커서를 놓는다.
//   지형: 끌어 올리기·내리기·평평하게·부드럽게 (누르는 동안 바로 바뀌고, 한 획이 terrain.brush 하나), 길 모드는 점을 찍고 Enter로 깎고 메운다.
// 도시를 바꾸는 일은 모두 city.* 명령으로 하므로 되돌리기 하나씩이고 MCP와 같은 길이다.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>

#include "prism/city/city_model.hpp"
#include "prism/ui/viewport.hpp"
#include "ui_common.hpp"

namespace prism::ui {
namespace {

Json at2(DVec3 p) {
  const double xz[2] = {std::round(p.x * 100) / 100, std::round(p.z * 100) / 100};
  return Json::numbers(std::begin(xz), std::end(xz));
}

constexpr double kTapTime = 0.1;  // 한 번 톡 눌러도 0.1초만큼은 쌓인다
constexpr ImU32 kDraft = IM_COL32(255, 200, 60, 255);
constexpr ImU32 kPick = IM_COL32(255, 150, 40, 255);
constexpr ImU32 kHover = IM_COL32(110, 210, 255, 230);
constexpr ImU32 kSnap = IM_COL32(80, 255, 160, 255);

}  // namespace

const char* Viewport::city_tool_name(CityTool tool) {
  switch (tool) {
    case CityTool::Road: return "road";
    case CityTool::Paint: return "paint";
    case CityTool::Parcels: return "parcels";
    case CityTool::Building: return "building";
    case CityTool::Snap: return "snap";
    case CityTool::Terrain: return "terrain";
    case CityTool::RoadEdit: return "road_edit";
    case CityTool::Off: break;
  }
  return "off";
}

Viewport::CityTool Viewport::city_tool_from(std::string_view n) {
  if (n == "road") return CityTool::Road;
  if (n == "paint") return CityTool::Paint;
  if (n == "parcels") return CityTool::Parcels;
  if (n == "building") return CityTool::Building;
  if (n == "snap") return CityTool::Snap;
  if (n == "terrain") return CityTool::Terrain;
  if (n == "road_edit") return CityTool::RoadEdit;
  return CityTool::Off;
}

void Viewport::set_city_tool(CityTool tool) {
  if (tool != CityTool::Off && elem_mode_ != ElemMode::Off) set_elem_mode(ElemMode::Off);
  city_cancel();
  city_hide();
  city_tool_ = tool;
  city_pts_.clear();
  city_painting_ = false;
  city_moving_ = false;
  city_snap_.reset();
  city_hover_.reset();
  city_hover_building_.clear();
  if (tool != CityTool::Building) city_pick_.clear();
  city_road_hover_.clear();
  city_road_hover_point_ = -1;
  city_road_dragging_ = false;
  if (tool != CityTool::RoadEdit) {
    city_road_pick_.clear();
    city_road_point_ = -1;
  }
}

std::vector<DVec3> Viewport::city_road_points(const std::string& road) const {
  std::vector<DVec3> out;
  for (const Json& r : uc::items(ed_.city_model().source_json()["roads"]))
    if (r.str("id") == road)
      for (const Json& q : uc::items(r["pts"])) {
        if (!q.is_arr() || q.size() < 2) continue;
        const double x = q[0].as_num(), z = q[1].as_num();
        double y = 0;
        if (ed_.ground_height) {
          const double g = ed_.ground_height(x, z, 1e4);
          if (!std::isnan(g)) y = g;
        }
        out.push_back({x, y, z});
      }
  return out;
}

std::optional<Viewport::RoadPointHit> Viewport::city_road_point_at(DVec3 p, double radius) const {
  std::optional<RoadPointHit> best;
  double best_d = radius;
  for (const Json& r : uc::items(ed_.city_model().source_json()["roads"])) {
    const auto& pts = uc::items(r["pts"]);
    for (size_t i = 0; i < pts.size(); ++i) {
      if (!pts[i].is_arr() || pts[i].size() < 2) continue;
      const double d = std::hypot(pts[i][0].as_num() - p.x, pts[i][1].as_num() - p.z);
      if (d <= best_d) {
        best_d = d;
        best = RoadPointHit{r.str("id"), int(i), {pts[i][0].as_num(), p.y, pts[i][1].as_num()}};
      }
    }
  }
  return best;
}

void Viewport::city_show(const char* command, Json args) {
  if (city_show_command_ == command && ed_.city_model().is_live() && city_show_args_ == args) return;
  if (!ed_.preview(command, args)) {
    city_hide();
    return;
  }
  city_show_command_ = command;
  city_show_args_ = std::move(args);
}

void Viewport::city_hide() {
  if (city_show_command_.empty()) return;
  ed_.preview_end();
  city_show_command_.clear();
  city_show_args_ = Json();
}

void Viewport::city_stroke_begin(const std::string& mode) {
  const Json& st = ed_.settings();
  city_painting_ = true;
  city_pts_ = {*city_hover_};
  city_times_.clear();
  city_stroke_mx_ = ImGui::GetIO().MousePos.x;
  city_stroke_my_ = ImGui::GetIO().MousePos.y;
  city_stroke_radius_ = st.num("terrain_radius", 15);
  Json a = Json::object();
  a.set("radius", city_stroke_radius_);
  if (mode == "layer") {
    city_stroke_command_ = "terrain.paint";
    a.set("layer", st.str("terrain_layer", "grass"));
    a.set("strength", st.num("terrain_paint_strength", 0.6));
  } else if (mode == "foliage") {
    city_stroke_command_ = "terrain.foliage";
    a.set("kind", st.str("terrain_foliage", "grass"));
    a.set("density", st.num("terrain_density", 40));
    if (st.flag("terrain_erase", false)) a.set("erase", true);
  } else if (mode == "place") {
    city_stroke_command_ = "place.paint";
    a.set("source", st.str("place_source", "tree"));
    a.set("density", std::max(0.01, st.num("place_density", 4)));
    if (st.str("place_source", "tree") == "node") a.set("node", st.num("place_node", 0));
    if (st.flag("terrain_erase", false)) a.set("erase", true);
  } else {
    city_stroke_command_ = "terrain.brush";
    a.set("mode", mode);
    a.set("strength", st.num("terrain_strength", 2));
    city_times_ = {kTapTime};
  }
  city_stroke_base_ = std::move(a);
  if (city_stroke_command_ == "place.paint") {
    // 노드를 놓는 붓은 지나간 만큼 바로 놓고, 획 하나를 되돌리기 하나로 묶는다
    ed_.group_begin(st.flag("terrain_erase", false) ? "칠해 놓기: 지우기" : "칠해 놓기");
    city_stroke_group_ = true;
    if (!city_run("place.paint", city_stroke_args())) city_stroke_end(true);
  } else {
    city_show(city_stroke_command_.c_str(), city_stroke_args());
  }
}

Json Viewport::city_stroke_args() const {
  Json a = city_stroke_base_;
  // 칠해 놓기는 새로 지나간 구간만 (자리가 세상에 고정된 격자라 나눠 불러도 같다)
  const size_t from = city_stroke_command_ == "place.paint" && city_pts_.size() > 1 ? city_pts_.size() - 2 : 0;
  Json pts = Json::array();
  for (size_t i = from; i < city_pts_.size(); ++i) pts.push(at2(city_pts_[i]));
  a.set("pts", std::move(pts));
  if (!city_times_.empty()) a.set("times", Json::numbers(city_times_.begin(), city_times_.end()));
  return a;
}

void Viewport::city_stroke_step(double dt) {
  const ImVec2 m = ImGui::GetIO().MousePos;
  const bool still = m.x == city_stroke_mx_ && m.y == city_stroke_my_;
  city_stroke_mx_ = m.x;
  city_stroke_my_ = m.y;
  if (!city_hover_) return;  // 3D 뷰 밖에서는 쌓이지 않는다
  // 가만히 누르고 있으면 땅이 솟아 마우스 아래 점이 미끄러져도 붓은 그 자리에 둔다
  if (still) city_hover_ = DVec3{city_pts_.back().x, city_hover_->y, city_pts_.back().z};
  const DVec3 last = city_pts_.back();
  const double dx = city_hover_->x - last.x, dz = city_hover_->z - last.z, d = std::hypot(dx, dz);
  if (!city_times_.empty()) {
    dt = std::min(dt, 0.25);  // 멈칫한 프레임 하나가 땅을 확 올리지 않게
    // 지나간 길을 붓 간격으로 나누고 시간을 고루 준다. 프레임이 적어도 자국이 끊기지 않는다
    const double gap = std::max(0.1, city_stroke_radius_ * 0.25);
    const auto n = size_t(d / gap);
    if (n == 0) {
      city_times_.back() += dt;
    } else {
      for (size_t i = 1; i <= n && city_pts_.size() < size_t(city::kMaxBrushPoints); ++i) {
        const double f = double(i) * gap / d;
        city_pts_.push_back({last.x + dx * f, city_hover_->y, last.z + dz * f});
        city_times_.push_back(dt / double(n));
      }
    }
  } else {
    if (d <= city_stroke_radius_ * 0.4 || city_pts_.size() >= 500) return;
    city_pts_.push_back(*city_hover_);
  }
  if (city_stroke_group_) {
    if (!city_run("place.paint", city_stroke_args())) city_stroke_end(true);
  } else {
    city_show(city_stroke_command_.c_str(), city_stroke_args());
  }
}

void Viewport::city_stroke_end(bool cancel) {
  if (city_stroke_group_) {
    city_stroke_group_ = false;
    if (cancel) ed_.group_cancel();
    else ed_.group_end();
  } else if (cancel) {
    city_hide();
  } else if (!city_stroke_command_.empty()) {
    city_run(city_stroke_command_.c_str(), city_stroke_args());
  }
  city_painting_ = false;
  city_stroke_command_.clear();
  city_pts_.clear();
  city_times_.clear();
}

bool Viewport::city_cancel() {
  if (city_painting_) {
    city_stroke_end(true);
    return true;
  }
  if (city_road_dragging_) {
    city_road_dragging_ = false;
    city_hide();
    return true;
  }
  return false;
}

bool Viewport::city_run(const char* command, Json args) {
  city_hide();
  std::string error;
  ed_.run(command, args, "editor", &error);
  if (!error.empty()) {
    ed_.notify("warn", error, command);
    return false;
  }
  return true;
}

std::optional<DVec3> Viewport::city_ground(ImVec2 m) const {
  if (!view_.contains(m.x, m.y)) return std::nullopt;
  // 노드는 건너뛰고 땅만 (지형 높이는 ground_height가 준다)
  const xf::Ray ray = camera_.ray(m.x, m.y, view_);
  if (std::abs(ray.dir.y) < 1e-9) return std::nullopt;
  double t = -ray.origin.y / ray.dir.y;
  if (t <= 0) return std::nullopt;
  if (ed_.ground_height) {
    const DVec3 p = ray.at(t);
    const double g = ed_.ground_height(p.x, p.z, p.y + 1e4);
    if (!std::isnan(g)) t = (g - ray.origin.y) / ray.dir.y;
  }
  if (t <= 0) return std::nullopt;
  return ray.at(t);
}

xf::Box Viewport::city_bounds() const {
  xf::Box box;
  const city::CityModel& model = ed_.city_model();
  if (!model.ok()) return box;
  const auto& m = model.mesh();
  for (const double x : {m.min_x, (m.min_x + m.max_x) / 2, m.max_x})
    for (const double z : {m.min_z, (m.min_z + m.max_z) / 2, m.max_z}) box.add({x, model.ground(x, z).value_or(0.0), z});
  for (const city::BuildingBox& b : model.building_boxes()) {
    box.add({b.cx, b.y0, b.cz});
    box.add({b.cx, b.y1, b.cz});
  }
  return box;
}

bool Viewport::city_hit(ImVec2 m) const {
  if (!city_visible() || !view_.contains(m.x, m.y)) return false;
  const city::CityModel& model = ed_.city_model();
  if (!model.ok()) return false;
  if (const auto g = city_ground(m); g && model.ground(g->x, g->z)) return true;
  // 건물 윗부분 뒤로 하늘이나 땅 밖이 보이는 자리
  const xf::Ray ray = camera_.ray(m.x, m.y, view_);
  for (const city::BuildingBox& b : model.building_boxes()) {
    const double r = b.rot_deg * std::numbers::pi / 180, c = std::cos(r), s = std::sin(r);
    const double ox = ray.origin.x - b.cx, oz = ray.origin.z - b.cz;
    const double o[3] = {ox * c - oz * s, ray.origin.y - b.y0, ox * s + oz * c};
    const double d[3] = {ray.dir.x * c - ray.dir.z * s, ray.dir.y, ray.dir.x * s + ray.dir.z * c};
    const double lo[3] = {-b.hw, 0, -b.hd}, hi[3] = {b.hw, b.y1 - b.y0, b.hd};
    double t0 = 0, t1 = 1e30;
    for (int i = 0; i < 3; ++i) {
      if (std::abs(d[i]) < 1e-12) {
        if (o[i] < lo[i] || o[i] > hi[i]) t1 = -1;
        continue;
      }
      const double a = (lo[i] - o[i]) / d[i], e = (hi[i] - o[i]) / d[i];
      t0 = std::max(t0, std::min(a, e));
      t1 = std::min(t1, std::max(a, e));
    }
    if (t0 <= t1) return true;
  }
  return false;
}

std::optional<DVec3> Viewport::city_snap_at(DVec3 p, std::string_view mode, double radius) const {
  const city::SnapHit h = ed_.city_model().snap(p.x, p.z, mode, radius);
  if (!h.ok) return std::nullopt;
  return DVec3{h.x, h.kind == "walk" ? h.y : p.y, h.z};
}

void Viewport::city_finish_road() {
  if (city_pts_.size() < 2) {
    if (!city_pts_.empty()) ed_.notify("info", "도로는 점이 둘 이상이어야 함", "view");
    return;
  }
  Json pts = Json::array();
  for (const DVec3& p : city_pts_) pts.push(at2(p));
  Json a = Json::object();
  a.set("pts", std::move(pts));
  a.set("profile", ed_.settings().str("city_road_profile", "2lane"));
  if (city_run("city.road.add", std::move(a))) city_pts_.clear();
}

// 찍은 점들. to_mouse면 마우스 자리까지 잇는다
Json Viewport::city_draft_json(bool to_mouse) const {
  Json pts = Json::array();
  for (const DVec3& p : city_pts_) pts.push(at2(p));
  if (to_mouse && !city_pts_.empty() && city_hover_ &&
      std::hypot(city_pts_.back().x - city_hover_->x, city_pts_.back().z - city_hover_->z) > 1)
    pts.push(at2(*city_hover_));
  return pts;
}

Json Viewport::city_path_args(Json pts) const {
  const Json& st = ed_.settings();
  Json a = Json::object();
  a.set("pts", std::move(pts));
  a.set("width", st.num("terrain_width", 8));
  a.set("cut", st.num("terrain_cut", 2));
  a.set("fill", st.num("terrain_fill", 2));
  return a;
}

void Viewport::city_finish_path() {
  if (city_pts_.size() < 2) {
    if (!city_pts_.empty()) ed_.notify("info", "길은 점이 둘 이상이어야 함", "view");
    return;
  }
  if (city_run("terrain.path", city_path_args(city_draft_json(false)))) city_pts_.clear();
}

void Viewport::city_mouse(bool hovered) {
  ImGuiIO& io = ImGui::GetIO();
  const ImVec2 m = io.MousePos;
  const Json& st = ed_.settings();
  city_hover_ = hovered ? city_ground(m) : std::nullopt;
  city_snap_.reset();
  city_hover_building_.clear();
  if (io.KeyAlt && !city_painting_ && !city_road_dragging_) return;  // Alt+끌기는 카메라
  const city::CityModel& model = ed_.city_model();

  switch (city_tool_) {
    case CityTool::Road: {
      // 다른 도로 가운데 선 가까이면 붙여서 교차로가 생기게 한다
      if (city_hover_)
        if (auto s = city_snap_at(*city_hover_, "center", 4)) {
          city_snap_ = s;
          city_hover_ = s;
        }
      if (hovered && city_hover_ && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        // 더블클릭의 첫 누름이 이미 점을 넣었다
        city_finish_road();
      } else if (hovered && city_hover_ && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        if (city_pts_.empty() || std::hypot(city_pts_.back().x - city_hover_->x, city_pts_.back().z - city_hover_->z) > 0.5)
          city_pts_.push_back(*city_hover_);
      }
      // 찍은 점과 마우스 자리까지, 지어질 도로를 그대로 보인다
      if (Json pts = city_draft_json(true); pts.size() >= 2) {
        Json a = Json::object();
        a.set("pts", std::move(pts));
        a.set("profile", st.str("city_road_profile", "2lane"));
        city_show("city.road.add", std::move(a));
      } else {
        city_hide();
      }
      break;
    }
    case CityTool::Paint: {
      const double radius = st.num("city_paint_radius", 12);
      if (hovered && city_hover_ && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        city_painting_ = true;
        city_pts_ = {*city_hover_};
      }
      if (city_painting_) {
        if (city_hover_ && std::hypot(city_pts_.back().x - city_hover_->x, city_pts_.back().z - city_hover_->z) > radius * 0.5)
          city_pts_.push_back(*city_hover_);
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
          city_painting_ = false;
          Json pts = Json::array();
          for (const DVec3& p : city_pts_) pts.push(at2(p));
          Json a = Json::object();
          a.set("use", st.str("city_paint_use", "commercial"));
          a.set("pts", std::move(pts));
          a.set("radius", radius);
          city_run("city.zone.paint", std::move(a));
          city_pts_.clear();
        }
      }
      break;
    }
    case CityTool::Terrain: {
      const std::string mode = st.str("terrain_mode", "raise");
      if (mode == "path") {
        if (hovered && city_hover_ && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) city_finish_path();
        else if (hovered && city_hover_ && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
                 (city_pts_.empty() || std::hypot(city_pts_.back().x - city_hover_->x, city_pts_.back().z - city_hover_->z) > 0.5))
          city_pts_.push_back(*city_hover_);
        if (Json pts = city_draft_json(true); pts.size() >= 2) city_show("terrain.path", city_path_args(std::move(pts)));
        else city_hide();
        break;
      }
      if (city_painting_) {
        city_stroke_step(double(io.DeltaTime));
        // 밖에서 떼거나 창이 가려져도 ImGui가 버튼을 뗀 것으로 알려 준다
        if (city_painting_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) city_stroke_end(false);
      } else if (hovered && city_hover_ && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        city_stroke_begin(mode);
      }
      break;
    }
    case CityTool::Parcels: {
      if (hovered && city_hover_ && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        Json a = Json::object();
        a.set("at", at2(*city_hover_));
        a.set("width", st.num("city_parcel_width", 20));
        city_run("city.block.parcels", std::move(a));
      }
      break;
    }
    case CityTool::Building: {
      if (city_moving_) {
        if (city_hover_) {
          const auto b = model.building(city_pick_);
          if (b) {
            city_move_at_ = {b->x + city_hover_->x - city_move0_.x, b->y0, b->z + city_hover_->z - city_move0_.z};
            if (snapping()) {
              const double step = st.num("snap_move", 1.0);
              city_move_at_.x = xf::snap(city_move_at_.x, step);
              city_move_at_.z = xf::snap(city_move_at_.z, step);
            }
          }
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
          city_moving_ = false;
          const auto b = model.building(city_pick_);
          if (b && std::hypot(city_move_at_.x - b->x, city_move_at_.z - b->z) > 0.05) {
            Json a = Json::object();
            a.set("id", city_pick_);
            a.set("x", std::round(city_move_at_.x * 100) / 100);
            a.set("z", std::round(city_move_at_.z * 100) / 100);
            city_run("city.building.move", std::move(a));
          }
        }
        break;
      }
      if (city_hover_)
        if (auto b = model.building_at(city_hover_->x, city_hover_->z)) city_hover_building_ = b->id;
      if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        city_pick_ = city_hover_building_;
        if (!city_pick_.empty() && city_hover_) {
          const auto b = model.building(city_pick_);
          city_moving_ = b.has_value();
          city_move0_ = *city_hover_;
          if (b) city_move_at_ = {b->x, b->y0, b->z};
        }
      }
      break;
    }
    case CityTool::RoadEdit: {
      const double reach = st.num("city_road_reach", 6);
      if (city_road_dragging_) {
        if (city_hover_) {
          city_road_drag_at_ = *city_hover_;
          if (snapping()) {
            const double step = st.num("snap_move", 1.0);
            city_road_drag_at_.x = xf::snap(city_road_drag_at_.x, step);
            city_road_drag_at_.z = xf::snap(city_road_drag_at_.z, step);
          }
        }
        const auto pts = city_road_points(city_road_pick_);
        // 끝점은 다른 도로 가운데 선에 가까우면 거기 붙인다 (교차로가 저절로 생긴다)
        const bool end_point = city_road_point_ == 0 || size_t(city_road_point_) + 1 == pts.size();
        if (end_point && city_hover_) {
          const city::SnapHit h = model.snap(city_road_drag_at_.x, city_road_drag_at_.z, "center", reach);
          if (h.ok && h.road != city_road_pick_) city_road_drag_at_ = {h.x, city_road_drag_at_.y, h.z};
        }
        const bool moved = city_road_point_ >= 0 && size_t(city_road_point_) < pts.size() &&
                           std::hypot(city_road_drag_at_.x - pts[size_t(city_road_point_)].x, city_road_drag_at_.z - pts[size_t(city_road_point_)].z) > 0.05;
        Json a = Json::object();
        a.set("road", city_road_pick_);
        a.set("index", double(city_road_point_));
        a.set("op", "move");
        a.set("at", at2(city_road_drag_at_));
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
          if (moved) city_show("city.road.point", std::move(a));
          else city_hide();
        } else {
          city_road_dragging_ = false;
          if (moved) city_run("city.road.point", std::move(a));
          else city_hide();
        }
        break;
      }
      if (city_hover_) {
        if (const auto hit = city_road_point_at(*city_hover_, reach)) {
          city_road_hover_ = hit->road;
          city_road_hover_point_ = hit->index;
        } else if (const city::SnapHit h = model.snap(city_hover_->x, city_hover_->z, "any", reach); h.ok) {
          city_road_hover_ = h.road;
          city_road_hover_point_ = -1;
        } else {
          city_road_hover_.clear();
          city_road_hover_point_ = -1;
        }
      }
      // Shift+누르기: 고른 도로의 선 위에 점을 끼운다 (가장 가까운 구간 사이)
      if (hovered && io.KeyShift && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && city_hover_ && !city_road_pick_.empty() &&
          city_road_hover_ == city_road_pick_ && city_road_hover_point_ < 0) {
        const auto pts = city_road_points(city_road_pick_);
        size_t best = 0;
        double best_d = 1e300;
        for (size_t i = 1; i < pts.size(); ++i) {
          const DVec3 a = pts[i - 1], b = pts[i];
          const double dx = b.x - a.x, dz = b.z - a.z, len2 = dx * dx + dz * dz;
          const double t = len2 > 0 ? std::clamp(((city_hover_->x - a.x) * dx + (city_hover_->z - a.z) * dz) / len2, 0.0, 1.0) : 0.0;
          const double d = std::hypot(a.x + dx * t - city_hover_->x, a.z + dz * t - city_hover_->z);
          if (d < best_d) {
            best_d = d;
            best = i;
          }
        }
        if (best > 0) {
          Json a = Json::object();
          a.set("road", city_road_pick_);
          a.set("index", double(best));
          a.set("op", "insert");
          a.set("at", at2(*city_hover_));
          if (city_run("city.road.point", std::move(a))) city_road_point_ = int(best);
        }
        break;
      }
      if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        city_road_pick_ = city_road_hover_;
        city_road_point_ = city_road_hover_point_;
        if (city_road_point_ >= 0 && city_hover_) {
          city_road_dragging_ = true;
          city_road_drag_at_ = *city_hover_;
        }
      }
      break;
    }
    case CityTool::Snap: {
      if (city_hover_) city_snap_ = city_snap_at(*city_hover_, st.str("city_snap_mode", "any"), 12);
      if (hovered && city_snap_ && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        ed_.cursor = *city_snap_;
        const city::SnapHit h = model.snap(city_snap_->x, city_snap_->z, st.str("city_snap_mode", "any"), 1);
        char buf[160];
        std::snprintf(buf, sizeof buf, "3D 커서를 %s %s에 놓음 (%.2f, %.2f)", h.road.c_str(), h.kind.c_str(), city_snap_->x,
                      city_snap_->z);
        ed_.notify("info", buf, "view");
      }
      break;
    }
    case CityTool::Off: break;
  }
}

bool Viewport::city_key(const std::string& key) {
  if (city_tool_ == CityTool::Off) return false;
  if (key == "Escape") {
    if (city_cancel()) return true;
    if (!city_pts_.empty()) {
      city_pts_.clear();
      city_hide();
    } else if (city_moving_) city_moving_ = false;
    else if (!city_pick_.empty()) city_pick_.clear();
    else set_city_tool(CityTool::Off);
    return true;
  }
  if (city_tool_ == CityTool::Road) {
    if (key == "Enter") {
      city_finish_road();
      return true;
    }
    if (key == "Backspace") {
      if (!city_pts_.empty()) city_pts_.pop_back();
      return true;
    }
  }
  if (city_tool_ == CityTool::Terrain && ed_.settings().str("terrain_mode", "raise") == "path") {
    if (key == "Enter") {
      city_finish_path();
      return true;
    }
    if (key == "Backspace") {
      if (!city_pts_.empty()) city_pts_.pop_back();
      return true;
    }
  }
  if (city_tool_ == CityTool::RoadEdit && !city_road_pick_.empty()) {
    if (key == "Delete" || key == "Backspace") {
      Json a = Json::object();
      a.set("road", city_road_pick_);
      if (city_road_point_ >= 0) {
        // 점을 고른 채 Delete는 그 점만 뺀다 (점이 둘뿐이면 도로를 지우라고 알린다)
        a.set("index", double(city_road_point_));
        a.set("op", "remove");
        if (city_run("city.road.point", std::move(a))) city_road_point_ = -1;
      } else if (city_run("city.road.remove", std::move(a))) {
        city_road_pick_.clear();
      }
      return true;
    }
    if (key == "I" && city_road_point_ >= 0) {
      // 고른 점과 다음 점 가운데에 새 점을 끼운다
      const auto pts = city_road_points(city_road_pick_);
      const size_t i = size_t(city_road_point_), j = i + 1 < pts.size() ? i + 1 : i - 1;
      if (pts.size() >= 2 && i < pts.size()) {
        Json a = Json::object();
        a.set("road", city_road_pick_);
        a.set("index", double(std::max(i, j)));
        a.set("op", "insert");
        a.set("at", at2((pts[i] + pts[j]) * 0.5));
        if (city_run("city.road.point", std::move(a))) city_road_point_ = int(std::max(i, j));
      }
      return true;
    }
  }
  if (city_tool_ == CityTool::Building && !city_pick_.empty()) {
    if (key == "Delete" || key == "Backspace") {
      Json a = Json::object();
      a.set("id", city_pick_);
      if (city_run("city.building.remove", std::move(a))) city_pick_.clear();
      return true;
    }
    if (key == "R" || key == "Shift+R") {
      if (const auto b = ed_.city_model().building(city_pick_)) {
        Json a = Json::object();
        a.set("id", city_pick_);
        a.set("x", b->x);
        a.set("z", b->z);
        a.set("rot", std::fmod(b->rot + (key == "R" ? 15.0 : -15.0) + 360.0, 360.0));
        city_run("city.building.move", std::move(a));
      }
      return true;
    }
  }
  // 도시 도구 중에는 노드를 지우거나 G/R/S로 옮기지 않는다
  return key == "Delete" || key == "G" || key == "R" || key == "S" || key == "Ctrl+A";
}

void Viewport::city_draw(ImDrawList* dl) {
  const Json& st = ed_.settings();
  const city::CityModel& model = ed_.city_model();
  auto box = [&](const city::BuildingHit& b, DVec3 at, ImU32 col, float th) {
    const double r = b.rot * std::numbers::pi / 180;
    const DVec3 ax{std::cos(r), 0, -std::sin(r)}, az{std::sin(r), 0, std::cos(r)};
    const double hw = b.w * 0.5, hd = b.d * 0.5;
    DVec3 c[8];
    for (int i = 0; i < 8; ++i) {
      const double sx = (i & 1) ? hw : -hw, sz = (i & 2) ? hd : -hd;
      const double y = (i & 4) ? b.y1 - b.y0 + at.y : at.y;
      c[i] = DVec3{at.x, y, at.z} + ax * sx + az * sz;
    }
    static const int e[12][2] = {{0, 1}, {1, 3}, {3, 2}, {2, 0}, {4, 5}, {5, 7}, {7, 6}, {6, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (auto& [i, j] : e) draw_line(dl, c[i], c[j], col, th);
  };
  auto ring = [&](DVec3 p, double radius, ImU32 col) {
    DVec3 prev{};
    for (int i = 0; i <= 24; ++i) {
      const double a = 2 * std::numbers::pi * i / 24;
      DVec3 q{p.x + radius * std::cos(a), p.y + 0.2, p.z + radius * std::sin(a)};
      if (i) draw_line(dl, prev, q, col, 1.5f);
      prev = q;
    }
  };
  switch (city_tool_) {
    case CityTool::Road: {
      for (size_t i = 1; i < city_pts_.size(); ++i) draw_line(dl, city_pts_[i - 1], city_pts_[i], kDraft, 3.0f);
      if (!city_pts_.empty() && city_hover_) draw_line(dl, city_pts_.back(), *city_hover_, IM_COL32(255, 200, 60, 140), 2.0f);
      for (const DVec3& p : city_pts_) {
        ImVec2 s;
        if (to_screen(p, &s)) dl->AddCircleFilled(s, 4.5f, kDraft);
      }
      break;
    }
    case CityTool::Paint: {
      const double radius = st.num("city_paint_radius", 12);
      for (const DVec3& p : city_pts_) ring(p, radius, IM_COL32(255, 200, 60, 160));
      if (city_hover_) ring(*city_hover_, radius, kHover);
      break;
    }
    case CityTool::Parcels: {
      if (city_hover_) ring(*city_hover_, 3, kHover);
      break;
    }
    case CityTool::Terrain: {
      if (st.str("terrain_mode", "raise") == "path") {
        // 길 가운데 선과 양쪽 폭
        const double hw = st.num("terrain_width", 8) / 2;
        std::vector<DVec3> line = city_pts_;
        if (city_hover_ && !line.empty()) line.push_back(*city_hover_);
        for (size_t i = 1; i < line.size(); ++i) {
          const DVec3 a = line[i - 1], b = line[i];
          const double len = std::hypot(b.x - a.x, b.z - a.z);
          if (len < 1e-6) continue;
          const DVec3 n{-(b.z - a.z) / len * hw, 0, (b.x - a.x) / len * hw};
          const ImU32 col = i < city_pts_.size() ? kDraft : IM_COL32(255, 200, 60, 140);
          draw_line(dl, a, b, col, 2.5f);
          draw_line(dl, a + n, b + n, col, 1.0f);
          draw_line(dl, a - n, b - n, col, 1.0f);
        }
        for (const DVec3& p : city_pts_) {
          ImVec2 s;
          if (to_screen(p, &s)) dl->AddCircleFilled(s, 4.5f, kDraft);
        }
        if (city_hover_ && city_pts_.empty()) ring(*city_hover_, hw, kHover);
        break;
      }
      const double radius = st.num("terrain_radius", 15);
      for (const DVec3& p : city_pts_) ring(p, radius, IM_COL32(255, 200, 60, 160));
      if (city_hover_) {
        ring(*city_hover_, radius, kHover);
        ring(*city_hover_, radius * 0.5, IM_COL32(110, 210, 255, 120));
      }
      break;
    }
    case CityTool::Building: {
      if (!city_hover_building_.empty() && city_hover_building_ != city_pick_)
        if (auto b = model.building(city_hover_building_)) box(*b, {b->x, b->y0, b->z}, kHover, 1.5f);
      if (!city_pick_.empty())
        if (auto b = model.building(city_pick_)) {
          box(*b, {b->x, b->y0, b->z}, city_moving_ ? IM_COL32(255, 150, 40, 120) : kPick, 2.5f);
          if (city_moving_) box(*b, city_move_at_, kPick, 2.5f);
        }
      break;
    }
    case CityTool::RoadEdit: {
      auto road_line = [&](const std::string& road, ImU32 col, float th, bool dots) {
        auto pts = city_road_points(road);
        if (city_road_dragging_ && road == city_road_pick_ && city_road_point_ >= 0 && size_t(city_road_point_) < pts.size())
          pts[size_t(city_road_point_)] = city_road_drag_at_;
        for (size_t i = 1; i < pts.size(); ++i) draw_line(dl, pts[i - 1] + DVec3{0, 0.3, 0}, pts[i] + DVec3{0, 0.3, 0}, col, th);
        if (dots)
          for (size_t i = 0; i < pts.size(); ++i) {
            ImVec2 sp;
            const bool picked = road == city_road_pick_ && int(i) == city_road_point_;
            if (to_screen(pts[i] + DVec3{0, 0.3, 0}, &sp)) dl->AddCircleFilled(sp, picked ? 6.0f : 4.0f, picked ? kPick : col);
          }
      };
      if (!city_road_hover_.empty() && city_road_hover_ != city_road_pick_) road_line(city_road_hover_, kHover, 1.5f, true);
      if (!city_road_pick_.empty()) road_line(city_road_pick_, kPick, 2.5f, true);
      if (city_road_dragging_) {
        ImVec2 sp;
        if (to_screen(city_road_drag_at_ + DVec3{0, 0.3, 0}, &sp)) dl->AddCircle(sp, 8.0f, kPick, 0, 2.0f);
      }
      break;
    }
    case CityTool::Snap:
    case CityTool::Off: break;
  }
  if (city_snap_) {
    ImVec2 s;
    if (to_screen(*city_snap_, &s)) {
      dl->AddCircle(s, 7.0f, kSnap, 0, 2.0f);
      dl->AddLine({s.x - 10, s.y}, {s.x + 10, s.y}, kSnap, 1.5f);
      dl->AddLine({s.x, s.y - 10}, {s.x, s.y + 10}, kSnap, 1.5f);
    }
  }
  // 도움말 (왼쪽 아래)
  const char* help = "";
  switch (city_tool_) {
    case CityTool::Road: help = "도로: 점을 누르면 지어질 모양이 바로 보인다 · Enter(또는 더블클릭)로 짓기 · Backspace 한 점 빼기 · Esc 그만"; break;
    case CityTool::Paint: help = "칠하기: 끌어 지나간 구역의 쓰임을 바꾼다 (빈 땅이면 새 구역)"; break;
    case CityTool::Parcels: help = "필지: 도로로 둘러싸인 블록 안을 누른다"; break;
    case CityTool::Building: help = "건물: 눌러 고르기 · 끌어 옮기기 · R 15도 돌리기 · Delete 없애기"; break;
    case CityTool::Snap: help = "붙이기: 도로 가운데·차로·가장자리·보도에 3D 커서를 놓는다"; break;
    case CityTool::RoadEdit: help = "도로 고치기: 눌러 고르기 · 점 끌기(끝점은 다른 도로에 붙음) · Shift+누르기나 I로 점 끼우기 · Delete 점(또는 도로) 지우기 · 단면은 도시 패널"; break;
    case CityTool::Terrain:
      {
        const std::string tm = st.str("terrain_mode", "raise");
        help = tm == "path"      ? "길 깎기: 점을 누르고 Enter(또는 더블클릭)로 길을 따라 깎고 메운다 · Backspace 한 점 빼기 · Esc 그만"
               : tm == "layer"   ? "땅 층: 끌어 지나간 땅을 흙·풀·바위로 칠한다 (지우기는 칠한 층을 걷는다)"
               : tm == "foliage" ? "풀·나무: 끌어 지나간 곳에 밀도대로 심는다 (지우개를 켜면 비운다)"
               : tm == "place"   ? "칠해 놓기: 끌어 지나간 땅 위에 나무·덤불·바위·노드를 놓는다 (지우개를 켜면 걷는다)"
                                 : "지형 붓: 끌어 지나간 땅을 올리고·내리고·평평하게·부드럽게 한다 (누르고 있으면 계속 쌓인다 · Esc 취소 · 한 획이 되돌리기 하나)";
      }
      break;
    case CityTool::Off: break;
  }
  const ImVec2 size = ImGui::CalcTextSize(help);
  dl->AddRectFilled({view_.x + 8, view_.y + view_.h - size.y - 14}, {view_.x + 16 + size.x, view_.y + view_.h - 6},
                    IM_COL32(0, 0, 0, 150), 3.0f);
  dl->AddText({view_.x + 12, view_.y + view_.h - size.y - 10}, IM_COL32(240, 240, 240, 255), help);
}

void Viewport::city_toolbar() {
  static const std::pair<CityTool, const char*> kTools[] = {{CityTool::Road, "도로"},     {CityTool::Paint, "칠하기"},
                                                            {CityTool::Parcels, "필지"},  {CityTool::Building, "건물"},
                                                            {CityTool::Snap, "도로에 붙이기"}, {CityTool::Terrain, "지형"},
                                                            {CityTool::RoadEdit, "도로 고치기"}};
  ImGui::SeparatorText("도시");
  for (auto& [t, label] : kTools) {
    ImGui::SameLine();
    if (ImGui::RadioButton(label, city_tool_ == t)) set_city_tool(city_tool_ == t ? CityTool::Off : t);
  }
  if (city_tool_ != CityTool::Off) {
    ImGui::SameLine();
    if (ImGui::SmallButton("끝 (Esc)")) set_city_tool(CityTool::Off);
  }
}

}  // namespace prism::ui
