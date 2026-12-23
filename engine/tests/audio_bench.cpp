// 소리 CPU 시간 재기 (검사가 아니라 재는 도구라 ctest에 넣지 않는다. tools/bench/run.sh가 부른다).
//   prism_audio_bench [되풀이 블록 수]
// 소리 노드를 늘리며 오디오 스레드가 480프레임(48 kHz에서 10 ms) 한 블록을 섞는 시간과,
// 본 스레드가 매 프레임 하는 일(Mixer::update)과 초당 몇 번 하는 공간 살피기(audio_space_tick)를 잰다. 표는 stdout.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "prism/editor/audio.hpp"
#include "prism/editor/editor.hpp"
#include "prism/kernel/kernel.hpp"

namespace {

using prism::DVec3;
using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
namespace audio = prism::editor::audio;

constexpr int kFrames = 480, kRate = 48000;
constexpr double kBlockMs = 1000.0 * kFrames / kRate;

struct Stat {
  double median = 0, p95 = 0;
};

template <class F>
Stat timed(int n, F&& f) {
  std::vector<double> ms;
  ms.reserve(size_t(n));
  for (int i = 0; i < n; ++i) {
    const auto t0 = std::chrono::steady_clock::now();
    f(i);
    ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
  }
  std::sort(ms.begin(), ms.end());
  return {ms[ms.size() / 2], ms[std::min(ms.size() - 1, ms.size() * 95 / 100)]};
}

struct World {
  Kernel kernel;
  Editor ed{kernel};
  std::vector<float> buf = std::vector<float>(size_t(kFrames) * 2);

  Json run(const char* name, const std::string& args) {
    std::string error;
    Json r = ed.run(name, Json::parse(args), "editor", &error);
    if (!error.empty()) {
      std::fprintf(stderr, "%s: %s\n", name, error.c_str());
      std::exit(1);
    }
    return r;
  }
  static std::string v3(double x, double y, double z) {
    return "[" + std::to_string(x) + "," + std::to_string(y) + "," + std::to_string(z) + "]";
  }
  void wall(double x, double y, double z, double sx, double sy, double sz) {
    run("scene.create", R"({"name":"벽","shape":"box","position":)" + v3(x, y, z) + R"(,"components":{"mesh":{"size":)" +
                            v3(sx, sy, sz) + R"(},"body":{"type":"static","sound_material":"concrete"}}})");
  }
  // 소리 n개를 듣는 자리 둘레 3~11 m에 둔다. room이면 24 × 5 × 24 m 콘크리트 방 안 (잔향과 초기 반사)
  World(int n, bool room) {
    run("city.new", R"({"from":"empty","size":200})");
    if (room) {
      wall(0, 2.5, -12.2, 24.8, 5, 0.4);
      wall(0, 2.5, 12.2, 24.8, 5, 0.4);
      wall(-12.2, 2.5, 0, 0.4, 5, 24);
      wall(12.2, 2.5, 0, 0.4, 5, 24);
      wall(0, 5.2, 0, 24.8, 0.4, 24.8);
    }
    std::string ids;
    for (int i = 0; i < n; ++i) {
      const double a = i * 2.39996, r = 3 + 8 * std::sqrt((i + 0.5) / n);
      const Json made = run("scene.create", R"({"shape":"sound","position":)" + v3(r * std::cos(a), 1.5, r * std::sin(a)) +
                                                R"(,"components":{"sound":{"clip":"noise","loop":true,"volume":0.1}}})");
      ids += (i ? "," : "") + std::to_string(uint64_t(made.num("id", 0)));
    }
    ed.view_eye = {0, 1.6, 0};
    ed.view_right = {1, 0, 0};
    ed.view_forward = {0, 0, -1};
    if (n > 0) run("audio.play", R"({"ids":[)" + ids + "]}");
    run("audio.env.info", "{}");  // 공간을 바로 살핀다
    // 소리를 다 멈춘 채로 재지 않게 확인한다
    int live = 0;
    for (const audio::VoiceInfo& v : ed.audio().voices()) live += v.playing && v.gain > 0 ? 1 : 0;
    if (live != n) {
      std::fprintf(stderr, "소리 %d개 가운데 %d개만 들린다\n", n, live);
      std::exit(1);
    }
  }
  Stat mix(int blocks) {
    for (int i = 0; i < 20; ++i) ed.audio().mix(buf.data(), kFrames, kRate);
    return timed(blocks, [&](int) { ed.audio().mix(buf.data(), kFrames, kRate); });
  }
};

void row(const char* name, const Stat& s) {
  std::printf("| %s | %.3f | %.3f | %.1f |\n", name, s.median, s.p95, 100.0 * s.median / kBlockMs);
}

}  // namespace

int main(int argc, char** argv) {
  const int blocks = std::max(20, argc > 1 ? std::atoi(argv[1]) : 1000);
  std::printf("| 소리 수 | 들판 섞기(ms) | 방 섞기(ms) | 방 95%% | 방, 머리 전달 끔(ms) | 방, 코어 몫(%%) | 갱신(ms) | 공간 살피기(ms) |\n");
  std::printf("|---:|---:|---:|---:|---:|---:|---:|---:|\n");
  for (const int n : {1, 8, 32, 64, 128, 256}) {
    World open(n, false), room(n, true);
    const Stat a = open.mix(blocks), b = room.mix(blocks);
    audio::Mixer& m = room.ed.audio();
    const Stat up = timed(200, [&](int) { m.update(room.ed.scene(), m.listener(), 1.0 / 60); });
    const Stat sp = timed(50, [&](int) { room.ed.audio_space_tick(true); });
    audio::SpaceSettings s = m.space_settings();
    s.hrtf = false;
    m.set_space_settings(s);
    const Stat c = room.mix(blocks);
    std::printf("| %d | %.3f | %.3f | %.3f | %.3f | %.1f | %.3f | %.3f |\n", n, a.median, b.median, b.p95, c.median,
                100.0 * b.median / kBlockMs, up.median, sp.median);
  }

  std::printf("\n| 만든 소리 (방 안, 녹음 없음) | 섞기(ms) | 95%% | 코어 몫(%%) |\n|---|---:|---:|---:|\n");
  {
    World w(0, true);
    row("소리 없음 (잔향만)", w.mix(blocks));
  }
  {
    World w(0, true);
    audio::Ambience a;
    a.w.rain = 1;
    a.w.wind = 15;
    a.w.wet = 1;
    w.ed.audio().set_ambience(a);
    row("비·바람", w.mix(blocks));
  }
  {
    World w(0, true);
    std::vector<audio::NatureSource> src;
    src.resize(size_t(audio::kMaxNature));
    for (size_t i = 0; i < src.size(); ++i) {
      src[i].kind = audio::NatureKind(i % 5);
      src[i].id = prism::editor::NodeId(i + 1);
      src[i].pos = {3.0 + double(i), 0, 4};
      src[i].level = 0.5f;
    }
    w.ed.audio().set_nature(src.data(), int(src.size()));
    row("물·불 12개", w.mix(blocks));
  }
  {
    World w(0, true);
    audio::ContactEvent e;
    for (audio::Surface& s : e.s) s.modes = audio::make_modes(prism::editor::acoustics::Acoustic{}, 0.5, 7);
    e.strength = 5;
    e.speed = 3;
    // 부딪힘은 잦아들므로 블록마다 새로 넣어 칸(32)이 차 있게 한다
    const Stat s = timed(blocks + 40, [&](int i) {
      for (int k = 0; k < 4; ++k) {
        e.key = uint64_t(i * 4 + k + 1);
        e.pos = {double(k) - 1.5, 0.5, -3};
        w.ed.audio().contact(e);
      }
      w.ed.audio().mix(w.buf.data(), kFrames, kRate);
    });
    const audio::ContactStats st = w.ed.audio().contact_stats();
    const std::string name = "부딪힘 " + std::to_string(st.impacts) + "개 (블록마다 새로 4개)";
    row(name.c_str(), s);
  }
  return 0;
}
