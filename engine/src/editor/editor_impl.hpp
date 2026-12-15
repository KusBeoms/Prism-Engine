// Editor의 안쪽: 기록기, 명령 등록, 기본 단축키. editor.cpp와 editor_commands.cpp만 쓴다.
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "prism/editor/editor.hpp"

namespace prism::editor {

struct Editor::Impl {
  explicit Impl(Editor& e) : ed(e), recorder(e) {}

  struct Recorder : Scene::Recorder {
    explicit Recorder(Editor& e) : ed(e) {}
    void touch_node(Scene& scene, NodeId id) override;
    void touch_roots(Scene& scene) override;
    Editor& ed;
  };

  struct Out {
    bool ok = true;
    Json value;
    std::string error;
  };
  using Fn = std::function<Out(const Json& args)>;
  struct Handler {
    Editor* ed;
    Fn fn;
  };

  Editor& ed;
  Recorder recorder;
  std::vector<std::unique_ptr<Handler>> handlers;
  std::map<std::string, std::vector<std::string>> default_keys;
  Json clipboard;  // export_subtree 배열

  SceneDelta& delta_for(const std::string& scene);
  void close(HistoryEntry& e);
  // 씬을 JSON으로 바꾸거나(null이면 지운다) 새로 만든다. 기록과 상관없이 바로 한다.
  void replace_scene(const std::string& name, const Json& j);
  // 씬 만들기·지우기를 기록에 남기며 한다
  bool create_scene(const std::string& name);
  bool remove_scene(const std::string& name);

  void def(const char* name, const char* description, const char* schema, Fn fn);
  void register_builtin_components();
  void register_commands();
  void register_transform_commands();  // editor_transform_commands.cpp: 고르기 넓히기, 변형, 피벗, 바닥

  // 인자의 ids가 없으면 선택을 쓴다. 없는 노드는 뺀다.
  std::vector<NodeId> ids_or_selection(const Json& a, const char* key = "ids") const;
};

}  // namespace prism::editor
