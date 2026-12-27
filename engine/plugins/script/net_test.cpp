// 온라인: 에디터 여러 개를 중계 서버 흉내(Hub)로 이어 방, 나누는 노드, 예측을 본다
#include <cmath>
#include <memory>
#include <vector>

#include "fixture.hpp"
#include "check.hpp"

namespace {

// 중계 서버가 하는 일 그대로: 방 하나, 0번이 방장
struct Hub {
  std::vector<std::unique_ptr<Fixture>> all;
  std::vector<Json> in;
  std::vector<int> number;  // 컴퓨터 → 방 안 번호 (-1이면 밖)
  int count = 0;
  double sent[2] = {0, 0};  // 방장과 손님이 보낸 바이트

  Fixture& add() {
    all.push_back(std::make_unique<Fixture>());
    in.push_back(Json::array());
    number.push_back(-1);
    all.back()->run("net.server.set", R"({"url":"ws://localhost:7777"})");
    return *all.back();
  }
  void give(size_t i, const std::string& text) {
    Json e = Json::array();
    e.push(std::string("text"));
    e.push(text);
    in[i].push(std::move(e));
  }
  void drop(size_t i) {
    const int who = number[i];
    if (who < 0) return;
    number[i] = -1;
    for (size_t k = 0; k < all.size(); ++k)
      if (number[k] >= 0) give(k, "{\"out\":" + std::to_string(who) + "}");
  }
  void frame(double dt = 1.0 / 60) {
    for (size_t i = 0; i < all.size(); ++i) {
      Json a = Json::object();
      a.set("in", std::move(in[i]));
      in[i] = Json::array();
      const Json r = all[i]->run("net.pump", a);
      if (r.flag("close", false)) drop(i);
      if (r.has("open")) {
        std::string peers;
        for (const int n : number)
          if (n >= 0) peers += (peers.empty() ? "" : ",") + std::to_string(n);
        number[i] = count++;
        Json e = Json::array();
        e.push(std::string("open"));
        in[i].push(std::move(e));
        give(i, "{\"room\":\"K7QM2P\",\"you\":" + std::to_string(number[i]) + ",\"peers\":[" + peers + "]}");
        for (size_t k = 0; k < all.size(); ++k)
          if (k != i && number[k] >= 0) give(k, "{\"in\":" + std::to_string(number[i]) + "}");
      }
      for (const Json& s : r["send"].arr()) {
        const std::string& t = s.as_str();
        sent[number[i] != 0] += double(t.size());
        const size_t gap = t.find(' ');
        const std::string to = t.substr(0, gap), body = std::to_string(number[i]) + t.substr(gap);
        for (size_t k = 0; k < all.size(); ++k)
          if (k != i && number[k] >= 0 && (to == "*" || to == std::to_string(number[k]))) give(k, body);
      }
      all[i]->ed.play_tick(dt);
    }
  }
  void frames(int n) {
    for (int i = 0; i < n; ++i) frame();
  }
};

void event(Fixture& f, const char* name, const std::string& data = "null") {
  if (const std::string e = f.errors(); !e.empty()) std::printf("  %s\n", e.c_str());
  f.run("script.event", Json::parse(std::string("{\"name\":\"") + name + "\",\"data\":" + data + "}"));
}

const char* kGame = R"(
export default class Game extends Script {
  start() {
    this.body = scene.find('Body');
    this.pawns = new Map();
    this.log = [];
    ui.on('host', async () => { ui.set('room', await net.host({players: 8})); });
    ui.on('join', async (code) => { try { await net.join(code); ui.set('joined', net.players); } catch (e) { ui.set('why', e.message); } });
    ui.on('leave', () => net.leave());
    ui.on('say', (x) => net.send('say', x));
    ui.on('kill', (name) => scene.find(name).destroy());
    net.on('say', (x, from) => { this.log.push(`${from}:${x}`); ui.set('log', this.log); });
    net.onJoin((p) => { this.log.push('+' + p); ui.set('log', this.log); if (net.isHost) this.add(p); });
    net.onLeave((p) => { this.log.push('-' + p); ui.set('log', this.log); this.pawns.get(p)?.node.destroy(); this.pawns.delete(p); });
    net.onEnd((why) => ui.set('end', why));
    if (net.isHost) this.add(0);
  }
  add(p) { this.pawns.set(p, net.spawn(this.body, {at: [p * 2, 1, 0], player: p, values: {hp: 100}})); }
  update() { ui.set('me', [net.state, net.me, net.players.length]); }
}
)";

// 입력은 화면에서 주는 {x, z, jump}. 걸은 자취를 화면 값으로 남긴다
const char* kPawn = R"(
export default class Pawn extends Script {
  start() {
    const me = net.of(this.node);
    if (!me) return;
    this.me = me;
    this.node.visible = true;
    this.hero = this.node.character({radius: 0.35, height: 1.8});
    this.want = {x: 0, z: 0, jump: false};
    if (me.mine) ui.on('want', (w) => { this.want = w; });
    ui.on('hurt', () => { if (net.isHost) me.values.hp -= 10; });
    ui.on('push', (x) => { if (net.isHost && me.player === 1) this.hero.teleport(x, 0, 5); });
    net.control(this.node, {
      state: {steps: 0},
      input: () => this.want,
      step: (i, dt, s) => {
        this.hero.move(i.x * 5, i.z * 5);
        if (i.jump && this.hero.grounded) this.hero.jump(5);
        s.steps++;
      },
    });
  }
  update() {
    if (!this.me) return;
    const p = this.node.worldPosition;
    ui.set('p' + this.me.player, [p.x, p.y, p.z, this.me.values.hp, net.corrections(this.node), this.me.velocity.length()]);
  }
}
)";

void game(Fixture& f) {
  f.file("game.js", kGame);
  f.file("pawn.js", kPawn);
  f.make(R"({"name":"Floor","shape":"box","select":false,"components":{"transform":{"position":[0,-0.5,0],"scale":[200,1,200]},"body":{"type":"static"},"collider":{}}})");
  f.make(R"({"name":"Game","select":false,"components":{"script":{"file":"game.js"}}})");
  f.make(R"({"name":"Body","shape":"box","select":false,"position":[0,-50,0],"components":{"script":{"file":"pawn.js"}}})");
  f.make(R"({"name":"Ball","shape":"box","select":false,"position":[0,3,-6],"components":{"body":{"type":"dynamic"},"collider":{"shape":"sphere"},"script":{"file":"ball.js"}}})");
  f.file("ball.js", R"(
export default class Ball extends Script {
  start() {
    this.net = net.sync(this.node, {score: 0});
    ui.on('kick', () => { if (net.isHost) { this.node.velocity = [4, 3, 0]; this.node.angularVelocity = [90, 200, 40]; this.net.values.score++; } });
  }
  update() { const p = this.node.worldPosition, r = this.node.rotation; ui.set('ball', [p.x, p.y, p.z, this.net.values.score, r.x, r.y, r.z]); }
}
)");
  f.play();
  f.frames(1);  // 첫 프레임에 스크립트가 시작한다
}

double at(Fixture& f, const char* key, size_t i) {
  const Json v = f.state(key);
  return v.is_arr() && i < v.size() ? v[i].as_num() : NAN;
}

}  // namespace

TEST_CASE("온라인: 혼자와 방, 글과 값") {
  Hub hub;
  Fixture &a = hub.add(), &b = hub.add(), &c = hub.add();
  for (Fixture* f : {&a, &b, &c}) game(*f);
  event(a, "want", R"({"x":1,"z":0,"jump":false})");
  hub.frames(60);
  CHECK(near(at(a, "p0", 0), 5, 0.3));  // 혼자서도 같은 스크립트로 걷는다
  event(a, "want", R"({"x":0,"z":0,"jump":false})");
  event(a, "host");
  hub.frames(5);
  CHECK_EQ(a.text("room"), std::string("K7QM2P"));
  event(b, "join", "\"k7qm2p \"");
  hub.frames(10);
  event(c, "join", "\"K7QM2P\"");
  hub.frames(90);  // 떨어져 바닥에 설 때까지
  CHECK_EQ(b.state("joined").stringify(), std::string("[0,1]"));
  CHECK_EQ(c.state("me").stringify(), std::string(R"(["guest",2,3])"));
  // 셋 모두에 캐릭터 셋이 있고 자리가 같다 (손님이 혼자 할 때 만든 것은 없어졌다)
  for (Fixture* f : {&a, &b, &c})
    for (const char* p : {"p0", "p1", "p2"}) CHECK(near(at(*f, p, 0), at(a, p, 0), 0.01) && near(at(*f, p, 1), at(a, p, 1), 0.01));
  // 글: 손님은 방장에게, 방장은 모두에게
  event(b, "say", "\"hi\"");
  hub.frames(3);
  event(a, "say", "\"all\"");
  hub.frames(3);
  CHECK_EQ(a.state("log").stringify(), std::string(R"(["+1","+2","1:hi"])"));
  CHECK_EQ(c.state("log").stringify(), std::string(R"(["+0","+1","0:all"])"));
  // 값
  event(a, "hurt");
  hub.frames(8);
  CHECK(at(c, "p1", 3) == 90 && at(b, "p0", 3) == 90);
  // 나감
  event(b, "leave");
  hub.frames(8);
  CHECK_EQ(b.text("end"), std::string("나감"));
  CHECK_EQ(a.state("me").stringify(), std::string(R"(["host",0,2])"));
  CHECK_EQ(c.state("log").stringify(), std::string(R"(["+0","+1","0:all","-1"])"));
  event(a, "leave");
  hub.frames(8);
  CHECK_EQ(c.text("end"), std::string("방장이 나감"));
  CHECK_EQ(c.state("me").stringify(), std::string(R"(["off",0,1])"));
  for (Fixture* f : {&a, &b, &c}) CHECK_EQ(f->errors(), std::string());
}

TEST_CASE("온라인: 방장의 몸체를 부드럽게 따라간다") {
  Hub hub;
  Fixture &a = hub.add(), &b = hub.add(), &c = hub.add();
  for (Fixture* f : {&a, &b, &c}) game(*f);
  event(a, "host");
  hub.frames(60);
  b.run("net.sim.set", R"({"latency":100})");
  event(b, "join", "\"K7QM2P\"");
  hub.frames(90);
  event(a, "kick");
  std::vector<double> truth, seen;
  double turned = 0, before = at(b, "ball", 4);
  for (int i = 0; i < 180; ++i) {
    hub.frame();
    truth.push_back(at(a, "ball", 0));
    seen.push_back(at(b, "ball", 0));
    turned = std::max(turned, std::abs(at(b, "ball", 4) - before));
  }
  CHECK(at(b, "ball", 3) == 1);
  CHECK(truth.back() > 3 && turned > 5);
  // 같은 길을 늦게 따라간다: 가장 잘 맞는 늦음에서 어긋남이 작다
  double best = 1e9;
  int lag = 0;
  for (int k = 0; k < 40; ++k) {
    double worst = 0;
    for (size_t i = 40; i < seen.size(); ++i) worst = std::max(worst, std::abs(seen[i] - truth[i - size_t(k)]));
    if (worst < best) best = worst, lag = k;
  }
  std::printf("  공: 늦음 %d프레임, 어긋남 %.3f m\n", lag, best);
  CHECK(best < 0.06);
  CHECK(lag >= 11 && lag <= 22);
  // 늦게 온 사람도 지금 모습을 본다. 없앤 것은 그쪽에서도 없다
  event(a, "kill", "\"Ball\"");
  hub.frames(20);
  event(c, "join", "\"K7QM2P\"");
  hub.frames(20);
  CHECK_EQ(b.run("scene.find", R"({"query":"Ball"})").stringify(), c.run("scene.find", R"({"query":"Ball"})").stringify());
  for (Fixture* f : {&a, &b, &c}) CHECK_EQ(f->errors(), std::string());
}

TEST_CASE("온라인: 내 캐릭터는 바로 움직이고 다르면 맞춘다") {
  Hub hub;
  Fixture &a = hub.add(), &b = hub.add();
  for (Fixture* f : {&a, &b}) game(*f);
  event(a, "host");
  hub.frames(5);
  a.run("net.sim.set", R"({"latency":100})");
  b.run("net.sim.set", R"({"latency":100})");
  event(b, "join", "\"K7QM2P\"");
  hub.frames(60);
  const double x0 = at(b, "p1", 0);
  event(b, "want", R"({"x":1,"z":0,"jump":true})");
  hub.frames(4);
  CHECK(at(b, "p1", 0) > x0 + 0.15);        // 내 화면에서는 바로
  CHECK(near(at(a, "p1", 0), x0, 0.01));    // 방장에게는 아직
  hub.frames(116);
  event(b, "want", R"({"x":0,"z":0,"jump":false})");
  hub.frames(90);
  // 걷고 뛰어도 두 컴퓨터의 결과가 같아서 되돌린 적이 없다
  CHECK(near(at(b, "p1", 0), x0 + 10, 0.4));
  CHECK(near(at(a, "p1", 0), at(b, "p1", 0), 1e-3));
  CHECK(at(b, "p1", 4) == 0);
  // 방장이 다른 곳에 놓으면 따라간다
  event(a, "push", "-7");
  event(b, "want", R"({"x":0,"z":1,"jump":false})");
  hub.frames(60);
  event(b, "want", R"({"x":0,"z":0,"jump":false})");
  hub.frames(60);
  CHECK(at(b, "p1", 4) >= 1);
  CHECK(near(at(b, "p1", 0), -7, 0.01) && near(at(a, "p1", 0), -7, 0.01));
  CHECK(near(at(a, "p1", 2), at(b, "p1", 2), 1e-3));
  for (Fixture* f : {&a, &b}) CHECK_EQ(f->errors(), std::string());
}

TEST_CASE("온라인: 손님이 보낸 이상한 것은 버린다") {
  Hub hub;
  Fixture &a = hub.add(), &b = hub.add();
  for (Fixture* f : {&a, &b}) game(*f);
  event(a, "host");
  hub.frames(5);
  event(b, "join", "\"K7QM2P\"");
  hub.frames(30);
  const double x0 = at(a, "p0", 0), x1 = at(a, "p1", 0);
  // 남의 캐릭터 조종, 모양이 다른 입력, 너무 많은 입력, 방장만 보내는 글, 글이 아닌 것
  hub.give(0, R"(1 ["i",-1,1,[{"x":1,"z":0,"jump":true}]])");
  hub.give(0, R"(1 ["i",-2,"x",[1]])");
  hub.give(0, R"(1 ["i",-2,999999,[{"x":"far","z":null,"__proto__":{"y":1}},7,null,[]]])");
  hub.give(0, R"(1 ["s",1,[-1,9,9,9,9,9,9],[]])");
  hub.give(0, R"(1 ["-",-1])");
  hub.give(0, "1 {{{");
  hub.give(0, "1 null");
  hub.give(0, R"(1 ["e"])");
  hub.frames(20);
  CHECK(near(at(a, "p0", 0), x0, 1e-6) && near(at(a, "p1", 0), x1, 1e-3));
  // 입력을 한꺼번에 많이 보내도 시간보다 빨리 걷지 못한다
  std::string many = R"(1 ["i",-2,2000000,[)";
  for (int k = 0; k < 8; ++k) many += std::string(k ? "," : "") + R"({"x":1,"z":0,"jump":false})";
  many += "]]";
  for (int k = 0; k < 100; ++k) {
    std::string m = many;
    m.replace(m.find("2000000"), 7, std::to_string(2000000 + k * 8));
    hub.give(0, m);
  }
  hub.frames(30);
  CHECK(at(a, "p1", 0) < x1 + 5.0 * (30 + 32) / 60.0);
  CHECK_EQ(a.errors(), std::string());
}

TEST_CASE("온라인: 100 ms, 손실 2%에서 여덟 명") {
  Hub hub;
  for (int i = 0; i < 8; ++i) game(hub.add());
  event(*hub.all[0], "host");
  hub.frames(5);
  for (auto& f : hub.all) f->run("net.sim.set", R"({"latency":100,"loss":2})");
  for (int i = 1; i < 8; ++i) {
    event(*hub.all[size_t(i)], "join", "\"K7QM2P\"");
    hub.frames(2);
  }
  hub.frames(120);
  const char* names[] = {"p0", "p1", "p2", "p3", "p4", "p5", "p6", "p7"};
  double jump = 0, late = 0;
  int moved = 0, still = 0;
  std::vector<double> last(8, NAN);
  double ms[2] = {0, 0}, bytes[2] = {hub.sent[0], hub.sent[1]};
  // 앞뒤로 갔다 온다 (서로 부딪히지 않는 줄). 20초
  for (int f = 0; f < 1200; ++f) {
    if (f % 120 == 0)
      for (size_t i = 0; i < 8; ++i) event(*hub.all[i], "want", f / 120 % 2 ? R"({"x":0,"z":1,"jump":false})" : R"({"x":0,"z":-1,"jump":false})");
    hub.frame();
    for (size_t i = 0; i < 2; ++i) ms[i] += hub.all[i]->run("script.status").num("frame_ms", 0) / 1200;
    // 3번 손님이 보는 모두의 자리
    for (size_t i = 0; i < 8; ++i) {
      const double z = at(*hub.all[3], names[i], 2);
      if (!std::isnan(last[i]) && f > 300 && i != 3) {
        const double step = std::abs(z - last[i]);
        jump = std::max(jump, step);
        ++(step > 1e-4 ? moved : still);
        late = std::max(late, std::abs(z - at(*hub.all[i], names[i], 2)));
      }
      last[i] = z;
    }
  }
  std::printf("  스크립트 평균: 방장 %.3f ms, 손님 %.3f ms\n", ms[0], ms[1]);
  std::printf("  1초에 보내는 양: 방장이 손님마다 %.1f KB, 손님 %.1f KB\n", (hub.sent[0] - bytes[0]) / 20e3, (hub.sent[1] - bytes[1]) / 20e3 / 7);
  for (auto& f : hub.all) event(*f, "want", R"({"x":0,"z":0,"jump":false})");
  hub.frames(120);
  std::printf("  여덟 명: 한 프레임에 가장 크게 움직임 %.3f m (걷기는 0.083), 멈춘 프레임 %.1f%%, 가장 늦음 %.2f m\n", jump, 100.0 * still / (moved + still), late);
  CHECK(jump < 0.083 * 2);
  CHECK(still < (moved + still) / 20);
  for (size_t i = 0; i < 8; ++i) {
    for (auto& f : hub.all) CHECK(near(at(*f, names[i], 2), at(*hub.all[0], names[i], 2), 0.01));
    if (i) CHECK(at(*hub.all[i], names[i], 4) == 0);  // 손실은 늦음일 뿐이라 되돌릴 일이 없다
    CHECK_EQ(hub.all[i]->errors(), std::string());
  }
}
