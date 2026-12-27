// 모델 파일 읽고 쓰기: glTF 2.0(.gltf/.glb), FBX(이진·글 7.x, 쓰기는 이진 7.4), OBJ(+MTL),
// USD(USDA 글, USDZ 꾸러미. USDC 이진은 아직), STL(글자·이진), PLY(글자·이진), COLLADA(.dae), 3DS.
// 가져올 때 단위·위쪽 축을 엔진 기준(미터, Y 위)으로 바꾸고, 빠진 그림·뒤집힌 법선·너무 많은 삼각형을 알린다.
#pragma once

#include <array>
#include <string>
#include <string_view>
#include <vector>

#include "prism/editor/mesh.hpp"

namespace prism::editor {

// 파일 이름으로 형식: "gltf", "glb", "fbx", "obj", "usd", "usda", "usdz", "stl", "ply", "dae", "3ds". 모르면 빈 글
std::string model_format(std::string_view path);
// 가져올 수 있는 형식들
const std::vector<std::string>& import_formats();
const std::vector<std::string>& export_formats();

struct ImportOptions {
  std::string unit = "auto";  // auto, m, cm, mm, in, ft
  std::string up = "auto";    // auto, y, z
  double scale = 1.0;         // 단위 변환 뒤에 더 곱한다
  bool recompute_normals = false;
  size_t heavy_triangles = 200000;  // 메시 하나가 이보다 많으면 알린다
};

struct ImportReport {
  std::string format;
  std::string unit;  // 실제로 쓴 단위
  std::string up;    // 실제로 쓴 위쪽 축
  double meters_per_unit = 1.0;
  size_t triangles = 0;
  std::vector<std::string> missing_textures;          // 못 찾은 그림 파일
  std::vector<std::string> flipped;                   // 법선이 안쪽을 보는 메시
  std::vector<std::pair<std::string, size_t>> heavy;  // 삼각형이 너무 많은 메시
  std::vector<std::string> warnings;  // 읽지 않은 것(애니메이션·뼈대 등)
};

struct ImportedNode {
  std::string name;
  int parent = -1;  // nodes 안 번호
  xf::Affine local;
  int mesh = -1;    // meshes 안 번호
  int skin = -1;    // skins 안 번호 (뼈대 메시)
  std::vector<float> morph = {};  // 표정의 처음 무게 (메시의 morphs 차례)
};
// 뼈대: 뼈 노드(nodes 안 번호)와 역바인드 행렬 (3×3 행 우선 + 옮김, 12개). 정점의 뼈 번호는 joints 안 번호다
struct ImportedSkin {
  std::vector<int> joints;
  std::vector<std::array<double, 12>> inverse_bind;
};
// 동작 채널: 노드 하나의 위치·회전(쿼터니언 xyzw)·크기 키
struct ImportedChannel {
  int node = -1;      // nodes 안 번호
  std::string prop;   // position, rotation, scale, morph
  std::string morph = {};  // 표정 이름 (prop이 morph일 때. 값은 앞 하나)
  std::vector<double> times;
  std::vector<std::array<double, 4>> values;  // 위치·크기는 앞 셋
  bool linear = true;  // STEP·CUBICSPLINE은 가깝게 바꿨다
};
struct ImportedClip {
  std::string name;
  double length = 0;
  std::vector<ImportedChannel> channels;
};

// 파일에 든 PBR 재질 (file.import가 재질 에셋 .pmat으로 만든다). glTF는 값을 다 읽고,
// 다른 형식은 바탕색 그림이 있거나 비치는 재질만 (색·그림·비침).
struct ImportedMaterial {
  std::string name;
  std::array<float, 3> base_color{1, 1, 1};  // 선형
  float roughness = 0.8f;
  float metallic = 0.0f;
  std::array<float, 3> emissive{0, 0, 0};  // 0..1 색
  float emissive_strength = 0.0f;
  // 그림: 밖 파일이면 절대 경로, 파일 안에 든 그림이면 "embedded:<images 번호>"
  std::string base_map, normal_map;
  float normal_strength = 1.0f;
  std::string roughness_map, metallic_map, ao_map;  // Material과 같다 (R 가림, G 거칠기, B 금속도)
  float ao_strength = 1.0f;
  std::array<float, 2> uv_scale{1, 1};
  float alpha_cutoff = 0.0f;  // 0 불투명
  bool blend = false;         // 반투명: 그림 알파 × opacity
  float opacity = 1.0f;
  float transmission = 0.0f, ior = 1.5f;  // KHR_materials_transmission·ior
  bool thin = true;                       // KHR_materials_volume 두께가 있으면 거짓 (속이 찬 유리)
};

// 파일 안에 든 그림 (GLB·data URI). file.import가 재질 폴더에 파일로 꺼낸다.
struct ImportedImage {
  std::string name;  // 파일 이름 (확장자 포함)
  std::string bytes;
};

struct ImportResult {
  std::vector<MeshAsset> meshes;
  std::vector<ImportedMaterial> materials;
  // meshes[i]의 재질 슬롯마다 materials 번호 (-1은 파일 재질 없음 → 메시 자체 색). meshes와 길이가 같다
  std::vector<std::vector<int>> mesh_materials;
  std::vector<ImportedImage> images;
  std::vector<ImportedNode> nodes;  // 부모가 먼저 온다
  std::vector<ImportedSkin> skins;  // glTF만
  std::vector<ImportedClip> clips;  // glTF만
  ImportReport report;
};

bool import_model(const std::string& path, const ImportOptions& options, ImportResult* out, std::string* error);
// 이미 읽은 바이트 (base_dir는 딸린 파일(.bin·.mtl·그림)을 찾을 곳)
bool import_model_bytes(std::string_view bytes, std::string_view format, const std::string& base_dir,
                        const std::string& name, const ImportOptions& options, ImportResult* out, std::string* error);

struct ExportItem {
  std::string name;
  MeshData mesh;      // 노드 안 좌표
  xf::Affine world;   // 노드의 월드 변형 (모양 크기 포함)
};

// 노드 mesh 컴포넌트의 슬롯에 입힌 재질 에셋(색·바탕색 그림·비침)을 내보낼 메시의 재질에 옮긴다
void apply_slot_materials(const Json& mesh_component, MeshData* mesh);

struct ExportOptions {
  std::string up = "y";  // y, z
  double scale = 1.0;    // 미터에 곱한다 (cm로 내보내면 100)
};

struct ExportStats {
  size_t meshes = 0, triangles = 0;
  std::vector<std::string> files;  // 쓴 파일 (OBJ는 .mtl도)
};

bool export_model(const std::string& path, const std::vector<ExportItem>& items, const ExportOptions& options,
                  ExportStats* stats, std::string* error);

}  // namespace prism::editor
