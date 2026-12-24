// 그리기 패널 안 환경·날씨(자연현상 1단계)와 입자(2단계) 묶음 (ImGui 판). 새 에디터(Electron)는 환경·날씨·입자 창이 같은 명령을 부른다.
// 값은 time.get·weather.get·wind.get·particles.info에서 읽고, 칸은 time.set·weather.set·wind.set 스키마로 만든다.
#include <cstdio>
#include <string>

#include "prism/ui/editor_ui.hpp"
#include "ui_common.hpp"

namespace prism::ui {

using namespace uc;

namespace {

// 명령 스키마의 칸들을 표로: 값은 cur에서 읽고, 바꾸면 그 칸만 넣어 command를 부른다
template <class Tr, class Run>
void fields_table(const char* id, const Json& props, const Json& cur, std::initializer_list<const char*> keys, const char* command,
                  Tr tr, Run run) {
  if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchProp)) return;
  ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed, 170.0f);
  ImGui::TableSetupColumn("value");
  for (const char* k : keys) {
    const Json& ps = props[k];
    if (!ps.is_obj()) continue;
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::TextUnformatted(tr(ps.str("title", k).c_str()));
    ImGui::TableNextColumn();
    Json v = cur[k];
    if (v.is_null() && ps["default"].is_num()) v = ps["default"];
    if (schema_field(k, ps, v).changed) {
      Json a = Json::object();
      a.set(k, v);
      run(command, a);
    }
  }
  ImGui::EndTable();
}

}  // namespace

void EditorUi::draw_environment() {
  char line[200];
  auto call = [this](const char* name, const Json& a) { run(name, a); };
  auto trf = [this](const char* ko) { return tr(ko); };
  if (ImGui::CollapsingHeader(tr("환경·날씨"))) {
    // 시간대
    const Json t = ed_.run("time.get", Json::object());
    if (t.is_obj()) {
      std::snprintf(line, sizeof(line), "%s %s %.2f · %s %.1f° / %.1f° · %s %.0f%%", tr("지금"), t["now"].str("date").c_str(),
                    t["now"].num("hour", 0), tr("해"), t["sun"].num("elevation", 0), t["sun"].num("azimuth", 0), tr("달"),
                    t["moon"].num("illumination", 0) * 100);
      ImGui::TextColored(t.flag("night", false) ? kAmber : kDim, "%s", line);
      if (auto m = ed_.meta("time.set"))
        fields_table("##time", m->schema["properties"], t,
                     {"clock", "hour", "date", "running", "time_scale", "latitude", "longitude", "utc_offset", "auto_street_lights"},
                     "time.set", trf, call);
    }
    // 날씨: 미리 설정 단추와 값 몇 개, 나머지는 명령 창
    const Json w = ed_.run("weather.get", Json::object());
    if (w.is_obj()) {
      std::snprintf(line, sizeof(line), "%s: %s%s", tr("날씨"), w.str("preset").c_str(),
                    w.flag("changing", false) ? tr(" (바뀌는 중)") : "");
      ImGui::TextUnformatted(line);
      int col = 0;
      for (const char* p : {"clear", "partly_cloudy", "overcast", "fog", "drizzle", "rain", "shower", "thunderstorm", "snow",
                            "blizzard", "sandstorm"}) {
        if (col++ % 4) ImGui::SameLine();
        if (ImGui::SmallButton(p)) {
          Json a = Json::object();
          a.set("name", std::string(p));
          a.set("seconds", 5);
          run("weather.preset", a);
        }
      }
      if (ImGui::SmallButton(tr("번개 치기"))) run("weather.strike", Json::object());
      if (auto m = ed_.meta("weather.set")) {
        Json cur = w["state"];
        cur.set("enabled", w["enabled"]);
        fields_table("##weather", m->schema["properties"], cur,
                     {"enabled", "cloud_cover", "precipitation", "temperature", "fog", "lightning_rate", "dust",
                      "wetness", "puddles", "snow_cover", "precip_kind"},
                     "weather.set", trf, call);
      }
      command_item("weather.set", tr("날씨 값 모두 고치기..."), false);
      std::snprintf(line, sizeof(line), "%s %d", tr("날씨 구역"), int(w["zones"].size()));
      ImGui::TextColored(kDim, "%s", line);
      ImGui::SameLine();
      if (ImGui::SmallButton(tr("날씨 구역 만들기"))) {
        Json a = Json::object();
        a.set("shape", "weather_zone");
        run("scene.create", a);
      }
    }
    // 바람
    const Json wd = ed_.run("wind.get", Json::object());
    if (wd.is_obj())
      if (auto m = ed_.meta("wind.set")) fields_table("##wind", m->schema["properties"], wd, {"direction", "speed", "gust"}, "wind.set", trf, call);
  }
  if (ImGui::CollapsingHeader(tr("입자"))) {
    const Json info = ed_.run("particles.info", Json::object());
    if (info.is_obj()) {
      const Json& d = info["drawn"];
      std::snprintf(line, sizeof(line), "%s %d · %s %d · GPU %.1f MB", tr("방출기"), int(info.num("count", 0)), tr("산 입자 어림"),
                    int(info.num("particles_estimate", 0)), d.num("bytes", 0) / 1048576.0);
      ImGui::TextColored(kDim, "%s", line);
      for (const Json& e : items(info["emitters"])) {
        const std::string id = std::to_string(int(e.num("id", 0)));
        ImGui::PushID(id.c_str());
        ImGui::Text("%s (%s)", e.str("name").c_str(), e.str("preset").c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton(tr("한꺼번에 내기"))) {
          Json a = Json::object();
          Json ids = Json::array();
          ids.push(e.num("id", 0));
          a.set("ids", ids);
          a.set("count", 100);
          run("particles.burst", a);
        }
        ImGui::PopID();
      }
      if (ImGui::SmallButton(tr("입자 방출기 만들기"))) {
        Json a = Json::object();
        a.set("shape", "particle_emitter");
        run("scene.create", a);
      }
      ImGui::SameLine();
      if (ImGui::SmallButton(tr("모두 처음부터"))) run("particles.restart", Json::object());
      help_marker(tr("고른 노드의 미리 설정은 오른쪽 클릭 메뉴(입자 미리 설정), 값은 인스펙터의 입자 방출기 칸에서 바꾼다"));
    }
  }
  if (ImGui::CollapsingHeader(tr("물"))) {
    // 물 (자연현상 7단계): 씬의 물과 바람이 정한 파고, 미리 설정으로 만들기
    const Json info = ed_.run("water.info", Json::object());
    if (info.is_obj()) {
      const Json& d = info["drawn"];
      std::snprintf(line, sizeof(line), "%s %d · %s %.1f m/s · %s %d", tr("물"), int(info.num("count", 0)), tr("바람"),
                    info["wind"].num("speed", 0), tr("수면 정점"), int(d.num("vertices", 0)));
      ImGui::TextColored(kDim, "%s", line);
      if (d.flag("underwater", false)) ImGui::TextColored(kAmber, "%s", tr("물 밑"));
      for (const Json& b : items(info["bodies"])) {
        std::snprintf(line, sizeof(line), "%s (%s) · %s %.2f m", b.str("name").c_str(), b.str("kind").c_str(), tr("유의 파고"),
                      b.num("wave_height", 0));
        ImGui::TextUnformatted(line);
      }
      static const std::pair<const char*, const char*> kKinds[] = {{"ocean", "바다"}, {"lake", "호수"}, {"river", "강"}, {"waterfall", "폭포"}};
      bool first = true;
      for (auto& [name, label] : kKinds) {
        if (!first) ImGui::SameLine();
        first = false;
        if (ImGui::SmallButton(tr(label))) {
          // 물 노드를 만들고 그 미리 설정을 입힌다 (만든 노드가 골라져 있다)
          Json a = Json::object();
          a.set("shape", "water");
          a.set("name", tr(label));
          run("scene.create", a);
          Json p = Json::object();
          p.set("name", name);
          run("water.preset", p);
        }
      }
      ImGui::SameLine();
      if (ImGui::SmallButton(tr("곡선 강"))) {
        // 3D 커서에서 시작하는 강. 점은 3D 뷰에서 끌어 고친다
        const Json at = ed_.run("cursor.get", Json::object())["position"];
        const double x = at.is_arr() ? at[0].as_num() : 0, y = at.is_arr() ? at[1].as_num() : 0, z = at.is_arr() ? at[2].as_num() : 0;
        Json pts = Json::array();
        for (int i = 0; i < 4; ++i) {
          const double p[3] = {x + i * 10.0, y + 0.1, z + (i % 2 ? 4.0 : 0.0)};
          pts.push(Json::numbers(p, p + 3));
        }
        Json a = Json::object();
        a.set("points", std::move(pts));
        run("water.river", a);
      }
      ImGui::SameLine();
      if (ImGui::SmallButton(tr("3D 커서에 물결"))) {
        const Json at = ed_.run("cursor.get", Json::object())["position"];
        Json p = Json::object();
        p.set("x", at[0].as_num());
        p.set("z", at[2].as_num());
        run("water.splash", p);
      }
      help_marker(tr("파도는 바람(위 바람 칸)을 따른다. 값은 인스펙터의 물 칸, 그리기 켜고 끄기는 그리기 설정의 물 묶음에서 바꾼다"));
    }
  }
  if (ImGui::CollapsingHeader(tr("불·폭발·자국"))) {
    // 불·폭발·자국 (자연현상 9단계): 3D 커서 자리에서 폭발·자국, 불 영역에 불 붙이기·끄기
    const Json info = ed_.run("fx.info", Json::object());
    if (info.is_obj()) {
      std::snprintf(line, sizeof(line), "%s %d · %s %d", tr("폭발"), int(info["explosions"].size()), tr("자국"),
                    int(info["decals"].num("count", 0)));
      ImGui::TextColored(kDim, "%s", line);
      const Json cur = ed_.run("cursor.get", Json::object());
      static float size = 4;
      ImGui::SetNextItemWidth(120);
      ImGui::SliderFloat(tr("폭발 크기 (m)"), &size, 0.5f, 20.0f, "%.1f");
      if (ImGui::SmallButton(tr("3D 커서에서 폭발"))) {
        Json a = Json::object();
        a.set("position", cur["position"]);
        a.set("size", double(size));
        run("fx.explode", a);
      }
      static int kind = 0;
      static const char* kKinds[] = {"scorch", "soot", "wet", "crack", "leaves", "paint"};
      static const char* kKindLabels[] = {"그을음", "검댕", "젖은 자국", "금", "낙엽", "물감"};
      ImGui::SameLine();
      ImGui::SetNextItemWidth(100);
      if (ImGui::BeginCombo("##decal_kind", tr(kKindLabels[kind]))) {
        for (int i = 0; i < 6; ++i)
          if (ImGui::Selectable(tr(kKindLabels[i]), i == kind)) kind = i;
        ImGui::EndCombo();
      }
      ImGui::SameLine();
      if (ImGui::SmallButton(tr("3D 커서에 자국"))) {
        Json a = Json::object();
        a.set("position", cur["position"]);
        a.set("kind", kKinds[kind]);
        a.set("size", 2);
        run("fx.decal", a);
      }
      ImGui::SameLine();
      if (ImGui::SmallButton(tr("3D 커서 눈에 발자국"))) {
        Json a = Json::object();
        a.set("position", cur["position"]);
        run("snow.track", a);
      }
      for (const Json& f : items(info["fires"])) {
        const std::string id = std::to_string(int(f.num("id", 0)));
        ImGui::PushID(id.c_str());
        std::snprintf(line, sizeof(line), "%s · %s %d / %d · %s %d", f.str("name").c_str(), tr("타는 칸"), int(f.num("burning", 0)),
                      int(f.num("cells", 0)), tr("다 탄 칸"), int(f.num("burnt", 0)));
        ImGui::TextUnformatted(line);
        ImGui::SameLine();
        Json ids = Json::array();
        ids.push(f.num("id", 0));
        if (ImGui::SmallButton(tr("불 붙이기"))) {
          Json a = Json::object();
          a.set("ids", ids);
          run("fire.ignite", a);
        }
        ImGui::SameLine();
        if (ImGui::SmallButton(tr("불 끄기"))) {
          Json a = Json::object();
          a.set("ids", ids);
          run("fire.extinguish", a);
        }
        ImGui::PopID();
      }
      for (const Json& f : items(info["flammables"])) {
        ImGui::PushID(int(f.num("id", 0)));
        std::snprintf(line, sizeof(line), "%s · %s %d / %d · %s %d", f.str("name").c_str(), tr("타는 자리"), int(f.num("burning", 0)),
                      int(f.num("points", 0)), tr("다 탄 자리"), int(f.num("burnt", 0)));
        ImGui::TextUnformatted(line);
        ImGui::SameLine();
        if (ImGui::SmallButton(tr("불 붙이기"))) {
          Json a = Json::object(), ids = Json::array();
          ids.push(f.num("id", 0));
          a.set("ids", ids);
          run("fire.ignite", a);
        }
        ImGui::PopID();
      }
      if (ImGui::SmallButton(tr("불 영역 만들기"))) {
        Json a = Json::object();
        a.set("shape", "fire");
        run("scene.create", a);
      }
      ImGui::SameLine();
      if (ImGui::SmallButton(tr("모두 지우기"))) run("fx.clear", Json::object());
      help_marker(tr("불은 바람을 따라 번지고 비에 꺼진다. 불 영역 값은 인스펙터의 불 칸, 렌즈·열 아지랑이·흔들림은 그리기 설정의 색 보정·렌즈 묶음에서 바꾼다"));
    }
  }
}

}  // namespace prism::ui
