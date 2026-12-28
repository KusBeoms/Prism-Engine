// 성능 패널(프레임 시간 그래프와 예산 선, 화면 통계), 셰이더 패널(목록·고치기·오류 줄),
// 3D 뷰 위 겹침(구석 통계, 셰이더 오류 띠). 값은 에디터(frames, view, shaders)에서 읽고, 바꾸는 일은 명령을 부른다.
#include <algorithm>
#include <cinttypes>
#include <cmath>
#include <cstdio>
#include <string>

#include "prism/ui/editor_ui.hpp"
#include "ui_common.hpp"

namespace prism::ui {

using namespace uc;

namespace {

std::string thousands(uint64_t v) {
  std::string s = std::to_string(v);
  for (int i = int(s.size()) - 3; i > 0; i -= 3) s.insert(size_t(i), ",");
  return s;
}

struct FrameSummary {
  double avg = 0, max = 0, last = 0;
  size_t over = 0, count = 0;
};

FrameSummary summarize(const std::deque<double>& f, double budget) {
  FrameSummary s;
  s.count = f.size();
  if (f.empty()) return s;
  double sum = 0;
  for (double ms : f) {
    sum += ms;
    s.max = std::max(s.max, ms);
    if (ms > budget) ++s.over;
  }
  s.avg = sum / double(f.size());
  s.last = f.back();
  return s;
}

ImVec4 status_color(const std::string& status) {
  if (status == "error") return kRed;
  if (status == "ok") return kGreen;
  if (status == "checking") return kAmber;
  return kDim;
}

}  // namespace

// ---------------------------------------------------------------- 성능

void EditorUi::draw_frame_graph(float height) {
  const auto& f = ed_.frames();
  const double budget = ed_.frame_budget_ms();
  const ImVec2 p0 = ImGui::GetCursorScreenPos();
  const float w = std::max(60.0f, ImGui::GetContentRegionAvail().x);
  const ImVec2 p1{p0.x + w, p0.y + height};
  ImGui::InvisibleButton("##frames", {w, height});
  const bool hovered = ImGui::IsItemHovered();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(p0, p1, ImGui::GetColorU32(ImGuiCol_FrameBg), 3.0f);
  double top = budget * 2.0;
  for (double ms : f) top = std::max(top, ms * 1.1);
  auto y_of = [&](double ms) { return p1.y - float(std::min(ms, top) / top) * (height - 4.0f); };
  const float bar = w / float(editor::Editor::kFrameHistory);
  // 오른쪽 끝이 가장 최근
  const size_t n = f.size();
  for (size_t i = 0; i < n; ++i) {
    const double ms = f[i];
    const float x = p1.x - float(n - i) * bar;
    const ImVec4 c = ms > budget ? kRed : ms > budget * 0.8 ? kAmber : kGreen;
    dl->AddRectFilled({x, y_of(ms)}, {x + std::max(1.0f, bar - 0.5f), p1.y}, ImGui::GetColorU32(c));
  }
  // 예산 선
  const float by = y_of(budget);
  dl->AddLine({p0.x, by}, {p1.x, by}, ImGui::GetColorU32(kAmber), 1.5f);
  char label[64];
  std::snprintf(label, sizeof(label), "%s %.1f ms", tr("예산"), budget);
  dl->AddText({p0.x + 4.0f, by - ImGui::GetTextLineHeight() - 1.0f}, ImGui::GetColorU32(kAmber), label);
  outline(dl, p0, p1, ImGui::GetColorU32(ImGuiCol_Border));
  if (hovered && n > 0) {
    const float mx = ImGui::GetIO().MousePos.x;
    const long back = long((p1.x - mx) / bar);
    if (back >= 0 && size_t(back) < n) {
      const size_t i = n - 1 - size_t(back);
      ImGui::SetTooltip("%.2f ms (%.0f fps)%s", f[i], f[i] > 0 ? 1000.0 / f[i] : 0.0,
                        f[i] > budget ? tr(" · 예산을 넘음") : "");
    }
  }
}

void EditorUi::draw_perf() {
  const double budget = ed_.frame_budget_ms();
  const FrameSummary s = summarize(ed_.frames(), budget);
  if (s.count == 0) {
    ImGui::TextDisabled("%s", tr("아직 그린 프레임이 없음"));
  } else {
    ImGui::Text("%s %.1f ms (%.0f fps) · %s %.1f ms", tr("평균"), s.avg, s.avg > 0 ? 1000.0 / s.avg : 0.0, tr("최대"), s.max);
    ImGui::SameLine();
    ImGui::TextColored(s.over ? kRed : kGreen, "· %s %zu/%zu", tr("예산을 넘은 프레임"), s.over, s.count);
  }
  draw_frame_graph(90.0f);

  // 예산과 겹침
  float b = float(budget);
  ImGui::SetNextItemWidth(90.0f);
  ImGui::InputFloat(tr("예산(ms)"), &b, 0, 0, "%.1f");
  if (ImGui::IsItemDeactivatedAfterEdit()) {
    Json a = Json::object();
    a.set("frame_budget_ms", std::clamp(double(b), 1.0, 1000.0));
    run("settings.set", a);
  }
  for (int fps : {30, 60, 120}) {
    ImGui::SameLine();
    const std::string l = std::to_string(fps) + " fps";
    if (ImGui::SmallButton(l.c_str())) {
      Json a = Json::object();
      a.set("frame_budget_ms", std::round(1000.0 / fps * 10.0) / 10.0);
      run("settings.set", a);
    }
  }
  bool overlay = ed_.settings().flag("stats_overlay", false);
  if (ImGui::Checkbox(tr("3D 뷰에 통계 겹쳐 보이기"), &overlay)) {
    Json a = Json::object();
    a.set("stats_overlay", overlay);
    run("settings.set", a);
  }
  if (ed_.can_uncap) {
    bool uncapped = ed_.uncapped();
    if (ImGui::Checkbox(tr("프레임 제한 풀기 (최대 FPS)"), &uncapped)) {
      Json a = Json::object();
      a.set("on", uncapped);
      run("perf.uncap", a);
    }
    ImGui::SameLine();
    ImGui::TextColored(kDim, "%.0f fps", ed_.frame_rate().fps);
  }

  // 화면 통계
  const Json st = ed_.status();
  const auto& v = ed_.view();
  if (ImGui::BeginTable("##stats", 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg)) {
    auto row = [](const char* k, const std::string& val) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextColored(kDim, "%s", k);
      ImGui::TableSetColumnIndex(1);
      ImGui::TextUnformatted(val.c_str());
    };
    row(tr("그리기 호출"), thousands(v.draw_calls));
    row(tr("정점"), thousands(v.vertices));
    row(tr("삼각형"), thousands(uint64_t(st.num("triangles", 0))));
    row(tr("노드 (그림/모두)"), thousands(v.visible_nodes) + " / " + thousands(uint64_t(st.num("nodes", 0))));
    row(tr("셰이딩한 광원 (칠함/켜짐)"), std::to_string(v.lights) + " / " + std::to_string(v.lights_total));
    row(tr("그림자 (단계/그린 수)"), v.shadow_cascades ? std::to_string(v.shadow_cascades) + " / " + std::to_string(v.shadow_draws) +
                                                          (v.shadow_from_light ? std::string(" · ") + tr("광원") : std::string())
                                                    : std::string(tr("없음")));
    row(tr("자동 묶기 (노드/그린 수)"), std::to_string(v.batched_nodes) + " / " + std::to_string(v.batch_draws));
    row(tr("광원 그림자 (광원/그린 수)"), std::to_string(v.local_shadows) + " / " + std::to_string(v.local_shadow_draws));
    row(tr("컬링 (시험/시야 밖/가려짐)"),
        ed_.settings().flag("culling", true)
            ? thousands(v.cull_tested) + " / " + thousands(v.cull_frustum) + " / " + thousands(v.cull_occluded) + " · " +
                  tr("가리개") + " " + thousands(v.cull_occluders)
            : std::string(tr("꺼짐")));
    row(tr("3D 뷰 크기"), std::to_string(v.width) + " × " + std::to_string(v.height));
    ImGui::EndTable();
  }

  draw_perf_memory();
  draw_perf_flythrough();

  // 패스마다 GPU 시간
  ImGui::SeparatorText(tr("GPU 패스 시간"));
  if (!ed_.gpu_timing()) {
    ImGui::TextDisabled("%s", tr("이 장치는 GPU 시간을 재지 못함"));
  } else if (ed_.gpu_passes().empty()) {
    ImGui::TextDisabled("%s", tr("아직 잰 값이 없음"));
  } else {
    double total = 0, top = 0.001;
    for (const auto& p : ed_.gpu_passes()) {
      total += p.ms;
      top = std::max(top, p.ms);
    }
    if (ImGui::BeginTable("##gpu", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
      ImGui::TableSetupColumn("pass", ImGuiTableColumnFlags_WidthFixed, 190.0f);
      ImGui::TableSetupColumn("ms");
      for (const auto& p : ed_.gpu_passes()) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted(p.name.c_str());
        ImGui::TableSetColumnIndex(1);
        char ms[32];
        std::snprintf(ms, sizeof(ms), "%.3f ms", p.ms);
        ImGui::ProgressBar(float(p.ms / top), {-1.0f, 0.0f}, ms);
      }
      ImGui::EndTable();
    }
    ImGui::TextColored(kDim, "%s %.3f ms", tr("모두"), total);
  }

  // 플러그인마다 CPU(명령·메시지)·GPU 시간
  ImGui::SeparatorText(tr("플러그인별 시간"));
  const Json pl = ed_.run("perf.plugins", Json::object());
  if (pl.is_obj() && ImGui::BeginTable("##plugins", 4, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
    ImGui::TableSetupColumn(tr("플러그인"));
    ImGui::TableSetupColumn(tr("명령"), ImGuiTableColumnFlags_WidthFixed, 110.0f);
    ImGui::TableSetupColumn(tr("메시지"), ImGuiTableColumnFlags_WidthFixed, 110.0f);
    ImGui::TableSetupColumn("GPU", ImGuiTableColumnFlags_WidthFixed, 80.0f);
    ImGui::TableHeadersRow();
    for (const Json& r : pl["plugins"].arr()) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted(r.str("plugin").c_str());
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%.2f ms · %.0f", r.num("command_ms", 0), r.num("calls", 0));
      ImGui::TableSetColumnIndex(2);
      ImGui::Text("%.2f ms · %.0f", r.num("message_ms", 0), r.num("messages", 0));
      ImGui::TableSetColumnIndex(3);
      ImGui::Text("%.3f ms", r.num("gpu_ms", 0));
    }
    ImGui::EndTable();
  }
  if (ImGui::SmallButton(tr("누적 0으로"))) {
    Json a = Json::object();
    a.set("reset", true);
    ed_.run("perf.plugins", a);
  }
}

// 메모리와 예산 (424): GPU 메모리 막대 둘(재질 그림, 메시)과 예산, 메시 에셋, 메모리가 큰 셀
void EditorUi::draw_perf_memory() {
  ImGui::SeparatorText(tr("메모리와 예산"));
  Json a = Json::object();
  a.set("limit", 5.0);
  const Json m = ed_.run("perf.memory", a);
  if (!m.is_obj()) return;
  auto bar = [this](const char* label, const Json& part, double budget_mb, const char* key) {
    const double used = part.num("mb", 0);
    const float frac = budget_mb > 0 ? float(std::min(1.0, used / budget_mb)) : 0.0f;
    char text[96];
    std::snprintf(text, sizeof(text), "%.1f / %.0f MB", used, budget_mb);
    ImGui::TextColored(kDim, "%s", label);
    ImGui::SameLine(150.0f);
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, used > budget_mb ? kRed : used > budget_mb * 0.8 ? kAmber : kGreen);
    ImGui::SetNextItemWidth(-80.0f);
    ImGui::ProgressBar(frac, {-80.0f, 0.0f}, text);
    ImGui::PopStyleColor();
    ImGui::SameLine();
    float b = float(budget_mb);
    ImGui::SetNextItemWidth(70.0f);
    ImGui::PushID(key);
    ImGui::InputFloat("##budget", &b, 0, 0, "%.0f");
    if (ImGui::IsItemDeactivatedAfterEdit()) {
      Json s = Json::object();
      s.set(key, std::clamp(double(b), 1.0, 1000000.0));
      run("settings.set", s);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("예산(MB)"));
    ImGui::PopID();
  };
  const Json& g = m["gpu"];
  const Json& b = m["budgets"];
  bar(tr("재질 그림"), g["textures"], b.num("textures_mb", 512), "memory_budget_textures_mb");
  bar(tr("메시 (노드·도시·합친 것)"), g["geometry"], b.num("geometry_mb", 512), "memory_budget_geometry_mb");
  ImGui::TextColored(kDim, "%s %.0f · %s %.1f MB · %s %.1f MB · %s %.1f MB", tr("그림 수"), g["textures"].num("count", 0),
                     tr("노드 메시"), g["meshes"].num("mb", 0), tr("도시"), g["city"].num("mb", 0), tr("합친 메시"),
                     g["hlod"].num("mb", 0));
  ImGui::TextColored(kDim, "%s %.1f MB", tr("장치에 잡힌 모두"), g["device"].num("mb", 0));
  ImGui::TextColored(kDim, "%s %.0f · %.1f MB (CPU)", tr("메시 에셋"), m["mesh_assets"].num("count", 0), m["mesh_assets"].num("mb", 0));
  bool warn = ed_.settings().flag("budget_warn", true);
  if (ImGui::Checkbox(tr("예산을 넘으면 알리기"), &warn)) {
    Json s = Json::object();
    s.set("budget_warn", warn);
    run("settings.set", s);
  }
  const Json& cells = m["cells"];
  if (cells.size() == 0) return;
  ImGui::TextColored(m.num("cells_over", 0) > 0 ? kRed : kDim, "%s %.0f · %s %.0f · %s %.1f MB", tr("내용 있는 셀"),
                     m.num("cells_total", 0), tr("예산 넘음"), m.num("cells_over", 0), tr("모두"), m.num("cells_mb", 0));
  if (ImGui::BeginTable("##memcells", 4, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
    ImGui::TableSetupColumn(tr("셀"));
    ImGui::TableSetupColumn(tr("삼각형"));
    ImGui::TableSetupColumn("MB");
    ImGui::TableSetupColumn(tr("노드"));
    ImGui::TableHeadersRow();
    for (const Json& c : cells.arr()) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      const bool over = c.flag("over_budget", false);
      const std::string key = std::to_string(int64_t(c["cell"][0].as_num())) + ", " + std::to_string(int64_t(c["cell"][1].as_num()));
      ImGui::TextColored(over ? kRed : ImGui::GetStyleColorVec4(ImGuiCol_Text), "%s%s", key.c_str(), over ? " !" : "");
      ImGui::TableSetColumnIndex(1);
      ImGui::TextUnformatted(thousands(uint64_t(c.num("triangles", 0))).c_str());
      ImGui::TableSetColumnIndex(2);
      ImGui::Text("%.1f", c.num("mb", 0));
      ImGui::TableSetColumnIndex(3);
      ImGui::Text("%.0f", c.num("nodes", 0));
    }
    ImGui::EndTable();
  }
}

// 비행 기록 (430): 길과 시간을 골라 시작, 도는 동안 진행 막대와 멈춤, 끝나면 결과 한 줄
void EditorUi::draw_perf_flythrough() {
  if (!ed_.kernel().commands().has("perf.flythrough.start")) return;
  ImGui::SeparatorText(tr("비행 기록"));
  const Json st = ed_.run("perf.flythrough.result", Json::object());
  if (st.flag("running", false)) {
    ImGui::ProgressBar(float(st.num("progress", 0)), {-90.0f, 0.0f});
    ImGui::SameLine();
    if (ImGui::Button(tr("멈춤"))) run("perf.flythrough.stop", Json::object());
  } else {
    static const char* kPaths[] = {"bookmarks", "orbit"};
    ImGui::SetNextItemWidth(130.0f);
    const char* names[] = {tr("책갈피 순서"), tr("한 바퀴")};
    ImGui::Combo("##flypath", &fly_path_, names, 2);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(80.0f);
    ImGui::InputFloat(tr("초"), &fly_seconds_, 0, 0, "%.0f");
    fly_seconds_ = std::clamp(fly_seconds_, 1.0f, 3600.0f);
    ImGui::SameLine();
    if (ImGui::Button(tr("시작"))) {
      Json a = Json::object();
      a.set("path", std::string(kPaths[std::clamp(fly_path_, 0, 1)]));
      a.set("seconds", double(fly_seconds_));
      run("perf.flythrough.start", a);
    }
  }
  const Json& r = st["result"];
  if (r.is_obj()) {
    ImGui::TextColored(r.num("over", 0) > 0 ? kAmber : kGreen, "%s %.0f · %s %.1f ms (%.0f fps) · 95%% %.1f · %s %.1f ms",
                       tr("프레임"), r.num("frames", 0), tr("평균"), r.num("avg_ms", 0), r.num("fps", 0), r.num("p95_ms", 0),
                       tr("최대"), r.num("max_ms", 0));
    ImGui::TextColored(kDim, "%s %.0f · %s %.0f → %.0f MB (%s %.0f)", tr("예산을 넘은 프레임"), r.num("over", 0), tr("메모리"),
                       r.num("memory_start_mb", 0), r.num("memory_end_mb", 0), tr("최대"), r.num("memory_peak_mb", 0));
  }
}

// ---------------------------------------------------------------- 셰이더

void EditorUi::select_shader(const std::string& name) {
  shader_sel_ = name;
  shader_buf_.clear();
  shader_buf_rev_ = ~uint64_t(0);
  shader_dirty_ = false;
}

void EditorUi::draw_shaders() {
  editor::ShaderLive& live = ed_.shaders();
  const auto list = live.list();
  if (list.empty()) {
    ImGui::TextDisabled("%s", tr("등록된 셰이더가 없음"));
    return;
  }
  ImGui::TextColored(kDim, "%s: %s", tr("컴파일"),
                     live.compiler().empty() ? tr("WGSL 그대로 (웹)") : live.compiler().c_str());
  if (shader_sel_.empty() || !live.has(shader_sel_)) select_shader(list.front().name);
  for (const auto& s : list) {
    ImGui::PushID(s.name.c_str());
    if (ImGui::Selectable(s.name.c_str(), shader_sel_ == s.name, 0, {120.0f, 0})) select_shader(s.name);
    ImGui::SameLine();
    const char* label = s.status == "error"    ? tr("오류")
                        : s.status == "ok"       ? tr("고친 판")
                        : s.status == "checking" ? tr("검사 중")
                                                 : tr("빌드 판");
    ImGui::TextColored(status_color(s.status), "%s", label);
    if (s.status == "error") {
      ImGui::SameLine();
      if (s.line) ImGui::TextColored(kRed, "%u%s: %s", s.line, tr("줄"), s.error.c_str());
      else ImGui::TextColored(kRed, "%s", s.error.c_str());
    }
    ImGui::PopID();
  }
  ImGui::Separator();
  const editor::ShaderState st = live.state(shader_sel_);
  // 바깥에서 파일을 고쳐 다시 읽었으면(판이 바뀌면) 고치는 중이 아닐 때 새 원문을 읽는다
  if (!shader_dirty_ && shader_buf_rev_ != st.revision) {
    shader_buf_ = live.source(shader_sel_);
    shader_buf_rev_ = st.revision;
  }
  if (!st.path.empty()) {
    ImGui::TextColored(kDim, "%s", st.path.c_str());
    help_marker(tr("이 파일을 다른 편집기로 고쳐도 저장하면 바로 다시 불러온다"));
  } else {
    ImGui::TextColored(kAmber, "%s", tr("작업 폴더가 없어 고친 셰이더를 둘 곳이 없음"));
  }
  const bool can_write = !st.path.empty();
  ImGui::BeginDisabled(!can_write);
  if (ImGui::Button(tr("저장하고 다시 불러오기"))) {
    Json a = Json::object();
    a.set("name", shader_sel_);
    a.set("source", shader_buf_);
    run("shader.write", a);
    shader_dirty_ = false;
    shader_buf_rev_ = ed_.shaders().revision(shader_sel_);
  }
  ImGui::SameLine();
  if (ImGui::Button(tr("파일에서 다시 읽기"))) {
    Json a = Json::object();
    a.set("name", shader_sel_);
    run("shader.reload", a);
    shader_dirty_ = false;
    shader_buf_rev_ = ~uint64_t(0);
  }
  ImGui::SameLine();
  if (!st.file) {
    if (ImGui::Button(tr("고칠 파일 만들기"))) {
      Json a = Json::object();
      a.set("name", shader_sel_);
      run("shader.edit", a);
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
      ImGui::SetTooltip("%s", tr("빌드 판을 작업 폴더에 복사해 다른 편집기로 고친다 (shader.edit)"));
    ImGui::SameLine();
  }
  ImGui::BeginDisabled(!st.file);
  if (ImGui::Button(tr("빌드 판으로 되돌리기"))) {
    Json a = Json::object();
    a.set("name", shader_sel_);
    run("shader.revert", a);
    shader_dirty_ = false;
    shader_buf_rev_ = ~uint64_t(0);
  }
  ImGui::EndDisabled();
  ImGui::EndDisabled();
  if (shader_dirty_) {
    ImGui::SameLine();
    ImGui::TextColored(kAmber, "%s", tr("저장 안 됨"));
  }
  if (st.status == "error") {
    if (st.line) ImGui::TextColored(kRed, "%u%s %u%s: %s", st.line, tr("줄"), st.column, tr("칸"), st.error.c_str());
    else ImGui::TextColored(kRed, "%s", st.error.c_str());
  }
  const ImVec2 size{-1.0f, std::max(120.0f, ImGui::GetContentRegionAvail().y)};
  if (ImGui::InputTextMultiline("##shader_src", shader_buf_.data(), shader_buf_.capacity() + 1, size,
                                ImGuiInputTextFlags_CallbackResize | ImGuiInputTextFlags_AllowTabInput, resize_cb,
                                &shader_buf_))
    shader_dirty_ = true;
}

// ---------------------------------------------------------------- 3D 뷰 겹침

void EditorUi::draw_view_overlay() {
  if (view_.w < 40 || view_.h < 40) return;
  // 셰이더 오류 띠: 누르면 셰이더 패널로
  for (const auto& s : ed_.shaders().list()) {
    if (s.status != "error") continue;
    std::string text = std::string(tr("셰이더")) + " " + s.name + " " + tr("오류");
    if (s.line) text += " (" + std::to_string(s.line) + tr("줄") + ")";
    text += ": " + s.error;
    ImGui::SetNextWindowPos({view_.x + view_.w * 0.5f, view_.y + 36.0f}, ImGuiCond_Always, {0.5f, 0.0f});
    ImGui::SetNextWindowBgAlpha(0.94f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4{0.35f, 0.08f, 0.08f, 0.94f});
    if (ImGui::Begin("##shader_error", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav)) {
      ImGui::PushTextWrapPos(std::min(640.0f, view_.w - 40.0f));
      ImGui::TextColored({1.0f, 0.85f, 0.85f, 1.0f}, "%s", text.c_str());
      ImGui::TextColored(kDim, "%s", tr("앞의 판으로 그리는 중. 눌러서 고치기"));
      ImGui::PopTextWrapPos();
      if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        select_shader(s.name);
        show_panel("shaders", true);
        focus_panel("shaders");
      }
    }
    ImGui::End();
    ImGui::PopStyleColor();
    break;  // 하나만
  }
  if (!ed_.settings().flag("stats_overlay", false)) return;
  const auto& v = ed_.view();
  const Json st = ed_.status();
  const FrameSummary s = summarize(ed_.frames(), ed_.frame_budget_ms());
  char line1[96], line2[128], line3[96];
  std::snprintf(line1, sizeof(line1), "%.1f ms · %.0f fps", s.avg, s.avg > 0 ? 1000.0 / s.avg : 0.0);
  std::snprintf(line2, sizeof(line2), "%s %s · %s %s", tr("그리기"), thousands(v.draw_calls).c_str(), tr("삼각형"),
                thousands(uint64_t(st.num("triangles", 0))).c_str());
  std::snprintf(line3, sizeof(line3), "%s %s/%s", tr("노드"), thousands(v.visible_nodes).c_str(),
                thousands(uint64_t(st.num("nodes", 0))).c_str());
  overlay_lines_ = {line1, line2, line3};
  float w = 0;
  for (auto& l : overlay_lines_) w = std::max(w, ImGui::CalcTextSize(l.c_str()).x);
  const float lh = ImGui::GetTextLineHeightWithSpacing();
  const ImVec2 p0{view_.x + view_.w - w - 22.0f, view_.y + 10.0f};
  const ImVec2 p1{view_.x + view_.w - 10.0f, p0.y + lh * 3.0f + 8.0f};
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  dl->AddRectFilled(p0, p1, IM_COL32(15, 18, 24, 200), 4.0f);
  const ImU32 over = ImGui::GetColorU32(s.last > ed_.frame_budget_ms() ? kRed : kGreen);
  for (size_t i = 0; i < overlay_lines_.size(); ++i)
    dl->AddText({p0.x + 6.0f, p0.y + 4.0f + lh * float(i)}, i == 0 ? over : IM_COL32(230, 232, 238, 255),
                overlay_lines_[i].c_str());
}

}  // namespace prism::ui
