// C2b: 재질 에셋 (199·200·202·203). 만들기·고치기·되돌리기, 슬롯마다 입히기, 화면에 끌어 놓기(면 하나 / 노드 전체),
// 슬롯 목록, 밖에서 고친 파일 다시 읽기, 에셋 목록에 재질이 보이는 것.
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <array>
#include <vector>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/material.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/prefab.hpp"
#include "prism/image/image.hpp"
#include "prism/kernel/kernel.hpp"

using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::NodeId;
namespace fs = std::filesystem;
namespace xf = prism::xf;

namespace {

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

std::string q(const std::string& s) { return "\"" + s + "\""; }
std::string n(NodeId id) { return std::to_string(id); }

struct Fx {
  Kernel kernel;
  Editor ed{kernel};
  fs::path dir;
  explicit Fx(const char* tag) : dir(temp_dir(tag)) {
    kernel.log().set_sink([](const prism::LogRecord&) {});
    std::string error;
    kernel.plugins().add_builtin(&error);
    kernel.plugins().start(&error);
    prism::editor::material_store().clear();
    ed.use_data_dir((dir / "data").string());
  }
  Json run(const std::string& name, const std::string& args = "{}") {
    std::string error;
    Json r = ed.run(name, Json::parse(args), "editor", &error);
    last_error = error;
    return r;
  }
  const prism::editor::Node* node(NodeId id) { return ed.scene().get(id); }
  std::string slot(NodeId id, uint32_t s) { return prism::editor::slot_material(node(id)->components["mesh"], s); }
  std::string last_error;
};

// 재질 둘(빨강·파랑)로 나뉜 바닥 판 두 장 (x 0..1, x 2..3, y=0)
NodeId import_two_slots(Fx& f) {
  spit(f.dir / "two.mtl", "newmtl 빨강\nKd 1 0 0\nnewmtl 파랑\nKd 0 0 1\n");
  spit(f.dir / "two.obj",
       "mtllib two.mtl\nv 0 0 0\nv 1 0 0\nv 0 0 1\nv 1 0 1\nv 2 0 0\nv 3 0 0\nv 2 0 1\nv 3 0 1\n"
       "usemtl 빨강\nf 1 3 2\nf 2 3 4\nusemtl 파랑\nf 5 7 6\nf 6 7 8\n");
  Json r = f.run("file.import", "{\"path\":" + q((f.dir / "two.obj").generic_string()) + "}");
  CHECK(f.last_error.empty());
  return NodeId(r["id"].as_num());
}

}  // namespace

TEST_CASE("재질: 만들기·고치기(되돌리기)·파일로 남기") {
  Fx f("mat_create");
  Json c = f.run("material.create", R"({"name":"벽돌","base_color":[0.6,0.2,0.1],"roughness":0.9})");
  CHECK(f.last_error.empty());
  const std::string id = c.str("id");
  CHECK(id.size() == 32);
  CHECK(c.str("name") == "벽돌");
  const std::string path = c.str("path");
  CHECK(!path.empty() && fs::exists(path));
  CHECK(path.find((f.dir / "data" / "assets").string()) == 0);

  // 값 바꾸기: 범위 밖 값은 스키마가 막는다
  Json gl = f.run("material.set", "{\"id\":" + q(id) + ",\"transmission\":1,\"ior\":1.6,\"thin\":false}");
  CHECK(f.last_error.empty());
  CHECK(std::fabs(f.run("material.get", "{\"id\":" + q(id) + "}").num("ior", 0) - 1.6) < 1e-6);
  f.ed.undo();
  CHECK(f.run("material.get", "{\"id\":" + q(id) + "}").num("transmission", -1) == 0);
  f.run("material.set", "{\"id\":" + q(id) + ",\"ior\":9}");
  CHECK(!f.last_error.empty());
  f.run("material.set", "{\"id\":" + q(id) + ",\"roughness\":2}");
  CHECK(!f.last_error.empty());
  Json s = f.run("material.set", "{\"id\":" + q(id) + ",\"metallic\":1,\"emissive\":[1,1,0],\"emissive_strength\":5}");
  CHECK(f.last_error.empty());
  CHECK(s.num("metallic", 0) == 1);
  const uint64_t v1 = uint64_t(s.num("version", 0));
  CHECK(v1 >= 2);
  // 파일에도
  prism::editor::Material disk;
  std::string error;
  CHECK(prism::editor::read_pmat(path, &disk, &error));
  CHECK(disk.metallic == 1.0f && disk.emissive_strength == 5.0f);

  // 되돌리기: 금속도가 0으로, 다시 하면 1로
  f.run("edit.undo");
  CHECK(f.run("material.get", "{\"id\":" + q(id) + "}").num("metallic", -1) == 0);
  f.run("edit.redo");
  CHECK(f.run("material.get", "{\"id\":" + q(id) + "}").num("metallic", -1) == 1);

  // 복사해서 만들기
  Json cp = f.run("material.create", "{\"from\":" + q(id) + ",\"roughness\":0.1}");
  CHECK(f.last_error.empty());
  CHECK(cp.str("id") != id);
  CHECK(cp.str("name") == "벽돌 복사");
  CHECK(std::fabs(cp.num("roughness", 0) - 0.1) < 1e-6 && cp.num("metallic", 0) == 1);

  // 노드에서 시작: 메시 색을 바탕색으로
  Json nd = f.run("scene.create", R"({"shape":"sphere","name":"공"})");
  f.run("scene.set", "{\"ids\":[" + n(NodeId(nd["id"].as_num())) + "],\"component\":\"mesh\",\"key\":\"color\",\"value\":[0,1,0]}");
  Json fromnode = f.run("material.create", "{\"node\":" + n(NodeId(nd["id"].as_num())) + "}");
  CHECK(f.last_error.empty());
  CHECK(fromnode.str("name") == "공 재질");
  CHECK(fromnode["base_color"][1].as_num() == 1);

  // 없는 재질
  f.run("material.get", R"({"id":"0123456789abcdef0123456789abcdef"})");
  CHECK(!f.last_error.empty());
}

TEST_CASE("재질: 거칠기·금속도·가림 그림 칸 (되돌리기, 파일, 씬 옆 복사, 옛 파일)") {
  Fx f("mat_orm");
  spit(f.dir / "orm.png", "그림");
  const std::string orm = q((f.dir / "orm.png").generic_string());
  const std::string id = f.run("material.create", R"({"name":"철판"})").str("id");
  CHECK(f.run("material.get", "{\"id\":" + q(id) + "}").num("ao_strength", 0) == 1);
  Json s = f.run("material.set", "{\"id\":" + q(id) + ",\"roughness_map\":" + orm + ",\"metallic_map\":" + orm +
                                     ",\"ao_map\":" + orm + ",\"ao_strength\":0.5}");
  CHECK(f.last_error.empty());
  CHECK(!s.str("roughness_map").empty() && s.num("ao_strength", 0) == 0.5);
  f.run("edit.undo");
  CHECK(f.run("material.get", "{\"id\":" + q(id) + "}").str("ao_map").empty());
  f.run("edit.redo");
  f.run("material.set", "{\"id\":" + q(id) + ",\"ao_strength\":2}");
  CHECK(!f.last_error.empty());

  // 씬 옆으로 복사: 같은 그림은 한 번만
  auto& store = prism::editor::material_store();
  const prism::editor::Material* m = store.resolve(id);
  CHECK(m != nullptr);
  if (!m) return;
  std::string error;
  CHECK(store.save_copy(*m, (f.dir / "copy").string(), &error));
  int images = 0;
  for (const auto& e : fs::recursive_directory_iterator(f.dir / "copy")) images += e.path().extension() == ".png";
  CHECK(images == 1);

  // 새 칸이 없는 옛 파일도 읽힌다
  prism::editor::Material back;
  prism::editor::apply_material_json(back, Json::parse(R"({"name":"옛것","roughness":0.4})"));
  CHECK(back.roughness_map.empty() && back.metallic_map.empty() && back.ao_map.empty() && back.ao_strength == 1.0f);
}

TEST_CASE("재질: 슬롯 목록, 슬롯 하나·모두 입히기, 되돌리기, 쓰는 노드 수") {
  Fx f("mat_slots");
  const NodeId id = import_two_slots(f);
  Json sl = f.run("material.slots", "{\"id\":" + n(id) + "}");
  CHECK(f.last_error.empty());
  CHECK(sl["slots"].size() == 2);
  CHECK(sl["slots"][0].str("name") == "빨강" && sl["slots"][1].str("name") == "파랑");
  CHECK(sl["slots"][0].num("triangles", 0) == 2 && sl["slots"][1].num("triangles", 0) == 2);
  CHECK(sl["slots"][0].str("material").empty());

  const std::string a = f.run("material.create", R"({"name":"쇠"})").str("id");
  const std::string b = f.run("material.create", R"({"name":"나무"})").str("id");
  // 슬롯 1에만
  f.run("material.assign", "{\"ids\":[" + n(id) + "],\"material\":" + q(a) + ",\"slot\":1}");
  CHECK(f.last_error.empty());
  CHECK(f.slot(id, 0).empty() && f.slot(id, 1) == a);
  sl = f.run("material.slots", "{\"id\":" + n(id) + "}");
  CHECK(sl["slots"][1].str("material_name") == "쇠");
  // 없는 슬롯
  f.run("material.assign", "{\"ids\":[" + n(id) + "],\"material\":" + q(a) + ",\"slot\":5}");
  CHECK(!f.last_error.empty());
  // 모든 슬롯 (고른 것)
  f.ed.set_selection({id});
  f.run("material.assign", "{\"material\":" + q(b) + "}");
  CHECK(f.slot(id, 0) == b && f.slot(id, 1) == b);
  CHECK(f.run("material.get", "{\"id\":" + q(b) + "}").num("nodes", 0) == 1);
  CHECK(f.run("material.get", "{\"id\":" + q(a) + "}").num("nodes", -1) == 0);
  // 되돌리기 한 번에 앞 상태
  f.run("edit.undo");
  CHECK(f.slot(id, 0).empty() && f.slot(id, 1) == a);
  // 빼기
  f.run("material.assign", "{\"ids\":[" + n(id) + "],\"material\":\"\"}");
  CHECK(f.last_error.empty());
  CHECK(f.slot(id, 0).empty() && f.slot(id, 1).empty());
  // 기본 도형은 슬롯 하나
  const NodeId box = NodeId(f.run("scene.create", R"({"shape":"box"})")["id"].as_num());
  CHECK(f.run("material.slots", "{\"id\":" + n(box) + "}")["slots"].size() == 1);
  // 없는 재질은 입히지 못한다
  f.run("material.assign", "{\"ids\":[" + n(box) + "],\"material\":\"0123456789abcdef0123456789abcdef\"}");
  CHECK(!f.last_error.empty());
}

TEST_CASE("재질: 화면에 끌어 놓기 (면 하나 / 노드 전체)") {
  Fx f("mat_drop");
  const NodeId id = import_two_slots(f);
  const xf::Box wb = prism::editor::node_world_bounds(f.ed.scene(), id);
  const double sx = wb.hi.x - wb.lo.x, zc = (wb.lo.z + wb.hi.z) / 2;
  auto ray_at = [&](double fx) {
    return "\"origin\":[" + std::to_string(wb.lo.x + sx * fx) + ",5," + std::to_string(zc) + "],\"direction\":[0,-1,0]";
  };
  const std::string m = f.run("material.create", R"({"name":"페인트"})").str("id");
  // 오른쪽 판(파랑, 슬롯 1)에 면 하나만
  Json r = f.run("material.drop", "{\"material\":" + q(m) + "," + ray_at(5.0 / 6.0) + ",\"face\":true}");
  CHECK(f.last_error.empty());
  CHECK(r.num("node", 0) == double(id) && r.num("slot", -1) == 1);
  CHECK(f.slot(id, 0).empty() && f.slot(id, 1) == m);
  // 왼쪽 판에 노드 전체
  r = f.run("material.drop", "{\"material\":" + q(m) + "," + ray_at(1.0 / 6.0) + "}");
  CHECK(f.last_error.empty());
  CHECK(f.slot(id, 0) == m && f.slot(id, 1) == m);
  // 빈 자리
  f.run("material.drop", "{\"material\":" + q(m) + ",\"origin\":[100,5,100],\"direction\":[0,-1,0]}");
  CHECK(!f.last_error.empty());
}

TEST_CASE("재질: 밖에서 고친 파일 다시 읽기, 에셋 목록·이름 바꾸기") {
  Fx f("mat_poll");
  Json c = f.run("material.create", R"({"name":"유리","roughness":0.2})");
  const std::string id = c.str("id"), path = c.str("path");
  const uint64_t rev = prism::editor::material_store().revision();
  CHECK(f.run("material.poll")["reloaded"].size() == 0);
  // 밖에서 거칠기를 바꾸고 시각을 앞으로
  prism::editor::Material m;
  std::string error;
  CHECK(prism::editor::read_pmat(path, &m, &error));
  m.roughness = 0.7f;
  CHECK(prism::editor::write_pmat(path, m, &error));
  fs::last_write_time(path, fs::last_write_time(path) + std::chrono::seconds(5));
  Json p = f.run("material.poll");
  CHECK(p["reloaded"].size() == 1 && p["reloaded"][0].as_str() == id);
  CHECK(prism::editor::material_store().revision() > rev);
  CHECK(std::fabs(f.run("material.get", "{\"id\":" + q(id) + "}").num("roughness", 0) - 0.7) < 1e-6);

  // 에셋 목록에 재질 종류로
  Json list = f.run("asset.list", R"({"kind":"material"})");
  CHECK(f.last_error.empty());
  bool found = false;
  for (auto& it : list["items"].arr())
    if (it.str("id") == id) found = it.str("kind") == "material";
  CHECK(found);
  // 이름 바꾸기: id 링크는 그대로
  f.run("asset.rename", "{\"id\":" + q(id) + ",\"name\":\"맑은 유리\"}");
  CHECK(f.last_error.empty());
  CHECK(f.run("material.get", "{\"id\":" + q(id) + "}").str("name") == "맑은 유리");
}

TEST_CASE("재질: glTF를 가져오면 파일 재질이 재질 에셋이 된다 (그림·거칠기·금속도·빛·오려 내기)") {
  Fx f("mat_gltf");
  // 2×2 TGA (BGRA, 위에서 아래로): 거칠기·금속도 그림. G 128 → 거칠기 절반, B 255 → 금속도 그대로
  std::string tga(18, '\0');
  tga[2] = 2;
  tga[12] = 2;
  tga[14] = 2;
  tga[16] = 32;
  tga[17] = 0x28;
  for (int i = 0; i < 4; ++i) tga += std::string{'\xff', '\x80', '\0', '\xff'};
  spit(f.dir / "orm.tga", tga);
  spit(f.dir / "wood.png", "not decoded at import");
  // 삼각형 하나: 위치 3개(float) + 인덱스 3개(uint32)
  std::string bin;
  const float pos[9] = {0, 0, 0, 1, 0, 0, 0, 0, 1};
  const uint32_t idx[3] = {0, 1, 2};
  bin.append(reinterpret_cast<const char*>(pos), sizeof pos);
  bin.append(reinterpret_cast<const char*>(idx), sizeof idx);
  const std::string uri = "data:application/octet-stream;base64," + prism::editor::base64_encode(bin);
  const std::string embedded = "data:image/png;base64," + prism::editor::base64_encode("png bytes");
  spit(f.dir / "room.gltf", R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0,1]}],
    "nodes":[{"name":"바닥","mesh":0},{"name":"잎","mesh":1}],
    "buffers":[{"uri":")" + uri + R"(","byteLength":48}],
    "bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":12}],
    "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,0,1]},
                 {"bufferView":1,"componentType":5125,"count":3,"type":"SCALAR"}],
    "images":[{"uri":"wood.png"},{"uri":"orm.tga"},{"uri":")" + embedded + R"("}],
    "textures":[{"source":0},{"source":1},{"source":2}],
    "materials":[
      {"name":"나무 바닥","pbrMetallicRoughness":{"baseColorTexture":{"index":0},"metallicFactor":0.6,"roughnessFactor":0.8,
        "metallicRoughnessTexture":{"index":1}},"normalTexture":{"index":0,"scale":0.5},"occlusionTexture":{"index":1,"strength":0.7},
        "emissiveFactor":[0.5,0.25,0],"extensions":{"KHR_materials_emissive_strength":{"emissiveStrength":4}}},
      {"name":"잎","alphaMode":"MASK","alphaCutoff":0.4,"pbrMetallicRoughness":{"baseColorTexture":{"index":2},"metallicFactor":0,"metallicRoughnessTexture":{"index":1,"texCoord":1}},
        "occlusionTexture":{"index":1,"texCoord":1},
        "extensions":{"KHR_materials_transmission":{"transmissionFactor":0.9},"KHR_materials_ior":{"ior":1.33},"KHR_materials_volume":{"thicknessFactor":0.1}}}],
    "meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":1,"material":0}]},
              {"primitives":[{"attributes":{"POSITION":0},"indices":1,"material":1}]}]})");
  Json r = f.run("file.import", "{\"path\":" + q((f.dir / "room.gltf").generic_string()) + "}");
  CHECK(f.last_error.empty());
  CHECK(r["materials"].size() == 2);
  const NodeId floor = NodeId(r["nodes"][0].as_num()), leaf = NodeId(r["nodes"][1].as_num());
  const std::string wood = f.slot(floor, 0), leaves = f.slot(leaf, 0);
  CHECK(wood.size() == 32);
  CHECK(leaves.size() == 32);
  Json m = f.run("material.get", "{\"id\":" + q(wood) + "}");
  CHECK(m.str("name") == "나무 바닥");
  CHECK(std::fabs(m.num("roughness", 0) - 0.8) < 1e-6);  // 그림을 화소마다 읽으니 값은 배수 그대로
  CHECK(std::fabs(m.num("ao_strength", 0) - 0.7) < 1e-6);
  CHECK(std::fabs(m.num("metallic", 0) - 0.6) < 0.01);
  CHECK(std::fabs(m.num("normal_strength", 0) - 0.5) < 1e-6);
  CHECK(std::fabs(m.num("emissive_strength", 0) - 2.0) < 1e-6);  // 가장 큰 칸 0.5 × 세기 4
  CHECK(std::fabs(m["emissive"][1].as_num() - 0.5) < 1e-6);
  // 그림 경로는 재질 파일 기준으로 풀려 원래 파일을 가리킨다
  const prism::editor::Material* wm = prism::editor::material_store().resolve(wood);
  CHECK(wm != nullptr);
  if (wm) {
    CHECK(fs::equivalent(prism::editor::material_store().resolve_map(*wm, wm->base_map), f.dir / "wood.png"));
    CHECK(fs::equivalent(prism::editor::material_store().resolve_map(*wm, wm->normal_map), f.dir / "wood.png"));
    for (const std::string& map : {wm->roughness_map, wm->metallic_map, wm->ao_map})
      CHECK(fs::equivalent(prism::editor::material_store().resolve_map(*wm, map), f.dir / "orm.tga"));
  }
  // 파일 안 그림은 에셋 폴더의 <이름>_textures/로 꺼낸다. 오려 내기 문턱도 온다
  const prism::editor::Material* lm = prism::editor::material_store().resolve(leaves);
  CHECK(lm != nullptr);
  if (lm) {
    CHECK(std::fabs(lm->alpha_cutoff - 0.4f) < 1e-6f);
    // 유리 (KHR_materials_transmission·ior·volume): 두께가 있으면 속이 찬 유리
    CHECK(std::fabs(lm->transmission - 0.9f) < 1e-6f);
    CHECK(std::fabs(lm->ior - 1.33f) < 1e-6f);
    CHECK(!lm->thin);
    // 둘째 UV를 쓰는 그림은 화소마다 읽지 못한다: 거칠기는 평균, 가림은 뺀다
    CHECK(lm->roughness_map.empty() && lm->ao_map.empty());
    CHECK(std::fabs(lm->roughness - 128.0f / 255.0f) < 0.01f);
    const std::string img = prism::editor::material_store().resolve_map(*lm, lm->base_map);
    CHECK(img.find("room_textures") != std::string::npos);
    std::ifstream in(img, std::ios::binary);
    std::string got((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    CHECK(got == "png bytes");
  }
  // 재질 만들기를 끄면 슬롯은 비고 재질도 안 생긴다
  Json r2 = f.run("file.import", "{\"path\":" + q((f.dir / "room.gltf").generic_string()) + ",\"materials\":false}");
  CHECK(f.last_error.empty());
  CHECK(r2["materials"].size() == 0);
  CHECK(f.slot(NodeId(r2["nodes"][0].as_num()), 0).empty());
}

TEST_CASE("재질: 씬을 저장하면 재질과 그림도 씬 옆에 남아, 자료실이 없는 곳에서도 열린다") {
  Fx f("mat_near");
  auto& store = prism::editor::material_store();
  spit(f.dir / "벽돌.png", "그림");
  const std::string wall = f.run("material.create", "{\"name\":\"벽\",\"roughness\":0.3,\"base_map\":" +
                                                       q((f.dir / "벽돌.png").generic_string()) + "}").str("id");
  const std::string stain = f.run("material.create", R"({"name":"얼룩"})").str("id");
  const NodeId box = NodeId(f.run("scene.create", R"({"shape":"box"})")["id"].as_num());
  f.run("material.assign", "{\"material\":" + q(wall) + ",\"ids\":[" + n(box) + "]}");
  CHECK(f.last_error.empty());
  f.run("scene.create", "{\"shape\":\"decal\",\"components\":{\"decal\":{\"material\":" + q(stain) + "}}}");
  f.run("file.save.as", "{\"path\":" + q((f.dir / "집.pscene").generic_string()) + "}");
  CHECK(f.last_error.empty());

  // 다른 컴퓨터로: 자료실도 원래 그림도 없고, 씬 파일과 옆 폴더만 옮긴다
  const fs::path moved = temp_dir("mat_moved");
  fs::rename(f.dir / "집.pscene", moved / "집.pscene");
  fs::rename(f.dir / "집.assets", moved / "집.assets");
  fs::remove_all(f.dir / "data" / "assets");
  fs::remove(f.dir / "벽돌.png");
  store.clear();
  f.run("file.open", "{\"path\":" + q((moved / "집.pscene").generic_string()) + "}");
  CHECK(f.last_error.empty());
  const prism::editor::Material* m = store.resolve(wall);
  CHECK(m && m->name == "벽" && std::fabs(m->roughness - 0.3f) < 1e-6f);
  CHECK(m && !store.resolve_map(*m, m->base_map).empty());
  CHECK(store.resolve(stain) != nullptr);
}

TEST_CASE("재질: 자료실과 씬 옆에 같은 재질이 있으면 나중에 고친 쪽을 쓴다") {
  Fx f("mat_newer");
  auto& store = prism::editor::material_store();
  const std::string id = f.run("material.create", R"({"name":"문","roughness":0.3})").str("id");
  const NodeId box = NodeId(f.run("scene.create", R"({"shape":"box"})")["id"].as_num());
  f.run("material.assign", "{\"material\":" + q(id) + ",\"ids\":[" + n(box) + "]}");
  const std::string path = q((f.dir / "a.pscene").generic_string());
  f.run("file.save.as", "{\"path\":" + path + "}");
  f.run("material.set", "{\"id\":" + q(id) + ",\"roughness\":0.8}");  // 자료실 쪽만 새 값
  CHECK(f.last_error.empty());
  store.clear();
  f.run("file.open", "{\"path\":" + path + "}");
  const prism::editor::Material* m = store.resolve(id);
  CHECK(m && std::fabs(m->roughness - 0.8f) < 1e-6f);
}

TEST_CASE("재질: 그리기가 프레임마다 물어도 그림 파일은 가끔만 찾는다") {
  Fx f("mat_map_path");
  auto& store = prism::editor::material_store();
  const std::string id = f.run("material.create", R"({"name":"나무"})")["id"].as_str();
  prism::editor::Material m = *store.get(id);
  const std::string a = (f.dir / "a.png").string(), b = (f.dir / "b.png").string();
  std::ofstream(a) << "a";
  const uint64_t before = store.map_lookups();
  for (int i = 0; i < 200; ++i) {
    CHECK(store.map_path(m, a) == store.resolve_map(m, a));
    CHECK(store.map_path(m, b).empty());
    CHECK(store.map_path(m, "").empty());
  }
  CHECK(store.map_lookups() - before < 40);  // 느린 컴퓨터에서 몇 번 더 봐도 프레임 수만큼은 아니다
  // 창고가 바뀌면 바로 다시 찾는다 (그림을 바꿔 달거나 폴더를 다시 읽은 때)
  std::ofstream(b) << "b";
  m.base_map = b;
  store.put(m);
  CHECK(store.map_path(m, b) == b);
  // 파일이 사라진 것은 잠시 뒤에 안다
  fs::remove(a);
  std::this_thread::sleep_for(std::chrono::milliseconds(520));
  CHECK(store.map_path(m, a).empty());
}

TEST_CASE("재질·프리팹: 없는 id를 찾을 때마다 폴더를 다시 훑지 않는다") {
  Fx f("mat_missing");
  auto& store = prism::editor::material_store();
  CHECK(store.resolve("없는재질") == nullptr);
  const uint64_t rev = store.revision();
  for (int i = 0; i < 5; ++i) CHECK(store.resolve("없는재질") == nullptr);
  prism::editor::Material loose;  // 파일이 없는 재질의 그림 찾기도
  loose.id = "파일없음";
  store.resolve_map(loose, "없는그림.png");
  CHECK(store.revision() == rev);
  auto& prefabs = prism::editor::prefab_store();
  CHECK(prefabs.resolve("없는프리팹") == nullptr);
  const uint64_t prev = prefabs.revision();
  CHECK(prefabs.resolve("없는프리팹") == nullptr);
  CHECK(prefabs.revision() == prev);
}

TEST_CASE("asset.preview: 재질 그림을 줄여 PNG로, 없는 것은 none") {
  Fx f("preview");
  // 왼쪽 절반은 빨강, 오른쪽은 투명한 파랑인 큰 그림
  std::vector<uint8_t> px;
  for (int y = 0; y < 300; ++y)
    for (int x = 0; x < 300; ++x)
      for (int v : {x < 150 ? 255 : 0, 0, x < 150 ? 0 : 255, x < 150 ? 255 : 0}) px.push_back(uint8_t(v));
  const std::vector<uint8_t> png = prism::image::encode_png(px, 300, 300);
  spit(f.dir / "big.png", {png.begin(), png.end()});
  auto make = [&f](const std::string& args) { return f.run("material.create", args).str("id"); };
  const std::string map = "\"base_map\":" + q((f.dir / "big.png").generic_string());
  const std::string plain = make("{\"name\":\"그림\",\"base_color\":[1,1,1]," + map + "}");
  const std::string cut = make("{\"name\":\"잎\",\"base_color\":[0.5,1,1],\"alpha_cutoff\":0.5," + map + "}");
  const std::string none = make("{\"name\":\"색만\"}");
  const std::string lost = make("{\"name\":\"없는 그림\",\"base_map\":\"no/such.png\"}");
  CHECK(f.ed.meta("asset.preview")->readonly);
  const std::string ask = "{\"size\":16,\"ids\":[" + q(plain) + "," + q(cut) + "," + q(none) + "," + q(lost) + "]}";
  Json r = f.run("asset.preview", ask);
  CHECK_EQ(r["none"].size(), size_t(2));
  for (int i = 0; i < 500 && r["pending"].size(); ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    r = f.run("asset.preview", ask);
  }
  CHECK_EQ(r["ready"].size(), size_t(2));
  auto pixel = [&r](size_t i, size_t x) {
    const std::string head = "data:image/png;base64,";
    const std::string url = r["ready"][i].str("url");
    CHECK(url.starts_with(head));
    std::string bytes, error;
    CHECK(prism::editor::base64_decode(std::string_view(url).substr(head.size()), &bytes));
    prism::image::Image img;
    CHECK(prism::image::decode_png({reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()}, &img, &error));
    CHECK_EQ(img.width, 16u);
    const uint8_t* p = &img.rgba8[(8 * 16 + x) * 4];
    return std::array<int, 4>{p[0], p[1], p[2], p[3]};
  };
  CHECK((pixel(0, 2) == std::array<int, 4>{255, 0, 0, 255}));
  CHECK((pixel(0, 13) == std::array<int, 4>{0, 0, 255, 255}));
  CHECK((pixel(1, 2) == std::array<int, 4>{188, 0, 0, 255}));  // 선형 0.5 → sRGB 188
  CHECK(pixel(1, 13)[3] == 0);
}

TEST_CASE("재질: 반투명 (비침·불투명도), 예전 재질, 되돌리기") {
  Fx f("mat_blend");
  auto& store = prism::editor::material_store();
  auto get = [&](const std::string& id) { return f.run("material.get", "{\"id\":" + q(id) + "}"); };
  // 예전 파일(비침 칸이 없음)은 그대로: 문턱 0은 불투명, 0보다 크면 오려 내기
  const std::string plain = f.run("material.create", R"({"name":"벽"})").str("id");
  const std::string leaf = f.run("material.create", R"({"name":"잎","alpha_cutoff":0.4})").str("id");
  CHECK(get(plain).str("alpha_mode") == "opaque" && get(leaf).str("alpha_mode") == "cutout");
  CHECK(!store.resolve(plain)->blended() && !store.resolve(plain)->cutout());
  CHECK(!store.resolve(leaf)->blended() && store.resolve(leaf)->cutout());
  // 불투명한 재질의 불투명도만 낮추면 반투명이 된다. 되돌리면 불투명, 다시 하면 반투명
  f.run("material.set", "{\"id\":" + q(plain) + ",\"opacity\":0.3}");
  CHECK(f.last_error.empty());
  CHECK(store.resolve(plain)->blended() && std::fabs(store.resolve(plain)->opacity - 0.3f) < 1e-6f);
  f.run("edit.undo");
  CHECK(!store.resolve(plain)->blended() && store.resolve(plain)->opacity == 1.0f);
  f.run("edit.redo");
  CHECK(store.resolve(plain)->blended() && std::fabs(store.resolve(plain)->opacity - 0.3f) < 1e-6f);
  // 비침을 바꾸면: 반투명은 문턱을 쓰지 않고, 오려 내기로 가면 문턱이 있고, 불투명은 둘 다 끈다
  f.run("material.set", "{\"id\":" + q(leaf) + ",\"alpha_mode\":\"blend\"}");
  CHECK(store.resolve(leaf)->blended() && !store.resolve(leaf)->cutout());
  f.run("material.set", "{\"id\":" + q(leaf) + ",\"alpha_mode\":\"cutout\"}");
  CHECK(store.resolve(leaf)->cutout() && std::fabs(store.resolve(leaf)->alpha_cutoff - 0.4f) < 1e-6f);
  f.run("material.set", "{\"id\":" + q(leaf) + ",\"alpha_mode\":\"opaque\"}");
  CHECK(!store.resolve(leaf)->blended() && !store.resolve(leaf)->cutout());
  f.run("material.set", "{\"id\":" + q(leaf) + ",\"alpha_mode\":\"cutout\"}");
  CHECK(store.resolve(leaf)->cutout());
  f.run("material.set", "{\"id\":" + q(leaf) + ",\"alpha_mode\":\"비침\"}");
  CHECK(!f.last_error.empty());
  // 유리(투과)가 먼저다
  f.run("material.set", "{\"id\":" + q(plain) + ",\"transmission\":1}");
  CHECK(!store.resolve(plain)->blended());
  f.run("material.set", "{\"id\":" + q(plain) + ",\"transmission\":0}");
  // 파일을 다시 읽어도 남는다
  store.clear();
  CHECK(store.resolve(plain) && store.resolve(plain)->blended() && std::fabs(store.resolve(plain)->opacity - 0.3f) < 1e-6f);
}

TEST_CASE("glTF: BLEND는 반투명 재질로 오고, 내보내면 다시 BLEND로 나간다") {
  Fx f("mat_gltf_blend");
  auto& store = prism::editor::material_store();
  std::vector<uint8_t> px;
  for (int i = 0; i < 16; ++i)
    for (int v : {200, 100, 50, i * 17}) px.push_back(uint8_t(v));
  const std::vector<uint8_t> png = prism::image::encode_png(px, 4, 4);
  spit(f.dir / "hair.png", {png.begin(), png.end()});
  spit(f.dir / "h.gltf", R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0,1,2]}],
    "nodes":[{"name":"머리","mesh":0},{"name":"잎","mesh":1},{"name":"벽","mesh":2}],
    "buffers":[{"byteLength":44,"uri":"data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAABAAIAAAA="}],
    "bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6}],
    "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,1,0]},{"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],
    "images":[{"uri":"hair.png"}],"textures":[{"source":0}],
    "materials":[{"name":"머리카락","alphaMode":"BLEND","doubleSided":true,"pbrMetallicRoughness":{"baseColorFactor":[1,0.5,0.25,0.6],"metallicFactor":0,"baseColorTexture":{"index":0}}},
      {"name":"잎","alphaMode":"MASK","alphaCutoff":0.3,"pbrMetallicRoughness":{"metallicFactor":0,"baseColorTexture":{"index":0}}},
      {"name":"벽","pbrMetallicRoughness":{"baseColorFactor":[1,1,1,0.5],"metallicFactor":0}}],
    "meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":1,"material":0}]},{"primitives":[{"attributes":{"POSITION":0},"indices":1,"material":1}]},
      {"primitives":[{"attributes":{"POSITION":0},"indices":1,"material":2}]}]})");
  auto check = [&](const Json& r, bool again) {
    CHECK(f.last_error.empty());
    CHECK(r["nodes"].size() == 3);
    if (r["nodes"].size() != 3) return;
    for (const Json& w : r["report"]["warnings"].arr()) CHECK(w.as_str().find("BLEND") == std::string::npos);
    const prism::editor::Material* hair = store.resolve(f.slot(NodeId(r["nodes"][0].as_num()), 0));
    const prism::editor::Material* leaf = store.resolve(f.slot(NodeId(r["nodes"][1].as_num()), 0));
    const prism::editor::Material* wall = store.resolve(f.slot(NodeId(r["nodes"][2].as_num()), 0));
    CHECK(hair && hair->blended() && std::fabs(hair->opacity - 0.6f) < 1e-3f && !hair->base_map.empty());
    if (hair) CHECK(std::fabs(hair->base_color[1] - 0.5f) < 1e-3f);
    CHECK(leaf && leaf->cutout() && std::fabs(leaf->alpha_cutoff - 0.3f) < 1e-3f);
    CHECK((!wall && again) || (wall && !wall->blended() && !wall->cutout()));  // OPAQUE는 알파를 보지 않는다
  };
  const Json first = f.run("file.import", "{\"path\":" + q((f.dir / "h.gltf").generic_string()) + "}");
  check(first, false);
  for (const char* ext : {"gltf", "glb"}) {
    std::string ids;
    for (const Json& id : first["nodes"].arr()) ids += (ids.empty() ? "" : ",") + n(NodeId(id.as_num()));
    const std::string path = q((f.dir / "out" / (std::string("h.") + ext)).generic_string());
    fs::create_directories(f.dir / "out");
    f.run("file.export", "{\"path\":" + path + ",\"ids\":[" + ids + "]}");
    CHECK(f.last_error.empty());
    check(f.run("file.import", "{\"path\":" + path + "}"), true);
  }
}
