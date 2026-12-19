// 길 찾기·군중 패널 (C5-1 300–303): 칸 색 보이기, 범위 잡기, 칸 통계와 다시 만들기, 설정(칸 크기·사람 크기·기울기·턱),
// 차로 보이기·고치기(3D 뷰에서 누르기·끌기)·손질 되돌리기, 사람·차 돌려 보기와 멈추기.
// 모든 동작은 settings.set·nav.*·scene.set 명령을 부른다 (MCP와 같은 길).
#include <cstdio>
#include <string>

#include "prism/ui/editor_ui.hpp"
#include "ui_common.hpp"

namespace prism::ui {

using namespace uc;

void EditorUi::draw_nav() {
  auto toggle = [&](const char* key, const char* label, const char* tip) {
    bool v = ed_.settings().flag(key, false);
    if (ImGui::Checkbox(tr(label), &v)) {
      Json a = Json::object();
      a.set(key, v);
      run("settings.set", a);
    }
    if (tip && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", tr(tip));
  };
  toggle("show_nav", "걸을 수 있는 곳 보이기", "초록 걸을 수 있음, 파랑 차도, 주황 너무 가파름, 빨강 막힘");
  ImGui::SameLine();
  toggle("show_lanes", "차로 보이기", nullptr);
  toggle("nav_lane_edit", "3D 뷰에서 차로 고치기",
         "연결을 누르면 끄고 켠다 (더한 연결은 지운다). 노드에서 노드로 끌면 새 연결 (Shift: 양쪽)");

  const Json info = run("nav.info", Json::object());
  if (!info.is_obj()) return;
  const NodeId node = NodeId(info.num("node", 0));
  auto center_here = [&] {
    Json a = Json::object();
    Json c = Json::array();
    c.push(ed_.cursor.x);
    c.push(ed_.cursor.z);
    a.set("center", std::move(c));
    run("nav.set", a);
  };
  if (!node) {
    ImGui::TextColored(kDim, "%s", tr("설정 노드가 없어 3D 커서 둘레를 쓴다"));
    if (ImGui::Button(tr("여기에 길 찾기 범위 만들기"))) center_here();
  } else {
    if (ImGui::Button(tr("범위를 3D 커서로"))) center_here();
  }
  ImGui::SameLine();
  if (ImGui::Button(tr("모두 다시 만들기"))) {
    Json a = Json::object();
    a.set("all", true);
    run("nav.build", a);
  }

  const Json& st = info["stats"];
  ImGui::TextColored(kDim, "%s %d · %s %d · %.1f ms", tr("타일"), int(st.num("tiles", 0)), tr("마지막에 다시 잰 타일"),
                     int(st.num("rebuilt", 0)), st.num("ms", 0));
  ImGui::TextColored(ImVec4(0.45f, 0.85f, 0.55f, 1), "%s %.0f m²", tr("걸을 수 있음"), st.num("walk_m2", 0));
  ImGui::SameLine();
  ImGui::TextColored(ImVec4(0.5f, 0.65f, 1.0f, 1), "%s %.0f m²", tr("차도"), st.num("road_m2", 0));
  ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.35f, 1), "%s %.0f m²", tr("가파름"), st.num("steep_m2", 0));
  ImGui::SameLine();
  ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1), "%s %.0f m²", tr("막힘"), st.num("blocked_m2", 0));

  // 설정 (노드가 있으면)
  if (node) {
    const editor::Node* n = ed_.scene().get(node);
    auto types = ed_.component_types().find("navigation");
    if (n && types != ed_.component_types().end() && ImGui::TreeNode(tr("설정"))) {
      const Json& cur = n->components["navigation"];
      if (ImGui::BeginTable("##nav_fields", 2, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed, 140.0f);
        ImGui::TableSetupColumn("value");
        for (auto& [k, ps] : members(types->second.schema["properties"])) {
          if (ps.flag("x-hidden", false)) continue;
          ImGui::TableNextRow();
          ImGui::TableNextColumn();
          ImGui::TextUnformatted(tr(ps.str("title", k).c_str()));
          ImGui::TableNextColumn();
          ImGui::PushID(k.c_str());
          Json v = cur.has(k) ? cur[k] : ps["default"];
          const FieldEvents ev = schema_field(("##" + k).c_str(), ps, v);
          if (ev.activated && !nav_editing_) {
            Json a = Json::object();
            a.set("label", std::string("길 찾기 ") + k + " 바꿈");
            nav_editing_ = !run("edit.group.begin", a).is_null();
          }
          if (ev.changed) {
            Json a = Json::object();
            Json ids = Json::array();
            ids.push(double(node));
            a.set("ids", std::move(ids));
            a.set("component", "navigation");
            a.set("key", k);
            a.set("value", v);
            run("scene.set", a);
          }
          if (ev.deactivated && nav_editing_ && !ImGui::IsAnyItemActive()) {
            run("edit.group.end");
            nav_editing_ = false;
          }
          ImGui::PopID();
        }
        ImGui::EndTable();
      }
      ImGui::TreePop();
    }
  }
  ImGui::Separator();

  // 차로
  const Json& lanes = info["lanes"];
  ImGui::Text("%s %d", tr("차로 연결"), int(lanes.num("edges", 0)));
  ImGui::TextColored(kDim, "%s %d · %s %d · %s %d", tr("저절로"), int(lanes.num("automatic", 0)), tr("끔"), int(lanes.num("off", 0)),
                     tr("더함"), int(lanes.num("added", 0)));
  if (lanes.num("off", 0) + lanes.num("added", 0) > 0) {
    ImGui::SameLine();
    if (ImGui::SmallButton(tr("손질 되돌리기"))) run("nav.lanes.reset");
  }
  if (lanes.num("edges", 0) == 0) ImGui::TextColored(kDim, "%s", tr("범위 안에 도로가 없음 (도시 패널에서 도로를 놓는다)"));
  // 3D 커서 자리의 칸과 가까운 차로 (nav.area, nav.lanes)
  if (ImGui::SmallButton(tr("3D 커서 자리 보기"))) {
    Json a = Json::object();
    a.set("x", ed_.cursor.x);
    a.set("z", ed_.cursor.z);
    nav_area_ = ed_.run("nav.area", a, "editor");
    Json near = Json::object();
    near.set("x", ed_.cursor.x);
    near.set("z", ed_.cursor.z);
    near.set("radius", 30.0);
    Json la = Json::object();
    la.set("near", std::move(near));
    la.set("limit", 8.0);
    nav_lanes_ = ed_.run("nav.lanes", la, "editor");
  }
  if (nav_area_.is_obj()) {
    ImGui::SameLine();
    ImGui::TextColored(kDim, "%s %s · %s %.2f m", tr("칸"), nav_area_.str("area").c_str(), tr("높이"), nav_area_.num("y", 0));
  }
  if (nav_lanes_.is_obj())
    for (const Json& l : uc::items(nav_lanes_["edges"]))
      ImGui::TextColored(kDim, "  %s%s", l.str("key").c_str(), l.flag("on", true) ? "" : tr(" (끔)"));
  ImGui::Separator();

  // 군중·교통 돌려 보기
  const Json& sim = info["sim"];
  ImGui::SetNextItemWidth(120);
  ImGui::SliderInt(tr("사람"), &nav_people_, 0, 1000);
  ImGui::SameLine();
  ImGui::SetNextItemWidth(120);
  ImGui::SliderInt(tr("차"), &nav_cars_, 0, 400);
  if (!sim.flag("running", false)) {
    if (ImGui::Button(tr("돌려 보기"))) {
      Json a = Json::object();
      a.set("people", nav_people_);
      a.set("cars", nav_cars_);
      a.set("seed", ++nav_seed_);
      run("nav.sim.start", a);
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
      ImGui::SetTooltip("%s", tr("사람은 보도(없으면 걸을 수 있는 곳)를, 차는 켜진 차로를 다닌다. 씬은 바뀌지 않는다"));
  } else {
    if (ImGui::Button(tr("멈추기"))) run("nav.sim.stop");
    ImGui::SameLine();
    if (ImGui::Button(tr("1초 앞으로"))) {
      Json a = Json::object();
      a.set("seconds", 1.0);
      run("nav.sim.step", a);
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", tr("군중을 1초만큼 넘긴다 (nav.sim.step)"));
    ImGui::SameLine();
    ImGui::TextColored(kDim, "%.1f s · %s %d · %s %d (%s %d) · %.1f m/s", sim.num("time", 0), tr("사람"), int(sim.num("people", 0)),
                       tr("차"), int(sim.num("cars", 0)), tr("멈춘 차"), int(sim.num("stopped_cars", 0)), sim.num("mean_car_speed", 0));
  }
}

}  // namespace prism::ui
