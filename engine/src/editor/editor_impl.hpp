// Editor의 안쪽: 기록기, 명령 등록, 기본 단축키. editor.cpp와 editor_commands.cpp만 쓴다.
#pragma once

#include <functional>
#include <cstdint>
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
  void register_file_commands();       // editor_file_commands.cpp: 저장·열기·자동 저장·복구·씬 복제
  void register_outliner_commands();   // editor_outliner_commands.cpp: 숨김·잠금·그룹·레이어·찾기

  // 파일 상태
  struct SceneFile {
    std::string path;            // 비면 아직 저장 안 함
    uint64_t saved_hash = 0;     // 저장·연 때의 내용
    bool saved = false;          // saved_hash가 뜻이 있는가
    std::map<std::string, uint64_t> cells;  // 셀 폴더 저장: 셀 이름 → 마지막으로 쓴 내용
  };
  std::map<std::string, SceneFile, std::less<>> files;
  std::string data_dir;
  double last_autosave = -1;
  bool recovery = false;
  // 내용 해시 캐시 (기록이 바뀌었을 때만 다시 잰다)
  struct HashCache {
    uint64_t key = ~0ull;
    uint64_t hash = 0;
  };
  std::map<std::string, HashCache, std::less<>> hash_cache;
  uint64_t scene_hash(const std::string& name);
  void on_exit();

  // 월드 자리를 그대로 두고 부모를 바꾼다 (그룹 만들기·풀기, 아웃라이너 끌어 놓기)
  bool reparent_keep_world(Scene& sc, NodeId id, NodeId parent, int index = -1);

  // 인자의 ids가 없으면 선택을 쓴다. 없는 노드는 뺀다.
  std::vector<NodeId> ids_or_selection(const Json& a, const char* key = "ids") const;
};

}  // namespace prism::editor
