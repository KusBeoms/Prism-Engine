// 플레이 (C3d, 410·411·412): play.start·pause·step·stop·state·changes, 시뮬레이션 한 단계.
// 규칙은 prism/editor/play.hpp 머리말에 있다.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <set>

#include "editor_impl.hpp"
#include "prism/editor/joints.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/state.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

constexpr double kGravity = 9.81;
constexpr double kNone = -std::numeric_limits<double>::infinity();

Json vec_json(DVec3 v) {
  Json a = Json::array();
  a.push(std::round(v.x * 1000.0) / 1000.0);
  a.push(std::round(v.y * 1000.0) / 1000.0);
  a.push(std::round(v.z * 1000.0) / 1000.0);
  return a;
}

// 스스로 움직이는 몸체 (dynamic·kinematic): 플레이어 장애물이 아니고, 시뮬레이션이 옮긴다
bool dynamic_body(const Node& n) {
  const BodyKind k = body_kind(n);
  return k == BodyKind::Dynamic || k == BodyKind::Kinematic;
}

// 원(중심 p, 반지름 r)이 축 정렬 사각형(xz)과 겹치면 밀어낼 벡터
bool push_rect(double& x, double& z, double r, double x0, double x1, double z0, double z1) {
  const double qx = std::clamp(x, x0, x1), qz = std::clamp(z, z0, z1);
  const double dx = x - qx, dz = z - qz, d2 = dx * dx + dz * dz;
  if (d2 >= r * r) return false;
  if (d2 > 1e-18) {
    const double d = std::sqrt(d2), k = (r - d) / d;
    x += dx * k;
    z += dz * k;
    return true;
  }
  // 가운데가 안에 들었다: 가장 얕은 쪽으로
  const double l = x - x0 + r, rr = x1 - x + r, b = z - z0 + r, t = z1 - z + r;
  const double m = std::min({l, rr, b, t});
  if (m == l) x -= l;
  else if (m == rr) x += rr;
  else if (m == b) z -= b;
  else z += t;
  return true;
}

// 건물 상자 안 좌표 (city in_obb와 같은 회전)
void to_local(const city::BuildingBox& b, double x, double z, double& lx, double& lz) {
  const double r = b.rot_deg * xf::kDeg, c = std::cos(r), s = std::sin(r);
  const double dx = x - b.cx, dz = z - b.cz;
  lx = dx * c - dz * s;
  lz = dx * s + dz * c;
}
void to_world(const city::BuildingBox& b, double lx, double lz, double& x, double& z) {
  const double r = b.rot_deg * xf::kDeg, c = std::cos(r), s = std::sin(r);
  x = b.cx + lx * c + lz * s;
  z = b.cz - lx * s + lz * c;
}

Json change_json(const PlayChange& c) {
  Json j = Json::object();
  j.set("id", double(c.id));
  j.set("name", c.name);
  j.set("kind", c.kind);
  Json f = Json::array();
  for (const std::string& s : c.fields) f.push(s);
  j.set("fields", std::move(f));
  j.set("by_play", c.by_play);
  j.set("by_edit", c.by_edit);
  return j;
}

}  // namespace

void Editor::play_refresh_obstacles() {
  PlayData& pd = *play_data_;
  Scene* sc = scene(play_info_.scene);
  if (!sc) return;
  if (pd.obstacles_rev != sc->revision() && play_info_.mode != "game") {  // 게임 방식은 물리 월드만 쓴다
    pd.obstacles.clear();
    for (const auto& [id, n] : sc->nodes()) {
      if (!n.components["mesh"].is_obj() || dynamic_body(n) || n.components["collider"].flag("trigger", false)) continue;
      const xf::Box b = node_world_bounds(*sc, id);
      if (b.empty()) continue;
      pd.obstacles.push_back({id, b});
    }
    pd.obstacles_rev = sc->revision();
  }
  const city::CityModel& m = city_model(play_info_.scene);
  if (pd.buildings_rev != m.revision() || pd.buildings_model != &m) {
    pd.buildings = m.ok() ? m.building_boxes() : std::vector<city::BuildingBox>{};
    pd.buildings_rev = m.revision();
    pd.buildings_model = &m;
  }
}

double Editor::play_support(DVec3 p, double radius, double below, NodeId skip) const {
  const PlayData& pd = *play_data_;
  double g = kNone;
  if (ground_height) {
    const double h = ground_height(p.x, p.z, below);
    if (!std::isnan(h)) g = h;
  } else if (below >= 0) {
    g = 0;
  }
  const Scene* sc = scenes_.count(play_info_.scene) ? scenes_.at(play_info_.scene).get() : nullptr;
  for (const PlayData::Obstacle& o : pd.obstacles) {
    if (o.box.hi.y > below || o.box.hi.y <= g) continue;
    if (skip && sc && sc->is_ancestor(skip, o.id)) continue;
    double x = p.x, z = p.z;
    const double qx = std::clamp(x, o.box.lo.x, o.box.hi.x), qz = std::clamp(z, o.box.lo.z, o.box.hi.z);
    if ((x - qx) * (x - qx) + (z - qz) * (z - qz) > radius * radius) continue;
    g = o.box.hi.y;
  }
  for (const city::BuildingBox& b : pd.buildings) {
    if (b.y1 > below || b.y1 <= g) continue;
    double lx = 0, lz = 0;
    to_local(b, p.x, p.z, lx, lz);
    if (std::abs(lx) <= b.hw + radius && std::abs(lz) <= b.hd + radius) g = b.y1;
  }
  return g;
}

void Editor::play_walk(const PlayInput* input, double dt) {
  Player& pl = play_info_.player;
  const PlayInput in = input ? *input : PlayInput{};
  const double speed = in.run ? 8.0 : 4.0;
  if (play_info_.mode == "fly") {
    const double fs = speed * 2.5;
    pl.velocity = {in.move.x * fs, in.up * fs, in.move.z * fs};
    pl.feet = pl.feet + pl.velocity * dt;
    pl.on_ground = false;
    return;
  }
  pl.velocity.x = in.move.x * speed;
  pl.velocity.z = in.move.z * speed;
  if (pl.on_ground && in.jump) {
    pl.velocity.y = 4.5;
    pl.on_ground = false;
  }
  pl.velocity.y -= kGravity * dt;
  DVec3 next = pl.feet + pl.velocity * dt;
  // 옆으로 막기: 발보다 올라설 높이 넘게 솟고 머리보다 낮게 시작하는 것
  const PlayData& pd = *play_data_;
  const double foot = std::max(pl.feet.y, next.y) + kPlayStepUp, head = next.y + kPlayEye;
  for (int iter = 0; iter < 2; ++iter) {
    for (const PlayData::Obstacle& o : pd.obstacles) {
      if (o.box.hi.y <= foot || o.box.lo.y >= head) continue;
      push_rect(next.x, next.z, kPlayRadius, o.box.lo.x, o.box.hi.x, o.box.lo.z, o.box.hi.z);
    }
    for (const city::BuildingBox& b : pd.buildings) {
      if (b.y1 <= foot || b.y0 >= head) continue;
      double lx = 0, lz = 0;
      to_local(b, next.x, next.z, lx, lz);
      if (push_rect(lx, lz, kPlayRadius, -b.hw, b.hw, -b.hd, b.hd)) to_world(b, lx, lz, next.x, next.z);
    }
  }
  const double g = play_support(next, kPlayRadius * 0.5, std::max(pl.feet.y, next.y) + kPlayStepUp, 0);
  if (g != kNone && next.y <= g) {
    next.y = g;
    pl.velocity.y = 0;
    pl.on_ground = true;
  } else {
    pl.on_ground = false;
  }
  if (next.y < -1000.0) {  // 땅이 없는 곳에서 떨어지면 시작 자리로
    next = play_info_.start;
    pl.velocity = {};
  }
  pl.feet = next;
}

bool Editor::play_sync_world() {
  PlayData& pd = *play_data_;
  Scene* sc = scene(play_info_.scene);
  if (!sc) return false;
  phys::World& w = pd.world;
  if (!pd.world_built || pd.world_rev != sc->revision() || pd.world_buildings_rev != pd.buildings_rev) {
    // 다시 만든다: 움직이던 몸체의 속도·잠은 이어 받는다
    std::map<NodeId, phys::Body> old;
    for (size_t i = 0; i < w.bodies.size() && i < pd.world_nodes.size(); ++i)
      if (pd.world_nodes[i].id) old[pd.world_nodes[i].id] = w.bodies[i];
    for (auto& [id, k] : pd.joints)
      if (k.index >= 0) k.joint = w.joints[size_t(k.index)], k.index = -1;
    w.joints.clear();
    w.apart.clear();
    for (auto& [id, d] : pd.dolls)  // 래그돌의 뼈는 씬 몸체가 아니라 자리까지 이어 받는다
      if (d.first >= 0 && d.active)
        for (size_t i = 0; i < d.rag.parts.size(); ++i) d.rag.parts[i].body.body = w.bodies[size_t(d.first) + i];
    w.bodies.clear();
    pd.world_nodes.clear();
    pd.triggers.clear();
    pd.body_of.clear();
    pd.body_owner.clear();
    for (NodeBody& nb : scene_bodies(*sc)) {
      if (nb.spec.trigger) {
        pd.body_of[nb.id] = {true, pd.triggers.size()};
        pd.triggers.push_back(std::move(nb));
        continue;
      }
      NodeId owner = 0;
      for (const auto& [cid, c] : pd.characters)
        if (nb.id == cid || sc->is_ancestor(cid, nb.id)) owner = cid;
      if (owner) {  // 캐릭터의 몸은 캐릭터가 옮긴다
        nb.kind = BodyKind::Static;
        nb.body.dynamic = nb.body.kinematic = false;
      }
      if (!pd.puppets.empty() && nb.body.dynamic)
        for (NodeId i = nb.id; i; i = sc->get(i)->parent)
          if (pd.puppets.count(i)) {
            nb.kind = BodyKind::Kinematic;
            nb.body.dynamic = false;
            nb.body.kinematic = true;
            break;
          }
      pd.body_of[nb.id] = {false, pd.world_nodes.size()};
      pd.body_owner.push_back(owner);
      if (auto it = old.find(nb.id); it != old.end() && it->second.dynamic == nb.body.dynamic) {
        nb.body.vel = it->second.vel;
        nb.body.ang = it->second.ang;
        nb.body.sleeping = it->second.sleeping;
        nb.body.still = it->second.still;
      }
      w.bodies.push_back(nb.body);
      pd.world_nodes.push_back(std::move(nb));
    }
    for (const city::BuildingBox& bb : pd.buildings) {
      NodeBody nb;
      nb.kind = BodyKind::Static;
      phys::Body& b = nb.body;
      b.dynamic = false;
      b.pos = {bb.cx, (bb.y0 + bb.y1) * 0.5, bb.cz};
      b.rot = xf::rot_y(bb.rot_deg * xf::kDeg);
      b.col.shape = phys::Shape::Box;
      b.col.half = {std::max(0.01, bb.hw), std::max(0.01, (bb.y1 - bb.y0) * 0.5), std::max(0.01, bb.hd)};
      w.bodies.push_back(b);
      pd.world_nodes.push_back(std::move(nb));
    }
    if (ground_height) {
      w.ground = [this](double x, double z) { return ground_height(x, z, 1e9); };
    } else {
      w.ground = nullptr;  // y = 0 평면
    }
    w.has_ground = true;
    w.masks = layer_masks(*sc);
    pd.body_owner.resize(w.bodies.size(), 0);
    play_join();
    play_vehicles_bind();
    play_ragdolls_bind();
    play_softs_bind();
    w.prepare();
    pd.world_built = true;
    pd.nav_dirty = true;
    pd.sounds_rev = ~0ull;  // 소리 재질도 다시
    pd.world_buildings_rev = pd.buildings_rev;
    pd.world_rev = sc->revision();
  }
  return true;
}

// 씬의 joint 컴포넌트를 월드의 관절로
void Editor::play_join() {
  PlayData& pd = *play_data_;
  const Scene& sc = *scene(play_info_.scene);
  phys::World& w = pd.world;
  for (auto it = pd.joints.begin(); it != pd.joints.end();) it = sc.has(it->first) && sc.get(it->first)->components["joint"].is_obj() ? std::next(it) : pd.joints.erase(it);
  const auto body = [&](NodeId id) {
    const auto it = pd.body_of.find(id);
    return it == pd.body_of.end() || it->second.first ? -1 : int(it->second.second);
  };
  for (const NodeId id : sc.with("joint")) {
    const Node& n = *sc.get(id);
    const Json& c = n.components["joint"];
    if (!c.is_obj() || !c.flag("enabled", true)) continue;
    const JointEnds e = joint_ends(sc, id);
    const int a = e.a ? body(e.a) : -1, b = e.b ? body(e.b) : -1;
    auto [it, fresh] = pd.joints.try_emplace(id);
    PlayData::Joined& k = it->second;
    if (a < 0 || e.missing || (e.b && b < 0) || (!w.bodies[size_t(a)].dynamic && (b < 0 || !w.bodies[size_t(b)].dynamic))) {
      if (fresh) notify("warn", "관절이 이을 몸체가 없음: " + n.name + (e.missing ? " (잇는 노드 이름 '" + c.str("to") + "'을 못 찾음)" : " (움직이는 몸체에 붙인다)"), "play", id);
      k.index = -1;
      k.a = k.b = 0;
      continue;
    }
    if (k.a != e.a || k.b != e.b) {
      k.joint = make_joint(sc, id, e, &w.bodies[size_t(a)], b < 0 ? nullptr : &w.bodies[size_t(b)]);
      k.a = e.a;
      k.b = e.b;
    } else if (!(k.comp == c)) {
      joint_values(c, &k.joint);  // 값만 고쳤다: 처음 잡은 자리는 그대로
    }
    k.comp = c;
    k.joint.a = a;
    k.joint.b = b;
    k.index = int(w.joints.size());
    w.joints.push_back(k.joint);
  }
}

void Editor::play_bodies(double dt) {
  if (!play_sync_world()) return;
  PlayData& pd = *play_data_;
  Scene* sc = scene(play_info_.scene);
  phys::World& w = pd.world;
  size_t moving = 0;
  for (const NodeBody& nb : pd.world_nodes)
    if (nb.kind == BodyKind::Dynamic || nb.kind == BodyKind::Kinematic) ++moving;
  play_info_.bodies = moving;
  if (!pd.cars.empty()) play_vehicles(dt);
  if (!pd.dolls.empty()) play_ragdolls_settle();
  w.step(dt);
  play_contact_sounds();
  for (size_t i = 0; i < pd.world_nodes.size(); ++i) {
    const NodeBody& nb = pd.world_nodes[i];
    if (!nb.id || (nb.kind != BodyKind::Dynamic && nb.kind != BodyKind::Kinematic)) continue;
    const phys::Body& b = w.bodies[i];
    if (b.off) continue;
    if (b.sleeping && pd.sim_nodes.count(nb.id)) continue;  // 쉬는 중: 씬을 건드리지 않는다
    const Node* n = sc->get(nb.id);
    if (!n) continue;
    const xf::Trs now = node_trs(*n);
    const xf::Trs next = body_trs(*sc, nb, b);
    const DVec3 dp = next.position - now.position;
    if (xf::length(dp) < 1e-7 && xf::length(next.rotation - now.rotation) < 1e-6) continue;
    sc->set_pose(nb.id, {next.position.x, next.position.y, next.position.z, next.rotation.x, next.rotation.y, next.rotation.z, next.scale.x, next.scale.y, next.scale.z});
    pd.sim_nodes.insert(nb.id);
  }
  pd.world_rev = sc->revision();
  play_softs(dt);
  play_softs_pose();
  play_vehicles_pose();
  // 시뮬레이션이 옮긴 것은 다시 만들 일이 아니다 (dynamic은 장애물이 아님)
  pd.obstacles_rev = sc->revision();
  pd.world_rev = sc->revision();
}

void Editor::play_step_once(const PlayInput* input) {
  play_refresh_obstacles();
  if (play_info_.mode != "none" && play_info_.mode != "game") play_walk(input, kPlayStep);
  if (play_info_.mode == "game" && play_sync_world()) {
    play_agents(kPlayStep);
    play_characters(kPlayStep);
  }
  play_bodies(kPlayStep);
  if (play_info_.mode == "game") play_contacts();
  play_info_.time += kPlayStep;
  ++play_info_.frames;
}

void Editor::play_tick(double dt, const PlayInput* input) {
  if (!play_info_.active || !play_data_) return;
  if (!scene(play_info_.scene)) return;
  if (play_info_.paused) return;
  if (play_data_->restart) {  // 스크립트의 game.restart
    const std::string next = play_data_->restart_scene;
    std::string error;
    run("play.stop", Json::object(), "script", &error);
    if (error.empty() && !next.empty()) {
      Json a = Json::object();
      a.set("name", next);
      run("scene.open", a, "script", &error);
    }
    if (error.empty()) {
      Json a = Json::object();
      a.set("mode", "game");
      run("play.start", a, "script", &error);
    }
    if (!error.empty()) {
      notify("error", "게임을 다시 시작하지 못함: " + error, "play");
      return;
    }
  }
  PlayData& pd = *play_data_;
  pd.acc += std::clamp(dt, 0.0, 0.25);
  if (play_info_.mode == "game") {
    const int n = int(pd.acc / kPlayStep + 1e-9);
    pd.acc = std::max(0.0, pd.acc - n * kPlayStep);
    play_game_frame(n, std::clamp(dt, 0.0, 0.25));
    return;
  }
  while (pd.acc >= kPlayStep) {
    pd.acc -= kPlayStep;
    play_step_once(input);
  }
}

std::vector<PlayChange> Editor::play_changes() const {
  std::vector<PlayChange> out;
  if (!play_info_.active || !play_data_) return out;
  const PlayData& pd = *play_data_;
  auto it = scenes_.find(play_info_.scene);
  if (it == scenes_.end()) return out;
  const Scene& sc = *it->second;
  std::set<NodeId> edited;
  for (const HistoryEntry& e : history_) {
    if (e.seq <= pd.start_seq) continue;
    for (const SceneDelta& d : e.scenes) {
      if (d.scene != play_info_.scene) continue;
      for (const auto& [id, j] : d.before) edited.insert(id);
      for (const auto& [id, j] : d.after) edited.insert(id);
    }
  }
  std::set<NodeId> ids;
  for (const auto& [id, n] : pd.snapshot.nodes()) ids.insert(id);
  for (const auto& [id, n] : sc.nodes()) ids.insert(id);
  for (NodeId id : ids) {
    const Node* s = pd.snapshot.get(id);
    const Node* c = sc.get(id);
    PlayChange ch;
    ch.id = id;
    ch.name = c ? c->name : s->name;
    if (s && c) {
      if (s->name != c->name) ch.fields.push_back("name");
      if (s->parent != c->parent) ch.fields.push_back("parent");
      std::set<std::string> keys;
      for (const auto& [k, v] : s->components.obj()) keys.insert(k);
      for (const auto& [k, v] : c->components.obj()) keys.insert(k);
      for (const std::string& k : keys)
        if (k == "transform" ? !(s->components[k] == node_transform(*c)) : !(s->components[k] == c->components[k])) ch.fields.push_back(k);
      if (ch.fields.empty()) continue;
      ch.kind = "changed";
    } else {
      ch.kind = c ? "added" : "removed";
    }
    ch.by_play = pd.sim_nodes.count(id) > 0;
    ch.by_edit = edited.count(id) > 0;
    out.push_back(std::move(ch));
  }
  return out;
}

Json Editor::play_stop(const std::string& keep, const std::vector<NodeId>& ids) {
  PlayData& pd = *play_data_;
  if (pd.runner) pd.runner->stop(pd.runner->user);
  pd.runner = nullptr;
  game_input_.reset();
  audio_->stop_all();
  play_anim_clear();
  if (Scene* s = scene(play_info_.scene))
    for (NodeId id : pd.off) s->set_off(id, false);
  const std::vector<PlayChange> changes = play_changes();
  Json result = Json::object();
  Json list = Json::array();
  for (const PlayChange& c : changes) list.push(change_json(c));
  result.set("changes", std::move(list));
  Scene* sc = scene(play_info_.scene);
  // 지금(플레이 끝) 상태를 떠 둔다
  Scene now_state = sc ? Scene::from_json(sc->to_json()) : Scene("");
  // 1) 플레이 중 고친 기록을 모두 되돌리고 그 기록을 지운다 (다른 씬 것도)
  pd.stopping = true;
  while (group_depth_ > 0) group_end();
  while (pos_ > 0 && history_[pos_ - 1].seq > pd.start_seq) undo();
  while (pos_ < pd.start_pos && pos_ < history_.size() && history_[pos_].seq <= pd.start_seq) redo();
  history_.erase(std::remove_if(history_.begin(), history_.end(), [&](const HistoryEntry& e) { return e.seq > pd.start_seq; }),
                 history_.end());
  pos_ = std::min(pos_, history_.size());
  // 2) 플레이 씬을 스냅샷으로 (시뮬레이션이 옮긴 것과 남은 차이). changes만으로는 모자란다:
  //    스크립트가 노드를 복사하거나 지우면 부모는 자식 목록만 바뀌고, 위의 되돌리기가 지운 노드를 되살리기도 한다
  sc = scene(play_info_.scene);
  int kept = 0, skipped = 0;
  if (sc) {
    std::vector<NodeId> extra;
    for (const auto& [id, n] : sc->nodes())
      if (!pd.snapshot.has(id)) extra.push_back(id);
    for (NodeId id : extra) sc->raw_erase(id);
    for (const auto& [id, was] : pd.snapshot.nodes()) {
      const Node* n = sc->get(id);
      if (!n || n->posed || n->name != was.name || n->parent != was.parent || n->children != was.children || !(n->components == was.components))
        sc->raw_put(pd.snapshot.node_json(id));
    }
    if (sc->roots() != pd.snapshot.roots()) sc->raw_set_roots(pd.snapshot.roots());
    if (!(sc->layers() == pd.snapshot.layers())) sc->raw_set_layers(pd.snapshot.layers());
    if (!(sc->render() == pd.snapshot.render())) sc->raw_set_render(pd.snapshot.render());
    if (!(sc->city() == pd.snapshot.city())) sc->raw_set_city(pd.snapshot.city());
    // 3) 남길 값을 기록 하나로 다시 넣는다
    HistoryEntry e;
    e.label = "플레이에서 남긴 값";
    e.command = "play.stop";
    e.origin = "editor";
    e.time = now();
    SceneDelta d;
    d.scene = play_info_.scene;
    const std::set<NodeId> chosen(ids.begin(), ids.end());
    for (const PlayChange& c : changes) {
      if (keep == "none") break;
      if (keep == "ids" && !chosen.count(c.id)) continue;
      Json before = pd.snapshot.node_json(c.id);
      Json after = now_state.node_json(c.id);
      if (keep == "ids") {
        if (c.kind != "changed") {  // 고른 것만 남길 때는 값(이름·컴포넌트)만: 새로 생기거나 지운 노드는 버린다
          ++skipped;
          continue;
        }
        Json v = before;
        v.set("name", after["name"]);
        v.set("components", after["components"]);
        after = std::move(v);
      }
      d.before[c.id] = std::move(before);
      d.after[c.id] = std::move(after);
      e.nodes.push_back(c.id);
      ++kept;
    }
    if (keep == "all")  // 자식 목록만 달라진 부모도 같이 남긴다
      for (const auto& [id, was] : pd.snapshot.nodes())
        if (const Node* n = now_state.get(id); n && n->children != was.children && !d.before.count(id)) {
          d.before[id] = pd.snapshot.node_json(id);
          d.after[id] = now_state.node_json(id);
        }
    if (keep == "all" && now_state.roots() != pd.snapshot.roots()) {
      d.roots = true;
      d.roots_before = pd.snapshot.roots();
      d.roots_after = now_state.roots();
    }
    if (!d.before.empty() || d.roots) {
      e.scenes.push_back(std::move(d));
      apply(e, true);
      e.seq = ++seq_;
      history_.resize(pos_);
      history_.push_back(std::move(e));
      pos_ = history_.size();
    }
  }
  set_selection(pd.selection);
  prune_selection();
  result.set("kept", double(kept));
  result.set("discarded", double(int(changes.size()) - kept));
  if (skipped) result.set("skipped", double(skipped));
  result.set("time", std::round(play_info_.time * 1000.0) / 1000.0);
  result.set("frames", double(play_info_.frames));
  play_info_ = PlayInfo{};
  play_data_.reset();
  soft_poses_.clear();
  return result;
}

void Editor::Impl::register_play_commands() {
  Editor& E = ed;
  auto state = [&E] {
    const PlayInfo& p = E.play();
    Json r = Json::object();
    r.set("active", p.active);
    r.set("paused", p.paused);
    if (!p.active) return r;
    r.set("scene", p.scene);
    r.set("mode", p.mode);
    r.set("time", std::round(p.time * 1000.0) / 1000.0);
    r.set("frames", double(p.frames));
    r.set("bodies", double(p.bodies));
    if (p.mode != "none" && p.mode != "game") {
      Json pl = Json::object();
      pl.set("feet", vec_json(p.player.feet));
      pl.set("eye", vec_json(p.player.eye()));
      pl.set("velocity", vec_json(p.player.velocity));
      pl.set("on_ground", p.player.on_ground);
      r.set("player", std::move(pl));
    }
    r.set("changes", double(E.play_changes().size()));
    return r;
  };

  def("play.start",
      "지금 자리에서 플레이를 시작한다 (410): from camera는 3D 뷰 카메라 아래 땅(걷기) 또는 카메라 자리(날기), point는 준 발 자리. "
      "mode walk(WASD·스페이스 점프), fly(날기), none(플레이어 없이 몸체만), game(게임: 노드의 script 컴포넌트가 움직인다. 스크립트는 에디터나 내보낸 앱이 돌린다). paused면 멈춘 채 시작해 play.step으로 넘긴다. "
      "플레이 중 고친 것과 시뮬레이션이 옮긴 것은 play.stop에서 남길지 고른다",
      R"J({"type":"object","title":"플레이","x-history":false,"x-group":"play","additionalProperties":false,
          "properties":{"from":{"type":"string","enum":["camera","point"],"default":"camera","title":"시작 자리"},
                        "point":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"발 자리 (m)"},
                        "mode":{"type":"string","enum":["walk","fly","none","game"],"default":"walk","title":"방식"},
                        "paused":{"type":"boolean","default":false,"title":"멈춘 채 시작"}}})J",
      [&E, state](const Json& a) -> Out {
        if (E.play_info_.active) return err("이미 플레이 중 (play.stop으로 끝냄)");
        const std::string from = a.str("from", "camera");
        if (from == "point" && !a["point"].is_arr()) return err("from point에는 point [x,y,z]가 필요함");
        E.play_data_ = std::make_unique<PlayData>();
        PlayData& pd = *E.play_data_;
        Scene& sc = E.scene();
        pd.snapshot = Scene::from_json(sc.to_json());
        pd.start_seq = E.seq_;
        pd.start_pos = E.pos_;
        pd.selection = E.selection();
        PlayInfo& p = E.play_info_;
        p = PlayInfo{};
        p.active = true;
        p.paused = a.flag("paused", false);
        p.scene = sc.name();
        p.mode = a.str("mode", "walk");
        E.play_refresh_obstacles();
        if (p.mode == "game") {
          for (const auto& [id, n] : sc.nodes())
            if (n.components["camera"].is_obj() && !effective_flags(sc, id).hidden) {
              pd.camera_node = id;
              break;
            }
          E.play_default_camera();
        }
        // 저절로 재생하는 소리
        for (const auto& [id, n] : sc.nodes())
          if (n.components["sound"].is_obj()) {
            const audio::Spec sp = audio::spec_of(n.components["sound"]);
            std::string why;
            if (sp.enabled && sp.autoplay && !E.audio().play(id, sp, &why)) E.notify("warn", why, "audio", id);
          }
        DVec3 feet;
        if (from == "point") {
          const Json& q = a["point"];
          feet = {q[0].as_num(), q[1].as_num(), q[2].as_num()};
        } else if (p.mode == "walk") {
          const DVec3 eye = E.view_eye;
          const double g = E.play_support(eye, kPlayRadius * 0.5, eye.y, 0);
          feet = {eye.x, g == kNone ? eye.y - kPlayEye : g, eye.z};
        } else {
          feet = E.view_eye - DVec3{0, kPlayEye, 0};
        }
        p.player.feet = feet;
        p.start = feet;
        for (const auto& [id, n] : sc.nodes())
          if (dynamic_body(n)) ++p.bodies;
        const char* how = p.mode == "walk" ? "걷기" : p.mode == "fly" ? "날기" : p.mode == "game" ? "게임" : "몸체만";
        E.notify("info", std::string("플레이 시작 (") + how + "). Esc나 멈춤 단추로 끝내고 바뀐 값을 남길지 고른다", "play");
        return ok(state());
      });

  def("play.pause", "플레이를 멈추거나 다시 돌린다 (412). on이 없으면 바꾼다",
      R"J({"type":"object","title":"플레이 멈춤","x-history":false,"x-group":"play","additionalProperties":false,
          "properties":{"on":{"type":"boolean","title":"멈춤"}}})J",
      [&E, state](const Json& a) -> Out {
        if (!E.play_info_.active) return err("플레이 중이 아님");
        E.play_info_.paused = a["on"].is_bool() ? a["on"].as_bool() : !E.play_info_.paused;
        if (!E.play_info_.paused) E.play_data_->acc = 0;
        return ok(state());
      });

  def("play.step",
      "멈춘 플레이를 고정 단계(1/60초)로 frames만큼 넘긴다 (412). 돌던 중이면 먼저 멈춘다. "
      "input을 주면 그동안 플레이어를 움직인다(사람의 W·A·S·D·Space·Shift·E·Q와 같다): move는 월드 방향 [x, z] 또는 [x, y, z](길이 1까지), "
      "up은 날기에서 위(+1)·아래(-1), jump는 첫 프레임에만 뛴다, run은 달리기. input이 없으면 플레이어는 서 있다",
      R"J({"type":"object","title":"한 프레임 넘기기","x-history":false,"x-group":"play","additionalProperties":false,
          "properties":{"frames":{"type":"integer","minimum":1,"maximum":600,"default":1,"title":"프레임 수"},
                        "input":{"type":"object","title":"플레이어 입력","additionalProperties":false,"properties":{
                          "move":{"type":"array","items":{"type":"number"},"minItems":2,"maxItems":3,"title":"이동 방향 (월드 [x, z] 또는 [x, y, z])"},
                          "up":{"type":"number","minimum":-1,"maximum":1,"default":0,"title":"날기 위·아래"},
                          "jump":{"type":"boolean","default":false,"title":"뛰기 (첫 프레임)"},
                          "run":{"type":"boolean","default":false,"title":"달리기"}}}}})J",
      [&E, state](const Json& a) -> Out {
        if (!E.play_info_.active) return err("플레이 중이 아님");
        if (!E.scene(E.play_info_.scene)) return err("플레이하던 씬이 없음");
        E.play_info_.paused = true;
        const int n = int(a.num("frames", 1));
        if (E.play_info_.mode == "game") {
          for (int i = 0; i < n && E.play_info_.active; ++i) E.play_game_frame(1, kPlayStep);
          return ok(state());
        }
        const Json& ij = a["input"];
        if (!ij.is_obj()) {
          for (int i = 0; i < n; ++i) E.play_step_once(nullptr);
          return ok(state());
        }
        PlayInput in;
        if (const Json& m = ij["move"]; m.is_arr()) {
          const auto& v = m.arr();
          in.move = v.size() == 2 ? DVec3{v[0].as_num(), 0, v[1].as_num()} : DVec3{v[0].as_num(), v[1].as_num(), v[2].as_num()};
          if (const double len = xf::length(in.move); len > 1.0) in.move = in.move * (1.0 / len);
        }
        in.up = std::clamp(ij.num("up", 0), -1.0, 1.0);
        in.run = ij.flag("run", false);
        for (int i = 0; i < n; ++i) {
          in.jump = i == 0 && ij.flag("jump", false);
          E.play_step_once(&in);
        }
        return ok(state());
      });

  def("play.state", "플레이 상태: 돌고 있는지, 멈췄는지, 시뮬레이션 시간·프레임, 플레이어 자리, 몸체 수, 바뀐 노드 수",
      R"J({"type":"object","title":"플레이 상태","x-readonly":true,"x-group":"play","additionalProperties":false,"properties":{}})J",
      [state](const Json&) -> Out { return ok(state()); });

  def("play.changes",
      "플레이를 시작한 뒤 바뀐 노드 (411): kind changed·added·removed, 바뀐 것(name, parent, 컴포넌트 이름), "
      "시뮬레이션이 옮겼는지(by_play), 플레이 중 고쳤는지(by_edit)",
      R"J({"type":"object","title":"플레이에서 바뀐 것","x-readonly":true,"x-group":"play","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) -> Out {
        if (!E.play_info_.active) return err("플레이 중이 아님");
        Json list = Json::array();
        for (const PlayChange& c : E.play_changes()) list.push(change_json(c));
        Json r = Json::object();
        r.set("count", double(list.size()));
        r.set("changes", std::move(list));
        return ok(r);
      });

  def("play.stop",
      "플레이를 끝내고 편집 상태로 돌아간다 (411). keep none은 바뀐 것을 모두 버리고, all은 플레이 씬의 마지막 상태를 남기고, "
      "ids는 고른 노드의 값(이름·컴포넌트)만 남긴다. 남긴 것은 되돌리기 한 번으로 풀리는 기록 하나가 된다. "
      "플레이 중 다른 씬에서 고친 것은 버린다",
      R"J({"type":"object","title":"플레이 끝","x-history":false,"x-group":"play","additionalProperties":false,
          "properties":{"keep":{"type":"string","enum":["none","all","ids"],"default":"none","title":"남길 것"},
                        "ids":{"type":"array","items":{"type":"integer","minimum":1},"maxItems":100000,"title":"남길 노드"}}})J",
      [&E](const Json& a) -> Out {
        if (!E.play_info_.active) return err("플레이 중이 아님");
        const std::string keep = a.str("keep", "none");
        std::vector<NodeId> ids;
        if (const Json& l = a["ids"]; l.is_arr())
          for (const Json& v : l.arr()) ids.push_back(NodeId(v.as_num()));
        if (keep == "ids" && ids.empty()) return err("keep ids에는 ids가 필요함");
        Json r = E.play_stop(keep, ids);
        char b[160];
        std::snprintf(b, sizeof b, "플레이 끝 (%.1f초): 바뀐 노드 %d개 가운데 %d개 남김", r.num("time", 0), int(r["changes"].size()),
                      int(r.num("kept", 0)));
        E.notify("info", b, "play");
        return ok(std::move(r));
      });

  ed.add_component_type({"body", "물리 몸체",
                         "플레이에서 움직이는 몸체 (C5-1 319): dynamic은 중력으로 떨어지고 부딪혀 돌고 튀고 미끄러진다, "
                         "kinematic은 처음 속도로 스스로 움직이며 밀리지 않는다, static은 움직이지 않는 바닥·벽. "
                         "모양은 collider 컴포넌트 (없으면 메시를 감싸는 상자)",
                         Json::parse(body_schema()), "prism.editor"});
  ed.add_component_type({"vehicle", "탈것",
                         "움직이는 물리 몸체를 차로 만든다. 앞은 -Z. 아래의 wheel 노드가 바퀴가 되고, 스크립트가 node.vehicle.drive로 몬다. "
                         "바퀴 노드는 짐을 싣고 서 있을 때의 자리에 둔다",
                         Json::parse(vehicle_schema()), "prism.editor"});
  ed.add_component_type({"ragdoll", "래그돌",
                         "애니메이터 노드에 붙이는 래그돌 설정 (없어도 기본값으로 된다). 스크립트의 node.ragdoll()이 뼈마다 몸체를 만들고 관절로 이어 쓰러뜨린다",
                         Json::parse(ragdoll_schema()), "prism.editor"});
  ed.add_component_type({"wheel", "바퀴", "탈것(vehicle) 아래 노드에 붙이는 바퀴. 땅에 닿는 자리와 서스펜션은 저절로 계산하고 노드는 구르고 꺾인다. 충돌체는 만들지 않는다",
                         Json::parse(wheel_schema()), "prism.editor"});
  ed.add_component_type({"cloth", "천",
                         "격자 천. 노드 자리가 위쪽 가운데이고 아래(-Y)로 늘어진다. 플레이하면 바람에 날리고 몸체·캐릭터·땅에 걸린다 (몸체를 밀지는 않는다). 색과 재질은 mesh 컴포넌트",
                         Json::parse(cloth_schema()), "prism.editor"});
  ed.add_component_type({"rope", "밧줄",
                         "노드 자리에서 시작하는 밧줄. to에 노드 이름을 적으면 다른 끝을 거기에 맨다. 몸체·캐릭터·땅에 걸리지만 몸체를 당기지는 않는다 (당기려면 joint). 색과 재질은 mesh 컴포넌트",
                         Json::parse(rope_schema()), "prism.editor"});
  ed.add_component_type({"joint", "관절",
                         "두 몸체를 잇는다: 경첩·공·고정·미끄럼·스프링. 이 노드의 자리가 관절 자리다. 매이는 쪽은 이 노드이거나 가장 가까운 위쪽 몸체라, "
                         "몸체 아래에 빈 노드를 두고 붙이면 한 몸체에 관절을 여럿 달 수 있다. 플레이를 시작할 때의 모습이 0이다. physics.joint.connect가 고른 둘 사이에 만들어 준다",
                         Json::parse(joint_schema()), "prism.editor"});
  ed.set_default_keys("play.start", {"Alt+P"});
  ed.set_default_keys("play.pause", {"Alt+Shift+P"});
}

}  // namespace prism::editor
