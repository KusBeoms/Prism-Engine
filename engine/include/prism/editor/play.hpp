// 플레이 (410·411·412): 지금 카메라 자리에서 씬을 돌려 보고, 멈춘 뒤 바뀐 값을 남길지 고른다.
//
// 플레이를 시작하면 활성 씬을 떠 두고(스냅샷), 시뮬레이션은 씬 노드를 기록 없이 바로 고친다.
// 플레이 중에 사람·MCP가 고친 것은 평소처럼 기록에 남는다. 멈추면 그 기록을 모두 되돌리고 씬을 스냅샷으로
// 돌린 뒤, 남기기로 한 값만 기록 하나("플레이에서 남긴 값")로 다시 넣는다. 그래서 되돌리기 한 번에 모두 풀린다.
//
// 시뮬레이션: 고정 1/60초 단계.
//  - body 컴포넌트가 dynamic인 노드는 중력으로 떨어져 땅(지형)·건물 지붕·다른 메시 노드 위에 멈춘다 (축 정렬 상자,
//    돌지 않는다, 옆으로 부딪치지 않는다).
//  - 걷기 플레이어: 눈높이 1.7 m, 반지름 0.3 m, 0.45 m까지 올라선다. 건물·메시 노드 상자 옆면에 막힌다.
//    날기는 중력·충돌이 없다.
//  - 게임(game): 엔진의 플레이어 없이 게임 스크립트가 움직인다 (editor_game.cpp). 실행기 플러그인과는
//    prism/game_abi.h의 C 함수 표로 만난다.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "prism/editor/scene.hpp"
#include "prism/math.hpp"

namespace prism::editor {

inline constexpr double kPlayStep = 1.0 / 60.0;
inline constexpr double kPlayEye = 1.7;
inline constexpr double kPlayRadius = 0.3;
inline constexpr double kPlayStepUp = 0.45;

// 뷰포트가 매 프레임 넣는 입력 (월드 방향, 길이 1 이하)
struct PlayInput {
  DVec3 move{0, 0, 0};
  double up = 0;  // 날기: +1 위, -1 아래
  bool jump = false;
  bool run = false;
};

struct Player {
  DVec3 feet{0, 0, 0};
  DVec3 velocity{0, 0, 0};
  bool on_ground = false;
  DVec3 eye() const { return {feet.x, feet.y + kPlayEye, feet.z}; }
};

// 게임 카메라 (게임 방식에서 3D 뷰가 쓴다)
struct PlayCamera {
  bool on = false;
  DVec3 eye{0, 0, 0};
  double yaw = 0, pitch = 0;  // ViewCamera와 같은 도 (pitch는 내려다보면 +)
  double fov = 60;
};

// 3D 뷰 안의 자리 (왼쪽 위가 0,0, 크기 1이 뷰 전체)
struct PlayRect {
  double x = 0, y = 0, w = 1, h = 1;
};
inline constexpr int kPlayViews = 4;
// 나눈 화면의 기본 자리: 둘은 양옆(rows면 위아래), 셋은 위 하나와 아래 둘, 넷은 바둑판
std::array<PlayRect, kPlayViews> play_split(int views, bool rows);

struct PlayInfo {
  bool active = false;
  bool paused = false;
  std::string scene;
  std::string mode;  // "walk", "fly", "none", "game"
  double time = 0;    // 시뮬레이션 초
  uint64_t frames = 0;  // 고정 단계 수
  Player player;
  DVec3 start{0, 0, 0};  // 플레이어가 시작한 발 자리
  size_t bodies = 0;     // dynamic 몸체 수
  PlayCamera camera;
  // 화면 나누기: views가 2~4면 화면마다 카메라가 있다. 첫째는 camera, 나머지는 more
  int views = 1;
  std::array<PlayCamera, 3> more{};
  std::array<PlayRect, 4> rects{};
};

// 플레이 중 바뀐 노드 (스냅샷과 비교)
struct PlayChange {
  NodeId id = 0;
  std::string name;
  std::string kind;  // "changed", "added", "removed"
  std::vector<std::string> fields;  // 바뀐 것: "name", "parent", 컴포넌트 이름
  bool by_play = false;  // 시뮬레이션이 바꿈
  bool by_edit = false;  // 플레이 중 고침
};

}  // namespace prism::editor
