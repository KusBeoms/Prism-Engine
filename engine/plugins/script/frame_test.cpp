// 게임 틀 검사 (3단계): 플레이어별 입력, 키 바꾸기, 저장, 태그, 풀, 트윈, 카메라. script_test.cpp와 같은 실행 파일이다.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <new>
#include <string>

#include "check.hpp"
#include "fixture.hpp"
#include "prism/editor/game_save.hpp"

namespace {
std::atomic<uint64_t> g_allocs{0};
namespace fs = std::filesystem;

struct Dir {  // 검사마다 새 폴더
  fs::path path;
  explicit Dir(const char* name) : path(fs::temp_directory_path() / (std::string("prism_frame_") + name)) {
    fs::remove_all(path);
    fs::create_directories(path);
  }
  ~Dir() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};
fs::path only_file(const fs::path& dir, const char* name) {
  for (const auto& e : fs::recursive_directory_iterator(dir))
    if (e.path().filename() == name) return e.path();
  return {};
}
}  // namespace

// 메모리를 잡은 수를 센다 (풀 검사)
void* operator new(std::size_t n) {
  g_allocs.fetch_add(1, std::memory_order_relaxed);
  if (void* p = std::malloc(n ? n : 1)) return p;
  throw std::bad_alloc();
}
// gcc의 stable_sort는 nothrow 판으로 받고 보통 delete로 돌려준다. 짝이 맞게 함께 바꾼다
void* operator new(std::size_t n, const std::nothrow_t&) noexcept {
  try {
    return operator new(n);
  } catch (...) {
    return nullptr;
  }
}
void operator delete(void* p, const std::nothrow_t&) noexcept { std::free(p); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

TEST_CASE("입력: 화면의 스틱과 단추는 같은 동작 이름으로 들어온다") {
  Fixture f;
  f.file("t.ts", R"TS(export default class extends Script {
  update() {
    ui.set('v', input.value('forward').toFixed(2) + ' ' + input.player(1).down('jump') + ' ' + input.player(2).down('jump') + ' ' + input.down('jump'));
    if (input.pressed('jump')) ui.set('hit', (this.n = (this.n ?? 0) + 1));
  }
})TS");
  f.make(R"({"components":{"script":{"file":"t.ts"}}})");
  f.play();
  f.frames(1);
  auto send = [&](const char* events) { f.run("input.send", (std::string("{\"events\":[") + events + "]}").c_str()); f.frames(1); };
  send(R"(["action","forward",0.6],["action","jump",1,2])");  // 두 손가락, 두 플레이어
  CHECK_EQ(f.text("v"), std::string("0.60 false true true"));
  send(R"(["key","KeyW",1])");  // 키와 함께면 큰 쪽
  CHECK_EQ(f.text("v"), std::string("1.00 false true true"));
  send(R"(["key","KeyW",0],["action","jump",0,2])");
  CHECK_EQ(f.text("v"), std::string("0.60 false false false"));
  send(R"(["action","jump",1,9],["action","none",1],["action","forward",7])");  // 없는 자리와 이름은 버리고 세기는 1까지
  CHECK_EQ(f.text("v"), std::string("1.00 false false false"));
  send(R"(["release"])");
  CHECK_EQ(f.text("v"), std::string("0.00 false false false"));
  CHECK_EQ(f.state("hit").as_num(), 1.0);
}

TEST_CASE("입력: 패드 진동은 창이 꺼내 가고 재생이 끝나면 멈춘다") {
  Fixture f;
  f.file("r.ts", R"TS(export default class extends Script {
  update() {
    if (input.pressed('jump')) input.player(2).rumble(2, 0.5, 0.25);
    if (input.pressed('use')) input.rumble();
  }
})TS");
  f.make(R"({"components":{"script":{"file":"r.ts"}}})");
  f.play();
  f.frames(1);
  auto& in = f.ed.game_input();
  in.take_rumble();
  in.pad_connected(1, true);
  f.run("input.send", R"({"events":[["action","jump",1]]})");
  f.frames(2);  // 한 번 부르면 한 번만 나온다
  auto r = in.take_rumble();
  CHECK_EQ(r.size(), size_t(1));
  if (r.size() == 1) CHECK(r[0].pad == 1 && r[0].strong == 1 && r[0].weak == 0.25 && r[0].seconds == 0.5);
  f.run("input.send", R"({"events":[["action","use",1]]})");
  f.frames(1);
  const std::string out = f.run("input.send", R"({"events":[]})").stringify();
  CHECK(out.find(R"("rumble":[[0,1,1,0.2],[1,1,1,0.2]])") != std::string::npos);  // 모두
  CHECK(in.take_rumble().empty());
  f.run("play.stop", "{}");
  r = in.take_rumble();
  CHECK(!r.empty() && r[0].seconds == 0);
}

TEST_CASE("입력: 패드 넷은 플레이어 넷의 것이고 키보드는 한 사람의 것이다") {
  Fixture f;
  f.file("p.ts", R"TS(export default class extends Script {
  start() {
    this.log = [];
    input.onPad((player, on) => { this.log.push(`${player}${on ? '+' : '-'}`); ui.set('log', this.log.join(' ')); });
  }
  update() {
    ui.set('v', [0, 1, 2, 3, 4].map((i) => (i ? input.player(i) : input).value('forward').toFixed(2)).join(' '));
    if (input.player(2).pressed('jump')) ui.set('jump', (ui.get('jump') ?? 0) + 1);
    ui.set('pads', input.pads.join(','));
    if (input.pressed('use')) input.keyboard(3);
  }
})TS");
  f.make(R"({"components":{"script":{"file":"p.ts"}}})");
  f.play();
  f.frames(1);
  f.run("input.send", R"({"events":[["key","KeyW",1],["axis",1,-1,1],["pad",12,0.5,3]]})");
  f.frames(1);
  CHECK_EQ(f.text("v"), std::string("1.00 1.00 1.00 0.00 0.50"));
  CHECK_EQ(f.text("pads"), std::string("2,4"));
  CHECK_EQ(f.text("log"), std::string("2+ 4+"));
  f.run("input.send", R"({"events":[["pad",0,1,1]]})");
  f.frames(3);
  CHECK_EQ(f.state("jump").as_num(), 1.0);
  // 뽑히면 누르던 것이 떼어지고 알린다. 다시 꽂으면 같은 자리
  f.run("input.send", R"({"events":[["plug",1,0]]})");
  f.frames(1);
  CHECK_EQ(f.text("v"), std::string("1.00 1.00 0.00 0.00 0.50"));
  f.run("input.send", R"({"events":[["plug",1,1]]})");
  f.frames(1);
  CHECK_EQ(f.text("log"), std::string("2+ 4+ 2- 2+"));
  // 키보드를 3번에게
  f.run("input.send", R"({"events":[["key","KeyE",1]]})");
  f.frames(2);
  CHECK_EQ(f.text("v"), std::string("1.00 0.00 0.00 1.00 0.50"));
  CHECK_EQ(f.errors(), std::string());
}

TEST_CASE("입력: 게임 중에 바꾼 키는 저장되고, 프로젝트의 표는 그대로다") {
  Dir dir("bind");
  const char* text = R"TS(export default class extends Script {
  update() {
    ui.set('keys', input.keys('jump').join(','));
    if (input.pressed('jump')) ui.set('jumped', true);
    if (input.pressed('use')) input.rebind('jump').then((k) => ui.set('got', k));
    if (input.pressed('fire')) input.bind('jump', null);
  }
})TS";
  {
    Fixture f;
    f.ed.use_data_dir(dir.path.string());
    f.file("k.ts", text);
    f.make(R"({"components":{"script":{"file":"k.ts"}}})");
    f.play();
    f.frames(1);
    CHECK_EQ(f.text("keys"), std::string("Space,Pad0"));
    f.run("input.send", R"({"events":[["key","KeyE",1]]})");
    f.frames(1);
    f.run("input.send", R"({"events":[["key","KeyE",0],["key","KeyJ",1]]})");
    f.frames(2);
    CHECK_EQ(f.text("got"), std::string("KeyJ"));
    CHECK_EQ(f.text("keys"), std::string("KeyJ,Pad0"));
    CHECK(f.state("jumped").is_null());  // 바꾸려고 누른 것은 뛰기가 아니다
    f.run("input.send", R"({"events":[["key","KeyJ",0],["key","Space",1]]})");
    f.frames(1);
    CHECK(f.state("jumped").is_null());
    f.run("play.stop", R"({"keep":"none"})");
    CHECK_EQ(f.run("input.get")["actions"]["jump"][0].as_str() == "Space", true);
  }
  Fixture g;
  g.ed.use_data_dir(dir.path.string());
  g.file("k.ts", text);
  g.make(R"({"components":{"script":{"file":"k.ts"}}})");
  g.play();
  g.frames(1);
  CHECK_EQ(g.text("keys"), std::string("KeyJ,Pad0"));
  g.run("input.send", R"({"events":[["key","KeyE",1]]})");
  g.frames(1);
  g.run("input.send", R"({"events":[["key","Escape",1]]})");  // 그만두기
  g.frames(2);
  CHECK_EQ(g.text("keys"), std::string("KeyJ,Pad0"));
  g.run("input.send", R"({"events":[["button",0,1]]})");
  g.frames(2);
  CHECK_EQ(g.text("keys"), std::string("Space,Pad0"));
  CHECK_EQ(g.errors(), std::string());
}

TEST_CASE("저장: 칸, 판 올리기, 비우기, 명령") {
  Dir dir("save");
  Fixture f;
  f.ed.use_data_dir(dir.path.string());
  f.file("s.ts", R"TS(export default class extends Script {
  start() {
    ui.set('coins', save.get('coins', 0));
    save.set('coins', save.get('coins', 0) + 5);
    save.set('list', [1, {a: 2}]);
    ui.set('had', save.open('two'));
    save.set('name', '둘째');
    ui.set('slots', save.slots().map((s) => s.slot).join(','));
    try { save.open('../x'); } catch (e) { ui.set('bad', true); }
    try { save.open('settings'); } catch (e) { ui.set('bad2', true); }
  }
})TS");
  f.make(R"({"components":{"script":{"file":"s.ts"}}})");
  f.play();
  f.frames(1);
  CHECK_EQ(f.state("coins").as_num(), 0.0);
  CHECK(!f.state("had").as_bool());
  CHECK(f.state("bad").as_bool() && f.state("bad2").as_bool());
  std::string why;
  f.run("game.save.put", R"({"slot":"main","data":{}})", "editor", &why);
  CHECK(!why.empty());  // 도는 동안에는 게임이 쓴다
  f.run("play.stop", R"({"keep":"none"})");
  const Json list = f.run("game.save.list");
  CHECK_EQ(list["slots"].size(), size_t(2));
  CHECK_EQ(f.run("game.save.get", R"({"slot":"main"})")["data"].num("coins", 0), 5.0);
  f.play();
  f.frames(1);
  CHECK_EQ(f.state("coins").as_num(), 5.0);
  CHECK(f.state("had").as_bool());
  f.run("play.stop", R"({"keep":"none"})");

  // 쓰다 꺼져 반만 남은 파일: 앞 저장을 읽는다
  const fs::path file = only_file(dir.path, "save-main.json");
  CHECK(!file.empty());
  std::ofstream(file, std::ios::trunc) << "{\"version\":1,\"data\":{\"coi";
  CHECK_EQ(f.run("game.save.get", R"({"slot":"main"})")["data"].num("coins", 0), 5.0);
  // 깨진 파일이 성한 앞 저장을 덮지 않는다
  f.run("game.save.put", R"({"slot":"main","version":1,"data":{"coins":70}})");
  std::ofstream(file, std::ios::trunc) << "x";
  CHECK_EQ(f.run("game.save.get", R"({"slot":"main"})")["data"].num("coins", 0), 5.0);

  // 판 올리기
  f.run("game.save.put", R"({"slot":"main","version":1,"data":{"gold":7}})");
  f.file("s.ts", R"TS(export default class extends Script {
  start() {
    save.version(2, (old, from) => ({coins: old.gold * 10, from}));
    ui.set('coins', save.get('coins'));
    ui.set('from', save.get('from'));
  }
})TS");
  f.play();
  f.frames(60);
  CHECK_EQ(f.state("coins").as_num(), 70.0);
  CHECK_EQ(f.state("from").as_num(), 1.0);
  CHECK_EQ(f.errors(), std::string());
  f.run("play.stop", R"({"keep":"none"})");
  CHECK_EQ(f.run("game.save.get", R"({"slot":"main"})").num("version", 0), 2.0);
  // 더 새로운 판은 덮지 않는다
  f.run("game.save.put", R"({"slot":"main","version":9,"data":{"coins":1}})");
  f.play();
  f.frames(2);
  CHECK(f.errors().find("더 새로운 판") != std::string::npos);
  f.run("play.stop", R"({"keep":"none"})");
  CHECK_EQ(f.run("game.save.get", R"({"slot":"main"})").num("version", 0), 9.0);
  // 비우기: 목록에서 빠지고 마지막 저장은 파일로 남는다
  f.run("game.save.put", R"({"slot":"main"})");
  CHECK_EQ(f.run("game.save.list")["slots"].size(), size_t(1));
  CHECK(!only_file(dir.path, "save-main.json.gone").empty());
}

TEST_CASE("태그: 찾기가 바뀜을 따라가고 노드 수에 느려지지 않는다") {
  Fixture f;
  f.file("t.ts", R"TS(export default class extends Script {
  start() {
    const names = () => scene.withTag('enemy').map((n) => n.name).join(',');
    const out = [names()];
    const a = scene.find('A'), b = scene.find('B');
    b.addTag('enemy'); out.push(names());
    a.removeTag('enemy'); out.push(names());
    const c = b.clone(); out.push(String(scene.withTag('enemy').length));
    c.destroy(); out.push(names());
    out.push(String(b.hasTag('enemy')), String(a.hasTag('enemy')), String(scene.withTag('none').length));
    ui.set('out', out.join('|'));
  }
  update() {
    const t = Date.now();
    let n = 0;
    for (let i = 0; i < 2000; ++i) n += scene.withTag('enemy').length;
    ui.set('n', n);
  }
})TS");
  f.make(R"({"name":"A","components":{"tag":{"tags":["enemy","big"]}}})");
  f.make(R"({"name":"B"})");
  f.make(R"({"name":"T","components":{"script":{"file":"t.ts"}}})");
  const auto cost = [&] {
    f.play();
    f.frames(2);
    CHECK_EQ(f.text("out"), std::string("A|A,B|B|2|B|true|false|0"));
    CHECK_EQ(f.state("n").as_num(), 2000.0);
    double best = 1e9;
    for (int i = 0; i < 10; ++i) {
      f.frames(1);
      best = std::min(best, f.run("script.status").num("frame_ms", 0));
    }
    CHECK_EQ(f.errors(), std::string());
    f.run("play.stop", R"({"keep":"none"})");
    return best;
  };
  const double few = cost();
  for (int i = 0; i < 20000; ++i) f.ed.scene().create("n", 0, Json::object());
  const double many = cost();
  std::printf("  withTag 2000번: 노드 2개 %.2f ms, 20002개 %.2f ms\n", few, many);
  CHECK(many < few * 3 + 1);
}

TEST_CASE("풀: 총알 1000개를 되풀이해 써도 메모리를 더 잡지 않고 치워 둔 것은 없는 것과 같다") {
  Fixture f;
  f.file("bullet.ts", R"TS(export default class extends Script {
  start() { this.live = 0; }
  onTake() { this.live++; this.node.velocity = [0, 0, -20]; }
  onContact(other) { if (other?.name === 'Wall') { ui.set('hits', (ui.get('hits') ?? 0) + 1); this.node.release(); } }
})TS");
  f.file("gun.ts", R"TS(export default class extends Script {
  start() {
    this.pool = scene.pool(scene.find('Bullet'), {size: 1000, max: 1000});
    this.out = [];
  }
  update() {
    const mode = ui.get('mode');
    if (mode === 'one') { ui.set('mode', null); this.pool.take([0, 5, 0]); }
    if (mode === 'all') {
      for (let i = 0; i < 1000; ++i) this.out.push(this.pool.take([i % 50 * 2, 50 + (i / 50 | 0) * 2, 50]));
      while (this.out.length) this.out.pop().release();
    }
    if (mode === 'count') ui.set('count', [this.pool.size, this.pool.active, scene.withTag('bullet').length, physics.overlapSphere([0, 5, 0], 3, {layers: '기본'}).length].join(' '));
  }
})TS");
  f.make(R"({"name":"Bullet","shape":"sphere","position":[0,5,0],"components":{"state":{"hidden":true},"tag":{"tags":["bullet"]},"body":{"type":"dynamic","gravity":0},"collider":{"shape":"sphere","radius":0.1},"script":{"file":"bullet.ts"}}})");
  f.make(R"({"name":"Wall","shape":"box","position":[0,5,-4],"components":{"body":{"type":"static"},"collider":{"size":[4,4,0.5]}}})");
  f.make(R"({"name":"Gun","components":{"script":{"file":"gun.ts"}}})");
  auto mode = [&](const char* m) { f.run("ui.state.set", (std::string(R"({"key":"mode","value":)") + m + "}").c_str()); };
  f.play();
  f.frames(2);
  mode("\"count\"");
  f.frames(1);
  CHECK_EQ(f.text("count"), std::string("1000 0 1 0"));  // 태그는 본보기 하나만
  mode("\"one\"");
  f.frames(1);
  mode("\"count\"");
  f.frames(1);
  CHECK_EQ(f.text("count"), std::string("1000 1 2 1"));
  f.frames(40);
  CHECK_EQ(f.state("hits").as_num(), 1.0);
  CHECK_EQ(f.text("count"), std::string("1000 0 1 0"));

  const auto allocs = [&](int n) {
    const uint64_t before = g_allocs;
    f.frames(n);
    return double(g_allocs - before) / n;
  };
  mode("\"all\"");
  f.frames(5);
  const size_t nodes = f.ed.scene().size();
  const double memory = f.run("script.status").num("memory", 0);
  const double busy = allocs(60);
  const double after = f.run("script.status").num("memory", 0), ms = f.run("script.status").num("frame_ms", 0);
  mode("\"idle\"");
  f.frames(5);
  const double idle = allocs(60);
  std::printf("  1000개 꺼내고 넣기: %.2f ms, 메모리 잡기 프레임마다 %.0f번 (쉴 때 %.0f번), JS 메모리 %+.0f바이트\n", ms, busy, idle, after - memory);
  CHECK_EQ(f.ed.scene().size(), nodes);
  CHECK(busy < idle + 100);
  CHECK(after - memory < 20000);
  CHECK_EQ(f.errors(), std::string());
  f.run("play.stop", R"({"keep":"none"})");
  CHECK_EQ(f.ed.scene().size(), size_t(3));
  for (const auto& [id, n] : f.ed.scene().nodes()) CHECK(!n.off);
}

TEST_CASE("트윈: 자리·색·값, 되풀이, 바꿔 걸기, 없어진 노드") {
  Fixture f;
  f.file("w.ts", R"TS(export default class extends Script {
  async start() {
    const n = this.node, seen = [];
    tween.value('#000000', '#ffffff', 0.5, (c) => { this.color = c; }, {ease: 'linear'});
    tween.value(0, 10, 0.5, (v) => { this.v = v; }, {repeat: 1, yoyo: true, ease: 'linear'});
    tween(n, {position: [99, 0, 0]}, 9);
    const done = await tween(n, {position: [4, 0, 0], scale: [2, 2, 2]}, 0.5, {ease: 'back'}).done;
    ui.set('done', done);
    ui.set('color', this.color);
    ui.set('mid', this.v);
    const late = scene.create({name: 'gone'});
    const t = tween(late, {position: [1, 1, 1]}, 1);
    late.destroy();
    ui.set('gone', await t.done);
    for (const e of tween.eases) tween.value(0, 1, 0.1, (v) => { if (v === 1 && !seen.includes(e)) seen.push(e); }, {ease: e});
    await wait(0.6);
    ui.set('eases', seen.length === tween.eases.length);
    ui.set('end', this.v);
    try { tween(n, {position: 3}, 1); } catch (e) { ui.set('bad', true); }
  }
})TS");
  const NodeId a = f.make(R"({"position":[0,0,0],"components":{"script":{"file":"w.ts"}}})");
  f.play();
  f.frames(35);
  CHECK_EQ(f.text("color"), std::string("#ffffff"));
  CHECK(f.state("done").as_bool());
  CHECK(near(f.pos(a, 0), 4, 1e-6));
  CHECK(f.state("mid").as_num() > 9);
  f.frames(60);
  CHECK(f.state("gone").is_bool() && !f.state("gone").as_bool());
  CHECK(f.state("eases").as_bool());
  CHECK(near(f.state("end").as_num(), 0, 1e-6));
  CHECK(near(f.pos(a, 0), 4, 1e-6));
  CHECK(f.state("bad").as_bool());
  CHECK_EQ(f.errors(), std::string());
}

TEST_CASE("카메라: 화면을 나누면 화면마다 따로 움직인다") {
  Fixture f;
  f.file("s.ts", R"TS(export default class extends Script {
  start() {
    camera.position = [1, 2, 3];
    camera.split(2);
    camera.view(2).follow(this.node, {offset: [0, 0, 8], height: 0, wall: false, smooth: 0});
    try { camera.view(3); } catch (e) { ui.set('why', String(e.message)); }
  }
  update() {
    const m = ui.get('mode');
    if (!m) return;
    ui.set('mode', null);
    if (m === 'shake') camera.view(2).shake(0.5, 0.3);
    if (m === 'four') { camera.split(4); camera.view(4).position = [7, 7, 7]; camera.view(4).fov = 30; }
    if (m === 'rects') camera.split(2, {rects: [[0, 0, 1, 1], [0.7, 0.05, 0.25, 0.25]]});
    if (m === 'one') camera.split(1);
  }
})TS");
  f.make(R"({"position":[50,205,0],"components":{"script":{"file":"s.ts"}}})");
  auto mode = [&](const char* m) { f.run("ui.state.set", (std::string(R"({"key":"mode","value":")") + m + "\"}").c_str()); };
  auto p = [&]() -> const prism::editor::PlayInfo& { return f.ed.play(); };
  f.play();
  f.frames(3);
  CHECK_EQ(p().views, 2);
  CHECK(near(p().camera.eye.x, 1, 1e-6) && near(p().more[0].eye.x, 50, 1e-6) && near(p().more[0].eye.z, 8, 1e-6));
  CHECK(near(p().rects[0].w, 0.5, 1e-9) && near(p().rects[1].x, 0.5, 1e-9) && near(p().rects[1].h, 1, 1e-9));
  CHECK(f.text("why").find("없는 화면") != std::string::npos);
  mode("shake");
  double far = 0;
  for (int i = 0; i < 12; ++i) {
    f.frames(1);
    far = std::max(far, std::abs(p().more[0].eye.x - 50));
    CHECK(near(p().camera.eye.x, 1, 1e-6));  // 다른 화면은 흔들리지 않는다
  }
  CHECK(far > 0.02);
  mode("four");
  f.frames(2);
  CHECK(p().views == 4 && near(p().more[2].eye.x, 7, 1e-6) && near(p().more[2].fov, 30, 1e-6) && near(p().rects[3].y, 0.5, 1e-9));
  CHECK(near(p().more[1].eye.x, 1, 1e-6));  // 아직 정하지 않은 화면은 첫 화면이 보던 데
  mode("rects");
  f.frames(2);
  CHECK(p().views == 2 && near(p().rects[0].w, 1, 1e-9) && near(p().rects[1].x, 0.7, 1e-9));
  mode("one");
  f.frames(2);
  CHECK_EQ(p().views, 1);
  CHECK_EQ(f.errors(), std::string());
}

TEST_CASE("카메라: 따라가기, 벽에서 당기기, 넘어가기, 흔들림") {
  Fixture f;
  f.file("c.ts", R"TS(export default class extends Script {
  start() { camera.follow(this.node, {offset: [0, 3, 8], height: 0, smooth: 0.1}); }
  update() {
    const m = ui.get('mode');
    if (!m) return;
    ui.set('mode', null);
    if (m === 'move') this.node.position = [5, 205, 0];
    if (m === 'shake') camera.shake(0.5, 0.3);
    if (m === 'cut') { camera.blend(0.5, 'linear'); camera.position = [105, 208, 8]; camera.yaw = 90; }
    if (m === 'both') camera.follow([this.node, scene.find('Far')], {offset: [0, 10, 10], wall: false, smooth: 0});
    if (m === 'fov') { camera.fov = 40; this.node.position = [15, 205, 0]; }
  }
})TS");
  f.make(R"({"name":"Me","position":[0,205,0],"components":{"script":{"file":"c.ts"}}})");
  f.make(R"({"name":"Far","position":[45,205,0]})");
  auto mode = [&](const char* m) { f.run("ui.state.set", (std::string(R"({"key":"mode","value":")") + m + "\"}").c_str()); };
  auto eye = [&] { return f.ed.play().camera.eye; };
  f.play();
  f.frames(5);
  CHECK(near(eye().x, 0, 1e-6) && near(eye().y, 208, 1e-6) && near(eye().z, 8, 1e-6));
  mode("move");
  f.frames(2);
  CHECK(eye().x > 0.3 && eye().x < 3);  // 조금 뒤따른다
  f.frames(90);
  CHECK(near(eye().x, 5, 0.01));
  mode("shake");
  double far = 0;
  for (int i = 0; i < 12; ++i) {
    f.frames(1);
    far = std::max(far, std::abs(eye().x - 5));
  }
  CHECK(far > 0.02 && far < 0.6);
  f.frames(20);
  CHECK(near(eye().x, 5, 0.01) && near(eye().y, 208, 0.01));  // 제자리로
  mode("cut");
  f.frames(15);
  CHECK(near(eye().x, 55, 4));
  f.frames(30);
  CHECK(near(eye().x, 105, 1e-6) && near(f.ed.play().camera.yaw, 90, 1e-6));  // 따라가기는 풀렸다
  mode("both");
  f.frames(3);
  CHECK(near(eye().x, 25, 0.01) && eye().z > 25);  // 둘 다 보이게 물러난다
  mode("fov");
  f.frames(3);
  CHECK(near(eye().x, 30, 0.01) && near(f.ed.play().camera.fov, 40, 1e-6));  // 화각만 바꾸면 따라가기는 이어진다
  CHECK_EQ(f.errors(), std::string());
  f.run("play.stop", R"({"keep":"none"})");
  // 뒤에 벽 (도시 건물과 겹치지 않게 높은 곳에서 본다)
  f.make(R"({"name":"Wall","shape":"box","position":[0,205,4],"components":{"body":{"type":"static"},"collider":{"size":[20,20,1]}}})");
  f.play();
  f.frames(5);
  CHECK(eye().z < 3.5 && eye().z > 2);
  f.run("play.stop", R"({"keep":"none"})");
}
