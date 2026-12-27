// 리눅스: 실행 파일 옆의 prism_webview.so를 열어 2D 화면을 띄운다. WebKitGTK가 없는 컴퓨터에서는 이유를 알리고 3D만 보인다.
#include <dlfcn.h>

#include <SDL3/SDL.h>

#include "webview_overlay.hpp"

namespace prism::app {

std::unique_ptr<WebviewOverlay> WebviewOverlay::create(void* window, const std::string& root, UiBridge& bridge, std::string* why, bool unseen) {
  using Create = WebviewOverlay* (*)(void*, const std::string*, UiBridge*, std::string*, bool);
  static std::string load_error;
  static const Create make = [] {
    const char* base = SDL_GetBasePath();
    void* lib = dlopen((std::string(base ? base : "./") + "prism_webview.so").c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!lib) {
      const char* e = dlerror();
      load_error = std::string("2D 화면에 WebKitGTK 4.1이 필요함 (예: sudo apt install libwebkit2gtk-4.1-0): ") + (e ? e : "?");
      return Create(nullptr);
    }
    return reinterpret_cast<Create>(dlsym(lib, "prism_webview_create"));
  }();
  std::string reason = load_error;
  WebviewOverlay* o = make ? make(window, &root, &bridge, &reason, unseen) : nullptr;
  if (!o && why) *why = reason;
  return std::unique_ptr<WebviewOverlay>(o);
}

}  // namespace prism::app
