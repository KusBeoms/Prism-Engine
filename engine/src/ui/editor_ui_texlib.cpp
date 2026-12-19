// 재질 라이브러리 패널 (prism.texlib): Hugging Face에 모아 둔 CC0 PBR 재질을 미리보기 격자로 보고, 누르면 원본을 받아 재질로 만든다.
// 모든 동작은 texlib.* 명령을 부른다 (MCP 도구와 같은 길). 미리보기 그림은 앱이 GPU 텍스처로 올린다(image_thumb).
// 목록은 0.5초마다, 또는 찾기·분류·쪽이 바뀌면 다시 묻는다. 보이는 쪽의 미리보기만 받는다.
#include <algorithm>
#include <string>
#include <vector>

#include "prism/ui/editor_ui.hpp"
#include "prism/ui/imgui_renderer.hpp"
#include "ui_common.hpp"

namespace prism::ui {

using namespace uc;

namespace {
constexpr int kPage = 48;
constexpr float kTile = 96.0f;
}  // namespace

void EditorUi::draw_texlib() {
  const double now = ImGui::GetTime();
  bool ask = texlib_dirty_ || now - texlib_asked_ > 0.5;
  // 위: 찾기, 분류, 쪽
  ImGui::SetNextItemWidth(180);
  if (input_string("##texlib_query", &texlib_query_, 0, tr("찾기"))) {
    texlib_page_ = 0;
    ask = true;
  }
  ImGui::SameLine();
  ImGui::SetNextItemWidth(170);
  const std::string cat_label = texlib_category_.empty() ? std::string(tr("모든 분류")) : texlib_category_;
  if (ImGui::BeginCombo("##texlib_cat", cat_label.c_str())) {
    if (ImGui::Selectable(tr("모든 분류"), texlib_category_.empty())) {
      texlib_category_.clear();
      texlib_page_ = 0;
      ask = true;
    }
    if (texlib_.is_obj() && texlib_["categories"].is_arr())
      for (const Json& c : texlib_["categories"].arr()) {
        const std::string name = c.str("name");
        const std::string label = name + " (" + std::to_string(int(c.num("count", 0))) + ")";
        if (ImGui::Selectable(label.c_str(), texlib_category_ == name)) {
          texlib_category_ = name;
          texlib_page_ = 0;
          ask = true;
        }
      }
    ImGui::EndCombo();
  }
  const int total = texlib_.is_obj() ? int(texlib_.num("total", 0)) : 0;
  const int pages = std::max(1, (total + kPage - 1) / kPage);
  ImGui::SameLine();
  ImGui::BeginDisabled(texlib_page_ <= 0);
  if (ImGui::SmallButton("<")) {
    --texlib_page_;
    ask = true;
  }
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::Text("%d / %d", texlib_page_ + 1, pages);
  ImGui::SameLine();
  ImGui::BeginDisabled(texlib_page_ + 1 >= pages);
  if (ImGui::SmallButton(">")) {
    ++texlib_page_;
    ask = true;
  }
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::TextColored(kDim, "%d %s", total, tr("개 · CC0 (Poly Haven)"));

  if (ask) {
    Json a = Json::object();
    if (!texlib_query_.empty()) a.set("query", texlib_query_);
    if (!texlib_category_.empty()) a.set("category", texlib_category_);
    a.set("offset", texlib_page_ * kPage);
    a.set("limit", kPage);
    texlib_ = ed_.run("texlib.catalog", a);
    texlib_asked_ = now;
    texlib_dirty_ = false;
    // 이 쪽에서 미리보기가 없는 것만 받는다
    Json want = Json::array();
    if (texlib_["items"].is_arr())
      for (const Json& it : texlib_["items"].arr())
        if (it.str("preview").empty()) want.push(it.str("id"));
    if (want.size()) {
      Json p = Json::object();
      p.set("ids", std::move(want));
      ed_.run("texlib.preview", p);
    }
  }
  if (!texlib_.is_obj()) {
    ImGui::TextColored(kDim, "%s", tr("재질 라이브러리를 쓸 수 없음"));
    return;
  }
  const std::string state = texlib_.str("state");
  if (state == "loading") {
    ImGui::TextColored(kDim, "%s", tr("목록을 받는 중..."));
    return;
  }
  if (state == "error") {
    ImGui::TextColored(kAmber, "%s", texlib_.str("error").c_str());
    if (ImGui::SmallButton(tr("다시 시도"))) {
      Json a = Json::object();
      a.set("base_url", ed_.run("texlib.status").str("base_url"));
      run("texlib.configure", a);
      texlib_dirty_ = true;
    }
    return;
  }

  // 격자
  const float avail = ImGui::GetContentRegionAvail().x;
  const int cols = std::max(1, int(avail / (kTile + 8)));
  ImGui::BeginChild("##texlib_grid");
  int col = 0;
  for (const Json& it : texlib_["items"].arr()) {
    const std::string id = it.str("id"), name = it.str("name"), material = it.str("material");
    const bool fetching = it.flag("fetching", false);
    if (col) ImGui::SameLine();
    ImGui::BeginGroup();
    ImGui::PushID(id.c_str());
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton("##tile", {kTile, kTile});
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const std::string preview = it.str("preview");
    const uint32_t tex = !preview.empty() && image_thumb ? image_thumb(preview) : 0;
    if (tex) dl->AddImage(to_imgui(gpu::TextureHandle{tex}), p0, {p0.x + kTile, p0.y + kTile});
    else dl->AddRectFilled(p0, {p0.x + kTile, p0.y + kTile}, ImGui::GetColorU32(ImGuiCol_FrameBg), 4.0f);
    if (fetching) dl->AddText({p0.x + 4, p0.y + kTile - 18}, ImGui::GetColorU32(kAi), tr("받는 중"));
    else if (!material.empty()) dl->AddText({p0.x + 4, p0.y + 2}, ImGui::GetColorU32(kAi), "M");
    if (hovered || texlib_sel_ == id) {
      const ImU32 edge = ImGui::GetColorU32(hovered ? ImGuiCol_ButtonHovered : ImGuiCol_ButtonActive);
      dl->AddRect(p0, {p0.x + kTile, p0.y + kTile}, edge, 4.0f);
      dl->AddRect({p0.x + 1, p0.y + 1}, {p0.x + kTile - 1, p0.y + kTile - 1}, edge, 4.0f);
    }
    // 이름 (잘라서)
    std::string label = name;
    while (label.size() > 1 && ImGui::CalcTextSize(label.c_str()).x > kTile) label.pop_back();
    ImGui::TextUnformatted(label.c_str());
    ImGui::PopID();
    ImGui::EndGroup();
    if (hovered) {
      ImGui::BeginTooltip();
      ImGui::TextUnformatted(name.c_str());
      ImGui::TextColored(kDim, "%s", it.str("category").c_str());
      std::string tags;
      for (const Json& t : it["tags"].arr()) tags += (tags.empty() ? "" : ", ") + (t.is_str() ? t.as_str() : std::string());
      if (!tags.empty()) ImGui::TextColored(kDim, "%s", tags.c_str());
      ImGui::TextColored(kDim, "%s", it.str("source").c_str());
      ImGui::TextUnformatted(material.empty() ? tr("누르면 원본(1K)을 받아 재질로 만든다") : tr("누르면 재질 패널에서 연다"));
      ImGui::EndTooltip();
    }
    if (pressed) {
      texlib_sel_ = id;
      if (!material.empty()) {
        select_material(material);
        show_panel("material", true);
        focus_panel("material");
      } else if (!fetching) {
        Json a = Json::object();
        a.set("id", id);
        const Json r = run("texlib.fetch", a);
        if (r.is_obj() && !r.str("material").empty()) {
          select_material(r.str("material"));
          show_panel("material", true);
          focus_panel("material");
        }
        texlib_dirty_ = true;
      }
    }
    if (++col >= cols) col = 0;
  }
  ImGui::EndChild();
}

}  // namespace prism::ui
