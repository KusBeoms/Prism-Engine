// C1-6 코어: 변형 수학, 노드 모양·고르기(광선), 고르기 넓히기, 변형·피벗·떨어뜨리기 명령.
#include <cmath>
#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/kernel/kernel.hpp"

using prism::DVec3;
using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::NodeId;
namespace xf = prism::xf;

namespace {

bool near(double a, double b, double eps = 1e-6) { return std::abs(a - b) <= eps; }
bool near3(DVec3 a, DVec3 b, double eps = 1e-6) { return near(a.x, b.x, eps) && near(a.y, b.y, eps) && near(a.z, b.z, eps); }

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
  DVec3 vec(NodeId id, const char* comp, const char* key) {
    const Json& v = ed.scene().get(id)->components[comp][key];
    return {v[0].as_num(), v[1].as_num(), v[2].as_num()};
  }
  std::string last_error;
};

std::string ids(std::initializer_list<NodeId> list) {
  std::string s = "[";
  for (NodeId id : list) s += (s.size() > 1 ? "," : "") + std::to_string(id);
  return s + "]";
}

}  // namespace

TEST_CASE("변형 수학: 오일러 왕복, 역행렬, 광선 맞히기") {
  const DVec3 deg{30, -45, 60};
  const xf::M3 r = xf::euler_deg(deg);
  CHECK(near3(xf::to_euler_deg(r), deg, 1e-9));
  const xf::Trs t{{1, 2, 3}, deg, {2, 3, 0.5}};
  const xf::Affine a = t.affine();
  const DVec3 p{0.3, -1.2, 4};
  CHECK(near3(xf::inverse(a).point(a.point(p)), p, 1e-9));
  // 1×1×1 상자에 위에서 쏘면 0.5 높이에서 맞는다
  xf::Box box;
  box.add({-0.5, -0.5, -0.5});
  box.add({0.5, 0.5, 0.5});
  CHECK(near(xf::ray_box({{0, 5, 0}, {0, -1, 0}}, box), 4.5));
  CHECK(xf::ray_box({{3, 5, 0}, {0, -1, 0}}, box) < 0);
  CHECK(near(xf::snap(7.4, 2), 8.0));
}

TEST_CASE("고르기: 광선이 가장 가까운 노드의 겉면을 맞힌다") {
  Fx f;
  const NodeId a = f.make(R"({"name":"앞","shape":"box","position":[0,0,0]})");
  const NodeId b = f.make(R"({"name":"뒤","shape":"sphere","position":[0,0,-5]})");
  auto& sc = f.ed.scene();
  auto h = prism::editor::pick(sc, {{0, 0, 10}, {0, 0, -1}});
  CHECK_EQ(h.id, a);
  CHECK(near(h.point.z, 0.5, 1e-6));
  CHECK(near3(h.normal, {0, 0, 1}, 1e-6));
  h = prism::editor::pick(sc, {{0, 0, 10}, {0, 0, -1}}, [&](const prism::editor::Node& n) { return n.id != a; });
  CHECK_EQ(h.id, b);
  CHECK(h.point.z < -4.4 && h.point.z > -4.6);  // 구 반지름 0.5 (구는 다각형이라 조금 안쪽)
  CHECK_EQ(prism::editor::pick(sc, {{9, 9, 10}, {0, 0, -1}}).id, NodeId(0));
}

TEST_CASE("고르기 넓히기: 모두, 뒤집기, 같은 도형·색·태그") {
  Fx f;
  const NodeId a = f.make(R"({"name":"a","shape":"box"})");
  const NodeId b = f.make(R"({"name":"b","shape":"box","components":{"tag":{"tags":["나무"]}}})");
  const NodeId c = f.make(R"({"name":"c","shape":"sphere","components":{"tag":{"tags":["나무","큰"]}}})");
  f.run("selection.all");
  CHECK_EQ(f.ed.selection().size(), size_t(3));
  f.run("selection.set", "{\"ids\":" + ids({a}) + "}");
  f.run("selection.invert");
  CHECK_EQ(f.ed.selection().size(), size_t(2));
  f.run("selection.similar", "{\"by\":\"mesh\",\"id\":" + std::to_string(a) + "}");
  CHECK_EQ(f.ed.selection().size(), size_t(2));
  CHECK(f.ed.selection()[0] == a && f.ed.selection()[1] == b);
  f.run("selection.set", "{\"ids\":" + ids({b}) + "}");
  f.run("selection.similar", R"({"by":"tag"})");
  CHECK_EQ(f.ed.selection().size(), size_t(2));
  CHECK(f.ed.selection()[1] == c);
  // 고르기는 기록에 남지 않는다
  CHECK_EQ(f.ed.history().size(), size_t(3));
  f.run("selection.set", "{\"ids\":" + ids({a}) + "}");
  f.run("selection.similar", R"({"by":"prefab"})");
  CHECK(!f.last_error.empty());
}

TEST_CASE("변형 바꾸기·기본값으로: 여러 노드를 기록 하나로, 되돌리기") {
  Fx f;
  const NodeId a = f.make(R"({"name":"a"})");
  const NodeId b = f.make(R"({"name":"b"})");
  const size_t before = f.ed.history().size();
  f.run("transform.set", "{\"items\":[{\"id\":" + std::to_string(a) + ",\"position\":[1,2,3],\"rotation\":[0,90,0]},{\"id\":" +
                             std::to_string(b) + ",\"scale\":[2,2,2]}]}");
  CHECK(f.last_error.empty());
  CHECK_EQ(f.ed.history().size(), before + 1);
  CHECK(near3(f.vec(a, "transform", "position"), {1, 2, 3}));
  CHECK(near3(f.vec(b, "transform", "scale"), {2, 2, 2}));
  f.run("transform.set", "{\"items\":[{\"id\":" + std::to_string(a) + ",\"scale\":[0,1,1]}]}");
  CHECK(!f.last_error.empty());
  f.run("transform.reset", "{\"ids\":" + ids({a}) + ",\"parts\":[\"rotation\"]}");
  CHECK(near3(f.vec(a, "transform", "rotation"), {0, 0, 0}));
  CHECK(near3(f.vec(a, "transform", "position"), {1, 2, 3}));
  f.run("edit.undo");
  f.run("edit.undo");
  CHECK(near3(f.vec(a, "transform", "position"), {0, 0, 0}));
  CHECK(near3(f.vec(b, "transform", "scale"), {1, 1, 1}));
}

TEST_CASE("피벗 옮기기: 모양과 자식은 월드에서 제자리") {
  Fx f;
  const NodeId a = f.make(R"({"name":"a","shape":"box","position":[5,0,0]})");
  f.run("transform.set", "{\"items\":[{\"id\":" + std::to_string(a) + ",\"rotation\":[0,0,90],\"scale\":[1,2,1]}]}");
  const NodeId kid = f.make("{\"name\":\"kid\",\"shape\":\"box\",\"parent\":" + std::to_string(a) + ",\"position\":[0,3,0]}");
  auto& sc = f.ed.scene();
  const auto before = prism::editor::node_world_bounds(sc, a);
  const DVec3 kid_before = prism::editor::node_world(sc, kid).t;
  f.run("transform.pivot", "{\"ids\":" + ids({a}) + ",\"mode\":\"bottom\"}");
  CHECK(f.last_error.empty());
  const auto after = prism::editor::node_world_bounds(sc, a);
  CHECK(near3(before.lo, after.lo, 1e-9) && near3(before.hi, after.hi, 1e-9));
  CHECK(near3(prism::editor::node_world(sc, kid).t, kid_before, 1e-9));
  CHECK(near3(f.vec(a, "mesh", "offset"), {0, 0.5, 0}, 1e-9));
  // 회전 90°(z)·크기 2(y): 바닥(-y)은 월드 +x쪽 2만큼
  CHECK(near3(f.vec(a, "transform", "position"), {6, 0, 0}, 1e-9));
  f.ed.cursor = {0, 0, 0};
  f.run("transform.pivot", "{\"ids\":" + ids({a}) + ",\"mode\":\"cursor\"}");
  CHECK(near3(f.vec(a, "transform", "position"), {0, 0, 0}, 1e-9));
  const auto again = prism::editor::node_world_bounds(sc, a);
  CHECK(near3(before.lo, again.lo, 1e-9));
}

TEST_CASE("바닥에 떨어뜨리기: 아래 물체 위, 없으면 땅(y=0)") {
  Fx f;
  const NodeId floor = f.make(R"({"name":"바닥판","shape":"box","position":[0,1,0]})");  // 윗면 y=1.5
  const NodeId a = f.make(R"({"name":"a","shape":"box","position":[0.2,10,0]})");
  const NodeId b = f.make(R"({"name":"b","shape":"sphere","position":[20,7,0]})");
  f.run("transform.drop", "{\"ids\":" + ids({a, b}) + "}");
  CHECK(f.last_error.empty());
  CHECK(near(f.vec(a, "transform", "position").y, 2.0, 1e-6));
  CHECK(near(f.vec(b, "transform", "position").y, 0.5, 1e-6));
  CHECK(near(f.vec(floor, "transform", "position").y, 1.0));
  // 땅 높이 갈고리
  f.ed.ground_height = [](double, double, double) { return -3.0; };
  f.run("transform.drop", "{\"ids\":" + ids({b}) + "}");
  CHECK(near(f.vec(b, "transform", "position").y, -2.5, 1e-6));
  f.run("cursor.set", R"({"position":[1,2,3]})");
  CHECK(near3(f.ed.cursor, {1, 2, 3}));
}

TEST_CASE("거리 재기: 점과 노드 사이, 읽기 전용 MCP에서도 된다") {
  Fx f;
  const NodeId a = f.make(R"({"shape":"box","position":[0,0,0]})");
  const NodeId b = f.make(R"({"shape":"box","position":[3,4,0]})");
  Json r = f.run("measure.distance", "{\"from_id\":" + std::to_string(a) + ",\"to_id\":" + std::to_string(b) + "}");
  CHECK(std::abs(r.num("distance", 0) - 5.0) < 1e-9);
  CHECK(std::abs(r.num("horizontal", 0) - 3.0) < 1e-9);
  r = f.run("measure.distance", "{\"from\":[0,0,0],\"to_id\":" + std::to_string(b) + ",\"at\":\"bottom\"}");
  CHECK(std::abs(r["to"][1].as_num() - 3.5) < 1e-9);  // 1 m 상자의 바닥
  f.run("measure.distance", R"({"from":[0,0,0]})");
  CHECK(!f.last_error.empty());
  f.run("mcp.set", R"({"readonly":true})");
  std::string error;
  f.ed.run("measure.distance", Json::parse(R"({"from":[0,0,0],"to":[0,0,2]})"), "mcp", &error);
  CHECK(error.empty());
  f.ed.run("nav.info", Json::parse("{}"), "mcp", &error);
  CHECK(error.empty());  // 읽는 명령은 읽기 전용 MCP에서도 돈다
}
