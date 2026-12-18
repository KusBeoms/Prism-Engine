// 아웃라이너 (C1-7): 모든 노드를 나무로. 찾기(이름·종류·태그·재질), 눈(숨김)·자물쇠(잠금)·화살표(클릭으로 고르기),
// 끌어 놓아 부모 바꾸기(월드 자리 그대로), 두 번 누르거나 F2로 이름 바꾸기, Ctrl·Shift로 여럿 고르기,
// 셀로 묶어 셀마다 저장 상태 보기, 레이어(보이기·잠금·색). 보이는 줄만 그려 노드 수십만 개도 버벅이지 않는다.
#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "prism/editor/state.hpp"
#include "prism/ui/editor_ui.hpp"
#include "ui_common.hpp"

namespace prism::ui {
using namespace uc;
using editor::Node;

namespace {

constexpr const char* kNodePayload = "PRISM_NODES";

ImU32 kind_color(const std::string& kind) {
  if (kind == "mesh") return IM_COL32(120, 180, 255, 255);
  if (kind == "light") return IM_COL32(255, 210, 90, 255);
  if (kind == "camera") return IM_COL32(150, 230, 150, 255);
  if (kind == "folder") return IM_COL32(200, 200, 205, 255);
  if (kind == "sound") return IM_COL32(90, 210, 200, 255);
  return IM_COL32(220, 150, 220, 255);
}

// 종류 표시: 메시는 네모, 빛은 해, 카메라는 세모, 빈 노드(폴더·피벗)는 열린 네모, 그 밖은 마름모
void draw_kind(ImDrawList* dl, ImVec2 c, float r, const std::string& kind, bool group) {
  const ImU32 col = kind_color(kind);
  if (kind == "mesh") {
    dl->AddRectFilled({c.x - r, c.y - r}, {c.x + r, c.y + r}, col, 1.5f);
  } else if (kind == "light") {
    dl->AddCircleFilled(c, r * 0.6f, col);
    for (int i = 0; i < 8; ++i) {
      const float a = float(i) * 0.785398f;
      dl->AddLine({c.x + std::cos(a) * r * 0.8f, c.y + std::sin(a) * r * 0.8f}, {c.x + std::cos(a) * r * 1.2f, c.y + std::sin(a) * r * 1.2f}, col);
    }
  } else if (kind == "camera") {
    dl->AddTriangleFilled({c.x - r, c.y - r}, {c.x - r, c.y + r}, {c.x + r, c.y}, col);
  } else if (kind == "sound") {
    // 스피커: 작은 네모와 나팔, 소리 결 두 줄
    dl->AddRectFilled({c.x - r, c.y - r * 0.35f}, {c.x - r * 0.45f, c.y + r * 0.35f}, col);
    dl->AddTriangleFilled({c.x - r * 0.5f, c.y}, {c.x + r * 0.1f, c.y - r * 0.8f}, {c.x + r * 0.1f, c.y + r * 0.8f}, col);
    dl->AddBezierQuadratic({c.x + r * 0.45f, c.y - r * 0.45f}, {c.x + r * 0.75f, c.y}, {c.x + r * 0.45f, c.y + r * 0.45f}, col, 1.2f);
    dl->AddBezierQuadratic({c.x + r * 0.7f, c.y - r * 0.8f}, {c.x + r * 1.15f, c.y}, {c.x + r * 0.7f, c.y + r * 0.8f}, col, 1.2f);
  } else if (kind == "folder") {
    outline(dl, {c.x - r, c.y - r * 0.7f}, {c.x + r, c.y + r * 0.8f}, col, 1.2f);
    if (group) dl->AddLine({c.x - r, c.y - r * 0.2f}, {c.x + r, c.y - r * 0.2f}, col);
  } else {
    dl->AddQuadFilled({c.x, c.y - r}, {c.x + r, c.y}, {c.x, c.y + r}, {c.x - r, c.y}, col);
  }
}

// 눈: 켜짐이면 눈동자, 꺼짐이면 흐리게 빗금
void draw_eye(ImDrawList* dl, ImVec2 c, float r, bool on, ImU32 col) {
  dl->AddBezierQuadratic({c.x - r, c.y}, {c.x, c.y - r * 1.1f}, {c.x + r, c.y}, col, 1.2f);
  dl->AddBezierQuadratic({c.x - r, c.y}, {c.x, c.y + r * 1.1f}, {c.x + r, c.y}, col, 1.2f);
  if (on) dl->AddCircleFilled(c, r * 0.35f, col);
  else dl->AddLine({c.x - r, c.y + r * 0.8f}, {c.x + r, c.y - r * 0.8f}, col, 1.4f);
}
// 자물쇠: 잠기면 고리가 닫힘
void draw_lock(ImDrawList* dl, ImVec2 c, float r, bool locked, ImU32 col) {
  dl->AddRectFilled({c.x - r * 0.75f, c.y - r * 0.1f}, {c.x + r * 0.75f, c.y + r * 0.9f}, col, 1.0f);
  const float sx = locked ? 0.0f : r * 0.5f;
  dl->AddBezierCubic({c.x - r * 0.45f + sx, c.y - r * 0.1f}, {c.x - r * 0.45f + sx, c.y - r * 1.1f},
                     {c.x + r * 0.45f + sx, c.y - r * 1.1f}, {c.x + r * 0.45f + sx, c.y - r * 0.1f - (locked ? 0 : r * 0.3f)}, col, 1.3f);
}
// 화살표(클릭으로 고르기): 꺼지면 빗금
void draw_pick(ImDrawList* dl, ImVec2 c, float r, bool pickable, ImU32 col) {
  dl->AddTriangleFilled({c.x - r * 0.6f, c.y - r}, {c.x - r * 0.6f, c.y + r * 0.6f}, {c.x + r * 0.7f, c.y + r * 0.1f}, col);
  if (!pickable) dl->AddLine({c.x - r, c.y + r}, {c.x + r, c.y - r}, col, 1.4f);
}

bool contains(const std::vector<NodeId>& v, NodeId id) { return std::find(v.begin(), v.end(), id) != v.end(); }

Json id_array(const std::vector<NodeId>& ids) {
  Json a = Json::array();
  for (NodeId i : ids) a.push(double(i));
  return a;
}

}  // namespace

// ---------------------------------------------------------------- 줄 만들기

void EditorUi::set_outliner_query(std::string query) {
  outliner_query_ = std::move(query);
  outliner_dirty_ = true;
}
void EditorUi::set_outliner_open(NodeId id, bool open) {
  if (open) outliner_closed_.erase(id);
  else outliner_closed_.insert(id);
  outliner_dirty_ = true;
}
void EditorUi::set_outliner_by_cell(bool by_cell) {
  outliner_by_cell_ = by_cell;
  outliner_dirty_ = true;
}

const std::vector<NodeId>& EditorUi::outliner_rows() {
  rebuild_outliner_rows();
  return outliner_rows_;
}

void EditorUi::rebuild_outliner_rows() {
  const editor::Scene& sc = ed_.scene();
  if (!outliner_dirty_ && outliner_scene_ == &sc && outliner_revision_ == sc.revision() && outliner_active_ == ed_.active_scene())
    return;
  outliner_dirty_ = false;
  outliner_scene_ = &sc;
  outliner_revision_ = sc.revision();
  outliner_active_ = ed_.active_scene();
  outliner_rows_.clear();
  outliner_depth_.clear();
  outliner_headers_.clear();
  // 찾기: 맞는 노드와 그 조상만, 모두 펼쳐서
  const editor::NodeQuery q = editor::parse_query(outliner_query_);
  std::set<NodeId> allowed;
  const bool filter = !q.empty();
  if (filter)
    for (NodeId id : editor::find_nodes(sc, q))
      for (NodeId up = id; up && allowed.insert(up).second;) {  // 조상도 (이미 넣은 데서 멈춘다)
        const Node* n = sc.get(up);
        up = n ? n->parent : 0;
      }
  // 깊이 우선, 닫힌 노드의 아래는 건너뛴다 (재귀 대신 스택: 아주 깊은 나무도 된다)
  auto walk = [&](NodeId root, int base) {
    std::vector<std::pair<NodeId, int>> stack = {{root, base}};
    while (!stack.empty()) {
      auto [id, depth] = stack.back();
      stack.pop_back();
      if (filter && !allowed.count(id)) continue;
      const Node* n = sc.get(id);
      if (!n) continue;
      outliner_rows_.push_back(id);
      outliner_depth_.push_back(depth);
      outliner_headers_.emplace_back();
      if (!filter && outliner_closed_.count(id)) continue;
      for (auto it = n->children.rbegin(); it != n->children.rend(); ++it) stack.push_back({*it, depth + 1});
    }
  };
  if (!outliner_by_cell_) {
    for (NodeId r : sc.roots()) walk(r, 0);
    return;
  }
  // 셀로 묶기: 맨 위 노드를 그 셀 아래에. 셀마다 저장 상태(저장됨, 바뀜, 새것)
  std::map<editor::CellKey, std::vector<NodeId>> cells;
  for (NodeId r : sc.roots()) cells[editor::node_cell(sc, r, ed_.world_origin)].push_back(r);
  std::map<std::string, std::string> status;
  Json a = Json::object();
  a.set("cells", true);
  Json st = ed_.run("file.status", a, "editor");
  for (auto& c : items(st["cells"])) status[c.str("cell")] = c.str("status");
  for (auto& [key, roots] : cells) {
    const std::string s = status.count(key.str()) ? status[key.str()] : "new";
    const char* label = s == "saved" ? "저장됨" : s == "changed" ? "바뀜 *" : "새것 *";
    outliner_rows_.push_back(0);
    outliner_depth_.push_back(0);
    outliner_headers_.push_back("셀 (" + std::to_string(key.cx) + ", " + std::to_string(key.cz) + ") · " +
                                std::to_string(roots.size()) + " · " + label);
    const std::string cell_id = "cell:" + key.str();
    if (outliner_closed_.count(NodeId(editor::content_hash(cell_id)))) continue;
    for (NodeId r : roots) walk(r, 1);
  }
}

// ---------------------------------------------------------------- 이름 바꾸기, 끌어 놓기

void EditorUi::start_rename(NodeId id) {
  if (!ed_.scene().get(id)) return;
  rename_id_ = id;
  rename_buf_ = ed_.scene().get(id)->name;
  rename_focus_ = true;
  scroll_to_ = id;
  if (!panel_shown("outliner")) show_panel("outliner", true);
}

bool EditorUi::finish_rename(const std::string& name) {
  const NodeId id = rename_id_;
  rename_id_ = 0;
  if (!id || name.empty() || !ed_.scene().get(id) || ed_.scene().get(id)->name == name) return false;
  Json a = Json::object();
  a.set("id", double(id));
  a.set("name", name);
  return !run("scene.rename", a).is_null();
}

bool EditorUi::drop_nodes(const std::vector<NodeId>& ids, NodeId parent) {
  std::vector<NodeId> move;
  for (NodeId i : ids)
    if (i != parent && !(parent && ed_.scene().is_ancestor(i, parent))) move.push_back(i);
  if (move.empty()) return false;
  Json a = Json::object();
  a.set("ids", id_array(move));
  a.set("parent", double(parent));
  a.set("keep_world", true);
  if (parent) set_outliner_open(parent, true);
  return !run("scene.reparent", a).is_null();
}

// ---------------------------------------------------------------- 그리기

void EditorUi::draw_outliner() {
  ImGuiIO& io = ImGui::GetIO();
  // 씬 고르기 (저장 안 된 씬은 *)
  const std::string& active = ed_.active_scene();
  const std::string active_label = active + (ed_.scene_dirty(active) ? " *" : "");
  ImGui::SetNextItemWidth(-FLT_MIN);
  if (ImGui::BeginCombo("##scene", active_label.c_str())) {
    for (auto& s : ed_.scene_order()) {
      const std::string label = s + (ed_.scene_dirty(s) ? " *" : "");
      if (ImGui::Selectable(label.c_str(), s == active)) {
        Json a = Json::object();
        a.set("name", s);
        run("scene.open", a);
      }
    }
    ImGui::EndCombo();
  }
  // 찾기
  ImGui::SetNextItemWidth(-ImGui::CalcTextSize(tr("셀로 묶기")).x - ImGui::GetFrameHeight() - 12.0f);
  std::string q = outliner_query_;
  if (input_string("##find", &q, 0, tr("찾기: 이름, t:종류, tag:태그, mat:재질"))) set_outliner_query(q);
  ImGui::SameLine();
  bool by_cell = outliner_by_cell_;
  if (ImGui::Checkbox(tr("셀로 묶기"), &by_cell)) set_outliner_by_cell(by_cell);

  rebuild_outliner_rows();
  const editor::Scene& sc = ed_.scene();
  const auto& sel = ed_.selection();

  // 레이어 칸 높이: 접혀 있으면 머리 한 줄
  const float line = ImGui::GetFrameHeightWithSpacing();
  const bool layers_open = ImGui::GetStateStorage()->GetBool(ImGui::GetID("##layers_open"), false);
  const float layers_h = layers_open ? line * float(std::min<size_t>(6, sc.layers().size() + 1) + 2) + 8.0f : line + 4.0f;

  ImGui::BeginChild("##rows", {0, -layers_h}, 0, ImGuiWindowFlags_NoNavInputs);
  const bool list_focused = ImGui::IsWindowFocused();
  if (outliner_rows_.empty()) {
    ImGui::TextColored(kDim, "%s", sc.size() ? tr("맞는 노드가 없음") : tr("노드가 없음. 만들기 메뉴나 Ctrl+K"));
  }
  // 키보드: 위·아래로 고르기, 왼쪽·오른쪽으로 접고 펴기 (목록에 초점이 있을 때)
  if (list_focused && !io.WantTextInput && !outliner_rows_.empty() && !rename_id_) {
    const NodeId cur = sel.empty() ? 0 : sel.back();
    auto it = std::find(outliner_rows_.begin(), outliner_rows_.end(), cur);
    long i = it == outliner_rows_.end() ? -1 : long(it - outliner_rows_.begin());
    auto pick = [&](long j) {
      while (j >= 0 && j < long(outliner_rows_.size()) && outliner_rows_[size_t(j)] == 0) j += (j > i ? 1 : -1);
      if (j < 0 || j >= long(outliner_rows_.size())) return;
      select_node(outliner_rows_[size_t(j)]);
      outliner_anchor_ = outliner_rows_[size_t(j)];
      scroll_to_ = outliner_rows_[size_t(j)];
    };
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) pick(i + 1);
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) pick(i < 0 ? long(outliner_rows_.size()) - 1 : i - 1);
    if (cur && ImGui::IsKeyPressed(ImGuiKey_RightArrow)) set_outliner_open(cur, true);
    if (cur && ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) {
      const Node* n = sc.get(cur);
      if (n && !n->children.empty() && !outliner_closed_.count(cur)) set_outliner_open(cur, false);
      else if (n && n->parent) {
        select_node(n->parent);
        scroll_to_ = n->parent;
      }
    }
  }
  rebuild_outliner_rows();
  // 보이는 줄만 그린다
  long scroll_index = -1;
  if (scroll_to_) {
    auto it = std::find(outliner_rows_.begin(), outliner_rows_.end(), scroll_to_);
    if (it != outliner_rows_.end()) scroll_index = long(it - outliner_rows_.begin());
  }
  ImGuiListClipper clipper;
  clipper.Begin(int(outliner_rows_.size()));
  if (scroll_index >= 0) clipper.IncludeItemByIndex(int(scroll_index));
  while (clipper.Step())
    for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
      if (size_t(i) >= outliner_rows_.size()) break;
      if (i == scroll_index) {
        ImGui::SetScrollHereY(0.5f);
        scroll_to_ = 0;
      }
      if (outliner_rows_[size_t(i)] == 0) {
        // 셀 머리
        const std::string& h = outliner_headers_[size_t(i)];
        const size_t a = h.find('('), b = h.find(')');
        const std::string cell_id = "cell:" + h.substr(a + 1, b - a - 1);
        const NodeId key = NodeId(editor::content_hash(cell_id));
        ImGui::PushID(i);
        const bool closed = outliner_closed_.count(key) > 0;
        if (ImGui::Selectable((std::string(closed ? "+ " : "- ") + h).c_str(), false)) set_outliner_open(key, closed);
        ImGui::PopID();
        continue;
      }
      draw_outliner_row(outliner_rows_[size_t(i)], outliner_depth_[size_t(i)]);
    }
  clipper.End();
  // 빈 곳: 누르면 고르기 지우기, 노드를 놓으면 맨 위로, 오른쪽 클릭은 씬 메뉴
  const ImVec2 rest = ImGui::GetContentRegionAvail();
  ImGui::InvisibleButton("##below", {std::max(1.0f, rest.x), std::max(ImGui::GetFrameHeight(), rest.y)});
  if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) run("selection.clear");
  if (ImGui::BeginDragDropTarget()) {
    if (const ImGuiPayload* pl = ImGui::AcceptDragDropPayload(kNodePayload)) {
      const auto* p = static_cast<const NodeId*>(pl->Data);
      drop_nodes(std::vector<NodeId>(p, p + size_t(pl->DataSize) / sizeof(NodeId)), 0);
    }
    ImGui::EndDragDropTarget();
  }
  if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
    run("selection.clear");
    context_open_ = true;
    context_cmds_ = ed_.run("context.commands", Json::object());
    ImGui::OpenPopup("##context");
  }
  draw_context_menu();
  ImGui::EndChild();
  draw_layers();
}

void EditorUi::draw_outliner_row(NodeId id, int depth) {
  const editor::Scene& sc = ed_.scene();
  const Node* n = sc.get(id);
  if (!n) return;
  ImGuiIO& io = ImGui::GetIO();
  const auto& sel = ed_.selection();
  const bool selected = contains(sel, id);
  const editor::NodeFlags own = editor::own_flags(*n);
  const editor::NodeFlags eff = editor::effective_flags(sc, id);
  const float h = ImGui::GetFrameHeight();
  const float indent = ImGui::GetStyle().IndentSpacing * 0.8f;
  const float icon_w = h * 0.9f;
  ImGui::PushID(static_cast<int>(id & 0x7fffffff));
  ImGui::PushID(static_cast<int>(id >> 31));
  const ImVec2 row0 = ImGui::GetCursorScreenPos();
  const float row_w = ImGui::GetContentRegionAvail().x;
  // 줄 전체: 고르기, 끌기, 놓기
  ImGui::Selectable("##row", selected, ImGuiSelectableFlags_AllowOverlap | ImGuiSelectableFlags_AllowDoubleClick, {row_w, h});
  const bool row_hovered = ImGui::IsItemHovered();
  if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
    if (io.KeyShift && outliner_anchor_ && contains(outliner_rows_, outliner_anchor_)) {
      // Shift: 시작한 줄부터 이 줄까지
      auto a = std::find(outliner_rows_.begin(), outliner_rows_.end(), outliner_anchor_);
      auto b = std::find(outliner_rows_.begin(), outliner_rows_.end(), id);
      if (a > b) std::swap(a, b);
      std::vector<NodeId> range;
      for (auto it = a; it <= b; ++it)
        if (*it) range.push_back(*it);
      if (io.KeyCtrl)
        for (NodeId s : sel)
          if (!contains(range, s)) range.insert(range.begin(), s);
      Json args = Json::object();
      args.set("ids", id_array(range));
      run("selection.set", args);
    } else if (io.KeyCtrl) {
      // Ctrl: 하나 넣고 빼기
      std::vector<NodeId> next;
      for (NodeId s : sel)
        if (s != id) next.push_back(s);
      if (!selected) next.push_back(id);
      Json args = Json::object();
      args.set("ids", id_array(next));
      run("selection.set", args);
      outliner_anchor_ = id;
    } else {
      select_node(id);
      outliner_anchor_ = id;
    }
  }
  if (row_hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && rename_id_ != id) start_rename(id);
  if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
    if (!selected) select_node(id);
    context_open_ = true;
    context_cmds_ = ed_.run("context.commands", Json::object());
    ImGui::OpenPopup("##context");
  }
  if (ImGui::BeginDragDropSource()) {
    // 고른 줄을 끌면 고른 것 모두, 아니면 이 줄만
    std::vector<NodeId> ids = selected ? sc.top_level(sel) : std::vector<NodeId>{id};
    ImGui::SetDragDropPayload(kNodePayload, ids.data(), ids.size() * sizeof(NodeId));
    if (ids.size() == 1) ImGui::TextUnformatted(sc.get(ids[0]) ? sc.get(ids[0])->name.c_str() : "");
    else ImGui::Text("%zu", ids.size());
    ImGui::EndDragDropSource();
  }
  if (ImGui::BeginDragDropTarget()) {
    if (const ImGuiPayload* pl = ImGui::AcceptDragDropPayload(kNodePayload)) {
      const auto* p = static_cast<const NodeId*>(pl->Data);
      drop_nodes(std::vector<NodeId>(p, p + size_t(pl->DataSize) / sizeof(NodeId)), id);
    }
    ImGui::EndDragDropTarget();
  }
  if (row_hovered && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal) && !ImGui::GetDragDropPayload()) {
    std::string comps;
    for (auto& [k, v] : members(n->components)) comps += (comps.empty() ? "" : ", ") + k;
    std::string extra;
    if (!eff.layer.empty()) extra += "\n레이어 " + eff.layer;
    ImGui::SetTooltip("id %llu · %s\n%s%s", static_cast<unsigned long long>(id), editor::node_kind(*n).c_str(),
                      comps.empty() ? "컴포넌트 없음" : comps.c_str(), extra.c_str());
  }

  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImU32 text_col = ImGui::GetColorU32(eff.hidden ? ImGuiCol_TextDisabled : ImGuiCol_Text);
  float x = row0.x + float(depth) * indent;
  const float cy = row0.y + h * 0.5f;
  // 펴고 접기
  if (!n->children.empty()) {
    ImGui::SetCursorScreenPos({x, row0.y});
    if (ImGui::InvisibleButton("##open", {h * 0.8f, h})) set_outliner_open(id, outliner_closed_.count(id) > 0);
    const bool open = !outliner_closed_.count(id) || !outliner_query_.empty();
    const float r = h * 0.18f;
    const ImVec2 c{x + h * 0.4f, cy};
    if (open) dl->AddTriangleFilled({c.x - r, c.y - r * 0.6f}, {c.x + r, c.y - r * 0.6f}, {c.x, c.y + r * 0.8f}, text_col);
    else dl->AddTriangleFilled({c.x - r * 0.6f, c.y - r}, {c.x - r * 0.6f, c.y + r}, {c.x + r * 0.8f, c.y}, text_col);
  }
  x += h * 0.8f;
  // 종류
  const std::string kind = editor::node_kind(*n);
  draw_kind(dl, {x + h * 0.35f, cy}, h * 0.22f, kind, !n->children.empty());
  x += h * 0.8f;
  // 이름 (AI가 방금 바꾼 것은 보라색)
  bool ai = false;
  for (auto& [nid, ago] : ed_.ai_activity(5.0)) ai = ai || nid == id;
  const float icons_x = row0.x + row_w - icon_w * 3.0f;
  if (rename_id_ == id) {
    ImGui::SetCursorScreenPos({x, row0.y});
    ImGui::SetNextItemWidth(std::max(40.0f, icons_x - x - 4.0f));
    if (rename_focus_) {
      ImGui::SetKeyboardFocusHere();
      rename_focus_ = false;
    }
    const bool enter = input_string("##rename", &rename_buf_, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
    if (enter) finish_rename(rename_buf_);
    else if (ImGui::IsItemDeactivated()) {
      if (ImGui::IsKeyPressed(ImGuiKey_Escape)) rename_id_ = 0;
      else finish_rename(rename_buf_);
    }
  } else {
    dl->PushClipRect({x, row0.y}, {icons_x - 2.0f, row0.y + h}, true);
    // 프리팹 복사본 맨 위는 파란 이름
    static const ImVec4 kPrefab{0.45f, 0.70f, 1.0f, 1.0f};
    const ImU32 name_col = ai ? ImGui::ColorConvertFloat4ToU32(kAi)
                              : n->components["prefab"].is_obj() ? ImGui::ColorConvertFloat4ToU32(kPrefab) : text_col;
    dl->AddText({x, row0.y + (h - ImGui::GetFontSize()) * 0.5f}, name_col, n->name.c_str());
    dl->PopClipRect();
  }
  // 오른쪽 끝: 눈, 자물쇠, 화살표. 고른 줄이면 고른 것 모두에
  auto icon = [&](const char* label, int which, bool value_on) {
    ImGui::SetCursorScreenPos({icons_x + icon_w * float(which), row0.y});
    const bool pressed = ImGui::InvisibleButton(label, {icon_w, h});
    const bool hot = ImGui::IsItemHovered();
    const ImU32 col = ImGui::GetColorU32(value_on && !hot ? ImGuiCol_TextDisabled : ImGuiCol_Text, value_on ? 1.0f : 0.95f);
    return std::pair<bool, ImU32>{pressed, col};
  };
  std::vector<NodeId> targets = selected ? sel : std::vector<NodeId>{id};
  {
    auto [pressed, col] = icon("##eye", 0, false);
    draw_eye(dl, {icons_x + icon_w * 0.5f, cy}, h * 0.28f, !own.hidden, own.hidden ? ImGui::GetColorU32(ImGuiCol_TextDisabled) : col);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s (H)", own.hidden ? "보이기" : "숨기기");
    if (pressed) {
      Json a = Json::object();
      a.set("ids", id_array(targets));
      a.set("hidden", !own.hidden);
      run("node.hide", a);
    }
  }
  {
    auto [pressed, col] = icon("##lock", 1, false);
    draw_lock(dl, {icons_x + icon_w * 1.5f, cy}, h * 0.26f, own.locked,
              own.locked ? ImGui::GetColorU32(ImGuiCol_Text) : ImGui::GetColorU32(ImGuiCol_TextDisabled));
    (void)col;
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", own.locked ? "잠금 풀기" : "잠그기 (옮기거나 지울 수 없게)");
    if (pressed) {
      Json a = Json::object();
      a.set("ids", id_array(targets));
      a.set("locked", !own.locked);
      run("node.lock", a);
    }
  }
  {
    auto [pressed, col] = icon("##pick", 2, false);
    draw_pick(dl, {icons_x + icon_w * 2.5f, cy}, h * 0.26f, !own.unpickable,
              own.unpickable ? ImGui::GetColorU32(ImGuiCol_Text) : ImGui::GetColorU32(ImGuiCol_TextDisabled));
    (void)col;
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
      ImGui::SetTooltip("%s", own.unpickable ? "3D 뷰에서 클릭으로 골라지게" : "3D 뷰에서 클릭으로 안 골라지게 (보이기는 그대로)");
    if (pressed) {
      Json a = Json::object();
      a.set("ids", id_array(targets));
      a.set("pickable", own.unpickable);
      run("node.pickable", a);
    }
  }
  // 다음 줄 자리
  ImGui::SetCursorScreenPos({row0.x, row0.y + h + ImGui::GetStyle().ItemSpacing.y});
  ImGui::Dummy({0, 0});
  ImGui::PopID();
  ImGui::PopID();
}

// 레이어: 여러 노드를 한 번에 보이기·잠그기. 이름을 누르면 그 레이어 노드를 고른다.
void EditorUi::draw_layers() {
  const ImGuiID open_id = ImGui::GetID("##layers_open");
  bool open = ImGui::GetStateStorage()->GetBool(open_id, false);
  ImGui::SetNextItemOpen(open);
  open = ImGui::CollapsingHeader(tr("레이어"));
  ImGui::GetStateStorage()->SetBool(open_id, open);
  if (!open) return;
  // 노드 수를 세는 데 모든 노드를 보므로 씬이 바뀔 때만 다시 묻는다
  if (layers_scene_ != &ed_.scene() || layers_rev_ != ed_.scene().revision()) {
    layers_scene_ = &ed_.scene();
    layers_rev_ = ed_.scene().revision();
    layers_cache_ = ed_.run("layer.list", Json::object(), "editor");
  }
  const Json list = layers_cache_;
  const float h = ImGui::GetFrameHeight();
  ImGui::BeginChild("##layer_rows", {0, -ImGui::GetFrameHeightWithSpacing()}, 0);
  for (auto& l : items(list["layers"])) {
    const std::string name = l.str("name");
    ImGui::PushID(name.c_str());
    const bool visible = l.flag("visible", true), locked = l.flag("locked", false);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool is_default = name.empty();
    if (ImGui::InvisibleButton("##eye", {h, h}) && !is_default) {
      Json a = Json::object();
      a.set("name", name);
      a.set("visible", !visible);
      run("layer.set", a);
    }
    draw_eye(dl, {p0.x + h * 0.5f, p0.y + h * 0.5f}, h * 0.28f, visible, ImGui::GetColorU32(visible ? ImGuiCol_Text : ImGuiCol_TextDisabled));
    ImGui::SameLine(0, 0);
    if (ImGui::InvisibleButton("##lock", {h, h}) && !is_default) {
      Json a = Json::object();
      a.set("name", name);
      a.set("locked", !locked);
      run("layer.set", a);
    }
    draw_lock(dl, {p0.x + h * 1.5f, p0.y + h * 0.5f}, h * 0.26f, locked, ImGui::GetColorU32(locked ? ImGuiCol_Text : ImGuiCol_TextDisabled));
    ImGui::SameLine();
    // 색
    ImVec4 color{0.6f, 0.6f, 0.6f, 1.0f};
    const std::string hex = l.str("color");
    if (hex.size() == 7 && hex[0] == '#') {
      const unsigned long v = std::strtoul(hex.c_str() + 1, nullptr, 16);
      color = {float((v >> 16) & 255) / 255.0f, float((v >> 8) & 255) / 255.0f, float(v & 255) / 255.0f, 1.0f};
    }
    ImGui::ColorButton("##color", color, ImGuiColorEditFlags_NoTooltip, {h * 0.6f, h * 0.6f});
    ImGui::SameLine();
    const std::string label = (is_default ? std::string("기본") : name) + "  (" + std::to_string(int(l.num("count", 0))) + ")";
    if (ImGui::Selectable(label.c_str(), false) && !is_default) {
      Json a = Json::object();
      a.set("query", "layer:" + name);
      a.set("select", true);
      run("scene.find", a);
    }
    if (!is_default && ImGui::BeginPopupContextItem("##menu")) {
      if (ImGui::MenuItem(tr("고른 것을 이 레이어로"), nullptr, false, !ed_.selection().empty())) {
        Json a = Json::object();
        a.set("layer", name);
        run("layer.assign", a);
      }
      if (ImGui::MenuItem(tr("이 레이어 노드 고르기"))) {
        Json a = Json::object();
        a.set("query", "layer:" + name);
        a.set("select", true);
        run("scene.find", a);
      }
      if (ImGui::MenuItem(tr("지우기"))) {
        Json a = Json::object();
        a.set("name", name);
        run("layer.remove", a);
      }
      ImGui::EndPopup();
    }
    ImGui::PopID();
  }
  ImGui::EndChild();
  ImGui::SetNextItemWidth(-ImGui::CalcTextSize(tr("더하기")).x - ImGui::GetStyle().FramePadding.x * 2 - 8.0f);
  const bool enter = input_string("##newlayer", &new_layer_, ImGuiInputTextFlags_EnterReturnsTrue, tr("새 레이어 이름"));
  ImGui::SameLine();
  if ((ImGui::Button(tr("더하기")) || enter) && !new_layer_.empty()) {
    Json a = Json::object();
    a.set("name", new_layer_);
    a.set("assign", !ed_.selection().empty());
    if (!run("layer.add", a).is_null()) new_layer_.clear();
  }
}

}  // namespace prism::ui
