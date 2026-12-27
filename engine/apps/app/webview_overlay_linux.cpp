// 리눅스: SDL 창 위에 투명한 WebKitGTK 창을 겹친다. 플레이어와 따로 공유 라이브러리(prism_webview.so)로 빌드해, WebKitGTK가
// 깔리지 않은 컴퓨터에서도 플레이어는 켜지고 3D 화면만 나온다 (webview_overlay_load.cpp가 dlopen으로 연다).
//
// X11에서 자식 창끼리는 투명하게 섞이지 않는다. 합성기가 최상위 창만 섞기 때문이다. 그래서 게임 창에 딸린(transient-for)
// 테두리 없는 최상위 창을 만들어 게임 창과 같은 자리에 두고, 프레임마다 따라다니게 한다. 창 관리자는 딸린 창을 게임 창
// 바로 위에만 둔다. 마우스는 입력 모양(input shape)을 UI 영역으로 줄여, 그 밖의 누름이 아래 게임 창으로 지나가게 한다.
// Wayland는 앱이 창 자리를 정할 수 없어 이 방식이 안 된다. 플레이어는 리눅스에서 X11(XWayland)을 먼저 쓴다.
// 합성기가 없으면(가벼운 창 관리자, Xvfb) 투명해지지 않으므로 띄우지 않고 이유를 돌려준다.
// 그림이 없는 페이지(온라인 연결)는 화면 밖 창(GtkOffscreenWindow)에 두므로 합성기도 창 자리도 필요 없다.
#include <gdk/gdkx.h>
#include <gtk/gtk.h>
#include <webkit2/webkit2.h>

#include <SDL3/SDL.h>

#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "webview_overlay.hpp"

namespace prism::app {
namespace {

class LinuxOverlay final : public WebviewOverlay {
public:
  LinuxOverlay(SDL_Window* game, UiBridge& bridge, bool unseen) : game_(game), bridge_(bridge), unseen_(unseen) {}
  ~LinuxOverlay() override {
    if (manager_) g_signal_handlers_disconnect_by_data(manager_, this);
    if (window_) gtk_widget_destroy(window_);
    while (gtk_events_pending()) gtk_main_iteration();
  }

  bool start(const std::string& root, std::string* why) {
    const auto xid = Window(SDL_GetNumberProperty(SDL_GetWindowProperties(game_), SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0));
    if (!xid && !unseen_) return *why = "2D 화면은 X11(또는 XWayland)에서만 겹칠 수 있음", false;
    gdk_set_allowed_backends("x11");
    if (!gtk_init_check(nullptr, nullptr)) return *why = "GTK를 시작하지 못함", false;
    GdkScreen* screen = gdk_screen_get_default();
    GdkVisual* rgba = screen ? gdk_screen_get_rgba_visual(screen) : nullptr;
    if (!unseen_ && (!rgba || !gdk_screen_is_composited(screen))) return *why = "창을 투명하게 섞는 합성기가 없음", false;

    window_ = unseen_ ? gtk_offscreen_window_new() : gtk_window_new(GTK_WINDOW_TOPLEVEL);
    if (!unseen_) {
      gtk_widget_set_visual(window_, rgba);
      gtk_widget_set_app_paintable(window_, TRUE);
      GtkWindow* w = GTK_WINDOW(window_);
      gtk_window_set_decorated(w, FALSE);
      gtk_window_set_skip_taskbar_hint(w, TRUE);
      gtk_window_set_skip_pager_hint(w, TRUE);
      gtk_window_set_type_hint(w, GDK_WINDOW_TYPE_HINT_UTILITY);
      gtk_window_set_focus_on_map(w, FALSE);
    }

    manager_ = webkit_user_content_manager_new();
    g_signal_connect(manager_, "script-message-received::prism", G_CALLBACK(on_message), this);
    webkit_user_content_manager_register_script_message_handler(manager_, "prism");
    WebKitUserScript* boot = webkit_user_script_new(UiBridge::bootstrap_js(), WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                                    WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, nullptr, nullptr);
    webkit_user_content_manager_add_script(manager_, boot);
    webkit_user_script_unref(boot);
    view_ = WEBKIT_WEB_VIEW(webkit_web_view_new_with_user_content_manager(manager_));
    g_object_unref(manager_);  // 웹뷰가 갖고 있다
    const GdkRGBA clear{0, 0, 0, 0};
    webkit_web_view_set_background_color(view_, &clear);
    g_signal_connect(view_, "context-menu", G_CALLBACK(+[](WebKitWebView*, WebKitContextMenu*, GdkEvent*, WebKitHitTestResult*, gpointer) -> gboolean { return TRUE; }), nullptr);
    gtk_container_add(GTK_CONTAINER(window_), GTK_WIDGET(view_));
    gtk_widget_show(GTK_WIDGET(view_));
    gtk_widget_realize(window_);
    if (!unseen_) XSetTransientForHint(gdk_x11_get_default_xdisplay(), gdk_x11_window_get_xid(gtk_widget_get_window(window_)), xid);
    root_ = root;
    return true;
  }

  void eval(const std::string& js) override {
    webkit_web_view_evaluate_javascript(view_, js.data(), gssize(js.size()), nullptr, nullptr, nullptr, nullptr, nullptr);
  }
  void navigate(const std::string& file) override {
    bridge_.on_message(R"({"type":"hit","rects":[]})");  // 새 페이지가 UI 영역을 다시 알릴 때까지 3D 화면이 받는다
    char* uri = g_filename_to_uri(file.c_str(), nullptr, nullptr);
    if (uri) webkit_web_view_load_uri(view_, uri);
    g_free(uri);
  }
  void set_visible(bool visible) override { visible_ = visible; }

  void tick() override {
    if (unseen_) {  // 따라다닐 창도 마우스도 없다
      if (visible_ != bool(gtk_widget_get_visible(window_))) (visible_ ? gtk_widget_show : gtk_widget_hide)(window_);
      while (gtk_events_pending()) gtk_main_iteration();
      return;
    }
    const bool show = visible_ && !(SDL_GetWindowFlags(game_) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN));
    if (show != bool(gtk_widget_get_visible(window_))) (show ? gtk_widget_show : gtk_widget_hide)(window_);
    int x = 0, y = 0, w = 0, h = 0;
    SDL_GetWindowPosition(game_, &x, &y);
    SDL_GetWindowSize(game_, &w, &h);
    if (show && (x != x_ || y != y_ || w != w_ || h != h_)) {
      gtk_window_move(GTK_WINDOW(window_), x, y);
      gtk_window_resize(GTK_WINDOW(window_), std::max(1, w), std::max(1, h));
      x_ = x, y_ = y, w_ = w, h_ = h;
    }
    if (bridge_.interactive != interactive_ || bridge_.rects() != rects_) {
      interactive_ = bridge_.interactive;
      rects_ = bridge_.rects();
      cairo_region_t* region = cairo_region_create();
      for (size_t i = 0; interactive_ && i + 3 < rects_.size(); i += 4) {
        const cairo_rectangle_int_t r{int(std::floor(rects_[i])), int(std::floor(rects_[i + 1])), int(std::ceil(rects_[i + 2])), int(std::ceil(rects_[i + 3]))};
        cairo_region_union_rectangle(region, &r);
      }
      gtk_widget_input_shape_combine_region(window_, region);
      cairo_region_destroy(region);
    }
    while (gtk_events_pending()) gtk_main_iteration();
  }

private:
  static void on_message(WebKitUserContentManager*, WebKitJavascriptResult* result, gpointer user) {
    auto* self = static_cast<LinuxOverlay*>(user);
    char* text = jsc_value_to_string(webkit_javascript_result_get_js_value(result));
    const std::string reply = self->bridge_.on_message(text ? text : "");
    g_free(text);
    if (!reply.empty()) self->eval(reply);
  }

  SDL_Window* game_;
  UiBridge& bridge_;
  bool unseen_;
  std::string root_;
  GtkWidget* window_ = nullptr;
  WebKitWebView* view_ = nullptr;
  WebKitUserContentManager* manager_ = nullptr;
  bool visible_ = false, interactive_ = false;
  std::vector<double> rects_;
  int x_ = -1 << 30, y_ = 0, w_ = 0, h_ = 0;
};

}  // namespace
}  // namespace prism::app

// 플레이어가 dlsym으로 찾는 함수. 같은 빌드에서 나온 둘이라 C++ 객체를 그대로 주고받는다
extern "C" __attribute__((visibility("default"))) prism::app::WebviewOverlay* prism_webview_create(
    void* sdl_window, const std::string* root, prism::app::UiBridge* bridge, std::string* why, bool unseen) {
  auto o = std::make_unique<prism::app::LinuxOverlay>(static_cast<SDL_Window*>(sdl_window), *bridge, unseen);
  return o->start(*root, why) ? o.release() : nullptr;
}
