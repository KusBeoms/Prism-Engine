// 플레이 중의 천과 밧줄: cloth·rope 컴포넌트를 SoftBody로 묶고 고정 단계마다 풀어 그릴 모습을 만든다.
// 씬의 노드는 건드리지 않아서 플레이가 끝나면 처음 모습 그대로다.
#include <algorithm>
#include <cmath>

#include "editor_impl.hpp"
#include "prism/editor/joints.hpp"
#include "prism/editor/soft.hpp"
#include "prism/editor/state.hpp"
#include "prism/gfx/environment.hpp"

namespace prism::editor {

namespace {
constexpr double kFar = 150;     // 이보다 먼 카메라만 있으면 쉰다 (m)
constexpr double kStill = 0.02;  // m/s

// 두 끝 사이에 길이가 맞는 포물선으로 늘어뜨리고 점을 고르게 놓는다
void hang(std::vector<DVec3>& p, DVec3 a, DVec3 b, double length) {
  constexpr int kSteps = 256;
  const auto at = [&](double t, double sag) { return a + (b - a) * t - DVec3{0, sag * 4 * t * (1 - t), 0}; };
  const auto arc = [&](double sag) {
    double l = 0;
    for (int i = 0; i < kSteps; ++i) l += xf::length(at(double(i + 1) / kSteps, sag) - at(double(i) / kSteps, sag));
    return l;
  };
  double lo = 0, hi = length;
  for (int i = 0; i < 30; ++i) (arc((lo + hi) / 2) < length ? lo : hi) = (lo + hi) / 2;
  const double total = arc(lo);
  double gone = 0;
  size_t next = 0;
  for (int i = 0; i < kSteps; ++i) {
    const DVec3 from = at(double(i) / kSteps, lo), to = at(double(i + 1) / kSteps, lo);
    const double l = xf::length(to - from);
    for (; next < p.size() && total * double(next) / double(p.size() - 1) <= gone + l; ++next)
      p[next] = l > 0 ? from + (to - from) * ((total * double(next) / double(p.size() - 1) - gone) / l) : from;
    gone += l;
  }
  for (; next < p.size(); ++next) p[next] = b;
}
}  // namespace

// 씬이 바뀐 뒤: 있던 것은 모습과 고정을 이어 간다
void Editor::play_softs_bind() {
  PlayData& pd = *play_data_;
  const Scene& sc = *scene(play_info_.scene);
  for (auto it = pd.softs.begin(); it != pd.softs.end();) {
    const Node* n = sc.get(it->first);
    if (n && soft_shape(*n)) {
      ++it;
      continue;
    }
    soft_poses_.erase(it->first);
    it = pd.softs.erase(it);
  }
  for (const auto& [id, n] : sc.nodes()) {
    SoftShape s;
    if (!soft_shape(n, &s)) continue;
    const bool rope = s.rope;
    const Json& c = n.components[rope ? "rope" : "cloth"];
    auto [it, fresh] = pd.softs.try_emplace(id);
    PlayData::Soft& k = it->second;
    if (!fresh && k.comp == c) continue;
    const bool same = !fresh && k.body.shape == s;
    if (!same) k.body.reset(s, node_world(sc, id));
    const double bend = soft_values(n, &k.body);
    const bool pins = !same || k.comp.str("pins") != c.str("pins") || k.comp.str("to") != c.str("to") || k.comp.flag("pinned", true) != c.flag("pinned", true);
    k.comp = c;
    k.on = c.flag("enabled", true);
    k.body.asleep = false;
    if (pins) {
      k.body.unpin(-1);
      NodeId to = 0;
      for (int i : soft_pins(n, s)) {
        if (i >= 0) {
          k.body.pin(uint32_t(i), id, s.rest(size_t(i)));
          continue;
        }
        to = find_near(sc, id, c.str("to"));
        if (!to) {
          notify("warn", "밧줄을 맬 노드를 찾지 못함: " + c.str("to"), "play", id);
          continue;
        }
        k.body.pin(uint32_t(s.rows - 1), to, {});
      }
      if (to && !same) {  // 두 끝 사이에 늘어진 채로 시작한다
        hang(k.body.p, k.body.p[0], node_world(sc, to).t, s.height);
        k.body.prev = k.body.p;
      }
      for (SoftBody::Pin& p : k.body.pins) p.from = p.to = p.node ? node_world(sc, p.node).point(p.at) : p.at;
    }
    k.body.build(bend);
  }
}

void Editor::play_softs(double dt) {
  PlayData& pd = *play_data_;
  if (pd.softs.empty()) return;
  const Scene& sc = *scene(play_info_.scene);
  phys::World& w = pd.world;
  static thread_local std::vector<uint32_t> near;
  static thread_local std::vector<const phys::Body*> bodies;
  static thread_local std::vector<SoftCapsule> capsules;
  const EnvironmentRuntime& env = environment();
  const uint32_t seed = uint32_t(environment_settings().seed);
  const bool windy = env.weather.current.wind_speed > 0.05;
  for (auto& [id, k] : pd.softs) {
    SoftBody& b = k.body;
    const Node* n = sc.get(id);
    if (!n || !k.on) continue;
    const xf::Box box = b.bounds();
    const auto away = [&](DVec3 eye) { return xf::length(eye - box.center()) - xf::length(box.size()) * 0.5; };
    double eye = away(view_eye);
    for (int i = 1; i < play_info_.views; ++i) eye = std::min(eye, away(play_info_.more[size_t(i - 1)].eye));
    k.hidden = effective_flags(sc, id).hidden;
    if (eye > kFar || k.hidden) continue;
    bool moved = false;
    for (SoftBody::Pin& p : b.pins) {
      if (p.node && !sc.has(p.node)) {  // 맨 노드가 사라졌다: 그 자리에 남는다
        p.at = p.to;
        p.node = 0;
      }
      p.to = p.node ? node_world(sc, p.node).point(p.at) : p.at;
      const double jump = xf::length(p.to - p.from);
      moved = moved || jump > 1e-6;
      if (jump > 5) k.warp = true;  // 순간 이동: 통째로 옮긴다
    }
    if (std::exchange(k.warp, false) && !b.pins.empty()) {
      const DVec3 go = b.pins[0].to - b.pins[0].from;
      for (DVec3& q : b.p) q = q + go;
      for (SoftBody::Pin& p : b.pins) p.from = p.to;
    }
    xf::Box around = box;
    const DVec3 pad{0.5, 0.5, 0.5};
    around.lo = around.lo - pad;
    around.hi = around.hi + pad;
    near.clear();
    bodies.clear();
    capsules.clear();
    w.tree.query(around, near);
    bool stir = false;
    for (uint32_t i : near) {
      const phys::Body& o = w.bodies[i];
      if (o.off || (i < pd.body_owner.size() && pd.body_owner[i])) continue;  // 캐릭터는 캡슐로
      bodies.push_back(&o);
      stir = stir || ((o.dynamic || o.kinematic) && !o.sleeping);
    }
    for (const auto& [cid, c] : pd.characters) {
      if (c.limp) continue;
      const double up = std::max(c.radius, c.height - c.radius);
      if (c.feet.x + c.radius < around.lo.x || c.feet.x - c.radius > around.hi.x || c.feet.z + c.radius < around.lo.z || c.feet.z - c.radius > around.hi.z ||
          c.feet.y + c.height < around.lo.y || c.feet.y > around.hi.y)
        continue;
      capsules.push_back({c.feet + DVec3{0, c.radius, 0}, c.feet + DVec3{0, up, 0}, c.vel, c.radius});
      stir = stir || xf::length(c.vel) > 0.01;
    }
    if (b.asleep && !moved && !stir && !(windy && b.wind > 0)) continue;
    b.asleep = false;
    SoftWorld sw;
    sw.gravity = w.gravity;
    sw.bodies = bodies;
    sw.capsules = capsules;
    if (w.has_ground && !w.ground && around.lo.y < 0) {
      sw.ground = [](double, double) { return 0.0; };
    } else if (w.has_ground && w.ground) {
      // 땅은 천 밑 네 귀퉁이와 가운데가 모두 멀면 묻지 않는다
      bool low = false;
      for (const DVec3& q : {around.lo, around.hi, DVec3{around.lo.x, 0, around.hi.z}, DVec3{around.hi.x, 0, around.lo.z}, box.center()}) low = low || w.ground(q.x, q.z) > around.lo.y - 1;
      if (low) sw.ground = [&w](double x, double z) {
        const double y = w.ground(x, z);
        return std::isfinite(y) ? y : -1e300;
      };
    }
    if (windy)
      sw.wind = [&](DVec3 q) {
        const auto v = gfx::wind_at(env.weather.current, {q.x, q.y, q.z}, env.seconds, seed);
        return DVec3{v[0], v[1], v[2]};
      };
    step_soft(b, dt, sw);
    b.still = b.speed < kStill && !moved ? b.still + 1 : 0;
    if (b.still > 40) {
      b.asleep = true;
      std::fill(b.vel.begin(), b.vel.end(), DVec3{});
    }
  }
}

// 프레임마다 한 번: 바뀐 것만 그릴 정점으로 바꾼다
void Editor::play_softs_pose() {
  for (auto& [id, k] : play_data_->softs) {
    if (k.hidden || !k.on) continue;
    SoftPose& pose = soft_poses_[id];
    if (pose.serial == k.body.serial) continue;
    pose.serial = k.body.serial;
    pose.shape = k.body.shape;
    pose.origin = k.body.p[0];
    soft_skin(pose.shape, k.body.p, pose.origin, &pose.skin);
  }
}

}  // namespace prism::editor
