// C5-1 물리 (315–319): 충돌체 맞추기·상태 읽기, 플레이에서 몸체가 돌고 쌓이고, kinematic은 스스로 움직이고,
// 자식 몸체도 월드에서 떨어지며, 멈춘 뒤 버리거나 남긴다.
#include <cmath>
#include <string>

#include "check.hpp"
#include "prism/editor/colliders.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/kernel/kernel.hpp"

using prism::DVec3;
using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::NodeId;

namespace {

struct Fx {
  Kernel kernel;
  Editor ed{kernel};
  Fx() { run("city.new", R"({"from":"empty","size":200})"); }
  Json run(const char* name, const std::string& args = "{}") {
    std::string error;
    Json r = ed.run(name, Json::parse(args), "editor", &error);
    if (!error.empty()) std::fprintf(stderr, "  %s: %s\n", name, error.c_str());
    return r;
  }
  bool fails(const char* name, const std::string& args = "{}") {
    std::string error;
    ed.run(name, Json::parse(args), "editor", &error);
    return !error.empty();
  }
  NodeId make(const std::string& args) { return NodeId(run("scene.create", args)["id"].as_num()); }
  DVec3 pos(NodeId id) { return prism::editor::node_world(ed.scene(), id).t; }
  double bottom(NodeId id) { return prism::editor::node_world_bounds(ed.scene(), id).lo.y; }
};

bool near(double a, double b, double eps) { return std::abs(a - b) <= eps; }
std::string idj(NodeId id) { return std::to_string(id); }

}  // namespace

TEST_CASE("physics: 충돌체를 상자·구·볼록·메시로 맞추고 상태를 읽는다 (315·316·319)") {
  Fx f;
  const NodeId box = f.make(R"({"name":"상자","shape":"box","position":[0,2,0],"components":{"mesh":{"size":[2,1,4]}}})");
  const NodeId cone = f.make(R"({"name":"원뿔","shape":"cone","position":[5,2,0]})");
  const NodeId ball = f.make(R"({"name":"공","shape":"sphere","position":[-5,2,0]})");
  const NodeId empty = f.make(R"({"name":"빈","shape":"empty","position":[0,0,9]})");
  CHECK(box && cone && ball && empty);

  // 저절로: 상자는 감싸는 상자, 구 도형은 구, 몸체가 없는 메시는 static, 빈 노드는 몸체가 아니다
  Json info = f.run("physics.info", "{\"ids\":[" + idj(box) + "," + idj(ball) + "," + idj(empty) + "]}");
  CHECK(info["bodies"].size() == 2);
  CHECK(info["bodies"][0].str("kind") == "static");
  CHECK(info["bodies"][0].str("shape") == "box");
  CHECK(near(info["bodies"][0]["half"][0].as_num(), 1.0, 1e-6));
  CHECK(near(info["bodies"][0]["half"][2].as_num(), 2.0, 1e-6));
  CHECK(!info["bodies"][0].flag("fitted", true));
  CHECK(info["bodies"][1].str("shape") == "sphere");
  CHECK(near(info["bodies"][1].num("radius", 0), 0.5, 0.01));

  // 볼록으로 맞추면 원뿔 껍질 (꼭짓점이 있고 면이 여럿), 메시로 맞추면 삼각형
  Json r = f.run("physics.collider.fit", "{\"ids\":[" + idj(cone) + "],\"shape\":\"convex\"}");
  CHECK(r.num("fitted", 0) == 1);
  CHECK(f.ed.scene().get(cone)->components["collider"].str("shape") == "convex");
  CHECK(f.ed.history().back().label.find("볼록") != std::string::npos);
  info = f.run("physics.info", "{\"ids\":[" + idj(cone) + "]}");
  CHECK(info["bodies"][0].str("shape") == "convex");
  CHECK(info["bodies"][0].num("points", 0) >= 5);
  CHECK(info["bodies"][0].num("faces", 0) >= 6);
  f.run("physics.collider.fit", "{\"ids\":[" + idj(cone) + "],\"shape\":\"mesh\"}");
  info = f.run("physics.info", "{\"ids\":[" + idj(cone) + "]}");
  CHECK(info["bodies"][0].str("shape") == "mesh");
  CHECK(info["bodies"][0].num("triangles", 0) >= 8);
  // 움직이는 몸체가 메시를 고르면 볼록으로
  f.run("scene.set", "{\"ids\":[" + idj(cone) + "],\"component\":\"body\",\"key\":\"type\",\"value\":\"dynamic\"}");
  info = f.run("physics.info", "{\"ids\":[" + idj(cone) + "]}");
  CHECK(info["bodies"][0].str("kind") == "dynamic");
  CHECK(info["bodies"][0].str("shape") == "convex");
  CHECK(info["bodies"][0].str("asked_shape") == "mesh");
  // 노드 크기를 곱한다: 상자를 두 배로 키우면 반 크기도 두 배
  f.run("scene.set", "{\"ids\":[" + idj(box) + "],\"component\":\"transform\",\"key\":\"scale\",\"value\":[2,2,2]}");
  info = f.run("physics.info", "{\"ids\":[" + idj(box) + "]}");
  CHECK(near(info["bodies"][0]["half"][0].as_num(), 2.0, 1e-6));
  // 빈 노드는 맞출 메시가 없다, 꺼진 충돌체는 몸체가 아니다
  CHECK(f.fails("physics.collider.fit", "{\"ids\":[" + idj(empty) + "],\"shape\":\"convex\"}"));
  f.run("scene.set", "{\"ids\":[" + idj(ball) + "],\"component\":\"collider\",\"key\":\"enabled\",\"value\":false}");
  info = f.run("physics.info", "{\"ids\":[" + idj(ball) + "]}");
  CHECK(info["bodies"].size() == 0);
  // 잘못된 값은 스키마가 막는다
  CHECK(f.fails("scene.set", "{\"ids\":[" + idj(box) + "],\"component\":\"body\",\"key\":\"friction\",\"value\":5}"));
  CHECK(f.fails("scene.set", "{\"ids\":[" + idj(box) + "],\"component\":\"collider\",\"key\":\"shape\",\"value\":\"capsule\"}"));
}

TEST_CASE("physics: 기운 상자가 떨어져 면으로 눕고, 상자 위에 상자가 쌓이고, 버리면 처음 자리로 (318)") {
  Fx f;
  f.make(R"({"name":"바닥","shape":"box","position":[0,-0.5,0],"components":{"mesh":{"size":[20,1,20]}}})");
  const NodeId tilt = f.make(
      R"({"name":"기운 상자","shape":"box","components":{"transform":{"position":[-4,2,0],"rotation":[0,0,35]},"body":{"type":"dynamic"}}})");
  const NodeId low = f.make(R"({"name":"아래","shape":"box","position":[3,0.6,0],"components":{"body":{"type":"dynamic","mass":4}}})");
  const NodeId top = f.make(
      R"({"name":"위","shape":"box","position":[3.1,2.2,0],"components":{"body":{"type":"dynamic"},"mesh":{"size":[0.8,0.8,0.8]}}})");
  const DVec3 tilt0 = f.pos(tilt);
  f.run("play.start", R"({"mode":"none","paused":true})");
  Json s = f.run("play.step", R"({"frames":300})");
  CHECK(s.num("bodies", 0) == 3);
  // 기운 상자: 바닥에 면으로 누워 바닥 위(아래 면 0), 돌림이 90도의 배수
  CHECK(near(f.bottom(tilt), 0.0, 0.03));
  const double rz = prism::editor::node_transform(*f.ed.scene().get(tilt))["rotation"][2].as_num();
  const double off = std::abs(std::remainder(rz, 90.0));
  CHECK(off < 2.0);
  // 쌓기: 위 상자는 아래 상자 위 (1 + 0.4)
  CHECK(near(f.pos(top).y, 1.4, 0.04));
  CHECK(near(f.pos(top).x, 3.1, 0.1));
  CHECK(near(f.pos(low).y, 0.5, 0.03));
  Json info = f.run("physics.info");
  CHECK(info.flag("playing", false));
  CHECK(info.num("dynamic", 0) == 3);
  CHECK(info.num("static", 0) >= 1);
  CHECK(info.num("sleeping", 0) + info.num("awake", 0) == 3);
  f.run("play.step", R"({"frames":120})");
  info = f.run("physics.info");
  CHECK(info.num("sleeping", 0) == 3);  // 오래 멈추면 잔다
  Json ch = f.run("play.changes");
  CHECK(ch.num("count", 0) == 3);
  f.run("play.stop", R"({"keep":"none"})");
  CHECK(near(f.pos(tilt).y, tilt0.y, 1e-9));
  CHECK(near(prism::editor::node_transform(*f.ed.scene().get(tilt))["rotation"][2].as_num(), 35.0, 1e-9));
  // 남기기: 되돌리기 한 번에 풀린다
  f.run("play.start", R"({"mode":"none"})");
  f.run("play.step", R"({"frames":240})");
  f.run("play.stop", R"({"keep":"all"})");
  CHECK(near(f.bottom(tilt), 0.0, 0.03));
  CHECK(f.ed.undo());
  CHECK(near(f.pos(tilt).y, tilt0.y, 1e-9));
}

TEST_CASE("physics: kinematic은 처음 속도로 움직이며 dynamic을 밀고, 자식 몸체는 월드에서 떨어진다 (319)") {
  Fx f;
  f.make(R"({"name":"바닥","shape":"box","position":[0,-0.5,0],"components":{"mesh":{"size":[40,1,40]}}})");
  const NodeId pusher = f.make(
      R"({"name":"미는 판","shape":"box","position":[-6,0.6,0],"components":{"body":{"type":"kinematic","velocity":[2,0,0]},"mesh":{"size":[0.5,1.2,3]}}})");
  const NodeId pushed = f.make(R"({"name":"밀리는 상자","shape":"box","position":[-3,0.5,0],"components":{"body":{"type":"dynamic","friction":0.3}}})");
  const NodeId parent = f.make(R"({"name":"부모","shape":"empty","position":[10,3,0]})");
  const NodeId child = f.make("{\"name\":\"자식\",\"shape\":\"sphere\",\"parent\":" + idj(parent) +
                              ",\"position\":[1,0,0],\"components\":{\"body\":{\"type\":\"dynamic\"}}}");
  CHECK(near(f.pos(child).x, 11.0, 1e-9));
  CHECK(near(f.pos(child).y, 3.0, 1e-9));
  f.run("play.start", R"({"mode":"none","paused":true})");
  f.run("play.step", R"({"frames":180})");  // 3초
  // 판은 6 m 갔다 (중력도 받지 않는다)
  CHECK(near(f.pos(pusher).x, 0.0, 0.05));
  CHECK(near(f.pos(pusher).y, 0.6, 1e-6));
  // 상자는 판 앞에서 밀렸다 (판 앞면 0.25 + 상자 반 0.5)
  CHECK(f.pos(pushed).x > 0.5);
  CHECK(near(f.pos(pushed).y, 0.5, 0.05));
  // 자식 구는 땅에 닿았다: 월드 y = 반지름, 부모는 그대로
  CHECK(near(f.pos(child).y, 0.5, 0.05));
  CHECK(near(f.pos(parent).y, 3.0, 1e-9));
  CHECK(near(prism::editor::node_transform(*f.ed.scene().get(child))["position"][1].as_num(), -2.5, 0.05));
  f.run("play.stop", R"({"keep":"none"})");
}

TEST_CASE("physics: 튀기·마찰·무게 값과 충돌체 보이기 설정 (315·319)") {
  Fx f;
  const NodeId bouncy = f.make(
      R"({"name":"튀는 공","shape":"sphere","position":[0,3,0],"components":{"body":{"type":"dynamic","bounce":0.8}}})");
  const NodeId dull = f.make(R"({"name":"안 튀는 공","shape":"sphere","position":[3,3,0],"components":{"body":{"type":"dynamic"}}})");
  f.run("play.start", R"({"mode":"none","paused":true})");
  double peak_b = 0, peak_d = 0;
  bool landed_b = false, landed_d = false;
  for (int i = 0; i < 150; ++i) {
    f.run("play.step");
    const double yb = f.pos(bouncy).y, yd = f.pos(dull).y;
    if (yb < 0.6) landed_b = true;
    if (yd < 0.6) landed_d = true;
    if (landed_b) peak_b = std::max(peak_b, yb);
    if (landed_d) peak_d = std::max(peak_d, yd);
  }
  CHECK(peak_b > 1.5);   // 튀어 올랐다
  CHECK(peak_d < 0.7);   // 그대로 섰다
  f.run("play.stop");
  CHECK(!f.ed.settings().flag("show_colliders", true));
  f.run("settings.set", R"({"show_colliders":true})");
  CHECK(f.ed.settings().flag("show_colliders", false));
  CHECK(f.run("physics.info").flag("show_colliders", false));
}
