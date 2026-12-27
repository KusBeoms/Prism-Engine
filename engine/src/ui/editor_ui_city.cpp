// 도시 편집 패널: 도시 요약, 3D 뷰 도시 도구 고르기와 도구 설정(도로 단면, 칠할 쓰임, 필지 폭, 붙이기 방식),
// 구역 규칙(층수·쓰임·스타일·밀도), 도로 따라 소품, 검사 목록(누르면 그 자리로), 손으로 고친 것(되돌리기),
// 지도 가져오기(OSM·GeoJSON·Shapefile), 지형(붓 모드·세기·길 폭과 비탈·높이 지도·편집 목록).
// 바꾸는 일은 모두 city.*·terrain.* 명령으로 한다.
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
constexpr const char* kTerrainModes[] = {"raise", "lower", "flatten", "smooth", "path", "layer", "foliage", "place"};
constexpr const char* kTerrainModeNames[] = {"올리기", "내리기", "평평하게", "부드럽게", "길 깎고 메우기", "땅 층 칠하기", "풀·나무 칠하기", "칠해 놓기"};
constexpr const char* kLayers[] = {"dirt", "grass", "rock", "clear"};
constexpr const char* kLayerNames[] = {"흙", "풀", "바위", "층 지우기"};
constexpr const char* kFoliage[] = {"grass", "tree"};
constexpr const char* kFoliageNames[] = {"풀", "나무"};
constexpr const char* kPlaceSources[] = {"tree", "bush", "rock", "box", "node"};
constexpr const char* kPlaceSourceNames[] = {"나무", "덤불", "바위", "상자", "고른 노드"};
constexpr const char* kFits[] = {"grid", "image"};
constexpr const char* kFitNames[] = {"지금 땅 넓이에 맞춤", "화소 하나 = 5m 칸"};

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
    city_.terrain = ed_.run("terrain.edits");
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
    ImGui::TextColored(kDim, "%s", tr("이 씬에는 도시가 없음 (도로나 지형을 그으면 빈 땅에서 시작)"));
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
  if (info.flag("own", false)) {
    ImGui::SameLine();
    if (ImGui::SmallButton(tr("도시 지우기"))) invoke("city.remove", Json::object());
  }

  // ---- 도구
  ImGui::SeparatorText(tr("도시 도구"));
  std::string tool = "off";
  if (city_tool) tool = city_tool();
  else if (Json r = ed_.run("view.city"); r.is_obj()) tool = r.str("tool", "off");
  static const std::pair<const char*, const char*> kTools[] = {
      {"road", "도로"}, {"paint", "칠하기"}, {"parcels", "필지"}, {"building", "건물"},
      {"snap", "붙이기"}, {"terrain", "지형"}, {"road_edit", "도로 고치기"}};
  for (size_t i = 0; i < std::size(kTools); ++i) {
    if (i) ImGui::SameLine();
    if (ImGui::RadioButton(tr(kTools[i].second), tool == kTools[i].first)) {
      Json a = Json::object();
      a.set("tool", tool == kTools[i].first ? "off" : kTools[i].first);
      ed_.run("view.city", a, "editor");
    }
  }
  // 3D 뷰에서 고른 도로·건물 (도로 고치기, 건물 도구)
  if (Json picked = ed_.run("view.city"); picked.is_obj()) {
    if (const std::string road = picked.str("road"); !road.empty()) {
      ImGui::TextUnformatted(tr("고른 도로"));
      ImGui::SameLine(120);
      ImGui::TextUnformatted(road.c_str());
      // 지금 단면 (도시 원본의 차선 수·일방통행·등급)
      for (const Json& r : uc::items(ed_.city_model().source_json()["roads"]))
        if (r.str("id") == road) {
          ImGui::SameLine();
          ImGui::TextColored(kDim, "· %s %d%s%s%s", tr("차선"), int(r.num("lanes", 2)), r.flag("oneWay", false) ? tr(" · 일방통행") : "",
                             r.has("class") ? " · " : "", r.str("class").c_str());
        }
      int p = -1;
      ImGui::SetNextItemWidth(150);
      if (ImGui::BeginCombo("##road_profile", tr("단면 바꾸기"))) {
        for (size_t i = 0; i < std::size(kProfiles); ++i)
          if (ImGui::Selectable(tr(kProfileNames[i]))) p = int(i);
        ImGui::EndCombo();
      }
      if (p >= 0) {
        Json a = Json::object();
        a.set("road", road);
        a.set("profile", kProfiles[p]);
        invoke("city.road.profile", a);
      }
      ImGui::SameLine();
      if (ImGui::SmallButton(tr("도로 지우기"))) {
        Json a = Json::object();
        a.set("road", road);
        invoke("city.road.remove", a);
      }
    }
    if (const std::string b = picked.str("building"); !b.empty()) {
      ImGui::TextUnformatted(tr("고른 건물"));
      ImGui::SameLine(120);
      ImGui::TextUnformatted(b.c_str());
      int si = -1;
      ImGui::SetNextItemWidth(150);
      if (ImGui::BeginCombo("##building_style", tr("스타일 바꾸기"))) {
        for (size_t i = 1; i < std::size(kStyles); ++i)
          if (ImGui::Selectable(tr(kStyleNames[i]))) si = int(i);
        ImGui::EndCombo();
      }
      if (si > 0) {
        Json a = Json::object();
        a.set("id", b);
        a.set("style", kStyles[si]);
        invoke("city.building.style", a);
      }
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

  // ---- 지형 (C3b)
  char thead[96];
  std::snprintf(thead, sizeof thead, "%s (%d)###city_terrain", tr("지형"), int(city_.terrain["edits"].size()));
  if (ImGui::CollapsingHeader(thead)) {
    int mode = index_of(kTerrainModes, st.str("terrain_mode", "raise"));
    ImGui::TextUnformatted(tr("붓"));
    ImGui::SameLine(120);
    if (combo("##terrain_mode", &mode, kTerrainModeNames)) {
      set("terrain_mode", kTerrainModes[mode]);
      Json a = Json::object();
      a.set("tool", "terrain");
      ed_.run("view.city", a, "editor");
    }
    auto num_row = [&](const char* label, const char* key, double def, double lo, double hi, const char* fmt, const char* tip) {
      double v = st.num(key, def);
      ImGui::TextUnformatted(tr(label));
      ImGui::SameLine(120);
      ImGui::SetNextItemWidth(150);
      ImGui::PushID(key);
      if (ImGui::InputDouble("##v", &v, 0, 0, fmt, ImGuiInputTextFlags_EnterReturnsTrue)) set(key, std::clamp(v, lo, hi));
      ImGui::PopID();
      if (tip) help_marker(tip);
    };
    auto pick_row = [&](const char* label, const char* key, const char* def, const auto& values, const auto& names) {
      int k = index_of(values, st.str(key, def));
      ImGui::TextUnformatted(tr(label));
      ImGui::SameLine(120);
      ImGui::PushID(key);
      if (combo("##v", &k, names)) set(key, values[k]);
      ImGui::PopID();
    };
    if (mode != 4) num_row("반경", "terrain_radius", 15, 0.5, 200, "%.1f m", nullptr);
    if (mode >= 5) {
      if (mode == 5) {
        pick_row("땅 층", "terrain_layer", "grass", kLayers, kLayerNames);
        num_row("붓 세기", "terrain_paint_strength", 0.6, 0, 1, "%.2f", "0이면 그대로, 1이면 한 획에 끝까지");
      } else if (mode == 6) {
        pick_row("심을 것", "terrain_foliage", "grass", kFoliage, kFoliageNames);
        num_row("밀도", "terrain_density", 40, 0, 100, "%.1f", "100m²마다 그루 수");
      } else {
        pick_row("놓을 것", "place_source", "tree", kPlaceSources, kPlaceSourceNames);
        num_row("밀도", "place_density", 4, 0.01, 100, "%.2f", "100m²마다 개수");
        if (st.str("place_source", "tree") == "node") {
          const auto& sel = ed_.selection();
          ImGui::TextColored(kDim, "%s %d", tr("노드 id"), int(st.num("place_node", 0)));
          ImGui::SameLine();
          ImGui::BeginDisabled(sel.empty());
          if (ImGui::SmallButton(tr("고른 것으로"))) set("place_node", double(sel.front()));
          ImGui::EndDisabled();
        }
      }
      if (mode >= 6) {
        bool erase = st.flag("terrain_erase", false);
        ImGui::TextUnformatted("");
        ImGui::SameLine(120);
        if (ImGui::Checkbox(tr("지우개"), &erase)) set("terrain_erase", erase);
      }
      if (mode == 6) {
        const auto& mesh = model.mesh();
        ImGui::TextColored(kDim, "%s %d · %s %d%s", tr("풀"), mesh.grass, tr("나무"), mesh.painted_trees,
                           mesh.foliage_capped ? tr(" (상한에 닿음)") : "");
      }
    } else if (mode < 4) {
      if (mode < 2) num_row("붓 세기", "terrain_strength", 2, 0, 50, "%.2f m/초", "누르고 있는 1초에 가운데가 올라가거나 내려가는 높이");
      else num_row("붓 세기", "terrain_strength", 1, 0, 1, "%.2f", "0이면 그대로, 1이면 1초 안에 거의 끝까지");
    } else {
      num_row("길 폭", "terrain_width", 8, 0.5, 200, "%.1f m", nullptr);
      num_row("깎는 비탈", "terrain_cut", 2, 0, 50, "%.1f", "가로/세로. 클수록 완만하다");
      num_row("메우는 비탈", "terrain_fill", 2, 0, 50, "%.1f", "가로/세로. 클수록 완만하다");
    }
    ImGui::TextColored(kDim, "%s", tr("3D 뷰에서 끌거나(붓) 점을 찍고 Enter(길)"));
    // 높이 지도
    ImGui::SeparatorText(tr("높이 지도"));
    ImGui::SetNextItemWidth(-1);
    input_string("##heightmap", &city_.heightmap_path, 0, ".png .exr .raw .r16 .r32");
    combo("##heightmap_fit", &city_.heightmap_fit, kFitNames, 170);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(60);
    ImGui::InputDouble("##hm_lo", &city_.heightmap_lo, 0, 0, "%.0f m");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(60);
    ImGui::InputDouble("##hm_hi", &city_.heightmap_hi, 0, 0, "%.0f m");
    help_marker("검정·흰색의 높이 (EXR·32비트 RAW는 값이 곧 미터)");
    ImGui::BeginDisabled(city_.heightmap_path.empty());
    if (ImGui::Button(tr("높이 지도 가져오기"))) {
      Json a = Json::object();
      a.set("path", city_.heightmap_path);
      a.set("fit", kFits[std::clamp(city_.heightmap_fit, 0, 1)]);
      a.set("min_height", std::clamp(city_.heightmap_lo, -400.0, 400.0));
      a.set("max_height", std::clamp(city_.heightmap_hi, -400.0, 400.0));
      invoke("terrain.import", a);
    }
    ImGui::EndDisabled();
    // 편집 목록
    ImGui::SeparatorText(tr("지형 편집"));
    int ti = 0;
    for (const auto& e : items(city_.terrain["edits"])) {
      ImGui::PushID(ti++);
      if (ImGui::SmallButton("x")) {
        Json a = Json::object();
        a.set("id", e.str("id"));
        invoke("terrain.edit.remove", a);
      }
      ImGui::SameLine();
      std::string label = e.str("id") + "  " + e.str("kind") + (e["mode"].is_str() ? " " + e.str("mode") : std::string());
      if (e["layer"].is_str()) label += " " + e.str("layer");
      if (e["plant"].is_str()) label += " " + e.str("plant") + (e.flag("erase", false) ? " erase" : "");
      if (ImGui::Selectable(label.c_str()) && e["at"].is_arr()) {
        Json a = Json::object();
        Json p = Json::array();
        p.push(e["at"][0].as_num());
        p.push(0.0);
        p.push(e["at"][1].as_num());
        a.set("position", std::move(p));
        ed_.run("view.goto", a, "editor");
      }
      ImGui::PopID();
    }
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
