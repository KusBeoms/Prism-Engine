// 애니메이션 패널 (C5-1 327–329, 486–491).
//  - 위 줄: 재생·멈춤, 되풀이, 시각, 보기(클립·타임라인), 자동 키, IK, ◆ 키, 내보내기
//  - 왼쪽 위: 클립 목록. 누르면 키를 찍는 클립, 끌어서 타임라인 트랙에 놓는다 (Final Cut Pro처럼).
//  - 오른쪽: 눈금자(끌면 재생 헤드), 클립 보기면 키 줄(◆ 오른쪽 누르면 완만·일정·지우기),
//    타임라인 보기면 트랙 줄 (클립 덩이를 끌어 옮기고, 트랙마다 섞기·덮기·끄기).
// 모든 동작은 anim.* 명령을 부른다 (되돌리기·MCP가 같은 길). 3D 뷰의 뼈 선·IK 끌기는 viewport_anim.cpp.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

#include "prism/editor/anim.hpp"
#include "prism/ui/editor_ui.hpp"
#include "ui_common.hpp"

namespace prism::ui {

using namespace uc;

namespace {

constexpr const char* kClipPayload = "PRISM_ANIM_CLIP";
constexpr float kRuler = 20.0f;
constexpr float kRow = 26.0f;
constexpr float kHeader = 96.0f;

Json with_id(NodeId root) {
  Json a = Json::object();
  a.set("id", double(root));
  return a;
}

// 눈금 간격: 화면에서 60px 안팎
double tick_step(float px_per_s) {
  static const double steps[] = {0.05, 0.1, 0.25, 0.5, 1, 2, 5, 10, 30, 60};
  for (double s : steps)
    if (s * px_per_s >= 60.0) return s;
  return 120.0;
}

void diamond(ImDrawList* dl, ImVec2 c, float r, ImU32 fill, ImU32 edge) {
  const ImVec2 p[4] = {{c.x, c.y - r}, {c.x + r, c.y}, {c.x, c.y + r}, {c.x - r, c.y}};
  dl->AddConvexPolyFilled(p, 4, fill);
  for (int i = 0; i < 4; ++i) dl->AddLine(p[i], p[(i + 1) % 4], edge, 1.0f);  // AddPolyline 인자가 판마다 달라 선으로
}

}  // namespace

NodeId EditorUi::anim_root() const {
  const editor::Scene& sc = ed_.scene();
  for (NodeId id : ed_.selection())
    if (const NodeId r = editor::anim::animator_of(sc, id)) return r;
  if (sc.has(anim_last_root_) && sc.get(anim_last_root_)->components["animator"].is_obj()) return anim_last_root_;
  return 0;
}

std::optional<ImVec2> EditorUi::anim_clip_screen(int clip) const {
  if (clip < 0 || size_t(clip) >= anim_clip_pos_.size()) return std::nullopt;
  return anim_clip_pos_[size_t(clip)];
}

std::optional<ImVec2> EditorUi::anim_track_screen(int track, double t) const {
  if (anim_rows_y_ < 0) return std::nullopt;
  return ImVec2{anim_x0_ + float(t) * anim_px_per_s_, anim_rows_y_ + float(track) * (kRow + 4) + kRow * 0.5f};
}

void EditorUi::anim_tick(float dt) {
  if (!anim_playing_) return;
  const NodeId root = anim_root();
  if (!root || ed_.playing()) {
    anim_playing_ = false;
    return;
  }
  const editor::anim::Animator an = editor::anim::parse(ed_.scene().get(root)->components["animator"]);
  double a = 0, b = an.length();
  if (an.range_b > an.range_a) {
    a = an.range_a;
    b = std::min(an.range_b, b > 0 ? b : an.range_b);
  }
  if (b <= a) {
    anim_playing_ = false;
    return;
  }
  double t = an.time + double(dt);
  if (t < a) t = a;
  if (t > b) {
    if (an.loop) t = a + std::fmod(t - a, b - a);
    else {
      t = b;
      anim_playing_ = false;
    }
  }
  Json args = with_id(root);
  args.set("time", t);
  run("anim.time.set", args);
}

void EditorUi::draw_anim() {
  const editor::Scene& sc = ed_.scene();
  const NodeId root = anim_root();
  if (!root) {
    anim_playing_ = false;
    if (ed_.selection().empty()) {
      ImGui::TextColored(kDim, "%s", tr("노드를 고르면 애니메이터를 만든다 (그 노드와 아래 노드가 관절이 된다)"));
      return;
    }
    ImGui::TextColored(kDim, "%s", tr("고른 노드에 애니메이터가 없다"));
    if (ImGui::Button(tr("애니메이터 만들기"))) run("anim.setup", with_id(ed_.selection().front()));
    help_marker(tr("지금 변형을 기본자세로 잡고 빈 클립 하나를 둔다. glTF로 가져온 뼈대·동작은 저절로 애니메이터가 된다"));
    return;
  }
  anim_last_root_ = root;
  Json info = run("anim.info", [&] {
    Json a = with_id(root);
    for (NodeId id : ed_.selection())
      if (sc.has(id) && sc.is_ancestor(root, id)) {
        a.set("node", double(id));
        break;
      }
    return a;
  }());
  if (!info.is_obj()) return;
  const bool timeline = info.str("view", "clip") == "timeline";
  const double length = info.num("length", 0);
  const double now = info.num("time", 0);
  const int active = int(info.num("active", 0));

  auto set = [&](const char* key, Json v) {
    Json a = with_id(root);
    a.set(key, std::move(v));
    run("anim.set", a);
  };
  auto set_time = [&](double t) {
    Json a = with_id(root);
    a.set("time", std::max(0.0, t));
    run("anim.time.set", a);
  };

  // --- 위 줄 ---
  ImGui::Text("%s", sc.get(root)->name.c_str());
  ImGui::SameLine();
  if (ImGui::SmallButton(anim_playing_ ? tr("멈춤") : tr("재생"))) anim_playing_ = !anim_playing_;
  ImGui::SameLine();
  if (ImGui::SmallButton(tr("처음"))) {
    const Json& rg = info["range"];
    set_time(rg.is_arr() && rg[1].as_num() > rg[0].as_num() ? rg[0].as_num() : 0.0);
  }
  ImGui::SameLine();
  bool loop = info.flag("loop", true);
  if (ImGui::Checkbox(tr("되풀이"), &loop)) set("loop", loop);
  ImGui::SameLine();
  ImGui::SetNextItemWidth(70);
  float tf = float(now);
  if (ImGui::DragFloat("##time", &tf, 0.01f, 0.0f, 100000.0f, "%.2f s")) set_time(double(tf));
  ImGui::SameLine();
  ImGui::TextColored(kDim, "/ %.2f s", length);
  ImGui::SameLine();
  if (ImGui::RadioButton(tr("클립"), !timeline) && timeline) set("view", "clip");
  ImGui::SameLine();
  if (ImGui::RadioButton(tr("타임라인"), timeline) && !timeline) set("view", "timeline");
  ImGui::SameLine();
  bool ak = info.flag("auto_key", false);
  if (ak) ImGui::PushStyleColor(ImGuiCol_CheckMark, kRed);
  if (ImGui::Checkbox(tr("자동 키"), &ak)) set("auto_key", ak);
  if (info.flag("auto_key", false)) ImGui::PopStyleColor();
  help_marker(tr("켜면 관절을 옮기거나 돌릴 때마다 재생 헤드 자리에 키가 찍힌다"));
  ImGui::SameLine();
  bool ik = info.flag("ik", false);
  if (ImGui::Checkbox("IK", &ik)) set("ik", ik);
  help_marker(tr("켜면 3D 뷰에서 손발 끝 관절 점을 끌어 팔꿈치·무릎까지 함께 굽힌다"));
  ImGui::SameLine();
  if (ImGui::SmallButton(tr("◆ 키"))) {
    Json a = with_id(root);
    run("anim.key.set", a);
  }
  help_marker(tr("고른 관절의 지금 위치·회전·크기로 재생 헤드 자리에 키를 찍는다"));
  ImGui::SameLine();
  if (ImGui::SmallButton(tr("기본자세 다시 잡기"))) run("anim.rest.set", with_id(root));
  ImGui::SameLine();
  if (ImGui::SmallButton(tr("내보내기…"))) invoke("anim.export", with_id(root));

  // --- 클립 목록 (왼쪽 위) ---
  const Json& clips = info["clips"];
  const float list_w = 170.0f;
  anim_clip_pos_.clear();
  anim_rows_y_ = -1;
  ImGui::BeginChild("anim_clips", {list_w, 0}, kChildBorder);
  ImGui::TextColored(kDim, "%s", tr("클립 (끌어서 타임라인에)"));
  for (const Json& c : items(clips)) {
    const int ci = int(c.num("index", 0));
    ImGui::PushID(ci);
    char label[160];
    std::snprintf(label, sizeof label, "%s  %.1fs", c.str("name").c_str(), c.num("length", 0));
    if (ImGui::Selectable(label, ci == active)) set("active", double(ci));
    {
      const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
      anim_clip_pos_.push_back({(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f});
    }
    if (ImGui::BeginDragDropSource()) {
      ImGui::SetDragDropPayload(kClipPayload, &ci, sizeof ci);
      ImGui::Text("%s", c.str("name").c_str());
      ImGui::EndDragDropSource();
    }
    if (ImGui::BeginPopupContextItem("clipmenu")) {
      if (ImGui::MenuItem(tr("타임라인 끝에 놓기"))) {
        Json a = with_id(root);
        a.set("clip", double(ci));
        a.set("track", 0.0);
        run("anim.clip.place", a);
      }
      if (ImGui::MenuItem(tr("복사"))) {
        Json a = with_id(root);
        a.set("copy", double(ci));
        a.set("name", c.str("name") + " 복사");
        run("anim.clip.add", a);
      }
      if (ImGui::MenuItem(tr("지우기"))) {
        Json a = with_id(root);
        a.set("clip", double(ci));
        run("anim.clip.remove", a);
      }
      ImGui::EndPopup();
    }
    ImGui::PopID();
  }
  if (ImGui::SmallButton(tr("+ 클립"))) {
    Json a = with_id(root);
    a.set("name", std::string("동작 ") + std::to_string(clips.size() + 1));
    a.set("length", 2.0);
    run("anim.clip.add", a);
  }
  // 키를 찍는 클립의 이름·길이
  if (active >= 0 && size_t(active) < clips.size()) {
    const Json& c = clips[size_t(active)];
    if (anim_rename_clip_ != active) {
      anim_rename_clip_ = active;
      anim_rename_ = c.str("name");
    }
    ImGui::SetNextItemWidth(-1);
    if (input_string("##clipname", &anim_rename_, ImGuiInputTextFlags_EnterReturnsTrue) && !anim_rename_.empty()) {
      Json a = with_id(root);
      a.set("clip", double(active));
      a.set("name", anim_rename_);
      run("anim.clip.set", a);
    }
    float len = float(c.num("length", 1));
    ImGui::SetNextItemWidth(-1);
    if (ImGui::DragFloat("##cliplen", &len, 0.05f, 0.05f, 3600.0f, "%.2f s") && len > 0) {
      Json a = with_id(root);
      a.set("clip", double(active));
      a.set("length", double(len));
      run("anim.clip.set", a);
    }
  }
  ImGui::EndChild();
  ImGui::SameLine();

  // --- 타임라인 ---
  ImGui::BeginChild("anim_time", {0, 0}, kChildBorder, ImGuiWindowFlags_HorizontalScrollbar);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const float avail = ImGui::GetContentRegionAvail().x;
  if (ImGui::IsWindowHovered() && ImGui::GetIO().KeyCtrl && ImGui::GetIO().MouseWheel != 0)
    anim_px_per_s_ = std::clamp(anim_px_per_s_ * (ImGui::GetIO().MouseWheel > 0 ? 1.15f : 1.0f / 1.15f), 10.0f, 1000.0f);
  const float x0 = origin.x + kHeader;
  const double shown = std::max(length + 2.0, double(avail - kHeader) / double(anim_px_per_s_));
  const float width = kHeader + float(shown) * anim_px_per_s_;
  auto x_of = [&](double t) { return x0 + float(t) * anim_px_per_s_; };
  anim_x0_ = x0;
  auto t_of = [&](float x) { return std::max(0.0, double(x - x0) / double(anim_px_per_s_)); };

  // 눈금자: 누르고 끌면 재생 헤드
  dl->AddRectFilled(origin, {origin.x + width, origin.y + kRuler}, IM_COL32(40, 40, 46, 255));
  const double step = tick_step(anim_px_per_s_);
  for (double t = 0; t <= shown; t += step) {
    const float x = x_of(t);
    dl->AddLine({x, origin.y + kRuler - 6}, {x, origin.y + kRuler}, IM_COL32(150, 150, 160, 255));
    char b[24];
    std::snprintf(b, sizeof b, step < 1 ? "%.2f" : "%.0f", t);
    dl->AddText({x + 2, origin.y + 2}, IM_COL32(170, 170, 180, 255), b);
  }
  const Json& rg = info["range"];
  if (rg.is_arr() && rg[1].as_num() > rg[0].as_num())
    dl->AddRectFilled({x_of(rg[0].as_num()), origin.y + kRuler - 4}, {x_of(rg[1].as_num()), origin.y + kRuler},
                      IM_COL32(90, 140, 220, 200));
  ImGui::SetCursorScreenPos({x0, origin.y});
  ImGui::InvisibleButton("ruler", {std::max(1.0f, width - kHeader), kRuler});
  if (ImGui::IsItemActive()) set_time(t_of(ImGui::GetIO().MousePos.x));
  if (ImGui::BeginPopupContextItem("rangemenu")) {
    const double t = t_of(ImGui::GetMousePosOnOpeningCurrentPopup().x);
    const double ra = rg.is_arr() ? rg[0].as_num() : 0, rb = rg.is_arr() ? rg[1].as_num() : 0;
    if (ImGui::MenuItem(tr("여기서 재생 범위 시작"))) {
      const double v[2] = {t, std::max(rb, t)};
      set("range", Json::numbers(std::begin(v), std::end(v)));
    }
    if (ImGui::MenuItem(tr("여기서 재생 범위 끝"))) {
      const double v[2] = {std::min(ra, t), t};
      set("range", Json::numbers(std::begin(v), std::end(v)));
    }
    if (ImGui::MenuItem(tr("재생 범위 없애기"))) {
      const double v[2] = {0, 0};
      set("range", Json::numbers(std::begin(v), std::end(v)));
    }
    ImGui::EndPopup();
  }

  float y = origin.y + kRuler + 4;
  if (!timeline) {
    // 키 줄: 클립 모든 키, 고른 관절의 키
    auto key_row = [&](const char* label, const std::vector<std::pair<double, bool>>& keys, const char* id) {
      dl->AddRectFilled({origin.x, y}, {origin.x + width, y + kRow}, IM_COL32(32, 32, 36, 255));
      dl->AddText({origin.x + 4, y + 5}, IM_COL32(200, 200, 205, 255), label);
      ImGui::PushID(id);
      int n = 0;
      for (const auto& [t, linear] : keys) {
        const ImVec2 c{x_of(t), y + kRow * 0.5f};
        ImGui::PushID(n++);
        ImGui::SetCursorScreenPos({c.x - 6, c.y - 6});
        ImGui::InvisibleButton("k", {12, 12});
        const bool hot = ImGui::IsItemHovered();
        diamond(dl, c, hot ? 6.5f : 5.0f, linear ? IM_COL32(120, 200, 255, 255) : IM_COL32(240, 200, 80, 255),
                IM_COL32(20, 20, 20, 255));
        if (hot) ImGui::SetTooltip("%.3f s · %s", t, linear ? tr("일정하게") : tr("완만-급격-완만"));
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) set_time(t);
        if (ImGui::BeginPopupContextItem("keymenu")) {
          Json a = with_id(root);
          a.set("clip", double(active));
          a.set("time", t);
          if (std::string(id) == "all") {
            // 모든 관절: 애니메이터 아래 모든 노드
            Json nodes = Json::array();
            std::vector<NodeId> stack{root};
            while (!stack.empty()) {
              const NodeId cur = stack.back();
              stack.pop_back();
              nodes.push(double(cur));
              if (const editor::Node* nn = sc.get(cur))
                for (NodeId ch : nn->children) stack.push_back(ch);
            }
            a.set("nodes", std::move(nodes));
          }
          if (ImGui::MenuItem(tr("완만-급격-완만"), nullptr, !linear)) {
            a.set("interp", "ease");
            a.set("value_from", "keep");
            run("anim.key.set", a);
          }
          if (ImGui::MenuItem(tr("일정하게"), nullptr, linear)) {
            a.set("interp", "linear");
            a.set("value_from", "keep");
            run("anim.key.set", a);
          }
          if (ImGui::MenuItem(tr("키 지우기"))) run("anim.key.remove", a);
          ImGui::EndPopup();
        }
        ImGui::PopID();
      }
      ImGui::PopID();
      y += kRow + 2;
    };
    if (active >= 0 && size_t(active) < clips.size()) {
      const Json& c = clips[size_t(active)];
      dl->AddRectFilled({x_of(0), y - 2}, {x_of(c.num("length", 0)), y + kRow * 2 + 4}, IM_COL32(60, 80, 110, 60));
      std::vector<std::pair<double, bool>> all;
      for (const Json& t : items(c["key_times"])) all.push_back({t.as_num(), false});
      key_row(tr("모든 관절"), all, "all");
      if (info.has("path")) {
        std::vector<std::pair<double, bool>> mine;
        for (const Json& k : items(info["keys"])) {
          const double t = k.num("t", 0);
          const bool lin = k.str("interp") == "linear";
          bool dup = false;
          for (auto& m : mine)
            if (std::abs(m.first - t) < 1e-4) dup = true;
          if (!dup) mine.push_back({t, lin});
        }
        const std::string p = info.str("path");
        key_row(p.empty() ? tr("(뿌리)") : p.c_str(), mine, "mine");
      } else {
        ImGui::SetCursorScreenPos({origin.x + 4, y + 4});
        ImGui::TextColored(kDim, "%s", tr("관절을 고르면 그 관절 키가 따로 보인다"));
        y += kRow;
      }
    }
  } else {
    // 트랙 줄
    const Json& tracks = info["tracks"];
    const size_t nt = tracks.size();
    static const char* kModes[] = {"mix", "override", "mute"};
    static const char* kModeNames[] = {"섞기", "덮기", "끄기"};
    anim_rows_y_ = y;
    for (size_t ti = 0; ti <= nt; ++ti) {
      const float ry = y + float(ti) * (kRow + 4);
      const bool ghost = ti == nt;  // 빈 줄: 놓으면 새 트랙
      dl->AddRectFilled({origin.x, ry}, {origin.x + width, ry + kRow}, ghost ? IM_COL32(30, 30, 34, 160) : IM_COL32(34, 34, 40, 255));
      ImGui::PushID(int(ti));
      ImGui::SetCursorScreenPos({origin.x + 2, ry + 3});
      if (ghost) {
        ImGui::TextColored(kDim, "%s", tr("+ 트랙 (놓기)"));
      } else {
        const Json& tj = tracks[ti];
        int mode = 0;
        for (int m = 0; m < 3; ++m)
          if (tj.str("mode", "mix") == kModes[m]) mode = m;
        ImGui::SetNextItemWidth(kHeader - 26);
        if (ImGui::BeginCombo("##mode", tr(kModeNames[mode]), ImGuiComboFlags_NoArrowButton)) {
          for (int m = 0; m < 3; ++m)
            if (ImGui::Selectable(tr(kModeNames[m]), m == mode) && m != mode) {
              Json a = with_id(root);
              a.set("track", double(ti));
              a.set("mode", kModes[m]);
              run("anim.layer.set", a);
            }
          ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
          ImGui::SetTooltip("%s", tr("섞기: 기본자세가 아닌 트랙끼리 평균. 덮기: 이 트랙이 쓰는 관절은 이 트랙으로. 끄기: 빼기"));
        ImGui::SameLine(0, 2);
        if (ImGui::SmallButton("x")) {
          Json a = with_id(root);
          a.set("track", double(ti));
          a.set("remove", true);
          run("anim.layer.set", a);
        }
        // 클립 덩이
        const Json& its = tj["items"];
        for (size_t ii = 0; ii < its.size(); ++ii) {
          const Json& it = its[ii];
          const double s = it.num("start", 0), e = it.num("end", 0);
          const bool dragging = anim_drag_track_ == int(ti) && anim_drag_index_ == int(ii);
          ImGui::PushID(int(ii));
          ImGui::SetCursorScreenPos({x_of(s), ry + 2});
          ImGui::InvisibleButton("blk", {std::max(4.0f, x_of(e) - x_of(s)), kRow - 4});
          if (ImGui::IsItemActivated()) {
            anim_drag_track_ = int(ti);
            anim_drag_index_ = int(ii);
            anim_drag_x0_ = ImGui::GetIO().MousePos.x;
            anim_drag_start0_ = s;
          }
          const bool hot = ImGui::IsItemHovered();
          const ImU32 fill = tj.str("mode", "mix") == "mute" ? IM_COL32(80, 80, 80, 200)
                                                             : (hot ? IM_COL32(90, 150, 230, 255) : IM_COL32(70, 120, 200, 235));
          dl->AddRectFilled({x_of(s), ry + 2}, {x_of(e), ry + kRow - 2}, fill, 4.0f);
          dl->PushClipRect({x_of(s), ry}, {x_of(e), ry + kRow}, true);
          dl->AddText({x_of(s) + 4, ry + 5}, IM_COL32(240, 240, 245, 255), it.str("name").c_str());
          dl->PopClipRect();
          if (dragging && ImGui::IsItemActive()) {
            // 끄는 자리 미리보기
            const double ns = std::max(0.0, anim_drag_start0_ + double(ImGui::GetIO().MousePos.x - anim_drag_x0_) / double(anim_px_per_s_));
            const int row = std::clamp(int((ImGui::GetIO().MousePos.y - y) / (kRow + 4)), 0, int(nt));
            const float gy = y + float(row) * (kRow + 4);
            outline(dl, {x_of(ns), gy + 2}, {x_of(ns + (e - s)), gy + kRow - 2}, IM_COL32(255, 255, 255, 220), 1.5f);
          }
          if (dragging && ImGui::IsItemDeactivated()) {
            const float dx = ImGui::GetIO().MousePos.x - anim_drag_x0_;
            const int row = std::clamp(int((ImGui::GetIO().MousePos.y - y) / (kRow + 4)), 0, int(nt));
            if (std::abs(dx) > 2.0f || row != int(ti)) {
              Json a = with_id(root);
              a.set("track", double(ti));
              a.set("index", double(ii));
              a.set("start", std::max(0.0, anim_drag_start0_ + double(dx) / double(anim_px_per_s_)));
              a.set("to_track", double(row));
              a.set("snap", 8.0 / double(anim_px_per_s_));
              run("anim.clip.move", a);
            } else {
              set_time(t_of(ImGui::GetIO().MousePos.x));
            }
            anim_drag_track_ = anim_drag_index_ = -1;
          }
          if (ImGui::BeginPopupContextItem("blkmenu")) {
            if (ImGui::MenuItem(tr("타임라인에서 빼기"))) {
              Json a = with_id(root);
              a.set("track", double(ti));
              a.set("index", double(ii));
              run("anim.clip.unplace", a);
            }
            ImGui::EndPopup();
          }
          ImGui::PopID();
        }
      }
      // 놓기: 줄 전체가 받는 자리
      ImGui::SetCursorScreenPos({x0, ry});
      ImGui::Dummy({std::max(1.0f, width - kHeader), kRow});
      if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* pl = ImGui::AcceptDragDropPayload(kClipPayload)) {
          int ci = 0;
          std::memcpy(&ci, pl->Data, sizeof ci);
          Json a = with_id(root);
          a.set("clip", double(ci));
          a.set("track", double(ti));
          a.set("start", t_of(ImGui::GetIO().MousePos.x));
          a.set("snap", 8.0 / double(anim_px_per_s_));
          run("anim.clip.place", a);
        }
        ImGui::EndDragDropTarget();
      }
      ImGui::PopID();
    }
    y += float(nt + 1) * (kRow + 4);
    if (nt == 0) {
      ImGui::SetCursorScreenPos({origin.x + 4, y});
      ImGui::TextColored(kDim, "%s", tr("왼쪽 클립을 끌어 줄에 놓는다. 끝끼리 가까우면 붙고, 두 줄에 쌓으면 관절마다 합친다"));
      y += kRow;
    }
  }

  // 재생 헤드
  const float px = x_of(now);
  dl->AddLine({px, origin.y}, {px, y}, IM_COL32(255, 80, 80, 255), 1.5f);
  dl->AddTriangleFilled({px - 5, origin.y}, {px + 5, origin.y}, {px, origin.y + 7}, IM_COL32(255, 80, 80, 255));
  ImGui::SetCursorScreenPos({origin.x, y + 2});
  ImGui::Dummy({width, 1});
  ImGui::EndChild();
}

}  // namespace prism::ui
