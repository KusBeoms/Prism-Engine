// 윈도우: SDL 창(HWND) 위에 투명한 WebView2를 겹친다.
//
// 웹뷰를 자식 창으로 두면 Vulkan 스왑체인 위에서 투명하게 섞이지 않는다. 그래서 창 없는 방식
// (ICoreWebView2CompositionController)으로 만들고, DirectComposition이 3D 화면 위에 섞는다.
// 이 방식은 마우스를 우리가 넣어 준다: 창 프로시저를 이어받아 UI 영역(UiBridge::hit) 위의 마우스만 웹뷰로 보내고
// 나머지는 SDL이 받는다. 화면이 여럿이면 합성 대상 하나 아래에 화면마다 그림 층을 둔다.
// 화면 파일은 https://game.invalid/ 로 보인다(폴더를 가상 주소에 잇는다). 폴더 밖 파일은 읽지 못한다.
// WebView2 런타임은 윈도우 11과 업데이트된 윈도우 10에 들어 있다. 없으면 이유를 돌려주고 3D 화면만 뜬다.
#include <windows.h>
#include <windowsx.h>

#include <commctrl.h>
#include <dcomp.h>

#include <SDL3/SDL.h>
#include <WebView2.h>

#include <algorithm>
#include <functional>
#include <type_traits>
#include <utility>
#include <vector>

#include "webview_overlay.hpp"

namespace prism::app {
namespace {

std::wstring wide(const std::string& s) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
  std::wstring w(size_t(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
  return w;
}
std::string narrow(const wchar_t* w) {
  const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
  if (n <= 1) return {};
  std::string s(size_t(n) - 1, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
  return s;
}
// 파일 경로 → 주소 (경로의 한글·빈칸은 %XX)
std::wstring url_path(const std::string& path) {
  static const char* hex = "0123456789ABCDEF";
  std::wstring out;
  for (const char c : path) {
    const auto u = static_cast<unsigned char>(c);
    if (c == '\\') out += L'/';
    else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '/' || c == '-' || c == '_' || c == '.') out += wchar_t(c);
    else (out += L'%') += {wchar_t(hex[u >> 4]), wchar_t(hex[u & 15])};
  }
  return out;
}

template <class T>
class Ref {  // COM 참조
public:
  Ref() = default;
  Ref(const Ref& o) : p_(o.p_) { if (p_) p_->AddRef(); }
  Ref& operator=(Ref o) { std::swap(p_, o.p_); return *this; }
  ~Ref() { if (p_) p_->Release(); }
  static Ref share(T* p) { Ref r; if (p) p->AddRef(); r.p_ = p; return r; }
  T* operator->() const { return p_; }
  T* get() const { return p_; }
  T** put() { *this = Ref(); return &p_; }
  explicit operator bool() const { return p_ != nullptr; }
  template <class U> Ref<U> as() const {
    Ref<U> r;
    if (p_) p_->QueryInterface(__uuidof(U), reinterpret_cast<void**>(r.put()));
    return r;
  }
private:
  T* p_ = nullptr;
};

// 콜백 하나짜리 COM 객체
template <class I, class... A>
class Callback final : public I {
public:
  explicit Callback(std::function<HRESULT(A...)> f) : f_(std::move(f)) {}
  virtual ~Callback() = default;
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
    if (id != __uuidof(IUnknown) && id != __uuidof(I)) return *out = nullptr, E_NOINTERFACE;
    *out = static_cast<I*>(this);
    AddRef();
    return S_OK;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++n_; }
  ULONG STDMETHODCALLTYPE Release() override {
    const ULONG n = --n_;
    if (!n) delete this;
    return n;
  }
  HRESULT STDMETHODCALLTYPE Invoke(A... a) override { return f_(a...); }
private:
  ULONG n_ = 0;  // 콜백은 모두 UI 스레드에서 온다
  std::function<HRESULT(A...)> f_;
};
template <class I, class... A>
Ref<I> callback(std::type_identity_t<std::function<HRESULT(A...)>> f) { return Ref<I>::share(new Callback<I, A...>(std::move(f))); }

class WinOverlay;

// 창 하나의 합성 대상. 화면(WinOverlay)이 처음 생길 때 만들고 마지막이 사라질 때 없앤다
struct Stage {
  HWND hwnd = nullptr;
  Ref<IDCompositionDevice> device;
  Ref<IDCompositionTarget> target;
  Ref<IDCompositionVisual> root;
  std::vector<WinOverlay*> overlays;  // 뒤가 위
  WinOverlay* dragging = nullptr;     // UI에서 누르기 시작한 화면은 뗄 때까지 마우스를 받는다
};
Stage g_stage;
constexpr UINT_PTR kSubclass = 0x5052;  // "PR"

LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR);

// 비동기 콜백이 이미 사라진 화면을 만지지 않게 한다
struct Alive { WinOverlay* self; };

class WinOverlay final : public WebviewOverlay {
public:
  WinOverlay(UiBridge& bridge, std::string root) : bridge_(bridge), root_(std::move(root)), alive_(std::make_shared<Alive>(Alive{this})) {}
  ~WinOverlay() override {
    alive_->self = nullptr;
    if (controller_) controller_->Close();
    if (visual_ && g_stage.root) g_stage.root->RemoveVisual(visual_.get());
    std::erase(g_stage.overlays, this);
    if (g_stage.dragging == this) g_stage.dragging = nullptr;
    if (g_stage.device) g_stage.device->Commit();
    if (g_stage.overlays.empty() && g_stage.hwnd) {
      RemoveWindowSubclass(g_stage.hwnd, window_proc, kSubclass);
      g_stage = {};
    }
  }

  bool start(HWND hwnd, std::string* why) {
    LPWSTR version = nullptr;
    const HRESULT found = GetAvailableCoreWebView2BrowserVersionString(nullptr, &version);
    CoTaskMemFree(version);
    if (FAILED(found) || !version) return *why = "WebView2 런타임이 없음 (Microsoft Edge WebView2 Runtime을 설치하면 2D 화면이 나옴)", false;
    if (!g_stage.hwnd) {
      g_stage.hwnd = hwnd;
      if (FAILED(DCompositionCreateDevice(nullptr, __uuidof(IDCompositionDevice), reinterpret_cast<void**>(g_stage.device.put()))) ||
          FAILED(g_stage.device->CreateTargetForHwnd(hwnd, TRUE, g_stage.target.put())) ||
          FAILED(g_stage.device->CreateVisual(g_stage.root.put())) || FAILED(g_stage.target->SetRoot(g_stage.root.get())) ||
          !SetWindowSubclass(hwnd, window_proc, kSubclass, 0)) {
        g_stage = {};
        return *why = "화면을 겹칠 DirectComposition을 준비하지 못함", false;
      }
    }
    if (FAILED(g_stage.device->CreateVisual(visual_.put()))) return *why = "화면 층을 만들지 못함", false;
    g_stage.overlays.push_back(this);

    const std::shared_ptr<Alive> alive = alive_;
    auto made = callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, HRESULT, ICoreWebView2Environment*>(
        [alive](HRESULT hr, ICoreWebView2Environment* env) { return alive->self ? alive->self->on_environment(hr, env) : S_OK; });
    const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, wide(WebviewOverlay::data_dir).c_str(), nullptr, made.get());
    if (FAILED(hr)) return *why = "WebView2를 시작하지 못함", false;
    return true;
  }

  void eval(const std::string& js) override { if (web_) web_->ExecuteScript(wide(js).c_str(), nullptr); }
  void navigate(const std::string& file) override {
    bridge_.on_message(R"({"type":"hit","rects":[]})");  // 새 페이지가 UI 영역을 다시 알릴 때까지 3D 화면이 받는다
    const std::string rel = file.size() > root_.size() && file.compare(0, root_.size(), root_) == 0 ? file.substr(root_.size()) : "/" + file;
    url_ = L"https://game.invalid" + url_path(rel);
    if (web_) web_->Navigate(url_.c_str());
  }
  void set_visible(bool visible) override {
    visible_ = visible;
    if (controller_) controller_->put_IsVisible(visible);
  }
  void tick() override {
    RECT r{};
    if (!controller_ || !GetClientRect(g_stage.hwnd, &r)) return;
    if (r.right != size_.cx || r.bottom != size_.cy) {
      size_ = {r.right, r.bottom};
      controller_->put_Bounds(r);
    }
  }

  // 창 좌표(픽셀)가 이 화면의 UI 위인가
  bool hit(POINT p) const {
    if (!input_ || !visible_) return false;
    const double k = double(GetDpiForWindow(g_stage.hwnd)) / 96.0;
    return bridge_.hit(p.x / k, p.y / k);
  }
  void mouse(COREWEBVIEW2_MOUSE_EVENT_KIND kind, WPARAM keys, UINT32 data, POINT p) {
    if (input_) input_->SendMouseInput(kind, COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS(keys), data, p);
  }
  void focus() { if (controller_) controller_->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC); }
  HCURSOR cursor() const {
    HCURSOR c = nullptr;
    if (input_) input_->get_Cursor(&c);
    return c;
  }

private:
  HRESULT failed(const char* what) {
    std::fprintf(stderr, "2D 화면 없음: %s\n", what);
    return S_OK;
  }
  HRESULT on_environment(HRESULT hr, ICoreWebView2Environment* env) {
    const auto env3 = Ref<ICoreWebView2Environment>::share(env).as<ICoreWebView2Environment3>();
    if (FAILED(hr) || !env3) return failed("WebView2 런타임이 너무 오래됨");
    const std::shared_ptr<Alive> alive = alive_;
    auto made = callback<ICoreWebView2CreateCoreWebView2CompositionControllerCompletedHandler, HRESULT, ICoreWebView2CompositionController*>(
        [alive](HRESULT r, ICoreWebView2CompositionController* c) { return alive->self ? alive->self->on_controller(r, c) : S_OK; });
    return env3->CreateCoreWebView2CompositionController(g_stage.hwnd, made.get());
  }
  HRESULT on_controller(HRESULT hr, ICoreWebView2CompositionController* c) {
    if (FAILED(hr) || !c) return failed("WebView2 화면을 만들지 못함");
    input_ = Ref<ICoreWebView2CompositionController>::share(c);
    controller_ = input_.as<ICoreWebView2Controller>();
    if (!controller_ || FAILED(controller_->get_CoreWebView2(web_.put()))) return failed("WebView2 화면을 만들지 못함");
    if (const auto c2 = controller_.as<ICoreWebView2Controller2>()) c2->put_DefaultBackgroundColor({0, 0, 0, 0});
    input_->put_RootVisualTarget(visual_.get());
    g_stage.root->AddVisual(visual_.get(), TRUE, nullptr);
    g_stage.device->Commit();

    Ref<ICoreWebView2Settings> settings;
    if (SUCCEEDED(web_->get_Settings(settings.put()))) {
      settings->put_AreDevToolsEnabled(FALSE);
      settings->put_AreDefaultContextMenusEnabled(FALSE);
      settings->put_IsStatusBarEnabled(FALSE);
      settings->put_IsZoomControlEnabled(FALSE);
      if (const auto s3 = settings.as<ICoreWebView2Settings3>()) s3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
    }
    const auto web3 = web_.as<ICoreWebView2_3>();
    if (!web3) return failed("WebView2 런타임이 너무 오래됨");
    web3->SetVirtualHostNameToFolderMapping(L"game.invalid", wide(root_).c_str(), COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_DENY_CORS);
    web_->AddScriptToExecuteOnDocumentCreated(wide(UiBridge::bootstrap_js()).c_str(), nullptr);
    EventRegistrationToken token{};
    const std::shared_ptr<Alive> alive = alive_;
    auto message = callback<ICoreWebView2WebMessageReceivedEventHandler, ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs*>(
        [alive](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* e) -> HRESULT {
          LPWSTR text = nullptr;
          if (!alive->self || FAILED(e->TryGetWebMessageAsString(&text)) || !text) return S_OK;
          const std::string body = narrow(text);
          CoTaskMemFree(text);
          if (const std::string reply = alive->self->bridge_.on_message(body); !reply.empty() && alive->self) alive->self->eval(reply);
          return S_OK;
        });
    web_->add_WebMessageReceived(message.get(), &token);
    size_ = {-1, -1};
    tick();
    controller_->put_IsVisible(visible_);
    if (!url_.empty()) web_->Navigate(url_.c_str());
    return S_OK;
  }

  UiBridge& bridge_;
  std::string root_;
  std::shared_ptr<Alive> alive_;
  Ref<IDCompositionVisual> visual_;
  Ref<ICoreWebView2CompositionController> input_;
  Ref<ICoreWebView2Controller> controller_;
  Ref<ICoreWebView2> web_;
  std::wstring url_;
  bool visible_ = false;
  SIZE size_{-1, -1};
};

WinOverlay* over(POINT p) {
  if (g_stage.dragging) return g_stage.dragging;
  for (auto it = g_stage.overlays.rbegin(); it != g_stage.overlays.rend(); ++it)
    if ((*it)->hit(p)) return *it;
  return nullptr;
}

LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
  if (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) {
    POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    const bool wheel = msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL;
    if (wheel) ScreenToClient(hwnd, &p);
    const bool down = msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN;
    const bool up = msg == WM_LBUTTONUP || msg == WM_RBUTTONUP || msg == WM_MBUTTONUP;
    if (WinOverlay* o = over(p)) {
      if (down) {
        g_stage.dragging = o;
        SetCapture(hwnd);
        o->focus();
      }
      // COREWEBVIEW2_MOUSE_EVENT_KIND의 값은 창 메시지 번호와 같다
      o->mouse(COREWEBVIEW2_MOUSE_EVENT_KIND(msg), GET_KEYSTATE_WPARAM(wp), wheel ? UINT32(GET_WHEEL_DELTA_WPARAM(wp)) : 0, p);
      if (up && !(wp & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON))) {
        g_stage.dragging = nullptr;
        ReleaseCapture();
      }
      return 0;
    }
    if (down && GetFocus() != hwnd) SetFocus(hwnd);  // 3D 화면을 누르면 키도 게임이 받는다
  }
  if (msg == WM_CAPTURECHANGED && HWND(lp) != hwnd) g_stage.dragging = nullptr;
  if (msg == WM_SETCURSOR && LOWORD(lp) == HTCLIENT) {
    POINT p{};
    GetCursorPos(&p);
    ScreenToClient(hwnd, &p);
    if (WinOverlay* o = over(p))
      if (HCURSOR c = o->cursor()) return SetCursor(c), TRUE;
  }
  return DefSubclassProc(hwnd, msg, wp, lp);
}

}  // namespace

std::unique_ptr<WebviewOverlay> WebviewOverlay::create(void* sdl_window, const std::string& root_dir, UiBridge& bridge, std::string* why) {
  std::string reason;
  const HWND hwnd = HWND(SDL_GetPointerProperty(SDL_GetWindowProperties(static_cast<SDL_Window*>(sdl_window)), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
  auto overlay = std::make_unique<WinOverlay>(bridge, root_dir);
  // WebView2는 UI 스레드가 STA여야 한다 (이미 되어 있으면 S_FALSE)
  if (!hwnd) reason = "SDL 창에서 HWND를 얻지 못함";
  else if (CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED) == RPC_E_CHANGED_MODE) reason = "COM이 다른 방식으로 켜져 있음";
  else if (overlay->start(hwnd, &reason)) return overlay;
  if (why) *why = reason;
  return nullptr;
}

}  // namespace prism::app
