// 물리 패널 (C5-1 315–319): 충돌체 선 보이기, 고른 노드의 몸체 종류·값(무게·마찰·튀기·중력·처음 속도),
// 충돌체 맞추기(상자·구·볼록·메시)와 값, 물리만 돌려 보고 남기거나 되돌리기.
// 모든 동작은 settings.set·scene.set·component.remove·physics.collider.fit·play.* 명령을 부른다 (되돌리기는 명령이 한다).
// 3D 뷰의 충돌체 선·손잡이는 viewport_physics.cpp.
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "prism/editor/colliders.hpp"
#include "prism/ui/editor_ui.hpp"
#include "ui_common.hpp"

namespace prism::ui {

using namespace uc;

void EditorUi::draw_physics() {
  const editor::Scene& sc = ed_.scene();
  const bool playing = ed_.playing();

  // 보이기·돌려 보기
  {
    bool show = ed_.settings().flag("show_colliders", false);
    if (ImGui::Checkbox(tr("충돌체 선 보이기"), &show)) {
      Json a = Json::object();
      a.set("show_colliders", show);
      run("settings.set", a);
    }
    help_marker(tr("static 파랑, dynamic 초록, kinematic 주황. 켠 채 몸체 하나를 고르면 3D 뷰에서 면 손잡이로 충돌체 크기를 끈다"));
    Json info = run("physics.info", Json::object());
    if (info.is_obj())
      ImGui::TextColored(kDim, "%s %d · %s %d · %s %d", tr("움직임"), int(info.num("dynamic", 0)), tr("스스로"),
                         int(info.num("kinematic", 0)), tr("고정"), int(info.num("static", 0)));
    if (!playing) {
      if (ImGui::Button(tr("물리 돌려 보기"))) {
        Json a = Json::object();
        a.set("mode", "none");
        run("play.start", a);
      }
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
        ImGui::SetTooltip("%s", tr("플레이어 없이 몸체만 움직인다. 끝낼 때 결과를 남기거나 처음으로 되돌린다"));
    } else {
      const editor::PlayInfo& p = ed_.play();
      ImGui::Text("%s %.1f s", tr("돌리는 중"), p.time);
      if (info.is_obj() && info.flag("playing", false))
        ImGui::TextColored(kDim, "%s %d · %s %d · %s %d", tr("깨어 있음"), int(info.num("awake", 0)), tr("잠"),
                           int(info.num("sleeping", 0)), tr("접촉"), int(info.num("contacts", 0)));
      if (ImGui::Button(p.paused ? tr("계속") : tr("멈춤"))) run("play.pause");
      ImGui::SameLine();
      if (ImGui::Button(tr("한 프레임"))) run("play.step");
      ImGui::SameLine();
      if (ImGui::Button(tr("결과 남기기"))) {
        Json a = Json::object();
        a.set("keep", "all");
        run("play.stop", a);
      }
      ImGui::SameLine();
      if (ImGui::Button(tr("되돌리기"))) {
        Json a = Json::object();
        a.set("keep", "none");
        run("play.stop", a);
      }
    }
  }
  ImGui::Separator();

  // 고른 노드
  std::vector<NodeId> picked;
  for (NodeId id : ed_.selection())
    if (sc.get(id)) picked.push_back(id);
  if (picked.empty()) {
    ImGui::TextColored(kDim, "%s", tr("노드를 고르면 몸체와 충돌체를 고친다"));
    return;
  }
  const editor::Node* first = sc.get(picked[0]);
  Json ids = Json::array();
  for (NodeId id : picked) ids.push(double(id));
  if (picked.size() == 1) ImGui::Text("%s", first->name.c_str());
  else ImGui::Text("%s %d%s", tr("노드"), int(picked.size()), tr("개 (첫 노드 값을 보이고 모두 바꾼다)"));

  // 몸체 종류: 없음(메시면 고정 벽)·고정·움직임·스스로
  const Json& body = first->components["body"];
  const std::string type = body.is_obj() ? body.str("type", "dynamic") : "";
  static const char* kTypes[] = {"", "static", "dynamic", "kinematic"};
  static const char* kNames[] = {"몸체 없음", "고정", "움직임", "스스로 움직임"};
  ImGui::TextUnformatted(tr("몸체"));
  for (int i = 0; i < 4; ++i) {
    ImGui::SameLine();
    const bool on = type == kTypes[i];
    if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    if (ImGui::SmallButton(tr(kNames[i])) && !on) {
      Json a = Json::object();
      a.set("ids", ids);
      if (i == 0) {
        a.set("component", "body");
        run("component.remove", a);
      } else {
        a.set("component", "body");
        a.set("key", "type");
        a.set("value", kTypes[i]);
        run("scene.set", a);
      }
    }
    if (on) ImGui::PopStyleColor();
  }
  if (!body.is_obj() && first->components["mesh"].is_obj())
    ImGui::TextColored(kDim, "%s", tr("몸체가 없는 메시는 움직이지 않는 벽·바닥으로 친다"));

  // 값 표: 컴포넌트 스키마로
  auto fields = [&](const char* comp, const Json& cur, const char* table) {
    auto types = ed_.component_types().find(comp);
    if (types == ed_.component_types().end()) return;
    if (!ImGui::BeginTable(table, 2, ImGuiTableFlags_SizingStretchProp)) return;
    ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed, 120.0f);
    ImGui::TableSetupColumn("value");
    for (auto& [k, ps] : members(types->second.schema["properties"])) {
      if (std::string(comp) == "body" && k == "type") continue;
      const std::string shape = cur.str("shape", "box");
      if (std::string(comp) == "collider" && ((k == "radius" && shape != "sphere") || (k == "size" && shape == "sphere"))) continue;
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(tr(ps.str("title", k).c_str()));
      ImGui::TableNextColumn();
      ImGui::PushID(comp);
      ImGui::PushID(k.c_str());
      Json v = cur.has(k) ? cur[k] : ps["default"];
      const FieldEvents ev = schema_field(("##" + k).c_str(), ps, v);
      if (ev.activated && !physics_editing_) {
        Json a = Json::object();
        a.set("label", first->name + "." + comp + "." + k + " 바꿈");
        physics_editing_ = !run("edit.group.begin", a).is_null();
      }
      if (ev.changed) {
        Json a = Json::object();
        a.set("ids", ids);
        a.set("component", comp);
        if (std::string(comp) == "collider" && !first->components["collider"].is_obj()) {
          // 저절로 잰 충돌체를 처음 고치면 잰 값을 모두 넣고 그 칸을 바꾼다
          Json whole = editor::collider_json(editor::collider_spec(*first));
          whole.set(k, v);
          a.set("value", std::move(whole));
        } else {
          a.set("key", k);
          a.set("value", v);
        }
        run("scene.set", a);
      }
      if (ev.deactivated && physics_editing_ && !ImGui::IsAnyItemActive()) {
        run("edit.group.end");
        physics_editing_ = false;
      }
      ImGui::PopID();
      ImGui::PopID();
    }
    ImGui::EndTable();
  };
  if (body.is_obj()) fields("body", body, "##body_fields");

  // 충돌체
  ImGui::Separator();
  const Json& col = first->components["collider"];
  const editor::ColliderSpec spec = editor::collider_spec(*first);
  ImGui::Text("%s: %s%s", tr("충돌체"), tr(spec.shape == "sphere" ? "구" : spec.shape == "convex" ? "볼록" : spec.shape == "mesh" ? "메시" : "상자"),
              col.is_obj() ? "" : tr(" (메시에서 저절로)"));
  ImGui::TextUnformatted(tr("맞추기"));
  static const char* kShapes[] = {"box", "sphere", "convex", "mesh"};
  static const char* kShapeNames[] = {"상자", "구", "볼록", "메시"};
  for (int i = 0; i < 4; ++i) {
    ImGui::SameLine();
    if (ImGui::SmallButton(tr(kShapeNames[i]))) {
      Json a = Json::object();
      a.set("ids", ids);
      a.set("shape", kShapes[i]);
      run("physics.collider.fit", a);
    }
  }
  help_marker(tr("메시를 감싸는 상자·구, 메시 점의 볼록 껍질, 삼각형 그대로(움직이지 않는 몸체만, 움직이면 볼록)"));
  fields("collider", col.is_obj() ? col : editor::collider_json(spec), "##collider_fields");
  if (col.is_obj() && ImGui::SmallButton(tr("충돌체 떼기 (저절로 재기)"))) {
    Json a = Json::object();
    a.set("ids", ids);
    a.set("component", "collider");
    run("component.remove", a);
  }
}

}  // namespace prism::ui
