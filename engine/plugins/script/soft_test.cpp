// 천과 밧줄: 매달리기, 공·캐릭터·땅에 걸리기, 매고 풀기, 쉬기, 되돌아오기, 걸리는 시간
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>

#include "check.hpp"
#include "fixture.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/soft.hpp"

namespace {
using prism::DVec3;
using prism::editor::SoftPose;
using prism::editor::SoftShape;

DVec3 vertex(const SoftPose& p, size_t i) {
  const auto& q = p.skin.position[i];
  return p.origin + DVec3{q[0], q[1], q[2]};
}
const SoftPose& pose(Fixture& f, NodeId id) { return f.ed.soft_poses().at(id); }
void calm(Fixture& f) { f.run("wind.set", R"({"speed":0,"gust":0})"); }
}  // namespace

TEST_CASE("천: 정점과 면이 맞고 이름으로 되살아난다") {
  for (const SoftShape& s : {SoftShape{false, 2, 3, 0.03, 5, 7}, SoftShape{true, 0.1, 4, 0.05, 1, 9}}) {
    SoftShape back;
    CHECK(prism::editor::parse_soft_shape(prism::editor::soft_shape_name(s), &back));
    CHECK(back == s);
    const prism::editor::Primitive& p = prism::editor::primitive(prism::editor::soft_shape_name(s));
    CHECK_EQ(p.positions.size() % 3, size_t(0));
    size_t wrong = 0;
    for (size_t i = 0; i + 2 < p.positions.size(); i += 3) {  // 면이 도는 쪽과 법선이 같은 쪽
      const DVec3 m = prism::xf::cross(p.positions[i + 1] - p.positions[i], p.positions[i + 2] - p.positions[i]);
      wrong += prism::xf::dot(m, p.normals[i] + p.normals[i + 1] + p.normals[i + 2]) <= 0;
    }
    CHECK_EQ(wrong, size_t(0));
    CHECK(near(p.bounds.lo.y, -s.height, 1e-3) && near(p.bounds.hi.y, 0, 0.01));
  }
  SoftShape bad;
  CHECK(!prism::editor::parse_soft_shape("soft:0,900,3,1,1,1", &bad));
}

TEST_CASE("천: 매달리고, 늘어나지 않고, 공에 걸리고, 끝나면 처음 모습이다") {
  Fixture f;
  calm(f);
  const NodeId flag = f.make(R"({"shape":"cloth","position":[0,105,0],"components":{"cloth":{"width":2,"height":2,"columns":16,"rows":16,"pins":"top"}}})");
  // 네모 천을 눕혀 공 위에 떨어뜨린다
  const NodeId drape = f.make(R"({"shape":"cloth","components":{"transform":{"position":[10,106.5,-1],"rotation":[-90,0,0]},"cloth":{"pins":"none","columns":20,"rows":20}}})");
  f.make(R"({"shape":"sphere","components":{"transform":{"position":[10,105,0],"scale":[1.6,1.6,1.6]},"body":{"type":"static"},"collider":{"shape":"sphere"}}})");
  const std::string before = f.run("scene.node", ("{\"id\":" + std::to_string(drape) + "}").c_str()).stringify();
  f.play();
  f.frames(120);
  CHECK_EQ(f.errors(), std::string());
  double low = 1e9;
  for (size_t i = 0; i < 17 * 17; ++i) low = std::min(low, vertex(pose(f, flag), i).y);
  std::printf("2 m 천이 매달린 길이 %.4f m\n", 105 - low);
  CHECK(near(105 - low, 2, 0.03));
  size_t inside = 0, on = 0;
  for (size_t i = 0; i < 21 * 21; ++i) {
    const double r = prism::xf::length(vertex(pose(f, drape), i) - DVec3{10, 105, 0});
    inside += r < 0.8 - 0.002;
    on += r < 0.86;
  }
  std::printf("공에 닿은 점 %zu, 파고든 점 %zu\n", on, inside);
  CHECK_EQ(inside, size_t(0));
  CHECK(on > 40);
  f.run("play.stop", R"({"keep":"none"})");
  CHECK(f.ed.soft_poses().empty());
  CHECK_EQ(f.run("scene.node", ("{\"id\":" + std::to_string(drape) + "}").c_str()).stringify(), before);
}

TEST_CASE("천: 캐릭터가 지나가면 밀리고, 멈추면 쉰다") {
  Fixture f;
  calm(f);
  const NodeId curtain = f.make(R"({"shape":"cloth","position":[0,2.2,0],"components":{"cloth":{"width":2,"height":2,"damping":2}}})");
  f.file("w.ts", "export default class extends Script { start() { this.body = this.node.character(); } update() { this.body.move(0, ui.get('go') ?? 0); } }");
  f.make(R"({"shape":"empty","position":[0,0.1,2],"components":{"script":{"file":"w.ts"}}})");
  f.play();
  f.frames(400);
  const uint64_t quiet = pose(f, curtain).serial;
  f.frames(30);
  CHECK_EQ(pose(f, curtain).serial, quiet);  // 멈춘 천은 풀지 않는다
  f.run("ui.state.set", R"({"key":"go","value":-2})");
  double back = 0;
  for (int i = 0; i < 70; ++i) {
    f.frames(1);
    for (size_t k = 0; k < 17 * 17; ++k) back = std::min(back, vertex(pose(f, curtain), k).z);
  }
  std::printf("캐릭터가 천을 민 거리 %.2f m\n", -back);
  CHECK(back < -0.4);
  CHECK_EQ(f.errors(), std::string());
}

TEST_CASE("밧줄: 두 끝을 매고, 스크립트가 매고 풀고, 바람을 탄다") {
  Fixture f;
  calm(f);
  f.make(R"({"name":"Hook","shape":"empty","position":[3,105,0]})");
  f.file("r.ts", R"TS(export default class extends Script {
  start() { ui.set('n', this.node.rope.count); ui.set('cloth', this.node.cloth === null); }
  update() {
    const rope = this.node.rope, m = ui.get('mode');
    ui.set('end', rope.end.toArray()); ui.set('mid', rope.point(12).toArray());
    if (!m) return;
    ui.set('mode', null);
    if (m === 'free') rope.free(rope.count - 1);
    if (m === 'pin') rope.pin(rope.count - 1, [0, 104, 2]);
    if (m === 'hook') { rope.pin(rope.count - 1, scene.find('Hook'), [0, -1, 0]); scene.find('Hook').position = [2, 106, 1]; }
    if (m === 'bad') rope.pin(999);
  }
})TS");
  f.make(R"({"shape":"rope","position":[0,105,0],"components":{"rope":{"length":4,"to":"Hook","segments":24},"script":{"file":"r.ts"}}})");
  auto mode = [&](const char* m, int frames) {
    f.run("ui.state.set", (std::string(R"({"key":"mode","value":")") + m + "\"}").c_str());
    f.frames(frames);
  };
  auto at = [&](const char* key, int k) { return f.state(key)[size_t(k)].as_num(); };
  f.play();
  f.frames(900);
  CHECK_EQ(f.state("n").as_num(), 25.0);
  CHECK(f.state("cloth").as_bool());
  CHECK(near(at("end", 0), 3, 1e-6) && near(at("end", 1), 105, 1e-6));
  // 길이 4 m가 3 m 사이에 걸리면 가운데가 1.18 m 처진다 (현수선 1.18)
  std::printf("가운데 처짐 %.3f m\n", 105 - at("mid", 1));
  CHECK(near(105 - at("mid", 1), 1.18, 0.05));
  mode("free", 1500);
  CHECK(near(at("end", 1), 101, 0.05) && near(at("end", 0), 0, 0.3));
  mode("pin", 5);
  CHECK(near(at("end", 1), 104, 1e-6) && near(at("end", 2), 2, 1e-6));
  mode("hook", 5);
  CHECK(near(at("end", 0), 2, 1e-6) && near(at("end", 1), 105, 1e-6) && near(at("end", 2), 1, 1e-6));
  CHECK_EQ(f.errors(), std::string());
  mode("bad", 2);
  CHECK(f.errors().find("맬 수 없는 점") != std::string::npos);
  mode("free", 10);
  f.run("wind.set", R"({"speed":12,"direction":90})");
  f.frames(240);
  CHECK(at("end", 0) > 0.3);
}

TEST_CASE("천: 걸리는 시간") {
  Fixture f;
  f.run("wind.set", R"({"speed":5})");
  for (int i = 0; i < 10; ++i)
    f.make((R"({"shape":"cloth","select":false,"position":[)" + std::to_string(i * 4) + R"(,3,0],"components":{"cloth":{"columns":24,"rows":24}}})").c_str());
  f.play();
  f.frames(20);
  const auto t0 = std::chrono::steady_clock::now();
  f.frames(120);
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 120;
  std::printf("바람 부는 24×24칸 천 10장: 한 단계 %.2f ms\n", ms);
  CHECK(ms < 200);
}
