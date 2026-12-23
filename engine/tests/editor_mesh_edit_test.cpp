// C1-8: 메시 나누기(덩어리·재질), 면 떼기, 합치기·풀기, 셀·재질로 묶기, 법선 뒤집기, 점·선·면 옮기기.
#include <cmath>
#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/kernel/kernel.hpp"

using prism::DVec3;
using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::MeshAsset;
using prism::editor::MeshData;
using prism::editor::NodeId;
namespace xf = prism::xf;

namespace {

bool near(double a, double b, double eps = 1e-4) { return std::abs(a - b) <= eps; }
bool near3(DVec3 a, DVec3 b, double eps = 1e-4) { return near(a.x, b.x, eps) && near(a.y, b.y, eps) && near(a.z, b.z, eps); }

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
  NodeId make(const std::string& args) { return NodeId(run("scene.create", args)["id"].as_num()); }
  xf::Box box(NodeId id) { return prism::editor::node_world_bounds(ed.scene(), id); }
  const MeshAsset* asset(NodeId id) {
    return prism::editor::mesh_store().resolve(ed.scene().get(id)->components["mesh"].str("asset"));
  }
  std::string last_error;
};

// 떨어진 상자 둘 (x=0, x=3), 재질 둘 (빨강·파랑)
std::string two_boxes_asset() {
  MeshData a = MeshData::from_primitive("box", {1, 0, 0});
  MeshData b = MeshData::from_primitive("box", {0, 0, 1});
  a.materials[0].name = "빨강";
  b.materials[0].name = "파랑";
  xf::Affine shift;
  shift.t = {3, 0, 0};
  a.append(b, shift);
  MeshAsset m;
  m.name = "두 상자";
  m.data = std::move(a);
  return prism::editor::mesh_store().put(std::move(m))->id;
}

std::string ids(std::initializer_list<NodeId> list) {
  std::string s = "[";
  for (NodeId id : list) s += (s.size() > 1 ? "," : "") + std::to_string(id);
  return s + "]";
}

}  // namespace

TEST_CASE("메시 나누기: 떨어진 덩어리마다, 재질마다, 되돌리기") {
  Fx f;
  const std::string asset = two_boxes_asset();
  const NodeId id = f.make(R"({"name":"두 상자","position":[10,0,0],"components":{"mesh":{"asset":")" + asset + R"("}}})");
  CHECK(id != 0);
  const size_t before = f.ed.scene().size();
  Json info = f.run("mesh.info", "{\"id\":" + std::to_string(id) + "}");
  CHECK(info["loose_parts"].as_num() == 2 && info["slots"].as_num() == 2);
  Json r = f.run("mesh.separate", "{\"ids\":" + ids({id}) + "}");
  CHECK(f.last_error.empty());
  CHECK(r["pieces"].as_num() == 2 && r["made"].size() == 1);
  CHECK(f.ed.scene().size() == before + 1);
  const NodeId other = NodeId(r["made"][0].as_num());
  CHECK(near3(f.box(id).lo, {9.5, -0.5, -0.5}) && near3(f.box(id).hi, {10.5, 0.5, 0.5}));
  CHECK(near3(f.box(other).lo, {12.5, -0.5, -0.5}) && near3(f.box(other).hi, {13.5, 0.5, 0.5}));
  // 피벗은 조각의 바닥 가운데
  CHECK(near3(prism::editor::node_world(f.ed.scene(), other).t, {13, -0.5, 0}));
  CHECK(f.asset(other)->data.triangles() == 12);
  // 한 덩어리는 나눌 것이 없다
  f.run("mesh.separate", "{\"ids\":" + ids({other}) + "}");
  CHECK(!f.last_error.empty());
  f.run("edit.undo");
  CHECK(f.ed.scene().size() == before);
  CHECK(f.ed.scene().get(id)->components["mesh"].str("asset") == asset);
  // 재질마다
  r = f.run("mesh.separate", "{\"ids\":" + ids({id}) + ",\"by\":\"material\"}");
  CHECK(f.last_error.empty() && r["pieces"].as_num() == 2);
  const NodeId blue = NodeId(r["made"][0].as_num());
  CHECK(f.ed.scene().get(blue)->name.find("파랑") != std::string::npos);
  CHECK(f.asset(blue)->data.materials.size() == 1 && near(f.asset(blue)->data.materials[0].color[2], 1));
}

TEST_CASE("면 떼어 내기: 고른 삼각형은 새 노드로, 나머지는 남는다") {
  Fx f;
  const NodeId id = f.make(R"({"shape":"box","position":[0,2,0]})");
  Json r = f.run("mesh.detach", "{\"id\":" + std::to_string(id) + ",\"faces\":[0,1]}");
  CHECK(f.last_error.empty());
  const NodeId piece = NodeId(r["id"].as_num());
  CHECK(f.asset(piece)->data.triangles() == 2);
  CHECK(f.asset(id)->data.triangles() == 10);
  // 둘을 합친 상자는 처음 상자 그대로
  xf::Box both = f.box(id);
  both.add(f.box(piece).lo);
  both.add(f.box(piece).hi);
  CHECK(near3(both.lo, {-0.5, 1.5, -0.5}) && near3(both.hi, {0.5, 2.5, 0.5}));
  f.run("mesh.detach", "{\"id\":" + std::to_string(piece) + ",\"faces\":[0,1]}");
  CHECK(!f.last_error.empty());  // 다 고르면 뗄 것이 없다
  f.run("mesh.detach", "{\"id\":" + std::to_string(id) + ",\"faces\":[99]}");
  CHECK(!f.last_error.empty());
}

TEST_CASE("메시 합치기: 재질 슬롯 유지, 옮긴 뒤 풀면 조각도 따라온다") {
  Fx f;
  const NodeId a = f.make(R"({"shape":"box","position":[0,0,0],"components":{"mesh":{"color":[1,0,0]}}})");
  const NodeId b = f.make(R"({"shape":"sphere","position":[3,0,0],"components":{"mesh":{"color":[0,0,1],"size":[2,2,2]}}})");
  const size_t before = f.ed.scene().size();
  Json r = f.run("mesh.merge", "{\"ids\":" + ids({a, b}) + ",\"name\":\"합침\"}");
  CHECK(f.last_error.empty());
  CHECK(r["parts"].as_num() == 2 && r["slots"].as_num() == 2);
  CHECK(f.ed.scene().size() == before - 1);
  const NodeId m = NodeId(r["id"].as_num());
  CHECK(!f.ed.scene().has(a) && !f.ed.scene().has(b));
  CHECK(near3(f.box(m).lo, {-0.5, -1, -1}) && near3(f.box(m).hi, {4, 1, 1}, 1e-3));
  // 합친 것을 옮기고 풀기
  const DVec3 p0 = prism::editor::node_world(f.ed.scene(), m).t;  // 바닥 가운데 (1.75, -1, 0)
  CHECK(near3(p0, {1.75, -1, 0}, 1e-3));
  f.run("scene.set", "{\"ids\":" + ids({m}) + R"(,"component":"transform","key":"position","value":[)" +
                         std::to_string(p0.x + 10) + "," + std::to_string(p0.y) + "," + std::to_string(p0.z) + "]}");
  CHECK(f.last_error.empty());
  r = f.run("mesh.unmerge");
  CHECK(f.last_error.empty() && r["made"].size() == 2);
  const NodeId a2 = NodeId(r["made"][0].as_num()), b2 = NodeId(r["made"][1].as_num());
  CHECK(near3(prism::editor::node_world(f.ed.scene(), a2).t, {10, 0, 0}));
  CHECK(near3(prism::editor::node_world(f.ed.scene(), b2).t, {13, 0, 0}));
  CHECK(f.ed.scene().get(b2)->components["mesh"].str("shape") == "sphere");
  CHECK(near(f.ed.scene().get(b2)->components["mesh"]["color"][2].as_num(), 1));
  CHECK(near(f.ed.scene().get(b2)->components["mesh"]["size"][0].as_num(), 2));
  // 되돌리기 세 번(풀기·옮기기·합치기)이면 원래 둘
  f.run("edit.undo");
  f.run("edit.undo");
  f.run("edit.undo");
  CHECK(f.ed.scene().has(a) && f.ed.scene().has(b));
  // 광원이 섞이면 못 합친다
  const NodeId l = f.make(R"({"shape":"light"})");
  f.run("mesh.merge", "{\"ids\":" + ids({a, l}) + "}");
  CHECK(!f.last_error.empty());
}

TEST_CASE("메시 합치기: 슬롯마다 붙은 재질 에셋이 남는다") {
  Fx f;
  auto box = [&f](int x, const char* mat) {
    return f.make(R"({"shape":"box","position":[)" + std::to_string(x) + R"(,0,0],"components":{"mesh":{"materials":[")" + mat + R"("]}}})");
  };
  const NodeId a = box(0, "brick"), b = box(2, "glass"), c = box(4, "brick"), d = box(6, "");
  Json plan = f.run("mesh.batch", R"({"dry_run":true})");  // 재질 에셋이 다르면 따로 묶는다
  CHECK(f.last_error.empty() && plan["groups"].size() == 1 && plan["groups"][0]["nodes"].as_num() == 2);
  Json r = f.run("mesh.merge", "{\"ids\":" + ids({a, b, c, d}) + "}");
  CHECK(f.last_error.empty());
  const NodeId m = NodeId(r["id"].as_num());
  const Json mats = f.ed.scene().get(m)->components["mesh"]["materials"];
  CHECK(mats.size() == 2 && mats[0].as_str() == "brick" && mats[1].as_str() == "glass");
  const prism::editor::MeshData data = prism::editor::mesh_store().get(f.ed.scene().get(m)->components["mesh"].str("asset"))->data;
  CHECK(data.materials.size() == 3);
  CHECK(data.material_of(0) == 0 && data.material_of(12) == 1 && data.material_of(24) == 0 && data.material_of(36) == 2);
  f.run("mesh.unmerge");
  CHECK(f.last_error.empty() && f.run("mesh.batch", R"({"dry_run":true})")["groups"][0]["nodes"].as_num() == 2);
}

TEST_CASE("셀·재질로 묶기: 그리기 횟수가 줄고, 풀면 돌아온다") {
  Fx f;
  for (int i = 0; i < 4; ++i)
    f.make(R"({"shape":"box","position":[)" + std::to_string(i * 2) + R"(,0,0],"components":{"mesh":{"color":[0.2,0.5,0.2]}}})");
  f.make(R"({"shape":"box","position":[0,0,5],"components":{"mesh":{"color":[0.9,0.1,0.1]}}})");
  Json plan = f.run("mesh.batch", R"({"dry_run":true})");
  CHECK(f.last_error.empty());
  const double before = plan["draw_calls_before"].as_num();
  CHECK(plan["groups"].size() == 1 && plan["groups"][0]["nodes"].as_num() == 4);
  CHECK(plan["draw_calls_after"].as_num() == before - 3);
  const size_t nodes = f.ed.scene().size();
  CHECK(f.ed.scene().size() == nodes);  // 계획만이면 그대로
  Json r = f.run("mesh.batch");
  CHECK(f.last_error.empty());
  CHECK(r["draw_calls_after"].as_num() == before - 3);
  CHECK(f.ed.scene().size() == nodes - 3);
  const NodeId g = NodeId(r["groups"][0]["id"].as_num());
  CHECK(f.ed.scene().get(g)->name.rfind("묶음 ", 0) == 0);
  f.ed.set_selection({g});
  r = f.run("mesh.unmerge");
  CHECK(f.last_error.empty() && r["made"].size() == 4);
  CHECK(f.ed.scene().size() == nodes);
}

TEST_CASE("요소 편집: 점·면 옮기기와 법선 뒤집기") {
  Fx f;
  const NodeId id = f.make(R"({"shape":"box","position":[0,0,0],"components":{"mesh":{"size":[2,2,2]}}})");
  Json el = f.run("mesh.edit.elements", "{\"id\":" + std::to_string(id) + "}");
  CHECK(f.last_error.empty());
  CHECK(el["vertices"].size() == 8 && el["edges"].size() == 18 && el["faces"].size() == 12);
  // 위쪽 점 넷을 1 m 올린다
  std::string top = "[";
  for (size_t i = 0; i < el["vertices"].size(); ++i)
    if (el["vertices"][i][1].as_num() > 0) top += (top.size() > 1 ? "," : "") + std::to_string(i);
  top += "]";
  f.run("mesh.edit.move", "{\"id\":" + std::to_string(id) + R"(,"mode":"vertex","elements":)" + top + R"(,"offset":[0,1,0]})");
  CHECK(f.last_error.empty());
  CHECK(near(f.box(id).hi.y, 2) && near(f.box(id).lo.y, -1));
  // 면 하나(삼각형)를 옆으로: 그 세 점만 움직인다
  f.run("mesh.edit.move", "{\"id\":" + std::to_string(id) + R"(,"mode":"face","elements":[0],"offset":[0,0,5]})");
  CHECK(f.last_error.empty());
  CHECK(f.box(id).hi.z > 4);
  f.run("edit.undo");
  CHECK(near(f.box(id).hi.z, 1));
  f.run("mesh.edit.move", "{\"id\":" + std::to_string(id) + R"(,"mode":"edge","elements":[999],"offset":[0,0,1]})");
  CHECK(!f.last_error.empty());
  // 뒤집기
  const auto n0 = f.asset(id)->data.normals.at(0);
  f.run("mesh.flip", "{\"ids\":" + ids({id}) + "}");
  CHECK(f.last_error.empty());
  const auto n1 = f.asset(id)->data.normals.at(0);
  CHECK(near(n0[0], -n1[0]) && near(n0[1], -n1[1]) && near(n0[2], -n1[2]));
}
