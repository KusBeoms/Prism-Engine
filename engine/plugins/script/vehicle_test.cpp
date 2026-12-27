// 게임 중 탈것: 서 있기, 가속과 가장 빠르게, 제동 거리, 돌기, 손 브레이크, 턱과 비탈, 공중
#include <cmath>
#include <string>

#include "check.hpp"
#include "fixture.hpp"

namespace {

// 앞은 -z. 4 × 1.8 m, 1200 kg
NodeId car(Fixture& f, prism::DVec3 at, const char* file) {
  char b[900];
  std::snprintf(b, sizeof b,
                R"({"name":"Car","shape":"empty","select":false,"components":{"transform":{"position":[%g,%g,%g]},"body":{"type":"dynamic","mass":1200},"collider":{"shape":"box","size":[1.8,0.6,4],"center":[0,0.6,0]},"vehicle":{},"script":{"file":"%s"}}})",
                at.x, at.y, at.z, file);
  const NodeId id = f.make(b);
  for (int i = 0; i < 4; ++i) {
    std::snprintf(b, sizeof b,
                  R"({"name":"Wheel","shape":"cylinder","select":false,"parent":%llu,"components":{"transform":{"position":[%g,0.35,%g],"rotation":[0,0,90],"scale":[0.7,0.25,0.7]},"wheel":{"steer":%s,"handbrake":%s}}})",
                  static_cast<unsigned long long>(id), i % 2 ? 0.8 : -0.8, i < 2 ? -1.3 : 1.3, i < 2 ? "true" : "false", i < 2 ? "false" : "true");
    f.make(b);
  }
  return id;
}
NodeId slab(Fixture& f, prism::DVec3 at, prism::DVec3 size, double pitch = 0) {
  char b[512];
  std::snprintf(b, sizeof b, R"({"name":"Road","shape":"box","select":false,"components":{"transform":{"position":[%g,%g,%g],"rotation":[%g,0,0],"scale":[%g,%g,%g]},"body":{"type":"static"},"collider":{}}})",
                at.x, at.y, at.z, pitch, size.x, size.y, size.z);
  return f.make(b);
}

}  // namespace

TEST_CASE("탈것: 제자리에 서고, 달리고, 서고, 돈다") {
  Fixture f;
  f.file("car.ts", R"TS(export default class extends Script {
  async start() {
    const car = this.node.vehicle;
    ui.set('wheels', car.wheels.length);
    await wait(2);
    ui.set('rest', [this.node.worldPosition.y, car.speed, car.wheels.reduce((s, w) => s + w.load, 0)]);
    car.drive({throttle: 1});
    await wait(1);
    ui.set('second', car.speed);
    await wait(11);
    ui.set('top', [car.speed, this.node.worldPosition.x]);
    const z = this.node.worldPosition.z, v = car.speed;
    car.drive({brake: 1});
    while (car.speed > 0.2) await wait(0.02);
    ui.set('stop', [z - this.node.worldPosition.z, v * v / 20]);
    car.drive({throttle: -1});
    await wait(3);
    ui.set('back', car.speed);
    car.drive({throttle: 0, brake: 1});
    await wait(2);
    const yaw = this.node.forward;
    car.drive({throttle: 0.4, steer: 1});
    await wait(1.5);
    ui.set('turn', [yaw.x, this.node.forward.x, this.node.up ? this.node.up.y : 1]);
    let slip = 0;
    for (let i = 0; i < 60; ++i) { car.drive({throttle: 0.5, steer: 1, handbrake: 1}); await wait(0.017); slip = Math.max(slip, ...car.wheels.map((w) => w.slip)); }
    ui.set('slip', slip);
    car.drive({brake: 1});
    await wait(4);
    ui.set('end', [car.speed, this.node.worldPosition.y]);
  }
})TS");
  slab(f, {0, 199.5, -400}, {200, 1, 1200});
  const NodeId id = car(f, {0, 200, 100}, "car.ts");
  f.play();
  for (int i = 0; i < 60 * 45 && f.state("end").is_null(); ++i) f.frames(1);
  CHECK_EQ(f.errors(), std::string());
  std::printf("  탈것: 1초 뒤 %.1f m/s, 13초 뒤 %.1f m/s, 제동 %.1f m (이론 %.1f m), 손 브레이크 미끄러짐 %.1f m/s\n", f.state("second").as_num(), f.state("top")[0].as_num(),
              f.state("stop")[0].as_num(), f.state("stop")[1].as_num(), f.state("slip").as_num());
  CHECK_EQ(int(f.state("wheels").as_num()), 4);
  CHECK(near(f.state("rest")[0].as_num(), 200, 0.02));
  CHECK(near(f.state("rest")[1].as_num(), 0, 0.02));
  CHECK(near(f.state("rest")[2].as_num(), 1200 * 9.81, 400));
  CHECK(near(f.state("second").as_num(), 6, 0.7));
  CHECK(f.state("top")[0].as_num() > 30);
  CHECK(f.state("top")[0].as_num() < 39);
  CHECK(near(f.state("top")[1].as_num(), 0, 0.5));  // 곧게
  CHECK(near(f.state("stop")[0].as_num(), f.state("stop")[1].as_num(), f.state("stop")[1].as_num() * 0.15));
  CHECK(f.state("back").as_num() < -5);
  CHECK(f.state("turn")[1].as_num() > 0.3);  // 오른쪽으로
  CHECK(f.state("slip").as_num() > 1);
  CHECK(near(f.state("end")[0].as_num(), 0, 0.1));
  CHECK(near(f.state("end")[1].as_num(), 200, 0.03));
  f.run("play.stop", R"({"keep":"none"})");
  CHECK(near(f.pos(id, 2), 100, 1e-9));
}

TEST_CASE("탈것: 비탈에 세워 두면 안 밀리고, 턱을 넘고, 뛰어내려도 다시 선다") {
  Fixture f;
  f.file("hill.ts", R"TS(export default class extends Script {
  async start() {
    const car = this.node.vehicle;
    car.drive({brake: 1});
    await wait(1.5);
    const p = this.node.worldPosition.clone();
    await wait(3);
    ui.set('slide', this.node.worldPosition.distance(p));
    ui.set('done', 1);
  }
})TS");
  f.file("jump.ts", R"TS(export default class extends Script {
  async start() {
    const car = this.node.vehicle;
    let air = 0, low = 1e9;
    car.drive({throttle: 1});
    for (let i = 0; i < 60 * 13; ++i) {
      await wait(0.016);
      if (!car.grounded) ++air;
      if (this.node.worldPosition.z < 0) car.drive({brake: 0.6});
      low = Math.min(low, this.node.worldPosition.y);
    }
    ui.set('jump', [air, this.node.worldPosition.y, low, Math.abs(car.speed), this.node.rotation.x, this.node.rotation.z]);
  }
})TS");
  slab(f, {-50, 210, 0}, {10, 1, 40}, 15);
  car(f, {-50, 210.52, 0}, "hill.ts");
  f.run("scene.set", ("{\"ids\":[" + std::to_string(f.ed.scene().roots().back()) + "],\"component\":\"transform\",\"key\":\"rotation\",\"value\":[15,0,0]}").c_str());
  slab(f, {0, 199.5, 60}, {20, 1, 120});    // 높은 길: 턱을 넘은 뒤 2 m 아래로
  slab(f, {0, 200.05, 60}, {20, 0.1, 1});   // 10 cm 턱
  slab(f, {0, 197.5, -100}, {60, 1, 200});
  car(f, {0, 200, 90}, "jump.ts");
  f.play();
  for (int i = 0; i < 60 * 16 && f.state("jump").is_null(); ++i) f.frames(1);
  CHECK_EQ(f.errors(), std::string());
  std::printf("  비탈 15도에서 3초 동안 %.3f m, 공중 %.0f 프레임\n", f.state("slide").as_num(), f.state("jump")[0].as_num());
  CHECK(f.state("slide").as_num() < 0.05);
  CHECK(f.state("jump")[0].as_num() > 10);
  CHECK(near(f.state("jump")[1].as_num(), 198, 0.05));
  CHECK(f.state("jump")[2].as_num() > 197.7);  // 바닥을 뚫지 않는다
  CHECK(f.state("jump")[3].as_num() < 0.2);
  CHECK(near(f.state("jump")[4].as_num(), 0, 2));
  CHECK(near(f.state("jump")[5].as_num(), 0, 2));
}
