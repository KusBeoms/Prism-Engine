// 맥: SDL 창(NSWindow)의 contentView 위에 투명한 WKWebView를 겹친다.
//
// 투명 배경은 공개 API가 없어서 KVC로 비공개 속성 drawsBackground를 끈다(wry·Tauri가 쓰는 방법).
//   위험: 애플이 이 키를 없애거나 이름을 바꾸면 예외가 나거나 흰 배경이 된다. 예전에 macOS 10.13에서 이 길로
//   충돌이 난 적이 있다. 그래서 @try로 감싸고, 실패하면 웹뷰를 띄우지 않고 이유를 돌려준다(3D 화면만 보인다).
//   공개 API(underPageBackgroundColor, macOS 12+)도 함께 투명으로 둔다.
// 마우스: hitTest에서 UiBridge::hit(페이지가 알린 UI 영역)이 거짓이면 nil을 돌려 아래 3D 화면(SDL 뷰)이 받게 한다.
// 이 파일은 ARC(-fobjc-arc)로 빌드한다.
#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>

#include <SDL3/SDL.h>

#include "webview_overlay.hpp"

using prism::app::UiBridge;

@interface PrismWebView : WKWebView
@property(nonatomic, assign) UiBridge* bridge;
@end

@implementation PrismWebView
- (NSView*)hitTest:(NSPoint)point {
  // point는 부모 좌표. 페이지 좌표(CSS 픽셀, 왼쪽 위 원점)로 바꿔 UI 영역인지 본다
  if (!self.bridge) return nil;
  const NSPoint local = [self convertPoint:point fromView:self.superview];
  const double y = self.isFlipped ? local.y : self.bounds.size.height - local.y;
  if (!self.bridge->hit(local.x, y)) return nil;
  return [super hitTest:point];
}
- (BOOL)acceptsFirstMouse:(NSEvent*)event {
  (void)event;
  return YES;  // 창이 뒤에 있어도 첫 누름이 단추에 닿는다
}
@end

@interface PrismScriptHandler : NSObject <WKScriptMessageHandler>
@property(nonatomic, assign) UiBridge* bridge;
@property(nonatomic, weak) WKWebView* webView;
@end

@implementation PrismScriptHandler
- (void)userContentController:(WKUserContentController*)controller didReceiveScriptMessage:(WKScriptMessage*)message {
  (void)controller;
  if (!self.bridge || ![message.body isKindOfClass:[NSString class]]) return;
  const std::string reply = self.bridge->on_message([(NSString*)message.body UTF8String]);
  if (!reply.empty())
    [self.webView evaluateJavaScript:[NSString stringWithUTF8String:reply.c_str()] completionHandler:nil];
}
@end

namespace prism::app {
namespace {

class MacOverlay final : public WebviewOverlay {
public:
  PrismWebView* view = nil;
  PrismScriptHandler* handler = nil;

  ~MacOverlay() override {
    view.bridge = nullptr;
    handler.bridge = nullptr;
    [view.configuration.userContentController removeScriptMessageHandlerForName:@"prism"];
    [view removeFromSuperview];
  }
  NSURL* root = nil;
  UiBridge* bridge = nullptr;

  void eval(const std::string& js) override {
    [view evaluateJavaScript:[NSString stringWithUTF8String:js.c_str()] completionHandler:nil];
  }
  void navigate(const std::string& file) override {
    bridge->on_message(R"({"type":"hit","rects":[]})");  // 새 페이지가 UI 영역을 다시 알릴 때까지 3D 화면이 받는다
    NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:file.c_str()]];
    [view loadFileURL:url allowingReadAccessToURL:root];
  }
  void set_visible(bool visible) override { view.hidden = !visible; }
};

}  // namespace

std::unique_ptr<WebviewOverlay> WebviewOverlay::create(void* sdl_window, const std::string& root_dir,
                                                       UiBridge& bridge, std::string* why, bool) {
  auto fail = [&](const std::string& reason) {
    if (why) *why = reason;
    return std::unique_ptr<WebviewOverlay>();
  };
  NSWindow* window = (__bridge NSWindow*)SDL_GetPointerProperty(
      SDL_GetWindowProperties(static_cast<SDL_Window*>(sdl_window)), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr);
  if (!window || !window.contentView) return fail("SDL 창에서 NSWindow를 얻지 못함");
  NSString* path = [NSString stringWithUTF8String:root_dir.c_str()];
  BOOL dir = NO;
  if (![[NSFileManager defaultManager] fileExistsAtPath:path isDirectory:&dir] || !dir) return fail("화면 폴더가 없음: " + root_dir);

  WKWebViewConfiguration* config = [[WKWebViewConfiguration alloc] init];
  PrismScriptHandler* handler = [[PrismScriptHandler alloc] init];
  handler.bridge = &bridge;
  [config.userContentController addScriptMessageHandler:handler name:@"prism"];
  WKUserScript* boot = [[WKUserScript alloc] initWithSource:[NSString stringWithUTF8String:UiBridge::bootstrap_js()]
                                              injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                                           forMainFrameOnly:YES];
  [config.userContentController addUserScript:boot];

  NSView* content = window.contentView;
  PrismWebView* web = [[PrismWebView alloc] initWithFrame:content.bounds configuration:config];
  @try {
    [web setValue:@NO forKey:@"drawsBackground"];  // 비공개 키 (위 주석)
  } @catch (NSException* e) {
    [config.userContentController removeScriptMessageHandlerForName:@"prism"];
    return fail(std::string("웹뷰 배경을 투명하게 하지 못함(drawsBackground): ") + (e.reason ? e.reason.UTF8String : "?"));
  }
  if (@available(macOS 12.0, *)) web.underPageBackgroundColor = NSColor.clearColor;
  web.bridge = &bridge;
  web.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  handler.webView = web;
  web.hidden = YES;
  // Vulkan(MoltenVK) 표면 뷰보다 위에 둔다
  [content addSubview:web positioned:NSWindowAbove relativeTo:nil];

  auto overlay = std::make_unique<MacOverlay>();
  overlay->view = web;
  overlay->handler = handler;
  overlay->root = [NSURL fileURLWithPath:path isDirectory:YES];
  overlay->bridge = &bridge;
  return overlay;
}

}  // namespace prism::app
