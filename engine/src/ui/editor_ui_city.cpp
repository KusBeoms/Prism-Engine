// 도시 편집 패널: 도시 요약, 3D 뷰 도시 도구 고르기와 도구 설정(도로 단면, 칠할 쓰임, 필지 폭, 붙이기 방식),
// 구역 규칙(층수·쓰임·스타일·밀도), 도로 따라 소품, 검사 목록(누르면 그 자리로), 손으로 고친 것(되돌리기),
// 지도 가져오기(OSM·GeoJSON·Shapefile). 바꾸는 일은 모두 city.* 명령으로 한다.
#include <algorithm>
#include <cstdio>
#include <string>

#include "prism/city/city_model.hpp"
#include "prism/ui/editor_ui.hpp"
#include "ui_common.hpp"

namespace prism::ui {

using namespace uc;

namespace {

constexpr const char* kProfiles[] = {"2lane", "4lane", "oneway", "alley"};
constexpr const char* kProfileNames[] = {"2차선", "4차선", "일방통행", "골목"};
constexpr const char* kUses[] = {"residential", "commercial", "office", "industrial", "civic", "park", "nature", "farm", "water"};
constexpr const char* kUseNames[] = {"주거", "상업", "업무", "공업", "공공", "공원", "자연", "농지", "물"};
constexpr const char* kStyles[] = {"", "house", "shop", "apartment", "office", "highrise", "civic", "barn", "lodge", "landmark"};
constexpr const char* kStyleNames[] = {"쓰임대로", "주택", "가게", "아파트", "사무실", "고층", "공공", "헛간", "산장", "랜드마크"};
constexpr const char* kSnapModes[] = {"any", "center", "lane", "edge", "walk"};
constexpr const char* kSnapNames[] = {"가장 가까운 것", "도로 가운데 선", "차로 가운데", "도로 가장자리", "보도"};
constexpr const char* kPropKinds[] = {"lamp", "tree", "sign", "bench", "bin", "bollard"};
constexpr const char* kPropNames[] = {"가로등", "나무", "표지판", "벤치", "쓰레기통", "볼라드"};
constexpr const char* kClasses[] = {"expressway", "arterial1", "arterial2", "collector", "local"};
constexpr const char* kClassNames[] = {"고속도로", "간선 1", "간선 2", "집산", "국지"};
constexpr const char* kSides[] = {"both", "left", "right", "stagger", "median"};
constexpr const char* kSideNames[] = {"양쪽", "왼쪽", "오른쪽", "엇갈려", "가운데 띠"};

template <size_t N>
int index_of(const char* const (&list)[N], const std::string& v) {
  for (size_t i = 0; i < N; ++i)
    if (v == list[i]) return int(i);
  return 0;
}

// 이름 목록 콤보. 바뀌었으면 참
template <size_t N>
bool combo(const char* id, int* idx, const char* const (&names)[N], float width = 150) {
  ImGui::SetNextItemWidth(width);
  bool changed = false;
  if (ImGui::BeginCombo(id, names[std::clamp(*idx, 0, int(N) - 1)])) {
    for (size_t i = 0; i < N; ++i)
      if (ImGui::Selectable(names[i], int(i) == *idx)) {
        *idx = int(i);
        changed = true;
      }
    ImGui::EndCombo();
  }
  return changed;
}

}  // namespace

void EditorUi::draw_city() {
  const city::CityModel& model = ed_.city_model();
  // 도시가 바뀐 때만 묻는다 (한 프레임에 여러 번 생성 결과를 훑지 않게)
  if (city_.model != &model || city_.revision != model.revision()) {
    city_.model = &model;
    city_.revision = model.revision();
    city_.info = ed_.run("city.info");
    Json q = Json::object();
    q.set("limit", 300.0);
    city_.issues = ed_.run("city.validate", q);
    city_.edits = ed_.run("city.edits.list");
  }
  const Json& info = city_.info;
  const Json& st = ed_.settings();
  auto set = [&](const char* key, Json v) {
    Json a = Json::object();
    a.set(key, std::move(v));
    ed_.run("settings.set", a, "editor");
  };

  // ---- 요약
  if (!info.flag("own", false))
    ImGui::TextColored(kDim, "%s", tr("예시 도시를 보여 주는 중 (고치면 이 씬의 도시가 된다)"));
  if (!info.flag("ok", true)) ImGui::TextColored(kRed, "%s", info.str("error").c_str());
  ImGui::Text("도로 %d · 구역 %d · 필지 %d · 건물 %d · 소품 %d · 교차로 %d", int(info.num("roads", 0)), int(info.num("zones", 0)),
              int(info.num("parcels", 0)), int(info.num("buildings", 0)), int(info.num("props", 0)),
              int(info.num("junctions", 0)));
  ImGui::TextColored(kDim, "생성 %.0f ms · 칸 %d개 중 %d개 다시 올림", info.num("ms", 0), int(info.num("cells", 0)),
                     int(info.num("changed_cells", 0)));
  if (ImGui::SmallButton(tr("빈 땅으로"))) {
    Json a = Json::object();
    a.set("from", "empty");
    invoke("city.new", a);
  }
  ImGui::SameLine();
  if (ImGui::SmallButton(tr("예시 도시로"))) {
    Json a = Json::object();
    a.set("from", "sample");
    invoke("city.new", a);
  }

  // ---- 도구
  ImGui::SeparatorText(tr("도시 도구"));
  std::string tool = "off";
  if (city_tool) tool = city_tool();
  else if (Json r = ed_.run("view.city"); r.is_obj()) tool = r.str("tool", "off");
  static const std::pair<const char*, const char*> kTools[] = {
      {"road", "도로"}, {"paint", "칠하기"}, {"parcels", "필지"}, {"building", "건물"}, {"snap", "붙이기"}};
  for (size_t i = 0; i < std::size(kTools); ++i) {
    if (i) ImGui::SameLine();
    if (ImGui::RadioButton(tr(kTools[i].second), tool == kTools[i].first)) {
      Json a = Json::object();
      a.set("tool", tool == kTools[i].first ? "off" : kTools[i].first);
      ed_.run("view.city", a, "editor");
    }
  }
  {
    int p = index_of(kProfiles, st.str("city_road_profile", "2lane"));
    ImGui::TextUnformatted(tr("도로 단면"));
    ImGui::SameLine(120);
    if (combo("##city_profile", &p, kProfileNames)) set("city_road_profile", kProfiles[p]);
    int u = index_of(kUses, st.str("city_paint_use", "commercial"));
    ImGui::TextUnformatted(tr("칠할 쓰임"));
    ImGui::SameLine(120);
    if (combo("##city_use", &u, kUseNames)) set("city_paint_use", kUses[u]);
    ImGui::SameLine();
    double radius = st.num("city_paint_radius", 12);
    ImGui::SetNextItemWidth(70);
    if (ImGui::InputDouble("##city_radius", &radius, 0, 0, "%.0f m", ImGuiInputTextFlags_EnterReturnsTrue))
      set("city_paint_radius", std::clamp(radius, 1.0, 200.0));
    help_marker("붓 반지름");
    double width = st.num("city_parcel_width", 20);
    ImGui::TextUnformatted(tr("필지 폭"));
    ImGui::SameLine(120);
    ImGui::SetNextItemWidth(150);
    if (ImGui::InputDouble("##city_parcel", &width, 0, 0, "%.0f m", ImGuiInputTextFlags_EnterReturnsTrue))
      set("city_parcel_width", std::clamp(width, 4.0, 200.0));
    int sm = index_of(kSnapModes, st.str("city_snap_mode", "any"));
    ImGui::TextUnformatted(tr("붙이기"));
    ImGui::SameLine(120);
    if (combo("##city_snap", &sm, kSnapNames)) set("city_snap_mode", kSnapModes[sm]);
    ImGui::SameLine();
    bool drag_snap = st.flag("snap_city", false);
    if (ImGui::Checkbox(tr("물체 끌 때도"), &drag_snap)) set("snap_city", drag_snap);
  }

  // ---- 구역 규칙
  const Json& src = model.source_json();
  if (ImGui::CollapsingHeader(tr("구역 규칙"))) {
    const Json* zone = nullptr;
    for (const auto& z : items(src["zones"]))
      if (z.str("id") == city_.zone) zone = &z;
    if (!zone && !items(src["zones"]).empty()) {
      city_.zone = items(src["zones"])[0].str("id");
      zone = &items(src["zones"])[0];
    }
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##city_zone", city_.zone.empty() ? "-" : city_.zone.c_str())) {
      for (const auto& z : items(src["zones"])) {
        const std::string label = z.str("id") + "  (" + z.str("use") + ")";
        if (ImGui::Selectable(label.c_str(), z.str("id") == city_.zone)) city_.zone = z.str("id");
      }
      ImGui::EndCombo();
    }
    if (zone) {
      auto apply = [&](Json a) {
        a.set("zone", city_.zone);
        invoke("city.zone.rules", a);
      };
      int u = index_of(kUses, zone->str("use"));
      ImGui::TextUnformatted(tr("쓰임"));
      ImGui::SameLine(120);
      if (combo("##zone_use", &u, kUseNames)) {
        Json a = Json::object();
        a.set("use", kUses[u]);
        apply(std::move(a));
      }
      int sidx = index_of(kStyles, zone->str("style"));
      ImGui::TextUnformatted(tr("건물 스타일"));
      ImGui::SameLine(120);
      if (combo("##zone_style", &sidx, kStyleNames)) {
        Json a = Json::object();
        if (sidx == 0) a.set("clear_style", true);
        else a.set("style", kStyles[sidx]);
        apply(std::move(a));
      }
      float density = float(zone->num("density", 0.6));
      ImGui::TextUnformatted(tr("밀도"));
      ImGui::SameLine(120);
      ImGui::SetNextItemWidth(150);
      ImGui::SliderFloat("##zone_density", &density, 0, 1, "%.2f");
      if (ImGui::IsItemDeactivatedAfterEdit()) {
        Json a = Json::object();
        a.set("density", double(density));
        apply(std::move(a));
      }
      int floors[2] = {1, 1};
      const Json& f = (*zone)["floors"];
      const bool has_floors = f.is_arr() && f.size() == 2;
      if (has_floors) {
        floors[0] = int(f[0].as_num());
        floors[1] = int(f[1].as_num());
      }
      ImGui::TextUnformatted(tr("층수"));
      ImGui::SameLine(120);
      ImGui::SetNextItemWidth(150);
      ImGui::InputInt2("##zone_floors", floors);
      if (ImGui::IsItemDeactivatedAfterEdit()) {
        Json a = Json::object();
        Json fl = Json::array();
        fl.push(double(std::clamp(std::min(floors[0], floors[1]), 1, 60)));
        fl.push(double(std::clamp(std::max(floors[0], floors[1]), 1, 60)));
        a.set("floors", std::move(fl));
        apply(std::move(a));
      }
      if (has_floors) {
        ImGui::SameLine();
        if (ImGui::SmallButton(tr("쓰임대로"))) {
          Json a = Json::object();
          a.set("floors", Json::array());
          apply(std::move(a));
        }
      }
      if (ImGui::SmallButton(tr("이 구역 지우기"))) {
        Json a = Json::object();
        a.set("zone", city_.zone);
        invoke("city.zone.remove", a);
      }
    }
  }

  // ---- 도로 따라 소품
  if (ImGui::CollapsingHeader(tr("도로 따라 소품"))) {
    combo("##prop_kind", &city_.prop_kind, kPropNames, 110);
    ImGui::SameLine();
    combo("##prop_class", &city_.prop_class, kClassNames, 110);
    combo("##prop_side", &city_.prop_side, kSideNames, 110);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(110);
    ImGui::InputDouble("##prop_spacing", &city_.prop_spacing, 0, 0, "%.0f m 간격");
    if (ImGui::Button(tr("늘어놓기"))) {
      Json a = Json::object();
      a.set("kind", kPropKinds[city_.prop_kind]);
      a.set("roadClass", kClasses[city_.prop_class]);
      a.set("side", kSides[city_.prop_side]);
      a.set("spacing", std::clamp(city_.prop_spacing, 2.0, 200.0));
      invoke("city.props.along", a);
    }
    for (const auto& r : items(src["props"])) {
      const std::string id = r.str("id");
      if (id.rfind("user.", 0) != 0) continue;
      ImGui::PushID(id.c_str());
      if (ImGui::SmallButton("x")) {
        Json a = Json::object();
        a.set("rule", id);
        invoke("city.props.remove", a);
      }
      ImGui::SameLine();
      ImGui::Text("%s", id.c_str());
      ImGui::PopID();
    }
  }

  // ---- 검사
  const Json& is = city_.issues;
  char head[96];
  std::snprintf(head, sizeof head, "%s (%d · %d · %d)###city_issues", tr("검사"), int(is.num("errors", 0)),
                int(is.num("rejects", 0)), int(is.num("warnings", 0)));
  if (ImGui::CollapsingHeader(head, ImGuiTreeNodeFlags_DefaultOpen)) {
    ImGui::TextColored(kDim, "%s", tr("오류 · 생성이 거른 것 · 경고. 누르면 그 자리로"));
    if (ImGui::BeginChild("##city_issue_list", {0, 160}, kChildBorder)) {
      int i = 0;
      for (const auto& it : items(is["items"])) {
        const std::string level = it.str("level");
        const ImVec4 col = level == "error" ? kRed : level == "reject" ? kAmber : kDim;
        ImGui::PushID(i++);
        ImGui::PushStyleColor(ImGuiCol_Text, col);
        const std::string label = "[" + level + "] " + it.str("where") + "  " + it.str("msg");
        const bool clicked = ImGui::Selectable(label.c_str());
        ImGui::PopStyleColor();
        if (clicked && it["at"].is_arr()) {
          Json a = Json::object();
          Json p = Json::array();
          p.push(it["at"][0].as_num());
          p.push(0.0);
          p.push(it["at"][1].as_num());
          a.set("position", std::move(p));
          ed_.run("view.goto", a, "editor");
        }
        ImGui::PopID();
      }
      if (items(is["items"]).empty()) ImGui::TextColored(kGreen, "%s", tr("문제 없음"));
    }
    ImGui::EndChild();
  }

  // ---- 손으로 고친 것
  const Json& ed = city_.edits;
  std::snprintf(head, sizeof head, "%s (%d · %d)###city_edits", tr("손으로 고친 것"), int(ed.num("kept", 0)), int(ed.num("lost", 0)));
  if (ImGui::CollapsingHeader(head)) {
    ImGui::TextColored(kDim, "%s", tr("다시 생성해도 지켜진 것 · 생성 건물 id가 바뀌어 잃은 것"));
    int i = 0;
    for (const auto& it : items(ed["items"])) {
      ImGui::PushID(i++);
      if (ImGui::SmallButton(tr("되돌리기"))) {
        Json a = Json::object();
        a.set("id", it.str("id"));
        invoke("city.edits.revert", a);
      }
      ImGui::SameLine();
      const bool held = it.flag("held", true);
      ImGui::TextColored(held ? kGreen : kAmber, "%s %s %s", it.str("id").c_str(), it.str("kind").c_str(), it.str("target").c_str());
      if (!held) help_marker("다시 생성한 뒤 이 고침이 맞는 건물이 없음");
      ImGui::PopID();
    }
  }

  // ---- 가져오기
  if (ImGui::CollapsingHeader(tr("가져오기"))) {
    ImGui::SetNextItemWidth(-60);
    input_string("##city_import", &city_.import_path, 0, ".osm .geojson .json .shp");
    ImGui::SameLine();
    static constexpr const char* kModes[] = {"새 도시", "더하기"};
    combo("##city_import_mode", &city_.import_mode, kModes, 52);
    ImGui::BeginDisabled(city_.import_path.empty());
    if (ImGui::Button(tr("지도 가져오기"))) {
      Json a = Json::object();
      a.set("path", city_.import_path);
      a.set("mode", city_.import_mode ? "add" : "new");
      invoke("city.import", a);
    }
    ImGui::EndDisabled();
  }
}

}  // namespace prism::ui
