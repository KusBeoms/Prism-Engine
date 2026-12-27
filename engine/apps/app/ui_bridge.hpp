// 빌드한 앱의 2D 화면(웹 페이지)과 엔진 사이 다리. 운영체제 웹뷰와 상관없이 같은 규칙이라 따로 시험한다.
//
// 페이지 → 엔진 (JSON 한 줄):
//   {"type":"call","id":1,"name":"viewer.camera.reset","args":{}}   엔진 명령 부르기(origin "ui")
//   {"type":"subscribe","topic":"frame"} / {"type":"unsubscribe","topic":"frame"}
//   {"type":"hit","rects":[[x,y,w,h],...]}   마우스를 받을 UI 영역(CSS 픽셀). 그 밖은 3D 화면이 받는다
//   {"type":"key","code":"KeyW","down":true}   글자 칸에 있지 않을 때 누른 키. 단추를 누른 뒤에도 게임이 키를 받는다
//   {"type":"touch","event":["action","jump",1,1]} / ["move",dx,dy]   화면의 스틱·단추(touch.js)
// 엔진 → 페이지: window.__prism.receive({...}) 로 부른다
//   {"type":"result","id":1,"ok":true,"result":...} / {"type":"result","id":1,"ok":false,"error":"..."}
//   {"type":"topic","topic":"frame","data":{...}}
//   {"type":"topic","topic":"state","data":{"키":값,...}}   게임 상태 값(ui.state.set). 바뀐 키만, 프레임마다 한 번까지.
//                                                        구독하면 그때까지의 값 전부를 한 번 보낸다
//
// 핫 패스 규칙(CLAUDE.md): 토픽은 프레임마다 보내지 않는다. 구독이 있고, 값이 바뀌었고, 최소 간격이 지났을 때만
// 한 묶음을 만든다. 3D 프레임 자체는 페이지를 거치지 않는다(웹뷰는 운영체제가 3D 창 위에 겹친다).
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace prism::app {

struct FrameInfo {
  std::uint64_t frame = 0;
  double frame_ms = 0;
  unsigned width = 0, height = 0;
};

class UiBridge {
public:
  /** 명령 부르기: prism_command_call_as 결과 JSON({"ok":..,"result"|"error"}) 그대로 돌려준다 */
  using Call = std::function<std::string(const std::string& name, const std::string& args_json)>;
  explicit UiBridge(Call call) : call_(std::move(call)) {}

  /** 페이지에서 온 메시지 하나를 처리한다. 페이지에 돌려보낼 JS 식(없으면 빈 글) */
  std::string on_message(std::string_view json);
  /** 프레임 끝에 부른다. 보낼 것이 있으면 JS 식, 없으면 빈 글 */
  std::string frame_topic(double now_seconds, const FrameInfo& info);
  /** 엔진 버스의 "ui.state" 메시지({"key","value"})를 받는다. 페이지로는 state_topic이 묶어 보낸다 */
  void on_state(std::string_view json);
  /** 프레임 끝에 부른다. 바뀐 상태 값이 있고 "state"를 구독했으면 JS 식 하나, 없으면 빈 글 */
  std::string state_topic();
  /** 이 점(CSS 픽셀)이 UI 영역 위인가. 영역을 받기 전에는 아무 데도 아니다(3D 화면이 받는다) */
  bool hit(double x, double y) const;
  const std::vector<double>& rects() const { return rects_; }  // x,y,w,h 반복
  /** 거짓이면 마우스를 모두 3D 화면이 받는다 (게임이 마우스를 가뒀을 때) */
  bool interactive = true;
  /** 페이지가 넘긴 키 (웹 KeyboardEvent.code 이름) */
  std::function<void(const std::string& code, bool down)> on_key;
  /** 화면의 스틱·단추(touch.js)가 정한 동작 세기 0~1, 끌어서 둘러보기(CSS 픽셀) */
  std::function<void(const std::string& action, double value, int player)> on_action;
  std::function<void(double dx, double dy)> on_look;
  bool subscribed(const std::string& topic) const { return topics_.count(topic) > 0; }
  /** 지금까지 받은 메시지 수와 그중 명령 호출 수 (검사용) */
  size_t messages() const { return messages_; }
  size_t calls() const { return calls_; }
  /** 문서가 열리기 전에 넣는 스크립트: window.prism(call, on, off)과 UI 영역 알리기 */
  static const char* bootstrap_js();
  /** 토픽을 보내는 최소 간격(초). 화면 글자(FPS 등)에는 1초에 몇 번이면 충분하다 */
  double topic_interval = 0.25;

private:
  Call call_;
  std::set<std::string> topics_;
  std::vector<double> rects_;  // x,y,w,h 반복
  double last_sent_ = -1e9;
  std::string last_payload_;
  size_t messages_ = 0, calls_ = 0;
  std::map<std::string, std::string> values_;  // 키 → 값 JSON 글 (지금까지 전부)
  std::set<std::string> changed_;              // 아직 안 보낸 키
  bool send_all_ = false;                      // 막 구독했다: 다음 state_topic에서 전부
};

/** 엔진 → 페이지로 보낼 JS 식 */
std::string to_page(std::string_view json_message);

}  // namespace prism::app
