// 메시 에셋: 가져온 모델, 합치고 나눈 결과처럼 기본 도형이 아닌 삼각형 메시.
// 한번 만든 메시는 바꾸지 않는다(고치면 새 id). 그래서 실행 취소는 노드의 mesh.asset만 되돌리면 된다.
// 노드는 mesh 컴포넌트의 asset 칸에 메시 id를 적는다. 그리기·고르기·상자는 primitive("asset:<id>")로 같이 쓴다.
#pragma once

#include <array>
#include <map>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "prism/editor/scene.hpp"
#include "prism/editor/xform.hpp"

namespace prism::editor {

struct MeshMaterial {
  std::string name;
  std::array<float, 3> color{0.8f, 0.8f, 0.8f};  // 선형 RGB
  std::string texture;                           // 바탕색 그림 파일 (상대 경로, 없으면 빈 글)
  // 비침: 파일을 가져오고 내보낼 때만 쓴다 (.pmesh에는 안 남는다. 그리기는 재질 에셋 값을 본다)
  bool blend = false;
  float opacity = 1.0f;
  float alpha_cutoff = 0.0f;
  std::array<float, 2> uv_scale{1, 1};
};

struct MeshData {
  std::vector<std::array<float, 3>> positions;
  std::vector<std::array<float, 3>> normals;  // 비면 면 법선으로 계산
  std::vector<std::array<float, 2>> uvs;      // 비어도 된다
  std::vector<std::array<float, 3>> colors;   // 정점색(선형 RGB), 비어도 된다. 있으면 재질 색에 곱한다
  std::vector<uint32_t> indices;              // 삼각형 3개씩
  // 뼈대 메시(스키닝): 정점마다 뼈 번호 넷과 무게 넷. 둘 다 비거나 둘 다 정점 수만큼. 뼈 번호는 노드 skin 컴포넌트의 joints 순서
  std::vector<std::array<uint16_t, 4>> joints;
  std::vector<std::array<float, 4>> weights;
  // 표정(모프): 이름마다 움직이는 정점과 그 정점의 위치·법선 차이. 무게는 노드 morph 컴포넌트에 있다
  struct Morph {
    std::string name;
    std::vector<uint32_t> verts;
    std::vector<std::array<float, 6>> delta;  // 위치 셋, 법선 셋
  };
  std::vector<Morph> morphs;
  int morph(std::string_view name) const;  // 없으면 -1
  // 무게만큼 위치와 법선을 옮긴다. 옮긴 것이 있으면 참
  bool apply_morphs(const std::vector<float>& amount, std::vector<std::array<float, 3>>* p, std::vector<std::array<float, 3>>* n) const;
  bool skinned() const { return !joints.empty() && joints.size() == positions.size() && weights.size() == positions.size(); }
  struct Sub {
    uint32_t first = 0, count = 0;  // indices 안 범위
    uint32_t material = 0;
  };
  std::vector<Sub> subs;  // 재질 슬롯. 비면 indices 전체가 슬롯 0
  std::vector<MeshMaterial> materials;

  size_t triangles() const { return indices.size() / 3; }
  bool empty() const { return indices.empty(); }
  xf::Box bounds() const;
  // 슬롯이 비었으면 하나로 채운다. 재질이 없으면 회색 하나를 둔다.
  void normalize_subs();
  // 법선을 다시 잰다 (모서리를 나누지 않고 같은 정점의 면 법선을 넓이로 평균)
  void compute_normals();
  // 삼각형 방향을 뒤집는다 (법선도)
  void flip();
  // 변형을 굽는다 (법선은 역전치로, 거울이면 방향도 뒤집는다)
  void transform(const xf::Affine& a);
  // other를 붙인다. 재질은 이름과 색이 같으면 같이 쓴다. 붙인 범위(인덱스)를 돌려준다.
  // 꼬리표(슬롯마다 붙은 재질 에셋 id)를 주면 꼬리표까지 같은 재질만 같이 쓰고, tags를 materials에 맞춰 늘린다.
  std::pair<uint32_t, uint32_t> append(const MeshData& other, const xf::Affine& a = {},
                                       const std::vector<std::string>* other_tags = nullptr,
                                       std::vector<std::string>* tags = nullptr);
  // 삼각형 목록으로 새 메시 (쓰는 정점만 남긴다)
  MeshData subset(const std::vector<uint32_t>& triangles) const;
  // 위치가 같은 정점을 하나로 보고 이어진 덩어리마다 삼각형 목록
  std::vector<std::vector<uint32_t>> loose_parts(double weld = 1e-5) const;
  // 재질 슬롯마다 삼각형 목록 (슬롯 번호 순)
  std::vector<std::pair<uint32_t, std::vector<uint32_t>>> material_parts() const;
  uint32_t material_of(uint32_t triangle) const;
  // 기본 도형을 메시로
  static MeshData from_primitive(std::string_view shape, std::array<float, 3> color);
};

// 요소 편집용 모양: 같은 자리 정점을 하나로 본 점·선·면 (면은 삼각형 번호 그대로)
struct MeshTopology {
  std::vector<DVec3> verts;                     // 하나로 본 점 (메시 좌표)
  std::vector<uint32_t> vert_of;                // 정점 번호 → 점 번호
  std::vector<std::array<uint32_t, 2>> edges;   // 점 번호 둘 (작은 것 먼저, 겹치지 않음)
  std::vector<std::array<uint32_t, 3>> faces;   // 삼각형마다 점 번호 셋
  // 고른 요소(mode: vertex·edge·face)가 쓰는 점 번호들
  std::vector<uint32_t> points_of(std::string_view mode, const std::vector<uint32_t>& elements) const;
};
MeshTopology mesh_topology(const MeshData& m, double weld = 1e-5);
// 노드의 메시를 노드 안 좌표로 (도형 크기·offset을 굽고 색은 굽지 않는다. 기본 도형은 흰 재질). 메시가 없거나 에셋을 못 찾으면 거짓
bool node_edit_mesh(const Node& node, MeshData* out);

// 메시 에셋 (바꾸지 않는다)
struct MeshAsset {
  std::string id;    // 32자리 16진수
  std::string name;
  MeshData data;
  std::string source;  // 가져온 파일 (있으면)
  // 합친 메시면 원래 조각: [{"name","node":노드 JSON(변형 포함, 월드),"first","count"}] (mesh.unmerge가 쓴다)
  Json parts = Json::array();
};

std::string new_asset_id();

// 프로세스 안 메시 창고. id로 찾는다. 같은 id는 같은 내용이다.
class MeshStore {
public:
  const MeshAsset* get(std::string_view id) const;
  // 넣는다 (id가 비면 새로 만든다). 넣은 것을 돌려준다.
  const MeshAsset* put(MeshAsset asset);
  bool has(std::string_view id) const { return get(id) != nullptr; }
  size_t size() const { return assets_.size(); }
  std::vector<std::string> ids() const;

  // 에셋 폴더: 창고에 없는 id를 여기 있는 .pmesh에서 찾아 읽는다 (나중에 넣은 폴더가 먼저)
  void add_folder(const std::string& dir);
  const std::vector<std::string>& folders() const { return folders_; }
  // 창고에 없으면 폴더에서 읽어 넣는다 (못 찾으면 nullptr)
  const MeshAsset* resolve(std::string_view id);
  // 폴더 안 파일 경로 (모르면 빈 글)
  std::string path_of(std::string_view id);
  // dir에 .pmesh로 쓰고(이미 있으면 그대로) 경로를 기억한다
  bool save(const MeshAsset& asset, const std::string& dir, std::string* error, std::string* path = nullptr);
  // 폴더를 다시 훑는다 (파일을 옮기거나 이름을 바꾼 뒤)
  void rescan();
  // 훑어 둔 .pmesh 파일 (id → 경로)
  const std::map<std::string, std::string, std::less<>>& files() const { return paths_; }
  // 이름을 바꾼다 (파일이 있으면 같은 폴더에 새 이름으로 다시 쓴다). id는 그대로라 링크가 남는다.
  bool rename(std::string_view id, const std::string& name, std::string* error);
  // 넣거나 이름을 바꾸거나, 훑어 보니 파일이 달라졌을 때 는다 (그리기가 모양을 다시 찾을 때)
  uint64_t revision() const { return revision_; }
  // 창고의 목록이 달라질 때마다 는다 (넣기·지우기·이름과 자리 바꾸기). 있던 파일을 읽기만 한 것은 세지 않는다.
  // 에셋 창이 이것을 보고 다시 읽는다
  uint64_t changes() const { return changes_; }

private:
  void scan(const std::string& dir);
  const MeshAsset* add(MeshAsset asset);
  std::vector<std::shared_ptr<const MeshAsset>> assets_;  // 넣은 순서
  std::map<std::string, size_t, std::less<>> index_;      // id → assets_ 번호
  std::vector<std::string> folders_;
  std::map<std::string, std::string, std::less<>> paths_;  // id → 파일
  uint64_t revision_ = 1, changes_ = 0;
  std::vector<std::shared_ptr<const MeshAsset>> retired_;  // 이름을 바꾸기 전 것
};
MeshStore& mesh_store();

// 파일 하나에 메시 에셋 하나 (.pmesh): "PMSH" 4바이트, 판(u32), 머리 JSON 길이(u32), 머리 JSON, 배열들.
bool write_pmesh(const std::string& path, const MeshAsset& asset, std::string* error);
bool read_pmesh(const std::string& path, MeshAsset* asset, std::string* error);
std::string encode_pmesh(const MeshAsset& asset);
bool decode_pmesh(std::string_view bytes, MeshAsset* asset, std::string* error);
// 머리만 읽는다 (id·이름, 정점·삼각형 수). 폴더 훑기와 에셋 브라우저가 쓴다.
bool read_pmesh_head(const std::string& path, Json* head);
// 에셋 파일 이름: "<이름>-<id 앞 8자>.pmesh" (이름의 못 쓰는 글자는 _)
std::string pmesh_file_name(const MeshAsset& asset);

std::string base64_encode(std::string_view bytes);
bool base64_decode(std::string_view text, std::string* out);

}  // namespace prism::editor
