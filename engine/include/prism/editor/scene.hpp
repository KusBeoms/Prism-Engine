// 에디터 씬: 이름 있는 노드의 나무. 노드는 컴포넌트(이름 → JSON 객체)를 갖는다.
// 모든 변경은 메서드로만 하고, 변경 직전에 기록기(Recorder)에 알린다. 실행 취소는 그 기록으로 한다.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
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
  // 게임 중 애니메이션이 정한 변형 (위치·회전(도)·크기). 있으면 transform 컴포넌트 대신 node_trs가 읽는다.
  // 뼈 수백 개를 프레임마다 JSON으로 쓰지 않으려고 둔다. node_json·export_subtree는 이 값을 transform으로 옮겨 적는다.
  bool posed = false;
  std::array<double, 9> pose{};
  // 게임 중 표정(모프)의 무게. 비어 있지 않으면 morph 컴포넌트 대신 쓴다 (메시 에셋의 표정 차례)
  std::vector<float> morph;
  // 게임 중 잠깐 치워 둔 노드 (오브젝트 풀): 아래까지 숨은 것으로 친다. 저장하지 않는다
  bool off = false;
};

// transform 컴포넌트. 게임 중 포즈가 얹혔으면 그 값으로 (없으면 null)
Json node_transform(const Node& n);

class Scene {
public:
  // 바뀌기 직전에 불린다. 기록기는 처음 불린 때의 상태만 기억하면 된다.
  struct Recorder {
    virtual ~Recorder() = default;
    virtual void touch_node(Scene& scene, NodeId id) = 0;
    virtual void touch_roots(Scene& scene) = 0;
  };

  explicit Scene(std::string name);

  const std::string& name() const { return name_; }
  void set_recorder(Recorder* r) { recorder_ = r; }

  const Node* get(NodeId id) const;
  bool has(NodeId id) const { return get(id) != nullptr; }
  const std::vector<NodeId>& roots() const { return roots_; }
  size_t size() const { return nodes_.size(); }
  const std::map<NodeId, Node>& nodes() const { return nodes_; }
  // 이 컴포넌트를 가진 노드들 (id 차례). 광원·볼륨처럼 드문 것을 프레임마다 찾을 때 온 씬을 훑지 않으려고 둔다
  const std::set<NodeId>& with(std::string_view component) const;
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
  // 게임 중 포즈 (Node::pose). 기록기에 알리지 않는다. transform을 set_component로 쓰면 풀린다
  bool set_pose(NodeId id, const std::array<double, 9>& trs);
  bool set_morph(NodeId id, const std::vector<float>& amount);  // 비우면 컴포넌트의 값으로 돌아간다
  bool clear_pose(NodeId id);
  bool set_off(NodeId id, bool off);  // Node::off. 기록기에 알리지 않는다

  // 노드 하나를 JSON으로: {"id","name","parent","children","components"}
  Json node_json(NodeId id) const;
  // 노드와 아래를 떼어 낸 JSON(복사용): {"name","components","children":[...]} (id 없음)
  Json export_subtree(NodeId id) const;
  // export_subtree 결과를 parent 아래에 새 id로 만든다. 만든 맨 위 id를 돌려준다.
  NodeId import_subtree(const Json& tree, NodeId parent = 0, int index = -1);

  // 실행 취소용 날것 연산 (기록기에 알리지 않는다)
  void raw_put(const Json& node);  // node_json 꼴
  void raw_erase(NodeId id);
  void raw_set_roots(std::vector<NodeId> roots) {
    roots_ = std::move(roots);
    ++revision_;
  }

  // 부모의 자식 목록과 자식의 parent를 다시 맞춘다: 목록에서 없는 노드를 빼고, 목록에 없는 노드는 끝에 넣고,
  // 부모가 없어진 노드는 맨 위로 옮긴다. 고친 곳의 수를 돌려준다. 순서와 값은 그대로다
  int relink();

  // 레이어 표: [{"name","visible","locked","color"}]. 노드는 state 컴포넌트의 layer 이름으로 들어간다.
  // 바꾸는 것은 layer.* 명령(실행 취소는 x-undo의 layer.get/layer.put)이 한다.
  const Json& layers() const { return layers_; }
  void raw_set_layers(Json layers) {
    layers_ = std::move(layers);
    ++revision_;
    forget_changes();
  }
  // 도시 원본(city.json 꼴, 없으면 null). 바꾸는 것은 city.* 명령(실행 취소는 city.get/city.put)이 한다.
  const Json& city() const { return city_; }
  void raw_set_city(Json city) {
    city_ = std::move(city);
    ++revision_;
    ++city_revision_;
  }
  uint64_t city_revision() const { return city_revision_; }
  // 그리기 설정(톤매핑·노출·블룸·TAA·FXAA·해, 없으면 null = 기본값). 바꾸는 것은 render.settings
  // (실행 취소는 x-undo의 render.get/render.put)가 한다.
  const Json& render() const { return render_; }
  void raw_set_render(Json render) {
    render_ = std::move(render);
    ++revision_;
  }
  // 환경(시간대·날씨·바람, 없으면 null = 기본값). 바꾸는 것은 time.*·weather.*·wind.* 명령
  // (실행 취소는 x-undo의 environment.get/environment.put)이 한다.
  const Json& environment() const { return environment_; }
  void raw_set_environment(Json environment) {
    environment_ = std::move(environment);
    ++revision_;
  }
  // 소리 설정 (접촉 소리·공간 음향·날씨, 없으면 null = 기본값). 바꾸는 것은 audio.contact.set 등
  // (실행 취소는 x-undo의 audio.get/audio.put). 씬 파일의 "audio"에 남는다 (없는 예전 파일은 기본값)
  const Json& audio() const { return audio_; }
  void raw_set_audio(Json audio) {
    audio_ = std::move(audio);
    ++revision_;
  }
  // 물리 설정 {"layers":[이름…],"off":[[이름,이름]…]} (없으면 null). 바꾸는 것은 physics.layer.* 명령
  // (실행 취소는 x-undo의 physics.get/physics.put)이 한다
  const Json& physics() const { return physics_; }
  void raw_set_physics(Json physics) {
    physics_ = std::move(physics);
    ++revision_;
  }
  // 바뀔 때마다 늘어나는 수 (아웃라이너·뷰포트가 다시 셀 때를 안다)
  uint64_t revision() const { return revision_; }
  // 노드 변경 기록: 렌더러가 바뀐 노드만 다시 만들 때 쓴다 (도시·환경·그리기 설정은 세지 않는다).
  // since는 앞서 본 change_count. 그 뒤로 바뀐 노드를 담는다(겹칠 수 있고, 지운 노드도 든다).
  // 기록이 모자라거나 모두 바뀌었으면(불러오기, 레이어) false: 처음부터 다시 봐야 한다.
  uint64_t change_count() const { return change_count_; }
  // 노드가 생기고 없어지거나 이름·태그가 바뀔 때만 늘어난다 (움직이는 것은 세지 않는다)
  uint64_t label_revision() const { return label_revision_; }
  bool changes_since(uint64_t since, std::vector<NodeId>* out) const;

  Json to_json() const;  // {"name","next_id","roots","nodes":[...], "layers":[...]}
  static Scene from_json(const Json& j);

private:
  Node* get_mut(NodeId id);
  std::vector<NodeId>& siblings(NodeId parent);  // parent의 children 또는 roots
  void note_change(NodeId id) {
    if (changed_.size() >= kMaxChanges) {
      // 오래된 절반만 버린다. 모두 버리면 프레임마다 읽는 쪽(묶음·셀)이 바뀐 것을 몰라 처음부터 다시 만든다
      const size_t half = changed_.size() / 2;
      change_base_ = changed_[half - 1].at;
      changed_.erase(changed_.begin(), changed_.begin() + std::ptrdiff_t(half));
    }
    ++change_count_;
    if (changed_.empty() || changed_.back().id != id) changed_.push_back({change_count_, id});
    else changed_.back().at = change_count_;  // 같은 노드를 잇달아 고침: 순번만 늘린다
  }
  void forget_changes();
  void index_add(const Node& n);
  void index_remove(const Node& n);
  void index_remove(NodeId id, std::string_view component);
  void touch(NodeId id) {
    ++revision_;
    if (id) note_change(id);
    if (recorder_ && id) recorder_->touch_node(*this, id);
  }
  void touch_roots() {
    ++revision_;
    if (recorder_) recorder_->touch_roots(*this);
  }
  void touch_parent(NodeId parent) {
    if (parent) touch(parent);
    else touch_roots();
  }

  std::string name_;
  std::map<NodeId, Node> nodes_;
  std::map<std::string, std::set<NodeId>, std::less<>> with_;  // 컴포넌트 이름 → 노드 (with)
  std::vector<NodeId> roots_;
  NodeId next_id_ = 1;
  Json layers_ = Json::array();
  Json city_;
  uint64_t city_revision_ = 0;
  Json render_;
  Json environment_;
  Json audio_;
  Json physics_;
  Recorder* recorder_ = nullptr;
  uint64_t revision_ = 0, label_revision_ = 0;
  struct Change {
    uint64_t at;  // 이 노드를 마지막으로 고친 순번 (커지는 차례)
    NodeId id;
  };
  static constexpr size_t kMaxChanges = 65536;
  std::vector<Change> changed_;
  uint64_t change_base_ = 0, change_count_ = 0;  // 씬마다 다른 곳에서 시작한다 (다른 씬의 수와 헷갈리지 않게)
};

// 조건에 맞는 노드 목록 (id 차례). 프레임마다 불러도 바뀐 노드만 다시 본다.
// 조건은 노드 하나만 보고 정해야 한다 (조상이나 다른 노드가 바뀐 것은 알 수 없다). 컴포넌트 하나면 Scene::with를 쓴다
class NodeFilter {
public:
  using Test = bool (*)(const Node&);
  explicit NodeFilter(Test test) : test_(test) {}
  const std::set<NodeId>& update(const Scene& scene);

private:
  Test test_;
  const Scene* scene_ = nullptr;
  uint64_t seen_ = 0;
  std::set<NodeId> ids_;
  std::vector<NodeId> changed_;
};

}  // namespace prism::editor
