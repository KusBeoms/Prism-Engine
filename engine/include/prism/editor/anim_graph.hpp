// 애니메이션 상태 기계 (A5): 상태마다 클립이 하나(또는 값으로 섞는 줄) 있고, 값과 조건으로 상태를 옮긴다.
//
//  - 데이터는 애니메이터 노드의 animgraph 컴포넌트다. 게임이 시작되면 저절로 돈다. 스크립트는 값(param)만 넣는다.
//  - 층(layer)마다 따로 돈다. 0번이 온몸, 그 위는 덮는 동작(상체 공격)이다. GameAnimator의 층과 같다.
//  - 방아쇠(trigger)는 한 번 쓰이면 꺼진다. 0.25초 안에 쓰이지 않아도 꺼진다: 공중에서 누른 점프가 한참 뒤에 나가지 않게.
//  - 돌 때는 숫자만 견주고 메모리를 잡지 않는다.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "prism/editor/game_anim.hpp"

namespace prism::editor {

struct AnimGraph {
  enum class Kind { Number, Flag, Trigger };
  struct Param {
    std::string name;
    Kind kind = Kind::Number;
    double value = 0;  // 처음 값
  };
  enum class Op { Greater, Less, GreaterEqual, LessEqual, Equal, NotEqual };
  struct Cond {
    int param = 0;
    Op op = Op::Greater;
    double value = 0.5;
  };
  struct State {
    std::string name;
    GameAnimator::Play play;
    bool empty = false;  // 클립이 없다: 위층을 비워 아래층이 보인다
    int by = -1;         // 섞을 줄의 자리를 정하는 값
    int speed_by = -1;   // 빠르기에 곱할 값
  };
  struct Edge {
    int from = -1, to = 0;  // from이 -1이면 어느 상태에서나
    std::vector<Cond> when;
    double exit = -1;       // 클립의 이만큼(0~1)이 지난 뒤에. 음수면 보지 않는다
    double fade = 0.2;
  };
  struct Layer {
    std::string name;
    int start = 0;
    std::vector<State> states;
    std::vector<Edge> edges;
  };
  std::vector<Param> params;
  std::vector<Layer> layers;
  int param(std::string_view name) const;  // 없으면 -1
};

// animgraph 컴포넌트를 푼다. 틀린 곳이 있으면 nullptr과 까닭
std::shared_ptr<const AnimGraph> compile_graph(const Json& j, const GameAnimator& player, std::string* why);

class GraphRun {
 public:
  explicit GraphRun(std::shared_ptr<const AnimGraph> graph);
  const AnimGraph& graph() const { return *graph_; }
  void set(int param, double v);  // 방아쇠는 0이 아니면 당긴다
  double get(int param) const { return values_[size_t(param)]; }
  int state(int layer) const { return layer >= 0 && size_t(layer) < now_.size() ? now_[size_t(layer)] : -1; }
  // 조건을 보고 상태를 옮긴다 (층마다 한 번에 하나). 처음 부르면 시작 상태로 들어간다
  void step(GameAnimator& player, double dt);
  bool go(GameAnimator& player, int layer, int state, double fade);

 private:
  void feed(GameAnimator& player, int layer) const;
  std::shared_ptr<const AnimGraph> graph_;
  std::vector<double> values_, left_;  // left_: 방아쇠가 꺼지기까지 남은 시간
  std::vector<double> last_;           // 층마다 지난 단계의 자리 (0~1)
  std::vector<int> now_;
  bool begun_ = false;
};

}  // namespace prism::editor
