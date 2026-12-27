// 게임 중 길 찾기, 에이전트, 행동 도구. 표본 도시와 겹치지 않게 높은 곳(y 200)의 발판 위에서 본다. 빈 노드의 원점은 발에서 0.15 m 위다.
#include <algorithm>
#include <chrono>
#include <vector>

#include "check.hpp"
#include "fixture.hpp"

namespace {

NodeId solid(Fixture& f, const char* name, prism::DVec3 at, prism::DVec3 size) {
  char b[512];
  std::snprintf(b, sizeof b,
                R"({"name":"%s","shape":"box","select":false,"components":{"transform":{"position":[%g,%g,%g],"scale":[%g,%g,%g]},"body":{"type":"static"},"collider":{}}})",
                name, at.x, at.y, at.z, size.x, size.y, size.z);
  return f.make(b);
}
NodeId walker(Fixture& f, const char* name, prism::DVec3 at, const char* file, const char* more = "") {
  char b[512];
  std::snprintf(b, sizeof b, R"({"name":"%s","shape":"empty","select":false,"components":{"transform":{"position":[%g,%g,%g]},"script":{"file":"%s"}%s}})", name, at.x, at.y, at.z, file, more);
  return f.make(b);
}
double ms_since(std::chrono::steady_clock::time_point t) { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count(); }

}  // namespace

TEST_CASE("에이전트: 발판 위에서 벽을 돌아가고, 못 가면 알리고, 다시 보내면 앞의 것은 거짓") {
  Fixture f;
  f.file("a.ts", R"TS(export default class extends Script {
  start() { this.a = this.node.agent(); ui.set('speed', this.a.radius); this.go(); }
  async go() {
    ui.set('first', 'wait');
    const old = this.a.goTo([0, 200, 0]);
    const next = this.a.goTo([8, 200, 0]);
    ui.set('first', await old);
    ui.set('second', await next);
    ui.set('state', this.a.state);
    ui.set('third', await this.a.goTo([60, 200, 0]));
    ui.set('path', await nav.path([-8, 200, 0], [60, 200, 0]));
    ui.set('near', (await nav.path([-8, 200, 0], [60, 200, 0], {partial: true})).length > 1);
    ui.set('points', (await nav.path([-8, 200, 0], [8, 200, 0])).length);
    ui.set('clear', [nav.clear([-8, 200, 0], [8, 200, 0]), nav.clear([-8, 200, 0], [-8, 200, 6])]);
    ui.set('random', nav.random([-8, 200, 0], 3).distance(new Vec3(-8, 200, 0)) < 4);
    // 발판은 24 m인데 넓게 골라도, 벽 위(202)나 저 아래 땅이 아니라 늘 갈 수 있는 자리다
    let ok = 0;
    const spots = new Set();
    for (let i = 0; i < 40; ++i) { const p = nav.random([-8, 200, 0], 30); if (p && Math.abs(p.y - 200) < 0.1 && Math.abs(p.x) < 12 && Math.abs(p.z) < 12) ++ok; spots.add(Math.round(p.x) + ',' + Math.round(p.z)); }
    ui.set('randoms', [ok, spots.size]);
    ui.set('nearest', nav.nearest([0, 200, 0], 3));
    try { this.a.goTo([NaN, 0, 0]); } catch (e) { ui.set('bad', e.message); }
  }
})TS");
  solid(f, "Floor", {0, 199.5, 0}, {24, 1, 24});
  solid(f, "Wall", {0, 201, 0}, {1, 2, 14});
  const NodeId a = walker(f, "A", {-8, 200, 0}, "a.ts", R"(,"agent":{"speed":5,"radius":0.4})");
  f.play();
  double wide = 0;
  int frames = 0;
  for (; frames < 1500 && f.state("bad").is_null(); ++frames) {
    f.frames(1);
    const double x = f.pos(a, 0), z = f.pos(a, 2);
    if (std::abs(x) < 0.5) wide = std::max(wide, std::abs(z));
    CHECK(std::hypot(std::max(0.0, std::abs(x) - 0.5), std::max(0.0, std::abs(z) - 7)) > 0.38);  // 벽을 뚫지 않는다
    if (!near(f.pos(a, 1), 200.15, 0.05)) { std::printf("  떨어짐 %d: %.3f %.3f %.3f\n", frames, x, f.pos(a, 1), z); CHECK(false); break; }
  }
  CHECK_EQ(f.errors(), std::string());
  CHECK(wide > 7.3);
  CHECK(near(f.state("speed").as_num(), 0.4, 1e-9));  // 컴포넌트의 값
  CHECK_EQ(f.state("first").as_bool(), false);
  CHECK_EQ(f.state("second").as_bool(), true);
  CHECK_EQ(f.text("state") == "arrived", true);
  CHECK_EQ(f.state("third").as_bool(), false);
  CHECK(f.state("path").is_null());
  CHECK_EQ(f.state("near").as_bool(), true);
  CHECK(f.state("points").as_num() >= 3);
  CHECK_EQ(f.state("clear")[0].as_bool(), false);
  CHECK_EQ(f.state("clear")[1].as_bool(), true);
  CHECK_EQ(f.state("random").as_bool(), true);
  CHECK_EQ(int(f.state("randoms")[0].as_num()), 40);
  CHECK(f.state("randoms")[1].as_num() > 15);
  CHECK(std::abs(f.state("nearest")[0].as_num()) > 0.7);
  CHECK_EQ(f.text("bad").empty(), false);
  // 못 가는 곳으로 보내면 갈 수 있는 데까지 가 있다
  CHECK(f.pos(a, 0) > 11);
}

TEST_CASE("길 찾기: 다리 위와 아래, 경사로, 높은 단은 이어지지 않는다") {
  Fixture f;
  f.file("a.ts", R"TS(export default class extends Script {
  async start() {
    const max = (p) => p && Math.max(...p.map((q) => q.y));
    ui.set('under', max(await nav.path([0, 200, -10], [0, 200, 10])));
    ui.set('over', max(await nav.path([-12, 200, 0], [12, 200, 0])));
    ui.set('up', max(await nav.path([-12, 200, 6], [0, 203, 0])));
    ui.set('block', await nav.path([-12, 200, 6], [12, 202, 10]));
  }
})TS");
  solid(f, "Floor", {0, 199.5, 0}, {30, 1, 30});
  solid(f, "Bridge", {0, 202.9, 0}, {8, 0.2, 3});
  // 경사로 둘 (높이 3, 길이 6)
  f.make(R"({"name":"R1","shape":"box","components":{"transform":{"position":[-6.93,201.4,0],"rotation":[0,0,26.565],"scale":[6.7,0.2,3]},"body":{"type":"static"},"collider":{}}})");
  f.make(R"({"name":"R2","shape":"box","components":{"transform":{"position":[6.93,201.4,0],"rotation":[0,0,-26.565],"scale":[6.7,0.2,3]},"body":{"type":"static"},"collider":{}}})");
  solid(f, "Block", {12, 201, 10}, {4, 2, 4});
  walker(f, "A", {0, 210, 0}, "a.ts");
  f.play();
  f.frames(30);
  CHECK_EQ(f.errors(), std::string());
  CHECK(near(f.state("under").as_num(), 200, 0.1));
  CHECK(f.state("up").as_num() > 202.8);
  CHECK(near(f.state("over").as_num(), 200, 0.1));  // 곧은 길은 경사로에 막혀 옆으로 돈다 (다리 위가 더 멀다)
  CHECK(f.state("block").is_null());
}

TEST_CASE("길 찾기: 벽이 옮겨지면 그 자리만 다시 재고, 가던 에이전트가 길을 바꾼다") {
  Fixture f;
  f.file("a.ts", R"TS(export default class extends Script {
  start() {
    this.a = this.node.agent({speed: 4});
    this.door = scene.find('Door');
    this.send();
    after(0.3, () => { this.door.position = [0, 201, 0]; });      // 문을 닫는다
    after(2.5, () => { this.door.position = [0, 220, 0]; this.a.goTo([8, 200, 0]).then((v) => ui.set('open', v)); });
  }
  async send() { ui.set('closed', await this.a.goTo([8, 200, 0])); }
})TS");
  solid(f, "Floor", {0, 199.5, 0}, {24, 1, 24});
  solid(f, "Left", {0, 201, -6.5}, {1, 2, 11});
  solid(f, "Right", {0, 201, 6.5}, {1, 2, 11});
  solid(f, "Door", {0, 220, 0}, {1, 2, 2});
  const NodeId a = walker(f, "A", {-8, 200, 0}, "a.ts");
  f.play();
  f.frames(120);
  CHECK(f.pos(a, 0) < 0);
  f.frames(400);
  CHECK_EQ(f.errors(), std::string());
  CHECK_EQ(f.state("closed").as_bool(), false);
  CHECK_EQ(f.state("open").as_bool(), true);
  CHECK(near(f.pos(a, 0), 8, 0.4));
}

TEST_CASE("에이전트: 움직이는 것을 따라가고, 없어지면 멈춘다") {
  Fixture f;
  f.file("chaser.ts", R"TS(export default class extends Script {
  start() { this.a = this.node.agent({speed: 5}); this.a.follow(scene.find('Prey'), {reach: 1}); }
  update() {
    const p = scene.find('Prey');
    ui.set('state', this.a.state);
    if (p) ui.set('gap', this.a.feet.distance(p.worldPosition));
    if (game.time > 6 && p) p.destroy();
  }
})TS");
  f.file("prey.ts", R"TS(export default class extends Script {
  update() { const t = game.time * 0.3; this.node.position = [8 * Math.cos(t), 200, 8 * Math.sin(t)]; }
})TS");
  solid(f, "Floor", {0, 199.5, 0}, {24, 1, 24});
  walker(f, "Prey", {8, 200, 0}, "prey.ts");
  const NodeId a = walker(f, "A", {-8, 200, 0}, "chaser.ts");
  f.play();
  f.frames(330);
  CHECK(f.state("gap").as_num() < 2.2);
  f.frames(60);
  CHECK_EQ(f.text("state") == "failed", true);
  const double x = f.pos(a, 0);
  f.frames(30);
  CHECK(near(f.pos(a, 0), x, 0.01));
  CHECK_EQ(f.errors(), std::string());
}

TEST_CASE("캐릭터: 자리를 쓰면 그리로 옮겨지고, 풀에서 꺼내면 준 자리에서 걷는다") {
  Fixture f;
  f.file("e.ts", R"TS(export default class extends Script {
  start() { this.a = this.node.agent({speed: 4}); }
  onTake() { this.a.goTo([9, 200, 0]).then((ok) => ui.set('ok', ok)); }
  onGive() { this.a.stop(); }
})TS");
  f.file("m.ts", R"TS(export default class extends Script {
  async start() {
    this.body = this.node.character();
    await wait(0.02);
    this.node.position = [-9, 200.15, 6];
    await wait(0.2);
    ui.set('moved', this.body.feet);
    const pool = scene.pool(scene.find('E'), {size: 2});
    await wait(0.3);
    const e = pool.take([-9, 200.15, 0]);
    await wait(0.2);
    ui.set('taken', e.worldPosition);
    while (ui.get('ok') == null) await wait(0.02);
    ui.set('done', e.worldPosition);
    e.release();
    await wait(0.02);
    ui.set('again', pool.take([0, 200.15, -6]) !== null);
    await wait(0.2);
    ui.set('height', e.worldPosition.y);
  }
})TS");
  solid(f, "Floor", {0, 199.5, 0}, {24, 1, 24});
  walker(f, "E", {0, 180, 0}, "e.ts");
  walker(f, "M", {0, 200.15, 8}, "m.ts");
  f.play();
  for (int i = 0; i < 900 && f.state("height").is_null(); ++i) f.frames(1);
  CHECK_EQ(f.errors(), std::string());
  CHECK(near(f.state("moved")[0].as_num(), -9, 0.01));
  CHECK(near(f.state("moved")[2].as_num(), 6, 0.01));
  CHECK(near(f.state("moved")[1].as_num(), 200, 0.01));
  CHECK(f.state("taken")[0].as_num() < -8);
  CHECK(near(f.state("taken")[1].as_num(), 200.15, 0.02));
  CHECK_EQ(f.state("ok").as_bool(), true);
  CHECK(near(f.state("done")[0].as_num(), 9, 0.4));
  CHECK_EQ(f.state("again").as_bool(), true);
  CHECK(near(f.state("height").as_num(), 200.15, 0.02));
}

TEST_CASE("에이전트 200명: 서로 비키며 엇갈려 모두 닿는다, 프레임 비용") {
  Fixture f;
  f.file("a.ts", R"TS(export default class extends Script {
  async start() {
    const a = this.node.agent({speed: 4}), p = a.feet;
    if (await a.goTo([-p.x, 200, p.z])) ui.set('done', (ui.get('done') ?? 0) + 1); else ui.set('lost', (ui.get('lost') ?? 0) + 1);
  }
})TS");
  solid(f, "Floor", {0, 199.5, 0}, {80, 1, 60});
  for (int i = 0; i < 6; ++i) solid(f, "Post", {0, 201, -20.0 + i * 8}, {2, 2, 2});
  std::vector<NodeId> all;
  for (int i = 0; i < 200; ++i) all.push_back(walker(f, "A", {(i % 2 ? 1 : -1) * (18.0 + (i / 2) / 20 * 1.5), 200, -19 + (i / 2) % 20 * 2.0}, "a.ts"));
  f.play();
  auto t = std::chrono::steady_clock::now();
  f.frames(1);
  const double first = ms_since(t);
  std::vector<double> cost;
  double close = 1e9;
  for (int i = 0; i < 1500 && f.state("done").is_null() ? true : i < 1500 && f.state("done").as_num() < 200; ++i) {
    t = std::chrono::steady_clock::now();
    f.frames(1);
    cost.push_back(ms_since(t));
    if (i % 15 == 0)
      for (size_t a = 0; a < all.size(); ++a)
        for (size_t b = a + 1; b < all.size(); ++b) close = std::min(close, std::hypot(f.pos(all[a], 0) - f.pos(all[b], 0), f.pos(all[a], 2) - f.pos(all[b], 2)));
  }
  const size_t frames = cost.size();
  std::sort(cost.begin(), cost.end());
  std::printf("  에이전트 200명: 프레임 가운데값 %.2f ms, 95%% %.2f ms, 가장 긴 것 %.2f ms, 첫 프레임 %.1f ms, 모두 닿기까지 %zu 프레임, 가장 가까웠던 둘 %.2f m\n", cost[cost.size() / 2],
              cost[cost.size() * 95 / 100], cost.back(), first, frames, close);
  for (const prism::editor::AgentInfo& a : f.ed.nav_agents())
    if (std::string(a.state) != "arrived") std::printf("  %s (%.2f %.2f %.2f) → (%.2f %.2f) 빠르기 %.2f 길 %zu\n", a.state, a.feet.x, a.feet.y, a.feet.z, a.goal.x, a.goal.z, a.speed, a.path.size());
  CHECK_EQ(f.errors(), std::string());
  CHECK_EQ(f.state("done").as_num(), 200.0);
  CHECK(f.state("lost").is_null());
  CHECK(close > 0.45);  // 반지름 0.35 둘: 조금 스치는 것까지만
}

TEST_CASE("길 찾기: 먼 길도 프레임을 멈추지 않는다") {
  Fixture f;
  f.file("a.ts", R"TS(export default class extends Script {
  start() {
    this.at = 0;
    ui.on('go', () => {
      this.from = game.time;
      nav.path([-120, 200, -120], [120, 200, 120]).then((p) => { ui.set('far', p.length); ui.set('far-time', game.time - this.from); });
      for (let i = 0; i < 20; ++i) nav.path([-120, 200, -120], [-110 + i * 0.5, 200, -118]).then(() => { ui.set('short-time', game.time - this.from); });
    });
    ui.set('ready', nav.nearest([0, 200, 0]) !== null);
  }
})TS");
  f.run("scene.create", R"({"name":"Nav","components":{"navigation":{"use_city":false,"size":256,"center":[0,0]}}})");
  solid(f, "Floor", {0, 199.5, 0}, {250, 1, 250});
  for (int i = 0; i < 20; ++i) solid(f, "Wall", {-95.0 + i * 10, 201, i % 2 ? 8.0 : -8.0}, {1, 2, 234});  // 지그재그
  walker(f, "A", {0, 210, 0}, "a.ts");
  f.play();
  auto t = std::chrono::steady_clock::now();
  f.frames(1);
  const double first = ms_since(t);
  f.run("script.event", R"({"name":"go"})");
  double worst = 0;
  for (int i = 0; i < 240 && f.state("far").is_null(); ++i) {
    t = std::chrono::steady_clock::now();
    f.frames(1);
    worst = std::max(worst, ms_since(t));
  }
  std::printf("  256 m 미로: 칸 만들기 %.0f ms, 먼 길 하나와 짧은 길 20개를 찾는 동안 가장 긴 프레임 %.2f ms, 먼 길 %.2f초 뒤 답, 짧은 길 %.2f초\n", first, worst,
              f.state("far-time").is_null() ? -1 : f.state("far-time").as_num(), f.state("short-time").is_null() ? -1 : f.state("short-time").as_num());
  CHECK_EQ(f.errors(), std::string());
  CHECK(!f.state("far").is_null() && f.state("far").as_num() > 20);
  CHECK(!f.state("short-time").is_null() && f.state("short-time").as_num() < 0.2);
}

TEST_CASE("행동 도구: 상태 기계, 행동 트리, 시야") {
  Fixture f;
  f.file("a.ts", R"TS(export default class extends Script {
  log = [];
  hp = 10;
  start() {
    this.brain = machine({
      idle: {enter() { this.log.push('idle'); }, update() { if (this.brain.time > 0.2) return 'run'; }, exit(to) { this.log.push('->' + to); }},
      run() { return this.hp < 5 ? 'idle' : undefined; },
    }, 'idle');
    after(0.5, () => { this.hp = 1; ui.set('log', this.log); ui.set('state', this.brain.state); try { this.brain.go('no'); } catch (e) { ui.set('bad', e.message); } });
    // 트리: 위급하면 도망(앞이 먼저), 아니면 차례로 두 일
    this.steps = [];
    this.danger = false;
    bt.run(bt.first(
      bt.when(() => this.danger, () => { this.steps.push('flee'); this.danger = false; }),
      bt.all(() => { this.steps.push('a'); }, bt.wait(0.1), async () => { await wait(0.1); this.steps.push('b'); }, bt.not(() => false), bt.any(() => false, () => { this.steps.push('c'); }), bt.wait(100)),
    ));
    after(1, () => { ui.set('steps', [...this.steps]); this.danger = true; });
    after(1.1, () => { ui.set('after', this.steps.slice(3, 5)); });
    let shots = 0;
    bt.run(bt.cooldown(0.5, () => { ++shots; }));
    after(1.2, () => ui.set('shots', shots));
    const t = scene.find('T'), h = scene.find('Hidden');
    ui.set('see', [this.node.sees(t), this.node.sees(t, {range: 3}), this.node.sees(h), this.node.sees(t, {angle: 90}), this.node.sees(scene.find('Back'), {angle: 90}), this.node.sees([0, 200, -4])]);
  }
})TS");
  walker(f, "A", {0, 200, 0}, "a.ts");
  f.make(R"({"name":"T","shape":"box","components":{"transform":{"position":[0,200.5,-6]},"body":{"type":"static"},"collider":{}}})");
  f.make(R"({"name":"Back","shape":"box","components":{"transform":{"position":[0,200.5,6]},"body":{"type":"static"},"collider":{}}})");
  f.make(R"({"name":"Hidden","shape":"empty","position":[10,200.5,0]})");
  solid(f, "Wall", {5, 200.5, 0}, {1, 3, 3});
  f.play();
  f.frames(90);
  CHECK_EQ(f.errors(), std::string());
  CHECK_EQ(f.state("log").stringify(), std::string(R"(["idle","->run"])"));
  CHECK_EQ(f.text("state") == "run", true);
  CHECK_EQ(f.text("bad").empty(), false);
  CHECK_EQ(f.state("steps").stringify(), std::string(R"(["a","b","c"])"));
  CHECK_EQ(f.state("after").stringify(), std::string(R"(["flee","a"])"));
  CHECK_EQ(f.state("shots").as_num(), 3.0);
  CHECK_EQ(f.state("see").stringify(), std::string("[true,false,false,true,false,true]"));
}
