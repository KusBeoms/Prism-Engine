// 게임 중 길 찾기와 길을 따라 걷는 에이전트 (editor_game_nav.cpp). 캐릭터 위에서 돈다: 에이전트는 갈 빠르기만 정하고
// 벽·계단·중력은 play_characters가 맡는다. 고정 단계에서만 바뀌고, 찾는 양은 시간이 아니라 칸 수로 나눠 늘 같은 결과가 난다.
#pragma once

#include <deque>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "prism/editor/nav.hpp"
#include "prism/editor/nav_avoid.hpp"
#include "prism/editor/physics.hpp"

namespace prism::editor {

enum class AgentState : int { Idle = 0, Searching = 1, Moving = 2, Arrived = 3, Failed = 4 };

struct GameAgent {
  NodeId id = 0;
  double speed = 3.5, accel = 20, turn = 540, reach = 0.3, radius = 0.35, height = 1.75;
  bool avoid = true;
  AgentState state = AgentState::Idle;
  uint32_t ticket = 0;         // goTo마다 는다
  DVec3 goal{0, 0, 0};
  NodeId target = 0;           // 따라가는 노드
  bool keep = false;           // 닿아도 계속 따라간다
  double stop_at = 0.3;        // 이번 목표에 이만큼 가까우면 닿은 것
  std::vector<DVec3> path;
  size_t at = 0;
  DVec3 asked{0, 0, 0};        // 길을 찾은 때의 목표
  uint32_t ask = 0;            // 기다리는 길 찾기
  uint64_t serial = 0;         // 길을 찾은 때의 칸
  double vx = 0, vz = 0;       // 피하기 전 빠르기
  DVec3 mark{0, 0, 0};         // 막혔는지 재는 자리
  double mark_t = 0, yaw = 0, ask_wait = 0;
  int tries = 0;
  double side = 0;             // 마주 막혀 오른쪽으로 비켜 도는 남은 시간
  bool crowded = false;        // 지난 단계에 다른 것에 막혔다
};

struct GameNav {
  nav::NavMesh mesh;
  nav::Settings settings;
  nav::Inputs inputs;
  phys::World solids;
  bool built = false, warned = false;
  bool waiting = false;         // 다시 잴 타일이 남았다
  uint64_t serial = 1;
  double check = 0;             // 물체가 바뀌었는지 다음에 볼 시각
  std::map<NodeId, GameAgent> agents;
  std::vector<nav::Mover> movers;
  std::vector<GameAgent*> rows;
  nav::Avoider avoider;
  double clock = 0;
  uint64_t random = 0x9e3779b97f4a7c15ull;
  nav::PathSearch stroll;  // nav.random이 쓰는 찾기 (메모리를 되쓴다)
  struct Ask {
    uint32_t id = 0;
    NodeId agent = 0;           // 0이면 스크립트의 nav.path
    DVec3 from, to;
    nav::PathSearch::Options options;
    int retry = 0;
  };
  std::deque<Ask> queue;
  std::vector<Ask> later;       // 다음 단계에 다시 볼 것
  struct Lane {
    nav::PathSearch search;
    std::optional<Ask> ask;
    uint64_t serial = 0;
  };
  Lane quick, slow;             // 오래 걸리는 것은 slow로 옮겨 나머지를 막지 않는다
  uint32_t next = 1;
  struct Answer {
    bool done = false;
    int state = 0;              // 1 다 감, 2 가까운 데까지, -1 없음
    std::vector<DVec3> points;
  };
  std::map<uint32_t, Answer> answers;  // 스크립트가 가져갈 것
};

}  // namespace prism::editor
