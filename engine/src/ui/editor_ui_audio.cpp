// 소리 패널 (C5-1 343·344): 소리 놓기, 모두 재생·멈춤, 전체 크기, 씬 소리 목록(▶·■, 거리·크기),
// 고른 소리의 값(소리 파일·크기·되풀이·거리·저절로 재생), 접촉 소리·공간 음향·비바람 소리 설정, 고른 물체의 소리 재질.
// 범위 손잡이는 3D 뷰(viewport_audio.cpp).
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

  // 소리 개편 2·3단계: 접촉 소리·공간 음향 (씬에 남고 되돌려진다). Electron 판은 소리 창이 스키마로 만든다
  static Json presets;
  if (!presets.is_obj()) presets = run("audio.material.presets", Json::object());
  auto preset_combo = [&](const char* id, std::string& cur) {
    bool changed = false;
    ImGui::SetNextItemWidth(130);
    if (ImGui::BeginCombo(id, cur.c_str())) {
      const Json plist = presets.is_obj() ? presets["presets"] : Json();
      for (const Json& p : items(plist)) {
        const std::string name = p.str("name", "");
        if (ImGui::Selectable((p.str("title", name) + "##" + name).c_str(), name == cur)) cur = name, changed = true;
      }
      ImGui::EndCombo();
    }
    return changed;
  };
  if (ImGui::CollapsingHeader(tr("부딪힘·긁힘·굴림 소리"))) {
    const Json ci = run("audio.contact.info", Json::object());
    bool on = ci.is_obj() && ci.flag("enabled", true);
    float gain = float(ci.is_obj() ? ci.num("gain", 1) : 1);
    std::string ground = ci.is_obj() ? ci.str("ground", "concrete") : "concrete";
    Json a = Json::object();
    if (ImGui::Checkbox(tr("플레이 중 접촉 소리"), &on)) a.set("enabled", on);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(110);
    ImGui::SliderFloat(tr("크기##contact"), &gain, 0.0f, 2.0f, "%.2f");
    if (ImGui::IsItemDeactivatedAfterEdit()) a.set("gain", double(gain));
    ImGui::TextUnformatted(tr("땅"));
    ImGui::SameLine();
    if (preset_combo("##ground", ground)) a.set("ground", ground);
    if (a.size()) run("audio.contact.set", a);
    if (ci.is_obj())
      ImGui::TextColored(kDim, "%s %d · %s %d", tr("부딪힘"), int(ci.num("impacts", 0)), tr("긁힘·굴림"), int(ci.num("continuous", 0)));
    // 두 재질을 골라 바로 들어 보기
    static std::string ta = "metal", tb = "concrete";
    static int kind = 0;
    preset_combo("##ta", ta);
    ImGui::SameLine();
    preset_combo("##tb", tb);
    static const char* kKinds[] = {"impact", "slide", "roll"};
    const char* kind_names[] = {tr("부딪힘"), tr("긁힘"), tr("굴림")};
    ImGui::SetNextItemWidth(90);
    ImGui::Combo("##kind", &kind, kind_names, 3);
    ImGui::SameLine();
    if (ImGui::Button(tr("들어 보기"))) {
      Json t = Json::object();
      t.set("a", ta);
      t.set("b", tb);
      t.set("kind", kKinds[kind]);
      run("audio.contact.test", t);
    }
  }
  if (ImGui::CollapsingHeader(tr("공간 음향"))) {
    static Json env;
    static double env_at = -1;
    if (!env.is_obj() || ImGui::GetTime() - env_at > 0.25) {
      env = run("audio.env.info", Json::object());
      env_at = ImGui::GetTime();
    }
    const Json& st = env.is_obj() ? env["settings"] : Json();
    Json a = Json::object();
    struct Flag {
      const char* key;
      const char* title;
    };
    static const Flag kFlags[] = {{"reverb", "잔향"}, {"reflections", "초기 반사"}, {"occlusion", "벽 너머 막힘"}, {"doppler", "도플러"}, {"hrtf", "머리 전달"}};
    for (size_t i = 0; i < std::size(kFlags); ++i) {
      bool v = st.flag(kFlags[i].key, true);
      if (i % 3) ImGui::SameLine();
      if (ImGui::Checkbox(tr(kFlags[i].title), &v)) a.set(kFlags[i].key, v);
    }
    float rg = float(st.num("reverb_gain", 1));
    ImGui::SetNextItemWidth(110);
    ImGui::SliderFloat(tr("잔향 크기"), &rg, 0.0f, 2.0f, "%.2f");
    if (ImGui::IsItemDeactivatedAfterEdit()) a.set("reverb_gain", double(rg));
    if (a.size()) {
      run("audio.env.set", a);
      env_at = -1;
    }
    if (env.is_obj() && env["rt60"].is_arr() && env["rt60"].size() == 3)
      ImGui::TextColored(kDim, "%s %.1f m · %s %.0f%% · RT60 %.2f / %.2f / %.2f s", tr("방"), env.num("room", 0), tr("막힘"),
                         env.num("enclosure", 0) * 100.0, env["rt60"][0].as_num(), env["rt60"][1].as_num(), env["rt60"][2].as_num());
  }
  if (ImGui::CollapsingHeader(tr("비·바람 소리"))) {
    const Json ai = run("audio.ambience.info", Json::object());
    const Json& st = ai.is_obj() ? ai["settings"] : Json();
    Json a = Json::object();
    bool follow = st.flag("follow_weather", true);
    if (ImGui::Checkbox(tr("날씨 따르기"), &follow)) a.set("follow_weather", follow);
    if (ai.is_obj()) {
      ImGui::SameLine();
      ImGui::TextColored(kDim, "%s", ai.str("source", "") == "weather" ? tr("(날씨를 따르는 중)") : tr("(손으로 준 값)"));
    }
    struct Field {
      const char* key;
      const char* title;
      float lo, hi;
    };
    static const Field kFields[] = {{"rain", "비", 0, 1}, {"snow", "눈", 0, 1}, {"wind", "바람 m/s", 0, 40},
                                    {"gust", "돌풍", 0, 1}, {"thunder", "천둥 /분", 0, 20}, {"wet", "땅 젖음", 0, 1}, {"gain", "크기", 0, 2},
                                    {"water_gain", "물 소리", 0, 2}, {"fire_gain", "불 소리", 0, 2}, {"explosion_gain", "폭발 소리", 0, 2}};
    for (const Field& fd : kFields) {
      float v = float(st.num(fd.key, std::string_view(fd.key).ends_with("gain") ? 1.0 : fd.key == std::string("gust") ? 0.3 : 0.0));
      ImGui::SetNextItemWidth(150);
      ImGui::SliderFloat((std::string(tr(fd.title)) + "##amb_" + fd.key).c_str(), &v, fd.lo, fd.hi, "%.2f");
      if (ImGui::IsItemDeactivatedAfterEdit()) a.set(fd.key, double(v));
    }
    if (a.size()) run("audio.ambience.set", a);
    if (ai.is_obj())
      ImGui::TextColored(kDim, "%s %.0f%% · %s %.2f · %s %.1f m/s", tr("하늘"), ai.num("sky", 1) * 100.0, tr("비"), ai.num("rain", 0), tr("바람"),
                         ai.num("wind", 0));
  }
  // 고른 물체의 재질 소리 값
  if (!ed_.selection().empty() && ImGui::CollapsingHeader(tr("고른 물체의 소리 재질"))) {
    Json q = Json::object();
    q.set("id", double(ed_.selection().front()));
    const Json of = run("audio.material.of", q);
    if (of.is_obj()) {
      std::string preset = of["values"].str("preset", "generic");
      const std::string mat = of.str("material", "");
      ImGui::TextColored(kDim, "%s: %s", tr("어디서"), of.str("from", "").c_str());
      if (!mat.empty() && preset_combo("##matpreset", preset)) {
        Json a = Json::object();
        a.set("material", mat);
        a.set("reset", true);
        a.set("preset", preset);
        run("audio.material.set", a);
      }
      if (mat.empty()) ImGui::TextColored(kDim, "%s", tr("재질이 없음. 몸체의 sound_material로 고른다"));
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
