// 에셋 브라우저 패널: 왼쪽 폴더 나무, 위에 찾기·종류, 가운데 미리보기 그림 타일.
// 타일을 3D 뷰로 끌어 놓으면 그 자리 바닥에 놓고(asset.place), 폴더에 놓으면 옮긴다(asset.move).
// 오른쪽 클릭: 놓기, 이름 바꾸기, 폴더로 옮기기, 쓰는 곳 찾기. 모든 동작은 에디터 명령을 부른다.
// 재질(C2b 기능 199): 타일을 3D 뷰의 물체에 끌어 놓으면 그 노드에 입힌다(Alt를 누르고 놓으면 맞은 면 하나만).
// 데칼(204): Shift를 누르고 놓으면 그 자리 표면(메시·도시·땅)에 재질 그림을 데칼로 붙인다.
// 두 번 누르면 고른 노드에 입히고, 재질 패널에서 연다.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

#include "prism/editor/material.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/prefab.hpp"
#include "prism/ui/editor_ui.hpp"
#include "ui_common.hpp"

namespace prism::ui {

using namespace uc;

namespace {
constexpr float kTile = 92.0f;
constexpr const char* kPayload = "PRISM_ASSET";
}  // namespace

void EditorUi::refresh_assets() { assets_dirty_ = true; }

const Json& EditorUi::asset_items() {
  auto revision = [] {
    return (editor::mesh_store().revision() * 1000003u + editor::prefab_store().revision()) * 1000003u +
           editor::material_store().revision();
  };
  const uint64_t rev = revision();
  if (assets_dirty_ || rev != assets_rev_) {
    Json a = Json::object();
    a.set("kind", asset_kind_ == 1 ? "mesh" : asset_kind_ == 2 ? "prefab" : asset_kind_ == 3 ? "material" : "all");
    a.set("query", asset_query_);
    if (asset_folder_ != "*") a.set("folder", asset_folder_);
    Json r = ed_.run("asset.list", a);
    assets_ = r.is_obj() ? r : Json::object();
    assets_dirty_ = false;
    // 목록을 읽으며 폴더를 다시 훑어 번호가 바뀌었다: 읽은 뒤의 번호를 기억한다
    assets_rev_ = revision();
  }
  return assets_;
}

bool EditorUi::drop_asset(const std::string& id, const std::optional<DVec3>& point) {
  Json a = Json::object();
  a.set("id", id);
  if (point) {
    const double v[3] = {point->x, point->y, point->z};
    a.set("position", Json::numbers(std::begin(v), std::end(v)));
  }
  return !run("asset.place", a).is_null();
}

bool EditorUi::drop_decal(const std::string& id, float sx, float sy) {
  if (!ray_at) return false;
  const auto ray = ray_at(sx, sy);
  if (!ray) return false;
  Json a = Json::object();
  a.set("material", id);
  const double o[3] = {ray->first.x, ray->first.y, ray->first.z}, d[3] = {ray->second.x, ray->second.y, ray->second.z};
  a.set("origin", Json::numbers(std::begin(o), std::end(o)));
  a.set("direction", Json::numbers(std::begin(d), std::end(d)));
  return !run("decal.place", a).is_null();
}

bool EditorUi::drop_material(const std::string& id, float sx, float sy, bool face) {
  if (!ray_at) return false;
  const auto ray = ray_at(sx, sy);
  if (!ray) return false;
  Json a = Json::object();
  a.set("material", id);
  const double o[3] = {ray->first.x, ray->first.y, ray->first.z}, d[3] = {ray->second.x, ray->second.y, ray->second.z};
  a.set("origin", Json::numbers(std::begin(o), std::end(o)));
  a.set("direction", Json::numbers(std::begin(d), std::end(d)));
  a.set("face", face);
  const Json r = run("material.drop", a);
  if (r.is_null()) return false;
  material_sel_ = id;
  return true;
}

void EditorUi::finish_asset_drag() {
  if (asset_drag_.empty() || ImGui::IsMouseDown(ImGuiMouseButton_Left)) return;
  const ImGuiIO& io = ImGui::GetIO();
  const std::string id = std::exchange(asset_drag_, {});
  if (!view_.contains(io.MousePos.x, io.MousePos.y) || ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow)) return;
  if (editor::material_store().resolve(id)) {
    if (io.KeyShift) drop_decal(id, io.MousePos.x, io.MousePos.y);
    else drop_material(id, io.MousePos.x, io.MousePos.y, io.KeyAlt);
    return;
  }
  std::optional<DVec3> at;
  if (surface_at) at = surface_at(io.MousePos.x, io.MousePos.y);
  drop_asset(id, at);
}

const editor::Thumb* EditorUi::asset_thumb(const std::string& id, const std::string& kind, int* budget) {
  if (auto it = asset_thumbs_.find(id); it != asset_thumbs_.end()) return &it->second;
  if (*budget <= 0) return nullptr;  // 한 프레임에 몇 개만 만든다
  --*budget;
  editor::MeshData mesh;
  if (kind == "mesh") {
    if (const editor::MeshAsset* m = editor::mesh_store().resolve(id)) mesh = m->data;
  } else if (const editor::Prefab* p = editor::prefab_store().resolve(id)) {
    editor::tree_mesh(p->tree, &mesh);
  }
  return &(asset_thumbs_[id] = editor::make_thumb(mesh, 1500));
}

void EditorUi::draw_assets() {
  const Json& list = asset_items();
  // 위: 찾기·종류·새 폴더
  ImGui::SetNextItemWidth(180);
  if (input_string("##asset_query", &asset_query_, 0, tr("찾기"))) assets_dirty_ = true;
  ImGui::SameLine();
  const char* kinds[] = {tr("모두"), tr("메시"), tr("프리팹"), tr("재질")};
  ImGui::SetNextItemWidth(90);
  if (ImGui::Combo("##asset_kind", &asset_kind_, kinds, 4)) assets_dirty_ = true;
  ImGui::SameLine();
  if (ImGui::SmallButton(tr("새 폴더"))) ImGui::OpenPopup("##new_folder");
  ImGui::SameLine();
  if (ImGui::SmallButton(tr("새로 고침"))) assets_dirty_ = true;
  ImGui::SameLine();
  if (ImGui::SmallButton(tr("프리팹 만들기"))) invoke("prefab.create");
  ImGui::SameLine();
  if (ImGui::SmallButton(tr("새 재질"))) {
    // 메시 노드를 골랐으면 그 색·거칠기·금속도에서 시작한다
    Json a = Json::object();
    const auto& sel = ed_.selection();
    if (!sel.empty())
      if (const editor::Node* n = ed_.scene().get(sel[0]); n && n->components["mesh"].is_obj()) a.set("node", double(sel[0]));
    const Json r = run("material.create", a);
    if (r.is_obj() && !r.str("id").empty()) {
      material_sel_ = r.str("id");
      show_panel("material", true);
      focus_panel("material");
    }
    assets_dirty_ = true;
  }
  if (ImGui::BeginPopup("##new_folder")) {
    ImGui::SetNextItemWidth(200);
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const bool enter = input_string("##folder_name", &new_folder_, ImGuiInputTextFlags_EnterReturnsTrue, tr("폴더 이름"));
    if ((enter || ImGui::Button(tr("만들기"))) && !new_folder_.empty()) {
      Json a = Json::object();
      a.set("path", asset_folder_ == "*" || asset_folder_.empty() ? new_folder_ : asset_folder_ + "/" + new_folder_);
      run("asset.folder.create", a);
      new_folder_.clear();
      assets_dirty_ = true;
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }
  if (list.str("root").empty())
    ImGui::TextColored(kDim, "%s", tr("작업 폴더가 없어 메모리 안의 에셋만 보임"));

  // 왼쪽: 폴더 나무
  const float avail_h = ImGui::GetContentRegionAvail().y;
  ImGui::BeginChild("##asset_folders", {150, avail_h}, kChildBorder);
  auto folder_row = [&](const std::string& path, const std::string& label, int depth) {
    ImGui::PushID(path.c_str());
    ImGui::Indent(float(depth) * 10.0f + 0.001f);
    if (ImGui::Selectable(label.c_str(), asset_folder_ == path)) {
      asset_folder_ = path;
      assets_dirty_ = true;
    }
    // 타일을 폴더에 놓으면 옮긴다
    if (ImGui::BeginDragDropTarget()) {
      if (const ImGuiPayload* pl = ImGui::AcceptDragDropPayload(kPayload)) {
        Json a = Json::object();
        a.set("id", std::string(static_cast<const char*>(pl->Data), size_t(pl->DataSize)));
        a.set("folder", path == "*" ? std::string() : path);
        run("asset.move", a);
        asset_drag_.clear();
        assets_dirty_ = true;
      }
      ImGui::EndDragDropTarget();
    }
    ImGui::Unindent(float(depth) * 10.0f + 0.001f);
    ImGui::PopID();
  };
  folder_row("*", tr("모든 에셋"), 0);
  for (auto& f : items(list["folders"])) {
    const std::string path = f.as_str();
    if (path.empty()) {
      folder_row("", tr("(맨 위)"), 0);
      continue;
    }
    if (path.front() == '/' || (path.size() > 1 && path[1] == ':')) continue;  // 에셋 폴더 밖
    const int depth = int(std::count(path.begin(), path.end(), '/')) + 1;
    const size_t cut = path.rfind('/');
    folder_row(path, cut == std::string::npos ? path : path.substr(cut + 1), depth);
  }
  ImGui::EndChild();
  ImGui::SameLine();

  // 가운데: 타일
  ImGui::BeginChild("##asset_tiles", {0, avail_h});
  const float width = ImGui::GetContentRegionAvail().x;
  const int cols = std::max(1, int(width / (kTile + 8.0f)));
  int budget = 3;
  int col = 0;
  std::string menu_id;
  for (auto& it : items(list["items"])) {
    const std::string id = it.str("id"), kind = it.str("kind"), name = it.str("name");
    ImGui::PushID(id.c_str());
    if (col > 0) ImGui::SameLine();
    ImGui::BeginGroup();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##tile", {kTile, kTile});
    const bool hovered = ImGui::IsItemHovered();
    const bool material = kind == "material";
    if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
      if (material) {
        // 고른 노드에 입히고 재질 패널에서 연다
        material_sel_ = id;
        if (!ed_.selection().empty()) {
          Json a = Json::object();
          a.set("material", id);
          run("material.assign", a);
        }
        show_panel("material", true);
        focus_panel("material");
      } else {
        drop_asset(id, std::nullopt);
      }
    }
    if (hovered && material && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) material_sel_ = id;
    if (ImGui::BeginDragDropSource()) {
      ImGui::SetDragDropPayload(kPayload, id.data(), id.size());
      asset_drag_ = id;
      ImGui::TextUnformatted(name.c_str());
      ImGui::EndDragDropSource();
    }
    if (ImGui::BeginPopupContextItem("##asset_menu")) {
      menu_id = id;
      if (material) {
        if (ImGui::MenuItem(tr("고른 것에 입히기"), nullptr, false, !ed_.selection().empty())) {
          Json a = Json::object();
          a.set("material", id);
          run("material.assign", a);
        }
        if (ImGui::MenuItem(tr("재질 편집"))) {
          material_sel_ = id;
          show_panel("material", true);
          focus_panel("material");
        }
        if (ImGui::MenuItem(tr("복사본 만들기"))) {
          Json a = Json::object();
          a.set("from", id);
          const Json r = run("material.create", a);
          if (r.is_obj()) material_sel_ = r.str("id");
          assets_dirty_ = true;
        }
      } else if (ImGui::MenuItem(tr("가운데에 놓기"))) {
        drop_asset(id, std::nullopt);
      }
      if (ImGui::MenuItem(tr("이름 바꾸기"))) {
        asset_rename_id_ = id;
        asset_rename_ = name;
      }
      if (ImGui::BeginMenu(tr("폴더로 옮기기"))) {
        for (auto& f : items(list["folders"])) {
          const std::string path = f.as_str();
          if (!path.empty() && (path.front() == '/' || (path.size() > 1 && path[1] == ':'))) continue;
          if (ImGui::MenuItem(path.empty() ? tr("(맨 위)") : path.c_str(), nullptr, it.str("folder") == path)) {
            Json a = Json::object();
            a.set("id", id);
            a.set("folder", path);
            run("asset.move", a);
            assets_dirty_ = true;
          }
        }
        ImGui::EndMenu();
      }
      if (ImGui::MenuItem(tr("쓰는 곳 찾기"))) {
        Json a = Json::object();
        a.set("id", id);
        asset_usages_ = run("asset.usages", a);
        asset_usages_.set("name", name);
        asset_usages_open_ = true;
      }
      ImGui::EndPopup();
    }
    // 그림
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 bg = ImGui::GetColorU32(hovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg);
    dl->AddRectFilled(p0, {p0.x + kTile, p0.y + kTile}, bg, 4.0f);
    if (material) {
      // 재질: 바탕색 공 (빛 방향으로 밝게, 거칠수록 반짝임이 넓고 흐리게)
      const ImVec2 c{p0.x + kTile * 0.5f, p0.y + kTile * 0.5f};
      const float rad = kTile * 0.36f;
      float base[3] = {0.8f, 0.8f, 0.8f};
      const Json& bc = it["color"];
      if (bc.is_arr())
        for (size_t k = 0; k < 3 && k < bc.size(); ++k) base[k] = float(bc[k].as_num());
      auto to8 = [](float lin) {  // 선형 → sRGB 바이트
        const float v = std::clamp(lin, 0.0f, 1.0f);
        const float s8 = v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
        return int(s8 * 255.0f + 0.5f);
      };
      const int rings = 10;
      for (int k = 0; k < rings; ++k) {
        const float t = float(k) / float(rings);
        const float shade = 0.35f + 0.65f * (1.0f - t * t);
        const float off = rad * 0.35f * t;
        dl->AddCircleFilled({c.x - off * 0.5f, c.y - off * 0.5f}, rad * (1.0f - t * 0.85f),
                            IM_COL32(to8(base[0] * shade), to8(base[1] * shade), to8(base[2] * shade), 255), 32);
      }
      const float rough = float(it.num("roughness", 0.5));
      const float spot = rad * (0.12f + 0.4f * rough);
      dl->AddCircleFilled({c.x - rad * 0.35f, c.y - rad * 0.35f}, spot, IM_COL32(255, 255, 255, int(160 * (1.0f - rough) + 20)), 24);
      if (!it.str("base_map").empty()) dl->AddText({p0.x + kTile - 14, p0.y + 2}, ImGui::GetColorU32(kDim), "T");
      dl->AddText({p0.x + 4, p0.y + 2}, ImGui::GetColorU32(kAi), "M");
      if (material_sel_ == id) {  // 고른 재질: 두 겹 테두리 (ImGui 판마다 두께 인자 자리가 달라 겹쳐 그린다)
        const ImU32 edge = ImGui::GetColorU32(ImGuiCol_ButtonActive);
        dl->AddRect(p0, {p0.x + kTile, p0.y + kTile}, edge, 4.0f);
        dl->AddRect({p0.x + 1, p0.y + 1}, {p0.x + kTile - 1, p0.y + kTile - 1}, edge, 4.0f);
      }
    } else if (const editor::Thumb* t = asset_thumb(id, kind, &budget)) {
      const size_t n = t->rgba.size();
      const float pad = 6.0f, s = kTile - pad * 2;
      for (size_t i = 0; i < n; ++i) {
        const float* q = &t->xy[i * 6];
        dl->AddTriangleFilled({p0.x + pad + q[0] * s, p0.y + pad + q[1] * s}, {p0.x + pad + q[2] * s, p0.y + pad + q[3] * s},
                              {p0.x + pad + q[4] * s, p0.y + pad + q[5] * s}, t->rgba[i]);
      }
    }
    if (kind == "prefab") dl->AddText({p0.x + 4, p0.y + 2}, ImGui::GetColorU32(kAi), "P");
    // 이름 (잘라서)
    std::string label = name;
    while (label.size() > 1 && ImGui::CalcTextSize(label.c_str()).x > kTile) {
      label.pop_back();
      while (!label.empty() && (static_cast<unsigned char>(label.back()) & 0xC0) == 0x80) label.pop_back();
      if (!label.empty()) label.pop_back();
    }
    ImGui::TextUnformatted(label.c_str());
    ImGui::EndGroup();
    if (hovered) {
      if (material)
        ImGui::SetTooltip("%s\n%s · %s %.2f · %s %.2f\n%s\n%s", name.c_str(), tr("재질"), tr("거칠기"), it.num("roughness", 0.5),
                          tr("금속도"), it.num("metallic", 0.0), tr("3D 뷰의 물체에 끌어 놓으면 입힌다 (Alt: 면 하나만, Shift: 데칼로 붙이기)"),
                          it.str("path").c_str());
      else if (kind == "mesh")
        ImGui::SetTooltip("%s\n%s · %s %d\n%s", name.c_str(), tr("메시"), tr("삼각형"), int(it.num("triangles", 0)),
                          it.str("path").c_str());
      else
        ImGui::SetTooltip("%s\n%s · %s %d\n%s", name.c_str(), tr("프리팹"), tr("노드"), int(it.num("nodes", 0)),
                          it.str("path").c_str());
    }
    ImGui::PopID();
    col = (col + 1) % cols;
  }
  if (items(list["items"]).empty()) ImGui::TextColored(kDim, "%s", tr("에셋이 없음. 모델을 가져오거나 고른 것을 프리팹으로 만든다"));
  ImGui::EndChild();

  // 이름 바꾸기 창
  if (!asset_rename_id_.empty()) ImGui::OpenPopup("##asset_rename");
  if (ImGui::BeginPopup("##asset_rename")) {
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(220);
    const bool enter = input_string("##asset_new_name", &asset_rename_, ImGuiInputTextFlags_EnterReturnsTrue);
    if ((enter || ImGui::Button(tr("바꾸기"))) && !asset_rename_.empty()) {
      Json a = Json::object();
      a.set("id", asset_rename_id_);
      a.set("name", asset_rename_);
      run("asset.rename", a);
      asset_rename_id_.clear();
      assets_dirty_ = true;
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("취소"))) {
      asset_rename_id_.clear();
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  } else {
    asset_rename_id_.clear();
  }

  // 쓰는 곳
  if (asset_usages_open_) {
    ImGui::OpenPopup("##asset_usages");
    asset_usages_open_ = false;
  }
  if (ImGui::BeginPopup("##asset_usages")) {
    ImGui::Text("%s: %s", tr("쓰는 곳"), asset_usages_.str("name").c_str());
    ImGui::Separator();
    const std::string here = ed_.active_scene();
    for (auto& u : items(asset_usages_["nodes"])) {
      const std::string label = u.str("scene") + " / " + u.str("name");
      if (ImGui::Selectable(label.c_str())) {
        if (u.str("scene") != here) {
          Json a = Json::object();
          a.set("name", u.str("scene"));
          run("scene.open", a);
        }
        select_node(NodeId(u.num("id", 0)));
        scroll_to_ = NodeId(u.num("id", 0));
      }
    }
    for (auto& p : items(asset_usages_["prefabs"]))
      ImGui::TextColored(kAi, "%s: %s", tr("프리팹 안"), p.str("name").c_str());
    if (items(asset_usages_["nodes"]).empty() && items(asset_usages_["prefabs"]).empty())
      ImGui::TextColored(kDim, "%s", tr("쓰는 곳이 없음"));
    ImGui::EndPopup();
  }
}

}  // namespace prism::ui
