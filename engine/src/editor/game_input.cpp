// 게임 입력. 규칙은 prism/editor/game_input.hpp 머리말에 있다.
#include "prism/editor/game_input.hpp"

#include <algorithm>
#include <cmath>

namespace prism::editor {
namespace {
using city::Json;
constexpr double kDead = 0.15;  // 패드 축의 헛놀이
constexpr double kPress = 0.5;  // 이 넘으면 눌린 것
bool good_name(const std::string& n) {
  if (n.empty() || n.size() > 40) return false;
  return std::all_of(n.begin(), n.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}
}  // namespace

GameInput::GameInput() {
  std::string e;
  set_actions(default_actions(), &e);
}

Json GameInput::default_actions() {
  return Json::parse(R"J({
    "forward":["KeyW","ArrowUp","PadAxis1-","Pad12"],"back":["KeyS","ArrowDown","PadAxis1+","Pad13"],
    "left":["KeyA","ArrowLeft","PadAxis0-","Pad14"],"right":["KeyD","ArrowRight","PadAxis0+","Pad15"],
    "jump":["Space","Pad0"],"run":["ShiftLeft","ShiftRight","Pad10"],"use":["KeyE","Pad2"],"fire":["Mouse0","Pad7"],
    "look-left":["PadAxis2-"],"look-right":["PadAxis2+"],"look-up":["PadAxis3-"],"look-down":["PadAxis3+"]})J");
}

bool GameInput::set_actions(const Json& table, std::string* error) {
  if (!table.is_obj() || table.obj().size() > 128) {
    *error = "동작 표는 {이름: [키, …]} 이고 128개까지";
    return false;
  }
  std::vector<Bound> next;
  for (const auto& [name, keys] : table.obj()) {
    if (!good_name(name)) {
      *error = "동작 이름은 소문자·숫자·- 1~40자: " + name;
      return false;
    }
    if (!keys.is_arr() || keys.size() > 16) {
      *error = "키는 16개까지의 배열: " + name;
      return false;
    }
    Bound b;
    b.name = name;
    for (const Json& k : keys.arr()) {
      if (!k.is_str() || k.as_str().empty() || k.as_str().size() > 32) {
        *error = "키 이름이 맞지 않음: " + name;
        return false;
      }
      b.keys.push_back(k.as_str());
    }
    next.push_back(std::move(b));
  }
  actions_ = table;
  bound_ = std::move(next);
  return true;
}

void GameInput::set_value(const std::string& code, double v) {
  double& old = down_[code];
  if (old == v) return;
  old = v;
  for (Bound& b : bound_) {
    if (std::find(b.keys.begin(), b.keys.end(), code) == b.keys.end()) continue;
    double now = 0;
    for (const std::string& k : b.keys)
      if (auto it = down_.find(k); it != down_.end()) now = std::max(now, it->second);
    if (now >= kPress && b.value < kPress) b.pressed = true;
    if (now < kPress && b.value >= kPress) b.released = true;
    b.value = now;
  }
}

void GameInput::key(std::string_view code, bool down) {
  if (!code.empty() && code.size() <= 32) set_value(std::string(code), down ? 1 : 0);
}
void GameInput::mouse_button(int button, bool down) {
  if (button >= 0 && button < 8) set_value("Mouse" + std::to_string(button), down ? 1 : 0);
}
void GameInput::mouse_move(double dx, double dy) {
  if (!std::isfinite(dx) || !std::isfinite(dy)) return;
  dx_ += dx;
  dy_ += dy;
}
void GameInput::wheel(double dy) {
  if (std::isfinite(dy)) wheel_ += dy;
}
void GameInput::pad_button(int button, double value) {
  if (button >= 0 && button < 32 && std::isfinite(value)) set_value("Pad" + std::to_string(button), std::clamp(value, 0.0, 1.0));
}
void GameInput::pad_axis(int axis, double value) {
  if (axis < 0 || axis >= 8 || !std::isfinite(value)) return;
  const double m = std::clamp((std::abs(value) - kDead) / (1 - kDead), 0.0, 1.0);
  const std::string n = "PadAxis" + std::to_string(axis);
  set_value(n + "-", value < 0 ? m : 0);
  set_value(n + "+", value > 0 ? m : 0);
}

void GameInput::release_all() {
  std::vector<std::string> held;
  for (const auto& [k, v] : down_)
    if (v > 0) held.push_back(k);
  for (const std::string& k : held) set_value(k, 0);
}

int GameInput::action_id(std::string_view name) const {
  for (size_t i = 0; i < bound_.size(); ++i)
    if (bound_[i].name == name) return int(i);
  return -1;
}
GameInput::Action GameInput::action(int id) const {
  if (id < 0 || size_t(id) >= bound_.size()) return {};
  const Bound& b = bound_[size_t(id)];
  return {b.value, b.pressed, b.released};
}

void GameInput::end_frame() {
  for (Bound& b : bound_) b.pressed = b.released = false;
  dx_ = dy_ = wheel_ = 0;
}
void GameInput::reset() {
  down_.clear();
  for (Bound& b : bound_) b.value = 0;
  end_frame();
  want_lock_ = false;
}

}  // namespace prism::editor
