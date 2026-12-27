// 게임 방식 플레이: 스크립트 실행기(prism/game_abi.h)에 주는 함수, 캐릭터 이동, 접촉 알림, input.send와 physics.raycast.
#include <algorithm>
#include <cstddef>
#include <cmath>
#include <cstring>
#include <ctime>
#include <optional>
#include <span>

#include "editor_impl.hpp"
#include "prism/editor/anim_graph.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/joints.hpp"
#include "prism/editor/schema.hpp"
#include "prism/editor/colliders.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/state.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

constexpr double kGravity = 9.81;
constexpr double kWalkable = 0.6;    // 디딜 수 있는 면의 법선 y (약 53도)
constexpr double kTouchGap = 0.1;    // 이만큼(초) 안 닿으면 떨어진 것

DVec3 vec(const double v[3]) { return {v[0], v[1], v[2]}; }
void put(double out[3], DVec3 v) {
  out[0] = v.x;
  out[1] = v.y;
  out[2] = v.z;
}
bool finite(const double v[3]) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); }
Json num3(DVec3 v) {
  Json a = Json::array();
  for (double x : {v.x, v.y, v.z}) a.push(std::round(x * 10000.0) / 10000.0);
  return a;
}

// 월드에 광선. skip(번호)가 참인 몸체는 지나간다. body는 맞은 번호 (땅이면 -1)
template <class Skip>
bool cast(const phys::World& w, DVec3 from, DVec3 dir, double max, Skip&& skip, phys::RayHit* hit, int* body) {
  bool found = false;
  phys::RayHit h;
  if (phys::raycast_ground(w, from, dir, max, &h)) {
    *hit = h;
    *body = -1;
    max = h.t + 1e-6;  // 땅에 딱 맞춰 놓은 바닥이면 바닥 노드를 고른다
    found = true;
  }
  static thread_local std::vector<uint32_t> near;
  near.clear();
  w.tree.query(from, dir, max, near);
  std::sort(near.begin(), near.end());
  for (const size_t i : near) {
    if (skip(i)) continue;
    if (!phys::raycast(w.bodies[i], from, dir, max, &h)) continue;
    *hit = h;
    *body = int(i);
    max = h.t;
    found = true;
  }
  return found;
}

struct Found {
  int body;  // -1 땅, 트리거면 -2 - 번호
  phys::RayHit hit;
};
// 모양 질의: 가까운 차례로. skip(번호)가 참인 몸체는 지나간다
template <class Skip>
std::vector<Found> ask(const phys::World& w, std::span<const NodeBody> triggers, const PrismGameQuery& q, Skip&& skip) {
  std::vector<Found> out;
  const DVec3 at = vec(q.at), motion = vec(q.motion);
  const double far = xf::length(motion);
  const bool ray = q.shape == PRISM_GAME_RAY;
  const phys::Probe p = q.shape == PRISM_GAME_BOX       ? phys::Probe::box(at, vec(q.size), xf::euler_deg(vec(q.rotation)))
                        : q.shape == PRISM_GAME_CAPSULE ? phys::Probe::capsule(at, vec(q.size), q.radius)
                                                        : phys::Probe::sphere(at, q.radius);
  auto test = [&](const phys::Body& b, int id) {
    if (!(q.layers >> (b.layer & 31) & 1)) return;
    Found f{id, {}};
    if (ray ? phys::raycast(b, at, motion * (1 / far), far, &f.hit) : far > 0 ? phys::sweep(p, motion, b, &f.hit) : phys::overlaps(p, b)) {
      if (!ray && far <= 0) f.hit = {0, b.pos, {0, 1, 0}};
      out.push_back(f);
    }
  };
  xf::Box box;
  for (int i = 0; i < p.count; ++i)
    for (const DVec3& c : {p.points[size_t(i)], p.points[size_t(i)] + motion}) {
      box.add(c - DVec3{p.r, p.r, p.r});
      box.add(c + DVec3{p.r, p.r, p.r});
    }
  std::vector<uint32_t> near;
  if (ray) w.tree.query(at, motion * (1 / far), far, near);
  else w.tree.query(box, near);
  std::sort(near.begin(), near.end());
  for (const uint32_t i : near)
    if (!skip(w.bodies[i].id)) test(w.bodies[i], int(i));
  if (q.triggers)
    for (size_t i = 0; i < triggers.size(); ++i)
      if (!triggers[i].body.off && !skip(triggers[i].id)) test(triggers[i].body, -2 - int(i));
  if (q.layers & 1) {
    Found f{-1, {}};
    if (ray ? phys::raycast_ground(w, at, motion * (1 / far), far, &f.hit) : phys::sweep_ground(w, p, motion, &f.hit)) out.push_back(f);
  }
  // 같은 자리면 노드를 땅보다 먼저 (땅에 딱 맞춰 놓은 바닥)
  std::stable_sort(out.begin(), out.end(), [](const Found& a, const Found& b) { return a.hit.t + (a.body == -1 ? 1e-6 : 0) < b.hit.t + (b.body == -1 ? 1e-6 : 0); });
  if (!q.all && out.size() > 1) out.resize(1);
  return out;
}
bool good(const PrismGameQuery& q) {
  for (const double* v : {q.at, q.size, q.rotation, q.motion})
    if (!finite(v)) return false;
  if (!std::isfinite(q.radius) || q.radius < 0 || xf::length(vec(q.motion)) > 1e5) return false;
  if (q.shape == PRISM_GAME_RAY) return xf::length(vec(q.motion)) > 1e-9;
  if (q.shape == PRISM_GAME_BOX) return q.size[0] > 0 && q.size[1] > 0 && q.size[2] > 0;
  return (q.shape == PRISM_GAME_SPHERE || q.shape == PRISM_GAME_CAPSULE) && q.radius > 0;
}

}  // namespace

// ---------------------------------------------------------------- 캐릭터

// 노드를 발 자리에 놓는다
void Editor::play_place_character(NodeId id) {
  PlayData& pd = *play_data_;
  PlayData::Character& c = pd.characters.at(id);
  Scene* sc = scene(play_info_.scene);
  // 노드 원점을 발 위 origin에
  const Node* n = sc->get(c.id);
  DVec3 p = c.feet + DVec3{0, c.origin, 0};
  if (n->parent) p = xf::inverse(node_world(*sc, n->parent)).point(p);
  if (pd.live_rev != sc->revision()) {
    pd.live.clear();
    pd.live_rev = sc->revision();
  }
  auto [li, fresh] = pd.live.try_emplace(c.id);
  if (fresh) li->second.trs = node_trs(*n);
  li->second.trs.position = p;
  if (c.yaw) li->second.trs.rotation = {0, *c.yaw, 0};
  if (!li->second.dirty) pd.live_moved.push_back(c.id);
  li->second.dirty = true;
  pd.live_dirty = true;
}

// 캐릭터 몸은 발에서 step 위부터 머리까지 놓인 구 몇 개다. 발 쪽은 비워 두고 아래로 쏜 광선으로 디딘다:
// 계단과 경사를 따로 다루지 않아도 step 높이까지 올라선다.
// 캐릭터 하나의 한 걸음. replay면 온라인에서 지난 걸음을 다시 걷는 것: 남을 밀거나 닿은 일을 남기지 않는다. 옮겼으면 true
bool Editor::play_character_step(NodeId id, double dt, bool replay) {
  PlayData& pd = *play_data_;
  PlayData::Character& c = pd.characters.at(id);
  Scene* sc = scene(play_info_.scene);
  phys::World& w = pd.world;
  std::vector<phys::Contact> cs;
  static thread_local std::vector<uint32_t> near;
  phys::Body ball;
  ball.layer = uint8_t(std::max(0, layer_index(*sc, sc->get(c.id)->components["collider"].str("layer"))));
  auto own = [&](size_t i) { return pd.body_owner[i] == c.id || !w.meets(ball, w.bodies[i]); };
  if (c.puppet) c.root = {0, 0, 0};  // 온라인에서는 입력만으로 움직여야 두 컴퓨터의 결과가 같다
  c.vel.x = c.wish.x + c.root.x / dt;
  c.vel.z = c.wish.z + c.root.z / dt;
  c.root = {0, 0, 0};
  const bool jumping = c.jump > 0;
  if (jumping) c.vel.y = c.jump;
  c.jump = 0;
  if (jumping) c.ground = false;
  c.vel.y -= kGravity * c.gravity * dt;
  DVec3 next = c.feet + c.vel * dt;
  // 몸: 벽과 천장에서 밀려난다
  ball.col.shape = phys::Shape::Sphere;
  ball.col.radius = c.radius;
  const double low = std::min(c.step + c.radius, c.height - c.radius), high = std::max(low, c.height - c.radius);
  const int balls = std::max(1, int(std::ceil((high - low) / c.radius)) + 1);
  for (int iter = 0; iter < 4; ++iter) {
    bool pushed = false;
    for (int k = 0; k < balls; ++k) {
      const double up = balls > 1 ? low + (high - low) * k / (balls - 1) : low;
      ball.pos = next + DVec3{0, up, 0};
      near.clear();
      const DVec3 wide{c.radius + 0.5, c.radius + 0.5, c.radius + 0.5};  // 밀리는 동안에도 쓸 수 있게 넉넉히
      w.tree.query({ball.pos - wide, ball.pos + wide}, near);
      std::sort(near.begin(), near.end());
      for (const size_t i : near) {
        const xf::Box& b = w.boxes[i];
        const DVec3 p = ball.pos;
        if (p.x + c.radius < b.lo.x || p.x - c.radius > b.hi.x || p.y + c.radius < b.lo.y || p.y - c.radius > b.hi.y ||
            p.z + c.radius < b.lo.z || p.z - c.radius > b.hi.z || own(i))
          continue;
        cs.clear();
        phys::contacts_between(ball, w.bodies[i], cs);
        if (cs.empty()) continue;
        const phys::Contact& deep = *std::max_element(cs.begin(), cs.end(), [](auto& a, auto& b2) { return a.depth < b2.depth; });
        DVec3 n = deep.normal;
        if (std::abs(n.y) < 0.7) n.y = 0;  // 벽은 옆으로만 민다
        const double l = xf::length(n);
        if (l < 1e-6) continue;
        n = n * (1.0 / l);
        next = next + n * deep.depth;
        ball.pos = ball.pos + n * deep.depth;
        pushed = true;
        const double into = -(c.vel.x * n.x + c.vel.y * n.y + c.vel.z * n.z);
        if (n.y < -0.5 && c.vel.y > 0) c.vel.y = 0;
        if (iter == 0 && !replay) {
          pd.char_contacts.push_back(deep);
          pd.char_contacts.back().b = int(i);
          pd.char_contacts.back().approach = std::max(0.0, into);
          pd.char_contact_nodes.push_back(c.id);
        }
        phys::Body& o = w.bodies[i];
        if (o.dynamic && into > 0 && !replay) {  // 움직이는 몸체는 밀어 준다: 걷는 빠르기까지만
          const double away = -xf::dot(o.vel, n);
          if (away < into) o.vel = o.vel - n * ((into - away) * std::min(1.0, 20.0 / o.mass));
          o.sleeping = false;
          o.still = 0;
        }
      }
    }
    if (!pushed) break;
  }
  // 발: 아래로 다섯 줄을 쏴 가장 높은 디딜 자리
  const double top = std::max(c.feet.y, next.y) + c.step;
  const double reach = top - next.y + (c.ground ? c.step : 0.0) + 1e-3;
  double g = -1e300;
  int under = -2;
  phys::RayHit best;
  for (int k = 0; k < 5; ++k) {
    const double r = c.radius * 0.6;
    const DVec3 from{next.x + (k == 1 ? r : k == 2 ? -r : 0), top, next.z + (k == 3 ? r : k == 4 ? -r : 0)};
    phys::RayHit h;
    int body = -2;
    if (!cast(w, from, {0, -1, 0}, reach, own, &h, &body) || h.normal.y < kWalkable || h.point.y <= g) continue;
    g = h.point.y;
    under = body;
    best = h;
  }
  if (under != -2 && c.vel.y <= 0) {
    if (under >= 0) {  // 움직이는 발판을 따라간다
      const phys::Body& o = w.bodies[size_t(under)];
      if (o.kinematic) next = next + o.vel * dt;
    }
    if (!replay) {
      phys::Contact k;
      k.b = under;
      k.point = best.point;
      k.normal = best.normal;
      k.approach = std::max(0.0, -c.vel.y);
      pd.char_contacts.push_back(k);
      pd.char_contact_nodes.push_back(c.id);
    }
    next.y = g;
    c.vel.y = 0;
    c.ground = true;
  } else {
    c.ground = false;
  }
  if (xf::length(next - c.feet) < 1e-9) return false;
  c.vel.x = (next.x - c.feet.x) / dt;  // 막힌 만큼 뺀 진짜 빠르기
  c.vel.z = (next.z - c.feet.z) / dt;
  c.feet = next;
  play_place_character(id);
  return true;
}

void Editor::play_characters(double dt) {
  PlayData& pd = *play_data_;
  Scene* sc = scene(play_info_.scene);
  bool moved = false;
  for (auto it = pd.characters.begin(); it != pd.characters.end();) {
    PlayData::Character& c = it->second;
    if (!sc->has(c.id)) {
      it = pd.characters.erase(it);
      continue;
    }
    ++it;
    if (c.limp || c.puppet || (!pd.off.empty() && effective_flags(*sc, c.id).off)) continue;
    moved |= play_character_step(c.id, dt, false);
  }
  if (moved) play_flush_nodes();
}

// ---------------------------------------------------------------- 노드 쓰기

void Editor::play_pose_nodes(NodeId id) {
  PlayData& pd = *play_data_;
  const Scene& sc = *scene(play_info_.scene);
  if (auto it = pd.body_of.find(id); it != pd.body_of.end()) {
    const auto [trigger, i] = it->second;
    NodeBody& nb = trigger ? pd.triggers[i] : pd.world_nodes[i];
    phys::Body& b = trigger ? nb.body : pd.world.bodies[i];
    nb.body = b;
    if (!pose_body(sc, nb)) {
      pd.world_built = false;  // 크기가 바뀌었다: 다음 단계에 새로 만든다
    } else {
      b.pos = nb.body.pos;
      b.rot = nb.body.rot;
      b.sleeping = false;
      b.still = 0;
      if (!trigger) pd.world.touch(i);
      if (!trigger && !b.dynamic && !b.kinematic && !pd.body_owner[i]) pd.nav_dirty = true;  // 문처럼 옮겨진 벽
    }
  }
  if (const Node* n = sc.get(id))
    for (NodeId c : n->children) play_pose_nodes(c);
}

// from에서 아래로 reach 안의 디딜 자리 (own과 그 아래의 몸체는 지나간다)
bool Editor::play_ground_under(DVec3 from, double reach, NodeId own, DVec3* point, DVec3* normal) {
  PlayData& pd = *play_data_;
  const Scene& sc = *scene(play_info_.scene);
  if (!pd.world_built || reach <= 0) return false;
  phys::RayHit h;
  int body = -2;
  const auto skip = [&](size_t i) {
    const NodeId id = pd.world_nodes[i].id;
    return pd.world.bodies[i].off || pd.body_owner[i] == own || id == own || sc.is_ancestor(own, id);
  };
  if (!cast(pd.world, from, {0, -1, 0}, reach, skip, &h, &body) || h.normal.y < kWalkable) return false;
  *point = h.point;
  *normal = h.normal;
  return true;
}

// 노드를 부모 좌표로 by만큼 옮긴다 (스크립트가 자리를 고친 것과 같은 길)
void Editor::play_move_node(NodeId id, DVec3 by) {
  PlayData& pd = *play_data_;
  const Scene& sc = *scene(play_info_.scene);
  if (pd.live_rev != sc.revision()) {
    play_flush_nodes();
    pd.live.clear();
    pd.live_rev = sc.revision();
  }
  auto [it, fresh] = pd.live.try_emplace(id);
  if (fresh) it->second.trs = node_trs(*sc.get(id));
  it->second.trs.position = it->second.trs.position + by;
  if (!it->second.dirty) pd.live_moved.push_back(id);
  it->second.dirty = pd.live_dirty = true;
}

void Editor::play_flush_nodes() {
  PlayData& pd = *play_data_;
  Scene* sc = scene(play_info_.scene);
  if (!sc || !pd.live_dirty) return;
  pd.live_dirty = false;
  const bool synced = pd.world_built && pd.world_rev == sc->revision();
  for (const NodeId id : pd.live_moved) {
    const auto it = pd.live.find(id);
    if (it == pd.live.end() || !it->second.dirty) continue;
    PlayData::Live& l = it->second;
    l.dirty = false;
    const Node* n = sc->get(id);
    if (!n) continue;
    const auto& [p, r, s] = l.trs;
    sc->set_pose(id, {p.x, p.y, p.z, r.x, r.y, r.z, s.x, s.y, s.z});
    pd.sim_nodes.insert(id);
    if (synced) play_pose_nodes(id);
  }
  pd.live_moved.clear();
  // 옮기기만 했으면 물리 월드를 다시 만들지 않는다
  if (synced && pd.world_built) pd.world_rev = pd.obstacles_rev = sc->revision();
  pd.live_rev = sc->revision();
}

// ---------------------------------------------------------------- 접촉

void Editor::play_contacts() {
  PlayData& pd = *play_data_;
  const double now = play_info_.time;
  auto touch = [&](NodeId a, NodeId b, DVec3 point, DVec3 normal, double speed, bool trigger) {
    if (a == b) return;
    const bool flip = a > b;
    auto [it, fresh] = pd.touches.try_emplace(flip ? std::pair{b, a} : std::pair{a, b});
    it->second.last = now;
    it->second.trigger = trigger;
    if (fresh) pd.touch_events.push_back({flip ? b : a, flip ? a : b, point, flip ? -normal : normal, speed, trigger, true});
  };
  auto node_at = [&](int i) { return i < 0 ? NodeId(0) : pd.world_nodes[size_t(i)].id; };
  for (const phys::Contact& c : pd.world.contacts) touch(node_at(c.a), node_at(c.b), c.point, c.normal, c.approach, false);
  for (size_t i = 0; i < pd.char_contacts.size(); ++i) {
    const phys::Contact& c = pd.char_contacts[i];
    touch(pd.char_contact_nodes[i], node_at(c.b), c.point, c.normal, c.approach, false);
  }
  pd.char_contacts.clear();
  pd.char_contact_nodes.clear();
  if (!pd.triggers.empty()) {
    std::vector<phys::Contact> cs;
    for (NodeBody& t : pd.triggers) {
      if (t.body.off) continue;
      const xf::Box tb = phys::world_bounds(t.body);
      auto near = [&](const xf::Box& b) {
        return b.lo.x <= tb.hi.x && tb.lo.x <= b.hi.x && b.lo.y <= tb.hi.y && tb.lo.y <= b.hi.y && b.lo.z <= tb.hi.z && tb.lo.z <= b.hi.z;
      };
      for (const auto& [id, c] : pd.characters) {
        phys::Body ball;
        ball.layer = uint8_t(std::max(0, layer_index(*scene(play_info_.scene), scene(play_info_.scene)->has(id) ? scene(play_info_.scene)->get(id)->components["collider"].str("layer") : std::string())));
        if (!pd.world.meets(ball, t.body)) continue;
        ball.col.shape = phys::Shape::Sphere;
        ball.col.radius = c.radius;
        const double lo = c.radius, hi = std::max(lo, c.height - c.radius);
        const int n = int(std::ceil((hi - lo) / c.radius)) + 1;
        for (int k = 0; k < n; ++k) {
          ball.pos = c.feet + DVec3{0, n > 1 ? lo + (hi - lo) * k / (n - 1) : lo, 0};
          if (!near(phys::world_bounds(ball))) continue;
          cs.clear();
          phys::contacts_between(ball, t.body, cs);
          if (cs.empty()) continue;
          touch(id, t.id, cs[0].point, cs[0].normal, xf::length(c.vel), true);
          break;
        }
      }
      for (size_t i = 0; i < pd.world.bodies.size(); ++i) {
        const phys::Body& b = pd.world.bodies[i];
        if ((!b.dynamic && !b.kinematic) || !pd.world.meets(b, t.body)) continue;
        const DVec3 went = b.pos - b.from;
        const xf::Box& now_box = pd.world.boxes[i];
        const double thin = std::min({now_box.size().x, now_box.size().y, now_box.size().z}) * 0.5;
        const bool fast = !b.sleeping && xf::length(went) > thin;
        if (fast) {  // 한 단계에 얇은 트리거(골라인)를 지나칠 수 있다: 온 길로 본다
          xf::Box path = now_box;
          path.add(now_box.lo - went);
          path.add(now_box.hi - went);
          if (!near(path)) continue;
          phys::RayHit h;
          if (phys::sweep(phys::Probe::sphere(now_box.center() - went, thin), went, t.body, &h))
            touch(pd.world_nodes[i].id, t.id, h.point, h.normal, xf::length(b.vel), true);
          continue;
        }
        if (!near(now_box)) continue;
        cs.clear();
        phys::contacts_between(b, t.body, cs);
        if (!cs.empty()) touch(pd.world_nodes[i].id, t.id, cs[0].point, cs[0].normal, xf::length(b.vel), true);
      }
    }
  }
  auto asleep = [&](NodeId id) {
    auto it = pd.body_of.find(id);
    return it != pd.body_of.end() && !it->second.first && pd.world.bodies[it->second.second].sleeping;
  };
  const Scene& sc = *scene(play_info_.scene);
  for (auto it = pd.touches.begin(); it != pd.touches.end();) {
    const auto [a, b] = it->first;
    const bool gone = (a && !sc.has(a)) || (b && !sc.has(b));
    if (!gone && (now - it->second.last < kTouchGap || (!it->second.trigger && (asleep(a) || asleep(b))))) {  // 잠든 몸체는 접촉을 새로 찾지 않는다
      ++it;
      continue;
    }
    if (!gone) pd.touch_events.push_back({a, b, {}, {0, 1, 0}, 0, it->second.trigger, false});
    it = pd.touches.erase(it);
  }
}

void Editor::play_default_camera() {
  PlayData& pd = *play_data_;
  Scene* sc = scene(play_info_.scene);
  const Node* n = sc && pd.camera_node && !pd.camera_set ? sc->get(pd.camera_node) : nullptr;
  if (!n) return;
  const xf::Affine w = node_world(*sc, pd.camera_node);
  const DVec3 f = xf::normalize(-w.l.col(2));  // 카메라는 -z를 본다
  play_info_.camera = {true, w.t, std::atan2(-f.x, -f.z) / xf::kDeg, -std::asin(std::clamp(f.y, -1.0, 1.0)) / xf::kDeg,
                       n->components["camera"].num("fov", 60)};
}

// ---------------------------------------------------------------- 실행기에 주는 함수

// 지금 씬 그대로의 물리 월드 (명령이 쓴다. 플레이 중인 월드는 건드리지 않는다. 단계마다 부르는 길은 GameHost::query다)
void still_world(Editor& E, NodeId ignore, phys::World* w, std::vector<NodeId>* ids, std::vector<NodeBody>* triggers) {
  const Scene& sc = E.scene();
  for (NodeBody& nb : scene_bodies(sc)) {
    if (ignore && sc.is_ancestor(ignore, nb.id)) continue;
    if (nb.spec.trigger) {
      if (triggers) triggers->push_back(std::move(nb));
      continue;
    }
    ids->push_back(nb.id);
    w->bodies.push_back(std::move(nb.body));
  }
  const city::CityModel& m = E.city_model();
  if (m.ok())
    for (const city::BuildingBox& bb : m.building_boxes()) {
      phys::Body b;
      b.dynamic = false;
      b.pos = {bb.cx, (bb.y0 + bb.y1) * 0.5, bb.cz};
      b.rot = xf::rot_y(bb.rot_deg * xf::kDeg);
      b.col.half = {std::max(0.01, bb.hw), std::max(0.01, (bb.y1 - bb.y0) * 0.5), std::max(0.01, bb.hd)};
      ids->push_back(0);
      w->bodies.push_back(b);
    }
  if (E.ground_height) w->ground = [&E](double x, double z) { return E.ground_height(x, z, 1e9); };
  w->prepare();
}

std::array<PlayRect, kPlayViews> play_split(int views, bool rows) {
  if (views == 2) return rows ? std::array<PlayRect, 4>{{{0, 0, 1, 0.5}, {0, 0.5, 1, 0.5}, {}, {}}} : std::array<PlayRect, 4>{{{0, 0, 0.5, 1}, {0.5, 0, 0.5, 1}, {}, {}}};
  if (views == 3) return {{{0, 0, 1, 0.5}, {0, 0.5, 0.5, 0.5}, {0.5, 0.5, 0.5, 0.5}, {}}};
  if (views == 4) return {{{0, 0, 0.5, 0.5}, {0.5, 0, 0.5, 0.5}, {0, 0.5, 0.5, 0.5}, {0.5, 0.5, 0.5, 0.5}}};
  return {};
}

struct GameHost {
  static Editor& ed(void* h) { return *static_cast<Editor*>(h); }
  static Editor::PlayData& data(void* h) { return *ed(h).play_data_; }
  static Scene& sc(void* h) { return *ed(h).scene(ed(h).play_info_.scene); }

  static Editor::PlayData::Live* live(void* h, NodeId id) {
    Editor::PlayData& pd = data(h);
    Scene& s = sc(h);
    if (pd.live_rev != s.revision()) {
      if (pd.live_dirty) ed(h).play_flush_nodes();
      pd.live.clear();
      pd.live_rev = s.revision();
    }
    if (auto it = pd.live.find(id); it != pd.live.end()) return &it->second;
    const Node* n = s.get(id);
    if (!n) return nullptr;
    auto& l = pd.live[id];
    l.trs = node_trs(*n);
    return &l;
  }
  static void structural(void* h) { ed(h).play_flush_nodes(); }
  static phys::Body* body(void* h, NodeId id) {
    Editor::PlayData& pd = data(h);
    if (!ed(h).play_sync_world()) return nullptr;
    auto it = pd.body_of.find(id);
    return it == pd.body_of.end() || it->second.first ? nullptr : &pd.world.bodies[it->second.second];
  }

  static int32_t node(void* h, uint64_t id, PrismGameNode* out) {
    const Node* n = sc(h).get(id);
    if (!n) return 0;
    *out = {n->id, n->parent, n->name.c_str()};
    return 1;
  }
  static uint32_t children(void* h, uint64_t id, uint64_t* out, uint32_t cap) {
    const Node* n = id ? sc(h).get(id) : nullptr;
    if (id && !n) return 0;
    const std::vector<NodeId>& l = n ? n->children : sc(h).roots();
    std::copy_n(l.begin(), std::min<size_t>(cap, l.size()), out);
    return uint32_t(l.size());
  }
  static void index(Editor::PlayData::Labels& l, const Scene& s, NodeId id) {
    static const std::vector<std::string> kNone;
    const Node* n = s.get(id);
    std::vector<std::string> tags;
    if (n)
      if (const Json& t = n->components["tag"]["tags"]; t.is_arr())
        for (const Json& x : t.arr())
          if (x.is_str()) tags.push_back(x.as_str());
    const auto it = l.of.find(id);
    if (it != l.of.end()) {
      if (n && it->second.name == n->name && it->second.tags == tags) return;
      auto drop = [&](auto& map, const std::string& key) {
        if (auto k = map.find(key); k != map.end()) {
          k->second.erase(id);
          if (k->second.empty()) map.erase(k);
        }
      };
      drop(l.name, it->second.name);
      for (const std::string& t : it->second.tags) drop(l.tag, t);
      l.of.erase(it);
    }
    if (!n) return;
    l.name[n->name].insert(id);
    for (const std::string& t : tags) l.tag[t].insert(id);
    l.of[id] = {n->name, std::move(tags)};
  }
  static Editor::PlayData::Labels& labels(void* h) {
    Editor::PlayData::Labels& l = data(h).labels;
    const Scene& s = sc(h);
    if (l.revision == s.label_revision()) return l;
    std::vector<NodeId> changed;
    if (l.revision != ~0ull && s.changes_since(l.change, &changed)) {
      for (NodeId id : changed) index(l, s, id);
    } else {
      l = {};
      for (const auto& [id, n] : s.nodes()) index(l, s, id);
    }
    l.revision = s.label_revision();
    l.change = s.change_count();
    return l;
  }
  static bool is_off(void* h, NodeId id) {
    if (data(h).off.empty()) return false;
    const Scene& s = sc(h);
    for (const Node* n = s.get(id); n; n = s.get(n->parent))
      if (n->off) return true;
    return false;
  }
  static uint32_t pick(void* h, const std::unordered_map<std::string, std::set<NodeId>>& map, const char* key, uint64_t* out, uint32_t cap) {
    const auto it = map.find(key);
    if (it == map.end()) return 0;
    uint32_t n = 0;
    for (NodeId id : it->second)
      if (!is_off(h, id)) {
        if (n < cap) out[n] = id;
        ++n;
      }
    return n;
  }
  static uint32_t find(void* h, const char* name, uint64_t* out, uint32_t cap) { return pick(h, labels(h).name, name, out, cap); }
  static uint32_t tagged(void* h, const char* tag, uint64_t* out, uint32_t cap) { return pick(h, labels(h).tag, tag, out, cap); }
  // 씬을 고치되 물리 월드와 읽어 둔 변형은 그대로 맞는다 (몸체에 영향이 없는 고침)
  template <class Fn>
  static void quiet(void* h, Fn&& fn) {
    Editor::PlayData& pd = data(h);
    ed(h).play_flush_nodes();
    const uint64_t before = sc(h).revision();
    const bool world = pd.world_rev == before, live = pd.live_rev == before, obstacles = pd.obstacles_rev == before;
    fn();
    if (world) pd.world_rev = sc(h).revision();
    if (live) pd.live_rev = sc(h).revision();
    if (obstacles) pd.obstacles_rev = sc(h).revision();
  }
  static int32_t tag(void* h, uint64_t id, const char* tag, int32_t on) {
    const Node* n = sc(h).get(id);
    if (!n) return 0;
    const Json& c = n->components["tag"];
    Json list = c["tags"].is_arr() ? c["tags"] : Json::array(), next = Json::array();
    bool has = false;
    for (const Json& t : list.arr()) {
      if (t.is_str() && t.as_str() == tag) has = true;
      else next.push(t);
    }
    if (on < 0 || has == (on != 0) || !*tag || std::strlen(tag) > 64 || next.size() >= 64) return has;
    if (on) next.push(tag);
    Json value = c.is_obj() ? c : Json::object();
    value.set("tags", std::move(next));
    quiet(h, [&] { sc(h).set_component(id, "tag", std::move(value)); });
    return on != 0;
  }
  static void enable_bodies(void* h, NodeId id, bool off) {
    Editor::PlayData& pd = data(h);
    const Node* n = sc(h).get(id);
    if (!n || (!off && n->off)) return;  // 안에서 따로 치워 둔 것은 그대로
    if (auto it = pd.body_of.find(id); it != pd.body_of.end()) {
      const auto [trigger, i] = it->second;
      phys::Body& b = trigger ? pd.triggers[i].body : pd.world.bodies[i];
      b.off = off;
      b.sleeping = false;
      b.still = 0;
      if (off) b.vel = b.ang = b.force = b.torque = {0, 0, 0};
      if (!trigger) pd.world.touch(i);
      if (!trigger && !b.dynamic && !b.kinematic && !pd.body_owner[i]) pd.nav_dirty = true;
    }
    for (NodeId c : n->children) enable_bodies(h, c, off);
  }
  static int32_t enable(void* h, uint64_t id, int32_t on) {
    const Node* n = sc(h).get(id);
    if (!n) return 0;
    if (n->off == (on == 0)) return 1;
    Editor::PlayData& pd = data(h);
    if (!on)
      for (const auto& [root, d] : pd.dolls)
        if (d.active && sc(h).is_ancestor(id, root)) ed(h).play_ragdoll_stop(root, 0);
    quiet(h, [&] { sc(h).set_off(id, on == 0); });
    pd.off.insert(id);  // 빼지 않는다: 되풀이해 꺼내고 넣어도 메모리를 잡지 않는다
    if (pd.world_built && !is_off(h, n->parent)) enable_bodies(h, id, on == 0);
    return 1;
  }
  static void scripts(void* h, uint64_t under, PrismGameScriptFn fn, void* user) {
    Scene& s = sc(h);
    struct Item {
      NodeId id;
      std::string file, values;
    };
    std::vector<Item> list;  // fn이 씬을 바꿀 수 있다
    auto look = [&](const Node& n) {
      const Json& c = n.components["script"];
      if (c.is_obj() && c.flag("enabled", true) && !c.str("file").empty()) list.push_back({n.id, c.str("file"), c["values"].is_obj() ? c["values"].stringify() : "{}"});
    };
    if (under) {
      for (NodeId id : s.subtree(under))
        if (const Node* n = s.get(id)) look(*n);
    } else {
      for (const auto& [id, n] : s.nodes()) look(n);
    }
    for (const Item& i : list) fn(user, i.id, i.file.c_str(), i.values.c_str());
  }
  static int32_t get(void* h, uint64_t id, PrismGameVec what, double out[3]) {
    if (what == PRISM_GAME_VELOCITY || what == PRISM_GAME_ANGULAR) {
      if (auto it = data(h).characters.find(id); it != data(h).characters.end()) {
        put(out, what == PRISM_GAME_VELOCITY ? it->second.vel : DVec3{});
        return 1;
      }
      const phys::Body* b = body(h, id);
      if (!b) return 0;
      put(out, what == PRISM_GAME_VELOCITY ? b->vel : b->ang * (1.0 / xf::kDeg));
      return 1;
    }
    const auto* l = live(h, id);
    if (!l) return 0;
    if (what == PRISM_GAME_WORLD) {
      const Node* n = sc(h).get(id);
      if (!n->parent) {
        put(out, l->trs.position);
        return 1;
      }
      ed(h).play_flush_nodes();
      put(out, node_world(sc(h), id).t);
      return 1;
    }
    put(out, what == PRISM_GAME_POSITION ? l->trs.position : what == PRISM_GAME_ROTATION ? l->trs.rotation : l->trs.scale);
    return 1;
  }
  static int32_t set(void* h, uint64_t id, PrismGameVec what, const double v[3]) {
    if (!finite(v)) return 0;
    if (what == PRISM_GAME_VELOCITY || what == PRISM_GAME_ANGULAR) {
      phys::Body* b = body(h, id);
      if (!b || (!b->dynamic && !b->kinematic)) return 0;
      (what == PRISM_GAME_VELOCITY ? b->vel : b->ang) = what == PRISM_GAME_VELOCITY ? vec(v) : vec(v) * xf::kDeg;
      b->sleeping = false;
      b->still = 0;
      return 1;
    }
    auto* l = live(h, id);
    if (!l) return 0;
    DVec3 to = vec(v);
    if (what == PRISM_GAME_WORLD) {
      if (const NodeId parent = sc(h).get(id)->parent) {
        ed(h).play_flush_nodes();
        to = xf::inverse(node_world(sc(h), parent)).point(to);
        l = live(h, id);
      }
      l->trs.position = to;
    } else if (what == PRISM_GAME_POSITION) {
      l->trs.position = to;
    } else if (what == PRISM_GAME_ROTATION) {
      l->trs.rotation = to;
    } else {
      l->trs.scale = {std::max(1e-6, to.x), std::max(1e-6, to.y), std::max(1e-6, to.z)};
    }
    if (!l->dirty) data(h).live_moved.push_back(id);
    l->dirty = true;
    data(h).live_dirty = true;
    if (what == PRISM_GAME_WORLD || what == PRISM_GAME_POSITION)
      if (auto* c = chr(h, id)) {  // 캐릭터는 발이 따라온다 (안 그러면 다음 걸음에 옛 자리로 돌아간다)
        const NodeId parent = sc(h).get(id)->parent;
        if (parent) ed(h).play_flush_nodes();
        c->feet = (parent ? node_world(sc(h), id).t : to) - DVec3{0, c->origin, 0};
        c->vel = {};
        c->ground = false;
      }
    return 1;
  }
  static int32_t visible(void* h, uint64_t id, int32_t on) {
    const Node* n = sc(h).get(id);
    if (!n) return 0;
    const bool shown = !n->components["state"].flag("hidden", false);
    if (on < 0 || shown == (on != 0)) return shown;
    structural(h);
    Json s = n->components["state"].is_obj() ? n->components["state"] : Json::object();
    s.set("hidden", on == 0);
    sc(h).set_component(id, "state", std::move(s));
    return on;
  }
  static int32_t impulse(void* h, uint64_t id, const double v[3]) {
    phys::Body* b = finite(v) ? body(h, id) : nullptr;
    if (!b || !b->dynamic || b->off) return 0;
    b->vel = b->vel + vec(v) * (1.0 / b->mass);
    b->sleeping = false;
    b->still = 0;
    return 1;
  }
  static int32_t push(void* h, uint64_t id, PrismGamePush what, const double v[3], const double* at) {
    phys::Body* b = finite(v) && (!at || finite(at)) ? body(h, id) : nullptr;
    if (!b || !b->dynamic || b->off) return 0;
    const DVec3 f = vec(v), arm = at ? vec(at) - b->pos : DVec3{0, 0, 0};
    b->sleeping = false;
    b->still = 0;
    if (what == PRISM_GAME_FORCE) {
      b->force = b->force + f;
      b->torque = b->torque + xf::cross(arm, f);
    } else if (what == PRISM_GAME_TORQUE) {
      b->torque = b->torque + f;
    } else {
      const DVec3 turn = what == PRISM_GAME_IMPULSE ? xf::cross(arm, f) : f;
      if (what == PRISM_GAME_IMPULSE) b->vel = b->vel + f * (1.0 / b->mass);
      const DVec3 l = b->rot.transposed() * turn;  // 몸체 축에서 관성으로 나눈다
      b->ang = b->ang + b->rot * xf::mul(l, b->inv_inertia_local);
    }
    return 1;
  }
  static int32_t layer(void* h, const char* name) { return layer_index(sc(h), name); }
  static uint32_t query(void* h, const PrismGameQuery* q, PrismGameHit* out, uint32_t cap) {
    if (!good(*q)) return 0;
    ed(h).play_flush_nodes();
    if (!ed(h).play_sync_world()) return 0;
    Editor::PlayData& pd = data(h);
    const Scene& s = sc(h);
    auto skip = [&](NodeId id) { return q->ignore && id && s.is_ancestor(q->ignore, id); };
    const std::vector<Found> list = ask(pd.world, pd.triggers, *q, skip);
    const uint32_t n = uint32_t(std::min<size_t>(cap, list.size()));
    for (uint32_t i = 0; i < n; ++i) {
      const Found& f = list[i];
      out[i].node = f.body == -1 ? 0 : f.body < -1 ? pd.triggers[size_t(-2 - f.body)].id : pd.world_nodes[size_t(f.body)].id;
      put(out[i].point, f.hit.point);
      put(out[i].normal, f.hit.normal);
      out[i].distance = f.hit.t;
    }
    return n;
  }
  static uint64_t spawn(void* h, uint64_t from, const double* world) {
    Scene& s = sc(h);
    const Node* n = s.get(from);
    if (!n || (world && !finite(world))) return 0;
    structural(h);
    Json tree = s.export_subtree(from);
    Json comps = tree["components"];
    if (comps["state"].flag("hidden", false)) {  // 숨겨 둔 본보기를 복사하면 보인다
      Json st = comps["state"];
      st.set("hidden", false);
      comps.set("state", std::move(st));
      tree.set("components", std::move(comps));
    }
    const NodeId id = s.import_subtree(tree, n->parent);
    if (id) ed(h).play_autoplay(id);
    if (id && world) {
      set(h, id, PRISM_GAME_WORLD, world);
      structural(h);
    }
    return id;
  }
  static int32_t destroy(void* h, uint64_t id) {
    structural(h);
    if (!sc(h).remove(id)) return 0;
    data(h).live.clear();
    return 1;
  }

  static int32_t character(void* h, uint64_t id, const PrismGameCharacter* c) {
    Editor::PlayData& pd = data(h);
    const Node* n = sc(h).get(id);
    if (!n) return 0;
    structural(h);
    if (!c) {
      pd.characters.erase(id);
      if (pd.nav) pd.nav->agents.erase(id);
      pd.world_built = false;
      return 1;
    }
    auto [it, fresh] = pd.characters.try_emplace(id);
    Editor::PlayData::Character& k = it->second;
    k.id = id;
    k.radius = std::clamp(c->radius, 0.05, 10.0);
    k.height = std::clamp(c->height, k.radius * 2, 50.0);
    k.step = std::clamp(c->step, 0.0, std::max(0.0, k.height - 2 * k.radius));
    k.gravity = std::clamp(c->gravity, -10.0, 10.0);
    k.puppet = pd.puppets.count(id) > 0;
    if (fresh) {
      const DVec3 o = node_world(sc(h), id).t;
      xf::Box b;  // 보이는 메시만 (빈 노드의 고르기용 상자는 몸이 아니다)
      for (NodeId m : sc(h).subtree(id))
        if (const Node* mn = sc(h).get(m); mn->components["mesh"].is_obj())
          for (const DVec3& q : node_local_bounds(*mn).corners()) b.add(node_world(sc(h), m).point(q));
      k.origin = b.empty() ? 0 : o.y - b.lo.y;
      k.feet = o - DVec3{0, k.origin, 0};
      pd.world_built = false;  // 이 노드의 몸체를 캐릭터 것으로
    }
    return 1;
  }
  static Editor::PlayData::Character* chr(void* h, uint64_t id) {
    auto it = data(h).characters.find(id);
    return it == data(h).characters.end() ? nullptr : &it->second;
  }
  static int32_t character_state(void* h, uint64_t id, PrismGameCharacterState* out) {
    const auto* c = chr(h, id);
    if (!c) return 0;
    put(out->feet, c->feet);
    put(out->velocity, c->vel);
    out->on_ground = c->ground;
    return 1;
  }
  static void character_move(void* h, uint64_t id, double vx, double vz) {
    if (auto* c = chr(h, id); c && std::isfinite(vx) && std::isfinite(vz)) c->wish = {std::clamp(vx, -200.0, 200.0), 0, std::clamp(vz, -200.0, 200.0)};
  }
  static void character_jump(void* h, uint64_t id, double speed) {
    if (auto* c = chr(h, id); c && std::isfinite(speed)) c->jump = std::clamp(speed, 0.0, 200.0);
  }
  static void character_teleport(void* h, uint64_t id, const double feet[3]) {
    auto* c = chr(h, id);
    if (!c || !finite(feet)) return;
    c->feet = vec(feet);
    c->vel = {};
    c->ground = false;
    const DVec3 p = c->feet + DVec3{0, c->origin, 0};
    double w[3];
    put(w, p);
    set(h, id, PRISM_GAME_WORLD, w);
  }
  static int32_t raycast(void* h, const double from[3], const double dir[3], double max, uint64_t ignore, PrismGameHit* out) {
    if (!finite(from) || !finite(dir) || !std::isfinite(max) || max <= 0) return 0;
    const double l = xf::length(vec(dir));
    if (l < 1e-9) return 0;
    ed(h).play_flush_nodes();
    if (!ed(h).play_sync_world()) return 0;
    Editor::PlayData& pd = data(h);
    const Scene& s = sc(h);
    phys::RayHit hit;
    int body = -1;
    auto skip = [&](size_t i) { return ignore && pd.world_nodes[i].id && s.is_ancestor(ignore, pd.world_nodes[i].id); };
    if (!cast(pd.world, vec(from), vec(dir) * (1.0 / l), std::min(max, 1e5), skip, &hit, &body)) return 0;
    out->node = body < 0 ? 0 : pd.world_nodes[size_t(body)].id;
    put(out->point, hit.point);
    put(out->normal, hit.normal);
    out->distance = hit.t;
    return 1;
  }
  static void camera_set(void* h, const PrismGameCamera* c) {
    if (!finite(c->position) || !std::isfinite(c->yaw) || !std::isfinite(c->pitch) || !std::isfinite(c->fov)) return;
    data(h).camera_set = true;
    ed(h).play_info_.camera = {true, vec(c->position), std::fmod(c->yaw, 360.0), std::clamp(-c->pitch, -89.0, 89.0), std::clamp(c->fov, 5.0, 150.0)};
  }
  static int32_t camera_views(void* h, int32_t count, int32_t rows) {
    PlayInfo& p = ed(h).play_info_;
    count = std::clamp(count, 1, kPlayViews);
    p.rects = play_split(count, rows != 0);
    for (int i = p.views; i < count; ++i) p.more[size_t(i - 1)] = p.camera;  // 새 화면은 첫 화면이 보던 데서 시작한다
    p.views = count;
    return count;
  }
  static int32_t camera_view(void* h, int32_t view, const PrismGameCamera* c, const double* rect) {
    PlayInfo& p = ed(h).play_info_;
    if (view < 0 || view >= p.views) return 0;
    if (c && view == 0) camera_set(h, c);
    else if (c && finite(c->position) && std::isfinite(c->yaw) && std::isfinite(c->pitch) && std::isfinite(c->fov))
      p.more[size_t(view - 1)] = {true, vec(c->position), std::fmod(c->yaw, 360.0), std::clamp(-c->pitch, -89.0, 89.0), std::clamp(c->fov, 5.0, 150.0)};
    if (rect && finite(rect) && std::isfinite(rect[3])) {
      const double x = std::clamp(rect[0], 0.0, 0.95), y = std::clamp(rect[1], 0.0, 0.95);
      p.rects[size_t(view)] = {x, y, std::clamp(rect[2], 0.05, 1 - x), std::clamp(rect[3], 0.05, 1 - y)};
    }
    return 1;
  }
  static void camera_get(void* h, PrismGameCamera* c) {
    const PlayCamera& k = ed(h).play_info_.camera;
    put(c->position, k.on ? k.eye : ed(h).view_eye);
    c->yaw = k.yaw;
    c->pitch = -k.pitch;
    c->fov = k.fov;
  }

  static int32_t input_actions(void* h, const char* table) {
    std::string why;
    return Json::valid(table) && ed(h).game_input_.set_actions(Json::parse(table), &why);
  }
  static int32_t input_action(void* h, const char* name) { return ed(h).game_input_.action_id(name); }
  static void input_get(void* h, int32_t id, double* value, int32_t* pressed, int32_t* released) {
    const GameInput::Action a = ed(h).game_input_.action(id);
    *value = a.value;
    *pressed = a.pressed;
    *released = a.released;
  }
  static void input_player(void* h, int32_t player, int32_t id, double* value, int32_t* pressed, int32_t* released) {
    const GameInput::Action a = ed(h).game_input_.action(id, player);
    *value = a.value;
    *pressed = a.pressed;
    *released = a.released;
  }
  static uint32_t input_pads(void* h) { return ed(h).game_input_.pads(); }
  static void input_keyboard(void* h, int32_t player) { ed(h).game_input_.set_keyboard_player(player); }
  static int32_t input_bind(void* h, int32_t id, const char* keys) {
    std::string why;
    return Json::valid(keys) && ed(h).game_input_.bind(id, Json::parse(keys), &why);
  }
  static const char* input_keys(void* h, int32_t id) {
    const std::vector<std::string>* keys = ed(h).game_input_.keys(id);
    if (!keys) return nullptr;
    Json list = Json::array();
    for (const std::string& k : *keys) list.push(k);
    data(h).text = list.stringify();
    return data(h).text.c_str();
  }
  static void input_rumble(void* h, int32_t player, double strong, double weak, double seconds) { ed(h).game_input_.rumble(player, strong, weak, seconds); }
  static const char* input_last(void* h) { return ed(h).game_input_.last_pressed().c_str(); }
  static const char* save_read(void* h, const char* slot) { return ed(h).game_saves_.read(slot, &data(h).text) ? data(h).text.c_str() : nullptr; }
  static int32_t save_write(void* h, const char* slot, const char* text) {
    std::string why;
    if (*text && !(Json::valid(text) && Json::parse(text).is_obj())) why = "저장할 값이 JSON 객체가 아님";
    else if (ed(h).game_saves_.write(slot, text, &why)) {
      ed(h).storage_dirty_ = true;
      return 1;
    }
    notify(h, 2, 0, ("저장하지 못함: " + why).c_str());
    return 0;
  }
  static uint32_t save_slot(void* h, uint32_t index, const char** name) {
    std::vector<std::string> list = ed(h).game_saves_.slots();
    data(h).text = index < list.size() ? list[index] : "";
    *name = data(h).text.c_str();
    return uint32_t(list.size());
  }
  static void input_mouse(void* h, double out[3]) {
    const GameInput& i = ed(h).game_input_;
    out[0] = i.mouse_dx();
    out[1] = i.mouse_dy();
    out[2] = i.wheel_delta();
  }
  static int32_t mouse_lock(void* h, int32_t on) {
    if (on >= 0) ed(h).game_input_.set_mouse_lock(on != 0);
    return ed(h).game_input_.want_mouse_lock();
  }
  static const char* command(void* h, const char* name, const char* args, int32_t* good) {
    ed(h).play_flush_nodes();
    const CommandResult r = ed(h).call(name, args, "script");
    if (!ed(h).play_data_) {  // 플레이를 끝내는 명령은 실행기가 거르지만, 그래도 끝났으면
      *good = 0;
      return "플레이가 끝남";
    }
    *good = r.ok;
    data(h).text = r.ok ? (r.json.empty() ? "null" : r.json) : r.error;
    return data(h).text.c_str();
  }
  static void restart(void* h, const char* scene) {
    data(h).restart = true;
    data(h).restart_scene = scene ? scene : "";
  }
  static void notify(void* h, int32_t level, uint64_t node, const char* message) {
    const char* names[] = {"info", "info", "warn", "error"};
    ed(h).notify(names[std::clamp(level, 0, 3)], message, "script", node);
    ed(h).kernel_.log().write(PrismLogLevel(std::clamp(level, 0, 3)), "prism.script", message);
  }

  static int32_t anim_clip(void* h, uint64_t id, const char* name) {
    GameAnim* g = ed(h).play_animator(id);
    return g ? g->player.set().find(name) : -2;
  }
  static const char* anim_clip_name(void* h, uint64_t id, int32_t clip) {
    GameAnim* g = ed(h).play_animator(id);
    return g && clip >= 0 && size_t(clip) < g->player.set().clips.size() ? g->player.set().clips[size_t(clip)].name.c_str() : nullptr;
  }
  static int32_t anim_joint(void* h, uint64_t id, const char* name) {
    GameAnim* g = ed(h).play_animator(id);
    return g ? g->player.joint(name) : -1;
  }
  static int32_t anim_play(void* h, uint64_t id, const PrismGameAnimPlay* p) {
    GameAnim* g = ed(h).play_animator(id);
    if (!g || p->count < 1 || p->count > GameAnimator::kBlend) return 0;
    GameAnimator::Play k;
    for (size_t i = 0; i < size_t(p->count); ++i) {
      if (!std::isfinite(p->at[i])) return 0;
      k.clips[i] = p->clips[i];
      k.at[i] = p->at[i];
    }
    k.count = p->count;
    k.layer = p->layer;
    k.speed = std::isfinite(p->speed) ? std::clamp(p->speed, -100.0, 100.0) : 1;
    k.fade = std::isfinite(p->fade) ? std::clamp(p->fade, 0.0, 60.0) : 0;
    k.start = std::isfinite(p->start) ? p->start : 0;
    k.loop = p->loop != 0;
    k.then = p->then;
    k.mask = p->mask < int(g->player.set().paths.size()) ? p->mask : -1;
    k.restart = p->restart != 0;
    return g->player.play(k);
  }
  static int32_t anim_stop(void* h, uint64_t id, int32_t layer, double fade) {
    GameAnim* g = ed(h).play_animator(id);
    if (g) g->player.stop(layer, std::isfinite(fade) ? fade : 0);
    return g != nullptr;
  }
  static int32_t anim_set(void* h, uint64_t id, int32_t layer, PrismGameAnimWhat what, double v) {
    GameAnim* g = std::isfinite(v) ? ed(h).play_animator(id) : nullptr;
    if (!g) return 0;
    if (what == PRISM_GAME_ANIM_VALUE) g->player.param(layer, v);
    else if (what == PRISM_GAME_ANIM_SPEED) g->player.speed(layer, std::clamp(v, -100.0, 100.0));
    else g->player.weight(layer, v);
    return 1;
  }
  static int32_t anim_state(void* h, uint64_t id, int32_t layer, PrismGameAnimState* out) {
    GameAnim* g = ed(h).play_animator(id);
    if (!g) return 0;
    const GameAnimator::State s = g->player.state(layer);
    *out = {s.clip, s.playing, s.time, s.length, s.weight};
    return 1;
  }

  static GraphRun* machine(void* h, uint64_t id) {
    GameAnim* g = ed(h).play_animator(id);
    return g ? g->graph.get() : nullptr;
  }
  static int32_t anim_param(void* h, uint64_t id, const char* name) {
    const GraphRun* g = machine(h, id);
    return g ? g->graph().param(name) : -2;
  }
  static int32_t anim_param_set(void* h, uint64_t id, int32_t p, double v) {
    GraphRun* g = machine(h, id);
    if (!g || p < 0 || size_t(p) >= g->graph().params.size() || !std::isfinite(v)) return 0;
    g->set(p, v);
    return 1;
  }
  static int32_t anim_param_get(void* h, uint64_t id, int32_t p, double* v) {
    const GraphRun* g = machine(h, id);
    if (!g || p < 0 || size_t(p) >= g->graph().params.size()) return 0;
    *v = g->get(p);
    return 1;
  }
  static const char* anim_graph_state(void* h, uint64_t id, int32_t layer) {
    const GraphRun* g = machine(h, id);
    const int s = g ? g->state(layer) : -1;
    return s < 0 ? nullptr : g->graph().layers[size_t(layer)].states[size_t(s)].name.c_str();
  }
  static int32_t anim_graph_go(void* h, uint64_t id, int32_t layer, const char* state, double fade) {
    GameAnim* a = ed(h).play_animator(id);
    if (!a || !a->graph || layer < 0 || size_t(layer) >= a->graph->graph().layers.size()) return 0;
    const auto& states = a->graph->graph().layers[size_t(layer)].states;
    for (size_t i = 0; i < states.size(); ++i)
      if (states[i].name == state) return a->graph->go(a->player, layer, int(i), std::isfinite(fade) ? std::clamp(fade, 0.0, 10.0) : 0.2);
    return 0;
  }
  static uint64_t anim_part(void* h, uint64_t id, const char* name) {
    GameAnim* g = ed(h).play_animator(id);
    return g ? ed(h).play_part(*g, name) : 0;
  }
  static int32_t anim_ik(void* h, uint64_t id, const PrismGameIk* p) {
    GameAnim* g = ed(h).play_animator(id);
    if (!g || p->kind < 0 || p->kind > PRISM_GAME_IK_HIPS || !finite(p->at) || !finite(p->forward)) return 0;
    const auto kind = IkGoal::Kind(p->kind);
    if (kind == IkGoal::Kind::Foot && !p->end) {  // 정해 둔 발 모두
      for (IkGoal& q : g->ik)
        if (q.kind == kind) q.on = p->on != 0;
      return 1;
    }
    // 고개와 골반은 하나, 손과 발은 끝마다 하나
    const bool one = kind == IkGoal::Kind::Look || kind == IkGoal::Kind::Hips;
    auto k = std::find_if(g->ik.begin(), g->ik.end(), [&](const IkGoal& q) { return q.kind == kind && (one || q.end == p->end); });
    if (k == g->ik.end()) {
      if (!p->on) return 1;
      if (g->ik.size() >= 16 || !p->end) return 0;
      g->ik.push_back({});
      k = g->ik.end() - 1;
      k->kind = kind;
    }
    if (p->end) {
      if (!sc(h).is_ancestor(g->root, p->end)) return 0;
      k->end = p->end;
    }
    k->on = p->on != 0;
    if (k->on) {
      k->node = p->node;
      k->at = vec(p->at);
      if (xf::length(vec(p->forward)) > 1e-6) k->forward = xf::normalize(vec(p->forward));
      if (std::isfinite(p->weight)) k->weight = std::clamp(p->weight, 0.0, 1.0);
      if (std::isfinite(p->limit)) k->limit = std::clamp(p->limit, 0.0, 180.0);
      if (std::isfinite(p->lift)) k->lift = std::clamp(p->lift, 0.0, 5.0);
      k->align = p->align != 0;
    }
    if (std::isfinite(p->fade)) k->fade = std::clamp(p->fade, 0.0, 10.0);
    return 1;
  }

  static const MeshAsset* face_mesh(void* h, uint64_t id) {
    const Node* n = sc(h).get(id);
    const std::string asset = n ? n->components["mesh"].str("asset") : std::string();
    const MeshAsset* a = asset.empty() ? nullptr : mesh_store().resolve(asset);
    return a && !a->data.morphs.empty() ? a : nullptr;
  }
  static uint64_t morph_node(void* h, uint64_t id) {
    if (!sc(h).get(id)) return 0;
    for (NodeId k : sc(h).subtree(id))
      if (face_mesh(h, k)) return k;
    return 0;
  }
  static const char* morph_name(void* h, uint64_t id, int32_t i) {
    const MeshAsset* a = face_mesh(h, id);
    return a && i >= 0 && size_t(i) < a->data.morphs.size() ? a->data.morphs[size_t(i)].name.c_str() : nullptr;
  }
  static int32_t morph(void* h, uint64_t id, int32_t i, double* v, int32_t set) {
    if (!sc(h).get(id)) return 0;
    std::vector<float>* f = ed(h).play_face(id);
    if (!f || i < 0 || size_t(i) >= f->size() || (set && !std::isfinite(*v))) return 0;
    if (set) {
      (*f)[size_t(i)] = float(std::clamp(*v, -4.0, 4.0));
      sc(h).set_morph(id, *f);
    } else {
      *v = double((*f)[size_t(i)]);
    }
    return 1;
  }

  // NaN이면 agent 컴포넌트의 값, 그것도 없으면 기본값
  static int32_t agent(void* h, uint64_t id, const PrismGameAgent* c) {
    Editor::PlayData& pd = data(h);
    if (!c) {
      if (pd.nav) pd.nav->agents.erase(id);
      if (auto* k = chr(h, id)) k->wish = {}, k->yaw.reset();
      return 1;
    }
    const Node* n = sc(h).get(id);
    if (!n) return 0;
    const Json& comp = n->components["agent"];
    const auto pick = [&](double v, const char* key, double base, double lo, double hi) { return std::clamp(std::isfinite(v) ? v : comp.is_obj() ? comp.num(key, base) : base, lo, hi); };
    GameAgent a;
    a.id = id;
    a.speed = pick(c->speed, "speed", 3.5, 0, 100);
    a.accel = pick(c->accel, "accel", 20, 0.1, 1000);
    a.turn = pick(c->turn, "turn", 540, 0, 100000);
    a.reach = pick(c->reach, "reach", 0.3, 0.01, 1000);
    a.radius = pick(c->radius, "radius", 0.35, 0.05, 10);
    a.height = pick(c->height, "height", 1.75, a.radius * 2, 50);
    a.avoid = c->avoid < 0 ? !comp.is_obj() || comp.flag("avoid", true) : c->avoid != 0;
    if (const auto* k = chr(h, id)) a.radius = k->radius, a.height = k->height;
    else {
      const PrismGameCharacter body{a.radius, a.height, 0.35, 1};
      if (!character(h, id, &body)) return 0;
    }
    if (!pd.nav) pd.nav = std::make_unique<GameNav>();
    auto [it, fresh] = pd.nav->agents.try_emplace(id, a);
    if (!fresh) {  // 가던 길은 그대로 두고 값만
      GameAgent& o = it->second;
      o.speed = a.speed, o.accel = a.accel, o.turn = a.turn, o.reach = a.reach, o.avoid = a.avoid;
    }
    return 1;
  }
  static int32_t agent_go(void* h, uint64_t id, const double* to, uint64_t target, double reach, int32_t keep) {
    if (to && !finite(to)) return 0;
    const DVec3 p = to ? vec(to) : DVec3{};
    return ed(h).play_agent_go(id, to ? &p : nullptr, target, reach, keep != 0);
  }
  static int32_t agent_stop(void* h, uint64_t id) {
    Editor::PlayData& pd = data(h);
    if (!pd.nav) return 0;
    const auto it = pd.nav->agents.find(id);
    if (it == pd.nav->agents.end()) return 0;
    GameAgent& a = it->second;
    a.path.clear();
    a.ask = 0;
    a.target = 0;
    a.keep = false;
    a.state = AgentState::Idle;
    ++a.ticket;
    return 1;
  }
  static int32_t agent_state(void* h, uint64_t id, PrismGameAgentState* out) {
    const Editor::PlayData& pd = data(h);
    if (!pd.nav) return 0;
    const auto it = pd.nav->agents.find(id);
    const auto* c = chr(h, id);
    if (it == pd.nav->agents.end() || !c) return 0;
    const GameAgent& a = it->second;
    out->state = int32_t(a.state);
    out->ticket = int32_t(a.ticket);
    put(out->goal, a.goal);
    double left = 0;
    DVec3 from = c->feet;
    for (size_t k = a.at; k < a.path.size(); ++k) left += xf::length(a.path[k] - from), from = a.path[k];
    out->left = a.path.empty() ? xf::length(a.goal - c->feet) : left;
    return 1;
  }
  static uint32_t agent_path(void* h, uint64_t id, double* out, uint32_t cap) {
    const Editor::PlayData& pd = data(h);
    if (!pd.nav) return 0;
    const auto it = pd.nav->agents.find(id);
    if (it == pd.nav->agents.end() || it->second.at >= it->second.path.size()) return 0;
    const GameAgent& a = it->second;
    const uint32_t count = uint32_t(a.path.size() - a.at);
    for (uint32_t i = 0; i < std::min(count, cap); ++i) put(out + i * 3, a.path[a.at + i]);
    return count;
  }
  static int32_t nav_ask(void* h, const double from[3], const double to[3], int32_t avoid_road, int32_t partial) {
    if (!finite(from) || !finite(to)) return 0;
    return int32_t(ed(h).play_nav_ask(0, vec(from), vec(to), avoid_road != 0, partial != 0));
  }
  static int32_t nav_answer(void* h, int32_t id, double* out, uint32_t cap, uint32_t* count) {
    *count = 0;
    Editor::PlayData& pd = data(h);
    if (!pd.nav) return -1;
    const auto it = pd.nav->answers.find(uint32_t(id));
    if (it == pd.nav->answers.end()) return -1;
    if (!it->second.done) return 0;
    const GameNav::Answer& a = it->second;
    *count = uint32_t(a.points.size());
    if (*count > cap) return a.state;  // 더 큰 자리로 다시 부른다
    for (uint32_t i = 0; i < *count; ++i) put(out + i * 3, a.points[i]);
    const int32_t s = a.state;
    pd.nav->answers.erase(it);
    return s;
  }
  static int32_t nav_point(void* h, PrismGameNavPoint what, const double at[3], const double to[3], double radius, double out[3]) {
    if (!finite(at) || !std::isfinite(radius) || (what == PRISM_GAME_NAV_CLEAR && !finite(to))) return 0;
    const DVec3 p = vec(at);
    GameNav& g = *ed(h).play_nav(p);
    radius = std::clamp(radius, 0.0, 200.0);
    if (what == PRISM_GAME_NAV_NEAREST) {
      const auto s = g.mesh.spot(p, radius);
      if (s) put(out, s->p);
      return s.has_value();
    }
    if (what == PRISM_GAME_NAV_CLEAR) {
      const auto a = g.mesh.spot(p, 0.5), b = g.mesh.spot(vec(to), 0.5);
      nav::NavMesh::Ref end;
      return a && b && g.mesh.walk_line(a->ref, a->p, b->p, true, &end) && end == b->ref;
    }
    // 아무 데나 고르고(늘 같은 차례의 난수) 거기로 걸어가 본다: 벽 위나 끊긴 층을 골라도 답은 늘 걸어서 닿는 자리다
    const auto roll = [&g] {
      g.random ^= g.random << 13, g.random ^= g.random >> 7, g.random ^= g.random << 17;
      return double(g.random >> 11) * 0x1p-53;
    };
    const double r = radius * std::sqrt(roll()), a = 2 * 3.14159265358979 * roll();
    g.stroll.begin(g.mesh, p, p + DVec3{r * std::cos(a), 0, r * std::sin(a)}, {true, true, 4000});
    size_t cells = 5000;
    const auto end = g.stroll.run(g.mesh, cells);
    if ((end == nav::PathSearch::State::Found || end == nav::PathSearch::State::Partial) && !g.stroll.points().empty()) {
      put(out, g.stroll.points().back());
      return 1;
    }
    return 0;
  }

  // ---- 관절
  static phys::Joint* joint_at(void* h, uint64_t id) {
    if (!ed(h).play_sync_world()) return nullptr;
    Editor::PlayData& pd = data(h);
    const auto it = pd.joints.find(id);
    return it == pd.joints.end() || it->second.index < 0 ? nullptr : &pd.world.joints[size_t(it->second.index)];
  }
  static int32_t joint_make(void* h, uint64_t id, const char* text, const char** error) {
    static thread_local std::string why;
    const Node* n = sc(h).get(id);
    if (!n) return 0;
    if (!text) {
      structural(h);
      sc(h).set_component(id, "joint", Json());
      return 1;
    }
    const Json comp = Json::parse(text);
    why = issues_text(check_schema(ed(h).component_types().at("joint").schema, comp));
    if (error) *error = why.c_str();
    if (!why.empty()) return 0;
    structural(h);
    ed(h).play_flush_nodes();
    sc(h).set_component(id, "joint", comp);
    data(h).joints.erase(id);  // 지금 모습에서 새로 잡는다
    data(h).world_built = false;
    return joint_at(h, id) != nullptr;
  }
  static int32_t joint_set(void* h, uint64_t id, PrismGameJointWhat what, double a, double b) {
    phys::Joint* j = joint_at(h, id);
    if (!j || !std::isfinite(a) || !std::isfinite(b)) return 0;
    const double unit = j->type == phys::JointType::Hinge || j->type == phys::JointType::Ball ? xf::kDeg : 1;
    phys::World& w = data(h).world;
    switch (what) {
      case PRISM_GAME_JOINT_MOTOR: j->motor = a * unit, j->motor_max = std::max(0.0, b); break;
      case PRISM_GAME_JOINT_LIMIT: j->limited = a <= b, j->lo = a * unit, j->hi = b * unit; break;
      case PRISM_GAME_JOINT_SPRING:
        if (j->type == phys::JointType::Spring) j->stiffness = std::max(0.0, a), j->damping = std::max(0.0, b);
        else j->pose = std::max(0.0, a), j->pose_damping = std::max(0.0, b);
        break;
      case PRISM_GAME_JOINT_REST: j->rest = std::max(0.0, a); break;
      case PRISM_GAME_JOINT_BREAK: j->broken = true; break;
    }
    w.wake(size_t(j->a));
    if (j->b >= 0) w.wake(size_t(j->b));
    if (what == PRISM_GAME_JOINT_BREAK) w.prepare();
    return 1;
  }
  static int32_t joint_state(void* h, uint64_t id, PrismGameJointState* out) {
    const phys::Joint* j = joint_at(h, id);
    if (!j) return 0;
    const double unit = j->type == phys::JointType::Hinge || j->type == phys::JointType::Ball ? 1 / xf::kDeg : 1;
    *out = {j->value * unit, j->speed * unit, j->force, j->broken};
    return 1;
  }

  // ---- 탈것
  static Vehicle* car(void* h, uint64_t id) {
    if (!ed(h).play_sync_world()) return nullptr;
    const auto it = data(h).cars.find(id);
    return it == data(h).cars.end() ? nullptr : &it->second.v;
  }
  static int32_t vehicle_drive(void* h, uint64_t id, const PrismGameDrive* d) {
    Vehicle* v = car(h, id);
    if (!v) return -1;
    const auto in = [](double x, double lo) { return std::isfinite(x) ? std::clamp(x, lo, 1.0) : 0.0; };
    v->in_throttle = in(d->throttle, -1), v->in_steer = in(d->steer, -1), v->in_brake = in(d->brake, 0), v->in_hand = in(d->handbrake, 0);
    return int32_t(v->wheels.size());
  }
  static int32_t vehicle_state(void* h, uint64_t id, double* speed, PrismGameWheel* out, uint32_t cap) {
    const Vehicle* v = car(h, id);
    if (!v) return -1;
    *speed = v->speed;
    for (size_t i = 0; i < v->wheels.size() && i < cap; ++i) {
      const Wheel& k = v->wheels[i];
      out[i] = {k.node, k.ground >= 0 ? data(h).world_nodes[size_t(k.ground)].id : 0, k.ground > -2, k.load, k.slip, k.rate / xf::kDeg};
    }
    return int32_t(v->wheels.size());
  }

  // ---- 천과 밧줄
  static SoftBody* soft(void* h, uint64_t id) {
    ed(h).play_flush_nodes();
    if (!ed(h).play_sync_world()) return nullptr;
    const auto it = data(h).softs.find(id);
    return it == data(h).softs.end() ? nullptr : &it->second.body;
  }
  static int32_t soft_info(void* h, uint64_t id, int32_t* row) {
    const SoftBody* b = soft(h, id);
    if (b) *row = b->shape.cols;
    return b ? int32_t(b->p.size()) : 0;
  }
  static int32_t soft_point(void* h, uint64_t id, int32_t point, double* out) {
    const SoftBody* b = soft(h, id);
    if (!b || point < 0 || size_t(point) >= b->p.size()) return 0;
    put(out, b->p[size_t(point)]);
    put(out + 3, b->vel[size_t(point)]);
    return 1;
  }
  static int32_t soft_pin(void* h, uint64_t id, int32_t point, uint64_t target, const double* at) {
    SoftBody* b = soft(h, id);
    if (!b || point < 0 || size_t(point) >= b->p.size() || (target && !sc(h).has(target)) || (at && !finite(at))) return 0;
    DVec3 to = at ? vec(at) : b->p[size_t(point)];
    if (!at && target) to = xf::inverse(node_world(sc(h), target)).point(to);
    b->pin(uint32_t(point), target, to);
    return 1;
  }
  static int32_t soft_free(void* h, uint64_t id, int32_t point) {
    SoftBody* b = soft(h, id);
    if (b) b->unpin(point);
    return b != nullptr;
  }
  static int32_t soft_push(void* h, uint64_t id, const double* v) {
    SoftBody* b = soft(h, id);
    if (!b || !finite(v)) return 0;
    for (DVec3& k : b->vel) k = k + vec(v);
    b->asleep = false;
    b->still = 0;
    return 1;
  }

  // ---- 래그돌
  static int32_t ragdoll_start(void* h, uint64_t id, const char** error) {
    static thread_local std::string why;
    why.clear();
    const int n = ed(h).play_ragdoll(id, &why);
    *error = why.c_str();
    return n;
  }
  static Editor::PlayData::Doll* doll(void* h, uint64_t id) {
    const GameAnim* g = ed(h).play_animator(id);
    const auto it = g ? data(h).dolls.find(g->root) : data(h).dolls.end();
    return it == data(h).dolls.end() || !it->second.active ? nullptr : &it->second;
  }
  static int32_t ragdoll_stop(void* h, uint64_t id, double fade) {
    if (!doll(h, id)) return 0;
    ed(h).play_ragdoll_stop(ed(h).play_animator(id)->root, std::isfinite(fade) ? std::clamp(fade, 0.0, 10.0) : 0);
    return 1;
  }
  static int32_t ragdoll_state(void* h, uint64_t id, PrismGameRagdollState* out, uint64_t* nodes, uint32_t cap) {
    if (!ed(h).play_sync_world()) return -1;
    const auto* d = doll(h, id);
    if (!d || d->first < 0) return -1;
    double mass = 0;
    DVec3 pos{0, 0, 0}, vel{0, 0, 0};
    for (size_t i = 0; i < d->rag.parts.size(); ++i) {
      const phys::Body& b = data(h).world.bodies[size_t(d->first) + i];
      pos = pos + b.pos * b.mass;
      vel = vel + b.vel * b.mass;
      mass += b.mass;
      if (i < cap) nodes[i] = d->rag.parts[i].body.id;
      if (i == 0) out->sleeping = b.sleeping;
    }
    put(out->position, pos * (1 / mass));
    put(out->velocity, vel * (1 / mass));
    return int32_t(d->rag.parts.size());
  }

  static int32_t puppet(void* h, uint64_t id, int32_t on) {
    Editor::PlayData& pd = data(h);
    if (!sc(h).get(id)) return 0;
    const bool changed = on ? pd.puppets.insert(id).second : pd.puppets.erase(id) > 0;
    if (auto* c = chr(h, id)) c->puppet = on != 0;
    if (changed) pd.world_built = false;  // 몸체의 종류가 바뀐다
    return 1;
  }
  static int32_t character_step(void* h, uint64_t id, double dt, int32_t replay) {
    auto* c = chr(h, id);
    if (!c || !sc(h).has(id) || c->limp || !std::isfinite(dt) || dt <= 0 || dt > 0.1) return 0;
    if (!replay) ed(h).play_flush_nodes();
    if (!ed(h).play_sync_world()) return 0;
    ed(h).play_character_step(id, dt, replay != 0);
    return 1;
  }
  static int32_t character_restore(void* h, uint64_t id, const PrismGameCharacterState* s) {
    auto* c = chr(h, id);
    if (!c || !sc(h).has(id) || !finite(s->feet) || !finite(s->velocity)) return 0;
    c->feet = vec(s->feet);
    c->vel = vec(s->velocity);
    c->ground = s->on_ground != 0;
    c->jump = 0;
    c->wish = c->root = {0, 0, 0};
    ed(h).play_place_character(id);
    return 1;
  }

  static const PrismGameHostV1* table(Editor* e) {
    PrismGameHostV1& t = data(e).host_table;  // 게임마다 하나: 한 프로세스에서 여러 게임이 돌 수 있다
    t = {sizeof(PrismGameHostV1), e, node, children, find, scripts, get, set, visible, impulse, spawn, destroy, character, character_state,
         character_move, character_jump, character_teleport, raycast, camera_set, camera_get, input_actions, input_action, input_get, input_mouse,
         mouse_lock, command, restart, notify, anim_clip, anim_clip_name, anim_joint, anim_play, anim_stop, anim_set, anim_state, push, layer, query,
         input_player, input_pads, input_keyboard, input_bind, input_keys, input_last, tagged, tag, enable, save_read, save_write, save_slot, agent, agent_go,
         agent_stop, agent_state, agent_path, nav_ask, nav_answer, nav_point, joint_make, joint_set, joint_state,
         vehicle_drive, vehicle_state, ragdoll_start, ragdoll_stop, ragdoll_state,
         anim_param, anim_param_set, anim_param_get, anim_graph_state, anim_graph_go, anim_part, anim_ik,
         morph_node, morph_name, morph, input_rumble, camera_views, camera_view,
         soft_info, soft_point, soft_pin, soft_free, soft_push, puppet, character_step, character_restore};
    return &t;
  }
};

void Editor::play_game_frame(int steps, double dt) {
  PlayData& pd = *play_data_;
  if (!pd.runner_tried) {
    pd.runner_tried = true;
    game_input_.reset();
    game_saves_.set_dir(impl_->saves_dir());
    play_refresh_obstacles();
    play_sync_world();
    play_autoplay(0);
    const auto* r = static_cast<const PrismGameRunnerV1*>(kernel_.service(PRISM_GAME_RUNNER_SERVICE));
    if (!r) notify("warn", "스크립트 실행기(prism.script 플러그인)가 없어 몸체만 돈다", "play");
    else if (r->start(r->user, GameHost::table(this)) == 0) pd.runner = r;
    play_flush_nodes();
  }
  const PrismGameRunnerV1* r = pd.runner;
  for (int i = 0; i < steps; ++i) {
    if (r) r->fixed_update(r->user, kPlayStep);
    play_flush_nodes();
    play_step_once(nullptr);
    if (r && !pd.touch_events.empty()) {
      pd.game_contacts.clear();
      for (const PlayData::TouchEvent& e : pd.touch_events) {
        PrismGameContact c{e.a, e.b, {}, {}, e.speed, e.trigger, e.begin};
        put(c.point, e.point);
        put(c.normal, e.normal);
        pd.game_contacts.push_back(c);
      }
      r->contacts(r->user, pd.game_contacts.data(), uint32_t(pd.game_contacts.size()));
    }
    pd.touch_events.clear();
    play_anim_step(kPlayStep);
    if (!pd.anim_events.empty()) {
      if (r && r->struct_size >= offsetof(PrismGameRunnerV1, anim_events) + sizeof(r->anim_events)) {
        const std::vector<std::pair<NodeId, AnimEvent>> list = std::move(pd.anim_events);  // 스크립트가 새 동작을 틀 수 있다
        pd.anim_events.clear();
        pd.anim_rows.clear();
        for (const auto& [id, e] : list)
          if (auto it = pd.anims.find(id); it != pd.anims.end())
            pd.anim_rows.push_back({id, e.name.c_str(), it->second->player.set().clips[size_t(e.clip)].name.c_str(), e.layer});
        r->anim_events(r->user, pd.anim_rows.data(), uint32_t(pd.anim_rows.size()));
      }
      pd.anim_events.clear();
    }
  }
  if (r) r->update(r->user, dt);
  play_flush_nodes();
  play_anim_pose(dt);
  game_input_.end_frame();
  play_default_camera();
}

// ---------------------------------------------------------------- 명령

void Editor::Impl::register_game_commands() {
  Editor& E = ed;
  def("input.send",
      "게임에 키·마우스·패드 입력을 넣는다 (play.start mode game에서). 창은 프레임마다 한 번 묶어 부르고, AI도 이것으로 게임을 해 볼 수 있다. "
      "events의 항목: [\"key\", \"KeyW\", 1] (뗄 때 0. 이름은 KeyboardEvent.code), [\"button\", 0, 1] (0 왼쪽·1 가운데·2 오른쪽), "
      "[\"move\", dx, dy] (픽셀), [\"wheel\", dy], [\"pad\", 번호, 0~1, 패드], [\"axis\", 번호, -1~1, 패드], [\"plug\", 패드, 1] (뽑힐 때 0), [\"action\", \"jump\", 0~1, 플레이어] (화면의 스틱과 단추. 플레이어는 1~4, 없으면 1), [\"release\"] (모두 떼기). "
      "패드는 0~3이고 플레이어 1~4의 것이다 (없으면 0). "
      "눌린 키는 뗄 때까지 눌려 있다. 결과의 mouse_lock은 게임이 마우스를 가두고 싶어 하는지, rumble은 떨 패드 [패드, 센 쪽, 여린 쪽, 초]",
      R"J({"type":"object","title":"게임 입력 넣기","x-history":false,"x-group":"play","x-ui":"none","x-ui-why":"사람은 게임 화면에서 키와 마우스로 넣는다",
          "additionalProperties":false,"required":["events"],
          "properties":{"events":{"type":"array","maxItems":1000,"items":{"type":"array","minItems":1,"maxItems":4},"title":"입력 사건"}},
          "x-result":{"type":"object","properties":{"active":{"type":"boolean","title":"게임이 도는가"},"mouse_lock":{"type":"boolean","title":"마우스 가두기"},"rumble":{"type":"array","title":"패드 진동 [패드, 센 쪽, 여린 쪽, 초]","items":{"type":"array","items":{"type":"number"}}}}}})J",
      [&E](const Json& a) -> Out {
        const bool on = E.play_info_.active && E.play_info_.mode == "game";
        GameInput& in = E.game_input_;
        if (on)
          for (const Json& e : a["events"].arr()) {
            const std::string kind = e[0].is_str() ? e[0].as_str() : "";
            auto num = [&](size_t i) { return e.size() > i && e[i].is_num() ? e[i].as_num() : 0.0; };
            if (kind == "key" && e.size() > 1 && e[1].is_str()) in.key(e[1].as_str(), num(2) != 0);
            else if (kind == "button") in.mouse_button(int(num(1)), num(2) != 0);
            else if (kind == "move") in.mouse_move(num(1), num(2));
            else if (kind == "wheel") in.wheel(num(1));
            else if (kind == "pad") in.pad_button(int(num(1)), num(2), int(num(3)));
            else if (kind == "axis") in.pad_axis(int(num(1)), num(2), int(num(3)));
            else if (kind == "plug") in.pad_connected(int(num(1)), num(2) != 0);
            else if (kind == "action" && e.size() > 1 && e[1].is_str()) in.touch(e[1].as_str(), num(2), e.size() > 3 ? int(num(3)) : 1);
            else if (kind == "release") in.release_all();
            else return err("모르는 입력: " + e.stringify());
          }
        Json r = Json::object();
        r.set("active", on);
        r.set("mouse_lock", on && in.want_mouse_lock());
        if (const auto list = in.take_rumble(); !list.empty()) {
          Json rows = Json::array();
          for (const GameInput::Rumble& b : list) {
            Json row = Json::array();
            for (double v : {double(b.pad), b.strong, b.weak, b.seconds}) row.push(v);
            rows.push(std::move(row));
          }
          r.set("rumble", std::move(rows));
        }
        return ok(std::move(r));
      });

  // 저장 칸. 되돌리기 기록에는 안 들어간다 (씬이 아니라 게임이 쓰는 파일). 비운 칸의 마지막 저장은 파일로 남는다
  auto saves = [this, &E]() -> GameSaves& {
    if (!E.playing()) E.game_saves_.set_dir(saves_dir());
    return E.game_saves_;
  };
  def("game.save.list", "이 게임(프로젝트)의 저장 칸. 스크립트의 save.*가 쓴 것이고, 자리는 엔진이 정한다",
      R"J({"type":"object","title":"게임 저장 칸","x-readonly":true,"x-group":"game","additionalProperties":false,"properties":{},
          "x-result":{"type":"object","properties":{"slots":{"type":"array","title":"칸","items":{"type":"object","properties":{
            "slot":{"type":"string","title":"칸"},"version":{"type":"number","title":"저장 판"},"time":{"type":"number","title":"저장한 때 (1970년부터 초)"},"size":{"type":"integer","title":"크기(바이트)"}}}}}}})J",
      [saves](const Json&) -> Out {
        Json list = Json::array();
        GameSaves& g = saves();
        for (const std::string& n : g.slots()) {
          std::string text;
          if (!g.read(n, &text)) continue;
          const Json j = Json::parse(text);
          Json s = Json::object();
          s.set("slot", n);
          s.set("version", j.num("version", 1));
          s.set("time", j.num("time", 0));
          s.set("size", double(text.size()));
          list.push(std::move(s));
        }
        Json r = Json::object();
        r.set("slots", std::move(list));
        return ok(std::move(r));
      });
  def("game.save.get", "저장 칸 하나의 값",
      R"J({"type":"object","title":"게임 저장 읽기","x-readonly":true,"x-group":"game","additionalProperties":false,"required":["slot"],
          "properties":{"slot":{"type":"string","minLength":1,"maxLength":40,"title":"칸"}},
          "x-result":{"type":"object","properties":{"slot":{"type":"string","title":"칸"},"version":{"type":"number","title":"저장 판"},"data":{"type":"object","title":"값"}}}})J",
      [saves](const Json& a) -> Out {
        std::string text;
        if (!saves().read(a.str("slot"), &text)) return err("빈 저장 칸: " + a.str("slot"));
        const Json j = Json::parse(text);
        Json r = Json::object();
        r.set("slot", a.str("slot"));
        r.set("version", j.num("version", 1));
        r.set("data", j["data"].is_obj() ? j["data"] : Json::object());
        return ok(std::move(r));
      });
  def("game.save.put",
      "저장 칸을 쓴다 (시험할 때: 끝판 직전 저장 만들기, 처음부터 해 보기). data가 없으면 칸을 비운다. 되돌리기에는 안 들어가고, 비운 칸의 마지막 저장은 저장 폴더에 .gone 파일로 남는다. "
      "게임이 도는 동안에는 못 쓴다",
      R"J({"type":"object","title":"게임 저장 고치기","x-history":false,"x-group":"game","x-panel":"게임 저장","additionalProperties":false,"required":["slot"],
          "properties":{"slot":{"type":"string","minLength":1,"maxLength":40,"default":"main","title":"칸 (소문자·숫자·-)"},
                        "data":{"type":"object","title":"값 (비우면 칸도 비운다)"},
                        "version":{"type":"number","minimum":0,"default":1,"title":"저장 판"}},
          "x-result":{"type":"object","properties":{"slot":{"type":"string","title":"칸"},"size":{"type":"integer","title":"크기(바이트)"}}}})J",
      [saves, &E](const Json& a) -> Out {
        if (E.playing()) return err("플레이 중에는 게임이 저장을 쓴다 (play.stop 뒤에)");
        std::string text, why;
        if (a["data"].is_obj()) {
          Json j = Json::object();
          j.set("version", a.num("version", 1));
          j.set("time", std::floor(double(std::time(nullptr))));
          j.set("data", a["data"]);
          text = j.stringify();
        }
        if (!saves().write(a.str("slot"), text, &why)) return err(why);
        E.storage_dirty_ = true;
        Json r = Json::object();
        r.set("slot", a.str("slot"));
        r.set("size", double(text.size()));
        return ok(std::move(r));
      });

  def("physics.query",
      "모양이 겹치거나 쓸면서 닿는 몸체를 찾는다 (편집 중에는 씬의 몸체, 플레이 중에는 움직인 자리 그대로). motion이 없으면 겹친 것, 있으면 그만큼 옮기며 닿는 것을 가까운 차례로. "
      "node가 0이면 땅이나 건물. 스크립트는 physics.overlapSphere, sweepSphere 같은 것을 쓴다",
      R"J({"type":"object","title":"모양으로 찾기","x-readonly":true,"x-group":"physics","additionalProperties":false,"required":["shape","at"],
          "properties":{"shape":{"type":"string","enum":["sphere","box","capsule","ray"],"default":"sphere","title":"모양 (구, 상자, 캡슐, 광선)"},
                        "at":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"가운데 (캡슐은 한 끝, 광선은 시작점)"},
                        "to":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"캡슐의 다른 끝"},
                        "radius":{"type":"number","exclusiveMinimum":0,"maximum":10000,"default":0.5,"title":"반지름 (m)"},
                        "size":{"type":"array","items":{"type":"number","exclusiveMinimum":0},"minItems":3,"maxItems":3,"default":[1,1,1],"title":"상자 크기 (m)"},
                        "rotation":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"default":[0,0,0],"title":"상자 돌림 (도)"},
                        "motion":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"default":[0,0,0],"title":"옮기는 거리 (m)"},
                        "layers":{"type":"array","items":{"type":"string"},"title":"볼 충돌 층 (없으면 모두)"},
                        "triggers":{"type":"boolean","default":false,"title":"트리거도"},
                        "all":{"type":"boolean","default":true,"title":"모두 (끄면 처음 것만)"},
                        "ignore":{"type":"integer","minimum":0,"default":0,"title":"지나갈 노드"}},
          "x-result":{"type":"object","properties":{"count":{"type":"integer","title":"찾은 수"},"hits":{"type":"array","title":"가까운 차례","items":{"type":"object","properties":{
            "node":{"type":"integer","title":"노드"},"name":{"type":"string","title":"이름"},"point":{"type":"array","items":{"type":"number"},"title":"닿은 자리"},
            "normal":{"type":"array","items":{"type":"number"},"title":"면 방향"},"distance":{"type":"number","title":"간 거리 (m)"}}}}}}})J",
      [&E](const Json& a) -> Out {
        PrismGameQuery q{};
        const std::string shape = a.str("shape", "sphere");
        q.shape = shape == "ray" ? PRISM_GAME_RAY : shape == "box" ? PRISM_GAME_BOX : shape == "capsule" ? PRISM_GAME_CAPSULE : PRISM_GAME_SPHERE;
        auto read = [&](const char* key, double out[3], double k) {
          for (size_t i = 0; a[key].is_arr() && i < 3; ++i) out[i] = a[key][i].as_num() * k;
        };
        read("at", q.at, 1);
        if (q.shape == PRISM_GAME_CAPSULE) {
          if (!a["to"].is_arr()) return err("캡슐은 to가 있어야 함");
          read("to", q.size, 1);
        } else {
          q.size[0] = q.size[1] = q.size[2] = 0.5;
          read("size", q.size, 0.5);
        }
        read("rotation", q.rotation, 1);
        read("motion", q.motion, 1);
        q.radius = a.num("radius", 0.5);
        q.triggers = a.flag("triggers", false);
        q.all = a.flag("all", true);
        q.ignore = NodeId(a.num("ignore", 0));
        q.layers = ~0u;
        const Scene& sc = E.scene();
        if (a["layers"].is_arr()) {
          q.layers = 0;
          for (const Json& l : a["layers"].arr()) {
            const int i = layer_index(sc, l.as_str());
            if (i < 0) return err("없는 충돌 층: " + l.as_str());
            q.layers |= 1u << i;
          }
        }
        if (!good(q)) return err(q.shape == PRISM_GAME_RAY ? "광선은 motion이 있어야 함" : "값이 맞지 않음");
        phys::World w;
        std::vector<NodeId> ids;
        std::vector<NodeBody> triggers;
        still_world(E, q.ignore, &w, &ids, &triggers);
        Json list = Json::array();
        for (const Found& f : ask(w, triggers, q, [](NodeId) { return false; })) {
          const NodeId id = f.body == -1 ? 0 : f.body < -1 ? triggers[size_t(-2 - f.body)].id : ids[size_t(f.body)];
          Json h = Json::object();
          h.set("node", double(id));
          h.set("name", id ? sc.get(id)->name : std::string(f.body == -1 ? "땅" : "건물"));
          h.set("point", num3(f.hit.point));
          h.set("normal", num3(f.hit.normal));
          h.set("distance", std::round(f.hit.t * 10000.0) / 10000.0);
          list.push(std::move(h));
        }
        Json r = Json::object();
        r.set("count", double(list.size()));
        r.set("hits", std::move(list));
        return ok(std::move(r));
      });

  def("physics.raycast",
      "광선을 쏴 처음 맞는 몸체를 찾는다 (편집 중에는 씬의 몸체, 플레이 중에는 움직인 자리 그대로). node가 0이면 땅이나 건물. ignore 노드와 그 아래는 지나간다",
      R"J({"type":"object","title":"광선 쏘기","x-readonly":true,"x-group":"physics","additionalProperties":false,"required":["from","direction"],
          "properties":{"from":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"시작점 (m)"},
                        "direction":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"방향"},
                        "distance":{"type":"number","exclusiveMinimum":0,"maximum":100000,"default":1000,"title":"닿는 거리 (m)"},
                        "ignore":{"type":"integer","minimum":0,"default":0,"title":"지나갈 노드"}},
          "x-result":{"type":"object","properties":{"hit":{"type":"boolean","title":"맞음"},"node":{"type":"integer","title":"맞은 노드"},"name":{"type":"string","title":"이름"},
            "point":{"type":"array","items":{"type":"number"},"title":"맞은 자리"},"normal":{"type":"array","items":{"type":"number"},"title":"면 방향"},"distance":{"type":"number","title":"거리 (m)"}}}})J",
      [&E](const Json& a) -> Out {
        auto v3 = [](const Json& j) { return DVec3{j[0].as_num(), j[1].as_num(), j[2].as_num()}; };
        const DVec3 from = v3(a["from"]);
        DVec3 dir = v3(a["direction"]);
        const double l = xf::length(dir);
        if (l < 1e-9) return err("direction의 길이가 0임");
        dir = dir * (1.0 / l);
        const NodeId ignore = NodeId(a.num("ignore", 0));
        const Scene& sc = E.scene();
        phys::World w;
        std::vector<NodeId> ids;
        still_world(E, ignore, &w, &ids, nullptr);
        phys::RayHit h;
        int body = -1;
        Json r = Json::object();
        const bool hit = cast(w, from, dir, a.num("distance", 1000), [](size_t) { return false; }, &h, &body);
        r.set("hit", hit);
        if (hit) {
          const NodeId id = body < 0 ? 0 : ids[size_t(body)];
          r.set("node", double(id));
          r.set("name", id ? sc.get(id)->name : std::string(body < 0 ? "땅" : "건물"));
          r.set("point", num3(h.point));
          r.set("normal", num3(h.normal));
          r.set("distance", std::round(h.t * 10000.0) / 10000.0);
        }
        return ok(std::move(r));
      });

  ed.add_component_type({"script", "스크립트",
                         "게임(play.start mode game)에서 이 노드를 움직이는 TS 파일. 파일은 script.file.* 명령으로 읽고 쓰고, values는 파일의 공개 값(export const values)을 덮는다",
                         Json::parse(R"J({"type":"object","additionalProperties":false,"properties":{
    "file":{"type":"string","maxLength":200,"default":"","title":"파일","x-widget":"script"},
    "enabled":{"type":"boolean","default":true,"title":"켜기"},
    "values":{"type":"object","additionalProperties":true,"default":{},"title":"공개 값","x-widget":"script-values"}}})J"),
                         "prism.editor"});
}

}  // namespace prism::editor
