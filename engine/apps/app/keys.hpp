// 키 이름표: SDL 스캔코드 ⇄ 웹 KeyboardEvent.code (게임 입력 prism/editor/game_input.hpp가 쓰는 이름).
// 자판 배열과 상관없이 자리로 정해지므로 WASD가 어느 자판에서도 같은 자리다.
#pragma once

#include <SDL3/SDL.h>

#include <string>
#include <string_view>

namespace prism::app {

struct KeyName {
  SDL_Scancode scan;
  const char* code;
};

inline constexpr KeyName kKeyNames[] = {
    {SDL_SCANCODE_SPACE, "Space"}, {SDL_SCANCODE_RETURN, "Enter"}, {SDL_SCANCODE_ESCAPE, "Escape"},
    {SDL_SCANCODE_BACKSPACE, "Backspace"}, {SDL_SCANCODE_TAB, "Tab"}, {SDL_SCANCODE_LSHIFT, "ShiftLeft"},
    {SDL_SCANCODE_RSHIFT, "ShiftRight"}, {SDL_SCANCODE_LCTRL, "ControlLeft"}, {SDL_SCANCODE_RCTRL, "ControlRight"},
    {SDL_SCANCODE_LALT, "AltLeft"}, {SDL_SCANCODE_RALT, "AltRight"}, {SDL_SCANCODE_LGUI, "MetaLeft"},
    {SDL_SCANCODE_RGUI, "MetaRight"}, {SDL_SCANCODE_UP, "ArrowUp"}, {SDL_SCANCODE_DOWN, "ArrowDown"},
    {SDL_SCANCODE_LEFT, "ArrowLeft"}, {SDL_SCANCODE_RIGHT, "ArrowRight"}, {SDL_SCANCODE_HOME, "Home"},
    {SDL_SCANCODE_END, "End"}, {SDL_SCANCODE_PAGEUP, "PageUp"}, {SDL_SCANCODE_PAGEDOWN, "PageDown"},
    {SDL_SCANCODE_INSERT, "Insert"}, {SDL_SCANCODE_DELETE, "Delete"}, {SDL_SCANCODE_CAPSLOCK, "CapsLock"},
    {SDL_SCANCODE_MINUS, "Minus"}, {SDL_SCANCODE_EQUALS, "Equal"}, {SDL_SCANCODE_LEFTBRACKET, "BracketLeft"},
    {SDL_SCANCODE_RIGHTBRACKET, "BracketRight"}, {SDL_SCANCODE_BACKSLASH, "Backslash"}, {SDL_SCANCODE_SEMICOLON, "Semicolon"},
    {SDL_SCANCODE_APOSTROPHE, "Quote"}, {SDL_SCANCODE_GRAVE, "Backquote"}, {SDL_SCANCODE_COMMA, "Comma"},
    {SDL_SCANCODE_PERIOD, "Period"}, {SDL_SCANCODE_SLASH, "Slash"}, {SDL_SCANCODE_KP_ENTER, "NumpadEnter"},
    {SDL_SCANCODE_KP_PLUS, "NumpadAdd"}, {SDL_SCANCODE_KP_MINUS, "NumpadSubtract"}, {SDL_SCANCODE_KP_MULTIPLY, "NumpadMultiply"},
    {SDL_SCANCODE_KP_DIVIDE, "NumpadDivide"}, {SDL_SCANCODE_KP_PERIOD, "NumpadDecimal"}, {SDL_SCANCODE_KP_0, "Numpad0"},
};

/** 웹 이름. 모르는 키는 빈 글 */
inline std::string key_code(SDL_Scancode s) {
  if (s >= SDL_SCANCODE_A && s <= SDL_SCANCODE_Z) return std::string("Key") + char('A' + (s - SDL_SCANCODE_A));
  if (s >= SDL_SCANCODE_1 && s <= SDL_SCANCODE_9) return std::string("Digit") + char('1' + (s - SDL_SCANCODE_1));
  if (s == SDL_SCANCODE_0) return "Digit0";
  if (s >= SDL_SCANCODE_F1 && s <= SDL_SCANCODE_F12) return "F" + std::to_string(1 + (s - SDL_SCANCODE_F1));
  if (s >= SDL_SCANCODE_KP_1 && s <= SDL_SCANCODE_KP_9) return std::string("Numpad") + char('1' + (s - SDL_SCANCODE_KP_1));
  for (const KeyName& k : kKeyNames)
    if (k.scan == s) return k.code;
  return {};
}

/** 2D 화면(웹뷰)이 넘긴 이름을 스캔코드로. 모르면 SDL_SCANCODE_UNKNOWN */
inline SDL_Scancode key_scan(std::string_view code) {
  for (int s = 1; s < SDL_SCANCODE_COUNT; ++s)
    if (key_code(SDL_Scancode(s)) == code) return SDL_Scancode(s);
  return SDL_SCANCODE_UNKNOWN;
}

}  // namespace prism::app
