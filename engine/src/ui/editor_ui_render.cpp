// 그리기 패널(C2): 품질 단계(낮음·보통·높음·웹), 그리기 경로·톤매핑·노출·자동 노출 범위·블룸·TAA·FXAA·해·환경광.
// 값은 render.info에서 읽고 바꾸는 일은 render.settings / render.quality 명령을 부른다(되돌리기는 명령이 한다).
#include <cstdio>
#include <string>

#include "prism/ui/editor_ui.hpp"
#include "ui_common.hpp"

namespace prism::ui {

using namespace uc;

void EditorUi::draw_render() {
  const Json info = ed_.run("render.info", Json::object());
  if (!info.is_obj()) return;
  const std::string quality = info.str("quality", "high");
  ImGui::TextUnformatted(tr("품질"));
  for (const char* q : {"low", "medium", "high", "web"}) {
    ImGui::SameLine();
    const bool on = quality == q;
    if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    const std::string label = std::string(q == std::string("low") ? tr("낮음") : q == std::string("medium") ? tr("보통")
                                          : q == std::string("high") ? tr("높음") : tr("웹")) + "##" + q;
    if (ImGui::SmallButton(label.c_str()) && !on) {
      Json a = Json::object();
      a.set("profile", std::string(q));
      run("render.quality", a);
    }
    if (on) ImGui::PopStyleColor();
  }
  help_marker(tr("낮음은 예전 모습(톤매핑 없이)과 반 해상도, 웹은 브라우저에 맞춘 가벼운 단계"));
  char line[160];
  std::snprintf(line, sizeof(line), "%s %d × %d · %s · TAA %s · %s %d", tr("내부 해상도"), int(info.num("width", 0)),
                int(info.num("height", 0)), info.flag("pbr", false) ? "PBR" : tr("예전 모습"),
                info.flag("taa", false) ? tr("켬") : tr("끔"), tr("블룸 단계"), int(info.num("bloom_levels", 0)));
  ImGui::TextColored(kDim, "%s", line);

  const auto meta = ed_.meta("render.settings");
  if (!meta) return;
  const Json& props = meta->schema["properties"];
  const Json& cur = info["settings"];
  const Json& eff = info["effective"];
  if (ImGui::BeginTable("##render", 2, ImGuiTableFlags_SizingStretchProp)) {
    ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed, 170.0f);
    ImGui::TableSetupColumn("value");
    for (auto& [k, ps] : members(props)) {
      if (k == "reset") continue;
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(tr(ps.str("title", k).c_str()));
      ImGui::TableNextColumn();
      Json v = cur[k];
      if (schema_field(k.c_str(), ps, v).changed) {
        Json a = Json::object();
        a.set(k, v);
        run("render.settings", a);
      }
      // 품질 단계 때문에 실제 값이 다르면 알린다
      if (!(eff[k] == cur[k])) {
        ImGui::SameLine();
        ImGui::TextColored(kAmber, "%s", tr("품질 단계가 바꿈"));
      }
    }
    ImGui::EndTable();
  }
  if (ImGui::SmallButton(tr("모두 기본값"))) {
    Json a = Json::object();
    a.set("reset", true);
    run("render.settings", a);
  }
}

}  // namespace prism::ui
