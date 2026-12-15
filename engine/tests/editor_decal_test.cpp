// 데칼 (204): 낙서·얼룩·도로 표시를 표면에 놓기.
// 상자 안 표면 자르기(넓이·그림 좌표·띄움), 기운 면 거르기, 바깥 표면(땅) 쓰기, 숨긴 노드·다른 데칼 빼기,
// decal.place 명령(광선이 맞은 메시 윗면·옆면, 땅, 되돌리기), 재질 쓰는 곳·찾기.
#include <chrono>
#include <cmath>
#include <filesystem>
#include <string>

#include "check.hpp"
#include "prism/editor/decal.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/material.hpp"
#include "prism/kernel/kernel.hpp"

using prism::DVec3;
using prism::Kernel;
using prism::editor::DecalVertex;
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

std::string q(const std::string& s) { return "\"" + s + "\""; }
std::string n(NodeId id) { return std::to_string(id); }

struct Fx {
  Kernel kernel;
  Editor ed{kernel};
  fs::path dir;
  std::string last_error;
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
  NodeId create(const std::string& args) { return NodeId(run("scene.create", args)["id"].as_num()); }
  // 데칼 노드: 자리, 크기, 회전
  NodeId decal(DVec3 p, double w, double h, const std::string& extra = "") {
    char buf[400];
    std::snprintf(buf, sizeof buf,
                  R"({"shape":"decal","components":{"transform":{"position":[%g,%g,%g]},"decal":{"size":[%g,%g]%s}}})", p.x,
                  p.y, p.z, w, h, extra.c_str());
    return create(buf);
  }
};

double area(const std::vector<DecalVertex>& v) {
  double a = 0;
  for (size_t i = 0; i + 2 < v.size(); i += 3)
    a += xf::length(xf::cross(v[i + 1].position - v[i].position, v[i + 2].position - v[i].position)) / 2;
  return a;
}

}  // namespace

TEST_CASE("데칼: 상자 윗면에 붙인 조각 — 넓이, 그림 좌표 0..1, 표면에서 조금 띄움") {
  Fx f("decal_top");
  // 2×1×2 상자: 윗면 y=0.5
  f.create(R"({"shape":"box","components":{"mesh":{"size":[2,1,2]}}})");
  const NodeId d = f.decal({0, 0.5, 0}, 1, 1);
  CHECK(f.last_error.empty());
  const auto v = prism::editor::decal_surface(f.ed.scene(), d);
  CHECK(!v.empty() && v.size() % 3 == 0);
  CHECK(std::fabs(area(v) - 1.0) < 1e-6);
  float umin = 1, umax = 0, vmin = 1, vmax = 0;
  for (const DecalVertex& x : v) {
    CHECK(x.position.y > 0.5 && x.position.y < 0.51);  // 띄움
    CHECK(std::fabs(x.normal.y - 1) < 1e-9);
    umin = std::min(umin, x.uv[0]);
    umax = std::max(umax, x.uv[0]);
    vmin = std::min(vmin, x.uv[1]);
    vmax = std::max(vmax, x.uv[1]);
    // 그림 좌표는 데칼 안 x·z
    CHECK(std::fabs(x.uv[0] - (x.position.x + 0.5)) < 1e-5);
    CHECK(std::fabs(x.uv[1] - (x.position.z + 0.5)) < 1e-5);
  }
  CHECK(umin < 1e-6 && umax > 1 - 1e-6 && vmin < 1e-6 && vmax > 1 - 1e-6);

  // 크기를 키우면 (회전 없이) 넓이도
  f.run("scene.set", "{\"ids\":[" + n(d) + "],\"component\":\"decal\",\"key\":\"size\",\"value\":[1.5,0.5]}");
  CHECK(f.last_error.empty());
  CHECK(std::fabs(area(prism::editor::decal_surface(f.ed.scene(), d)) - 0.75) < 1e-6);
  // 노드 크기도 데칼 상자에 곱한다
  f.run("scene.set", "{\"ids\":[" + n(d) + "],\"component\":\"transform\",\"key\":\"scale\",\"value\":[1,1,2]}");
  CHECK(std::fabs(area(prism::editor::decal_surface(f.ed.scene(), d)) - 1.5) < 1e-6);
}

TEST_CASE("데칼: 모서리에 걸치면 윗면만, 각을 넓히면 옆면도. 밑면·숨긴 노드·다른 데칼은 빼기") {
  Fx f("decal_edge");
  const NodeId box = f.create(R"({"shape":"box","components":{"mesh":{"size":[2,1,2]}}})");
  // 가운데가 x=1 모서리: 윗면 반(x 0.5..1)만, 옆면(+x)은 90도 > 80도라 뺀다
  const NodeId d = f.decal({1, 0.5, 0}, 1, 1);
  CHECK(std::fabs(area(prism::editor::decal_surface(f.ed.scene(), d)) - 0.5) < 1e-6);
  // 100도면 옆면도: x=1, y 0.25..0.5 (상자 위 끝까지), z -0.5..0.5 → 0.25
  f.run("scene.set", "{\"ids\":[" + n(d) + "],\"component\":\"decal\",\"key\":\"angle\",\"value\":100}");
  const auto v = prism::editor::decal_surface(f.ed.scene(), d);
  CHECK(std::fabs(area(v) - 0.75) < 1e-6);
  bool side = false;
  for (const DecalVertex& x : v) side = side || std::fabs(x.normal.x - 1) < 1e-9;
  CHECK(side);

  // 두께가 상자 밑면까지 닿아도 밑면(아래를 봄)은 붙지 않는다
  const NodeId thick = f.decal({0, 0, 0}, 1, 1, R"(,"depth":3)");
  CHECK(std::fabs(area(prism::editor::decal_surface(f.ed.scene(), thick)) - 1.0) < 1e-6);
  // 다른 데칼에는 붙지 않는다 (데칼끼리는 표면이 아니다): 같은 넓이
  CHECK(std::fabs(area(prism::editor::decal_surface(f.ed.scene(), d)) - 0.75) < 1e-6);

  // 숨긴 노드에는 놓지 않는다
  f.run("node.hide", "{\"ids\":[" + n(box) + "]}");
  CHECK(f.last_error.empty());
  CHECK(prism::editor::decal_surface(f.ed.scene(), thick).empty());
}

TEST_CASE("데칼: 바깥 표면(땅)에도 놓고, world가 거짓이면 메시에만") {
  Fx f("decal_world");
  const NodeId d = f.decal({3, 0, 3}, 2, 1);
  // 메시가 없는 자리: 에디터 바깥 표면(도시를 빼면 y=0 평면)
  auto world = prism::editor::editor_decal_world(f.ed, false);
  auto v = prism::editor::decal_surface(f.ed.scene(), d, world);
  CHECK(std::fabs(area(v) - 2.0) < 1e-6);
  for (const DecalVertex& x : v) CHECK(x.position.y > 0 && x.position.y < 0.01 && x.normal.y > 0.99);
  // 땅 높이를 주면 그 높이 (상자 두께 안이어야 한다)
  f.ed.ground_height = [](double, double, double) { return 0.1; };
  v = prism::editor::decal_surface(f.ed.scene(), d, world);
  CHECK(!v.empty() && v[0].position.y > 0.1 && v[0].position.y < 0.11);
  f.ed.ground_height = [](double, double, double) { return 5.0; };  // 상자 밖
  CHECK(prism::editor::decal_surface(f.ed.scene(), d, world).empty());
  f.ed.ground_height = nullptr;
  // world 끄기
  f.run("scene.set", "{\"ids\":[" + n(d) + "],\"component\":\"decal\",\"key\":\"world\",\"value\":false}");
  CHECK(prism::editor::decal_surface(f.ed.scene(), d, world).empty());
  // 감김을 모르는 바깥 삼각형도 위를 보는 쪽으로 친다 (시계 방향으로 줘도)
  f.run("scene.set", "{\"ids\":[" + n(d) + "],\"component\":\"decal\",\"key\":\"world\",\"value\":true}");
  auto cw = [](const xf::Box& b, std::vector<DVec3>& t) {
    t.insert(t.end(), {{b.lo.x, 0, b.lo.z}, {b.hi.x, 0, b.lo.z}, {b.hi.x, 0, b.hi.z}});
  };
  v = prism::editor::decal_surface(f.ed.scene(), d, cw);
  CHECK(std::fabs(area(v) - 1.0) < 1e-6);
  CHECK(!v.empty() && v[0].normal.y > 0.99);
}

TEST_CASE("데칼: decal.place — 메시 윗면·옆면, 땅, 되돌리기, 재질 쓰는 곳과 찾기") {
  Fx f("decal_place");
  const NodeId box = f.create(R"({"shape":"box","components":{"mesh":{"size":[2,1,2]}}})");
  const std::string mat = f.run("material.create", R"({"name":"낙서","base_color":[1,0,1]})").str("id");
  CHECK(f.last_error.empty());

  // 위에서 내려다보는 광선 → 윗면
  Json r = f.run("decal.place", "{\"material\":" + q(mat) +
                                    ",\"origin\":[0.2,5,0.1],\"direction\":[0,-1,0],\"size\":[0.5,0.5]}");
  CHECK(f.last_error.empty());
  const NodeId d = NodeId(r["id"].as_num());
  CHECK(d && NodeId(r["on"].as_num()) == box);
  CHECK(std::fabs(r["position"][1].as_num() - 0.5) < 1e-9);
  const auto* node = f.ed.scene().get(d);
  CHECK(node && node->components["decal"].str("material") == mat);
  CHECK(node->name == "데칼: 낙서");
  CHECK(f.ed.selection().size() == 1 && f.ed.selection()[0] == d);
  const xf::Affine w = prism::editor::node_world(f.ed.scene(), d);
  CHECK(xf::dot(xf::normalize(w.l.col(1)), DVec3{0, 1, 0}) > 0.999);
  CHECK(std::fabs(area(prism::editor::decal_surface(f.ed.scene(), d)) - 0.25) < 1e-6);
  // 고르기 상자는 얇다: 위에서 찍으면 데칼이 먼저
  xf::Ray down{{0.2, 5, 0.1}, {0, -1, 0}};
  CHECK(prism::editor::pick(f.ed.scene(), down).id == d);

  // 옆에서 → +x 옆면, 데칼 위(+y)가 면 법선
  r = f.run("decal.place", R"({"origin":[5,0,0],"direction":[-1,0,0],"size":[0.4,0.4]})");
  CHECK(f.last_error.empty());
  const NodeId side = NodeId(r["id"].as_num());
  CHECK(std::fabs(r["normal"][0].as_num() - 1) < 1e-9);
  const xf::Affine ws = prism::editor::node_world(f.ed.scene(), side);
  CHECK(xf::dot(xf::normalize(ws.l.col(1)), DVec3{1, 0, 0}) > 0.999);
  // 그림 위쪽(-z)은 광선이 가는 쪽을 면에 눕힌 것 (옆면이면 위로 세운다)
  const auto vs = prism::editor::decal_surface(f.ed.scene(), side);
  CHECK(std::fabs(area(vs) - 0.16) < 1e-6);
  for (const DecalVertex& x : vs) CHECK(x.position.x > 1 && x.position.x < 1.01);

  // 아무것도 없는 곳 → 땅 (y=0)
  r = f.run("decal.place", R"({"origin":[10,3,10],"direction":[0,-1,0]})");
  CHECK(f.last_error.empty());
  CHECK(NodeId(r["on"].as_num()) == 0 && std::fabs(r["position"][1].as_num()) < 1e-9);
  // 위를 보는 광선: 놓을 곳이 없다
  f.run("decal.place", R"({"origin":[10,3,10],"direction":[0,1,0]})");
  CHECK(!f.last_error.empty());
  // 자리와 법선을 바로 주기
  r = f.run("decal.place", R"({"position":[0,0,5],"normal":[0,0,2],"name":"표지"})");
  CHECK(f.last_error.empty());
  CHECK(f.ed.scene().get(NodeId(r["id"].as_num()))->name == "표지");
  // 없는 재질
  f.run("decal.place", R"({"material":"0123456789abcdef0123456789abcdef","position":[0,0,0]})");
  CHECK(!f.last_error.empty());

  // 되돌리기: 마지막 데칼이 없어진다
  const NodeId last = NodeId(r["id"].as_num());
  f.run("edit.undo");
  CHECK(!f.ed.scene().get(last));

  // 재질 쓰는 노드 수에 데칼도 든다, 찾기
  CHECK(f.run("material.get", "{\"id\":" + q(mat) + "}").num("nodes", 0) == 1);
  Json found = f.run("scene.find", R"({"query":"t:데칼"})");
  CHECK(found.num("count", 0) == 3);
  found = f.run("scene.find", R"({"query":"mat:낙서"})");
  CHECK(found.num("count", 0) == 1 && NodeId(found["nodes"][0]["id"].as_num()) == d);
}
