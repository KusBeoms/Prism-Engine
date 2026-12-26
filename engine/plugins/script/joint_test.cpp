// 게임 중 관절: 씬의 joint 컴포넌트, 스크립트의 node.joint와 physics.join
#include <cmath>

#include "check.hpp"
#include "fixture.hpp"

namespace {

NodeId part(Fixture& f, const char* name, prism::DVec3 at, prism::DVec3 size, const char* type, const char* more = "", NodeId parent = 0) {
  char b[900];
  std::snprintf(b, sizeof b,
                R"({"name":"%s","shape":"box","select":false,"parent":%s,"components":{"transform":{"position":[%g,%g,%g],"scale":[%g,%g,%g]},"body":{"type":"%s"},"collider":{}%s}})",
                name, std::to_string(parent).c_str(), at.x, at.y, at.z, size.x, size.y, size.z, type, more);
  return f.make(b);
}

}  // namespace

TEST_CASE("관절: 문이 기둥에 매여 한계까지 열리고, 모터로 닫히고, 멈추면 처음으로 돌아온다") {
  Fixture f;
  f.file("door.ts", R"TS(export default class extends Script {
  async start() {
    const hinge = scene.find('Hinge').joint;
    ui.set('type', [hinge !== null, this.node.joint === null]);
    this.node.angularVelocity = [0, 200, 0];
    await wait(2);
    ui.set('open', hinge.value);
    hinge.motor(-90, 500);
    await wait(2.5);
    ui.set('closed', hinge.value);
    hinge.free();
    hinge.motor(180, 500);
    await wait(2);
    ui.set('spin', [hinge.speed, hinge.value > 200]);
    hinge.break();
    ui.set('broken', hinge.broken);
    await wait(1.5);
    ui.set('fell', this.node.worldPosition.y);
  }
})TS");
  part(f, "Post", {0, 201, 0}, {0.2, 2, 0.2}, "static");
  part(f, "Floor", {0, 199.5, 0}, {30, 1, 30}, "static");
  const NodeId door = part(f, "Door", {0.7, 201.2, 0}, {1, 1.8, 0.1}, "dynamic", R"(,"script":{"file":"door.ts"})");
  Json r = f.run("physics.joint.connect", ("{\"ids\":[" + std::to_string(door) + "," + std::to_string(uint64_t(door) - 2) + "],\"at\":[0.15,201.2,0]}").c_str());
  const NodeId hinge = NodeId(r.num("id", 0));
  CHECK(hinge > 0);
  f.run("scene.rename", ("{\"id\":" + std::to_string(hinge) + ",\"name\":\"Hinge\"}").c_str());
  for (const char* v : {R"("limited","value":true)", R"("min","value":0)", R"("max","value":80)"})
    f.run("scene.set", (std::string("{\"ids\":[") + std::to_string(hinge) + "],\"component\":\"joint\",\"key\":" + v + "}").c_str());
  const Json before = f.comp(door, "transform");
  f.play();
  f.frames(120 + 150 + 120 + 100);
  CHECK_EQ(f.errors(), std::string());
  CHECK_EQ(f.state("type")[0].as_bool(), true);
  CHECK_EQ(f.state("type")[1].as_bool(), true);
  CHECK(near(f.state("open").as_num(), 80, 2));
  CHECK(near(f.state("closed").as_num(), 0, 2));
  CHECK(near(f.state("spin")[0].as_num(), 180, 5));
  CHECK_EQ(f.state("spin")[1].as_bool(), true);
  CHECK_EQ(f.state("broken").as_bool(), true);
  CHECK(f.state("fell").as_num() < 201);
  const Json info = f.run("physics.info", ("{\"ids\":[" + std::to_string(door) + "]}").c_str());
  CHECK_EQ(info["joints"].size(), size_t(1));
  CHECK_EQ(info["joints"][0].flag("broken", false), true);
  f.run("play.stop", R"({"keep":"none"})");
  CHECK(f.comp(door, "transform") == before);
  f.run("edit.undo");
  f.run("edit.undo");
  f.run("edit.undo");
  f.run("edit.undo");
  f.run("edit.undo");
  CHECK(!f.ed.scene().has(hinge));
}

TEST_CASE("관절: 장치를 복사하면 복사본끼리 이어지고, 스크립트가 이은 것도 월드를 다시 만들 때 그대로다") {
  Fixture f;
  f.file("m.ts", R"TS(export default class extends Script {
  async start() {
    const copy = scene.find('Rig').clone([10, 210, 0]);
    await wait(0.5);
    const bob = copy.children.find((c) => c.name === 'Bob');
    ui.set('bob', bob.worldPosition);
    const a = scene.find('A'), z = scene.find('B');
    const rope = physics.join(a, z, {type: 'spring', stiffness: 400, damping: 20});
    const slide = physics.join(z, null, {type: 'slider', axis: [0, 1, 0], min: -1, max: 1});
    await wait(1);
    scene.create({name: 'x', shape: 'box', position: [50, 210, 50]});   // 월드를 다시 만든다
    await wait(2);
    ui.set('rope', [rope.value, slide.value, z.worldPosition.x]);
    try { physics.join(scene.find('Rig'), null, {typo: 1}); } catch (e) { ui.set('typo', e.message); }
    try { physics.join(a, null, {type: 'nope'}); } catch (e) { ui.set('bad', e.message); }
    slide.remove();
    await wait(0.5);
    ui.set('gone', [z.joint === null, z.worldPosition.y]);
  }
})TS");
  const NodeId rig = f.make(R"({"name":"Rig","shape":"empty","select":false,"components":{"transform":{"position":[0,210,0]}}})");
  part(f, "Anchor", {0, 0, 0}, {0.2, 0.2, 0.2}, "static", "", rig);
  part(f, "Bob", {1, 0, 0}, {0.2, 0.2, 0.2}, "dynamic", R"(,"joint":{"type":"ball","to":"Anchor","anchor":[-5,0,0]})", rig);
  part(f, "A", {20, 208, 0}, {0.4, 0.4, 0.4}, "dynamic");
  part(f, "B", {20, 210, 0}, {0.4, 0.4, 0.4}, "dynamic");
  f.make(R"({"name":"M","shape":"empty","select":false,"components":{"script":{"file":"m.ts"}}})");
  f.play();
  f.frames(300);
  CHECK_EQ(f.errors(), std::string());
  const double dx = f.state("bob")[0].as_num() - 10, dy = f.state("bob")[1].as_num() - 210;
  CHECK(near(std::hypot(dx, dy), 1, 0.02));  // 복사본의 추는 복사본의 못에 매여 돈다
  CHECK(dy < -0.3);
  CHECK(near(f.state("rope")[0].as_num(), 2 + 9.81 / 400, 0.02));
  CHECK(near(f.state("rope")[1].as_num(), -1, 0.02));
  CHECK(near(f.state("rope")[2].as_num(), 20, 0.02));
  CHECK_EQ(f.text("typo").empty(), false);
  CHECK_EQ(f.text("bad").empty(), false);
  CHECK_EQ(f.state("gone")[0].as_bool(), true);
  CHECK(f.state("gone")[1].as_num() < 208.5);
}
