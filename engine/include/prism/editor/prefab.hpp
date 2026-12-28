// 프리팹: 다시 쓰는 노드 나무의 원본. 파일 하나에 프리팹 하나 (.pprefab, JSON).
// 씬의 복사본은 맨 위 노드에 prefab 컴포넌트 {id}를 갖고, 원본을 고치면 모든 복사본이 따라온다.
// 복사본에서 원본과 다르게 바꾼 칸은 "덮어쓴" 칸으로 남고(원본이 바뀌어도 그대로), 되돌릴 수 있다.
// 메시 에셋과 같은 폴더(mesh_store().folders())에서 찾고, id로 잇기 때문에 파일을 옮기거나 이름을 바꿔도 링크가 남는다.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "prism/editor/mesh.hpp"
#include "prism/editor/scene.hpp"

namespace prism::editor {

struct Prefab {
  std::string id;    // 32자리 16진수
  std::string name;
  Json tree;         // Scene::export_subtree 꼴. 맨 위의 transform·prefab 컴포넌트는 없다.
  uint64_t version = 1;
};

class PrefabStore {
public:
  const Prefab* get(std::string_view id) const;
  // 넣거나 바꾼다 (id가 비면 새로 만든다). 넣은 것을 돌려준다.
  const Prefab* put(Prefab prefab);
  bool remove(std::string_view id);
  std::vector<std::string> ids() const;
  // 창고에 없으면 메시 창고의 폴더에서 .pprefab을 찾아 읽는다
  const Prefab* resolve(std::string_view id);
  // 폴더 안 파일 경로 (모르면 빈 글). 옮겼으면 다시 훑는다.
  std::string path_of(std::string_view id);
  // 폴더의 .pprefab 파일 (id → 경로). 훑은 뒤의 것.
  const std::map<std::string, std::string, std::less<>>& files();
  // dir에 쓴다 (같은 id의 파일이 다른 곳에 있으면 거기에 덮어쓴다)
  bool save(const Prefab& prefab, const std::string& dir, std::string* error, std::string* path = nullptr);
  void rescan();
  uint64_t revision() const { return revision_; }
  // 창고의 목록이 달라질 때마다 는다 (넣기·지우기·이름과 자리 바꾸기). 있던 파일을 읽기만 한 것은 세지 않는다.
  // 에셋 창이 이것을 보고 다시 읽는다
  uint64_t changes() const { return changes_; }
  void clear();  // 테스트용

private:
  std::map<std::string, Prefab, std::less<>> items_;
  std::map<std::string, std::string, std::less<>> paths_;
  std::vector<std::string> scanned_;  // 마지막으로 훑은 폴더 목록
  uint64_t revision_ = 1, changes_ = 0;
};
PrefabStore& prefab_store();

bool write_pprefab(const std::string& path, const Prefab& prefab, std::string* error);
bool read_pprefab(const std::string& path, Prefab* prefab, std::string* error);
// 파일 이름: "<이름>-<id 앞 8자>.pprefab"
std::string pprefab_file_name(const Prefab& prefab);

// 나무 안의 자리: 맨 위에서 자식 번호를 따라간 길 ("" 맨 위, "0/2" 첫 자식의 셋째 자식)
// 노드 id → 길 (instance 아래 모두)
std::map<NodeId, std::string> prefab_paths(const Scene& scene, NodeId instance);
// 나무에서 길로 노드 JSON을 찾는다 (없으면 nullptr)
const Json* tree_at(const Json& tree, std::string_view path);
// 복사본 노드가 원본과 다른 칸: [{"component","key"}] (key가 비면 컴포넌트 통째: 더하거나 뺀 것)
// 맨 위 노드의 transform·prefab, 그리고 배열이 만든 것(array 안 built)은 따지지 않는다.
Json node_overrides(const Json& instance_components, const Json& prefab_components, bool root);
// 프리팹 나무를 메시 하나로 (미리보기 그림용, 색은 메시 색으로 굽는다)
bool tree_mesh(const Json& tree, MeshData* out);
// 메시 하나의 미리보기: 기울여 본 삼각형을 0..1 칸에 맞춘 2D 좌표와 색으로 (멀리 있는 것부터).
struct Thumb {
  std::vector<float> xy;       // 삼각형마다 6개
  std::vector<uint32_t> rgba;  // 삼각형마다 하나 (0xAABBGGRR)
};
Thumb make_thumb(const MeshData& mesh, size_t max_triangles = 3000);

}  // namespace prism::editor
