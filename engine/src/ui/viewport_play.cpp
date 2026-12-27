// 플레이 화면 (C3d 410·411·412): 아래 가운데 플레이 막대, 걷기·날기 1인칭 조작, 끝낼 때 남길 값을 고르는 창.
// 시뮬레이션과 남기기 규칙은 prism/editor/play.hpp와 editor_play.cpp에 있고, 여기서는 명령(play.*)만 부른다.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "prism/ui/viewport.hpp"
#include "ui_common.hpp"

namespace prism::ui {
namespace {

constexpr float kLook = 0.2f;        // 끌기 1픽셀당 도는 각(도)
constexpr double kEyeGap = 0.05;     // 1인칭 카메라의 눈-목표 거리
const ImU32 kPlayBorder = IM_COL32(255, 150, 40, 230);

}  // namespace

void Viewport::request_play_stop() {
  if (!ed_.playing() || play_ui_.asking) return;
  std::string error;
  const std::string keep = ed_.settings().str("play_keep", "ask");
  if (keep == "all" || keep == "none") {
    Json a = Json::object();
    a.set("keep", keep);
    ed_.run("play.stop", a, "editor", &error);
    return;
  }
  play_ui_.changes = ed_.play_changes();
  if (play_ui_.changes.empty()) {
    ed_.run("play.stop", Json::object(), "editor", &error);
    return;
  }
  play_ui_.pick.clear();
  for (const editor::PlayChange& c : play_ui_.changes) play_ui_.pick[c.id] = true;
  play_ui_.asking = true;
}

void Viewport::set_play_pick(NodeId id, bool keep) {
  auto it = play_ui_.pick.find(id);
  if (it != play_ui_.pick.end()) it->second = keep;
}

void Viewport::finish_play_stop(const std::string& keep) {
  play_ui_.asking = false;
  if (keep == "continue" || !ed_.playing()) return;
  Json a = Json::object();
  a.set("keep", keep);
  if (keep == "ids") {
    Json ids = Json::array();
    for (const auto& [id, on] : play_ui_.pick)
      if (on) ids.push(double(id));
    if (ids.size() == 0) a.set("keep", "none");  // 아무것도 고르지 않았으면 모두 버리기
    else a.set("ids", std::move(ids));
  }
  std::string error;
  ed_.run("play.stop", a, "editor", &error);
  if (!error.empty()) ed_.notify("error", error, "play");
}

int Viewport::split_views() const {
  const editor::PlayInfo& p = ed_.play();
  return p.active && p.mode == "game" && !p.paused && p.camera.on ? p.views : 1;
}

ViewRect Viewport::split_rect(int i) const {
  const editor::PlayRect& r = ed_.play().rects[size_t(i)];
  // 이웃한 화면의 끝이 같은 화소에 떨어지게 양 끝을 반올림한다
  const float x0 = std::round(view_.x + float(r.x) * view_.w), y0 = std::round(view_.y + float(r.y) * view_.h);
  return {x0, y0, std::max(1.0f, std::round(view_.x + float(r.x + r.w) * view_.w) - x0), std::max(1.0f, std::round(view_.y + float(r.y + r.h) * view_.h) - y0)};
}

Camera Viewport::split_camera(int i) const {
  ViewCamera c = camera_;
  if (i > 0) {
    const editor::PlayCamera& p = ed_.play().more[size_t(i - 1)];
    c.yaw = p.yaw;
    c.pitch = p.pitch;
    c.fov_deg = float(p.fov);
    c.target = p.eye + c.forward() * c.distance;
  }
  return c.camera(world_origin, split_rect(i), display_w_, display_h_);
}

void Viewport::play_frame(bool hovered) {
  ImGuiIO& io = ImGui::GetIO();
  const editor::PlayInfo& pi = ed_.play();
  const bool person = pi.mode == "walk" || pi.mode == "fly";
  const bool driving = person && !pi.paused && !play_ui_.asking;
  const double dt = double(io.DeltaTime);
  if (pi.mode == "game" && !pi.paused) {  // 카메라와 입력은 게임 스크립트가 맡는다
    look_active_ = false;
    drag_ = Drag::None;
    ed_.play_tick(dt, nullptr);
    const editor::PlayCamera& c = ed_.play().camera;
    if (!c.on) return;
    camera_.ortho = false;
    camera_.yaw = c.yaw;
    camera_.pitch = c.pitch;
    camera_.fov_deg = float(c.fov);
    camera_.distance = kEyeGap;
    camera_.target = c.eye + camera_.forward() * kEyeGap;
    return;
  }
  if (!driving) {
    // 멈췄거나 몸체만 돌릴 때는 평소처럼 카메라를 움직인다
    if (!game_mode) camera_input(hovered);
    if (!play_ui_.asking) ed_.play_tick(dt, nullptr);
    return;
  }
  look_active_ = false;
  drag_ = Drag::None;
  camera_.ortho = false;
  // 끌기로 둘러보기 (왼쪽·오른쪽 아무 단추나)
  const ImVec2 d = io.MouseDelta;
  if (hovered_view_ && (ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsMouseDown(ImGuiMouseButton_Right)) &&
      (d.x != 0 || d.y != 0)) {
    camera_.yaw = std::fmod(camera_.yaw - double(d.x * kLook) + 360.0, 360.0);
    camera_.pitch = std::clamp(camera_.pitch + double(d.y * kLook), -89.0, 89.0);
  }
  // 트랙패드 두 손가락으로도 둘러본다
  // (Shift는 달리기라 누르든 말든 같다). 잡아 둔 마우스의 움직임도 여기서 더한다
  const double px = pad_.look_x + pad_.pan_x + look_x_, py = pad_.look_y + pad_.pan_y + look_y_;
  if (px != 0 || py != 0) {
    camera_.yaw = std::fmod(camera_.yaw - px * double(kLook) + 360.0, 360.0);
    camera_.pitch = std::clamp(camera_.pitch + py * double(kLook), -89.0, 89.0);
  }
  editor::PlayInput in;
  DVec3 fwd = camera_.forward();
  if (pi.mode == "walk") fwd.y = 0;
  fwd = xf::length(fwd) > 1e-9 ? xf::normalize(fwd) : DVec3{0, 0, -1};
  DVec3 right = camera_.right();
  right.y = 0;
  right = xf::length(right) > 1e-9 ? xf::normalize(right) : DVec3{1, 0, 0};
  const bool typing = io.WantTextInput;
  DVec3 mv{0, 0, 0};
  if (!typing) {
    if (ImGui::IsKeyDown(ImGuiKey_W)) mv = mv + fwd;
    if (ImGui::IsKeyDown(ImGuiKey_S)) mv = mv - fwd;
    if (ImGui::IsKeyDown(ImGuiKey_D)) mv = mv + right;
    if (ImGui::IsKeyDown(ImGuiKey_A)) mv = mv - right;
    if (ImGui::IsKeyDown(ImGuiKey_E)) in.up += 1;
    if (ImGui::IsKeyDown(ImGuiKey_Q)) in.up -= 1;
    in.jump = ImGui::IsKeyDown(ImGuiKey_Space);
    in.run = io.KeyShift;
  }
  if (pi.mode == "fly") {
    // 날기는 바라보는 쪽 그대로: move의 y도 쓴다 → 위아래는 up으로 따로 넘기므로 앞 성분의 y를 up에 더한다
    in.up = std::clamp(in.up + mv.y, -1.0, 1.0);
    mv.y = 0;
  }
  const double len = xf::length(mv);
  in.move = len > 1.0 ? mv * (1.0 / len) : mv;
  ed_.play_tick(dt, &in);
  const DVec3 eye = ed_.play().player.eye();
  camera_.distance = kEyeGap;
  camera_.target = eye + camera_.forward() * kEyeGap;
}

void Viewport::draw_play_bar() {
  const bool playing = ed_.playing();
  ImDrawList* fg = ImGui::GetForegroundDrawList();
  if (playing) {
    const ImVec2 a{view_.x + 1, view_.y + 1}, b{view_.x + view_.w - 1, view_.y + view_.h - 1};
    uc::outline(fg, a, b, ed_.play().paused ? IM_COL32(120, 170, 255, 230) : kPlayBorder, 3.0f);
  }
  if (html_chrome) return;  // HTML 에디터의 위 띠가 플레이·멈춤·한 프레임을 그린다
  ImGui::SetNextWindowPos({view_.x + view_.w * 0.5f, view_.y + view_.h - 8}, ImGuiCond_Always, {0.5f, 1.0f});
  ImGui::SetNextWindowBgAlpha(0.82f);
  const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing;
  if (!ImGui::Begin("##playbar", nullptr, flags)) {
    ImGui::End();
    return;
  }
  std::string error;
  auto run = [&](const char* name, Json a) {
    error.clear();
    ed_.run(name, a, "editor", &error);
    if (!error.empty()) ed_.notify("error", error, "play");
  };
  if (!playing) {
    static int mode = 0;  // 0 걷기, 1 날기, 2 몸체만
    static const char* kModes[] = {"걷기", "날기", "몸체만"};
    static const char* kModeIds[] = {"walk", "fly", "none"};
    if (ImGui::Button("플레이")) {
      Json a = Json::object();
      a.set("mode", kModeIds[mode]);
      run("play.start", a);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("지금 카메라 자리에서 실행 (Alt+P)");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(80);
    ImGui::Combo("##playmode", &mode, kModes, 3);
  } else {
    const editor::PlayInfo& pi = ed_.play();
    if (ImGui::Button(pi.paused ? "계속" : "멈춤")) run("play.pause", Json::object());
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Alt+Shift+P");
    ImGui::SameLine();
    ImGui::BeginDisabled(!pi.paused);
    if (ImGui::Button("한 프레임")) run("play.step", Json::object());
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("끝")) request_play_stop();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Esc");
    ImGui::SameLine();
    ImGui::Text("%.2f초 · %llu프레임%s", pi.time, static_cast<unsigned long long>(pi.frames), pi.paused ? " · 멈춤" : "");
    if (!pi.paused && (pi.mode == "walk" || pi.mode == "fly"))
      ImGui::TextDisabled(pi.mode == "walk" ? "WASD 걷기 · 스페이스 점프 · Shift 달리기 · 끌어서 둘러보기"
                                            : "WASD 날기 · E/Q 위아래 · Shift 빠르게 · 끌어서 둘러보기");
  }
  ImGui::End();
}

void Viewport::draw_play_stop_window() {
  if (!play_ui_.asking) return;
  if (!ed_.playing()) {
    play_ui_.asking = false;
    return;
  }
  ImGui::SetNextWindowPos({view_.x + view_.w * 0.5f, view_.y + view_.h * 0.35f}, ImGuiCond_Appearing, {0.5f, 0.5f});
  ImGui::SetNextWindowSizeConstraints({320, 0}, {std::max(360.0f, view_.w * 0.8f), std::max(240.0f, view_.h * 0.8f)});
  bool open = true;
  if (!ImGui::Begin("플레이 끝: 바뀐 값을 남길까?", &open, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                                                       ImGuiWindowFlags_NoCollapse)) {
    ImGui::End();
    if (!open) finish_play_stop("continue");
    return;
  }
  ImGui::Text("플레이 중에 바뀐 것 %zu개. 남길 것을 고른다", play_ui_.changes.size());
  ImGui::TextDisabled("남기지 않은 것은 플레이 전 값으로 돌아간다. 남긴 값은 되돌리기 한 번으로 풀린다");
  ImGui::Separator();
  for (const editor::PlayChange& c : play_ui_.changes) {
    bool on = play_ui_.pick[c.id];
    std::string label = c.name.empty() ? ("#" + std::to_string(c.id)) : c.name;
    if (c.kind == "added") label += " (생김)";
    else if (c.kind == "removed") label += " (지워짐)";
    else if (!c.fields.empty()) {
      label += " (";
      for (size_t i = 0; i < c.fields.size(); ++i) label += (i ? ", " : "") + c.fields[i];
      label += ")";
    }
    if (c.by_play && c.by_edit) label += " · 시뮬레이션·고침";
    else if (c.by_play) label += " · 시뮬레이션";
    else if (c.by_edit) label += " · 고침";
    label += "##pick" + std::to_string(c.id);
    if (ImGui::Checkbox(label.c_str(), &on)) play_ui_.pick[c.id] = on;
  }
  ImGui::Separator();
  std::string choice;
  if (ImGui::Button("모두 남기기")) choice = "all";
  ImGui::SameLine();
  if (ImGui::Button("고른 것만 남기기")) choice = "ids";
  ImGui::SameLine();
  if (ImGui::Button("모두 버리기")) choice = "none";
  ImGui::SameLine();
  if (ImGui::Button("계속 플레이")) choice = "continue";
  ImGui::End();
  if (!open) choice = "continue";
  if (!choice.empty()) finish_play_stop(choice);
}

}  // namespace prism::ui
