// mesh_io.cpp와 형식별 파일(FBX·DAE·USD·3DS)이 같이 쓰는 도구. 엔진 밖으로 내보이지 않는다.
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "prism/editor/mesh_io.hpp"

namespace prism::editor::mio {

using V3 = std::array<float, 3>;
using V2 = std::array<float, 2>;

// 파일 읽기·쓰기 (쓸 때 폴더를 만든다)
bool read_file(const std::filesystem::path& p, std::string* out);
bool write_file(const std::filesystem::path& p, std::string_view bytes, std::string* error);
std::string lower(std::string s);
// 메시가 닫혀 있고 부피가 음수면, 또는 파일 법선이 감김과 반대면 참
bool looks_flipped(const MeshData& m, bool file_normals);

// 파일이 알려 준 단위·위쪽 축 (모르면 0·빈 글)
struct FileHints {
  double meters_per_unit = 0;  // 0이면 모름
  std::string up;              // "y", "z" 또는 빈 글
};

// 다각형을 모아 메시로: 같은 값의 꼭짓점은 하나로, 다각형은 부채꼴로 나눈다. 재질 번호마다 슬롯.
class PolyBuilder {
public:
  PolyBuilder(bool normals, bool uvs, bool colors) : normals_(normals), uvs_(uvs), colors_(colors) {}
  void begin(uint32_t material);
  void corner(const V3& p, const V3& n = {}, const V2& uv = {}, const V3& c = {});
  void end();
  // 슬롯 번호가 materials 크기를 넘으면 회색을 더한다
  MeshData build(std::vector<MeshMaterial> materials) const;
  size_t polygons() const { return polygons_; }

private:
  struct Corner {
    V3 p, n;
    V2 uv;
    V3 c;
  };
  bool normals_, uvs_, colors_;
  uint32_t material_ = 0;
  std::vector<Corner> poly_;
  std::vector<Corner> verts_;
  std::vector<std::pair<uint32_t, std::array<uint32_t, 3>>> tris_;  // 재질, 정점 셋
  struct KeyHash {
    size_t operator()(const std::array<uint32_t, 11>& k) const;
  };
  std::unordered_map<std::array<uint32_t, 11>, uint32_t, KeyHash> index_;
  size_t polygons_ = 0;
  uint32_t add_vertex(const Corner& c);
};

// 내보낼 때 월드(내보내기 축·단위)로 구운 메시
struct FlatMesh {
  std::string name;
  MeshData mesh;
};
std::string safe_name(std::string s);

// 파일이 적은 불투명도를 재질에 옮긴다. alpha_in_map이면 바탕색 그림의 알파로 비치는 재질이다.
// 0(다 투명)은 잘못 적은 파일이 많아(3ds Max의 Tr·FBX) 불투명으로 본다
void set_opacity(MeshMaterial& m, double opacity, bool alpha_in_map);

// glTF 재질 목록 (모델 내보내기와 동작 내보내기가 같이 쓴다): 같은 재질은 하나로. 바탕색 그림은 파일 안에 넣는다
struct GltfMaterials {
  Json materials = Json::array(), images = Json::array(), textures = Json::array(), extensions = Json::array();
  std::map<std::string, size_t> index, image_index;
  // view: 바이트를 bin에 넣고 bufferView 번호를 돌려준다
  size_t add(const MeshMaterial& m, const std::function<size_t(const void* data, size_t bytes)>& view);
  void write(Json& doc);  // 문서에 넣는다 (있는 것만)

private:
  long image(const std::string& path, const std::function<size_t(const void*, size_t)>& view);
};

// ---- 형식별
bool read_fbx(std::string_view bytes, const std::string& base_dir, const std::string& name, ImportResult* out,
              FileHints* hints, std::string* error);
bool write_fbx(const std::filesystem::path& path, const std::vector<FlatMesh>& items, const ExportOptions& o,
               ExportStats* st, std::string* error);
bool read_dae(std::string_view bytes, const std::string& base_dir, const std::string& name, ImportResult* out,
              FileHints* hints, std::string* error);
bool write_dae(const std::filesystem::path& path, const std::vector<FlatMesh>& items, const ExportOptions& o,
               ExportStats* st, std::string* error);
bool read_usd(std::string_view bytes, bool usdz, const std::string& base_dir, const std::string& name, ImportResult* out,
              FileHints* hints, std::string* error);
bool write_usd(const std::filesystem::path& path, const std::vector<FlatMesh>& items, bool usdz, const ExportOptions& o,
               ExportStats* st, std::string* error);
bool read_3ds(std::string_view bytes, const std::string& base_dir, const std::string& name, ImportResult* out,
              FileHints* hints, std::string* error);
bool write_3ds(const std::filesystem::path& path, const std::vector<FlatMesh>& items, ExportStats* st,
               std::string* error);

// ---- ZIP (USDZ): 줄이지 않은 것과 deflate를 읽고, 줄이지 않고 쓴다 (자료를 64바이트에 맞춘다)
struct ZipEntry {
  std::string name;
  std::string data;
};
bool zip_read(std::string_view bytes, std::vector<ZipEntry>* out, std::string* error);
std::string zip_write(const std::vector<ZipEntry>& entries, size_t align = 64);

// 모델 파일이 적은 그림 경로를 찾는다. base_dir 기준 경로(또는 있는 절대 경로)를 돌려주고, 없으면 빈 글.
// 적힌 그대로 → %20 같은 것을 푼 것 → 모델 옆, 모델 옆 textures/, 위 폴더의 textures/에서 같은 이름(jpg와 jpeg는 같게)
std::string unescape_uri(std::string_view uri);
std::string find_texture(const std::string& base_dir, const std::string& written);

}  // namespace prism::editor::mio
