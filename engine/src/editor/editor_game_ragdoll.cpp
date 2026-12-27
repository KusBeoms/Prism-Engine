// 게임 방식 플레이의 래그돌: 애니메이터의 뼈를 몸체로 바꿔 쓰러뜨리고, 놓으면 애니메이션으로 스며 돌아간다.
// 월드를 통째로 다시 만들지 않고 몸체를 뒤에 더한다. 놓으면 몸체를 치워 두었다가 다시 쓰러질 때 쓴다.
#include <algorithm>
#include <cmath>
#include <limits>

#include "editor_impl.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/state.hpp"

namespace prism::editor {
namespace {

// 이 뼈대에 든 다른 몸체(캐릭터의 장식·충돌체)를 끄거나 켠다
template <class Pd>
void others(Pd& pd, const Scene& sc, NodeId top, bool off) {
  for (NodeId id : sc.subtree(top)) {
    const auto it = pd.body_of.find(id);
    if (it == pd.body_of.end() || it->second.first) continue;
    phys::Body& b = pd.world.bodies[it->second.second];
    b.off = off || effective_flags(sc, id).off;
    pd.world.touch(it->second.second);
  }
}

// 쓰러져 있는 것의 몸체와 관절을 월드 뒤에 더한다
template <class Pd, class Doll>
void add(Pd& pd, Doll& d) {
  phys::World& w = pd.world;
  d.first = int(w.bodies.size());
  for (const RagdollPart& p : d.rag.parts) {
    pd.body_of[p.body.id] = {false, w.bodies.size()};
    pd.body_owner.push_back(pd.characters.count(d.top) ? d.top : 0);
    w.bodies.push_back(p.body.body);
    pd.world_nodes.push_back(p.body);
  }
  for (size_t i = 0; i < d.rag.parts.size(); ++i) {
    const RagdollPart& p = d.rag.parts[i];
    if (p.parent < 0) continue;
    phys::Joint j = p.joint;
    j.a = d.first + int(i);
    j.b = d.first + p.parent;
    w.joints.push_back(j);
  }
  for (const auto& [a, b] : d.rag.apart) w.apart.push_back({d.first + a, d.first + b});
}

// p 아래로 가장 가까운 바닥 (top에 든 몸체는 빼고). 없으면 NaN
template <class Pd>
double floor_under(const Pd& pd, const Scene& sc, DVec3 p, NodeId top) {
  const phys::World& w = pd.world;
  double max = 50, y = std::numeric_limits<double>::quiet_NaN();
  phys::RayHit h;
  if (phys::raycast_ground(w, p, {0, -1, 0}, max, &h)) y = h.point.y, max = h.t;
  std::vector<uint32_t> near;
  w.tree.query(p, {0, -1, 0}, max, near);
  for (const uint32_t i : near) {
    const NodeId id = pd.world_nodes[i].id;
    if (w.bodies[i].dynamic || (id && sc.is_ancestor(top, id)) || !phys::raycast(w.bodies[i], p, {0, -1, 0}, max, &h)) continue;
    y = h.point.y, max = h.t;
  }
  return y;
}

}  // namespace

// 월드를 다시 만들 때 (prepare는 부르는 쪽에서)
void Editor::play_ragdolls_bind() {
  PlayData& pd = *play_data_;
  const Scene& sc = *scene(play_info_.scene);
  for (auto it = pd.dolls.begin(); it != pd.dolls.end();) {
    PlayData::Doll& d = it->second;
    d.first = -1;
    if (!sc.has(it->first) || std::any_of(d.rag.parts.begin(), d.rag.parts.end(), [&](const RagdollPart& p) { return !sc.has(p.body.id); })) {
      if (const auto c = pd.characters.find(d.top); c != pd.characters.end()) c->second.limp = false;
      it = pd.dolls.erase(it);
      continue;
    }
    ++it;
    if (!d.active) continue;
    others(pd, sc, d.top, true);
    add(pd, d);
  }
}

int Editor::play_ragdoll(NodeId id, std::string* error) {
  PlayData& pd = *play_data_;
  Scene* sc = scene(play_info_.scene);
  const auto fail = [&](const char* why) { return *error = why, -1; };
  GameAnim* g = play_animator(id);
  if (!g) return fail("이 노드와 그 아래에 애니메이터가 없음");
  if (effective_flags(*sc, g->root).off) return fail("치워 둔 노드");
  play_flush_nodes();
  if (!play_sync_world()) return fail("물리 월드가 없음");
  PlayData::Doll& d = pd.dolls[g->root];
  if (d.active) return int(d.rag.parts.size());
  if (d.rag.parts.empty()) {
    d.rag = build_ragdoll(*sc, g->root, g->nodes);
    if (!d.rag.error.empty()) {
      *error = d.rag.error;
      pd.dolls.erase(g->root);
      return -1;
    }
  }
  d.top = g->root;
  for (const Node* n = sc->get(g->root); n; n = n->parent ? sc->get(n->parent) : nullptr)
    if (pd.characters.count(n->id)) d.top = n->id;
  DVec3 vel{0, 0, 0};
  if (const auto c = pd.characters.find(d.top); c != pd.characters.end()) {
    vel = c->second.vel;
    c->second.limp = true;
    c->second.vel = c->second.wish = {0, 0, 0};
  } else if (const auto b = pd.body_of.find(d.top); b != pd.body_of.end() && !b->second.first) {
    vel = pd.world.bodies[b->second.second].vel;
  }
  others(pd, *sc, d.top, true);
  d.active = true;
  d.start = play_info_.time;
  d.from.clear();
  bool same = true;
  for (RagdollPart& p : d.rag.parts) {
    same &= pose_body(*sc, p.body);
    phys::Body& b = p.body.body;
    b.vel = vel;
    b.ang = {0, 0, 0};
    b.sleeping = b.off = false;
    b.still = 0;
    b.settle = 1;
  }
  if (!same) {  // 크기가 바뀌었다: 처음부터 다시
    d.active = false;
    d.rag = {};
    return play_ragdoll(id, error);
  }
  if (d.first >= 0) {
    for (size_t i = 0; i < d.rag.parts.size(); ++i) {
      const size_t at = size_t(d.first) + i;
      pd.body_of[d.rag.parts[i].body.id] = {false, at};
      const double im = pd.world.bodies[at].inv_mass;
      const DVec3 ii = pd.world.bodies[at].inv_inertia_local;
      phys::Body& b = pd.world.bodies[at] = d.rag.parts[i].body.body;
      b.jointed = true;
      b.inv_mass = im;
      b.inv_inertia_local = ii;
      pd.world.touch(at);
    }
    for (phys::Joint& j : pd.world.joints)
      if (j.a >= d.first && j.a < d.first + int(d.rag.parts.size())) j.warm = {};
  } else {
    add(pd, d);
    pd.world.prepare();
    pd.sounds_rev = ~0ull;
  }
  return int(d.rag.parts.size());
}

void Editor::play_ragdoll_stop(NodeId root, double fade) {
  PlayData& pd = *play_data_;
  Scene* sc = scene(play_info_.scene);
  const auto it = pd.dolls.find(root);
  if (it == pd.dolls.end() || !it->second.active || !play_sync_world() || !pd.dolls.count(root)) return;
  PlayData::Doll& d = pd.dolls.at(root);
  d.active = false;
  GameAnim* g = play_animator(root);
  std::vector<NodeId> bones = g->nodes;
  for (const RagdollPart& p : d.rag.parts) bones.push_back(p.body.id);
  std::erase_if(bones, [&](NodeId b) { return !b || b == root || !sc->has(b); });
  std::sort(bones.begin(), bones.end());
  bones.erase(std::unique(bones.begin(), bones.end()), bones.end());
  const NodeId hips = d.rag.parts[0].body.id;
  const xf::Affine was = node_world(*sc, hips);
  const DVec3 lie = d.first >= 0 ? pd.world.bodies[size_t(d.first)].pos : was.t;
  if (d.first >= 0)
    for (size_t i = 0; i < d.rag.parts.size(); ++i) {
      phys::Body& b = pd.world.bodies[size_t(d.first) + i];
      b.off = true;
      pd.world.touch(size_t(d.first) + i);
      pd.body_of.erase(d.rag.parts[i].body.id);
    }
  // 뼈에 달린 메시의 몸체를 되찾는다
  for (size_t i = 0; i < pd.world_nodes.size() && int(i) < d.first; ++i)
    if (pd.world_nodes[i].id && !pd.world.bodies[i].jointed && !pd.body_of.count(pd.world_nodes[i].id) && sc->is_ancestor(d.top, pd.world_nodes[i].id))
      pd.body_of[pd.world_nodes[i].id] = {false, i};
  others(pd, *sc, d.top, false);
  const bool synced = pd.world_rev == sc->revision(), same_live = pd.live_rev == sc->revision();
  if (const auto c = pd.characters.find(d.top); c != pd.characters.end()) {  // 캐릭터를 쓰러진 자리로
    PlayData::Character& k = c->second;
    k.limp = false;
    k.vel = k.wish = {0, 0, 0};
    k.jump = 0;
    const double floor = floor_under(pd, *sc, lie + DVec3{0, 0.1, 0}, d.top);
    k.feet = {lie.x, std::isfinite(floor) ? floor : lie.y, lie.z};
    k.ground = std::isfinite(floor);
    const Node* n = sc->get(d.top);
    xf::Trs t = node_trs(*n);
    const DVec3 at = k.feet + DVec3{0, k.origin, 0};
    t.position = n->parent ? xf::inverse(node_world(*sc, n->parent)).point(at) : at;
    sc->set_pose(d.top, {t.position.x, t.position.y, t.position.z, t.rotation.x, t.rotation.y, t.rotation.z, t.scale.x, t.scale.y, t.scale.z});
    pd.sim_nodes.insert(d.top);
    pd.live.erase(d.top);
    // 엉덩이는 월드에서 제자리
    const Node* hn = sc->get(hips);
    const xf::Trs ht = xf::decompose(hn->parent ? xf::inverse(node_world(*sc, hn->parent)) * was : was);
    const DVec3 s = node_trs(*hn).scale;
    sc->set_pose(hips, {ht.position.x, ht.position.y, ht.position.z, ht.rotation.x, ht.rotation.y, ht.rotation.z, s.x, s.y, s.z});
  }
  d.from.clear();
  for (NodeId b : bones) d.from.push_back({b, node_trs(*sc->get(b))});
  d.start = play_info_.time;
  d.fade = fade;
  if (synced && pd.world_built) {
    play_pose_nodes(d.top);
    if (pd.world_built) pd.world_rev = pd.obstacles_rev = sc->revision();
  }
  if (same_live) pd.live_rev = sc->revision();
}

// 오래 누워 있을수록 작은 흔들림을 멈춘 것으로 본다
void Editor::play_ragdolls_settle() {
  PlayData& pd = *play_data_;
  for (auto& [root, d] : pd.dolls) {
    if (!d.active || d.first < 0) continue;
    const double settle = std::clamp(play_info_.time - d.start - 2, 1.0, 6.0);
    for (size_t i = 0; i < d.rag.parts.size(); ++i) pd.world.bodies[size_t(d.first) + i].settle = settle;
  }
}

// 애니메이션이 포즈를 얹은 뒤: 놓은 모습에서 스며든다
void Editor::play_ragdolls_pose() {
  PlayData& pd = *play_data_;
  Scene* sc = scene(play_info_.scene);
  for (auto& [root, d] : pd.dolls) {
    if (d.active || d.from.empty() || !sc->has(root)) continue;
    GameAnim* g = play_animator(root);
    const double x = d.fade > 0 ? std::clamp((play_info_.time - d.start) / d.fade, 0.0, 1.0) : 1, u = x * x * (3 - 2 * x);
    const bool idle = g->player.idle();
    for (const auto& [id, from] : d.from) {
      const Node* n = sc->get(id);
      if (!n) continue;
      const auto j = size_t(std::find(g->nodes.begin(), g->nodes.end(), id) - g->nodes.begin());
      const anim::JointPose a = anim::joint_of(from);
      const anim::JointPose b = !idle && j < g->nodes.size() && g->touched[j] ? g->pose[j] : anim::joint_of(saved_trs(*n));
      const xf::Trs t = anim::trs_of({a.p + (b.p - a.p) * u, anim::slerp(a.r, b.r, u), a.s + (b.s - a.s) * u});
      sc->set_pose(id, {t.position.x, t.position.y, t.position.z, t.rotation.x, t.rotation.y, t.rotation.z, t.scale.x, t.scale.y, t.scale.z});
      pd.live.erase(id);
    }
    if (x >= 1) d.from.clear();
  }
}

}  // namespace prism::editor
