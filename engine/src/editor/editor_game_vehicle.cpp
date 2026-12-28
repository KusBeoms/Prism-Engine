// 게임 방식 플레이의 탈것: vehicle 컴포넌트가 있는 몸체와 그 아래 wheel 노드를 묶고, 고정 단계마다 풀고, 바퀴 노드를 옮긴다.
#include <algorithm>

#include "editor_impl.hpp"
#include "prism/editor/colliders.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/state.hpp"

namespace prism::editor {

// 월드를 다시 만든 뒤: 있던 것은 조종과 바퀴 상태를 이어 간다
void Editor::play_vehicles_bind() {
  PlayData& pd = *play_data_;
  const Scene& sc = *scene(play_info_.scene);
  std::map<NodeId, PlayData::Car> old = std::move(pd.cars);
  pd.cars.clear();
  for (const NodeId id : sc.with("vehicle")) {
    const Node& n = *sc.get(id);
    const Json& c = n.components["vehicle"];
    if (!c.is_obj() || !c.flag("enabled", true)) continue;
    const auto body = pd.body_of.find(id);
    const bool fresh = !old.count(id);
    if (body == pd.body_of.end() || body->second.first || !pd.world.bodies[body->second.second].dynamic) {
      if (fresh && !pd.puppets.count(id)) notify("warn", "탈것에는 움직이는 물리 몸체가 필요함: " + n.name, "play", id);
      continue;
    }
    PlayData::Car car = fresh ? PlayData::Car{} : std::move(old.at(id));
    car.v.body = int(body->second.second);
    vehicle_values(c, &car.v);
    const phys::Body& b = pd.world.bodies[body->second.second];
    std::vector<Wheel> wheels;
    std::vector<xf::Affine> rest;
    const xf::M3 unturn = b.rot.transposed();
    for (NodeId w : sc.subtree(id)) {
      const Json& wc = sc.get(w)->components["wheel"];
      if (!wc.is_obj()) continue;
      const auto was = std::find_if(car.v.wheels.begin(), car.v.wheels.end(), [&](const Wheel& k) { return k.node == w; });
      if (was != car.v.wheels.end()) {
        wheels.push_back(*was);
        rest.push_back(car.rest[size_t(was - car.v.wheels.begin())]);
      } else {
        Wheel k;
        k.node = w;
        const xf::Affine at = node_world(sc, w);
        k.at = unturn * (at.t - b.pos);
        wheels.push_back(k);
        rest.push_back({unturn * at.l, k.at});
      }
      wheel_values(wc, &wheels.back());
    }
    if (wheels.empty() && fresh) notify("warn", "탈것 아래에 wheel 컴포넌트가 있는 노드가 없음: " + n.name, "play", id);
    car.v.wheels = std::move(wheels);
    car.rest = std::move(rest);
    pd.cars.emplace(id, std::move(car));
  }
}

void Editor::play_vehicles(double dt) {
  PlayData& pd = *play_data_;
  phys::World& w = pd.world;
  static thread_local std::vector<uint32_t> near;
  for (auto& [id, car] : pd.cars) {
    const int self = car.v.body;
    const phys::Body& me = w.bodies[size_t(self)];
    step_vehicle(car.v, w, dt, [&](DVec3 from, DVec3 dir, double max, phys::RayHit* hit, int* body) {
      bool found = false;
      phys::RayHit h;
      if (phys::raycast_ground(w, from, dir, max, &h)) *hit = h, *body = -1, max = h.t + 1e-6, found = true;
      near.clear();
      w.tree.query(from, dir, max, near);
      std::sort(near.begin(), near.end());
      for (const uint32_t i : near) {
        if (int(i) == self || !w.meets(me, w.bodies[i]) || (w.bodies[i].jointed && me.jointed && w.bodies[i].dynamic) || !phys::raycast(w.bodies[i], from, dir, max, &h)) continue;
        *hit = h, *body = int(i), max = h.t, found = true;
      }
      return found;
    });
  }
}

// 몸체가 옮겨진 뒤 바퀴 노드를 놓는다
void Editor::play_vehicles_pose() {
  PlayData& pd = *play_data_;
  Scene* sc = scene(play_info_.scene);
  if (pd.cars.empty() || !sc) return;
  const bool synced = pd.world_built && pd.world_rev == sc->revision(), same_live = pd.live_rev == sc->revision();
  for (auto& [id, car] : pd.cars) {
    const phys::Body& b = pd.world.bodies[size_t(car.v.body)];
    if (b.off || b.sleeping) continue;
    for (size_t i = 0; i < car.v.wheels.size(); ++i) {
      const Wheel& k = car.v.wheels[i];
      const Node* n = sc->get(k.node);
      if (!n) continue;
      const xf::M3 turn = xf::rot_y(k.turn) * xf::rot_x(-k.spin);
      const xf::Affine world{b.rot * (turn * car.rest[i].l), b.pos + b.rot * (k.at + DVec3{0, k.lift, 0})};
      const xf::Affine local = n->parent ? xf::inverse(node_world(*sc, n->parent)) * world : world;
      const xf::Trs was = node_trs(*n), t = xf::decompose(local);
      sc->set_pose(k.node, {t.position.x, t.position.y, t.position.z, t.rotation.x, t.rotation.y, t.rotation.z, was.scale.x, was.scale.y, was.scale.z});
      pd.sim_nodes.insert(k.node);
      pd.live.erase(k.node);
    }
  }
  if (synced) pd.world_rev = pd.obstacles_rev = sc->revision();
  if (same_live) pd.live_rev = sc->revision();
}

}  // namespace prism::editor
