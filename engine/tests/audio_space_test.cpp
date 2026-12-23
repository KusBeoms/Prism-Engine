// 소리 개편 3단계: 공간 음향. 닫힌 방은 들판보다 잔향이 길고, 흡음판 방은 짧다. 벽 너머 소리는 높은 소리가 더 줄고,
// 다가오는 소리는 높아진다(도플러). 머리 전달을 끄면 좌우 크기 차이만 남는다. audio.env.set은 되돌려진다.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "check.hpp"
#include "prism/editor/audio.hpp"
#include "prism/editor/editor.hpp"
#include "prism/kernel/kernel.hpp"

using prism::DVec3;
using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::NodeId;
namespace audio = prism::editor::audio;

namespace {

struct Fx {
  Kernel kernel;
  Editor ed{kernel};
  Fx() { run("city.new", R"({"from":"empty","size":200})"); }
  Json run(const char* name, const std::string& args = "{}") {
    std::string error;
    Json r = ed.run(name, Json::parse(args), "editor", &error);
    if (!error.empty()) std::fprintf(stderr, "  %s: %s\n", name, error.c_str());
    return r;
  }
  static std::string v3(double x, double y, double z) {
    return "[" + std::to_string(x) + "," + std::to_string(y) + "," + std::to_string(z) + "]";
  }
  void wall(double x, double y, double z, double sx, double sy, double sz, const std::string& mat) {
    run("scene.create", R"({"name":"벽","shape":"box","position":)" + v3(x, y, z) + R"(,"components":{"mesh":{"size":)" + v3(sx, sy, sz) +
                            R"(},"body":{"type":"static","sound_material":")" + mat + R"("}}})");
  }
  // 안쪽 10 × 4 × 10 m 방 (바닥은 땅 y = 0), 벽 두께 0.4 m
  void room(const std::string& mat) {
    const double t = 0.4;
    wall(0, 2, -5 - t / 2, 10 + 2 * t, 4, t, mat);
    wall(0, 2, 5 + t / 2, 10 + 2 * t, 4, t, mat);
    wall(-5 - t / 2, 2, 0, t, 4, 10, mat);
    wall(5 + t / 2, 2, 0, t, 4, 10, mat);
    wall(0, 4 + t / 2, 0, 10 + 2 * t, t, 10 + 2 * t, mat);
  }
  NodeId sound(double x, double y, double z) {
    Json r = run("scene.create", R"({"shape":"sound","position":)" + v3(x, y, z) + "}");
    return NodeId(r.num("id", 0));
  }
  Json env_at(DVec3 eye) {
    ed.view_eye = eye;
    ed.view_right = {1, 0, 0};
    ed.view_forward = {0, 0, -1};
    return run("audio.env.info");
  }
  Json voice(const Json& env, NodeId id) {
    for (const Json& v : env["voices"].arr())
      if (NodeId(v.num("id", 0)) == id) return v;
    return Json();
  }
  std::pair<double, double> energy(int frames = 4800) {
    std::vector<float> buf(size_t(frames) * 2);
    ed.audio().mix(buf.data(), frames, 48000);
    double l = 0, r = 0;
    for (int i = 0; i < frames; ++i) {
      l += double(buf[size_t(i) * 2]) * buf[size_t(i) * 2];
      r += double(buf[size_t(i) * 2 + 1]) * buf[size_t(i) * 2 + 1];
    }
    return {l, r};
  }
};

double band(const Json& a, int i) { return a.arr()[size_t(i)].as_num(); }

}  // namespace

TEST_CASE("audio space: 닫힌 방은 들판보다 잔향이 길고, 흡음판 방은 콘크리트 방보다 짧다") {
  Fx open;
  const Json field = open.env_at({0, 1.6, 0});
  CHECK(field.num("boxes", -1) == 0);
  CHECK(field.num("enclosure", -1) < 0.6);  // 땅만 맞는다

  Fx hard;
  hard.room("concrete");
  const Json h = hard.env_at({0, 1.6, 0});
  CHECK(h.num("boxes", -1) == 5);
  CHECK(h.num("enclosure", -1) > 0.95);
  CHECK(h.num("room", -1) > 2 && h.num("room", -1) < 8);
  CHECK(band(h["rt60"], 1) > band(field["rt60"], 1) * 2);
  CHECK(band(h["rt60"], 1) > 0.8);  // 맨 콘크리트 방은 울린다
  CHECK(h.num("wet", -1) > field.num("wet", -1));
  CHECK(h["reflections"].size() >= 3);

  Fx soft;
  soft.room("acoustic_panel");
  const Json s = soft.env_at({0, 1.6, 0});
  CHECK(band(s["rt60"], 1) < band(h["rt60"], 1) * 0.5);
  std::fprintf(stderr, "  rt60 들판 %.2f, 콘크리트 방 %.2f, 흡음판 방 %.2f (가운데 대역)\n", band(field["rt60"], 1), band(h["rt60"], 1),
               band(s["rt60"], 1));
}

TEST_CASE("audio space: 벽 너머 소리는 작아지고 높은 소리가 더 준다, 끄면 그대로") {
  Fx f;
  f.room("brick");
  const NodeId s = f.sound(0, 1.6, 3);
  f.run("audio.play", R"({"ids":[)" + std::to_string(s) + "]}");
  const Json inside = f.env_at({0, 1.6, -3});
  const Json vi = f.voice(inside, s);
  CHECK(band(vi["occlusion"], 0) > 0.99 && band(vi["occlusion"], 2) > 0.99);

  const Json outside = f.env_at({0, 1.6, 12});
  const Json vo = f.voice(outside, s);
  CHECK(band(vo["occlusion"], 0) < 0.5);
  CHECK(band(vo["occlusion"], 2) < band(vo["occlusion"], 0));

  f.run("audio.env.set", R"({"occlusion":false})");
  const Json off = f.env_at({0, 1.6, 12.5});
  CHECK(!off["settings"].flag("occlusion", true));
  // 끈 뒤에는 막힘이 들어가지 않는다 (소리 노드를 다시 재생하면 1)
  f.run("audio.play", R"({"ids":[)" + std::to_string(s) + "]}");
  const Json off2 = f.env_at({0, 1.6, 13});
  CHECK(band(f.voice(off2, s)["occlusion"], 2) > 0.99);

  // 되돌리기
  f.run("edit.undo");
  CHECK(f.run("audio.env.info")["settings"].flag("occlusion", false));
}

TEST_CASE("audio space: 다가오는 소리는 높아지고 멀어지는 소리는 낮아진다 (도플러)") {
  Fx f;
  const NodeId s = f.sound(0, 1.6, -50);
  f.run("audio.play", R"({"ids":[)" + std::to_string(s) + "]}");
  audio::Listener l;
  l.pos = {0, 1.6, 0};
  f.ed.audio().update(f.ed.scene(), l, 0.1);
  l.pos = {0, 1.6, -3};  // 소리 쪽으로 30 m/s
  f.ed.audio().update(f.ed.scene(), l, 0.1);
  double up = 0;
  for (const audio::VoiceInfo& v : f.ed.audio().voices())
    if (v.id == s) up = v.doppler;
  CHECK(up > 1.05 && up < 1.15);  // (343 + 30) / 343 ≈ 1.087
  l.pos = {0, 1.6, 0};            // 거꾸로
  f.ed.audio().update(f.ed.scene(), l, 0.1);
  double down = 1;
  for (const audio::VoiceInfo& v : f.ed.audio().voices())
    if (v.id == s) down = v.doppler;
  CHECK(down < 0.95);

  f.run("audio.env.set", R"({"doppler":false})");
  l.pos = {0, 1.6, -3};
  f.ed.audio().update(f.ed.scene(), l, 0.1);
  for (const audio::VoiceInfo& v : f.ed.audio().voices())
    if (v.id == s) CHECK(std::abs(v.doppler - 1) < 1e-9);
}

TEST_CASE("audio space: 머리 전달을 끄면 좌우 크기 차이만 남고 잔향을 끄면 꼬리가 없다") {
  Fx f;
  f.run("audio.env.set", R"({"hrtf":false,"reverb":false,"reflections":false})");
  const NodeId s = f.sound(6, 0, 0);
  f.run("audio.play", R"({"ids":[)" + std::to_string(s) + "]}");
  f.env_at({0, 0, 0});
  f.energy(256);
  auto [l, r] = f.energy();
  CHECK(r > 10 * l && r > 1.0);

  f.run("audio.env.set", R"({"hrtf":true})");
  f.env_at({0, 0, 0});
  f.energy(256);
  auto [l2, r2] = f.energy();
  CHECK(l2 > 10 * l);  // 먼 귀에도 머리를 돌아 조금 들린다
  CHECK(r2 > 1.3 * l2);

  // 잔향: 방 안에서 짧은 소리를 멈춘 뒤에도 꼬리가 남고, 끄면 없다
  Fx room;
  room.room("concrete");
  room.run("audio.env.set", R"({"reverb":true,"reflections":true})");
  const NodeId t = room.sound(2, 1.6, 0);
  room.run("audio.play", R"({"ids":[)" + std::to_string(t) + "]}");
  room.env_at({-2, 1.6, 0});
  room.energy(9600);
  room.run("audio.stop", R"({"ids":[)" + std::to_string(t) + "]}");
  room.energy(240);
  auto [tl, tr] = room.energy(4800);
  CHECK(tl + tr > 1e-4);

  room.run("audio.env.set", R"({"reverb":false,"reflections":false})");
  room.run("audio.play", R"({"ids":[)" + std::to_string(t) + "]}");
  room.env_at({-2, 1.6, 0});
  room.energy(9600);
  room.run("audio.stop", R"({"ids":[)" + std::to_string(t) + "]}");
  room.energy(4800);
  auto [ol, orr] = room.energy(4800);
  CHECK(ol + orr < (tl + tr) * 0.01);
}

TEST_CASE("audio space: 언덕 너머 소리는 작고 둔하고, 언덕이 높을수록 더 준다. 마루에 서면 그대로") {
  const prism::editor::Scene scene{"언덕"};
  auto across = [&](double hill, double ear) {
    audio::Space s;
    s.rebuild(scene, {}, [hill](double x, double) { return hill * std::exp(-x * x / 200); }, "grass");
    return s.occlusion({-40, 1, 0}, {ear, hill * std::exp(-ear * ear / 200) + 1.7, 0});
  };
  const auto flat = across(0, 40), low = across(4, 40), high = across(15, 40), top = across(15, 0);
  for (size_t b = 0; b < 3; ++b) CHECK(flat[b] > 0.99f);
  CHECK(low[2] < low[0]);
  CHECK(high[0] < low[0]);
  CHECK(high[2] < 0.1f);
  CHECK(high[0] > 0.03f);
  CHECK(top[0] > 0.8f);
}
