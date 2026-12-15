// 에디터 씬: 이름 있는 노드의 나무. 노드는 컴포넌트(이름 → JSON 객체)를 갖는다.
// 모든 변경은 메서드로만 하고, 변경 직전에 기록기(Recorder)에 알린다. 실행 취소는 그 기록으로 한다.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "prism/city/json.hpp"

namespace prism::editor {

using Json = city::Json;
using NodeId = uint64_t;

struct Node {
  NodeId id = 0;
  std::string name;
  NodeId parent = 0;  // 0이면 맨 위
  std::vector<NodeId> children;
  Json components = Json::object();  // {"transform": {...}, "mesh": {...}}
};

class Scene {
public:
  // 바뀌기 직전에 불린다. 기록기는 처음 불린 때의 상태만 기억하면 된다.
  struct Recorder {
    virtual ~Recorder() = default;
    virtual void touch_node(Scene& scene, NodeId id) = 0;
    virtual void touch_roots(Scene& scene) = 0;
  };

  explicit Scene(std::string name) : name_(std::move(name)) {}

  const std::string& name() const { return name_; }
  void set_recorder(Recorder* r) { recorder_ = r; }

  const Node* get(NodeId id) const;
  bool has(NodeId id) const { return get(id) != nullptr; }
  const std::vector<NodeId>& roots() const { return roots_; }
  size_t size() const { return nodes_.size(); }
  const std::map<NodeId, Node>& nodes() const { return nodes_; }
  // 노드와 그 아래 모두 (앞 순서)
  std::vector<NodeId> subtree(NodeId id) const;
  // 여러 노드 가운데 조상이 함께 들어 있는 것을 뺀다 (지우기·복사에서 겹치지 않게)
  std::vector<NodeId> top_level(const std::vector<NodeId>& ids) const;
  // ancestor가 id의 조상(자기 포함)인가
  bool is_ancestor(NodeId ancestor, NodeId id) const;
  // 형제 사이 순서 (맨 위면 roots 안 순서)
  int index_in_parent(NodeId id) const;

  // 0이면 실패(부모가 없음)
  NodeId create(std::string name, NodeId parent = 0, Json components = Json::object(), int index = -1);
  bool remove(NodeId id);  // 아래까지 지운다
  bool reparent(NodeId id, NodeId parent, int index = -1);
  bool rename(NodeId id, std::string name);
  bool set_component(NodeId id, std::string_view component, Json value);
  bool remove_component(NodeId id, std::string_view component);

  // 노드 하나를 JSON으로: {"id","name","parent","children","components"}
  Json node_json(NodeId id) const;
  // 노드와 아래를 떼어 낸 JSON(복사용): {"name","components","children":[...]} (id 없음)
  Json export_subtree(NodeId id) const;
  // export_subtree 결과를 parent 아래에 새 id로 만든다. 만든 맨 위 id를 돌려준다.
  NodeId import_subtree(const Json& tree, NodeId parent = 0, int index = -1);

  // 실행 취소용 날것 연산 (기록기에 알리지 않는다)
  void raw_put(const Json& node);  // node_json 꼴
  void raw_erase(NodeId id);
  void raw_set_roots(std::vector<NodeId> roots) { roots_ = std::move(roots); }

  Json to_json() const;  // {"name","next_id","roots","nodes":[...]}
  static Scene from_json(const Json& j);

private:
  Node* get_mut(NodeId id);
  std::vector<NodeId>& siblings(NodeId parent);  // parent의 children 또는 roots
  void touch(NodeId id) {
    if (recorder_ && id) recorder_->touch_node(*this, id);
  }
  void touch_roots() {
    if (recorder_) recorder_->touch_roots(*this);
  }
  void touch_parent(NodeId parent) {
    if (parent) touch(parent);
    else touch_roots();
  }

  std::string name_;
  std::map<NodeId, Node> nodes_;
  std::vector<NodeId> roots_;
  NodeId next_id_ = 1;
  Recorder* recorder_ = nullptr;
};

}  // namespace prism::editor
