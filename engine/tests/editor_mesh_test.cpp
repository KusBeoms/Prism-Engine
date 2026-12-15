// C1-8: 메시 에셋, 모델 가져오기·내보내기(glTF·GLB·OBJ·STL·PLY), 단위·위쪽 축, 가져오기 알림, 에셋 폴더.
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/mesh_io.hpp"
#include "prism/kernel/kernel.hpp"

using prism::DVec3;
using prism::Kernel;
using prism::editor::Editor;
using prism::editor::ExportItem;
using prism::editor::ImportOptions;
using prism::editor::ImportResult;
using prism::editor::Json;
using prism::editor::MeshAsset;
using prism::editor::MeshData;
using prism::editor::NodeId;
namespace fs = std::filesystem;
namespace xf = prism::xf;

namespace {

bool near(double a, double b, double eps = 1e-4) { return std::abs(a - b) <= eps; }
bool near3(DVec3 a, DVec3 b, double eps = 1e-4) { return near(a.x, b.x, eps) && near(a.y, b.y, eps) && near(a.z, b.z, eps); }

fs::path temp_dir(const char* tag) {
  const auto n = std::chrono::steady_clock::now().time_since_epoch().count();
  fs::path p = fs::temp_directory_path() / (std::string("prism_") + tag + "_" + std::to_string(n));
  fs::remove_all(p);
  fs::create_directories(p);
  return p;
}

void spit(const fs::path& p, const std::string& s) {
  std::ofstream f(p, std::ios::binary);
  f << s;
}

std::string q(const fs::path& p) { return "\"" + p.generic_string() + "\""; }

// 떨어진 상자 둘, 재질 둘 (빨강·파랑)
MeshData two_boxes() {
  MeshData a = MeshData::from_primitive("box", {1, 0, 0});
  MeshData b = MeshData::from_primitive("box", {0, 0, 1});
  a.materials[0].name = "빨강";
  b.materials[0].name = "파랑";
  xf::Affine shift;
  shift.t = {3, 0, 0};
  a.append(b, shift);
  return a;
}

xf::Box result_bounds(const ImportResult& r) {
  xf::Box b;
  for (auto& n : r.nodes) {
    if (n.mesh < 0) continue;
    // 부모 사슬
    xf::Affine w = n.local;
    for (int p = n.parent; p >= 0; p = r.nodes[size_t(p)].parent) w = r.nodes[size_t(p)].local * w;
    const MeshData& m = r.meshes[size_t(n.mesh)].data;
    for (auto& v : m.positions) b.add(w.point({v[0], v[1], v[2]}));
  }
  return b;
}

size_t result_triangles(const ImportResult& r) {
  size_t t = 0;
  for (auto& m : r.meshes) t += m.data.triangles();
  return t;
}

struct Fx {
  Kernel kernel;
  Editor ed{kernel};
  Fx() {
    kernel.log().set_sink([](const prism::LogRecord&) {});
    std::string error;
    kernel.plugins().add_builtin(&error);
    kernel.plugins().start(&error);
  }
  Json run(const std::string& name, const std::string& args = "{}") {
    std::string error;
    Json r = ed.run(name, Json::parse(args), "editor", &error);
    last_error = error;
    return r;
  }
  std::string last_error;
};

}  // namespace

TEST_CASE("메시 데이터: 덩어리·재질 나누기, 붙이기, 뒤집기, .pmesh 왕복") {
  MeshData m = two_boxes();
  CHECK(m.triangles() == 24);
  CHECK(m.materials.size() == 2);
  CHECK(m.loose_parts().size() == 2);
  CHECK(m.material_parts().size() == 2);
  const xf::Box b = m.bounds();
  CHECK(near3(b.lo, {-0.5, -0.5, -0.5}) && near3(b.hi, {3.5, 0.5, 0.5}));
  MeshData part = m.subset(m.loose_parts()[1]);
  CHECK(part.triangles() == 12 && part.materials.size() == 1);
  MeshAsset a;
  a.id = prism::editor::new_asset_id();
  a.name = "두 상자";
  a.data = m;
  MeshAsset back;
  std::string error;
  CHECK(prism::editor::decode_pmesh(prism::editor::encode_pmesh(a), &back, &error));
  CHECK(back.id == a.id && back.name == a.name && back.data.triangles() == 24);
  CHECK(back.data.materials.size() == 2 && back.data.materials[1].name == "파랑");
  CHECK(near(back.data.materials[1].color[2], 1));
  // 뒤집으면 법선도 반대
  MeshData f = m;
  f.flip();
  CHECK(near(f.normals[0][0], -m.normals[0][0]));
}

TEST_CASE("내보내고 다시 가져오기: glTF·GLB·OBJ·STL·PLY") {
  const fs::path dir = temp_dir("mesh_rt");
  ExportItem it;
  it.name = "두 상자";
  it.mesh = two_boxes();
  it.world.t = {0, 1, 0};
  for (const char* ext : {"gltf", "glb", "obj", "stl", "ply"}) {
    const fs::path file = dir / (std::string("m.") + ext);
    prism::editor::ExportStats st;
    std::string error;
    CHECK(prism::editor::export_model(file.string(), {it}, {}, &st, &error));
    CHECK(error.empty());
    CHECK(st.triangles == 24);
    ImportOptions o;
    o.unit = "m";  // STL은 단위·축을 짐작하므로 정해 준다
    o.up = "y";
    ImportResult r;
    CHECK(prism::editor::import_model(file.string(), o, &r, &error));
    CHECK(error.empty());
    CHECK(result_triangles(r) == 24);
    const xf::Box b = result_bounds(r);
    CHECK(near3(b.lo, {-0.5, 0.5, -0.5}) && near3(b.hi, {3.5, 1.5, 0.5}));
    CHECK(r.report.flipped.empty());
    if (std::string(ext) != "stl") {  // STL은 재질이 없다
      bool red = false, blue = false;
      auto see = [&](std::array<float, 3> c) {
        if (c[0] > 0.9f && c[2] < 0.1f) red = true;
        if (c[2] > 0.9f && c[0] < 0.1f) blue = true;
      };
      for (auto& m : r.meshes) {
        for (auto& mt : m.data.materials) see(mt.color);
        for (auto& c : m.data.colors) see(c);  // PLY는 정점색
      }
      CHECK(red && blue);
    }
  }
  // OBJ는 .mtl도 쓴다
  CHECK(fs::exists(dir / "m.mtl"));
  // Z 위로 내보내면 높이가 z로 간다
  std::string error;
  prism::editor::ExportOptions zo;
  zo.up = "z";
  zo.scale = 100;  // cm
  CHECK(prism::editor::export_model((dir / "z.obj").string(), {it}, zo, nullptr, &error));
  ImportOptions raw;
  raw.unit = "m";
  raw.up = "y";
  ImportResult r;
  CHECK(prism::editor::import_model((dir / "z.obj").string(), raw, &r, &error));
  xf::Box b = result_bounds(r);
  CHECK(near(b.hi.z, 150, 1e-2) && near(b.lo.z, 50, 1e-2));
  // 그대로 cm·Z 위로 읽으면 원래대로
  ImportOptions back;
  back.unit = "cm";
  back.up = "z";
  CHECK(prism::editor::import_model((dir / "z.obj").string(), back, &r, &error));
  b = result_bounds(r);
  CHECK(near3(b.lo, {-0.5, 0.5, -0.5}) && near3(b.hi, {3.5, 1.5, 0.5}));
  CHECK(r.report.unit == "cm" && r.report.up == "z");
}

TEST_CASE("glTF: 노드 계층, 행렬·회전, 데이터 URI 버퍼, 삼각형 띠") {
  const fs::path dir = temp_dir("gltf");
  // 삼각형 하나(정점 3개)
  float pos[9] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
  uint16_t idx[4] = {0, 1, 2, 0};  // 4바이트 맞춤
  std::string bin(reinterpret_cast<const char*>(pos), sizeof pos);
  bin.append(reinterpret_cast<const char*>(idx), sizeof idx);
  const std::string uri = "data:application/octet-stream;base64," + prism::editor::base64_encode(bin);
  const std::string doc = R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],
    "nodes":[{"name":"뿌리","translation":[10,0,0],"children":[1,2]},
             {"name":"잎","mesh":0,"rotation":[0,0,0.7071068,0.7071068]},
             {"name":"행렬","mesh":0,"matrix":[2,0,0,0, 0,2,0,0, 0,0,2,0, 0,5,0,1]}],
    "meshes":[{"name":"삼각형","primitives":[{"attributes":{"POSITION":0},"indices":1,"material":0}]}],
    "materials":[{"name":"초록","pbrMetallicRoughness":{"baseColorFactor":[0,1,0,1],"baseColorTexture":{"index":0}}}],
    "textures":[{"source":0}],"images":[{"uri":"없는그림.png"}],
    "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},
                 {"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],
    "bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6}],
    "buffers":[{"byteLength":44,"uri":")" + uri + R"("}]})";
  spit(dir / "t.gltf", doc);
  ImportResult r;
  std::string error;
  CHECK(prism::editor::import_model((dir / "t.gltf").string(), {}, &r, &error));
  CHECK(error.empty());
  CHECK(r.meshes.size() == 1 && r.nodes.size() == 3);
  CHECK(r.nodes[0].name == "뿌리" && r.nodes[1].parent == 0 && r.nodes[2].parent == 0);
  CHECK(r.nodes[1].mesh == 0 && r.nodes[2].mesh == 0);
  // 잎: z로 90도 → (1,0,0)이 (0,1,0)으로, 그리고 뿌리 +10
  const xf::Affine leaf = r.nodes[0].local * r.nodes[1].local;
  CHECK(near3(leaf.point({1, 0, 0}), {10, 1, 0}));
  const xf::Affine mat = r.nodes[0].local * r.nodes[2].local;
  CHECK(near3(mat.point({1, 0, 0}), {12, 5, 0}));
  CHECK(r.report.missing_textures.size() == 1 && r.report.missing_textures[0] == "없는그림.png");
  CHECK(near(r.meshes[0].data.materials[0].color[1], 1));
}

TEST_CASE("가져오기 알림: 뒤집힌 법선, 많은 삼각형, 빠진 그림, STL mm 짐작") {
  const fs::path dir = temp_dir("report");
  // 안팎이 뒤집힌 상자
  MeshData inside = MeshData::from_primitive("box", {1, 1, 1});
  inside.flip();
  ExportItem it{"뒤집힌 상자", inside, {}};
  std::string error;
  CHECK(prism::editor::export_model((dir / "in.ply").string(), {it}, {}, nullptr, &error));
  ImportOptions o;
  o.heavy_triangles = 5;
  ImportResult r;
  CHECK(prism::editor::import_model((dir / "in.ply").string(), o, &r, &error));
  CHECK(r.report.flipped.size() == 1);
  CHECK(r.report.heavy.size() == 1 && r.report.heavy[0].second == 12);
  // OBJ: 없는 그림
  spit(dir / "tex.mtl", "newmtl 나무\nKd 0.5 0.3 0.1\nmap_Kd wood.png\n");
  spit(dir / "tex.obj", "mtllib tex.mtl\nusemtl 나무\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nf 1 2 3\nf 2 4 3\n");
  CHECK(prism::editor::import_model((dir / "tex.obj").string(), {}, &r, &error));
  CHECK(r.report.missing_textures.size() == 1 && r.report.missing_textures[0] == "wood.png");
  CHECK(result_triangles(r) == 2);
  CHECK(r.meshes[0].data.materials[0].name == "나무");
  // STL: 100 넘는 크기면 mm, Z 위
  ExportItem big{"큰 상자", MeshData::from_primitive("box", {1, 1, 1}), {}};
  for (auto& row : big.world.l.m)
    for (double& v : row) v *= 200;
  CHECK(prism::editor::export_model((dir / "big.stl").string(), {big}, {}, nullptr, &error));
  CHECK(prism::editor::import_model((dir / "big.stl").string(), {}, &r, &error));
  CHECK(r.report.unit == "mm" && r.report.up == "z");
  const xf::Box b = result_bounds(r);
  CHECK(near(b.size().x, 0.2) && near(b.size().y, 0.2));
}

TEST_CASE("file.import·file.export 명령: 노드와 에셋, 되돌리기, 씬 옆 에셋 폴더") {
  Fx f;
  const fs::path dir = temp_dir("import_cmd");
  f.ed.use_data_dir((dir / "data").string());
  ExportItem it{"두 상자", two_boxes(), {}};
  std::string error;
  CHECK(prism::editor::export_model((dir / "in.glb").string(), {it}, {}, nullptr, &error));
  const size_t before = f.ed.scene().size();
  Json r = f.run("file.import", "{\"path\":" + q(dir / "in.glb") + ",\"position\":[5,0,0]}");
  CHECK(f.last_error.empty());
  const NodeId id = NodeId(r["id"].as_num());
  CHECK(id != 0 && f.ed.scene().size() == before + 1);
  CHECK(f.ed.selection().size() == 1 && f.ed.selection()[0] == id);
  const auto* n = f.ed.scene().get(id);
  const std::string asset = n->components["mesh"].str("asset");
  CHECK(asset.size() == 32);
  CHECK(prism::editor::node_shape(*n) == "asset:" + asset);
  // 에셋 폴더에 .pmesh
  CHECK(!prism::editor::mesh_store().path_of(asset).empty());
  CHECK(fs::exists(dir / "data" / "assets"));
  // 월드 상자: 자리 (5,0,0)
  const xf::Box wb = prism::editor::node_world_bounds(f.ed.scene(), id);
  CHECK(near3(wb.lo, {4.5, -0.5, -0.5}) && near3(wb.hi, {8.5, 0.5, 0.5}));
  // 되돌리면 노드가 없다
  f.run("edit.undo");
  CHECK(f.ed.scene().size() == before);
  f.run("edit.redo");
  CHECK(f.ed.scene().has(id));
  // 고른 것 내보내기 (OBJ), 단위 cm
  f.ed.set_selection({id});
  Json e = f.run("file.export", "{\"path\":" + q(dir / "out.obj") + ",\"unit\":\"cm\"}");
  CHECK(f.last_error.empty());
  CHECK(e["triangles"].as_num() == 24);
  ImportOptions o;
  o.unit = "cm";
  o.up = "y";
  ImportResult back;
  CHECK(prism::editor::import_model((dir / "out.obj").string(), o, &back, &error));
  const xf::Box bb = result_bounds(back);
  CHECK(near3(bb.lo, {4.5, -0.5, -0.5}) && near3(bb.hi, {8.5, 0.5, 0.5}));
  // 기본 도형도 내보낸다 (씬 전체)
  f.run("scene.create", R"({"shape":"sphere","position":[0,3,0]})");
  e = f.run("file.export", "{\"path\":" + q(dir / "all.stl") + ",\"what\":\"scene\"}");
  CHECK(f.last_error.empty());
  CHECK(e["meshes"].as_num() >= 2);
  // 모르는 형식
  f.run("file.import", "{\"path\":" + q(dir / "x.fbx") + "}");
  CHECK(!f.last_error.empty());
  // 저장하면 씬 옆에 에셋
  f.run("file.save.as", "{\"path\":" + q(dir / "s.pscene") + "}");
  CHECK(f.last_error.empty());
  bool found = false;
  for (auto& p : fs::directory_iterator(dir / "s.assets")) found = found || p.path().extension() == ".pmesh";
  CHECK(found);
}

TEST_CASE("에셋 폴더: 창고에 없는 id를 폴더에서 읽고, 옮겨도 찾는다") {
  const fs::path dir = temp_dir("asset_dir");
  MeshAsset a;
  a.id = prism::editor::new_asset_id();
  a.name = "폴더의 메시";
  a.data = MeshData::from_primitive("cone", {0.2f, 0.4f, 0.6f});
  fs::create_directories(dir / "lib");
  std::string error;
  const fs::path file = dir / "lib" / prism::editor::pmesh_file_name(a);
  CHECK(prism::editor::write_pmesh(file.string(), a, &error));
  Json head;
  CHECK(prism::editor::read_pmesh_head(file.string(), &head));
  CHECK(head.str("id") == a.id);
  auto& store = prism::editor::mesh_store();
  CHECK(!store.has(a.id));
  store.add_folder((dir / "lib").string());
  // 옮겨도 다시 훑어 찾는다
  fs::create_directories(dir / "lib" / "sub");
  fs::rename(file, dir / "lib" / "sub" / "새 이름.pmesh");
  CHECK(store.path_of(a.id).find("새 이름") != std::string::npos);
  const MeshAsset* got = store.resolve(a.id);
  CHECK(got && got->name == "폴더의 메시");
  CHECK(prism::editor::primitive("asset:" + a.id).positions.size() == a.data.triangles() * 3);
}
