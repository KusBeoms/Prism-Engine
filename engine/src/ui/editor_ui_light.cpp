// 광원 패널 (C3a 177~185): 씬의 광원 목록(켜고 끄기·고르기·세기), 고른 광원의 값 한 곳(종류·색·색온도·세기와 단위·범위·각도·
// 면 크기·그림자), 새 광원 만들기, 도시 가로등 한꺼번에 켜기·밝기·색온도.
// 모든 동작은 scene.set·scene.create·light.unit·light.aim·render.settings 명령을 부른다(되돌리기는 명령이 한다).
// 값을 끄는 동안은 기록 하나로 묶는다. 3D 뷰의 범위·원뿔·방향 손잡이는 viewport_lights.cpp.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <vector>

#include "prism/editor/lights.hpp"
#include "prism/gfx/sky.hpp"
#include "prism/ui/editor_ui.hpp"
#include "ui_common.hpp"

namespace prism::ui {

using namespace uc;

namespace {

const char* type_label(const std::string& t) {
  if (t == "point") return "점";
  if (t == "spot") return "스포트";
  if (t == "directional") return "방향(해)";
  if (t == "rect") return "사각 면광";
  if (t == "disk") return "원판 면광";
  if (t == "sky") return "하늘";
  return "?";
}

// 이 종류에서 뜻이 있는 칸만
bool field_used(const std::string& k, const editor::LightSettings& s) {
  using gfx::LightType;
  const LightType t = s.type;
  if (k == "type" || k == "enabled" || k == "color" || k == "intensity" || k == "unit") return true;
  if (k == "use_temperature") return t != LightType::Sky;
  if (k == "temperature") return s.use_temperature && t != LightType::Sky;
  if (k == "range") return t != LightType::Directional && t != LightType::Sky;
  if (k == "cone_deg" || k == "inner_deg") return t == LightType::Spot;
  if (k == "width") return t == LightType::Rect || t == LightType::Disk;
  if (k == "height") return t == LightType::Rect;
  if (k == "cast_shadow") return t != LightType::Sky;
  if (k == "shadow_resolution" || k == "shadow_distance") return s.cast_shadow && t != LightType::Sky;
  return true;
}

}  // namespace

void EditorUi::draw_light() {
  const editor::Scene& sc = ed_.scene();
  Json list = ed_.run("light.list", Json::object());
  if (!list.is_obj()) return;

  // 새 광원
  {
    ImGui::TextUnformatted(tr("새 광원"));
    static const char* kTypes[] = {"point", "spot", "directional", "rect", "disk", "sky"};
    for (int i = 0; i < 6; ++i) {
      if (i) ImGui::SameLine();
      if (ImGui::SmallButton(tr(type_label(kTypes[i])))) {
        Json a = Json::object();
        a.set("shape", "light");
        a.set("name", std::string(type_label(kTypes[i])) + " 광원");
        Json light = Json::object();
        light.set("type", kTypes[i]);
        if (std::string(kTypes[i]) == "directional") {
          light.set("unit", "lux");
          light.set("intensity", 3.0);
        } else if (std::string(kTypes[i]) == "sky") {
          light.set("unit", "lux");
          light.set("intensity", 1.0);
        }
        Json comps = Json::object();
        comps.set("light", std::move(light));
        a.set("components", std::move(comps));
        // 3D 커서 자리에 (방향·하늘은 어디든 같다)
        const double xyz[3] = {ed_.cursor.x, ed_.cursor.y + 3.0, ed_.cursor.z};
        a.set("position", Json::numbers(std::begin(xyz), std::end(xyz)));
        run("scene.create", a);
      }
    }
  }
  ImGui::Separator();

  // 목록
  const auto& sel = ed_.selection();
  const Json& lights = list["lights"];
  ImGui::Text("%s %d", tr("씬 광원"), int(items(lights).size()));
  ImGui::SameLine();
  ImGui::TextColored(kDim, "(%s %d)", tr("한 프레임 최대"), int(list.num("max_per_frame", 128)));
  if (items(lights).empty()) {
    ImGui::TextColored(kDim, "%s", tr("광원이 없음. 위에서 만들거나 '만들기 > 광원'"));
  } else if (ImGui::BeginTable("##lights", 4, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                               {0, std::min(220.0f, 24.0f + 22.0f * float(items(lights).size()))})) {
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 24.0f);
    ImGui::TableSetupColumn(tr("이름"));
    ImGui::TableSetupColumn(tr("종류"), ImGuiTableColumnFlags_WidthFixed, 70.0f);
    ImGui::TableSetupColumn(tr("세기"), ImGuiTableColumnFlags_WidthFixed, 90.0f);
    for (const Json& l : items(lights)) {
      const NodeId id = NodeId(l.num("id", 0));
      ImGui::PushID(int(id));
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      bool on = l.flag("enabled", true);
      if (ImGui::Checkbox("##on", &on)) {
        Json a = Json::object();
        Json ids = Json::array();
        ids.push(double(id));
        a.set("ids", std::move(ids));
        a.set("component", "light");
        a.set("key", "enabled");
        a.set("value", on);
        run("scene.set", a);
      }
      ImGui::TableNextColumn();
      const bool picked = std::find(sel.begin(), sel.end(), id) != sel.end();
      if (ImGui::Selectable(l.str("name").c_str(), picked, ImGuiSelectableFlags_SpanAllColumns))
        select_node(id, ImGui::GetIO().KeyShift || ImGui::GetIO().KeyCtrl);
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(tr(type_label(l.str("type"))));
      ImGui::TableNextColumn();
      char buf[48];
      std::snprintf(buf, sizeof buf, "%.0f %s", l.num("intensity", 0), l.str("unit").c_str());
      ImGui::TextUnformatted(buf);
      ImGui::PopID();
    }
    ImGui::EndTable();
  }

  // 고른 광원의 값
  std::vector<NodeId> picked;
  for (NodeId id : sel)
    if (const editor::Node* n = sc.get(id); n && n->components["light"].is_obj()) picked.push_back(id);
  if (!picked.empty()) {
    ImGui::Separator();
    const editor::Node* first = sc.get(picked[0]);
    const Json& cur = first->components["light"];
    const editor::LightSettings s = editor::light_settings(cur);
    if (picked.size() == 1) ImGui::Text("%s", first->name.c_str());
    else ImGui::Text("%s %d%s", tr("광원"), int(picked.size()), tr("개 (첫 광원 값을 보이고 모두 바꾼다)"));
    Json ids = Json::array();
    for (NodeId id : picked) ids.push(double(id));
    auto types = ed_.component_types().find("light");
    if (types != ed_.component_types().end() &&
        ImGui::BeginTable("##light_fields", 2, ImGuiTableFlags_SizingStretchProp)) {
      ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed, 110.0f);
      ImGui::TableSetupColumn("value");
      for (auto& [k, ps] : members(types->second.schema["properties"])) {
        if (!field_used(k, s)) continue;
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(tr(ps.str("title", k).c_str()));
        ImGui::TableNextColumn();
        ImGui::PushID(k.c_str());
        Json v = cur.has(k) ? cur[k] : ps["default"];
        if (k == "unit") {
          // 단위를 바꾸면 밝기가 같게 숫자도 바꾼다 (light.unit)
          const std::string u = v.is_str() ? v.as_str() : "lm";
          ImGui::SetNextItemWidth(-FLT_MIN);
          if (ImGui::BeginCombo("##unit", u.c_str())) {
            for (const char* name : {"lm", "cd", "lux"}) {
              if (ImGui::Selectable(name, u == name) && u != name) {
                Json a = Json::object();
                a.set("ids", ids);
                a.set("unit", name);
                run("light.unit", a);
              }
            }
            ImGui::EndCombo();
          }
          help_marker(tr("lm 루멘(전체 빛), cd 칸델라(한 방향 세기), lux 럭스(1 m 떨어진 면의 밝기, 해는 이것)"));
          ImGui::PopID();
          continue;
        }
        const FieldEvents ev = schema_field(("##" + k).c_str(), ps, v);
        if (ev.activated && !light_editing_) {
          Json a = Json::object();
          a.set("label", first->name + ".light." + k + " 바꿈");
          light_editing_ = !run("edit.group.begin", a).is_null();
        }
        if (ev.changed) {
          Json a = Json::object();
          a.set("ids", ids);
          a.set("component", "light");
          a.set("key", k);
          a.set("value", v);
          run("scene.set", a);
        }
        if (ev.deactivated && light_editing_ && !ImGui::IsAnyItemActive()) {
          run("edit.group.end");
          light_editing_ = false;
        }
        if (k == "temperature") {
          // 그 색온도의 색
          const auto rgb = gfx::kelvin_to_rgb(s.temperature);
          const float mx = float(std::max({rgb[0], rgb[1], rgb[2], 1e-6}));
          ImGui::ColorButton("##kelvin", {float(rgb[0]) / mx, float(rgb[1]) / mx, float(rgb[2]) / mx, 1.0f},
                             ImGuiColorEditFlags_NoTooltip, {40, 12});
          ImGui::SameLine();
          ImGui::TextColored(kDim, "%s", tr("1900 촛불 · 3000 전구 · 5500 한낮 · 6500 흐린 하늘 · 10000 파란 하늘"));
        }
        ImGui::PopID();
      }
      ImGui::EndTable();
    }
    // 방향 바로 놓기
    if (s.type != gfx::LightType::Point && s.type != gfx::LightType::Sky) {
      ImGui::TextUnformatted(tr("비추는 쪽"));
      static const std::pair<const char*, std::array<double, 3>> kDirs[] = {
          {"아래", {0, -1, 0}}, {"비스듬히", {-0.5, -0.7, -0.5}}, {"앞(-Z)", {0, 0, -1}}, {"뒤(+Z)", {0, 0, 1}}};
      for (size_t i = 0; i < std::size(kDirs); ++i) {
        ImGui::SameLine();
        if (ImGui::SmallButton(tr(kDirs[i].first))) {
          Json a = Json::object();
          a.set("ids", ids);
          a.set("direction", Json::numbers(kDirs[i].second.begin(), kDirs[i].second.end()));
          run("light.aim", a);
        }
      }
      ImGui::SameLine();
      if (ImGui::SmallButton(tr("3D 커서로"))) {
        Json a = Json::object();
        a.set("ids", ids);
        const double xyz[3] = {ed_.cursor.x, ed_.cursor.y, ed_.cursor.z};
        a.set("target", Json::numbers(std::begin(xyz), std::end(xyz)));
        run("light.aim", a);
      }
      help_marker(tr("3D 뷰에서는 화살표 끝을 끌어 돌린다. 범위 점과 원뿔 점도 끌 수 있다"));
    }
    if (s.cast_shadow) {
      if (s.type == gfx::LightType::Directional)
        ImGui::TextColored(kDim, "%s", tr("그림자를 드리우는 방향 광원 가운데 가장 센 하나가 해 대신 단계 그림자를 맡는다"));
      else if (s.type != gfx::LightType::Sky)
        ImGui::TextColored(kDim, "%s", tr("그림자를 드리우는 광원 가운데 가깝고 센 것부터 정한 수만큼 그린다"));
    }
  }

  // 해와 달 (기능 184·183): 동그란 하늘 판에서 해를 끌면 해·달 자리와 하늘 색이 바뀐다
  ImGui::Separator();
  const Json now = ed_.run("render.settings", Json::object());
  const Json& cur = now["settings"];
  ImGui::TextUnformatted(tr("해와 달"));
  sun_dial(cur.num("sun_elevation", 53), cur.num("sun_azimuth", 59));
  settings_rows({"sun_elevation", "sun_azimuth", "sun_intensity", "sun_size", "sun_shadows", "shadow_resolution", "shadow_distance", "local_shadows"},
                cur, "해");
  // 도시 가로등 (기능 185)
  ImGui::Separator();
  const Json& street = list["street"];
  ImGui::Text("%s  %s %d", tr("도시 가로등"), tr("등"), int(street.num("lamps", 0)));
  settings_rows({"street_lights", "street_light_lm", "street_light_kelvin"}, cur, "가로등");
}

// render.settings 값 몇 줄 (끄는 동안 기록 하나)
void EditorUi::settings_rows(std::initializer_list<const char*> keys, const Json& cur, const char* label) {
  const auto meta = ed_.meta("render.settings");
  if (!meta) return;
  const Json& props = meta->schema["properties"];
  for (const char* k : keys) {
    if (!props.has(k)) continue;
    ImGui::PushID(k);
    Json v = cur[k];
    ImGui::TextUnformatted(tr(props[k].str("title", k).c_str()));
    ImGui::SameLine(120.0f);
    ImGui::SetNextItemWidth(-FLT_MIN);
    const FieldEvents ev = schema_field("##v", props[k], v);
    if (ev.activated && !light_editing_) {
      Json a = Json::object();
      a.set("label", std::string(label) + " " + k + " 바꿈");
      light_editing_ = !run("edit.group.begin", a).is_null();
    }
    if (ev.changed) {
      Json a = Json::object();
      a.set(k, v);
      run("render.settings", a);
    }
    if (ev.deactivated && light_editing_ && !ImGui::IsAnyItemActive()) {
      run("edit.group.end");
      light_editing_ = false;
    }
    ImGui::PopID();
  }
}

// 하늘 판: 가운데가 머리 위(90도), 안쪽 원 테두리가 지평선(0도), 바깥 원 테두리가 발밑(−90도).
// 위가 −z(북), 오른쪽이 +x. 해(노랑)를 끌면 높이·방위가 바뀌고, 달(흰색)은 늘 해 반대쪽에 있다.
// 안쪽 원은 그 때의 하늘 색(천정·지평선), 바깥 띠는 땅 색.
void EditorUi::sun_dial(double elevation, double azimuth) {
  const float R = 64.0f;
  const ImVec2 p0 = ImGui::GetCursorScreenPos();
  const ImVec2 c{p0.x + R + 4, p0.y + R + 4};
  ImGui::InvisibleButton("##sun_dial", {2 * R + 8, 2 * R + 8});
  dial_center_ = c;
  dial_radius_ = R;
  const bool active = ImGui::IsItemActive();
  if (ImGui::IsItemActivated() && !light_editing_) {
    Json a = Json::object();
    a.set("label", std::string("해 자리 바꿈"));
    light_editing_ = !run("edit.group.begin", a).is_null();
  }
  if (active) {
    const ImVec2 m = ImGui::GetIO().MousePos;
    const double dx = m.x - c.x, dy = m.y - c.y;
    const double r = std::min(double(R), std::sqrt(dx * dx + dy * dy));
    const double e = std::round((90.0 - 180.0 * r / R) * 10) / 10;
    double az = std::atan2(dx, dy) * 180.0 / 3.14159265358979;
    if (az < 0) az += 360;
    az = std::round(az * 10) / 10;
    if (std::abs(e - elevation) > 1e-9 || std::abs(az - azimuth) > 1e-9) {
      Json a = Json::object();
      a.set("sun_elevation", e);
      a.set("sun_azimuth", az);
      run("render.settings", a);
      elevation = e;
      azimuth = az;
    }
  }
  if (ImGui::IsItemDeactivated() && light_editing_) {
    run("edit.group.end");
    light_editing_ = false;
  }
  // 색 (선형 → 화면: 간단한 톤매핑과 감마)
  auto shown = [](const gfx::V3& v) {
    auto ch = [](double x) {
      const double t = x * 3 / (1 + x * 3);
      return float(std::pow(std::clamp(t, 0.0, 1.0), 1 / 2.2));
    };
    return ImGui::GetColorU32(ImVec4{ch(v[0]), ch(v[1]), ch(v[2]), 1});
  };
  const gfx::SkyParams sky = gfx::sky_for_sun(elevation, azimuth);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddCircleFilled(c, R, shown(sky.ground), 48);
  dl->AddCircleFilled(c, R * 0.5f, shown(sky.horizon), 48);
  dl->AddCircleFilled(c, R * 0.3f, shown(gfx::sky_radiance(sky, {0, 1, 0})), 48);
  dl->AddCircle(c, R * 0.5f, ImGui::GetColorU32(ImVec4{1, 1, 1, 0.35f}), 48);
  dl->AddCircle(c, R, ImGui::GetColorU32(ImVec4{1, 1, 1, 0.2f}), 48);
  auto at = [&](double e, double a) {
    const double r = R * (90.0 - e) / 180.0, rad = a * 3.14159265358979 / 180.0;
    return ImVec2{c.x + float(r * std::sin(rad)), c.y + float(r * std::cos(rad))};
  };
  const ImVec2 moon = at(-elevation, azimuth + 180);
  dl->AddCircleFilled(moon, 5.0f, ImGui::GetColorU32(ImVec4{0.85f, 0.88f, 0.95f, 1}));
  dl->AddCircleFilled({moon.x + 2.5f, moon.y - 1.5f}, 4.0f, shown(sky.ground));
  const ImVec2 sun = at(elevation, azimuth);
  dl->AddCircleFilled(sun, 7.0f, ImGui::GetColorU32(ImVec4{1.0f, 0.85f, 0.25f, 1}));
  dl->AddText({c.x - 4, p0.y}, ImGui::GetColorU32(ImGuiCol_TextDisabled), "N");
  const gfx::DirectLight l = gfx::direct_light(elevation, azimuth);
  ImGui::SameLine();
  ImGui::BeginGroup();
  ImGui::Text("%s %.1f°", tr("높이"), elevation);
  ImGui::Text("%s %.1f°", tr("방위"), azimuth);
  const std::string phase = l.phase;
  ImGui::TextColored(kDim, "%s", phase == "day" ? tr("낮: 해가 비춤") : phase == "dusk" ? tr("해 질 녘: 노을") : tr("밤: 달빛"));
  ImGui::TextColored(kDim, "%s", tr("판을 끌어 해를 옮긴다 (안쪽 원 밖은 밤)"));
  ImGui::EndGroup();
}

}  // namespace prism::ui
