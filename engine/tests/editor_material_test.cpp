// C2b: 재질 에셋 (199·200·202·203). 만들기·고치기·되돌리기, 슬롯마다 입히기, 화면에 끌어 놓기(면 하나 / 노드 전체),
// 슬롯 목록, 밖에서 고친 파일 다시 읽기, 에셋 목록에 재질이 보이는 것.
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/material.hpp"
#include "prism/editor/mesh.hpp"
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
