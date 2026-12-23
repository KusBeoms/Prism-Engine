// 천둥·물·불·폭발 소리: 화면 번개의 시각·쪽·거리를 따르는 천둥, 물 판·불 영역 자리에서 나는 합성 소리, 벽 너머.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "check.hpp"
#include "prism/editor/audio.hpp"
#include "prism/editor/editor.hpp"
#include "prism/gfx/environment.hpp"
#include "prism/kernel/kernel.hpp"

using prism::DVec3;
using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
namespace audio = prism::editor::audio;
namespace gfx = prism::gfx;

namespace {

struct Energy {
  double l = 0, r = 0, high = 0;
  bool finite = true;
  double all() const { return l + r; }
  double bright() const { return high / std::max(1e-12, l); }
};
Energy listen(audio::Mixer& m, double seconds, int rate = 48000) {
  constexpr int kBlock = 480;
  std::vector<float> buf(kBlock * 2);
  Energy e;
  float prev = 0;
  for (int done = 0; done < int(seconds * rate); done += kBlock) {
    m.mix(buf.data(), kBlock, rate);
    for (size_t i = 0; i < kBlock; ++i) {
      const float x = buf[2 * i], y = buf[2 * i + 1];
      if (!std::isfinite(x) || !std::isfinite(y)) e.finite = false;
      e.l += double(x) * x;
      e.r += double(y) * y;
      e.high += double(x - prev) * (x - prev);
      prev = x;
    }
  }
  return e;
}

struct Fx {
  Kernel kernel;
  Editor ed{kernel};
  Fx() {
    kernel.log().set_sink([](const prism::LogRecord&) {});
    std::string error;
    kernel.plugins().add_builtin(&error);
    kernel.plugins().start(&error);
    run("city.new", R"({"from":"empty","size":200})");
    run("audio.env.set", R"({"reverb":false})");
    look({0, 1.6, 0});
  }
  void look(DVec3 eye) {
    ed.view_eye = eye;
    ed.view_right = {1, 0, 0};
    ed.view_forward = {0, 0, -1};
    ed.audio_space_tick(true);
  }
  Json run(const std::string& name, const std::string& args = "{}") {
    std::string error;
    Json r = ed.run(name, Json::parse(args), "editor", &error);
    if (!error.empty()) std::fprintf(stderr, "  %s: %s\n", name.c_str(), error.c_str());
    return r;
  }
  // 값이 자리 잡은 뒤 secs초
  Energy hear(double secs = 2) {
    ed.audio_tick();
    ed.audio_space_tick(true);
    listen(ed.audio(), 0.5);
    return listen(ed.audio(), secs);
  }
};

}  // namespace

TEST_CASE("번개: 친 때 목록이 화면 번쩍임과 같고, 구간을 어떻게 나눠도 빠지거나 겹치지 않는다") {
  std::vector<gfx::LightningFlash> whole, parts;
  gfx::lightning_strikes(0, 300, 20, 5, whole);
  CHECK(whole.size() > 50);
  CHECK(whole.size() < 150);
  for (double t = 0; t < 300; t += 0.25) gfx::lightning_strikes(t, t + 0.25, 20, 5, parts);
  CHECK(parts.size() == whole.size());
  for (const gfx::LightningFlash& s : whole) {
    const gfx::LightningFlash f = gfx::lightning_flash(s.started + 1e-4, 20, 5);
    CHECK(f.intensity > 0.9);
    CHECK(f.started == s.started);
    CHECK(f.azimuth == s.azimuth);
    CHECK(f.distance == s.distance);
  }
  std::vector<gfx::LightningFlash> none;
  gfx::lightning_strikes(0, 300, 0, 5, none);
  CHECK(none.empty());
}

TEST_CASE("천둥: 거리를 소리 빠르기로 나눈 만큼 늦게, 번개 친 쪽에서, 가까울수록 크고 날카롭게 난다") {
  auto strike = [](DVec3 p) {
    audio::Blast b;
    b.kind = audio::BlastKind::Thunder;
    b.pos = p;
    return b;
  };
  audio::Mixer m;
  m.blast(strike({686, 0, 0}));  // 오른쪽 686 m = 2초
  CHECK(m.pending_blasts() == 1);
  CHECK(listen(m, 1.9).all() == 0);
  const Energy near = listen(m, 6);
  CHECK(near.finite);
  CHECK(near.all() > 1);
  CHECK(near.r > near.l * 1.05);
  audio::Mixer w;
  w.blast(strike({-686, 0, 0}));
  const Energy left = listen(w, 8);
  CHECK(left.l > left.r * 1.05);
  audio::Mixer m2;
  m2.blast(strike({-6860, 0, 0}));
  CHECK(listen(m2, 19.9).all() == 0);
  const Energy far = listen(m2, 12);
  CHECK(far.all() > 0.01);
  CHECK(far.all() < left.all() * 0.5);
  CHECK(far.bright() < left.bright() * 0.5);
  listen(m2, 8);
  CHECK(listen(m2, 1).all() == 0);  // 끝난다
}

TEST_CASE("천둥: 날씨를 따르면 화면 번개 하나에 천둥 하나, 따로 무작위로 치지 않는다") {
  Fx f;
  f.run("weather.set", R"({"enabled":true,"lightning_rate":60,"wind_speed":0,"precipitation":0})");
  f.ed.environment_tick(0);
  const double rate = f.ed.weather_at(f.ed.view_eye).lightning_rate;
  CHECK(rate > 0);
  const double t0 = f.ed.environment().seconds;
  for (int i = 0; i < 40; ++i) f.ed.environment_tick(0.1);
  std::vector<gfx::LightningFlash> want;
  gfx::lightning_strikes(t0, f.ed.environment().seconds, rate, f.ed.environment_settings().seed, want);
  CHECK(!want.empty());
  CHECK(f.ed.audio().pending_blasts() == int(want.size()));
  const Json info = f.run("audio.ambience.info");
  CHECK(int(info.num("thunder_coming", -1)) == int(want.size()));

  // 따르기를 끄면 화면 번개는 소리가 없다
  Fx g;
  g.run("weather.set", R"({"enabled":true,"lightning_rate":60})");
  g.run("audio.ambience.set", R"({"follow_weather":false})");
  for (int i = 0; i < 40; ++i) g.ed.environment_tick(0.1);
  CHECK(g.ed.audio().pending_blasts() == 0);
}

TEST_CASE("물 소리: 물 판 자리에서 나고, 멀면 작고, 벽 너머는 작고 둔하다") {
  Fx f;
  CHECK(f.hear().all() == 0);
  f.run("water.river", R"({"points":[[20,0,-60],[20,0,60]],"width":8})");
  Json info = f.run("audio.ambience.info");
  CHECK(info["sources"].size() == 1);
  CHECK(info["sources"][0].str("kind") == "river");
  CHECK(std::abs(info["sources"][0].num("distance", 0) - 16) < 1);  // 가운데 선이 아니라 가까운 물가
  const Energy near = f.hear();
  CHECK(near.finite);
  CHECK(near.all() > 0.1);
  CHECK(near.r > near.l * 1.2);  // 오른쪽에 있다
  f.look({40, 1.6, 0});
  const Energy other = f.hear();
  CHECK(other.l > other.r * 1.2);
  f.look({-80, 1.6, 0});
  const Energy far = f.hear();
  CHECK(far.all() < near.all() * 0.3);
  f.look({0, 1.6, 0});
  f.run("scene.create", R"({"name":"벽","shape":"box","position":[8,3,0],"components":{"mesh":{"size":[0.3,30,200]},"body":{"type":"static","sound_material":"concrete"}}})");
  const Energy wall = f.hear();
  CHECK(wall.all() < near.all() * 0.3);
  CHECK(wall.bright() < near.bright());
}

TEST_CASE("물 소리: 바다는 바람이 셀수록 크고, 폭포는 떨어지는 발치에서 난다") {
  Fx f;
  f.run("scene.create", R"({"shape":"water","components":{"water":{"kind":"ocean"}}})");
  f.run("weather.set", R"({"enabled":true,"wind_speed":2})");
  f.run("audio.ambience.set", R"({"follow_weather":false})");  // 바람 소리는 빼고 파도만
  f.ed.environment_tick(0);
  const Energy calm = f.hear(12);
  CHECK(f.run("audio.ambience.info")["sources"][0].str("kind") == "waves");
  f.run("weather.set", R"({"wind_speed":18})");
  f.ed.environment_tick(0);
  const Energy storm = f.hear(12);
  CHECK(calm.all() > 0.01);
  CHECK(storm.all() > calm.all() * 2);

  Fx g;
  const Json made = g.run("scene.create", R"({"shape":"water","components":{"transform":{"position":[0,10,-20],"rotation":[-80,0,0],"scale":[8,1,20]},"water":{"kind":"waterfall","flow_speed":6}}})");
  CHECK(made.num("id", 0) > 0);
  const Json s = g.run("audio.ambience.info")["sources"];
  CHECK(s.size() == 1);
  CHECK(s[0].str("kind") == "waterfall");
  CHECK(s[0]["position"][1].as_num() < 10);
  CHECK(g.hear().all() > 0.1);
}

TEST_CASE("불 소리: 타는 칸이 있을 때만 그 자리에서 나고, 끄면 그친다") {
  Fx f;
  const Json made = f.run("scene.create", R"({"shape":"fire","position":[12,0,0]})");
  const std::string ids = "[" + std::to_string(int(made.num("id", 0))) + "]";
  CHECK(f.hear().all() == 0);
  f.run("fire.ignite", R"({"ids":)" + ids + "}");
  const Json s = f.run("audio.ambience.info")["sources"];
  CHECK(s.size() == 1);
  CHECK(s[0].str("kind") == "fire");
  const Energy one = f.hear(4);
  CHECK(one.all() > 0.01);
  CHECK(one.r > one.l * 1.1);
  for (int x = -4; x <= 4; ++x)
    for (int z = -4; z <= 4; ++z)
      f.run("fire.ignite", R"({"ids":)" + ids + R"(,"position":[)" + std::to_string(12 + 2 * x) + ",0," + std::to_string(2 * z) + "]}");
  const Energy many = f.hear(4);
  CHECK(many.all() > one.all() * 1.5);
  f.run("fire.extinguish");
  f.hear();
  CHECK(listen(f.ed.audio(), 1).all() < 1e-6);
}

TEST_CASE("폭발 소리: 거리만큼 늦고, 클수록 크다. 크기 0이면 안 나고 설정은 되돌려진다") {
  Fx f;
  f.run("fx.explode", R"({"position":[171.5,0,0],"size":4})");  // 0.5초
  CHECK(listen(f.ed.audio(), 0.48).all() == 0);
  const Energy small = listen(f.ed.audio(), 4);
  CHECK(small.finite);
  CHECK(small.all() > 0.1);
  Fx g;
  g.run("fx.explode", R"({"position":[171.5,0,0],"size":12})");
  CHECK(listen(g.ed.audio(), 4.5).all() > small.all() * 1.5);

  Fx h;
  h.run("water.river", R"({"points":[[20,0,-60],[20,0,60]]})");
  h.run("audio.ambience.set", R"({"water_gain":0,"explosion_gain":0})");
  h.run("fx.explode", R"({"position":[10,0,0]})");
  CHECK(h.ed.audio().pending_blasts() == 0);
  CHECK(h.hear().all() < 1e-6);
  h.run("edit.undo");
  CHECK(h.run("audio.ambience.info")["settings"].num("water_gain", 0) == 1);
  CHECK(h.hear().all() > 0.1);
}

TEST_CASE("물에 빠지는 소리: 클수록 낮고 크며, water.splash와 떨어진 wake 노드가 하나씩 낸다") {
  auto plop = [](float size, float speed) {
    audio::Mixer m;
    audio::Blast b;
    b.kind = audio::BlastKind::Splash;
    b.pos = {0, 0, -3};
    b.size = size;
    b.speed = speed;
    m.blast(b);
    return listen(m, 2);
  };
  const Energy pebble = plop(0.05f, 4), man = plop(0.4f, 4), slow = plop(0.4f, 1);
  CHECK(pebble.finite && man.finite);
  CHECK(pebble.all() > 1e-3);
  CHECK(man.all() > pebble.all() * 2);
  CHECK(man.all() > slow.all() * 2);
  CHECK(man.bright() < pebble.bright());
  Fx f;
  f.run("scene.create", R"({"name":"호수","shape":"water","components":{"water":{"kind":"lake","waves":0},"transform":{"position":[0,1,0],"scale":[40,1,40]}}})");
  f.run("water.splash", R"({"x":3,"z":4})");
  CHECK(f.ed.audio().pending_blasts(audio::BlastKind::Splash) == 1);
  const std::string id = std::to_string(int(f.run("scene.create", R"({"shape":"box","position":[0,4,0]})")["id"].as_num()));
  f.run("scene.set", R"({"ids":[)" + id + R"(],"component":"wake","value":{}})");
  for (int i = 0; i <= 40; ++i) {
    f.run("scene.set", R"({"ids":[)" + id + R"(],"component":"transform","key":"position","value":[0,)" + std::to_string(4 - i * 0.1) + ",0]}");
    f.ed.environment_tick(0.02);
  }
  CHECK(f.ed.audio().pending_blasts(audio::BlastKind::Splash) == 2);
  f.run("audio.ambience.set", R"({"water_gain":0})");
  f.run("water.splash", R"({"x":3,"z":4})");
  CHECK(f.ed.audio().pending_blasts(audio::BlastKind::Splash) == 2);
}

TEST_CASE("불 소리: 불꽃 입자만 놓은 모닥불도 내고, 연기·불티는 내지 않는다") {
  Fx f;
  auto place = [&](const char* preset) {
    const std::string id = std::to_string(int(f.run("scene.create", R"({"shape":"empty","position":[4,0,0]})")["id"].as_num()));
    f.run("particles.preset", R"({"ids":[)" + id + R"(],"name":")" + preset + "\"}");
    return id;
  };
  place("smoke");
  place("embers");
  place("sparks");
  CHECK(f.run("audio.ambience.info")["sources"].size() == 0);
  const std::string id = place("fire");
  const Json s = f.run("audio.ambience.info")["sources"];
  CHECK(s.size() == 1);
  CHECK(s[0].str("kind") == "fire");
  const Energy e = f.hear();
  CHECK(e.finite && e.all() > 1e-3);
  CHECK(e.r > e.l);
  f.run("scene.set", R"({"ids":[)" + id + R"(],"component":"particle_emitter","key":"enabled","value":false})");
  CHECK(f.run("audio.ambience.info")["sources"].size() == 0);
}
