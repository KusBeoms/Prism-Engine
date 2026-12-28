#include "prism/editor/scene.hpp"

#include <algorithm>
#include <atomic>
#include <functional>
#include <set>

namespace prism::editor {

const Node* Scene::get(NodeId id) const {
  auto it = nodes_.find(id);
  return it == nodes_.end() ? nullptr : &it->second;
}

Node* Scene::get_mut(NodeId id) {
  auto it = nodes_.find(id);
  return it == nodes_.end() ? nullptr : &it->second;
}

const std::set<NodeId>& Scene::with(std::string_view component) const {
  static const std::set<NodeId> none;
  auto it = with_.find(component);
  return it == with_.end() ? none : it->second;
}

void Scene::index_add(const Node& n) {
  for (const auto& [name, value] : n.components.obj()) {
    auto it = with_.find(name);
    if (it == with_.end()) it = with_.emplace(name, std::set<NodeId>{}).first;
    it->second.insert(n.id);
  }
}

void Scene::index_remove(NodeId id, std::string_view component) {
  if (auto it = with_.find(component); it != with_.end()) it->second.erase(id);
}

void Scene::index_remove(const Node& n) {
  for (const auto& [name, value] : n.components.obj()) index_remove(n.id, name);
}

std::vector<NodeId>& Scene::siblings(NodeId parent) {
  if (Node* p = get_mut(parent)) return p->children;
  return roots_;
}

Scene::Scene(std::string name) : name_(std::move(name)) {
  static std::atomic<uint64_t> serial{0};
  change_base_ = change_count_ = ++serial << 40;
}

void Scene::forget_changes() {
  change_base_ = ++change_count_;
  changed_.clear();
}

bool Scene::changes_since(uint64_t since, std::vector<NodeId>* out) const {
  out->clear();
  if (since < change_base_ || since > change_count()) return false;
  auto it = std::upper_bound(changed_.begin(), changed_.end(), since, [](uint64_t v, const Change& c) { return v < c.at; });
  for (; it != changed_.end(); ++it) out->push_back(it->id);
  return true;
}

std::vector<NodeId> Scene::subtree(NodeId id) const {
  std::vector<NodeId> out;
  std::function<void(NodeId)> walk = [&](NodeId n) {
    const Node* node = get(n);
    if (!node) return;
    out.push_back(n);
    for (NodeId c : node->children) walk(c);
  };
  walk(id);
  return out;
}

bool Scene::is_ancestor(NodeId ancestor, NodeId id) const {
  for (const Node* n = get(id); n; n = get(n->parent))
    if (n->id == ancestor) return true;
  return false;
}

std::vector<NodeId> Scene::top_level(const std::vector<NodeId>& ids) const {
  std::set<NodeId> set(ids.begin(), ids.end());
  std::vector<NodeId> out;
  std::set<NodeId> seen;
  for (NodeId id : ids) {
    const Node* n = get(id);
    if (!n || seen.count(id)) continue;
    bool covered = false;
    for (const Node* p = get(n->parent); p; p = get(p->parent))
      if (set.count(p->id)) covered = true;
    if (!covered) out.push_back(id);
    seen.insert(id);
  }
  return out;
}

int Scene::index_in_parent(NodeId id) const {
  const Node* n = get(id);
  if (!n) return -1;
  const std::vector<NodeId>& list = n->parent ? get(n->parent)->children : roots_;
  auto it = std::find(list.begin(), list.end(), id);
  return it == list.end() ? -1 : int(it - list.begin());
}

NodeId Scene::create(std::string name, NodeId parent, Json components, int index) {
  if (parent && !get(parent)) return 0;
  if (!components.is_obj()) components = Json::object();
  touch_parent(parent);
  ++label_revision_;
  const NodeId id = next_id_++;
  touch(id);  // 기록기는 "없었음"을 기억한다
  Node n;
  n.id = id;
  n.name = std::move(name);
  n.parent = parent;
  n.components = std::move(components);
  index_add(n);
  nodes_.emplace(id, std::move(n));
  auto& list = siblings(parent);
  if (index < 0 || size_t(index) > list.size()) list.push_back(id);
  else list.insert(list.begin() + index, id);
  return id;
}

bool Scene::remove(NodeId id) {
  const Node* n = get(id);
  if (!n) return false;
  const NodeId parent = n->parent;
  ++label_revision_;
  touch_parent(parent);
  const auto all = subtree(id);
  for (NodeId x : all) touch(x);
  std::erase(siblings(parent), id);
  for (NodeId x : all) {
    index_remove(*get(x));
    nodes_.erase(x);
  }
  return true;
}

bool Scene::reparent(NodeId id, NodeId parent, int index) {
  Node* n = get_mut(id);
  if (!n || (parent && !get(parent)) || (parent && is_ancestor(id, parent))) return false;
  touch(id);
  touch_parent(n->parent);
  touch_parent(parent);
  std::erase(siblings(n->parent), id);
  n->parent = parent;
  auto& list = siblings(parent);
  if (index < 0 || size_t(index) > list.size()) list.push_back(id);
  else list.insert(list.begin() + index, id);
  return true;
}

bool Scene::rename(NodeId id, std::string name) {
  Node* n = get_mut(id);
  if (!n) return false;
  if (n->name == name) return true;
  ++label_revision_;
  touch(id);
  n->name = std::move(name);
  return true;
}

bool Scene::set_component(NodeId id, std::string_view component, Json value) {
  Node* n = get_mut(id);
  if (!n) return false;
  if (n->components.has(component) && n->components[component] == value && !(n->posed && component == "transform")) return true;
  touch(id);
  if (component == "transform") n->posed = false;
  if (component == "tag") ++label_revision_;
  if (!n->components.has(component)) {
    auto it = with_.find(component);
    if (it == with_.end()) it = with_.emplace(std::string(component), std::set<NodeId>{}).first;
    it->second.insert(id);
  }
  n->components.set(component, std::move(value));
  return true;
}

bool Scene::remove_component(NodeId id, std::string_view component) {
  Node* n = get_mut(id);
  if (!n || !n->components.has(component)) return false;
  touch(id);
  if (component == "tag") ++label_revision_;
  n->components.erase(component);
  index_remove(id, component);
  return true;
}

bool Scene::set_pose(NodeId id, const std::array<double, 9>& trs) {
  Node* n = get_mut(id);
  if (!n) return false;
  if (n->posed && n->pose == trs) return true;
  n->posed = true;
  n->pose = trs;
  ++revision_;
  note_change(id);
  return true;
}

bool Scene::set_morph(NodeId id, const std::vector<float>& amount) {
  Node* n = get_mut(id);
  if (!n) return false;
  if (n->morph == amount) return true;
  n->morph = amount;
  ++revision_;
  note_change(id);
  return true;
}

bool Scene::clear_pose(NodeId id) {
  Node* n = get_mut(id);
  if (!n || !n->posed) return false;
  n->posed = false;
  ++revision_;
  note_change(id);
  return true;
}

bool Scene::set_off(NodeId id, bool off) {
  Node* n = get_mut(id);
  if (!n || n->off == off) return n != nullptr;
  n->off = off;
  ++revision_;
  note_change(id);
  return true;
}

Json node_transform(const Node& n) {
  if (!n.posed) return n.components["transform"];
  Json t = n.components["transform"].is_obj() ? n.components["transform"] : Json::object();
  t.set("position", Json::numbers(n.pose.data(), n.pose.data() + 3));
  t.set("rotation", Json::numbers(n.pose.data() + 3, n.pose.data() + 6));
  t.set("scale", Json::numbers(n.pose.data() + 6, n.pose.data() + 9));
  return t;
}

namespace {
// 포즈가 얹힌 노드는 그 값을 transform으로 적어 내보낸다
Json components_of(const Node& n) {
  if (!n.posed) return n.components;
  Json c = n.components;
  c.set("transform", node_transform(n));
  return c;
}
}  // namespace

Json Scene::node_json(NodeId id) const {
  const Node* n = get(id);
  if (!n) return nullptr;
  Json j = Json::object();
  j.set("id", double(n->id));
  j.set("name", n->name);
  j.set("parent", double(n->parent));
  Json ch = Json::array();
  for (NodeId c : n->children) ch.push(double(c));
  j.set("children", std::move(ch));
  j.set("components", components_of(*n));
  return j;
}

Json Scene::export_subtree(NodeId id) const {
  const Node* n = get(id);
  if (!n) return nullptr;
  Json j = Json::object();
  j.set("name", n->name);
  j.set("components", components_of(*n));
  Json ch = Json::array();
  for (NodeId c : n->children) ch.push(export_subtree(c));
  j.set("children", std::move(ch));
  return j;
}

NodeId Scene::import_subtree(const Json& tree, NodeId parent, int index) {
  if (!tree.is_obj()) return 0;
  const NodeId id = create(tree.str("name", "노드"), parent, tree["components"], index);
  if (!id) return 0;
  if (const Json& ch = tree["children"]; ch.is_arr())
    for (auto& c : ch.arr()) import_subtree(c, id);
  return id;
}

void Scene::raw_put(const Json& j) {
  if (!j.is_obj()) return;
  ++revision_;
  ++label_revision_;
  Node n;
  n.id = NodeId(j.num("id", 0));
  if (!n.id) return;
  n.name = j.str("name");
  n.parent = NodeId(j.num("parent", 0));
  if (const Json& ch = j["children"]; ch.is_arr())
    for (auto& c : ch.arr()) n.children.push_back(NodeId(c.as_num()));
  n.components = j["components"].is_obj() ? j["components"] : Json::object();
  next_id_ = std::max(next_id_, n.id + 1);
  note_change(n.id);
  if (const Node* was = get(n.id)) index_remove(*was);
  index_add(n);
  nodes_[n.id] = std::move(n);
}

void Scene::raw_erase(NodeId id) {
  ++label_revision_;
  ++revision_;
  note_change(id);
  if (const Node* was = get(id)) index_remove(*was);
  nodes_.erase(id);
}

int Scene::relink() {
  int fixed = 0;
  std::set<NodeId> listed;
  const auto clean = [&](std::vector<NodeId>& list, NodeId parent) {
    const size_t n = std::erase_if(list, [&](NodeId id) {
      const Node* c = get(id);
      return !c || c->parent != parent || !listed.insert(id).second;
    });
    fixed += int(n);
    return n != 0;
  };
  clean(roots_, 0);
  for (auto& [id, n] : nodes_)
    if (clean(n.children, id)) note_change(id);
  for (auto& [id, n] : nodes_) {
    if (listed.count(id)) continue;
    if (n.parent && !nodes_.count(n.parent)) n.parent = 0;
    siblings(n.parent).push_back(id);
    if (n.parent) note_change(n.parent);
    note_change(id);
    ++fixed;
  }
  if (fixed) {
    ++revision_;
    ++label_revision_;
  }
  return fixed;
}

Json Scene::to_json() const {
  Json j = Json::object();
  j.set("name", name_);
  j.set("next_id", double(next_id_));
  Json r = Json::array();
  for (NodeId id : roots_) r.push(double(id));
  j.set("roots", std::move(r));
  Json ns = Json::array();
  for (auto& [id, n] : nodes_) ns.push(node_json(id));
  j.set("nodes", std::move(ns));
  if (layers_.size()) j.set("layers", layers_);
  if (city_.is_obj()) j.set("city", city_);
  if (render_.is_obj()) j.set("render", render_);
  if (environment_.is_obj()) j.set("environment", environment_);
  if (audio_.is_obj()) j.set("audio", audio_);
  if (physics_.is_obj()) j.set("physics", physics_);
  return j;
}

Scene Scene::from_json(const Json& j) {
  Scene s(j.str("name", "씬"));
  if (const Json& ns = j["nodes"]; ns.is_arr())
    for (auto& n : ns.arr()) s.raw_put(n);
  if (const Json& r = j["roots"]; r.is_arr())
    for (auto& x : r.arr()) s.roots_.push_back(NodeId(x.as_num()));
  s.next_id_ = std::max(s.next_id_, NodeId(j.num("next_id", 1)));
  if (j["layers"].is_arr()) s.layers_ = j["layers"];
  if (j["city"].is_obj()) s.city_ = j["city"];
  if (j["render"].is_obj()) s.render_ = j["render"];
  if (j["environment"].is_obj()) s.environment_ = j["environment"];
  if (j["audio"].is_obj()) s.audio_ = j["audio"];
  if (j["physics"].is_obj()) s.physics_ = j["physics"];
  return s;
}

const std::set<NodeId>& NodeFilter::update(const Scene& scene) {
  const bool known = scene.changes_since(seen_, &changed_) && &scene == scene_;
  scene_ = &scene;
  seen_ = scene.change_count();
  if (!known) {
    ids_.clear();
    for (const auto& [id, n] : scene.nodes())
      if (test_(n)) ids_.insert(ids_.end(), id);
    return ids_;
  }
  for (NodeId id : changed_) {
    const Node* n = scene.get(id);
    if (n && test_(*n)) ids_.insert(id);
    else ids_.erase(id);
  }
  return ids_;
}

}  // namespace prism::editor
