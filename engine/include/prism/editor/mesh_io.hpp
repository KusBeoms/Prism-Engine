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
};

struct ImportResult {
  std::vector<MeshAsset> meshes;
  std::vector<ImportedNode> nodes;  // 부모가 먼저 온다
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
