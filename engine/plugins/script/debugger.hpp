// 스크립트 디버거: 중단점에 걸린 문장부터 그 프레임이 끝날 때까지 지나간 줄과 변수를 적어 두고, 게임은 프레임 끝에서 멈춘다.
//
// 엔진을 문장 한가운데서 세우지 않는다: 브라우저에서는 세울 수 없고, 네이티브에서도 창과 물리가 함께 선다.
// 대신 적어 둔 줄을 앞뒤로 오간다. 그래서 되돌아갈 수도 있지만, 멈춘 동안 변수를 바꿀 수는 없다.
// 중단점은 프로젝트에 저장하지 않는다. 하나도 없이 시작한 게임의 코드에는 줄 표시가 아예 들어가지 않는다.
#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "prism/city/json.hpp"

struct JSRuntime;

namespace prism::script {

// 파일 → 줄. 플러그인이 들고, 도는 게임이 함께 본다
struct Breakpoints {
  std::map<std::string, std::set<int>> lines;
  bool empty() const { return lines.empty(); }
};

enum class Step { Over, Into, Out, Back, Continue };

class Debugger {
public:
  Debugger(JSRuntime* rt, const Breakpoints& points);
  void changed();                               // 중단점이 바뀜
  bool stopped() const { return held_; }
  bool frame_end();                             // 스크립트의 프레임이 끝남. 이번에 멈췄으면 true
  // 적어 둔 줄 안에서 옮긴다. 더 없으면 비우고 false (Continue가 아니면 다음 문장에서 다시 멈춘다)
  bool move(Step kind);
  city::Json state() const;                     // 멈춘 자리, 부른 차례, 변수. 멈추지 않았으면 null
  int line_of(const std::string& file, int line) const;  // 중단점이 실제로 걸리는 줄 (문장이 없으면 그 아래 첫 문장, 없으면 0)
  double spent = 0;                             // 적는 데 쓴 시간 (초). 스크립트의 시간 한도에서 뺀다

private:
  struct Call {
    std::string name, file;
    int line = 0;
  };
  struct At {
    std::vector<Call> stack;  // 0이 지금 함수
    std::string vars;         // JSON 배열
    bool hit = false;
  };
  struct Hooks;  // QuickJS가 부르는 함수들

  const Breakpoints& points_;
  std::map<std::string, std::set<int>> found_;
  std::map<std::string, std::set<int>> real_;  // 실제로 걸리는 줄
  std::vector<bool> any_;                      // 어느 파일에서든 걸리는 줄
  std::vector<At> steps_;
  size_t at_ = 0;
  size_t bytes_ = 0;
  bool on_ = false, cut_ = false, next_ = false, held_ = false;
};

}  // namespace prism::script
