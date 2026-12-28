// 재질 에셋 (C2b): 바탕색·거칠기·금속도·법선·스스로 내는 빛을 담은 PBR 재질. 파일 하나에 재질 하나 (.pmat, JSON).
// 노드는 mesh 컴포넌트의 materials 칸에 슬롯마다 재질 id를 적는다 ([슬롯 0 id, 슬롯 1 id, …], 빈 글은 메시 자체 색).
// 메시·프리팹과 같은 폴더(mesh_store().folders())에서 찾고 id로 잇기 때문에 파일을 옮기거나 이름을 바꿔도 링크가 남는다.
// 재질을 고치면 version이 늘고 창고 revision이 는다: 그리개가 이것을 보고 바로 다시 그린다(실행 중 다시 읽기).
// 밖에서 .pmat 파일을 고쳐도 poll()이 시각을 보고 다시 읽는다.
#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "prism/editor/scene.hpp"

namespace prism::editor {

struct Material {
  std::string id;  // 32자리 16진수
  std::string name;
  std::array<float, 3> base_color{0.8f, 0.8f, 0.8f};  // 선형 RGB
  float roughness = 0.5f;
  float metallic = 0.0f;
  std::array<float, 3> emissive{0, 0, 0};  // 색 (선형)
  float emissive_strength = 0.0f;          // 색에 곱한다 (0이면 빛 없음)
  std::string base_map;                    // 바탕색 그림 (sRGB). 상대 경로면 재질 파일 폴더 기준
  std::string normal_map;                  // 법선 그림 (탄젠트 공간, OpenGL 꼴 +Y)
  float normal_strength = 1.0f;
  // 화소마다 거칠기·금속도·가림 (선형 그림). 가림은 R, 거칠기는 G, 금속도는 B를 읽는다: 흑백 그림 셋이어도 되고,
  // glTF의 ORM·ARM처럼 한 장에 묶은 그림이면 세 칸에 같은 파일을 적는다. 거칠기·금속도는 위의 값에 곱한다
  std::string roughness_map, metallic_map, ao_map;
  float ao_strength = 1.0f;  // 가림 그림 세기 (0 끔)
  std::array<float, 2> uv_scale{1, 1};  // 그림을 몇 번 되풀이하나
  Json acoustic = Json::object();       // 소리 값 중 바꾼 칸 (acoustics.hpp). 비면 이름·PBR로 프리셋을 짐작
  // 오려 내기: 0보다 크면 바탕색 그림 알파가 이 값보다 작은 곳을 그리지 않는다 (잎·철망·발). 0이면 불투명
  float alpha_cutoff = 0.0f;
  // 섞기 (머리카락·얇은 천·서서히 사라지는 것): 바탕색 그림 알파 × opacity만큼 덮고 나머지는 뒤가 비친다.
  // 켜면 오려 내기 문턱은 쓰지 않는다. 유리(transmission)는 섞지 않고 유리로 그린다
  bool blend = false;
  float opacity = 1.0f;
  // 유리·물병: 빛이 지나가는 몫 (0 불투명, 1 맑은 유리). 지나간 빛에 바탕색이 곱해진다
  float transmission = 0.0f;
  float ior = 1.5f;   // 굴절률 (유리 1.5, 물 1.33, 다이아몬드 2.4)
  bool thin = true;   // 얇은 판(창유리): 꺾이지 않고 지나간다. 끄면 속이 찬 덩어리로 보고 굴절한다 (닫힌 메시)
  uint64_t version = 1;

  bool blended() const { return blend && transmission <= 0; }
  bool cutout() const { return !blend && alpha_cutoff > 0; }
  const char* alpha_mode() const { return blend ? "blend" : alpha_cutoff > 0 ? "cutout" : "opaque"; }

  // 그림 칸 모두 (저장·프로젝트에 담기처럼 그림 파일을 하나씩 다루는 곳이 쓴다)
  std::array<std::string*, 5> maps() { return {&base_map, &normal_map, &roughness_map, &metallic_map, &ao_map}; }
  static constexpr std::array<const char*, 5> kMapKeys{"base_map", "normal_map", "roughness_map", "metallic_map", "ao_map"};
};

Json material_json(const Material& m);  // id·이름·값 (version 포함)
// JSON에 든 칸만 바꾼다 (모르는 칸·틀린 꼴은 건너뛴다). 값은 알맞은 범위로 묶는다.
// acoustic은 merge_acoustic이면 준 칸만 덮고(material.set), 아니면 통째로 바꾼다(파일 읽기·되돌리기).
void apply_material_json(Material& m, const Json& j, bool merge_acoustic = false);

class MaterialStore {
public:
  const Material* get(std::string_view id) const;
  // 넣거나 바꾼다 (id가 비면 새로 만든다). 바꿀 때 version을 하나 늘린다.
  const Material* put(Material material);
  bool remove(std::string_view id);
  std::vector<std::string> ids() const;
  // 창고에 없으면 메시 창고 폴더에서 .pmat을 찾아 읽는다
  const Material* resolve(std::string_view id);
  std::string path_of(std::string_view id);
  const std::map<std::string, std::string, std::less<>>& files();
  // dir에 쓴다 (같은 id 파일이 다른 곳에 있으면 거기에 덮어쓴다)
  bool save(const Material& material, const std::string& dir, std::string* error, std::string* path = nullptr);
  // 씬 옆 폴더에 한 벌 더 쓴다: 그림도 dir/textures에 옮겨 쓰고 상대 경로로 가리킨다. 쓰던 파일(자료실)은 그대로다
  bool save_copy(const Material& material, const std::string& dir, std::string* error);
  void rescan();
  // 읽어 둔 재질의 파일이 밖에서 바뀌었으면 다시 읽는다. 다시 읽은 id들.
  std::vector<std::string> poll();
  // 그림 파일의 실제 경로 (상대 경로면 재질 파일 폴더, 그다음 폴더들에서 찾는다). 없으면 빈 글.
  std::string resolve_map(const Material& material, const std::string& map);
  // resolve_map과 같은 답을 외워 둔다. 그리기가 노드마다 프레임마다 부르는 곳에 쓴다: 파일이 있는지는 창고가 바뀌었을 때와
  // 0.5초에 한 번만 본다 (디스크를 보는 일은 컴퓨터에 따라 한 번에 수십 µs다). 돌려준 글은 다음 부르기까지만 쓴다
  const std::string& map_path(const Material& material, const std::string& map);
  uint64_t map_lookups() const { return map_lookups_; }  // map_path가 디스크를 본 수 (테스트용)
  uint64_t revision() const { return revision_; }
  // 창고의 목록이 달라질 때마다 는다 (넣기·지우기·이름과 자리 바꾸기). 있던 파일을 읽기만 한 것은 세지 않는다.
  // 에셋 창이 이것을 보고 다시 읽는다
  uint64_t changes() const { return changes_; }
  void clear();  // 테스트용

private:
  std::map<std::string, Material, std::less<>> items_;
  std::map<std::string, std::string, std::less<>> paths_;
  std::map<std::string, int64_t, std::less<>> stamps_;  // 읽은 파일의 바뀐 시각
  std::vector<std::string> scanned_;
  uint64_t revision_ = 1, changes_ = 0;
  struct FoundMap {
    std::string map, path;
    std::chrono::steady_clock::time_point at;
  };
  std::map<std::string, std::vector<FoundMap>, std::less<>> found_;  // 재질 id → 찾아 둔 그림들
  uint64_t found_changes_ = 0, map_lookups_ = 0;
};
MaterialStore& material_store();

bool write_pmat(const std::string& path, const Material& material, std::string* error);
bool read_pmat(const std::string& path, Material* material, std::string* error);
std::string pmat_file_name(const Material& material);  // "<이름>-<id 앞 8자>.pmat"

// 노드 mesh 컴포넌트의 슬롯 재질 id (없으면 빈 글)
std::string slot_material(const Json& mesh_component, uint32_t slot);

}  // namespace prism::editor
