// 게임 입력: 키보드·마우스·게임패드를 이름 붙인 동작으로 바꾼다. 게임 스크립트(engine/plugins/script)가 읽는다.
//
// 넣는 쪽은 둘이다. 네이티브 플레이어는 SDL3 사건을 아래 함수로 바로 넣고(Editor::game_input()), 웹과 에디터 창은
// 같은 값을 input.send 명령으로 프레임마다 한 번 묶어 넣는다. 게임(play.start mode game)이 돌 때만 쓰인다.
//
// 키 이름은 웹의 KeyboardEvent.code와 같다: KeyW, Digit1, Space, ShiftLeft, ArrowUp, Escape …
// 마우스 단추는 Mouse0(왼쪽)·Mouse1(가운데)·Mouse2(오른쪽), 패드는 표준 배치의 Pad0~Pad16과 축 PadAxis0-·PadAxis0+ ….
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "prism/city/json.hpp"

namespace prism::editor {

class GameInput {
public:
  GameInput();

  // ---- 창이 넣는다 (메인 스레드)
  void key(std::string_view code, bool down);        // 누르고 있어 되풀이되는 사건은 무시한다
  void mouse_button(int button, bool down);          // 0 왼쪽, 1 가운데, 2 오른쪽
  void mouse_move(double dx, double dy);             // 지난번에서 움직인 픽셀 (dy는 아래가 +). 포인터를 잠갔으면 상대 이동
  void wheel(double dy);                             // 아래로 굴리면 +
  void pad_button(int button, double value);         // 표준 배치 번호, 0~1
  void pad_axis(int axis, double value);             // 0 왼쪽 가로, 1 왼쪽 세로(아래 +), 2 오른쪽 가로, 3 오른쪽 세로. -1~1
  void release_all();                                // 창이 포커스를 잃었을 때

  // 게임이 마우스를 화면에 가두고 싶어 하는가. 창은 프레임마다 보고 포인터를 잠그거나 푼다
  bool want_mouse_lock() const { return want_lock_; }
  void set_mouse_lock(bool on) { want_lock_ = on; }

  // ---- 동작 표: 이름 → 키 이름들. {"jump":["Space","Pad0"], …}
  static city::Json default_actions();
  const city::Json& actions() const { return actions_; }
  bool set_actions(const city::Json& table, std::string* error);

  // ---- 게임이 읽는다
  struct Action {
    double value = 0;       // 0~1 (패드 축은 세기)
    bool pressed = false;   // 지난 update 뒤에 눌림
    bool released = false;  // 지난 update 뒤에 뗌
  };
  // 이름을 번호로 (없으면 -1). 번호는 set_actions 전까지 그대로다
  int action_id(std::string_view name) const;
  Action action(int id) const;
  double mouse_dx() const { return dx_; }
  double mouse_dy() const { return dy_; }
  double wheel_delta() const { return wheel_; }
  void end_frame();  // 게임이 한 프레임(update)을 다 읽은 뒤: 눌림·뗌·마우스 이동을 비운다
  void reset();      // 게임을 시작하고 끝낼 때

private:
  struct Bound {
    std::string name;
    std::vector<std::string> keys;
    double value = 0;
    bool pressed = false, released = false;
  };
  void set_value(const std::string& code, double v);
  city::Json actions_;
  std::vector<Bound> bound_;
  std::map<std::string, double, std::less<>> down_;  // 키 이름 → 값
  double dx_ = 0, dy_ = 0, wheel_ = 0;
  bool want_lock_ = false;
};

}  // namespace prism::editor
