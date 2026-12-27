// 게임 입력. 규칙은 prism/editor/game_input.hpp 머리말에 있다.
#include "prism/editor/game_input.hpp"

#include "prism/editor/input_defaults.hpp"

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
  return Json::parse(kDefaultActions);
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
    Bound b;
    b.name = name;
    if (!read_keys(keys, &b.keys)) {
      *error = "키는 이름 16개까지의 배열: " + name;
      return false;
    }
    next.push_back(std::move(b));
  }
  actions_ = table;
  bound_ = std::move(next);
  return true;
}

bool GameInput::read_keys(const Json& keys, std::vector<std::string>* out) {
  if (!keys.is_arr() || keys.size() > 16) return false;
  for (const Json& k : keys.arr()) {
    if (!k.is_str() || k.as_str().empty() || k.as_str().size() > 32) return false;
    out->push_back(k.as_str());
  }
  return true;
}
bool GameInput::bind(int id, const Json& keys, std::string* error) {
  std::vector<std::string> next;
  if (id < 0 || size_t(id) >= bound_.size() || !read_keys(keys, &next)) {
    *error = "키는 이름 16개까지의 배열";
    return false;
  }
  Bound& b = bound_[size_t(id)];
  b.keys = std::move(next);
  refresh(b, false);  // 누르고 있던 키로 바꿔도 새로 누른 것은 아니다
  return true;
}
const std::vector<std::string>* GameInput::keys(int id) const { return id < 0 || size_t(id) >= bound_.size() ? nullptr : &bound_[size_t(id)].keys; }

void GameInput::refresh(Bound& b, bool edges) {
  std::array<double, kPads + 1> v{};
  for (size_t source = 0; source < down_.size(); ++source) {
    double top = 0;
    for (const std::string& k : b.keys)
      if (auto it = down_[source].find(k); it != down_[source].end()) top = std::max(top, it->second);
    v[0] = std::max(v[0], top);
    const size_t player = source ? source : size_t(keyboard_);
    if (player) v[player] = std::max(v[player], top);
  }
  for (size_t p = 1; p < v.size(); ++p) {
    v[p] = std::max(v[p], b.touch[p]);
    v[0] = std::max(v[0], v[p]);
  }
  for (size_t p = 0; p < v.size(); ++p) {
    Action& a = b.now[p];
    if (edges && v[p] >= kPress && a.value < kPress) a.pressed = true;
    if (edges && v[p] < kPress && a.value >= kPress) a.released = true;
    a.value = v[p];
  }
}
void GameInput::set_keyboard_player(int player) {
  keyboard_ = std::clamp(player, 0, kPads);
  for (Bound& b : bound_) refresh(b, false);
}

void GameInput::set_value(int source, const std::string& code, double v) {
  double& old = down_[size_t(source)][code];
  if (old == v) return;
  if (v >= kPress && old < kPress && last_.empty()) last_ = code;
  old = v;
  for (Bound& b : bound_)
    if (std::find(b.keys.begin(), b.keys.end(), code) != b.keys.end()) refresh(b, true);
}
void GameInput::release(int source) {
  for (auto& [k, v] : down_[size_t(source)])
    if (v > 0) set_value(source, k, 0);
}

void GameInput::key(std::string_view code, bool down) {
  if (!code.empty() && code.size() <= 32) set_value(0, std::string(code), down ? 1 : 0);
}
void GameInput::mouse_button(int button, bool down) {
  if (button >= 0 && button < 8) set_value(0, "Mouse" + std::to_string(button), down ? 1 : 0);
}
void GameInput::mouse_move(double dx, double dy) {
  if (!std::isfinite(dx) || !std::isfinite(dy)) return;
  dx_ += dx;
  dy_ += dy;
}
void GameInput::wheel(double dy) {
  if (std::isfinite(dy)) wheel_ += dy;
}
void GameInput::pad_connected(int pad, bool on) {
  if (pad < 0 || pad >= kPads) return;
  if (!on) release(pad + 1);
  pads_ = on ? pads_ | 1u << pad : pads_ & ~(1u << pad);
}
void GameInput::pad_button(int button, double value, int pad) {
  if (button < 0 || button >= 32 || pad < 0 || pad >= kPads || !std::isfinite(value)) return;
  pads_ |= 1u << pad;
  set_value(pad + 1, "Pad" + std::to_string(button), std::clamp(value, 0.0, 1.0));
}
void GameInput::pad_axis(int axis, double value, int pad) {
  if (axis < 0 || axis >= 8 || pad < 0 || pad >= kPads || !std::isfinite(value)) return;
  pads_ |= 1u << pad;
  const double m = std::clamp((std::abs(value) - kDead) / (1 - kDead), 0.0, 1.0);
  const std::string n = "PadAxis" + std::to_string(axis);
  set_value(pad + 1, n + "-", value < 0 ? m : 0);
  set_value(pad + 1, n + "+", value > 0 ? m : 0);
}

void GameInput::touch(std::string_view action, double value, int player) {
  const int id = action_id(action);
  if (id < 0 || player < 1 || player > kPads || !std::isfinite(value)) return;
  Bound& b = bound_[size_t(id)];
  b.touch[size_t(player)] = std::clamp(value, 0.0, 1.0);
  refresh(b, true);
}

void GameInput::rumble(int player, double strong, double weak, double seconds) {
  auto part = [](double v) { return std::isfinite(v) ? std::clamp(v, 0.0, 1.0) : 0.0; };
  buzzed_ = true;
  const double s = std::isfinite(seconds) ? std::clamp(seconds, 0.0, 5.0) : 0.0;
  for (int i = 0; i < kPads; ++i) {
    // 1번은 패드가 없어도 넣는다: 휴대폰은 기기가 떤다
    if (player ? player != i + 1 : !(pads_ >> i & 1u) && i) continue;
    std::erase_if(rumbles_, [&](const Rumble& r) { return r.pad == i; });  // 한 프레임에는 마지막 것만
    rumbles_.push_back({i, part(strong), part(weak), s});
  }
}

void GameInput::release_all() {
  for (int i = 0; i <= kPads; ++i) release(i);
  for (Bound& b : bound_)
    if (std::exchange(b.touch, {}) != decltype(b.touch){}) refresh(b, true);
}

int GameInput::action_id(std::string_view name) const {
  for (size_t i = 0; i < bound_.size(); ++i)
    if (bound_[i].name == name) return int(i);
  return -1;
}
GameInput::Action GameInput::action(int id, int player) const {
  if (id < 0 || size_t(id) >= bound_.size() || player < 0 || player > kPads) return {};
  return bound_[size_t(id)].now[size_t(player)];
}

void GameInput::end_frame() {
  for (Bound& b : bound_)
    for (Action& a : b.now) a.pressed = a.released = false;
  dx_ = dy_ = wheel_ = 0;
  last_.clear();
}
void GameInput::reset() {  // 꽂힌 패드는 그대로다
  for (Down& d : down_) d.clear();
  for (Bound& b : bound_) b.now = {}, b.touch = {};
  if (buzzed_) rumble(0, 0, 0, 0);  // 끝난 게임의 진동을 멈춘다
  buzzed_ = false;
  end_frame();
  want_lock_ = false;
  keyboard_ = 1;
}

}  // namespace prism::editor
