// 게임 방식 플레이의 애니메이션: 애니메이터 노드마다 GameAnimator를 두고, 고정 단계마다 앞으로 돌리고,
// 프레임마다 한 번 포즈를 씬에 얹는다(Scene::set_pose, JSON을 거치지 않는다).
#include <algorithm>

#include "editor_impl.hpp"
#include "prism/editor/anim_graph.hpp"
#include "prism/editor/state.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/mesh.hpp"

namespace prism::editor {

GameAnim* Editor::play_animator(NodeId id) {
  PlayData& pd = *play_data_;
  Scene* sc = scene(play_info_.scene);
  if (auto it = pd.anims.find(id); it != pd.anims.end()) return it->second.get();
  const Node* n = sc->get(id);
  if (!n) return nullptr;
  if (!n->components["animator"].is_obj()) {  // 모델을 품은 노드(캐릭터)에서 부르면 아래의 첫 애니메이터
    for (NodeId c : n->children)
      if (GameAnim* a = play_animator(c)) return a;
    return nullptr;
  }
  const Json& src = n->components["animator"];
  std::shared_ptr<const AnimSet> set;
  for (const auto& [json, s] : pd.anim_sets)
    if (json == src) set = s;
  if (!set) {
    set = compile_anim(anim::parse(src));
    pd.anim_sets.push_back({src, set});
  }
  auto g = std::make_unique<GameAnim>(id, set);
  for (size_t j = 0; j < set->paths.size(); ++j) {
    const std::string& p = set->paths[j];
    const size_t cut = p.find('\x01');
    g->nodes.push_back(cut == std::string::npos ? anim::resolve(*sc, id, p).value_or(0) : 0);
    if (cut == std::string::npos) continue;
    const NodeId face = anim::resolve(*sc, id, p.substr(0, cut)).value_or(0);
    const MeshAsset* mesh = face ? mesh_store().resolve(sc->get(face)->components["mesh"].str("asset")) : nullptr;
    const int m = mesh ? mesh->data.morph(p.substr(cut + 1)) : -1;
    if (m >= 0) g->faces.push_back({face, int(j), m});
  }
  std::stable_sort(g->faces.begin(), g->faces.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
  g->was.assign(g->nodes.size(), 0);
  if (const Json& graph = n->components["animgraph"]; graph.is_obj()) {
    std::string why;
    if (auto made = compile_graph(graph, g->player, &why)) g->graph = std::make_unique<GraphRun>(std::move(made));
    else notify("warn", "상태 기계를 쓸 수 없음: " + why, "play", id);
  }
  play_ik_setup(*g, n->components["animik"]);
  return (pd.anims[id] = std::move(g)).get();
}

void Editor::play_autoplay(NodeId under) {
  Scene* sc = scene(play_info_.scene);
  std::vector<std::pair<NodeId, std::string>> list;
  auto look = [&](const Node& n) {
    if (!n.components["animator"].is_obj()) return;
    if (const std::string clip = n.components["animator"].str("autoplay"); !clip.empty() || n.components["animgraph"].is_obj() || n.components["animik"].is_obj()) list.push_back({n.id, clip});
  };
  if (under) {
    for (NodeId id : sc->subtree(under)) look(*sc->get(id));
  } else {
    for (const auto& [id, n] : sc->nodes()) look(n);
  }
  for (const auto& [id, clip] : list) {
    GameAnim* g = play_animator(id);
    if (g->graph) continue;  // 상태 기계가 시작 상태부터 돈다
    if (clip.empty()) continue;
    GameAnimator::Play p;
    p.clips[0] = g->player.set().find(clip);
    if (p.clips[0] < 0) notify("warn", "처음 재생할 클립이 없음: " + clip, "play", id);
    else g->player.play(p);
  }
}

void Editor::play_anim_step(double dt) {
  PlayData& pd = *play_data_;
  const Scene& sc = *scene(play_info_.scene);
  for (auto it = pd.anims.begin(); it != pd.anims.end();) {
    if (!sc.has(it->first)) {
      it = pd.anims.erase(it);
      continue;
    }
    GameAnim& g = *it->second;
    if ((g.graph || !g.player.idle()) && !(!pd.off.empty() && effective_flags(sc, it->first).off)) {
      if (g.graph && !pd.limp(it->first)) g.graph->step(g.player, dt);
      pd.anim_step.clear();
      g.player.advance(dt, &pd.anim_step);
      if (const DVec3 went = g.player.take_root(); g.player.set().root_joint >= 0 && !pd.limp(it->first) && xf::length(went) > 0) play_root_motion(g, went);
      for (AnimEvent& e : pd.anim_step) pd.anim_events.push_back({it->first, std::move(e)});
    }
    ++it;
  }
}

// 클립이 옮긴 만큼 옮긴다: 캐릭터가 품고 있으면 캐릭터를 걷게 하고(벽에 막힌다), 아니면 노드를 옮긴다
void Editor::play_root_motion(GameAnim& g, DVec3 went) {
  PlayData& pd = *play_data_;
  Scene* sc = scene(play_info_.scene);
  const bool self = g.player.set().paths[size_t(g.player.set().root_joint)].empty();
  for (NodeId at = g.root; at; at = sc->get(at)->parent)
    if (auto c = pd.characters.find(at); c != pd.characters.end()) {
      if (pd.nav && pd.nav->agents.count(at)) return;  // 길을 걷는 캐릭터의 빠르기는 길 찾기가 정한다
      const NodeId from = self ? sc->get(g.root)->parent : g.root;
      const DVec3 d = from ? node_world(*sc, from).l * went : went;
      c->second.root = c->second.root + DVec3{d.x, 0, d.z};
      return;
    }
  if (pd.body_of.count(g.root) && body_kind(*sc->get(g.root)) == BodyKind::Dynamic) return;
  if (self) {
    g.travel = g.travel + went;
    return;
  }
  const NodeId parent = sc->get(g.root)->parent;
  const DVec3 d = node_world(*sc, g.root).l * went;
  play_move_node(g.root, parent ? xf::inverse(node_world(*sc, parent)).l * d : d);
}

void Editor::play_anim_pose(double dt) {
  PlayData& pd = *play_data_;
  Scene* sc = scene(play_info_.scene);
  if (pd.anims.empty()) return;
  play_flush_nodes();
  const bool synced = pd.world_built && pd.world_rev == sc->revision(), same_live = pd.live_rev == sc->revision();
  for (auto& [root, g] : pd.anims) {
    const bool ik = !g->ik.empty() || !g->ik_base.empty();
    if ((g->player.idle() && !ik) || !sc->has(root) || pd.limp(root)) continue;
    g->player.evaluate(&g->pose, &g->touched);
    const bool own = pd.characters.count(root) || (pd.body_of.count(root) && body_kind(*sc->get(root)) == BodyKind::Dynamic);
    bool any = false;
    for (size_t j = 0; j < g->nodes.size(); ++j) {
      const NodeId id = g->nodes[j];
      if (!id || (!g->touched[j] && !g->was[j]) || (id == root && own)) continue;  // 물리가 옮기는 뿌리는 두고 관절만
      xf::Trs t = anim::trs_of(g->pose[j]);
      if (id == root) t.position = g->player.set().root_joint >= 0 && g->player.set().root_joint != int(j) ? node_trs(*sc->get(id)).position : t.position + g->travel;
      any |= sc->set_pose(id, {t.position.x, t.position.y, t.position.z, t.rotation.x, t.rotation.y, t.rotation.z, t.scale.x, t.scale.y, t.scale.z});
      pd.live.erase(id);
    }
    for (size_t i = 0; i < g->faces.size();) {
      const NodeId face = g->faces[i].id;
      const Node* n = sc->get(face);
      std::vector<float>* now = n ? play_face(face) : nullptr;
      for (; i < g->faces.size() && g->faces[i].id == face; ++i) {
        const size_t j = size_t(g->faces[i].joint);
        const size_t m = size_t(g->faces[i].morph);
        if (now && (g->touched[j] || g->was[j])) (*now)[m] = g->touched[j] ? float(g->pose[j].p.x) : pd.faces.at(face).base[m];
      }
      if (now) sc->set_morph(face, *now);
    }
    g->was = g->touched;
    if (ik) any |= play_ik(*g, dt);
    if (any && synced) play_pose_nodes(root);
  }
  play_ragdolls_pose();
  if (synced && pd.world_built) pd.world_rev = pd.obstacles_rev = sc->revision();
  if (same_live) pd.live_rev = sc->revision();
}

// 게임 중 이 노드의 표정 무게를 고칠 자리. 다 고치면 Scene::set_morph로 넣는다. 표정이 없는 메시면 nullptr
std::vector<float>* Editor::play_face(NodeId id) {
  PlayData& pd = *play_data_;
  const Node* n = scene(play_info_.scene)->get(id);
  auto it = pd.faces.find(id);
  if (it == pd.faces.end()) {
    const MeshAsset* a = n ? mesh_store().resolve(n->components["mesh"].str("asset")) : nullptr;
    if (!a || a->data.morphs.empty()) return nullptr;
    it = pd.faces.emplace(id, PlayData::Face{a, {}, {}}).first;
    anim::morph_amounts(*n, a->data, &it->second.amount);
    it->second.amount.resize(a->data.morphs.size(), 0.0f);
    it->second.base = it->second.amount;
  }
  return &it->second.amount;
}

void Editor::play_anim_clear() {
  PlayData& pd = *play_data_;
  if (Scene* sc = scene(play_info_.scene))
    for (const auto& [root, g] : pd.anims)
    {
      for (NodeId id : g->nodes) sc->clear_pose(id);
      for (const GameAnim::IkBase& b : g->ik_base) sc->clear_pose(b.id);
    }
  for (const auto& [root, d] : pd.dolls)
    for (const RagdollPart& p : d.rag.parts) {
      if (Scene* sc = scene(play_info_.scene)) sc->clear_pose(p.body.id);
      pd.sim_nodes.erase(p.body.id);
    }
  if (Scene* sc = scene(play_info_.scene))
    for (const auto& [id, face] : pd.faces) sc->set_morph(id, {});
  pd.faces.clear();
  pd.dolls.clear();
  pd.anims.clear();
}

}  // namespace prism::editor
