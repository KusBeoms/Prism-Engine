// 게임 중 동작: 상태 기계(A5), 루트 모션(A6), 실행 중 IK(A7)
#include <chrono>
#include <cmath>
#include <map>
#include <string>

#include "check.hpp"
#include "fixture.hpp"
#include "prism/editor/anim.hpp"
#include "prism/editor/mesh.hpp"

// 틀렸을 때 값도 적는다
#define CHECK_MSG(cond, ...) \
  do {                       \
    const bool good = (cond); \
    if (!good) {             \
      std::printf("  ");     \
      std::printf(__VA_ARGS__); \
      std::printf("\n");     \
    }                        \
    CHECK(good);             \
  } while (0)
#define CHECK_NEAR(a, b, e) CHECK_MSG(near(a, b, e), "%.6g != %.6g", double(a), double(b))

namespace {

using prism::DVec3;

// 두 다리와 팔, 머리가 있는 사람. 클립: idle(제자리), walk(2 m/s로 가며 다리를 젓는다), run(6 m/s), wave(팔), jump(한 번)
struct Man {
  NodeId top = 0, model = 0;
  std::map<std::string, NodeId> of;
};
std::string num(NodeId id) { return std::to_string(id); }

Man man(Fixture& f, const char* where, const char* extra = "") {
  Man m;
  m.top = f.make((std::string(R"({"name":"Man","shape":"empty","select":false,"components":{"transform":{"position":)") + where + "}" + extra + "}}").c_str());
  m.model = f.make((R"({"name":"Model","shape":"empty","select":false,"parent":)" + num(m.top) + "}").c_str());
  struct Bone {
    const char *name, *up, *at;
  };
  // 발목은 바닥에서 0.1 m
  const Bone bones[] = {{"Hips", "", "[0,1,0]"},         {"Spine", "Hips", "[0,0.3,0]"},      {"Head", "Spine", "[0,0.4,0]"},
                        {"ArmR", "Spine", "[0.2,0.3,0]"}, {"ForeR", "ArmR", "[0.02,-0.3,0]"},  {"HandR", "ForeR", "[-0.02,-0.3,0]"},
                        {"LegL", "Hips", "[-0.12,0,0]"},  {"ShinL", "LegL", "[0,-0.45,-0.02]"}, {"FootL", "ShinL", "[0,-0.45,0.02]"},
                        {"LegR", "Hips", "[0.12,0,0]"},   {"ShinR", "LegR", "[0,-0.45,-0.02]"}, {"FootR", "ShinR", "[0,-0.45,0.02]"}};
  std::map<std::string, std::string> path;
  Json rest = Json::object();
  m.of[""] = m.model;
  for (const Bone& b : bones) {
    m.of[b.name] = f.make((std::string(R"({"name":")") + b.name + R"(","shape":"empty","select":false,"parent":)" + num(m.of[b.up]) + R"(,"components":{"transform":{"position":)" + b.at + "}}}").c_str());
    path[b.name] = (*b.up ? path[b.up] + "/" : "") + b.name;
    rest.set(path[b.name], Json::parse((std::string(R"({"position":)") + b.at + "}").c_str()));
  }
  f.make((R"({"name":"Skin","shape":"box","select":false,"parent":)" + num(m.model) + R"(,"components":{"transform":{"position":[0,0.9,0],"scale":[0.4,1.8,0.3]}}})").c_str());
  auto swing = [](const char* joint, int a) {
    const std::string s = std::to_string(a), n = std::to_string(-a);
    return std::string(R"({"path":")") + joint + R"(","prop":"rotation","keys":[{"t":0,"v":[)" + s + R"(,0,0],"interp":"linear"},{"t":0.5,"v":[)" + n + R"(,0,0],"interp":"linear"},{"t":1,"v":[)" + s + R"(,0,0]}]})";
  };
  auto go = [&](const char* name, double speed, int a) {
    char hips[200];
    std::snprintf(hips, sizeof hips, R"({"path":"Hips","prop":"position","keys":[{"t":0,"v":[0,1,0],"interp":"linear"},{"t":0.5,"v":[0,1.04,%g],"interp":"linear"},{"t":1,"v":[0,1,%g]}]})", -speed / 2, -speed);
    return std::string(R"({"name":")") + name + R"(","length":1,"root":true,"channels":[)" + hips + "," + swing("Hips/LegL", a) + "," + swing("Hips/LegR", -a) + "]}";
  };
  Json an = Json::parse((R"({"clips":[{"name":"idle","length":1,"channels":[{"path":"Hips","prop":"position","keys":[{"t":0,"v":[0,1,0]}]}]},)" + go("walk", 2, 20) + "," + go("run", 6, 40) +
                         R"(,{"name":"wave","length":0.5,"channels":[{"path":"Hips/Spine/ArmR","prop":"rotation","keys":[{"t":0,"v":[0,0,90]}]}]},
                             {"name":"jump","length":0.4,"channels":[{"path":"Hips/Spine","prop":"rotation","keys":[{"t":0,"v":[0,0,0]},{"t":0.4,"v":[30,0,0]}]}]}]})").c_str());
  an.set("rest", std::move(rest));
  f.ed.scene().set_component(m.model, "animator", an);
  return m;
}
DVec3 world(Fixture& f, NodeId id) { return prism::editor::node_world(f.ed.scene(), id).t; }

const char* kGraph = R"({"params":[{"name":"speed"},{"name":"jump","type":"trigger"},{"name":"armed","type":"flag"}],"layers":[
  {"name":"온몸","states":[{"name":"idle","clip":"idle"},{"name":"move","blend":[{"at":2,"clip":"walk"},{"at":6,"clip":"run"}],"by":"speed"},{"name":"jump","clip":"jump","loop":false}],
   "transitions":[{"from":"*","to":"jump","when":[{"param":"jump"}],"fade":0.05},{"from":"idle","to":"move","when":[{"param":"speed","op":">","value":0.1}],"fade":0.1},
                  {"from":"move","to":"idle","when":[{"param":"speed","op":"<","value":0.1}],"fade":0.1},{"from":"jump","to":"idle","exit":1,"fade":0.1}]},
  {"name":"상체","mask":"ArmR","states":[{"name":"비움"},{"name":"wave","clip":"wave"}],
   "transitions":[{"from":"비움","to":"wave","when":[{"param":"armed"}]},{"from":"wave","to":"비움","when":[{"param":"armed","is":false}]}]}]})";

Json with(NodeId id, const char* key, const char* value) {
  Json a = Json::object();
  a.set("id", double(id));
  a.set(key, Json::parse(value));
  return a;
}

}  // namespace

TEST_CASE("상태 기계: 명령이 검사하고, 되돌리고, 게임이 값으로 상태를 옮긴다") {
  Fixture f;
  const Man m = man(f, "[0,0,0]", R"(,"script":{"file":"m.ts"})");
  std::string e;
  // 틀린 것은 까닭과 함께 막는다
  const char* bad[][2] = {{R"({"layers":[{"states":[{"name":"a","clip":"dance"}]}]})", "없는 클립: dance"},
                          {R"({"layers":[{"states":[{"name":"a","clip":"idle"},{"name":"a","clip":"walk"}]}]})", "같은 이름의 상태가 둘"},
                          {R"({"layers":[{"states":[{"name":"a","clip":"idle"}],"transitions":[{"from":"a","to":"b","exit":1}]}]})", "없는 상태: b"},
                          {R"({"layers":[{"states":[{"name":"a","clip":"idle"}],"transitions":[{"from":"a","to":"a"}]}]})", "조건도 없고"},
                          {R"({"layers":[{"states":[{"name":"a","clip":"idle"}],"transitions":[{"to":"a","when":[{"param":"x"}]}]}]})", "없는 값: x"},
                          {R"({"layers":[{"states":[{"name":"a"}]}]})", "클립을 고른다"},
                          {R"({"layers":[{"states":[{"name":"a","blend":[{"at":0,"clip":"idle"}]}]}]})", "by"}};
  for (const auto& b : bad) {
    f.run("anim.graph.set", with(m.model, "graph", b[0]), "editor", &e);
    CHECK_MSG(e.find(b[1]) != std::string::npos, "%s", e.c_str());
    CHECK(!f.comp(m.model, "animgraph").is_obj());
  }
  // 아무것도 주지 않으면 처음 것을 만들고, 되돌리면 없어진다
  Json id = Json::object();
  id.set("id", double(m.model));
  f.run("anim.graph.set", id);
  CHECK(f.comp(m.model, "animgraph")["layers"].size() == 1);
  f.run("edit.undo");
  CHECK(!f.comp(m.model, "animgraph").is_obj());
  f.run("anim.graph.set", with(m.model, "graph", kGraph));
  // 클립 이름을 바꾸면 상태 기계도 따라온다
  f.run("anim.clip.set", Json::parse((R"({"id":)" + num(m.model) + R"(,"clip":4,"name":"hop"})").c_str()));
  CHECK(f.run("anim.graph.info", id).str("error").empty());
  f.run("edit.undo");
  CHECK(f.run("anim.graph.info", id).str("error").empty());
  CHECK(f.run("anim.graph.info", id)["now"].size() == 0);
  f.file("m.ts", R"TS(export default class extends Script {
  update() {
    const a = this.node.animator;
    a.set('speed', ui.get('speed') ?? 0);
    a.set('armed', !!ui.get('armed'));
    if (ui.get('jump')) { ui.set('jump', false); a.trigger('jump'); }
    if (ui.get('go')) { a.go(ui.get('go'), {fade: 0}); ui.set('go', null); }
    ui.set('now', a.current()); ui.set('up', a.current(1)); ui.set('clip', a.state().clip); ui.set('value', a.get('speed'));
    try { a.set('nothing', 1); } catch (e) { ui.set('why', e.message); }
  }
})TS");
  auto put = [&](const char* key, const char* v) { f.run("ui.state.set", (std::string(R"({"key":")") + key + R"(","value":)" + v + "}").c_str()); };
  f.play();
  f.frames(5);
  CHECK_MSG(f.errors().empty(), "%s", f.errors().c_str());
  CHECK(f.text("now") == "idle");
  CHECK(f.text("up") == "비움");
  CHECK(f.text("why").find("nothing") != std::string::npos);
  put("speed", "2");
  f.frames(4);
  CHECK(f.text("now") == "move");
  CHECK(f.text("clip") == "walk");
  put("speed", "6");
  f.frames(4);
  CHECK(f.text("clip") == "run");
  put("armed", "true");
  f.frames(20);
  CHECK(f.text("up") == "wave");
  CHECK_NEAR(prism::editor::node_trs(*f.ed.scene().get(m.of.at("ArmR"))).rotation.z, 90, 1e-6);
  // 방아쇠: 뛰고, 끝나면 저절로 돌아오고, 다시 걷는다. 한 번만 뛴다
  put("jump", "true");
  f.frames(3);
  CHECK(f.text("now") == "jump");
  f.frames(40);
  CHECK(f.text("now") == "move");
  const Json live = f.run("anim.graph.info", id);
  CHECK(live["now"][0].as_str() == "move");
  CHECK_NEAR(live["live"].num("speed", 0), 6, 1e-9);
  CHECK_NEAR(live["live"].num("jump", 1), 0, 1e-9);
  put("armed", "false");
  put("speed", "0");
  f.frames(30);
  CHECK(f.text("now") == "idle");
  CHECK(f.text("up") == "비움");
  CHECK_NEAR(prism::editor::node_trs(*f.ed.scene().get(m.of.at("ArmR"))).rotation.z, 0, 1e-6);
  put("go", "\"jump\"");
  f.frames(2);
  CHECK(f.text("now") == "jump");
  // 사람도 값을 넣어 볼 수 있다
  f.run("anim.graph.drive", Json::parse((R"({"id":)" + num(m.model) + R"(,"name":"nope","value":1})").c_str()), "editor", &e);
  CHECK(e.find("nope") != std::string::npos);
  f.run("play.stop");
  f.run("anim.graph.drive", Json::parse((R"({"id":)" + num(m.model) + R"(,"name":"speed","value":1})").c_str()), "editor", &e);
  CHECK(!e.empty());
  CHECK_NEAR(world(f, m.of.at("Hips")).y, 1, 1e-9);
}

TEST_CASE("루트 모션: 클립의 이동량으로 캐릭터가 가고, 벽에 막히고, 자세는 제자리다") {
  Fixture f;
  const Man m = man(f, "[0,0,0]", R"(,"script":{"file":"m.ts"})");
  // 왼쪽(-x)으로 5 m 앞에 벽
  f.make(R"({"name":"Wall","shape":"box","select":false,"components":{"transform":{"position":[-5,1.5,0],"scale":[1,3,8]}}})");
  f.file("m.ts", R"TS(export default class extends Script {
  start() { this.c = this.node.character({height: 1.8, radius: 0.3}); this.node.rotation.y = 90; this.node.animator.play('walk', {fade: 0}); }
  update() { ui.set('v', this.c.velocity.length()); }
})TS");
  f.play();
  f.frames(120);
  CHECK_MSG(f.errors().empty(), "%s", f.errors().c_str());
  // 앞(-z)으로 2 m/s, 몸이 왼쪽을 보므로 -x로 간다. 첫 단계는 한 박자 늦다
  const DVec3 a = world(f, m.top);
  CHECK_MSG(near(a.x, -4, 0.08) && near(a.z, 0, 0.01), "%g %g", a.x, a.z);
  // 골반은 캐릭터 바로 위에 있고 위아래로만 흔들린다
  const DVec3 hips = world(f, m.of.at("Hips"));
  CHECK_MSG(near(hips.x, a.x, 0.001) && hips.y > 0.99 && hips.y < 1.05, "%g %g", hips.x - a.x, hips.y);
  f.frames(180);
  CHECK_MSG(near(world(f, m.top).x, -4.2, 0.03), "벽 앞 %g", world(f, m.top).x);
  CHECK(near(world(f, m.of.at("Hips")).x, world(f, m.top).x, 0.001));
  f.run("play.stop");
  CHECK_NEAR(world(f, m.top).x, 0, 1e-9);

  // 섞는 줄에서는 이동량도 섞인다: 걷기 2와 뛰기 6의 가운데는 4 m/s
  f.file("m.ts", R"TS(export default class extends Script {
  start() { this.node.character({height: 1.8, radius: 0.3}); this.node.animator.play([[0, 'walk'], [1, 'run']], {fade: 0, value: 0.5}); }
})TS");
  f.play();
  f.frames(120);
  CHECK_MSG(near(world(f, m.top).z, -8, 0.15), "%g", world(f, m.top).z);
  f.run("play.stop");

  // 캐릭터가 아니면 노드가 스스로 간다
  f.file("m.ts", "export default class extends Script { start() { this.node.animator.play('walk', {fade: 0}); } }");
  f.play();
  f.frames(90);
  CHECK_MSG(near(world(f, m.model).z, -3, 0.05), "%g", world(f, m.model).z);
  f.run("play.stop");
  CHECK_NEAR(world(f, m.model).z, 0, 1e-9);

  // 끄면 예전처럼 골반이 앞으로 나갔다 돌아온다
  f.run("anim.clip.set", Json::parse((R"({"id":)" + num(m.model) + R"(,"clip":1,"root":false})").c_str()));
  f.play();
  f.frames(30);
  CHECK_NEAR(world(f, m.model).z, 0, 1e-9);
  CHECK(world(f, m.of.at("Hips")).z < -0.8);
  f.run("play.stop");
  std::string e;
  f.run("anim.clip.set", Json::parse((R"({"id":)" + num(m.model) + R"(,"clip":3,"root":true})").c_str()), "editor", &e);
  CHECK(e.find("위치") != std::string::npos);
}

TEST_CASE("실행 중 IK: 발은 계단에, 고개는 목표에, 손은 물건에") {
  Fixture f;
  const Man m = man(f, "[0,0,0]", R"(,"script":{"file":"m.ts"})");
  // 오른발 아래에 0.2 m 단
  f.make(R"({"name":"Step","shape":"box","select":false,"components":{"transform":{"position":[0.42,0.1,0],"scale":[0.6,0.2,1]}}})");
  f.make(R"({"name":"Ball","shape":"sphere","select":false,"components":{"transform":{"position":[0.45,1.3,-0.35],"scale":[0.1,0.1,0.1]},"collider":{"shape":"sphere","trigger":true}}})");
  Json ik = Json::parse(R"({"feet":["FootL","FootR"],"hips":"Hips","head":"Head"})");
  f.ed.scene().set_component(m.model, "animik", ik);
  f.file("m.ts", R"TS(export default class extends Script {
  start() { this.c = this.node.character({height: 1.8, radius: 0.3}); this.node.animator.play('idle', {fade: 0}); }
  update() {
    const a = this.node.animator, ball = scene.find('Ball');
    const want = ui.get('want');
    if (want === this.did) return;
    this.did = want;
    if (want === 'on') { a.reach('HandR', ball, {fade: 0.1}); a.look([3, 1.7, -3]); }
    if (want === 'behind') a.look([0, 1.7, 9]);
    if (want === 'off') { a.reach('HandR', null); a.look(null); a.feet(false); }
  }
})TS");
  auto want = [&](const char* v) { f.run("ui.state.set", (std::string(R"({"key":"want","value":")") + v + "\"}").c_str()); };
  f.play();
  f.frames(90);
  CHECK_MSG(f.errors().empty(), "%s", f.errors().c_str());
  const DVec3 top = world(f, m.top), l = world(f, m.of.at("FootL")), r = world(f, m.of.at("FootR"));
  std::printf("  몸 %.3f, 왼발 %.3f, 오른발 %.3f, 골반 %.3f\n", top.y, l.y, r.y, world(f, m.of.at("Hips")).y);
  // 캐릭터는 높은 쪽에 서고, 두 발목은 각자의 바닥에서 0.1 m
  CHECK_NEAR(top.y, 0.2, 0.01);
  CHECK_NEAR(r.y, 0.3, 0.01);
  CHECK_NEAR(l.y, 0.1, 0.01);
  want("on");
  f.frames(90);
  const DVec3 hand = world(f, m.of.at("HandR"));
  CHECK_MSG(prism::xf::length(hand - DVec3{0.45, 1.3, -0.35}) < 0.02, "%g %g %g", hand.x, hand.y, hand.z);
  auto sees = [&] { return prism::xf::normalize(prism::editor::node_world(f.ed.scene(), m.of.at("Head")).l * DVec3{0, 0, -1}); };
  const DVec3 to = prism::xf::normalize(DVec3{3, 1.7, -3} - world(f, m.of.at("Head")));
  CHECK_MSG(prism::xf::dot(sees(), to) > 0.9999, "%g", prism::xf::dot(sees(), to));
  want("behind");
  f.frames(120);
  // 뒤는 못 본다: 앞에서 70도까지만
  CHECK_MSG(near(std::acos(prism::xf::dot(sees(), {0, 0, -1})) / prism::xf::kDeg, 70, 0.5), "%g", std::acos(prism::xf::dot(sees(), {0, 0, -1})) / prism::xf::kDeg);
  want("off");
  f.frames(120);
  // 놓으면 클립의 자세 그대로
  for (const char* n : {"HandR", "ForeR", "ArmR", "Head", "LegL", "ShinL", "FootL", "FootR"}) {
    const auto t = prism::editor::node_trs(*f.ed.scene().get(m.of.at(n)));
    CHECK_MSG(prism::xf::length(t.rotation) < 0.05, "%s %g", n, prism::xf::length(t.rotation));
  }
  want("on");
  f.frames(30);
  f.run("play.stop");
  for (const auto& [n, id] : m.of) CHECK_MSG(!f.ed.scene().get(id)->posed, "%s", n.c_str());
}

TEST_CASE("상태 기계와 IK의 빠르기: 100명") {
  Fixture f;
  f.make(R"({"name":"Floor","shape":"box","select":false,"components":{"transform":{"position":[0,-0.5,0],"scale":[200,1,200]}}})");
  for (int i = 0; i < 100; ++i) {
    char p[64];
    std::snprintf(p, sizeof p, "[%d,0,%d]", (i % 10) * 3, (i / 10) * 3);
    const Man m = man(f, p, R"(,"script":{"file":"m.ts"})");
    f.ed.scene().set_component(m.model, "animgraph", Json::parse(kGraph));
    f.ed.scene().set_component(m.model, "animik", Json::parse(R"({"feet":["FootL","FootR"],"hips":"Hips","head":"Head"})"));
  }
  f.file("m.ts", R"TS(export default class extends Script {
  start() { this.node.character({height: 1.8, radius: 0.3}); this.node.animator.look([0, 1.6, -50]); }
  update() { this.node.animator.set('speed', 3 + Math.sin(this.node.id)); }
})TS");
  f.play();
  f.frames(30);
  CHECK_MSG(f.errors().empty(), "%s", f.errors().c_str());
  const auto t0 = std::chrono::steady_clock::now();
  f.frames(120);
  std::printf("  100명 (상태 기계 + 두 발 + 고개): 플레이 한 프레임 %.2f ms\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 120);
  f.run("play.stop");
}

TEST_CASE("표정: 스크립트가 섞고, 클립이 움직이고, 끝나면 편집하던 얼굴로 돌아간다") {
  Fixture f;
  prism::editor::MeshAsset face;
  face.name = "얼굴";
  face.data = prism::editor::MeshData::from_primitive("box", {1, 1, 1});
  face.data.morphs = {{"웃음", {0, 1}, {{0, 1, 0, 0, 0, 0}, {0, 1, 0, 0, 0, 0}}}, {"눈감기", {2}, {{1, 0, 0, 0, 0, 0}}}};
  const std::string asset = prism::editor::mesh_store().put(std::move(face))->id;
  const NodeId top = f.make(R"({"name":"Man","shape":"empty","select":false,"components":{"script":{"file":"m.ts"}}})");
  const NodeId head = f.make((R"({"name":"Head","shape":"box","select":false,"parent":)" + num(top) + "}").c_str());
  Json mesh = f.comp(head, "mesh");
  mesh.set("asset", asset);
  f.ed.scene().set_component(head, "mesh", mesh);
  f.ed.scene().set_component(head, "morph", Json::parse(R"({"weights":{"웃음":0.25}})"));
  f.ed.scene().set_component(top, "animator", Json::parse(R"({"clips":[{"name":"말하기","length":1,"channels":[{"path":"Head","prop":"morph","morph":"눈감기",
    "keys":[{"t":0,"v":[0,0,0],"interp":"linear"},{"t":1,"v":[1,0,0]}]}]}]})"));
  f.file("m.ts", R"TS(export default class extends Script {
  start() {
    ui.set('names', this.node.morphs.join());
    ui.set('was', this.node.morph('웃음'));
    this.node.morph('웃음', 0.8);
    ui.set('now', this.node.morph('웃음'));
    try { this.node.morph('없음', 1); } catch (e) { ui.set('why', e.message); }
    this.node.animator.play('말하기', {loop: false});
  }
})TS");
  const std::string before = f.ed.scene().to_json().stringify();
  auto y = [&](size_t v, size_t k) {
    prism::editor::MeshData m;
    CHECK(prism::editor::anim::skinned_mesh(f.ed.scene(), head, &m));
    return double(m.positions[v][k]);
  };
  prism::editor::MeshData rest = prism::editor::mesh_store().resolve(asset)->data;
  f.play();
  f.frames(31);
  CHECK_MSG(f.errors().empty(), "%s", f.errors().c_str());
  CHECK_EQ(f.text("names"), std::string("웃음,눈감기"));
  CHECK_NEAR(f.state("was").as_num(), 0.25, 1e-6);
  CHECK_NEAR(f.state("now").as_num(), 0.8, 1e-6);
  CHECK(f.text("why").find("웃음, 눈감기") != std::string::npos);
  CHECK_NEAR(y(0, 1) - double(rest.positions[0][1]), 0.8, 1e-5);
  CHECK_NEAR(y(2, 0) - double(rest.positions[2][0]), 0.5, 0.05);
  f.run("play.stop");
  CHECK_NEAR(y(0, 1) - double(rest.positions[0][1]), 0.25, 1e-5);
  CHECK_NEAR(y(2, 0), rest.positions[2][0], 1e-6);
  CHECK_EQ(f.ed.scene().to_json().stringify(), before);
}
