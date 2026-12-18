// C5-1 길 찾기·차로·군중 (300–303): 걸을 수 있는 곳·막힘·가파름·차도 칸, 바뀐 타일만 다시 재기,
// 장애물을 돌아가는 길, 차로 끄고 켜기·더하기·지우기와 실행 취소, 군중 돌려 보기·멈추기.
#include <cmath>
#include <cstdio>
#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/kernel/kernel.hpp"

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
  std::string area(double x, double z) {
    return run("nav.area", R"({"x":)" + std::to_string(x) + R"(,"z":)" + std::to_string(z) + "}").str("area");
  }
  NodeId box(double x, double z, double sx, double sy, double sz) {
    return box_at(x, sy / 2, z, sx, sy, sz);
  }
  NodeId box_at(double x, double y, double z, double sx, double sy, double sz) {
    Json r = run("scene.create", R"({"shape":"box","components":{"transform":{"position":[)" + std::to_string(x) + "," +
                                     std::to_string(y) + "," + std::to_string(z) + R"(],"scale":[)" + std::to_string(sx) + "," +
                                     std::to_string(sy) + "," + std::to_string(sz) + "]}}}");
    return NodeId(r.num("id", 0));
  }
};

}  // namespace

TEST_CASE("길 찾기 칸: 걸을 수 있음·막힘·턱·범위 (300)") {
  Fx f;
  Json r = f.run("nav.set", R"({"center":[0,0],"size":64})");
  CHECK(r.num("node", 0) > 0);
  CHECK(r["stats"].num("tiles", 0) == 4);  // 32 m 타일 2×2
  CHECK(f.area(5, 5) == "walk");
  CHECK(f.area(500, 5) == "blocked");      // 범위 밖
  // 높은 상자는 막고 (에이전트 반지름만큼 넓게), 낮은 판은 밟고 지난다
  f.box(10, 10, 4, 3, 4);
  f.box(-10, -10, 4, 0.2, 4);
  f.run("nav.build");
  CHECK(f.area(10, 10) == "blocked");
  CHECK(f.area(12.2, 10) == "blocked");    // 2 + 0.35 안
  CHECK(f.area(13, 10) == "walk");
  CHECK(f.area(-10, -10) == "walk");
  // 공중에 뜬 상자 아래(키보다 높이)는 지나간다
  CHECK(f.box_at(-10, 5, 10, 4, 1, 4) > 0);
  f.run("nav.build");
  CHECK(f.area(-10, 10) == "walk");
  // 설정: 사람이 크면 막힌다
  f.run("nav.set", R"({"agent_height":6})");
  CHECK(f.area(-10, 10) == "blocked");
  // 실행 취소로 설정이 돌아온다
  f.run("edit.undo");
  CHECK(f.area(-10, 10) == "walk");
  Json info = f.run("nav.info");
  CHECK(info["stats"].num("walk_m2", 0) > 3000);
  CHECK(info["stats"].num("blocked_m2", 0) > 10);
}

TEST_CASE("길 찾기: 바뀐 타일만 다시 잰다 (301)") {
  Fx f;
  f.run("nav.set", R"({"center":[0,0],"size":128})");  // 4×4 = 16 타일
  Json all = f.run("nav.build", R"({"all":true})");
  CHECK(all["stats"].num("rebuilt", 0) == 16);
  Json same = f.run("nav.build");
  CHECK(same["stats"].num("rebuilt", -1) == 0);
  // 한 타일 가운데에 상자 하나: 그 타일만
  const NodeId b = f.box(16, 16, 2, 2, 2);
  Json one = f.run("nav.build");
  CHECK(one["stats"].num("rebuilt", 0) == 1);
  CHECK(one["stats"].num("kept", 0) == 15);
  CHECK(f.area(16, 16) == "blocked");
  // 옮기면 원래 타일과 새 타일 둘
  f.run("transform.set", R"({"items":[{"id":)" + std::to_string(b) + R"(,"position":[48,1,16]}]})");
  Json two = f.run("nav.build");
  CHECK(two["stats"].num("rebuilt", 0) == 2);
  CHECK(f.area(16, 16) == "walk");
  CHECK(f.area(48, 16) == "blocked");
  // 도시 도로를 놓으면 걸친 타일만 (도로 칸은 road)
  f.run("city.road.add", R"({"pts":[[-60,-48],[60,-48]],"profile":"2lane"})");
  Json road = f.run("nav.build");
  CHECK(road["stats"].num("rebuilt", 0) > 0);
  CHECK(road["stats"].num("rebuilt", 0) < 16);
  CHECK(f.area(0, -48) == "road");
  CHECK(f.area(0, 40) == "walk");
}

TEST_CASE("길 찾기: 장애물을 돌아가고 막히면 까닭을 알린다 (300)") {
  Fx f;
  f.run("nav.set", R"({"center":[0,0],"size":64})");
  // 가운데 벽 (z −20..20), 위아래로 돌아갈 수 있다
  f.box(0, 0, 1, 3, 40);
  Json p = f.run("nav.path", R"({"from":[-10,0,0],"to":[10,0,0]})");
  CHECK(p["points"].size() >= 3);
  CHECK(p.num("length", 0) > 40);          // 곧은 길은 20 m
  for (const Json& q : p["points"].arr()) CHECK(f.area(q[0].as_num(), q[2].as_num()) != "blocked");
  // 벽을 끝까지 늘이면 길이 없다
  f.box(0, 26, 1, 3, 14);
  f.box(0, -26, 1, 3, 14);
  CHECK(f.fails("nav.path", R"({"from":[-10,0,0],"to":[10,0,0]})"));
  CHECK(f.fails("nav.path", R"({"from":[-10,0],"to":[900,0]})"));
}

TEST_CASE("차로: 도로에서 저절로, 끄고 켜기·더하기·지우기·실행 취소 (302)") {
  Fx f;
  f.run("city.road.add", R"({"pts":[[-90,0],[90,0]],"profile":"2lane"})");
  f.run("city.road.add", R"({"pts":[[0,-90],[0,90]],"profile":"2lane"})");
  f.run("nav.set", R"({"center":[0,0],"size":64})");
  Json lanes = f.run("nav.lanes", R"({"limit":5000})");
  const double total = lanes.num("count", 0);
  CHECK(total >= 4);
  CHECK(lanes.num("automatic", 0) == total);
  const std::string k0 = lanes["edges"][0].str("key");
  CHECK(!k0.empty());
  CHECK(!f.run("nav.lanes.set", R"({"keys":[")" + k0 + R"("],"on":false})").is_null());
  CHECK(f.run("nav.lanes").num("off", 0) == 1);
  CHECK(f.fails("nav.lanes.set", R"({"keys":["nope"],"on":false})"));
  f.run("edit.undo");
  CHECK(f.run("nav.lanes").num("off", -1) == 0);
  f.run("edit.redo");
  CHECK(f.run("nav.lanes").num("off", -1) == 1);
  f.run("nav.lanes.set", R"({"keys":[")" + k0 + R"("],"on":true})");
  CHECK(f.run("nav.lanes").num("off", -1) == 0);
  // 더하기: 새 끝점이면 노드가 생긴다
  Json add = f.run("nav.lanes.add", R"({"a":[10,0,20],"b":[25,0,20],"two_way":true})");
  const std::string ka = add.str("key");
  CHECK(!ka.empty());
  Json near = f.run("nav.lanes", R"({"near":{"x":18,"z":20,"radius":2}})");
  CHECK(near.num("count", 0) == 1);
  if (near["edges"].size() == 1) {
    CHECK(near["edges"][0].flag("added", false));
    CHECK(!near["edges"][0].flag("one_way", true));
  }
  CHECK(f.fails("nav.lanes.add", R"({"a":[1,0,1],"b":[1.1,0,1]})"));
  // 지우기는 더한 것만
  CHECK(f.fails("nav.lanes.remove", R"({"keys":[")" + k0 + R"("]})"));
  CHECK(f.run("nav.lanes.remove", R"({"keys":[")" + ka + R"("]})").num("removed", 0) == 1);
  CHECK(f.run("nav.lanes").num("added", -1) == 0);
  // 되돌리기
  f.run("nav.lanes.add", R"({"a":[10,0,20],"b":[25,0,20]})");
  f.run("nav.lanes.set", R"({"keys":[")" + k0 + R"("],"on":false})");
  f.run("nav.lanes.reset");
  Json after = f.run("nav.lanes");
  CHECK(after.num("off", -1) == 0);
  CHECK(after.num("added", -1) == 0);
}

TEST_CASE("군중·교통 돌려 보기: 사람은 걷고 차는 켜진 차로로, 멈추면 치운다 (303)") {
  Fx f;
  f.run("city.road.add", R"({"pts":[[-90,0],[90,0]],"profile":"2lane"})");
  f.run("city.road.add", R"({"pts":[[0,-90],[0,90]],"profile":"2lane"})");
  f.run("nav.set", R"({"center":[0,0],"size":96})");
  CHECK(f.fails("nav.sim.step"));
  Json s = f.run("nav.sim.start", R"({"people":20,"cars":6,"seed":7})");
  CHECK(s.num("people", 0) == 20);
  CHECK(s.num("cars", 0) == 6);
  Json before = f.run("nav.sim.info", R"({"agents":true})");
  f.run("nav.sim.step", R"({"seconds":3})");
  Json after = f.run("nav.sim.info", R"({"agents":true})");
  CHECK(after.flag("running", false));
  CHECK(std::abs(after.num("time", 0) - 3) < 1e-6);
  CHECK(after.num("mean_car_speed", 0) > 1);
  int moved = 0;
  for (size_t i = 0; i < after["agents"].size(); ++i) {
    const Json& a = before["agents"][i];
    const Json& b = after["agents"][i];
    if (std::hypot(a["pos"][0].as_num() - b["pos"][0].as_num(), a["pos"][2].as_num() - b["pos"][2].as_num()) > 0.5) ++moved;
  }
  CHECK(moved >= 20);
  // 사람은 막힌 칸에 있지 않다
  for (const Json& a : after["agents"].arr())
    if (a.str("kind") == "person") CHECK(f.area(a["pos"][0].as_num(), a["pos"][2].as_num()) != "blocked");
  // 같은 씨앗이면 같다
  f.run("nav.sim.start", R"({"people":20,"cars":6,"seed":7})");
  f.run("nav.sim.step", R"({"seconds":3})");
  Json again = f.run("nav.sim.info", R"({"agents":true})");
  CHECK(again["agents"].stringify() == after["agents"].stringify());
  // 기록에 남지 않는다
  f.run("nav.sim.stop");
  CHECK(!f.run("nav.sim.info").flag("running", true));
  CHECK(f.run("nav.sim.info").num("cars", -1) == 0);
  // 차로를 모두 끄면 차를 놓지 못한다
  Json lanes = f.run("nav.lanes", R"({"limit":5000})");
  std::string keys;
  for (const Json& e : lanes["edges"].arr()) keys += (keys.empty() ? "\"" : ",\"") + e.str("key") + "\"";
  f.run("nav.lanes.set", "{\"keys\":[" + keys + "],\"on\":false}");
  Json none = f.run("nav.sim.start", R"({"people":0,"cars":5})");
  CHECK(none.num("cars", -1) == 0);
}
