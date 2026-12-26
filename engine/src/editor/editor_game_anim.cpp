// 게임 방식 플레이의 애니메이션: 애니메이터 노드마다 GameAnimator를 두고, 고정 단계마다 앞으로 돌리고,
// 프레임마다 한 번 포즈를 씬에 얹는다(Scene::set_pose, JSON을 거치지 않는다).
#include <algorithm>

#include "editor_impl.hpp"
#include "prism/editor/state.hpp"
#include "prism/editor/geometry.hpp"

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
  auto g = std::make_unique<GameAnim>(GameAnim{id, GameAnimator(set), {}, {}});
  for (const std::string& p : set->paths) g->nodes.push_back(anim::resolve(*sc, id, p).value_or(0));
  g->was.assign(g->nodes.size(), 0);
  return (pd.anims[id] = std::move(g)).get();
}

void Editor::play_autoplay(NodeId under) {
  Scene* sc = scene(play_info_.scene);
  std::vector<std::pair<NodeId, std::string>> list;
  auto look = [&](const Node& n) {
    if (const std::string clip = n.components["animator"].str("autoplay"); !clip.empty()) list.push_back({n.id, clip});
  };
  if (under) {
    for (NodeId id : sc->subtree(under)) look(*sc->get(id));
  } else {
    for (const auto& [id, n] : sc->nodes()) look(n);
  }
  for (const auto& [id, clip] : list) {
    GameAnim* g = play_animator(id);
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
    if (!it->second->player.idle() && !(!pd.off.empty() && effective_flags(sc, it->first).off)) {
      pd.anim_step.clear();
      it->second->player.advance(dt, &pd.anim_step);
      for (AnimEvent& e : pd.anim_step) pd.anim_events.push_back({it->first, std::move(e)});
    }
    ++it;
  }
}

void Editor::play_anim_pose() {
  PlayData& pd = *play_data_;
  Scene* sc = scene(play_info_.scene);
  if (pd.anims.empty()) return;
  play_flush_nodes();
  const bool synced = pd.world_built && pd.world_rev == sc->revision(), same_live = pd.live_rev == sc->revision();
  for (auto& [root, g] : pd.anims) {
    if (g->player.idle() || !sc->has(root) || pd.limp(root)) continue;
    g->player.evaluate(&g->pose, &g->touched);
    const bool own = pd.characters.count(root) || (pd.body_of.count(root) && body_kind(*sc->get(root)) == BodyKind::Dynamic);
    bool any = false;
    for (size_t j = 0; j < g->nodes.size(); ++j) {
      const NodeId id = g->nodes[j];
      if (!id || (!g->touched[j] && !g->was[j]) || (id == root && own)) continue;  // 물리가 옮기는 뿌리는 두고 관절만
      const xf::Trs t = anim::trs_of(g->pose[j]);
      any |= sc->set_pose(id, {t.position.x, t.position.y, t.position.z, t.rotation.x, t.rotation.y, t.rotation.z, t.scale.x, t.scale.y, t.scale.z});
      pd.live.erase(id);
    }
    g->was = g->touched;
    if (any && synced) play_pose_nodes(root);
  }
  play_ragdolls_pose();
  if (synced && pd.world_built) pd.world_rev = pd.obstacles_rev = sc->revision();
  if (same_live) pd.live_rev = sc->revision();
}

void Editor::play_anim_clear() {
  PlayData& pd = *play_data_;
  if (Scene* sc = scene(play_info_.scene))
    for (const auto& [root, g] : pd.anims)
      for (NodeId id : g->nodes) sc->clear_pose(id);
  for (const auto& [root, d] : pd.dolls)
    for (const RagdollPart& p : d.rag.parts) {
      if (Scene* sc = scene(play_info_.scene)) sc->clear_pose(p.body.id);
      pd.sim_nodes.erase(p.body.id);
    }
  pd.dolls.clear();
  pd.anims.clear();
}

}  // namespace prism::editor
