// 게임 중 길 찾기와 에이전트. 설명은 game_nav.hpp.
#include "game_nav.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "editor_impl.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/state.hpp"

namespace prism::editor {
namespace {

constexpr size_t kCellsPerStep = 5000;    // 고정 단계 하나에 볼 칸 (M4에서 2 ms쯤)
constexpr size_t kQuickCells = 2500;      // 이보다 오래 걸리면 느린 줄로
constexpr size_t kMaxAnswers = 4096;
constexpr int kTilesPerStep = 1;

double flat(DVec3 a, DVec3 b) { return std::hypot(a.x - b.x, a.z - b.z); }
double turn_to(double from, double to) { return std::remainder(to - from, 360.0); }

}  // namespace

GameNav* Editor::play_nav(DVec3 near) {
  PlayData& pd = *play_data_;
  if (!pd.nav) pd.nav = std::make_unique<GameNav>();
  GameNav& g = *pd.nav;
  if (g.built) return &g;
  play_flush_nodes();
  const Scene& sc = *scene(play_info_.scene);
  const Json* comp = nullptr;
  for (const NodeId id : sc.with("navigation"))
    if (const Json& c = sc.get(id)->components["navigation"]; c.is_obj()) {
      comp = &c;
      break;
    }
  g.settings = nav::settings_of(comp ? *comp : Json::object());
  if (!comp) g.settings.center_x = near.x, g.settings.center_z = near.z;  // 설정이 없으면 처음 쓴 자리 둘레 128 m
  play_refresh_obstacles();
  nav_inputs(g.settings, &g.inputs, &g.solids);
  const nav::BuildStats& st = g.mesh.build(g.inputs, g.settings);
  g.built = true;
  pd.nav_dirty = false;
  kernel_.log().write(PRISM_LOG_INFO, "prism.nav", "플레이 길 찾기: 타일 " + std::to_string(st.tiles) + "개, " + std::to_string(int(st.ms)) + " ms");
  return &g;
}

// 멈춘 물체가 생기거나 옮겨지면 그 타일만, 한 단계에 하나씩 다시 잰다
void Editor::play_nav_update() {
  PlayData& pd = *play_data_;
  GameNav& g = *pd.nav;
  if (!g.built) return;
  if (pd.nav_dirty && !g.waiting && g.clock >= g.check) {
    pd.nav_dirty = false;
    g.check = g.clock + 0.25;
    const std::vector<nav::Inputs::Solid> before = std::move(g.inputs.solids);
    nav_inputs(g.settings, &g.inputs, &g.solids, true);
    const std::vector<nav::Inputs::Solid>& now = g.inputs.solids;
    g.waiting = !std::equal(before.begin(), before.end(), now.begin(), now.end(), [](const auto& a, const auto& b) { return a.key == b.key; });
  }
  if (!g.waiting) return;
  const nav::BuildStats& st = g.mesh.build(g.inputs, g.settings, false, kTilesPerStep);
  g.waiting = st.waiting > 0;
  if (st.rebuilt) ++g.serial;
}

uint32_t Editor::play_nav_ask(NodeId agent, DVec3 from, DVec3 to, bool avoid_road, bool partial) {
  GameNav* g = play_nav(from);
  if (!agent && g->answers.size() >= kMaxAnswers) return 0;
  const uint32_t id = g->next;
  g->next = g->next == 0x7fffffff ? 1 : g->next + 1;
  if (!agent) g->answers[id];
  g->queue.push_back({id, agent, from, to, {avoid_road, partial, 400000}});
  return id;
}

void Editor::play_nav_search() {
  GameNav& g = *play_data_->nav;
  const auto start = [&](GameNav::Lane& l) {
    l.serial = g.serial;
    l.search.begin(g.mesh, l.ask->from, l.ask->to, l.ask->options);
  };
  const auto finish = [&](GameNav::Lane& l) {
    const nav::PathSearch::State s = l.search.state();
    const bool found = s == nav::PathSearch::State::Found, partial = s == nav::PathSearch::State::Partial;
    if (!found && (play_data_->nav_dirty || g.waiting) && l.ask->retry++ < 60) {  // 막 열린 문일 수 있다: 칸을 다시 잰 뒤에 또 본다
      g.later.push_back(*l.ask);
      l.ask.reset();
      return;
    }
    if (l.ask->agent) {
      const auto it = g.agents.find(l.ask->agent);
      if (it != g.agents.end() && it->second.ask == l.ask->id) {
        GameAgent& a = it->second;
        a.ask = 0;
        a.at = 1;
        a.serial = l.serial;
        a.asked = l.ask->to;
        if ((found || partial) && l.search.points().size() > 1) {
          a.path = l.search.points();
          a.state = AgentState::Moving;
        } else if (!a.keep) {
          a.path.clear();
          a.state = AgentState::Failed;
        } else {
          a.path.clear();
          a.ask_wait = 1;  // 따라가는 중이면 조금 뒤 다시
        }
      }
    } else if (auto it = g.answers.find(l.ask->id); it != g.answers.end()) {
      it->second = {true, found ? 1 : partial ? 2 : -1, found || partial ? l.search.points() : std::vector<DVec3>{}};
    }
    l.ask.reset();
  };
  const auto spend = [&](GameNav::Lane& l, size_t cells) {
    if (l.serial != g.serial) start(l);  // 도는 사이 칸이 바뀌었다
    size_t left = cells;
    l.search.run(g.mesh, left);
    if (l.search.state() != nav::PathSearch::State::Running) finish(l);
    return cells - left;
  };
  g.queue.insert(g.queue.end(), g.later.begin(), g.later.end());
  g.later.clear();
  size_t budget = kCellsPerStep;
  if (g.slow.ask) budget -= std::min(budget, spend(g.slow, kCellsPerStep / 2));
  for (int n = 0; n < 64 && budget > 0; ++n) {
    if (!g.quick.ask) {
      if (g.queue.empty()) break;
      g.quick.ask = g.queue.front();
      g.queue.pop_front();
      if (g.quick.ask->agent) {  // 그새 다른 곳으로 가라고 했으면 버린다
        const auto it = g.agents.find(g.quick.ask->agent);
        if (it == g.agents.end() || it->second.ask != g.quick.ask->id) {
          g.quick.ask.reset();
          continue;
        }
      }
      start(g.quick);
    }
    const size_t cells = g.slow.ask ? budget : std::min(budget, std::max<size_t>(1, kQuickCells - std::min(kQuickCells - 1, g.quick.search.expanded())));
    budget -= std::min(budget, std::max<size_t>(1, spend(g.quick, cells)));
    if (g.quick.ask && !g.slow.ask && g.quick.search.expanded() >= kQuickCells) std::swap(g.quick, g.slow);
  }
}

int Editor::play_agent_go(NodeId id, const DVec3* to, NodeId target, double reach, bool keep) {
  PlayData& pd = *play_data_;
  if (!pd.nav) return 0;
  const auto it = pd.nav->agents.find(id);
  const auto ch = pd.characters.find(id);
  if (it == pd.nav->agents.end() || ch == pd.characters.end()) return 0;
  GameAgent& a = it->second;
  a.target = target;
  if (to) a.goal = *to;
  else if (!play_agent_target(a)) return 0;
  a.keep = keep && target;
  a.stop_at = std::isfinite(reach) ? std::clamp(reach, 0.01, 1000.0) : a.reach;
  a.ticket = a.ticket == 0x7fffffff ? 1 : a.ticket + 1;
  a.tries = 0;
  a.mark = ch->second.feet;
  a.mark_t = 0;
  a.ask_wait = 0;
  play_nav(ch->second.feet);
  play_agent_route(a, ch->second.feet);
  return int(a.ticket);
}

// 따라가는 노드의 자리를 목표로. 없어졌으면 거짓
bool Editor::play_agent_target(GameAgent& a) {
  if (!a.target) return true;
  PlayData& pd = *play_data_;
  if (const auto it = pd.characters.find(a.target); it != pd.characters.end()) {
    a.goal = it->second.feet;
    return true;
  }
  const Scene& sc = *scene(play_info_.scene);
  if (!sc.has(a.target)) return false;
  a.goal = node_world(sc, a.target).t;
  return true;
}

// 곧게 갈 수 있으면 바로, 아니면 길을 찾는다 (찾는 동안은 가던 길로 간다)
void Editor::play_agent_route(GameAgent& a, DVec3 feet) {
  GameNav& g = *play_data_->nav;
  a.ask = 0;
  const auto here = g.mesh.spot(feet, 1.5), there = g.mesh.spot(a.goal, 3);
  if (here && there && flat(feet, there->p) < 40) {
    nav::NavMesh::Ref end;
    if (g.mesh.walk_line(here->ref, feet, there->p, false, &end) && end == there->ref) {
      a.path.assign({feet, there->p});
      a.at = 1;
      a.serial = g.serial;
      a.asked = a.goal;
      a.state = AgentState::Moving;
      return;
    }
  }
  a.ask = play_nav_ask(a.id, feet, a.goal, true, true);
  if (a.state != AgentState::Moving || a.path.empty()) {
    a.path.clear();
    a.state = AgentState::Searching;
  }
}

void Editor::play_agents(double dt) {
  PlayData& pd = *play_data_;
  if (!pd.nav) return;
  GameNav& g = *pd.nav;
  g.clock += dt;
  play_nav_update();
  play_nav_search();
  if (g.agents.empty()) return;
  const Scene& sc = *scene(play_info_.scene);
  const int64_t tick = std::llround(g.clock / dt);
  g.movers.clear();
  g.rows.clear();
  for (auto it = g.agents.begin(); it != g.agents.end();) {
    GameAgent& a = it->second;
    const auto ch = pd.characters.find(a.id);
    if (ch == pd.characters.end() || !sc.has(a.id)) {
      it = g.agents.erase(it);
      continue;
    }
    ++it;
    if (!pd.off.empty() && effective_flags(sc, a.id).off) continue;
    PlayData::Character& c = ch->second;
    const bool turn = (tick + int64_t(a.id)) % 6 == 0;  // 무거운 것은 0.1초마다, 나눠서
    bool going = a.state == AgentState::Searching || a.state == AgentState::Moving;
    if (going || a.keep) {
      if (turn && a.target && !play_agent_target(a)) {
        a.target = 0;
        a.keep = false;
        a.path.clear();
        a.ask = 0;
        a.state = AgentState::Failed;
        going = false;
      }
      const double left = flat(c.feet, a.goal);
      const bool close = left <= a.stop_at && std::abs(c.feet.y - a.goal.y) < std::max(1.0, a.height);
      if (close) {
        if (going) a.state = AgentState::Arrived;
        a.path.clear();
        a.ask = 0;
        going = false;
      } else if (a.keep && !going && left > a.stop_at + 0.25) {
        a.state = AgentState::Searching;
        going = true;
      }
      if (going && turn) {
        a.ask_wait = std::max(0.0, a.ask_wait - 6 * dt);
        const double drift = flat(a.goal, a.asked);
        bool again = !a.ask && a.ask_wait <= 0 && (a.path.empty() || drift > std::max(0.3, left * 0.15));
        if (!again && !a.path.empty() && a.serial != g.serial) {  // 칸이 바뀌었다: 남은 길이 아직 열려 있나
          a.serial = g.serial;
          DVec3 from = c.feet;
          for (size_t k = a.at; k < a.path.size() && !again; ++k) {
            const auto s = g.mesh.spot(from, 1);
            again = !s || !g.mesh.walk_line(s->ref, from, a.path[k], true);
            from = a.path[k];
          }
        }
        if (again) play_agent_route(a, c.feet);
      }
    }
    // 길 위의 다음 점으로
    double wx = 0, wz = 0, gx = 0, gz = 0;
    if (going && a.at < a.path.size()) {
      while (a.at + 1 < a.path.size()) {
        const DVec3& p = a.path[a.at];
        bool next = flat(c.feet, p) < std::max(0.15, a.radius * 0.6);
        if (!next && turn && flat(c.feet, p) < 2.5) {  // 피하느라 벗어났어도 다음 점이 보이면 그리로
          const auto s = g.mesh.spot(c.feet, 0.5);
          next = s && g.mesh.walk_line(s->ref, c.feet, a.path[a.at + 1], false);
        }
        if (!next) break;
        ++a.at;
      }
      const DVec3 p = a.path[a.at];
      const double d = flat(c.feet, p);
      const bool last = a.at + 1 == a.path.size();
      double v = a.speed;
      if (last) {
        v = std::min(v, 0.55 * std::sqrt(2 * a.accel * std::max(0.0, d)) + 0.05);  // 도는 반지름이 남은 거리보다 작게 (목표를 맴돌지 않는다)
        if (d < std::max(0.12, std::min(0.3, a.stop_at))) {  // 길 끝. 목표가 갈 수 없는 데면 여기까지다
          if (!a.ask && flat(p, a.asked) > a.stop_at + 0.3) {
            a.state = a.keep ? AgentState::Searching : AgentState::Failed;
            a.ask_wait = 1;
          } else if (!a.ask && flat(a.goal, a.asked) < 0.3 && !a.keep) {
            a.state = AgentState::Arrived;
          }
          a.path.clear();
          v = 0;
        }
      }
      if (d > 1e-6) wx = (p.x - c.feet.x) / d * v, wz = (p.z - c.feet.z) / d * v;
      gx = wx, gz = wz;
      if (a.side > 0 && (!last || d > 1.5)) {  // 모두 같은 쪽으로 비키면 마주 막힌 줄이 풀린다
        a.side -= dt;
        const double k = std::numbers::sqrt2 / 2, x = wx, z = wz;
        wx = (x - z) * k, wz = (x + z) * k;
      }
      // 못 나아가면 다시 찾고, 네 번이면 그만둔다
      a.mark_t += dt;
      if (a.mark_t >= 1) {
        if (flat(c.feet, a.mark) < a.speed * 0.15) {
          size_t same = 0;
          for (const auto& [oid, o] : g.agents)
            if (o.state != AgentState::Idle && flat(o.goal, a.goal) < 0.5) ++same;
          if (same > 1 && flat(c.feet, a.goal) < a.stop_at + 2.5 * a.radius * std::sqrt(double(same)) + a.radius) {
            a.state = AgentState::Arrived;  // 여럿이 한 점에 모였다: 가장자리도 닿은 것이다
            a.path.clear();
            wx = wz = 0;
          } else if (++a.tries >= (a.crowded ? 20 : 4) && !a.keep) {
            a.state = AgentState::Failed;
            a.path.clear();
            wx = wz = 0;
          } else {
            if (a.crowded) a.side = 0.5 + 0.25 * double((a.id + NodeId(a.tries)) % 4);
            play_agent_route(a, c.feet);
          }
        } else {
          a.tries = 0;
        }
        a.mark = c.feet;
        a.mark_t = 0;
      }
    }
    const double dvx = wx - a.vx, dvz = wz - a.vz, dv = std::hypot(dvx, dvz), can = a.accel * dt, k = dv > can ? can / dv : 1;
    a.vx += dvx * k;
    a.vz += dvz * k;
    nav::Mover m;
    m.x = c.feet.x, m.y = c.feet.y, m.z = c.feet.z;
    m.vx = c.vel.x, m.vz = c.vel.z;
    m.wx = a.vx, m.wz = a.vz;
    m.gx = gx, m.gz = gz;
    m.radius = a.radius + 0.05, m.height = a.height, m.max_speed = std::max(a.speed, 0.1);
    m.yields = a.avoid;
    if (c.ground)  // 비키다 발판에서 떨어지거나 벽에 붙지 않게 막힌 쪽을 알려 준다
      if (const auto s = g.mesh.spot(c.feet, 0.3)) {
        const double r = std::max(0.3, g.settings.cell * 0.6);
        static constexpr double kC = 0.70710678118654752;
        static constexpr double kDir[8][2] = {{1, 0}, {kC, kC}, {0, 1}, {-kC, kC}, {-1, 0}, {-kC, -kC}, {0, -1}, {kC, -kC}};
        for (int w = 0; w < 8; ++w)
          if (!g.mesh.walk_line(s->ref, c.feet, c.feet + DVec3{kDir[w][0] * r, 0, kDir[w][1] * r}, true)) m.walls |= uint8_t(1 << w);
      }
    g.movers.push_back(m);
    g.rows.push_back(&a);
  }
  const size_t own = g.movers.size();
  for (const auto& [id, c] : pd.characters) {  // 사람이 모는 캐릭터
    if (g.agents.count(id) || (!pd.off.empty() && effective_flags(sc, id).off)) continue;
    nav::Mover m;
    m.x = c.feet.x, m.y = c.feet.y, m.z = c.feet.z;
    m.vx = c.vel.x, m.vz = c.vel.z;
    m.radius = c.radius + 0.05, m.height = c.height, m.yields = false;
    g.movers.push_back(m);
  }
  g.avoider.solve(g.movers);
  for (size_t i = 0; i < own; ++i) {
    GameAgent& a = *g.rows[i];
    const nav::Mover& m = g.movers[i];
    PlayData::Character& c = pd.characters.find(a.id)->second;
    double vx = m.ox, vz = m.oz;
    a.crowded = std::hypot(vx - m.wx, vz - m.wz) > 0.3 * std::max(0.1, std::hypot(m.wx, m.wz));
    if (std::hypot(vx, vz) < 0.03) vx = vz = 0;
    c.wish = {vx, 0, vz};
    if (a.turn > 0 && std::hypot(vx, vz) > 0.3) {
      if (!c.yaw) c.yaw = a.yaw = node_trs(*sc.get(a.id)).rotation.y;
      const double want = std::atan2(-vx, -vz) / xf::kDeg, step = a.turn * dt;
      a.yaw += std::clamp(turn_to(a.yaw, want), -step, step);
      c.yaw = a.yaw = std::remainder(a.yaw, 360.0);
    } else if (c.yaw) {
      c.yaw.reset();  // 서 있는 동안은 스크립트가 돌릴 수 있다
    }
  }
}

const nav::NavMesh& Editor::shown_nav() const {
  return play_data_ && play_data_->nav && play_data_->nav->built ? play_data_->nav->mesh : nav_->mesh;
}

std::vector<AgentInfo> Editor::nav_agents() const {
  std::vector<AgentInfo> out;
  if (!play_data_ || !play_data_->nav) return out;
  static constexpr const char* kNames[] = {"idle", "searching", "moving", "arrived", "failed"};
  for (const auto& [id, a] : play_data_->nav->agents) {
    const auto c = play_data_->characters.find(id);
    if (c == play_data_->characters.end()) continue;
    AgentInfo i{id, kNames[int(a.state)], c->second.feet, a.goal, a.target, std::hypot(c->second.vel.x, c->second.vel.z), {}};
    for (size_t k = a.at; k < a.path.size(); ++k) i.path.push_back(a.path[k]);
    out.push_back(std::move(i));
  }
  return out;
}

}  // namespace prism::editor
