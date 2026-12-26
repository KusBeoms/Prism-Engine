// 게임 방식 플레이: 스크립트 실행기(prism/game_abi.h)에 주는 함수, 캐릭터 이동, 접촉 알림, input.send와 physics.raycast.
#include <algorithm>
#include <cstddef>
#include <cmath>
#include <cstring>
#include <optional>
#include <span>

#include "editor_impl.hpp"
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
      if (!skip(triggers[i].id)) test(triggers[i].body, -2 - int(i));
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

// 캐릭터 몸은 발에서 step 위부터 머리까지 놓인 구 몇 개다. 발 쪽은 비워 두고 아래로 쏜 광선으로 디딘다:
// 계단과 경사를 따로 다루지 않아도 step 높이까지 올라선다.
void Editor::play_characters(double dt) {
  PlayData& pd = *play_data_;
  Scene* sc = scene(play_info_.scene);
  phys::World& w = pd.world;
  pd.char_contacts.clear();
  pd.char_contact_nodes.clear();
  bool moved = false;
  std::vector<phys::Contact> cs;
  static thread_local std::vector<uint32_t> near;
  for (auto it = pd.characters.begin(); it != pd.characters.end();) {
    PlayData::Character& c = it->second;
    if (!sc->has(c.id)) {
      it = pd.characters.erase(it);
      continue;
    }
    ++it;
    phys::Body ball;
    ball.layer = uint8_t(std::max(0, layer_index(*sc, sc->get(c.id)->components["collider"].str("layer"))));
    auto own = [&](size_t i) { return pd.body_owner[i] == c.id || !w.meets(ball, w.bodies[i]); };
    c.vel.x = c.wish.x;
    c.vel.z = c.wish.z;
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
          if (iter == 0) {
            pd.char_contacts.push_back(deep);
            pd.char_contacts.back().b = int(i);
            pd.char_contacts.back().approach = std::max(0.0, into);
            pd.char_contact_nodes.push_back(c.id);
          }
          phys::Body& o = w.bodies[i];
          if (o.dynamic && into > 0) {  // 움직이는 몸체는 밀어 준다: 걷는 빠르기까지만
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
      phys::Contact k;
      k.b = under;
      k.point = best.point;
      k.normal = best.normal;
      k.approach = std::max(0.0, -c.vel.y);
      pd.char_contacts.push_back(k);
      pd.char_contact_nodes.push_back(c.id);
      next.y = g;
      c.vel.y = 0;
      c.ground = true;
    } else {
      c.ground = false;
    }
    if (xf::length(next - c.feet) < 1e-9) continue;
    c.vel.x = (next.x - c.feet.x) / dt;  // 막힌 만큼 뺀 진짜 빠르기
    c.vel.z = (next.z - c.feet.z) / dt;
    c.feet = next;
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
    li->second.dirty = true;
    pd.live_dirty = moved = true;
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
    }
  }
  if (const Node* n = sc.get(id))
    for (NodeId c : n->children) play_pose_nodes(c);
}

void Editor::play_flush_nodes() {
  PlayData& pd = *play_data_;
  Scene* sc = scene(play_info_.scene);
  if (!sc || !pd.live_dirty) return;
  pd.live_dirty = false;
  const bool synced = pd.world_built && pd.world_rev == sc->revision();
  for (auto& [id, l] : pd.live) {
    if (!l.dirty) continue;
    l.dirty = false;
    const Node* n = sc->get(id);
    if (!n) continue;
    Json t = node_transform(*n).is_obj() ? node_transform(*n) : Json::object();
    set_trs(t, l.trs);
    sc->set_component(id, "transform", std::move(t));
    pd.sim_nodes.insert(id);
    if (synced) play_pose_nodes(id);
  }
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
  if (!pd.triggers.empty()) {
    std::vector<phys::Contact> cs;
    for (NodeBody& t : pd.triggers) {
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
  static uint32_t find(void* h, const char* name, uint64_t* out, uint32_t cap) {
    uint32_t n = 0;
    for (const auto& [id, nd] : sc(h).nodes())
      if (nd.name == name) {
        if (n < cap) out[n] = id;
        ++n;
      }
    return n;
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
    l->dirty = true;
    data(h).live_dirty = true;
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
    if (!b || !b->dynamic) return 0;
    b->vel = b->vel + vec(v) * (1.0 / b->mass);
    b->sleeping = false;
    b->still = 0;
    return 1;
  }
  static int32_t push(void* h, uint64_t id, PrismGamePush what, const double v[3], const double* at) {
    phys::Body* b = finite(v) && (!at || finite(at)) ? body(h, id) : nullptr;
    if (!b || !b->dynamic) return 0;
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
    if (fresh) {
      const DVec3 o = node_world(sc(h), id).t;
      const xf::Box b = node_world_bounds(sc(h), id);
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

  static const PrismGameHostV1* table(Editor* e) {
    static PrismGameHostV1 t;
    t = {sizeof(PrismGameHostV1), e, node, children, find, scripts, get, set, visible, impulse, spawn, destroy, character, character_state,
         character_move, character_jump, character_teleport, raycast, camera_set, camera_get, input_actions, input_action, input_get, input_mouse,
         mouse_lock, command, restart, notify, anim_clip, anim_clip_name, anim_joint, anim_play, anim_stop, anim_set, anim_state, push, layer, query};
    return &t;
  }
};

void Editor::play_game_frame(int steps, double dt) {
  PlayData& pd = *play_data_;
  if (!pd.runner_tried) {
    pd.runner_tried = true;
    game_input_.reset();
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
  play_anim_pose();
  game_input_.end_frame();
  play_default_camera();
}

// ---------------------------------------------------------------- 명령

void Editor::Impl::register_game_commands() {
  Editor& E = ed;
  def("input.send",
      "게임에 키·마우스·패드 입력을 넣는다 (play.start mode game에서). 창은 프레임마다 한 번 묶어 부르고, AI도 이것으로 게임을 해 볼 수 있다. "
      "events의 항목: [\"key\", \"KeyW\", 1] (뗄 때 0. 이름은 KeyboardEvent.code), [\"button\", 0, 1] (0 왼쪽·1 가운데·2 오른쪽), "
      "[\"move\", dx, dy] (픽셀), [\"wheel\", dy], [\"pad\", 번호, 0~1], [\"axis\", 번호, -1~1], [\"release\"] (모두 떼기). "
      "눌린 키는 뗄 때까지 눌려 있다. 결과의 mouse_lock은 게임이 마우스를 가두고 싶어 하는지",
      R"J({"type":"object","title":"게임 입력 넣기","x-history":false,"x-group":"play","x-ui":"none","x-ui-why":"사람은 게임 화면에서 키와 마우스로 넣는다",
          "additionalProperties":false,"required":["events"],
          "properties":{"events":{"type":"array","maxItems":1000,"items":{"type":"array","minItems":1,"maxItems":3},"title":"입력 사건"}},
          "x-result":{"type":"object","properties":{"active":{"type":"boolean","title":"게임이 도는가"},"mouse_lock":{"type":"boolean","title":"마우스 가두기"}}}})J",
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
            else if (kind == "pad") in.pad_button(int(num(1)), num(2));
            else if (kind == "axis") in.pad_axis(int(num(1)), num(2));
            else if (kind == "release") in.release_all();
            else return err("모르는 입력: " + e.stringify());
          }
        Json r = Json::object();
        r.set("active", on);
        r.set("mouse_lock", on && in.want_mouse_lock());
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
