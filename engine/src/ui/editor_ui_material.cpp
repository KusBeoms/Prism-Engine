// 재질 패널 (C2b 기능 199–203): 재질 고르기·만들기, 구·상자·평면 미리보기, 값 고치기(바탕색·거칠기·금속도·법선·빛),
// 고른 노드의 재질 슬롯 목록(보기·바꾸기·빼기). 모든 동작은 material.* 명령을 부른다(되돌리기는 명령이 한다).
// 미리보기 그림은 앱이 그린다(material_preview). 값을 끄는 동안은 기록 하나로 묶는다.
#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "prism/editor/material.hpp"
#include "prism/ui/editor_ui.hpp"
#include "prism/ui/imgui_renderer.hpp"
#include "ui_common.hpp"

namespace prism::ui {

using namespace uc;

namespace {

// 아는 재질 (id, 이름) 이름 순
std::vector<std::pair<std::string, std::string>> known_materials() {
  editor::MaterialStore& store = editor::material_store();
  std::vector<std::pair<std::string, std::string>> out;
  auto add = [&](const std::string& id) {
    for (auto& [i, n] : out)
      if (i == id) return;
    if (const editor::Material* m = store.resolve(id)) out.emplace_back(id, m->name);
  };
  for (auto& [id, path] : std::map<std::string, std::string, std::less<>>(store.files())) add(id);
  for (const std::string& id : store.ids()) add(id);
  std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
  return out;
}

}  // namespace

void EditorUi::draw_material() {
  const auto mats = known_materials();
  if (!material_sel_.empty() && !editor::material_store().resolve(material_sel_)) material_sel_.clear();
  if (material_sel_.empty() && !mats.empty()) material_sel_ = mats.front().first;

  // 위: 재질 고르기와 만들기
  std::string current = tr("(재질 없음)");
  for (auto& [id, name] : mats)
    if (id == material_sel_) current = name;
  ImGui::SetNextItemWidth(std::max(120.0f, ImGui::GetContentRegionAvail().x - 150.0f));
  if (ImGui::BeginCombo("##material_pick", current.c_str())) {
    for (auto& [id, name] : mats) {
      ImGui::PushID(id.c_str());
      if (ImGui::Selectable(name.c_str(), id == material_sel_)) material_sel_ = id;
      ImGui::PopID();
    }
    ImGui::EndCombo();
  }
  ImGui::SameLine();
  if (ImGui::SmallButton(tr("새로"))) {
    Json a = Json::object();
    const auto& sel = ed_.selection();
    if (!sel.empty())
      if (const editor::Node* n = ed_.scene().get(sel[0]); n && n->components["mesh"].is_obj()) a.set("node", double(sel[0]));
    const Json r = run("material.create", a);
    if (r.is_obj() && !r.str("id").empty()) material_sel_ = r.str("id");
  }
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("새 재질 (메시 노드를 골랐으면 그 색에서 시작)"));
  ImGui::SameLine();
  ImGui::BeginDisabled(material_sel_.empty());
  if (ImGui::SmallButton(tr("복사"))) {
    Json a = Json::object();
    a.set("from", material_sel_);
    const Json r = run("material.create", a);
    if (r.is_obj() && !r.str("id").empty()) material_sel_ = r.str("id");
  }
  ImGui::EndDisabled();
  if (material_sel_.empty()) {
    ImGui::TextColored(kDim, "%s", tr("재질이 없음. '새로'를 누르거나 모델을 가져오면 생긴다"));
    return;
  }

  Json idarg = Json::object();
  idarg.set("id", material_sel_);
  const Json info = ed_.run("material.get", idarg);
  if (!info.is_obj()) return;

  // 미리보기 (기능 201)
  if (material_preview) {
    const char* shapes[] = {tr("구"), tr("상자"), tr("평면")};
    for (int k = 0; k < 3; ++k) {
      if (k) ImGui::SameLine();
      if (ImGui::RadioButton(shapes[k], material_shape_ == k)) material_shape_ = k;
    }
    const uint32_t tex = material_preview(material_sel_, material_shape_);
    const float side = std::min(ImGui::GetContentRegionAvail().x, 220.0f);
    if (tex) ImGui::Image(to_imgui(gpu::TextureHandle{tex}), {side, side});
    else ImGui::Dummy({side, side});
  }
  // 고른 노드에 입히기
  ImGui::BeginDisabled(ed_.selection().empty());
  if (ImGui::Button(tr("고른 것에 입히기"))) {
    Json a = Json::object();
    a.set("material", material_sel_);
    run("material.assign", a);
  }
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::TextColored(kDim, "%s %d", tr("쓰는 노드"), int(info.num("nodes", 0)));

  // 값 (기능 200)
  if (const auto meta = ed_.meta("material.set")) {
    const Json& props = meta->schema["properties"];
    if (ImGui::BeginTable("##material_fields", 2, ImGuiTableFlags_SizingStretchProp)) {
      ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed, 110.0f);
      ImGui::TableSetupColumn("value");
      for (auto& [k, ps] : members(props)) {
        if (k == "id") continue;
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(tr(ps.str("title", k).c_str()));
        ImGui::TableNextColumn();
        Json v = info[k];
        const FieldEvents ev = schema_field(k.c_str(), ps, v);
        // 끌기 한 번은 기록 하나
        if (ev.activated && !material_editing_) {
          Json a = Json::object();
          a.set("label", info.str("name") + "." + k + " 바꿈");
          material_editing_ = !run("edit.group.begin", a).is_null();
        }
        if (ev.changed) {
          Json a = Json::object();
          a.set("id", material_sel_);
          a.set(k, v);
          run("material.set", a);
        }
        if (ev.deactivated && material_editing_ && !ImGui::IsAnyItemActive()) {
          run("edit.group.end");
          material_editing_ = false;
        }
        // 그림 파일이 실제로 어디인지 (상대 경로면 재질 파일 폴더 기준)
        if ((k == "base_map" || k == "normal_map") && !info.str(k).empty()) {
          const std::string file = info.str(k + "_file");
          if (file != info.str(k)) ImGui::TextColored(kDim, "%s", file.c_str());
        }
      }
      ImGui::EndTable();
    }
  }
  if (!info.str("path").empty()) ImGui::TextColored(kDim, "%s", info.str("path").c_str());

  // 고른 노드의 슬롯 (기능 203)
  const auto& sel = ed_.selection();
  if (sel.empty()) return;
  const editor::Node* node = ed_.scene().get(sel[0]);
  if (!node || !node->components["mesh"].is_obj()) return;
  ImGui::Separator();
  ImGui::Text("%s: %s", tr("재질 슬롯"), node->name.c_str());
  Json sa = Json::object();
  sa.set("id", double(sel[0]));
  const Json slots = ed_.run("material.slots", sa);
  if (!slots.is_obj()) return;
  if (ImGui::BeginTable("##material_slots", 4, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
    ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 22.0f);
    ImGui::TableSetupColumn(tr("이름"));
    ImGui::TableSetupColumn(tr("재질"));
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 50.0f);
    for (auto& s : items(slots["slots"])) {
      const int slot = int(s.num("slot", 0));
      ImGui::PushID(slot);
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::Text("%d", slot);
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(s.str("name").c_str());
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s %d", tr("삼각형"), int(s.num("triangles", 0)));
      ImGui::TableNextColumn();
      const std::string mid = s.str("material");
      std::string label = mid.empty() ? std::string(tr("(메시 색)")) : s.str("material_name");
      if (s.flag("missing", false)) label = std::string(tr("(없는 재질)")) + " " + mid.substr(0, 8);
      ImGui::SetNextItemWidth(-FLT_MIN);
      auto assign = [&](const std::string& m) {
        Json a = Json::object();
        Json ids = Json::array();
        ids.push(double(sel[0]));
        a.set("ids", std::move(ids));
        a.set("material", m);
        a.set("slot", double(slot));
        run("material.assign", a);
      };
      if (ImGui::BeginCombo("##slot_mat", label.c_str())) {
        if (ImGui::Selectable(tr("(메시 색)"), mid.empty())) assign("");
        for (auto& [id, name] : mats) {
          ImGui::PushID(id.c_str());
          if (ImGui::Selectable(name.c_str(), id == mid)) assign(id);
          ImGui::PopID();
        }
        ImGui::EndCombo();
      }
      ImGui::TableNextColumn();
      if (ImGui::SmallButton(tr("이것"))) assign(material_sel_);
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("위에서 보는 재질을 이 슬롯에 입힌다"));
      ImGui::PopID();
    }
    ImGui::EndTable();
  }
}

}  // namespace prism::ui
