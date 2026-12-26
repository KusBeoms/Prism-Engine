// 게임 중 클립 재생 (A1~A3): 애니메이터 노드 하나의 동작을 섞어 관절마다 포즈를 낸다.
//
//  - 층(layer) 0이 온몸, 1~3은 그 위에 덮는다(상체만 다른 동작). 층마다 mask 관절 아래만 움직이게 할 수 있다.
//  - 층마다 목소리(voice)가 쌓인다. 새 동작은 fade초 동안 앞 동작 위로 스며들고, 다 스며들면 앞 것을 버린다.
//  - 목소리 하나는 클립 하나이거나, 값(param)에 따라 이웃한 둘을 섞는 클립 줄(빠르기에 따라 걷기·뛰기)이다.
//    줄의 클립들은 길이가 달라도 발이 맞게 한 바퀴를 0..1로 같이 돈다.
//  - 클립 사건(발소리)은 지난 시각과 지금 시각 사이의 것을 모두 낸다. 프레임이 느려도 빠지지 않는다.
//    섞는 중에는 가장 센 클립의 것만 낸다(발소리가 두 번 나지 않게).
//  - 처음 만들 때 말고는 메모리를 잡지 않는다. 키는 숫자 배열로 풀어 둔다.
#pragma once

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "prism/editor/anim.hpp"

namespace prism::editor {

// 클립을 관절 번호와 숫자 배열로 푼 것 (같은 애니메이터를 복사한 캐릭터끼리 같이 쓴다)
struct AnimSet {
  struct Track {
    int joint = 0;
    anim::Prop prop = anim::Prop::Position;
    std::vector<double> t;
    std::vector<DVec3> v;         // 위치·크기
    std::vector<anim::Quat> q;    // 회전
    std::vector<uint8_t> linear;
  };
  struct Clip {
    std::string name;
    double length = 1;
    std::vector<Track> tracks;
    std::vector<uint8_t> used;  // 관절마다: 이 클립이 움직이는가
    std::vector<anim::ClipEvent> events;
  };
  std::vector<std::string> paths;  // 관절 번호 → 뿌리에서 내려가는 경로
  std::vector<anim::JointPose> rest;
  std::vector<Clip> clips;
  int find(const std::string& name) const;  // 없으면 -1
};
std::shared_ptr<const AnimSet> compile_anim(const anim::Animator& a);

struct AnimEvent {
  int layer = 0, clip = 0;
  std::string name;  // 클립 사건 이름. 되풀이하지 않는 동작이 끝나면 "end"
};

class GameAnimator {
 public:
  static constexpr int kLayers = 4, kBlend = 8;
  struct Play {
    std::array<int, kBlend> clips{};     // 클립 번호
    std::array<double, kBlend> at{};     // 줄에서 클립마다의 값 (커지는 차례)
    int count = 1;
    int layer = 0;
    double speed = 1, fade = 0.2, start = 0;  // start는 초 (첫 클립 기준)
    bool loop = true;
    int then = -1;       // 되풀이하지 않는 동작이 끝난 뒤 이어서 되풀이할 클립. 없으면 층 0은 마지막 자세로 남고 위층은 스며 나간다
    int mask = -1;       // 이 관절과 그 아래만 (-1이면 모두). 층 0은 무시
    bool restart = false;  // 거짓이면 이미 도는 같은 동작을 그대로 둔다
  };
  struct State {
    int clip = -1;  // 가장 센 클립
    double time = 0, length = 0, weight = 0;
    bool playing = false;
  };

  explicit GameAnimator(std::shared_ptr<const AnimSet> set);
  const AnimSet& set() const { return *set_; }
  bool play(const Play& p);
  void stop(int layer, double fade);
  void param(int layer, double v);
  void speed(int layer, double v);
  void weight(int layer, double v);
  State state(int layer) const;
  bool idle() const;  // 재생한 적이 없거나 모두 끝나 더 바뀌지 않는다

  // dt초 앞으로. 사건을 events 뒤에 붙인다
  void advance(double dt, std::vector<AnimEvent>* events);
  // 지금 포즈. touched[j]가 참인 관절만 뜻이 있다
  void evaluate(std::vector<anim::JointPose>* pose, std::vector<uint8_t>* touched) const;
  // 경로 관절의 번호 (없으면 -1). 이름만 줘도 된다(처음 맞는 것)
  int joint(const std::string& path_or_name) const;

 private:
  struct Voice {
    Play p;
    double phase = 0;     // 0..1 (한 바퀴)
    double in = 1;        // 스며든 정도
    double fade = 0;      // 스며드는 데 걸리는 시간
    double param = 0;
    double out = 0;       // 0보다 크면 스며 나가는 중 (걸리는 시간)
    double out_w = 1;
    bool done = false;    // 끝까지 갔다
  };
  struct Layer {
    std::vector<Voice> voices;
    double weight = 1;
    std::vector<uint8_t> mask;  // 비면 모두
  };
  void pick(const Voice& v, int* a, int* b, double* u) const;
  double length(const Voice& v) const;
  void sample(const Voice& v, std::vector<anim::JointPose>* out, std::vector<uint8_t>* used) const;

  std::shared_ptr<const AnimSet> set_;
  std::array<Layer, kLayers> layers_;
  mutable bool dirty_ = false;  // 마지막 evaluate 뒤에 바뀌었다
  mutable std::vector<anim::JointPose> a_, b_, mix_;
  mutable std::vector<uint8_t> ua_, umix_;
};

// 플레이 중 애니메이터 노드 하나
struct GameAnim {
  NodeId root = 0;
  GameAnimator player;
  std::vector<NodeId> nodes;   // 관절 번호 → 노드 (못 찾으면 0)
  std::vector<uint8_t> was;    // 지난 프레임에 움직인 관절 (이제 안 쓰면 기본자세로 돌린다)
  std::vector<anim::JointPose> pose = {};
  std::vector<uint8_t> touched = {};
};

}  // namespace prism::editor
