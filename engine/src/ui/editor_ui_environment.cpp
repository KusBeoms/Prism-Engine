// 그리기 패널 안 환경·날씨 묶음 (자연현상 1단계, ImGui 판). 새 에디터(Electron)는 환경·날씨 창이 같은 명령을 부른다.
// 값은 time.get·weather.get·wind.get에서 읽고, 칸은 time.set·weather.set·wind.set 스키마로 만든다.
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
      if (auto m = ed_.meta("weather.set")) {
        Json cur = w["state"];
        cur.set("enabled", w["enabled"]);
        fields_table("##weather", m->schema["properties"], cur,
                     {"enabled", "cloud_cover", "precipitation", "precip_kind", "temperature", "fog", "lightning_rate", "dust",
                      "wetness", "puddles", "snow_cover"},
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
}

}  // namespace prism::ui
