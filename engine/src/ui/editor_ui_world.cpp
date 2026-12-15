// 월드 패널 (C3c-1, 285~288): 셀 지도(상태·LOD 색, 예산 넘으면 빨간 테두리, 일하는 셀 흰 테두리),
// 카메라와 올리는 반경, 원점과 정밀도 경고, 스트리밍 설정. 셀을 누르면 내리고 다시 누르면 올린다.
// Shift+누르기는 일하는 셀에 넣고 뺀다. 값은 에디터 world()에서 읽고, 바꾸는 일은 world.* 명령을 부른다.
#include <algorithm>
#include <cinttypes>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>

#include "prism/ui/editor_ui.hpp"
#include "ui_common.hpp"

namespace prism::ui {

using namespace uc;

namespace {

ImU32 cell_fill(const editor::WorldCell& c) {
  using S = editor::WorldCell::State;
  if (c.user_unloaded) return IM_COL32(45, 45, 52, 255);
  if (c.state == S::Unloaded) return IM_COL32(95, 95, 102, 255);
  if (c.state == S::Queued) return IM_COL32(80, 130, 225, 255);
  if (c.lod == 0) return IM_COL32(80, 195, 95, 255);
  if (c.lod == 1) return IM_COL32(220, 200, 70, 255);
  return IM_COL32(230, 140, 50, 255);
}

const char* state_label(const editor::WorldCell& c) {
  using S = editor::WorldCell::State;
  return c.state == S::Loaded ? "불러옴" : c.state == S::Queued ? "기다림" : "내림";
}

std::string mb(uint64_t bytes) {
  char b[32];
  std::snprintf(b, sizeof b, "%.1f MB", double(bytes) / (1024.0 * 1024.0));
  return b;
}

}  // namespace

void EditorUi::draw_world() {
  editor::World& w = ed_.world();
  w.refresh(ed_.scene(), &ed_.city_model());
  const Json& st = ed_.settings();

  // ---- 원점과 정밀도
  const auto o = w.origin();
  const double prec = w.precision_mm();
  ImGui::Text("%s %" PRId64 ",%" PRId64 " · %s %" PRIu64, tr("원점 셀"), o.first, o.second, tr("옮김"), w.origin_moves());
  ImGui::SameLine();
  ImGui::TextColored(prec > editor::World::kPrecisionWarnMm ? kAmber : kDim, "· %s %.3f mm", tr("정밀도"), prec);
  if (prec > editor::World::kPrecisionWarnMm)
    ImGui::TextColored(kAmber, "%s", tr("편집 원점에서 먼 셀이 있어 정점 위치가 1mm보다 거칠다. 그 셀을 내리거나 내용을 원점 가까이로 옮긴다."));

  int loaded = 0, queued = 0;
  uint64_t tris = 0, bytes = 0;
  for (const auto& [k, c] : w.cells()) {
    if (c.state == editor::WorldCell::State::Loaded) {
      ++loaded;
      tris += c.triangles();
      bytes += c.bytes();
    } else if (c.state == editor::WorldCell::State::Queued) {
      ++queued;
    }
  }
  ImGui::TextColored(kDim, "%s %d/%d · %s %d · %s %" PRIu64 " · %s", tr("올린 셀"), loaded, int(w.cells().size()), tr("기다림"), queued,
                     tr("폴리곤"), tris, mb(bytes).c_str());

  // ---- 일하는 셀
  if (ImGui::SmallButton(tr("고른 것이 든 셀만"))) {
    Json a = Json::object();
    a.set("selection", true);
    a.set("margin", 1);
    run("world.focus", a);
  }
  ImGui::SameLine();
  ImGui::BeginDisabled(w.focus().empty());
  if (ImGui::SmallButton(tr("일하는 셀 풀기"))) run("world.focus.clear");
  ImGui::EndDisabled();
  if (!w.focus().empty()) {
    ImGui::SameLine();
    ImGui::TextColored(kAmber, "%s %d", tr("일하는 셀"), int(w.focus().size()));
  }

  // ---- 셀 지도
  const double radius = st.num("world_load_radius", 2048);
  const int n = std::clamp(int(std::ceil(radius * 1.2 / kCellSize)), 2, 40);
  const float side = std::clamp(ImGui::GetContentRegionAvail().x, 120.0f, 520.0f);
  const float px = side / float(2 * n + 1);
  const ImVec2 p0 = ImGui::GetCursorScreenPos();
  ImGui::InvisibleButton("##worldmap", {side, side});
  const bool hovered = ImGui::IsItemHovered();
  const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(p0, {p0.x + side, p0.y + side}, IM_COL32(25, 25, 30, 255));
  const DVec3 cam = w.camera_world();
  const int64_t ccx = o.first, ccz = o.second;
  // 화면 아래가 +z (위에서 내려다본 지도, 3D 뷰의 위쪽 보기와 같은 방향)
  auto cell_rect = [&](int64_t cx, int64_t cz, ImVec2* a, ImVec2* b) {
    a->x = p0.x + float(cx - ccx + n) * px;
    a->y = p0.y + float(cz - ccz + n) * px;
    *b = {a->x + px, a->y + px};
  };
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  const editor::WorldCell* hover_cell = nullptr;
  editor::World::Key hover_key{0, 0};
  bool hover_any = false;
  for (int64_t cz = ccz - n; cz <= ccz + n; ++cz)
    for (int64_t cx = ccx - n; cx <= ccx + n; ++cx) {
      ImVec2 a, b;
      cell_rect(cx, cz, &a, &b);
      auto it = w.cells().find({cx, cz});
      if (it != w.cells().end()) {
        const editor::WorldCell& c = it->second;
        dl->AddRectFilled({a.x + 1, a.y + 1}, {b.x - 1, b.y - 1}, cell_fill(c));
        if (c.over_budget) outline(dl, {a.x + 1, a.y + 1}, {b.x - 1, b.y - 1}, IM_COL32(240, 60, 60, 255), 2.0f);
        if (c.focus) outline(dl, a, b, IM_COL32(255, 255, 255, 255), 2.0f);
        if (c.user_unloaded && px > 8) {
          dl->AddLine({a.x + 3, a.y + 3}, {b.x - 3, b.y - 3}, IM_COL32(150, 150, 160, 255));
          dl->AddLine({b.x - 3, a.y + 3}, {a.x + 3, b.y - 3}, IM_COL32(150, 150, 160, 255));
        }
      } else {
        dl->AddRect(a, b, IM_COL32(55, 55, 62, 255));
      }
      if (hovered && mouse.x >= a.x && mouse.x < b.x && mouse.y >= a.y && mouse.y < b.y) {
        hover_any = true;
        hover_key = {cx, cz};
        hover_cell = it != w.cells().end() ? &it->second : nullptr;
        outline(dl, a, b, IM_COL32(255, 255, 120, 255), 1.5f);
      }
    }
  // 카메라와 반경
  const float scale = px / float(kCellSize);
  const ImVec2 cp{p0.x + float(double(n) * px + (cam.x - double(ccx) * kCellSize) * scale),
                  p0.y + float(double(n) * px + (cam.z - double(ccz) * kCellSize) * scale)};
  dl->PushClipRect(p0, {p0.x + side, p0.y + side}, true);
  if (w.streaming() && w.focus().empty()) dl->AddCircle(cp, float(radius) * scale, IM_COL32(120, 200, 255, 160), 64, 1.5f);
  dl->AddCircleFilled(cp, 4.0f, IM_COL32(255, 255, 255, 255));
  dl->PopClipRect();

  if (hover_any) {
    const std::string key = cell_key(hover_key.first, hover_key.second);
    ImGui::BeginTooltip();
    ImGui::Text("%s %s", tr("셀"), key.c_str());
    if (hover_cell) {
      const auto& c = *hover_cell;
      ImGui::Text("%s · LOD %d · %.0f m", tr(state_label(c)), c.lod, c.distance);
      ImGui::Text("%s %" PRIu64 " (%s %" PRIu64 ") · %s %d · %s", tr("폴리곤"), c.triangles(), tr("도시"), c.city_triangles, tr("노드"),
                  c.nodes, mb(c.bytes()).c_str());
      if (c.over_budget) ImGui::TextColored(kRed, "%s", tr("예산 넘음"));
      if (auto h = w.hlod().find(hover_key); h != w.hlod().end())
        ImGui::Text("%s %" PRIu64 " → %" PRIu64 " / %" PRIu64 "%s", tr("합친 메시"), h->second.source_triangles,
                    uint64_t(h->second.lod1.size() / 3), uint64_t(h->second.lod2.size() / 3),
                    w.hlod_stale(hover_key) ? tr(" (낡음)") : w.hlod_level(hover_key) ? tr(" (그리는 중)") : "");
      if (c.user_unloaded) ImGui::TextColored(kDim, "%s", tr("사람이 내림"));
    }
    ImGui::TextColored(kDim, "%s", tr("누르면 내리기·올리기, Shift+누르기는 일하는 셀에 넣고 빼기"));
    ImGui::EndTooltip();
    if (clicked) {
      Json cells = Json::array();
      cells.push(key);
      Json a = Json::object();
      if (ImGui::GetIO().KeyShift) {
        std::set<editor::World::Key> f = w.focus();
        if (f.count(hover_key)) f.erase(hover_key);
        else f.insert(hover_key);
        if (f.empty()) {
          run("world.focus.clear");
        } else {
          Json list = Json::array();
          for (const auto& k : f) list.push(cell_key(k.first, k.second));
          a.set("cells", std::move(list));
          run("world.focus", a);
        }
      } else {
        a.set("cells", std::move(cells));
        const bool down = hover_cell && hover_cell->user_unloaded;
        run(down ? "world.cell.load" : "world.cell.unload", a);
      }
    }
  }
  // 범례
  auto legend = [&](ImU32 col, const char* label) {
    const ImVec2 q = ImGui::GetCursorScreenPos();
    const float h = ImGui::GetTextLineHeight();
    ImGui::GetWindowDrawList()->AddRectFilled({q.x, q.y + 2}, {q.x + h - 4, q.y + h - 2}, col);
    ImGui::Dummy({h, h});
    ImGui::SameLine(0, 2);
    ImGui::TextUnformatted(tr(label));
    ImGui::SameLine();
  };
  legend(IM_COL32(80, 195, 95, 255), "LOD 0");
  legend(IM_COL32(220, 200, 70, 255), "LOD 1");
  legend(IM_COL32(230, 140, 50, 255), "LOD 2");
  legend(IM_COL32(80, 130, 225, 255), "기다림");
  legend(IM_COL32(95, 95, 102, 255), "내림");
  ImGui::NewLine();

  // ---- 멀리 셀 합친 메시 (289)
  {
    int built = 0, stale = 0, drawn = 0;
    uint64_t src = 0, l1 = 0, l2 = 0;
    for (const auto& [k, h] : w.hlod()) {
      ++built;
      src += h.source_triangles;
      l1 += h.lod1.size() / 3;
      l2 += h.lod2.size() / 3;
      if (w.hlod_stale(k)) ++stale;
      if (w.hlod_level(k) > 0) ++drawn;
    }
    ImGui::SeparatorText(tr("멀리 셀 합친 메시"));
    if (ImGui::SmallButton(tr("합친 메시 만들기"))) run("world.hlod.build");
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
      ImGui::SetTooltip("%s", tr("셀마다 도시와 메시 노드를 한데 모아 줄인 것(LOD 1)과 기둥 임포스터(LOD 2)를 만든다. 멀리 있는 셀은 이것으로 그린다."));
    ImGui::SameLine();
    ImGui::BeginDisabled(built == 0);
    if (ImGui::SmallButton(tr("합친 메시 지우기"))) run("world.hlod.clear");
    ImGui::EndDisabled();
    if (built) {
      ImGui::TextColored(kDim, "%s %d · %s %d · %s %" PRIu64 " → LOD1 %" PRIu64 " · LOD2 %" PRIu64, tr("만든 셀"), built,
                         tr("지금 그림"), drawn, tr("폴리곤"), src, l1, l2);
      if (stale)
        ImGui::TextColored(kAmber, "%d %s", stale, tr("셀이 바뀌어 합친 메시가 낡았다 (원래 메시로 그린다). 다시 만들면 된다."));
    } else {
      ImGui::TextColored(kDim, "%s", tr("아직 만들지 않음"));
    }
  }

  // ---- 설정
  if (ImGui::CollapsingHeader(tr("스트리밍 설정"))) {
    const Json& props = editor::Editor::settings_schema()["properties"];
    for (const char* k : {"world_streaming", "world_load_radius", "world_loads_per_frame", "world_lod1", "world_lod2",
                          "world_budget_triangles", "world_budget_mb", "world_origin_notice", "world_hlod",
                          "world_hlod_cluster", "world_hlod_grid"}) {
      if (!props.has(k)) continue;
      ImGui::PushID(k);
      Json v = st.has(k) ? st[k] : props[k]["default"];
      ImGui::TextUnformatted(tr(props[k].str("title", k).c_str()));
      ImGui::SetNextItemWidth(-FLT_MIN);
      if (schema_field("##v", props[k], v).changed) {
        Json a = Json::object();
        a.set(k, v);
        run("settings.set", a);
      }
      ImGui::PopID();
    }
  }
}

}  // namespace prism::ui
