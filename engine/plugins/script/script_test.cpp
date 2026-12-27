// 스크립트 플러그인 검사: 실제 QuickJS로 게임을 돌려 노드·캐릭터·접촉·입력·막기·한도를 본다.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "check.hpp"
#include "fixture.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/colliders.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/kernel/kernel.hpp"
#include "runner.hpp"
#include "values.hpp"

TEST_CASE("script: 노드를 움직이고, 멈추면 처음으로 돌아온다") {
  Fixture f;
  f.file("move.ts", "export const values = {speed: 2};\nexport default class extends Script {\n  update(dt) { this.node.position.x += this.values.speed * dt; }\n}\n");
  const NodeId a = f.make(R"({"shape":"box","position":[0,1,0],"components":{"script":{"file":"move.ts"}}})");
  const NodeId b = f.make(R"({"shape":"box","position":[0,1,5],"components":{"script":{"file":"move.ts","values":{"speed":-1}}}})");
  const NodeId off = f.make(R"({"shape":"box","position":[0,1,9],"components":{"script":{"file":"move.ts","enabled":false}}})");
  f.play();
  f.frames(60);
  CHECK(near(f.pos(a, 0), 2, 0.05));
  CHECK(near(f.pos(b, 0), -1, 0.05));
  CHECK(near(f.pos(off, 0), 0, 1e-9));
  CHECK_EQ(f.run("script.status")["scripts"].as_num(), 2.0);
  CHECK_EQ(f.errors(), std::string());
  f.run("play.stop", R"({"keep":"none"})");
  CHECK(near(f.pos(a, 0), 0, 1e-9));
}

TEST_CASE("script: 오류는 파일과 줄을 알리고 다른 스크립트는 계속 돈다") {
  Fixture f;
  f.file("bad.ts", "export default class extends Script {\n  update() {\n    this.nothing.here = 1;\n  }\n}\n");
  f.file("syntax.ts", "export default class extends Script {\n  update( {\n}\n");
  f.file("ok.ts", "export default class extends Script { update(dt) { this.node.position.y += dt; } }");
  f.make(R"({"components":{"script":{"file":"bad.ts"}}})");
  f.make(R"({"components":{"script":{"file":"syntax.ts"}}})");
  f.make(R"({"components":{"script":{"file":"none.ts"}}})");
  const NodeId good = f.make(R"({"position":[0,0,0],"components":{"script":{"file":"ok.ts"}}})");
  f.play();
  f.frames(30);
  const std::string e = f.errors();
  CHECK(e.find("bad.ts:3: TypeError") != std::string::npos);
  CHECK(e.find("syntax.ts:") != std::string::npos);
  CHECK(e.find("none.ts") != std::string::npos);
  CHECK(near(f.pos(good, 1), 0.5, 0.05));
  // 같은 오류는 한 번만
  CHECK_EQ(f.run("script.status")["errors"].size(), size_t(3));
  if (f.run("script.status")["errors"].size() != 3) std::printf("%s\n", e.c_str());
}

TEST_CASE("script: 끝나지 않는 반복은 끊고 메모리는 한도까지만") {
  Fixture f;
  f.file("loop.ts", "export default class extends Script { update() { for (;;) {} } }");
  f.file("ok.ts", "export default class extends Script { update(dt) { this.node.position.y += dt; } }");
  f.make(R"({"components":{"script":{"file":"loop.ts"}}})");
  const NodeId good = f.make(R"({"position":[0,0,0],"components":{"script":{"file":"ok.ts"}}})");
  f.play();
  const auto t0 = std::chrono::steady_clock::now();
  f.frames(60);
  CHECK(std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < 5.0);
  CHECK(f.errors().find("loop.ts") != std::string::npos);
  CHECK(f.pos(good, 1) > 0.8);
  f.run("play.stop");
  f.file("loop.ts", "export default class extends Script { update() { const a = []; for (;;) a.push(new Array(1000).fill(1)); } }");
  f.play();
  f.frames(5);
  CHECK(!f.errors().empty());
  f.run("play.stop");
  f.file("loop.ts", "export default class extends Script { update() { const g = () => g() + 1; g(); } }");
  f.play();
  f.frames(5);
  CHECK(f.errors().find("loop.ts") != std::string::npos);
}

TEST_CASE("script: 파일·네트워크는 없고 엔진 명령은 허용한 것만") {
  Fixture f;
  f.file("probe.ts",
         "export default class extends Script {\n  start() {\n"
         "    ui.set('globals', ['require','process','fetch','XMLHttpRequest','std','os','__n','Deno'].filter((k) => k in globalThis));\n"
         "    const tried = [];\n    for (const [c, a] of [['file.open', {path: '/etc/hosts'}], ['script.allow', {on: true}], ['play.stop', {}],\n"
         "      ['scene.set', {component: 'mesh', key: 'asset', value: '/etc/hosts'}], ['component.add', {component: 'script'}]]) {\n"
         "      try { game.call(c, a); tried.push(c); } catch {}\n    }\n    ui.set('tried', tried);\n  }\n}\n");
  f.make(R"({"components":{"script":{"file":"probe.ts"}}})");
  f.play();
  f.frames(2);
  CHECK_EQ(f.errors(), std::string());
  CHECK_EQ(f.state("globals").stringify(), std::string("[]"));
  CHECK_EQ(f.state("tried").stringify(), std::string("[]"));
}

TEST_CASE("script: 캐릭터가 걷고 뛰고 벽에 막히고 물건을 모은다") {
  Fixture f;
  f.run("script.add", R"({"path":"player.ts","template":"third-person"})");
  f.run("script.add", R"({"path":"coin.ts","template":"collect"})");
  f.make(R"({"shape":"box","name":"Floor","position":[0,-0.5,0],"components":{"transform":{"position":[0,-0.5,0],"scale":[40,1,40]},"collider":{},"body":{"type":"static"}}})");
  f.make(R"({"shape":"box","name":"Wall","components":{"transform":{"position":[0,2,-8],"scale":[10,4,1]},"collider":{},"body":{"type":"static"}}})");
  const NodeId p = f.make(R"({"shape":"cylinder","name":"Player","components":{"transform":{"position":[0,0.875,0],"scale":[0.7,1.75,0.7]},"script":{"file":"player.ts"}}})");
  const NodeId coin = f.make(R"({"shape":"box","name":"Coin","components":{"transform":{"position":[0,0.8,-3],"scale":[0.5,0.5,0.5]},"collider":{"trigger":true},"body":{"type":"static"},"script":{"file":"coin.ts"}}})");
  f.play();
  f.frames(20);
  CHECK_EQ(f.errors(), std::string());
  CHECK(near(f.pos(p, 1), 0.875, 0.06));  // 땅에 서 있다
  f.run("input.send", R"({"events":[["key","KeyW",1]]})");
  f.frames(60);
  CHECK(f.pos(p, 2) < -2.5);
  CHECK(!f.ed.scene().get(coin));
  CHECK_EQ(f.state("score").stringify(), std::string("1"));
  f.frames(180);
  CHECK(f.pos(p, 2) > -7.6);  // 벽 앞에서 멈춘다
  CHECK(f.pos(p, 2) < -6.8);
  f.run("input.send", R"({"events":[["key","KeyW",0],["key","Space",1]]})");
  f.frames(15);
  CHECK(f.pos(p, 1) > 1.5);
  f.frames(90);
  CHECK(near(f.pos(p, 1), 0.875, 0.06));
  CHECK(f.ed.play().camera.on);
  f.run("play.stop");
  CHECK(f.ed.scene().get(coin) != nullptr);
}

TEST_CASE("script: 떨어졌다 돌아와도 바닥 위에 선다") {
  Fixture f;
  f.file("player.ts",
         "export default class extends Script {\n  start() { this.body = this.node.character({height: 1.75, radius: 0.35}); this.home = this.body.feet.clone(); }\n"
         "  update() {\n    this.body.walk({speed: 4});\n    if (this.body.feet.y < this.home.y - 12) { this.body.teleport(this.home); ui.set('falls', (ui.get('falls') ?? 0) + 1); }\n  }\n}\n");
  f.make(R"({"shape":"box","name":"Island","components":{"transform":{"position":[0,119.5,0],"scale":[12,1,12]},"collider":{},"body":{"type":"static"}}})");
  f.make(R"({"shape":"box","name":"Bridge","components":{"transform":{"position":[0,119.5,-13],"scale":[3,1,14]},"collider":{},"body":{"type":"static"}}})");
  const NodeId p = f.make(R"({"shape":"cylinder","name":"Player","components":{"transform":{"position":[0,120.875,4],"scale":[0.7,1.75,0.7]},"script":{"file":"player.ts"}}})");
  f.play();
  f.frames(5);
  f.run("input.send", R"({"events":[["key","KeyW",1],["key","KeyD",1]]})");
  double top = 0;
  for (int i = 0; i < 60 * 20; ++i) {
    f.frames(1);
    top = std::max(top, f.pos(p, 1));
  }
  CHECK_EQ(f.errors(), std::string());
  CHECK(f.state("falls").as_num() >= 2);
  CHECK(top < 120.9);
}

TEST_CASE("script: 접촉, 복사와 없애기, 기다리기, 광선") {
  Fixture f;
  f.file("ball.ts",
         "import {tag} from './lib/tag';\nexport default class extends Script {\n  async start() {\n    await wait(0.1);\n    const n = scene.find('Ball').clone([3, 4, 0]);\n"
         "    n.velocity = [0, 0, 0];\n    ui.set('copies', scene.findAll('Ball').length);\n"
         "    await wait(0.1);\n    n.destroy();\n    ui.set('left', scene.findAll('Ball').length);\n    ui.set('tag', tag);\n"
         "    const h = physics.raycast([1, 4, 1], [0, -2, 0]);\n    ui.set('ray', [h.node.name, Math.round(h.distance * 100) / 100]);\n  }\n}\n");
  f.file("lib/tag.ts", "export const tag = 'ok';\n");
  f.file("floor.ts", "export default class extends Script {\n  onContact(other, c) { ui.set('hit', other.name); ui.set('fast', c.speed > 2); }\n}\n");
  f.make(R"({"shape":"box","name":"Floor","components":{"transform":{"position":[0,-0.5,0],"scale":[40,1,40]},"collider":{},"body":{"type":"static"},"script":{"file":"floor.ts"}}})");
  f.make(R"({"shape":"sphere","name":"Ball","components":{"transform":{"position":[0,3,0]},"collider":{},"body":{}}})");
  f.make(R"({"shape":"empty","name":"Main","components":{"script":{"file":"ball.ts"}}})");
  f.play();
  f.frames(90);
  CHECK_EQ(f.errors(), std::string());
  CHECK_EQ(f.state("hit").stringify(), std::string("\"Ball\""));
  CHECK_EQ(f.state("fast").stringify(), std::string("true"));
  CHECK_EQ(f.state("copies").stringify(), std::string("2"));
  CHECK_EQ(f.state("left").stringify(), std::string("1"));
  CHECK_EQ(f.state("tag").stringify(), std::string("\"ok\""));
  CHECK_EQ(f.state("ray").stringify(), std::string("[\"Floor\",4]"));
}

TEST_CASE("script: 폴더 안에서 복사하고 없앤 뒤 멈춰도 노드 나무를 읽을 수 있다") {
  Fixture f;
  f.file("team.ts",
         "export default class extends Script {\n  start() {\n    const team = scene.find('Team');\n"
         "    for (let i = 0; i < 5; ++i) scene.find('Player').clone([i, 0, 3]);\n    scene.find('Ball').destroy();\n    ui.set('left', team.children.length);\n  }\n}\n");
  const NodeId team = f.make(R"({"shape":"empty","name":"Team"})");
  const std::string in = R"(","parent":)" + std::to_string(team) + "}";
  const NodeId player = f.make((R"({"shape":"box","name":"Player)" + in).c_str()), ball = f.make((R"({"shape":"sphere","name":"Ball)" + in).c_str());
  f.make(R"({"shape":"empty","name":"Main","components":{"script":{"file":"team.ts"}}})");
  const std::string before = f.ed.scene().to_json()["nodes"].stringify();
  for (int round = 0; round < 3; ++round) {
    f.play();
    f.frames(5);
    CHECK_EQ(f.errors(), std::string());
    CHECK_EQ(f.state("left").stringify(), std::string("6"));
    f.run("play.stop");
    CHECK_EQ(f.run("scene.tree", R"({"depth":64,"flags":true})")["nodes"][0]["children"].size(), size_t(2));
    CHECK(f.ed.scene().get(team)->children == (std::vector<NodeId>{player, ball}));
    CHECK(f.ed.scene().to_json()["nodes"].stringify() == before);
  }
}

TEST_CASE("script: 다시 시작, 화면의 일, 입력 표") {
  Fixture f;
  f.file("main.ts", "export default class extends Script {\n  start() { this.node.position.x = 5; ui.on('again', (d) => { if (d.n !== 7) throw new Error('값'); ui.set('got', d.n); game.restart(); }); }\n  update() { if (input.pressed('boost')) ui.set('boost', true); }\n}\n");
  f.run("input.set", R"({"actions":{"boost":["KeyB"],"jump":["KeyJ"]}})");
  CHECK_EQ(f.run("input.get")["actions"]["jump"].stringify(), std::string("[\"KeyJ\"]"));
  CHECK(f.run("input.get")["actions"].has("forward"));
  const NodeId a = f.make(R"({"components":{"transform":{"position":[0,0,0]},"script":{"file":"main.ts"}}})");
  f.play();
  f.frames(3);
  f.run("input.send", R"({"events":[["key","KeyB",1]]})");
  f.frames(2);
  CHECK_EQ(f.state("boost").stringify(), std::string("true"));
  f.run("script.event", R"({"name":"again","data":{"n":7}})");
  f.frames(4);
  CHECK_EQ(f.errors(), std::string());
  CHECK_EQ(f.state("got").stringify(), std::string("null"));  // 다시 시작하면 화면 값은 빈다
  CHECK(f.ed.play().active);
  CHECK(near(f.pos(a, 0), 5, 1e-6));
  CHECK(f.ed.play().time < 0.1);
  f.run("play.stop");
  CHECK(near(f.pos(a, 0), 0, 1e-9));
  f.run("edit.undo");  // 노드 만들기
  f.run("edit.undo");  // 입력 표
  CHECK(!f.run("input.get")["actions"].has("boost"));
}

TEST_CASE("script: 게임 서버 주소도 프로젝트에 남는다") {
  const auto dir = std::filesystem::temp_directory_path() / "prism-script-server-test";
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  Json at = Json::object();
  at.set("path", dir.generic_string());
  at.set("load", false);
  const auto url = [](Fixture& f) { return f.run("net.server.get").str("url"); };
  {
    Fixture f;
    f.run("script.root.set", at);
    f.run("net.server.set", R"({"url":"wss://a.example.com"})");
    f.run("net.server.set", R"({"url":"wss://b.example.com"})");
    f.run("edit.undo");
    CHECK(url(f) == "wss://a.example.com");
    f.kernel.frame();  // 바뀜은 토픽으로 와서 다음 프레임에 저장된다
  }
  at.set("load", true);
  {
    Fixture f;
    f.run("script.root.set", at);
    CHECK(url(f) == "wss://a.example.com");
  }
  // 받은 파일의 이상한 주소는 쓰지 않는다. 주소가 없던 예전 파일도 읽힌다
  for (const char* index : {R"({"files":[],"input":{},"net":{"server":"ws://evil.example.com"}})", R"({"files":[],"input":{}})"}) {
    std::ofstream(dir / "scripts.json", std::ios::trunc) << index;
    Fixture f;
    f.run("script.root.set", at);
    CHECK(url(f).empty());
  }
  std::filesystem::remove_all(dir, ec);
}

TEST_CASE("script: 폴더에서 읽은 스크립트는 사람이 켜야 돈다") {
  const auto dir = std::filesystem::temp_directory_path() / "prism-script-test";
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  Json at = Json::object();
  at.set("path", dir.generic_string());
  at.set("load", false);
  {
    Fixture f;
    f.run("script.add", R"({"path":"a.ts"})");
    f.file("a.ts", "export default class extends Script { update(dt) { this.node.position.x += dt; } }");
    f.run("input.set", R"({"actions":{"boost":["KeyB"]}})");
    f.run("script.root.set", at);
  }
  Fixture f;
  at.set("load", true);
  CHECK(f.run("script.root.set", at)["blocked"].as_bool());
  CHECK(f.run("input.get")["actions"].has("boost"));
  const NodeId a = f.make(R"({"components":{"transform":{"position":[0,0,0]},"script":{"file":"a.ts"}}})");
  f.play();
  f.frames(30);
  CHECK(near(f.pos(a, 0), 0, 1e-9));
  f.run("play.stop");
  std::string e;
  f.run("script.allow", R"({"on":true})", "mcp", &e);  // AI는 못 켠다
  CHECK(!e.empty());
  CHECK(f.run("script.list")["blocked"].as_bool());
  f.run("script.allow", R"({"on":true})");
  f.play();
  f.frames(30);
  CHECK(near(f.pos(a, 0), 0.5, 0.05));
  std::filesystem::remove_all(dir, ec);
}

TEST_CASE("script: .prism에 담기고, 받은 쪽은 켜야 돈다") {
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() / "prism-script-project";
  std::error_code ec;
  fs::remove_all(dir, ec);
  Json at = Json::object();
  at.set("path", (dir / "게임.prism").generic_string());
  {
    Fixture f;
    f.ed.use_data_dir((dir / "home1").string());
    f.run("script.add", R"({"path":"lib/a.ts"})");
    f.file("lib/a.ts", "export default class extends Script { update(dt) { this.node.position.x += dt; } }");
    f.run("input.set", R"({"actions":{"boost":["KeyB"]}})");
    f.make(R"({"name":"Mover","components":{"transform":{"position":[0,0,0]},"script":{"file":"lib/a.ts"}}})");
    f.run("file.save.as", at);
    CHECK(!f.ed.scene_dirty(f.ed.active_scene()));
    f.file("lib/a.ts", "export default class extends Script { update(dt) { this.node.position.x += dt * 2; } }");
    CHECK(f.ed.scene_dirty(f.ed.active_scene()));  // 스크립트만 고쳐도 저장할 것이 있다
    f.run("ui.screen.add", R"({"name":"hud"})");
    f.run("ui.file.set", R"({"name":"hud","path":"score.ts","text":"let a: number = 1;"})");
    f.run("file.save");
    // 저장한 뒤에 에디터가 화면의 .ts를 .js로 바꿔 넣어도 고친 것이 아니다
    f.run("ui.file.compiled", R"({"name":"hud","path":"score.js","text":"let a = 1;"})");
    f.run("scene.create", R"({"name":"잠깐","shape":"box"})");
    f.run("edit.undo");
    CHECK(!f.ed.scene_dirty(f.ed.active_scene()));
    f.run("ui.file.set", R"({"name":"hud","path":"score.ts","text":"let a: number = 2;"})");
    CHECK(f.ed.scene_dirty(f.ed.active_scene()));
    f.run("file.save");
  }
  Fixture f;
  f.ed.use_data_dir((dir / "home2").string());
  f.run("file.open", at);
  CHECK(f.run("script.list")["blocked"].as_bool());
  CHECK(f.run("input.get")["actions"].has("boost"));
  CHECK(!f.ed.scene_dirty(f.ed.active_scene()));
  f.run("script.allow");
  f.play();
  f.frames(30);
  const Json found = f.run("scene.find", R"({"query":"Mover"})");
  const Json& first = found["ids"].size() ? found["ids"][0] : found["nodes"][0]["id"];
  CHECK(near(f.pos(NodeId(first.as_num()), 0), 1, 0.05));
  fs::remove_all(dir, ec);
}

TEST_CASE("script: 공개 값은 돌리지 않고 읽는다") {
  const Json v = prism::script::public_values(
      "// x\nexport const values = {\n  speed: 3.5, // 빠르기\n  'name': 'Pla\\'yer', on: true, /* c */ at: [1, -2, 3,],\n  calc: 1 + 2, none: null, deep: {a: 1},\n};\n");
  CHECK_EQ(v.stringify(), std::string(R"({"speed":3.5,"name":"Pla'yer","on":true,"at":[1,-2,3],"none":null,"deep":{"a":1}})"));
  CHECK_EQ(prism::script::public_values("export const values = {a: '").stringify(), std::string("{}"));
  std::string why;
  CHECK(prism::script::command_allowed("fx.explode", "{}", &why));
  CHECK(!prism::script::command_allowed("file.save", "{}", &why));
}

TEST_CASE("script: 500개의 프레임 비용을 잰다") {
  Fixture f;
  f.file("spin.ts", "export const values = {speed: 90};\nexport default class extends Script {\n  update(dt) {\n    const n = this.node;\n    n.rotation.y += this.values.speed * dt;\n    n.position.y = 1 + Math.sin(game.time + n.position.x);\n  }\n}\n");
  for (int i = 0; i < 500; ++i) {
    char a[200];
    std::snprintf(a, sizeof a, R"({"shape":"empty","position":[%d,1,%d],"components":{"script":{"file":"spin.ts"}}})", i % 25, i / 25);
    f.make(a);
  }
  f.play();
  f.frames(30);
  double js = 0;
  const auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < 120; ++i) {
    f.frames(1);
    js += f.run("script.status")["frame_ms"].as_num();
  }
  const double all = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  std::printf("  스크립트 500개: JS %.3f ms/프레임, 플레이 전체 %.3f ms/프레임, JS 메모리 %.1f MB\n", js / 120, all / 120,
              f.run("script.status")["memory"].as_num() / 1048576.0);
  CHECK_EQ(f.errors(), std::string());
}

namespace {
// 관절 둘(엉덩이, 팔)에 idle·walk·run·kick이 든 애니메이터. walk는 0.25초마다 step, kick은 0.3초에 hit
NodeId animated(Fixture& f, const char* script, const char* autoplay = "") {
  const NodeId top = f.make((std::string(R"({"shape":"empty","name":"선수","position":[0,0,0],"components":{"script":{"file":")") + script + "\"}}}").c_str());
  const std::string p = std::to_string(top);
  const NodeId model = f.make((R"({"shape":"empty","name":"모델","parent":)" + p + "}").c_str());
  const NodeId hips = f.make((R"({"shape":"empty","name":"Hips","parent":)" + std::to_string(model) + "}").c_str());
  f.make((R"({"shape":"empty","name":"Arm","parent":)" + std::to_string(hips) + "}").c_str());
  auto clip = [](const char* name, double len, double hips_y, double arm_deg, const char* events) {
    char b[700];
    std::snprintf(b, sizeof b,
                  R"({"name":"%s","length":%g,"events":[%s],"channels":[
      {"path":"Hips","prop":"position","keys":[{"t":0,"v":[0,%g,0],"interp":"linear"},{"t":%g,"v":[0,%g,0],"interp":"linear"}]},
      {"path":"Hips/Arm","prop":"rotation","keys":[{"t":0,"v":[%g,0,0],"interp":"linear"}]}]})",
                  name, len, events, hips_y, len, hips_y, arm_deg);
    return std::string(b);
  };
  Json a = Json::object();
  a.set("ids", Json::parse("[" + std::to_string(model) + "]"));
  a.set("component", "animator");
  const std::string an = R"({"rest":{"Hips":{"position":[0,1,0]},"Hips/Arm":{}},"autoplay":")" + std::string(autoplay) + "\",\"clips\":[" +
                         clip("idle", 1, 1, 0, "") + "," + clip("walk", 0.5, 2, 20, R"({"t":0.25,"name":"step"})") + "," + clip("run", 0.25, 4, 40, "") + "," +
                         clip("kick", 0.5, 3, 80, R"({"t":0.3,"name":"hit"})") + "]}";
  f.ed.scene().set_component(model, "animator", Json::parse(an));
  return hips;
}
double bone(Fixture& f, NodeId id, int k) {
  const auto t = prism::editor::node_trs(*f.ed.scene().get(id));
  return k == 0 ? t.position.x : k == 1 ? t.position.y : t.rotation.x;
}
}  // namespace

TEST_CASE("script: 클립을 틀고 섞고, 사건을 받고, 멈추면 포즈가 풀린다") {
  Fixture f;
  f.file("p.ts", R"(export default class extends Script {
  start() { this.node.animator.play('idle'); ui.set('clips', this.node.animator.clips.join()); this.steps = 0; }
  update() {
    const want = ui.get('want');
    if (want && want !== this.did) { this.did = want; if (want === 'kick') this.node.animator.play('kick', {loop: false, then: 'idle', fade: 0.1}); else this.node.animator.play(want, {fade: 0.2}); }
    ui.set('state', this.node.animator.state());
  }
  onAnimation(name, info) { ui.set('last', name + ':' + info.clip); if (name === 'step') ui.set('steps', ++this.steps); if (name === 'hit') ui.set('hit', true); if (name === 'end') ui.set('ended', info.clip); }
})");
  const NodeId hips = animated(f, "p.ts");
  const NodeId arm = f.ed.scene().get(hips)->children[0];
  const Json before = f.ed.scene().to_json();
  f.play();
  f.frames(5);
  CHECK_EQ(f.errors(), std::string());
  CHECK_EQ(f.text("clips"), std::string("idle,walk,run,kick"));
  CHECK(near(bone(f, hips, 1), 1, 1e-6));
  f.run("ui.state.set", R"({"key":"want","value":"walk"})");
  f.frames(7);  // 0.1초쯤: 반쯤 스며들었다
  CHECK(bone(f, hips, 1) > 1.2 && bone(f, hips, 1) < 1.8);
  f.frames(60);
  CHECK(near(bone(f, hips, 1), 2, 1e-6));
  CHECK(near(bone(f, arm, 2), 20, 1e-6));
  CHECK(near(f.state("steps").as_num(), 2, 0.1));  // 1.1초에 0.25, 0.75
  // 느린 프레임에서도 사건이 빠지지 않는다
  f.frames(5, 0.2);
  CHECK(near(f.state("steps").as_num(), 4, 0.1));
  // 한 번 차고 idle로
  f.run("ui.state.set", R"({"key":"want","value":"kick"})");
  f.frames(26);
  CHECK(near(bone(f, hips, 1), 3, 1e-6));
  CHECK(f.state("hit").as_bool());
  f.frames(30);
  CHECK_EQ(f.text("ended"), std::string("kick"));
  CHECK(near(bone(f, hips, 1), 1, 1e-6));
  CHECK_EQ(f.errors(), std::string());
  // 포즈는 JSON으로 볼 때 transform에 보이고, 끝나면 편집하던 씬 그대로
  CHECK(near(f.ed.scene().node_json(hips)["components"]["transform"]["position"][1].as_num(), 1, 1e-6));
  f.run("play.stop", R"({"keep":"none"})");
  CHECK(f.ed.scene().to_json() == before);
}

TEST_CASE("script: 빠르기로 섞기, 상체만 다른 동작, 처음 재생할 클립, 없는 클립 오류") {
  Fixture f;
  f.file("b.ts", R"(export default class extends Script {
  start() { this.node.animator.play([[6, 'run'], [0, 'idle'], [2, 'walk']], {fade: 0}); }
  update() {
    this.node.animator.value(ui.get('speed') ?? 0);
    if (ui.get('wave') && !this.waved) { this.waved = true; this.node.animator.play('kick', {layer: 1, mask: 'Arm', loop: false, fade: 0.1}); }
  }
})");
  const NodeId hips = animated(f, "b.ts");
  const NodeId arm = f.ed.scene().get(hips)->children[0];
  f.play();
  f.frames(1);  // 첫 프레임이 게임 상태 값을 비운다
  f.run("ui.state.set", R"({"key":"speed","value":1})");
  f.frames(4);
  CHECK(near(bone(f, hips, 1), 1.5, 1e-6));  // idle과 walk의 가운데
  f.run("ui.state.set", R"({"key":"speed","value":4})");
  f.frames(2);
  CHECK(near(bone(f, hips, 1), 3, 1e-6));  // walk와 run의 가운데
  f.run("ui.state.set", R"({"key":"speed","value":0})");
  f.run("ui.state.set", R"({"key":"wave","value":true})");
  f.frames(15);
  CHECK(near(bone(f, hips, 1), 1, 1e-6));   // 온몸은 그대로
  CHECK(near(bone(f, arm, 2), 80, 1e-4));   // 팔만
  f.frames(40);
  CHECK(near(bone(f, arm, 2), 0, 1e-4));    // 끝나면 스며 나간다
  CHECK_EQ(f.errors(), std::string());
  f.run("play.stop");

  Fixture g;
  g.file("n.ts", "export default class extends Script { start() { this.node.animator.play('dance'); } }");
  const NodeId h2 = animated(g, "n.ts", "walk");
  g.play();
  g.frames(3);
  CHECK(near(bone(g, h2, 1), 2, 1e-6));  // 스크립트 없이도 처음 클립은 돈다
  CHECK(g.errors().find("없는 클립: dance") != std::string::npos);
}

TEST_CASE("script: 뼈대 캐릭터 100명의 CPU 시간") {
  Fixture f;
  f.file("m.ts", "export default class extends Script { start() { this.node.animator.play([[0, 'idle'], [2, 'walk']], {value: 1}); } }");
  const NodeId hips = animated(f, "m.ts");
  const NodeId top = f.ed.scene().get(f.ed.scene().get(hips)->parent)->parent;
  // 관절을 60개로 늘린다
  NodeId parent = hips;
  Json an = f.comp(f.ed.scene().get(hips)->parent, "animator");
  Json clips = an["clips"];
  std::string path = "Hips";
  for (int i = 0; i < 58; ++i) {
    const std::string name = "b" + std::to_string(i);
    if (i % 8 == 0) { parent = hips; path = "Hips"; }
    parent = f.make((R"({"shape":"empty","name":")" + name + R"(","position":[0,0.1,0],"parent":)" + std::to_string(parent) + "}").c_str());
    path += "/" + name;
    for (Json& c : clips.arr()) {
      Json ch = c["channels"];
      ch.push(Json::parse(R"({"path":")" + path + R"(","prop":"rotation","keys":[{"t":0,"v":[0,0,0]},{"t":0.2,"v":[20,5,0]},{"t":0.4,"v":[0,0,0]}]})"));
      c.set("channels", std::move(ch));
    }
  }
  an.set("clips", std::move(clips));
  f.ed.scene().set_component(f.ed.scene().get(hips)->parent, "animator", an);
  const Json tree = f.ed.scene().export_subtree(top);
  for (int i = 0; i < 99; ++i) f.ed.scene().import_subtree(tree, 0);
  f.play();
  f.frames(10);
  const auto t0 = std::chrono::steady_clock::now();
  f.frames(120);
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 120;
  std::printf("  뼈대 100명 × 관절 60개: 플레이 전체 %.2f ms/프레임\n", ms);
  CHECK_EQ(f.errors(), std::string());
}

TEST_CASE("script: 힘과 모양 질의, 충돌 층, 얇은 트리거를 지나는 빠른 공") {
  Fixture f;
  f.run("physics.layer.add", R"({"name":"유령"})");
  f.run("physics.layer.add", R"({"name":"적"})");
  f.run("physics.layer.pair", R"({"a":"유령","b":"기본","collide":false})");
  f.file("q.ts", R"(export default class extends Script {
  start() {
    ui.set('near', physics.overlapSphere([10, 1, 0], 3).map((n) => n.name).sort().join());
    ui.set('foe', physics.overlapBox([10, 1, 0], 6, {layers: '적'}).map((n) => n.name).join());
    const h = physics.sweepSphere([10, 8, 0], 0.5, [0, -20, 0]);
    ui.set('sweep', h.node.name); ui.set('far', h.distance);
    ui.set('all', physics.raycastAll([10, 8, 0], [0, -1, 0], 20).map((x) => x.node?.name ?? '땅').join());
    ui.set('trigger', physics.overlapSphere([0, 1, -20], 1, {triggers: true}).map((n) => n.name).join());
    ui.set('masked', physics.raycast([10, 8, 0], [0, -1, 0], 20, {layers: ['유령']}) === null);
    try { physics.overlapSphere([0, 0, 0], 1, {layers: 'x'}); } catch (e) { ui.set('bad', e.message); }
    this.ball = scene.find('Ball');
    this.ball.velocity = [0, 0, -150];
    scene.find('Off').impulse([0, 0, 4], [1, 5, 20]);
  }
  fixedUpdate() { scene.find('Push').addForce([20, 0, 0]); scene.find('Spin').addTorque([0, 0.25, 0]); }
})");
  f.file("goal.ts", "export default class extends Script { onContact(o, c) { if (c.trigger) ui.set('goal', o.name); } }");
  auto body = [&](const char* name, const char* shape, const char* at, const char* extra = "") {
    return f.make((std::string(R"({"shape":")") + shape + R"(","name":")" + name + R"(","components":{"transform":{"position":)" + at + R"(},"collider":{)" + extra + R"(},"body":{"gravity":0}}})").c_str());
  };
  f.make(R"({"shape":"empty","name":"Main","components":{"script":{"file":"q.ts"}}})");
  f.make(R"({"shape":"box","name":"Goal","components":{"transform":{"position":[0,1,-20],"scale":[4,2,0.05]},"collider":{"trigger":true},"script":{"file":"goal.ts"}}})");
  body("Ball", "sphere", "[0,1,0]");
  body("A", "box", "[10,1,0]");
  body("B", "box", "[11.5,1,0]", R"("layer":"적")");
  const NodeId push = body("Push", "box", "[0,5,20]"), spin = body("Spin", "box", "[0,5,30]"), off = body("Off", "box", "[0,5,20.0]", R"("layer":"유령")");
  f.play();
  f.frames(1);
  CHECK_EQ(f.errors(), std::string());
  CHECK_EQ(f.text("near"), std::string("A,B"));
  CHECK_EQ(f.text("foe"), std::string("B"));
  CHECK_EQ(f.text("sweep"), std::string("A"));
  CHECK(near(f.state("far").as_num(), 6, 1e-3));
  CHECK_EQ(f.text("all"), std::string("A,땅"));
  CHECK_EQ(f.text("trigger"), std::string("Goal"));
  CHECK(f.state("masked").as_bool());
  CHECK(f.state("bad").as_str().find("없는 충돌 층") != std::string::npos);
  f.frames(59);
  CHECK_EQ(f.text("goal"), std::string("Ball"));  // 150 m/s로 5 cm 트리거를 지났다
  CHECK(near(f.pos(push, 0), 10, 0.6));  // 20 N, 1 kg, 1초
  CHECK(near(prism::xf::get(prism::editor::node_trs(*f.ed.scene().get(push)).rotation, 1), 0, 1e-6));  // 겹친 유령과 부딪히지 않는다
  CHECK(std::abs(prism::editor::node_trs(*f.ed.scene().get(spin)).rotation.y) > 30);
  CHECK(std::abs(prism::editor::node_trs(*f.ed.scene().get(off)).rotation.y) > 30);  // 옆을 치면 돈다
  f.run("play.stop", R"({"keep":"none"})");
  // 저장, 되돌리기, 명령으로 찾기
  const auto back = prism::editor::Scene::from_json(f.ed.scene().to_json());
  CHECK_EQ(prism::editor::layer_index(back, "적"), 2);
  CHECK_EQ(f.run("physics.query", R"({"shape":"sphere","at":[10,1,0],"radius":3,"layers":["적"]})")["count"].as_num(), 1.0);
  f.run("physics.layer.remove", R"({"name":"유령"})");
  CHECK_EQ(f.run("physics.layer.list")["off"].size(), size_t(0));
  f.run("edit.undo");
  CHECK_EQ(f.run("physics.layer.list")["off"].size(), size_t(1));
}
