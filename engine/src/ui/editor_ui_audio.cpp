// 소리 패널 (C5-1 343·344): 소리 놓기, 모두 재생·멈춤, 전체 크기, 씬 소리 목록(▶·■, 거리·크기),
// 고른 소리의 값(소리 파일·크기·되풀이·거리·저절로 재생). 범위 손잡이는 3D 뷰(viewport_audio.cpp).
// 모든 동작은 scene.create·scene.set·selection.set·settings.set·audio.* 명령을 부른다 (MCP와 같은 길).
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "prism/ui/editor_ui.hpp"
#include "ui_common.hpp"

namespace prism::ui {

using namespace uc;

void EditorUi::draw_audio() {
  const editor::Scene& sc = ed_.scene();
  const Json info = run("audio.info", Json::object());

  // 장치·전체
  if (info.is_obj() && info.flag("device", false))
    ImGui::TextColored(kDim, "%s %d Hz", tr("소리 장치"), int(info.num("rate", 0)));
  else
    ImGui::TextColored(kDim, "%s", tr("소리 장치 없음 (웹은 화면을 한 번 누르면 켜진다)"));
  {
    float master = float(info.is_obj() ? info.num("master", 1.0) : 1.0);
    ImGui::SetNextItemWidth(160);
    if (ImGui::SliderFloat(tr("전체 크기"), &master, 0.0f, 2.0f, "%.2f")) {
      Json a = Json::object();
      a.set("master", double(master));
      run("audio.set", a);
    }
  }
  if (ImGui::Button(tr("소리 놓기"))) {
    Json a = Json::object();
    a.set("shape", "sound");
    const double xyz[3] = {ed_.cursor.x, ed_.cursor.y + 1.0, ed_.cursor.z};
    a.set("position", Json::numbers(std::begin(xyz), std::end(xyz)));
    run("scene.create", a);
  }
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
    ImGui::SetTooltip("%s", tr("3D 커서 자리에 소리를 놓는다. 3D 뷰의 원 손잡이로 들리는 거리를 끈다"));
  ImGui::SameLine();
  if (ImGui::Button(tr("모두 재생"))) {
    Json a = Json::object();
    a.set("all", true);
    run("audio.play", a);
  }
  ImGui::SameLine();
  if (ImGui::Button(tr("모두 멈춤"))) {
    Json a = Json::object();
    a.set("all", true);
    run("audio.stop", a);
  }
  {
    bool show = ed_.settings().flag("show_sounds", false);
    if (ImGui::Checkbox(tr("모든 소리 범위 보이기"), &show)) {
      Json a = Json::object();
      a.set("show_sounds", show);
      run("settings.set", a);
    }
  }
  ImGui::Separator();

  // 목록
  const Json& list = info.is_obj() ? info["sources"] : Json();
  const auto& sel = ed_.selection();
  ImGui::Text("%s %d", tr("씬 소리"), int(list.is_arr() ? list.size() : 0));
  if (!list.is_arr() || list.size() == 0) {
    ImGui::TextColored(kDim, "%s", tr("소리가 없음. '소리 놓기'로 만든다"));
  } else if (ImGui::BeginTable("##sounds", 4, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
    ImGui::TableSetupColumn("play", ImGuiTableColumnFlags_WidthFixed, 26.0f);
    ImGui::TableSetupColumn("name");
    ImGui::TableSetupColumn("dist", ImGuiTableColumnFlags_WidthFixed, 64.0f);
    ImGui::TableSetupColumn("gain", ImGuiTableColumnFlags_WidthFixed, 64.0f);
    for (const Json& s : items(list)) {
      const NodeId id = NodeId(s.num("id", 0));
      ImGui::PushID(int(id));
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      const bool playing = s.flag("playing", false);
      if (ImGui::SmallButton(playing ? "■" : "▶")) {
        Json a = Json::object();
        Json ids = Json::array();
        ids.push(double(id));
        a.set("ids", std::move(ids));
        run(playing ? "audio.stop" : "audio.play", a);
      }
      ImGui::TableNextColumn();
      const bool picked = std::find(sel.begin(), sel.end(), id) != sel.end();
      const std::string label = s.str("name", "") + "  " + s.str("clip", "");
      if (ImGui::Selectable(label.c_str(), picked, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap)) {
        Json a = Json::object();
        Json ids = Json::array();
        ids.push(double(id));
        a.set("ids", std::move(ids));
        run("selection.set", a);
      }
      ImGui::TableNextColumn();
      ImGui::TextColored(kDim, "%.1f m", s.num("distance", 0));
      ImGui::TableNextColumn();
      if (!s.flag("enabled", true)) ImGui::TextColored(kDim, "%s", tr("꺼짐"));
      else ImGui::TextColored(playing ? ImVec4(0.4f, 0.9f, 0.8f, 1) : kDim, "%.0f%%", s.num("gain", 0) * 100.0);
      ImGui::PopID();
    }
    ImGui::EndTable();
  }
  ImGui::Separator();

  // 고른 소리의 값
  std::vector<NodeId> picked;
  for (NodeId id : sel)
    if (const editor::Node* n = sc.get(id); n && n->components["sound"].is_obj()) picked.push_back(id);
  if (picked.empty()) {
    ImGui::TextColored(kDim, "%s", tr("소리를 고르면 값을 고친다"));
    return;
  }
  const editor::Node* first = sc.get(picked[0]);
  const Json& cur = first->components["sound"];
  Json ids = Json::array();
  for (NodeId id : picked) ids.push(double(id));
  ImGui::Text("%s", first->name.c_str());
  // 내장 소리 고르기
  {
    static const char* kBuiltin[] = {"tone:440", "tone:220", "noise", "hum", "chime"};
    ImGui::TextUnformatted(tr("내장"));
    for (const char* b : kBuiltin) {
      ImGui::SameLine();
      if (ImGui::SmallButton(b)) {
        Json a = Json::object();
        a.set("ids", ids);
        a.set("component", "sound");
        a.set("key", "clip");
        a.set("value", b);
        run("scene.set", a);
      }
    }
  }
  auto types = ed_.component_types().find("sound");
  if (types == ed_.component_types().end()) return;
  if (!ImGui::BeginTable("##sound_fields", 2, ImGuiTableFlags_SizingStretchProp)) return;
  ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed, 130.0f);
  ImGui::TableSetupColumn("value");
  for (auto& [k, ps] : members(types->second.schema["properties"])) {
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::TextUnformatted(tr(ps.str("title", k).c_str()));
    ImGui::TableNextColumn();
    ImGui::PushID(k.c_str());
    Json v = cur.has(k) ? cur[k] : ps["default"];
    const FieldEvents ev = schema_field(("##" + k).c_str(), ps, v);
    if (ev.activated && !audio_editing_) {
      Json a = Json::object();
      a.set("label", first->name + ".sound." + k + " 바꿈");
      audio_editing_ = !run("edit.group.begin", a).is_null();
    }
    if (ev.changed) {
      Json a = Json::object();
      a.set("ids", ids);
      a.set("component", "sound");
      a.set("key", k);
      a.set("value", v);
      run("scene.set", a);
    }
    if (ev.deactivated && audio_editing_ && !ImGui::IsAnyItemActive()) {
      run("edit.group.end");
      audio_editing_ = false;
    }
    ImGui::PopID();
  }
  ImGui::EndTable();
  // 소리 파일 검사
  const Json check = [&] {
    Json a = Json::object();
    a.set("clip", cur.str("clip", "tone:440"));
    return run("audio.clip.check", a);
  }();
  if (check.is_obj() && check.has("seconds"))
    ImGui::TextColored(kDim, "%.2f s · %d Hz · %d%s", check.num("seconds", 0), int(check.num("rate", 0)), int(check.num("channels", 1)),
                       tr("채널"));
  else
    ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.45f, 1), "%s", tr("소리 파일을 읽지 못함 (.wav 또는 내장 이름)"));
}

}  // namespace prism::ui
