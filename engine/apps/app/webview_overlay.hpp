// 3D 창 위에 겹치는 운영체제 웹뷰 (빌드한 앱의 2D 화면).
// 배경이 투명해서 페이지가 그리지 않은 곳에는 아래 3D 화면이 보인다. 마우스는 UiBridge::hit이 참인 곳(단추 등)만
// 웹뷰가 받고, 나머지는 3D 창이 받는다.
// 지금은 맥(WKWebView)만 있다. 윈도(WebView2)와 리눅스(WebKitGTK)는 아직 없어서 create가 nullptr과 이유를 준다.
#pragma once
#include <memory>
#include <string>

#include "ui_bridge.hpp"

namespace prism::app {

class WebviewOverlay {
public:
  virtual ~WebviewOverlay() = default;
  /** 페이지에서 JS 식을 돌린다 (엔진 → 페이지 메시지) */
  virtual void eval(const std::string& js) = 0;

  /** sdl_window: SDL_Window*. index_html: 띄울 페이지 파일(절대 경로). 같은 폴더의 파일만 읽을 수 있다.
      Vulkan 표면을 만든 뒤에 부른다(웹뷰가 3D 화면 위에 놓여야 한다). bridge는 오버레이보다 오래 산다 */
  static std::unique_ptr<WebviewOverlay> create(void* sdl_window, const std::string& index_html, UiBridge& bridge,
                                                std::string* why);
};

}  // namespace prism::app
