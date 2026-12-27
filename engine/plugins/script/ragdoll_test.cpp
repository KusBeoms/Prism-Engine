// 게임 중 래그돌: 쓰러지기, 관절 한계, 멈춤, 캐릭터 자리로 돌아오며 애니메이션으로 스미기, 되풀이, 치우기
#include <chrono>
#include <cmath>
#include <map>
#include <string>

#include "check.hpp"
#include "fixture.hpp"

namespace {

// 뼈마다 상자를 단 사람 (키 1.8 m 남짓). 애니메이터는 팔을 드는 클립 하나
NodeId person(Fixture& f, prism::DVec3 at, const char* file) {
  char b[700];
  std::snprintf(b, sizeof b, R"({"name":"Man","shape":"empty","select":false,"components":{"transform":{"position":[%g,%g,%g]},"script":{"file":"%s"}}})", at.x, at.y, at.z, file);
  const NodeId top = f.make(b);
  std::snprintf(b, sizeof b, R"({"name":"Model","shape":"empty","select":false,"parent":%llu})", static_cast<unsigned long long>(top));
  const NodeId model = f.make(b);
  struct Bone {
    const char *name, *up;
    prism::DVec3 at, mid, size;
  };
  const Bone bones[] = {
      {"Hips", "", {0, 1, 0}, {0, 0.05, 0}, {0.34, 0.24, 0.22}},      {"Chest", "Hips", {0, 0.2, 0}, {0, 0.2, 0}, {0.4, 0.38, 0.24}},
      {"Head", "Chest", {0, 0.45, 0}, {0, 0.12, 0}, {0.2, 0.26, 0.22}}, {"ArmL", "Chest", {-0.24, 0.34, 0}, {0, -0.15, 0}, {0.1, 0.28, 0.1}},
      {"HandL", "ArmL", {0, -0.3, 0}, {0, -0.15, 0}, {0.09, 0.28, 0.09}}, {"ArmR", "Chest", {0.24, 0.34, 0}, {0, -0.15, 0}, {0.1, 0.28, 0.1}},
      {"HandR", "ArmR", {0, -0.3, 0}, {0, -0.15, 0}, {0.09, 0.28, 0.09}}, {"LegL", "Hips", {-0.1, -0.08, 0}, {0, -0.22, 0}, {0.15, 0.42, 0.15}},
      {"FootL", "LegL", {0, -0.45, 0}, {0, -0.22, 0}, {0.12, 0.44, 0.12}}, {"LegR", "Hips", {0.1, -0.08, 0}, {0, -0.22, 0}, {0.15, 0.42, 0.15}},
      {"FootR", "LegR", {0, -0.45, 0}, {0, -0.22, 0}, {0.12, 0.44, 0.12}}, {"Finger", "HandR", {0, -0.3, 0}, {0, -0.02, 0}, {0.02, 0.05, 0.02}}};
  std::map<std::string, NodeId> of{{"", model}};
  std::map<std::string, std::string> path{{"", ""}};
  Json rest = Json::object();
  for (const Bone& k : bones) {
    std::snprintf(b, sizeof b, R"({"name":"%s","shape":"empty","select":false,"parent":%llu,"components":{"transform":{"position":[%g,%g,%g]}}})", k.name,
                  static_cast<unsigned long long>(of[k.up]), k.at.x, k.at.y, k.at.z);
    of[k.name] = f.make(b);
    path[k.name] = (path[k.up].empty() ? "" : path[k.up] + "/") + k.name;
    Json r = Json::object();
    r.set("position", Json::parse("[" + std::to_string(k.at.x) + "," + std::to_string(k.at.y) + "," + std::to_string(k.at.z) + "]"));
    rest.set(path[k.name], std::move(r));
    std::snprintf(b, sizeof b, R"({"name":"Skin","shape":"box","select":false,"parent":%llu,"components":{"transform":{"position":[%g,%g,%g],"scale":[%g,%g,%g]}}})",
                  static_cast<unsigned long long>(of[k.name]), k.mid.x, k.mid.y, k.mid.z, k.size.x, k.size.y, k.size.z);
    f.make(b);
  }
  Json an = Json::parse(R"({"clips":[{"name":"wave","length":1,"channels":[{"path":"Hips/Chest/ArmL","prop":"rotation","keys":[{"t":0,"v":[0,0,-40],"interp":"linear"}]}]}]})");
  an.set("rest", std::move(rest));
  f.ed.scene().set_component(model, "animator", an);
  return top;
}
double at(const Json& j, size_t i) { return j[i].as_num(); }

}  // namespace

TEST_CASE("래그돌: 쓰러지고, 관절이 붙어 있고, 멈추고, 일어난다") {
  Fixture f;
  f.file("man.ts", R"TS(export default class extends Script {
  async start() {
    const me = this.node, body = me.character({height: 1.8, radius: 0.3}), deep = (n, name) => n.name === name ? n : n.children.map((c) => deep(c, name)).find(Boolean);
    me.animator.play('wave', {fade: 0});
    await wait(0.3);
    for (let round = 0; round < 3; ++round) {
      const before = me.isRagdoll;
      const doll = me.ragdoll({velocity: [0, 0, 3]});
      ui.set('names', doll.bones.map((n) => n.name).join()); ui.set('parts', [before, doll.bones.length, me.isRagdoll]);
      let worst = 0, low = 1e9, t = 0;
      const find = (name) => doll.bones.find((n) => n.name === name);
      const pairs = [['Head', [0, 0.45, 0]], ['LegL', [-0.1, -0.08, 0]], ['HandR', [0, -0.3, 0]]];
      while (!doll.still && t < 12) {
        await wait(0.02); t += 0.02;
        for (const [name, off] of pairs) {
          const bone = find(name);
          worst = Math.max(worst, Math.abs(bone.parent.worldPosition.distance(bone.worldPosition) - Math.hypot(...off)));
        }
        for (const bone of doll.bones) low = Math.min(low, bone.worldPosition.y);
      }
      ui.set('fall' + round, [worst, low, t, find('Head').worldPosition.y, doll.position.z]);
      const hips = find('Hips'), was = hips.worldPosition.clone(), x = doll.position.x;
      doll.stop({fade: 0.5});
      await wait(0.001);
      ui.set('soft' + round, hips.worldPosition.distance(was));
      await wait(0.8);
      ui.set('up' + round, [me.worldPosition.x - was.x, me.worldPosition.y, hips.position.y, deep(me, 'ArmL').rotation.z, me.isRagdoll, deep(me, 'Finger').position.y]);
    }
  }
})TS");
  const NodeId man = person(f, {0, 0, 0}, "man.ts");
  const Json before = f.ed.scene().to_json();
  f.play();
  f.frames(2600);
  std::printf("  뼈: %s\n", f.text("names").c_str());
  CHECK_EQ(f.errors(), std::string());
  CHECK(!f.state("parts")[0].as_bool() && f.state("parts")[2].as_bool());
  CHECK_EQ(at(f.state("parts"), 1), 11.0);  // 손가락은 손에 붙는다
  for (const char* k : {"0", "1", "2"}) {
    const Json fall = f.state((std::string("fall") + k).c_str()), up = f.state((std::string("up") + k).c_str());
    std::printf("  래그돌 %s: 관절 틈 %.1f mm, 가장 낮은 뼈 %.3f m, %.1f초 뒤 멈춤, 머리 높이 %.2f m, 놓는 순간 튐 %.1f mm\n", k, at(fall, 0) * 1000, at(fall, 1), at(fall, 2), at(fall, 3),
                f.state((std::string("soft") + k).c_str()).as_num() * 1000);
    CHECK(at(fall, 0) < 0.03);
    CHECK(at(fall, 1) > -0.05);
    CHECK(at(fall, 2) < 9);
    CHECK(at(fall, 3) < 0.6);
    CHECK(f.state((std::string("soft") + k).c_str()).as_num() < 0.03);
    CHECK(near(at(up, 0), 0, 0.1));   // 골반 몸체의 가운데 아래
    CHECK(near(at(up, 1), -0.03, 0.005));
    CHECK(near(at(up, 2), 1, 1e-6));
    CHECK(near(at(up, 3), -40, 1e-3));
    CHECK(!up[4].as_bool());
  }
  CHECK(f.ed.scene().get(man) != nullptr);
  f.run("play.stop", R"({"keep":"none"})");
  CHECK(f.ed.scene().to_json() == before);
}

TEST_CASE("래그돌: 치우면 풀리고, 월드를 다시 만들어도 이어지고, 애니메이터가 없으면 까닭을 알린다") {
  Fixture f;
  f.file("a.ts", R"TS(export default class extends Script {
  async start() {
    const pool = scene.pool(scene.find('Man'), {size: 1}), me = pool.take([0, 0, 5]), hips = me.children[0].children[0];
    const doll = me.ragdoll({velocity: [0, 0, 2]});
    await wait(0.6);
    const y = doll.position.y;
    const box = scene.create({name: 'Box', position: [20, 5, 0]});
    await wait(0.02);
    ui.set('kept', [y, doll.position.y, doll.velocity.y, doll.bones.length]);
    me.release();
    ui.set('off', [doll.active, me.isRagdoll]);
    await wait(0.1);
    const same = pool.take([0, 0, 5]) === me;
    await wait(0.1);
    ui.set('on', [me.isRagdoll, hips.position.y, same]);
    me.ragdoll({velocity: [0, 0, 2]});
    await wait(0.6);
    ui.set('again', me.ragdoll().position.y);
    try { box.ragdoll(); } catch (e) { ui.set('why', String(e.message)); }
  }
})TS");
  person(f, {0, 0, 0}, "none.ts");
  f.file("none.ts", "export default class extends Script {}");
  f.make(R"({"name":"Boss","shape":"empty","select":false,"components":{"script":{"file":"a.ts"}}})");
  f.play();
  f.frames(200);
  std::printf("  치우기: 높이 %.3f -> %.3f m, 다시 켠 뒤 %.3f, 다시 쓰러짐 %.3f, %s\n", at(f.state("kept"), 0), at(f.state("kept"), 1), at(f.state("on"), 1), f.state("again").as_num(), f.text("why").c_str());
  CHECK_EQ(f.errors(), std::string());
  CHECK(std::abs(at(f.state("kept"), 0) - at(f.state("kept"), 1)) < 0.15);
  CHECK(at(f.state("kept"), 0) < 0.9);
  CHECK(!f.state("off")[0].as_bool() && !f.state("on")[0].as_bool() && f.state("on")[2].as_bool());
  CHECK(near(at(f.state("on"), 1), 1, 1e-6));
  CHECK(f.state("again").as_num() < 0.95);
  CHECK(f.text("why").find("애니메이터가 없음") != std::string::npos);
}

TEST_CASE("래그돌: 스무 명이 한꺼번에 쓰러지는 CPU 시간") {
  Fixture f;
  f.file("m.ts", "export default class extends Script { async start() { await wait(0.5); const d = this.node.ragdoll({velocity: [2, 1, 0]}); await wait(0.5); ui.set('mid', d.velocity.length()); } }");
#if defined(__SANITIZE_ADDRESS__)
  constexpr int kPeople = 4;  // 메모리 검사 빌드는 백 배쯤 느려 스무 명이면 스크립트 시간 한도에 걸린다
#else
  constexpr int kPeople = 20;
#endif
  for (int i = 0; i < kPeople; ++i) person(f, {i % 5 * 1.5, 0, i / 5 * 1.5}, "m.ts");
  f.play();
  f.frames(28);
  double worst = 0, sum = 0;
  for (int i = 0; i < 120; ++i) {
    const auto t0 = std::chrono::steady_clock::now();
    f.frames(1);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    worst = std::max(worst, ms), sum += ms;
  }
  std::printf("  래그돌 %d명 × 몸체 11개: 플레이 전체 평균 %.2f ms/프레임, 쓰러지는 프레임 %.2f ms, 0.5초 뒤 %.1f m/s\n", kPeople, sum / 120, worst, f.state("mid").as_num());
  CHECK_EQ(f.errors(), std::string());
}
