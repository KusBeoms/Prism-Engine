// 3D 창 위에 겹치는 운영체제 웹뷰 (빌드한 앱의 2D 화면).
// 배경이 투명해서 페이지가 그리지 않은 곳에는 아래 3D 화면이 보인다. 마우스는 UiBridge::hit이 참인 곳(단추 등)만
// 웹뷰가 받고, 나머지는 3D 창이 받는다.
// 맥 WKWebView, 윈도우 WebView2, 리눅스 WebKitGTK(X11·XWayland). 운영체제에 웹뷰가 없으면 create가 nullptr과 이유를 준다.
#pragma once
#include <memory>
#include <string>

#include "ui_bridge.hpp"

namespace prism::app {

class WebviewOverlay {
public:
  virtual ~WebviewOverlay() = default;
  /** 웹뷰가 자기 자료(캐시 등)를 둘 폴더. 첫 create 전에 정한다. 비면 운영체제 기본 자리 (윈도우·리눅스) */
  static inline std::string data_dir;
  /** 페이지에서 JS 식을 돌린다 (엔진 → 페이지 메시지) */
  virtual void eval(const std::string& js) = 0;
  /** 화면 폴더 안 파일(절대 경로)을 띄운다. 폴더 밖 파일은 읽지 못한다 */
  virtual void navigate(const std::string& file) = 0;
  /** 웹뷰를 보이거나 숨긴다 (숨기면 마우스도 모두 3D 화면이 받는다) */
  virtual void set_visible(bool visible) = 0;
  /** 프레임마다 한 번. 창을 따라다니고 웹뷰의 사건을 돌린다 (맥은 할 일이 없다) */
  virtual void tick() {}

  /** sdl_window: SDL_Window*. root_dir: 화면 폴더(절대 경로). 페이지는 이 폴더 안 파일만 읽을 수 있다.
      Vulkan 표면을 만든 뒤에 부른다(웹뷰가 3D 화면 위에 놓여야 한다). bridge는 오버레이보다 오래 산다.
      만든 뒤에는 숨어 있다: navigate와 set_visible(true)로 화면을 띄운다.
      unseen: 그림 없이 일만 하는 페이지(온라인 연결). 리눅스에서는 화면 밖에 두어 합성기가 없어도 된다 */
  static std::unique_ptr<WebviewOverlay> create(void* sdl_window, const std::string& root_dir, UiBridge& bridge,
                                                std::string* why, bool unseen = false);
};

}  // namespace prism::app
