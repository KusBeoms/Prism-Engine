// SDL3 이벤트 → ImGui 입력. ImGui의 SDL 백엔드 폴더를 쓰지 않고 필요한 것만 옮긴다.
// 맥에서는 Cmd를 Ctrl로 넣는다: 에디터 단축키("Ctrl+Z")가 맥에서 Cmd+Z가 되도록.
#pragma once

#include <SDL3/SDL.h>
#include <imgui.h>

#include <cfloat>

namespace prism::viewer {

inline ImGuiKey sdl_to_imgui_key(SDL_Keycode k) {
  if (k >= SDLK_A && k <= SDLK_Z) return ImGuiKey(ImGuiKey_A + int(k - SDLK_A));
  if (k >= SDLK_0 && k <= SDLK_9) return ImGuiKey(ImGuiKey_0 + int(k - SDLK_0));
  if (k >= SDLK_F1 && k <= SDLK_F12) return ImGuiKey(ImGuiKey_F1 + int(k - SDLK_F1));
  switch (k) {
    case SDLK_TAB: return ImGuiKey_Tab;
    case SDLK_LEFT: return ImGuiKey_LeftArrow;
    case SDLK_RIGHT: return ImGuiKey_RightArrow;
    case SDLK_UP: return ImGuiKey_UpArrow;
    case SDLK_DOWN: return ImGuiKey_DownArrow;
    case SDLK_PAGEUP: return ImGuiKey_PageUp;
    case SDLK_PAGEDOWN: return ImGuiKey_PageDown;
    case SDLK_HOME: return ImGuiKey_Home;
    case SDLK_END: return ImGuiKey_End;
    case SDLK_INSERT: return ImGuiKey_Insert;
    case SDLK_DELETE: return ImGuiKey_Delete;
    case SDLK_BACKSPACE: return ImGuiKey_Backspace;
    case SDLK_SPACE: return ImGuiKey_Space;
    case SDLK_RETURN: return ImGuiKey_Enter;
    case SDLK_KP_ENTER: return ImGuiKey_KeypadEnter;
    case SDLK_ESCAPE: return ImGuiKey_Escape;
    case SDLK_APOSTROPHE: return ImGuiKey_Apostrophe;
    case SDLK_COMMA: return ImGuiKey_Comma;
    case SDLK_MINUS: return ImGuiKey_Minus;
    case SDLK_PERIOD: return ImGuiKey_Period;
    case SDLK_SLASH: return ImGuiKey_Slash;
    case SDLK_SEMICOLON: return ImGuiKey_Semicolon;
    case SDLK_EQUALS: return ImGuiKey_Equal;
    case SDLK_LEFTBRACKET: return ImGuiKey_LeftBracket;
    case SDLK_BACKSLASH: return ImGuiKey_Backslash;
    case SDLK_RIGHTBRACKET: return ImGuiKey_RightBracket;
    case SDLK_GRAVE: return ImGuiKey_GraveAccent;
    case SDLK_LCTRL: return ImGuiKey_LeftCtrl;
    case SDLK_RCTRL: return ImGuiKey_RightCtrl;
    case SDLK_LSHIFT: return ImGuiKey_LeftShift;
    case SDLK_RSHIFT: return ImGuiKey_RightShift;
    case SDLK_LALT: return ImGuiKey_LeftAlt;
    case SDLK_RALT: return ImGuiKey_RightAlt;
    case SDLK_LGUI: return ImGuiKey_LeftSuper;
    case SDLK_RGUI: return ImGuiKey_RightSuper;
    default: return ImGuiKey_None;
  }
}

inline void sdl_mods_to_imgui(ImGuiIO& io, SDL_Keymod m) {
#if defined(__APPLE__)
  const bool ctrl = (m & SDL_KMOD_GUI) != 0, super = (m & SDL_KMOD_CTRL) != 0;
#else
  const bool ctrl = (m & SDL_KMOD_CTRL) != 0, super = (m & SDL_KMOD_GUI) != 0;
#endif
  io.AddKeyEvent(ImGuiMod_Ctrl, ctrl);
  io.AddKeyEvent(ImGuiMod_Shift, (m & SDL_KMOD_SHIFT) != 0);
  io.AddKeyEvent(ImGuiMod_Alt, (m & SDL_KMOD_ALT) != 0);
  io.AddKeyEvent(ImGuiMod_Super, super);
}

// 이벤트 하나를 ImGui에 넣는다. 창 좌표는 논리 픽셀 그대로 쓴다.
inline void sdl_event_to_imgui(const SDL_Event& e) {
  ImGuiIO& io = ImGui::GetIO();
  switch (e.type) {
    case SDL_EVENT_MOUSE_MOTION: io.AddMousePosEvent(e.motion.x, e.motion.y); break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
      int b = -1;
      if (e.button.button == SDL_BUTTON_LEFT) b = 0;
      else if (e.button.button == SDL_BUTTON_RIGHT) b = 1;
      else if (e.button.button == SDL_BUTTON_MIDDLE) b = 2;
      if (b >= 0) {
        io.AddMousePosEvent(e.button.x, e.button.y);
        io.AddMouseButtonEvent(b, e.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
      }
      break;
    }
    case SDL_EVENT_MOUSE_WHEEL: io.AddMouseWheelEvent(-e.wheel.x, e.wheel.y); break;
    case SDL_EVENT_TEXT_INPUT: io.AddInputCharactersUTF8(e.text.text); break;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: {
      sdl_mods_to_imgui(io, e.key.mod);
      ImGuiKey k = sdl_to_imgui_key(e.key.key);
#if defined(__APPLE__)
      if (k == ImGuiKey_LeftSuper) k = ImGuiKey_LeftCtrl;
      else if (k == ImGuiKey_RightSuper) k = ImGuiKey_RightCtrl;
      else if (k == ImGuiKey_LeftCtrl) k = ImGuiKey_LeftSuper;
      else if (k == ImGuiKey_RightCtrl) k = ImGuiKey_RightSuper;
#endif
      if (k != ImGuiKey_None) io.AddKeyEvent(k, e.type == SDL_EVENT_KEY_DOWN);
      break;
    }
    case SDL_EVENT_WINDOW_FOCUS_GAINED: io.AddFocusEvent(true); break;
    case SDL_EVENT_WINDOW_FOCUS_LOST: io.AddFocusEvent(false); break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE: io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); break;
    default: break;
  }
}

// 글자 칸에 들어가 있을 때만 SDL 글자 입력(한글 조합 포함)을 켠다
inline void sdl_sync_text_input(SDL_Window* window) {
  const bool want = ImGui::GetIO().WantTextInput;
  if (want && !SDL_TextInputActive(window)) SDL_StartTextInput(window);
  else if (!want && SDL_TextInputActive(window)) SDL_StopTextInput(window);
}

}  // namespace prism::viewer
