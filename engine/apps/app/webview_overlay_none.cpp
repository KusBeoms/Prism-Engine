// 맥이 아닌 곳: 웹뷰 겹치기가 아직 없다. 앱은 3D 화면만 띄운다.
#include "webview_overlay.hpp"

namespace prism::app {

std::unique_ptr<WebviewOverlay> WebviewOverlay::create(void*, const std::string&, UiBridge&, std::string* why) {
  if (why) *why = "웹뷰 화면은 아직 macOS만 지원합니다 (윈도 WebView2, 리눅스 WebKitGTK는 다음 단계)";
  return nullptr;
}

}  // namespace prism::app
