// 소리 개편 2단계: 부딪힘·긁힘·굴림 소리. 헤드리스 믹서로 숫자를 잰다 (스피커 없이).
//  - 모드: 같은 크기면 금속이 나무보다 높고 오래 운다
//  - 부딪힘: 세게 칠수록 크고, 금속끼리는 나무끼리보다 오래 남는다
//  - 긁힘: 빠를수록 크고 높다 (0 지나는 수로 높이를 잰다)
//  - 녹음이 있으면 합성 대신 녹음이 난다
//  - 플레이: 떨어지는 상자가 땅에 부딪혀 사건을 낸다, 설정은 씬에 남고 되돌린다
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "prism/editor/acoustics.hpp"
#include "prism/editor/audio.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/material.hpp"
#include "prism/kernel/kernel.hpp"

using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::NodeId;
namespace audio = prism::editor::audio;
namespace ac = prism::editor::acoustics;
namespace fs = std::filesystem;

namespace {

constexpr int kRate = 48000;

struct Fx {
  Kernel kernel;
  Editor ed{kernel};
  Fx() {
    kernel.log().set_sink([](const prism::LogRecord&) {});
    run("city.new", R"({"from":"empty","size":200})");
  }
  Json run(const char* name, const std::string& args = "{}") {
    std::string error;
    Json r = ed.run(name, Json::parse(args), "editor", &error);
    last_error = error;
    return r;
  }
  // seconds초를 섞어 (왼+오)/2 표본을 돌려준다
  std::vector<float> render(double seconds) {
    std::vector<float> out;
    std::vector<float> buf(512 * 2);
    const int blocks = int(seconds * kRate / 512);
    for (int b = 0; b < blocks; ++b) {
      ed.audio().mix(buf.data(), 512, kRate);
      for (int i = 0; i < 512; ++i) out.push_back(0.5f * (buf[size_t(2 * i)] + buf[size_t(2 * i + 1)]));
    }
    return out;
  }
  std::string last_error;
};

double rms(const std::vector<float>& x, size_t from, size_t to) {
  double s = 0;
  to = std::min(to, x.size());
  if (to <= from) return 0;
  for (size_t i = from; i < to; ++i) s += double(x[i]) * double(x[i]);
  return std::sqrt(s / double(to - from));
}
// 1초에 0을 지나는 수의 절반 ≈ 주된 높이 (Hz)
double crossings_hz(const std::vector<float>& x, size_t from, size_t to) {
  int n = 0;
  to = std::min(to, x.size());
  for (size_t i = from + 1; i < to; ++i)
    if ((x[i - 1] < 0) != (x[i] < 0)) ++n;
  return 0.5 * n * kRate / double(std::max<size_t>(1, to - from));
}

std::string tone_wav(double hz, double seconds) {
  const auto n = std::chrono::steady_clock::now().time_since_epoch().count();
  const fs::path p = fs::temp_directory_path() / ("prism_tone_" + std::to_string(n) + ".wav");
  const uint32_t frames = uint32_t(seconds * kRate);
  std::vector<uint8_t> b;
  auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (8 * i))); };
  auto u16 = [&](uint16_t v) { b.push_back(uint8_t(v)); b.push_back(uint8_t(v >> 8)); };
  b.insert(b.end(), {'R', 'I', 'F', 'F'});
  u32(36 + frames * 2);
  b.insert(b.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
  u32(16);
  u16(1);
  u16(1);
  u32(kRate);
  u32(kRate * 2);
  u16(2);
  u16(16);
  b.insert(b.end(), {'d', 'a', 't', 'a'});
  u32(frames * 2);
  for (uint32_t i = 0; i < frames; ++i) u16(uint16_t(int16_t(16000 * std::sin(2 * 3.14159265358979 * hz * i / kRate))));
  std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
  return p.string();
}

}  // namespace

TEST_CASE("접촉 소리: 같은 크기면 금속이 나무보다 높고 오래 운다") {
  const audio::ModeSet metal = audio::make_modes(ac::preset_values("metal"), 0.3, 1);
  const audio::ModeSet wood = audio::make_modes(ac::preset_values("wood"), 0.3, 1);
  CHECK(metal.count == audio::kMaxModes);
  CHECK(metal.freq[0] > wood.freq[0]);
  CHECK(metal.decay[0] < wood.decay[0]);
  // 큰 물체는 낮다
  CHECK(audio::make_modes(ac::preset_values("metal"), 2.0, 1).freq[0] < metal.freq[0]);
  // 같은 seed는 같은 소리
  CHECK(audio::make_modes(ac::preset_values("glass"), 0.2, 9).freq[3] == audio::make_modes(ac::preset_values("glass"), 0.2, 9).freq[3]);
}

TEST_CASE("접촉 소리: 세게 칠수록 크고, 금속끼리는 나무끼리보다 오래 남는다") {
  Fx f;
  f.run("audio.contact.test", R"({"a":"metal","b":"metal","strength":0.2})");
  CHECK(f.last_error.empty());
  const std::vector<float> soft = f.render(0.6);
  f.run("audio.contact.test", R"({"a":"metal","b":"metal","strength":4})");
  const std::vector<float> hard = f.render(0.6);
  CHECK(rms(hard, 0, 4800) > rms(soft, 0, 4800) * 1.5);
  CHECK(rms(soft, 0, 4800) > 1e-4);
  f.run("audio.stop", R"({"all":true})");
  f.run("audio.contact.test", R"({"a":"wood","b":"wood","strength":2})");
  const std::vector<float> wood = f.render(0.6);
  f.run("audio.stop", R"({"all":true})");
  f.run("audio.contact.test", R"({"a":"metal","b":"metal","strength":2})");
  const std::vector<float> metal = f.render(0.6);
  // 0.3초 뒤 남은 크기 / 처음 크기
  const double wood_tail = rms(wood, 14400, 19200) / std::max(1e-9, rms(wood, 0, 4800));
  const double metal_tail = rms(metal, 14400, 19200) / std::max(1e-9, rms(metal, 0, 4800));
  CHECK(metal_tail > wood_tail * 3);
  Json info = f.run("audio.contact.info");
  CHECK(info.num("events", 0) >= 4);
  CHECK(info["recent"].size() >= 4);
  // 다 울고 나면 칸이 빈다
  f.render(6.5);
  CHECK(f.run("audio.contact.info").num("impacts", -1) == 0);
}

TEST_CASE("접촉 소리: 긁힘은 빠를수록 크고 높다, 굴림도 소리를 낸다") {
  Fx f;
  f.run("audio.contact.test", R"({"a":"wood","b":"concrete","kind":"slide","speed":0.5,"strength":20,"seconds":1})");
  CHECK(f.last_error.empty());
  const std::vector<float> slow = f.render(0.5);
  f.run("audio.stop", R"({"all":true})");
  f.run("audio.contact.test", R"({"a":"wood","b":"concrete","kind":"slide","speed":4,"strength":20,"seconds":1})");
  const std::vector<float> fast = f.render(0.5);
  f.run("audio.stop", R"({"all":true})");
  CHECK(rms(fast, 4800, 24000) > rms(slow, 4800, 24000) * 1.3);
  CHECK(crossings_hz(fast, 4800, 24000) > crossings_hz(slow, 4800, 24000));
  f.run("audio.contact.test", R"({"a":"rubber","b":"stone","kind":"roll","speed":2,"strength":50,"seconds":1})");
  const std::vector<float> roll = f.render(0.5);
  CHECK(rms(roll, 4800, 24000) > 1e-4);
  // 시간이 지나면(물리가 더 알리지 않으면) 스스로 멈춘다
  f.render(4.0);
  CHECK(f.run("audio.contact.info").num("continuous", -1) == 0);
}

TEST_CASE("접촉 소리: 재질에 부딪힘 녹음이 있으면 합성 대신 녹음이 난다") {
  Fx f;
  prism::editor::material_store().clear();
  const std::string wav = tone_wav(1000, 0.3);
  const std::string id = f.run("material.create", R"({"name":"종"})").str("id");
  f.run("audio.material.set", "{\"material\":\"" + id + "\",\"preset\":\"wood\",\"impact_clips\":[\"" + fs::path(wav).generic_string() + "\"]}");
  CHECK(f.last_error.empty());
  f.run("audio.contact.test", "{\"a\":\"" + id + "\",\"b\":\"" + id + "\",\"strength\":1}");
  CHECK(f.last_error.empty());
  const std::vector<float> out = f.render(0.25);
  // 나무 합성이면 1 kHz 사인처럼 0을 지나지 않는다
  CHECK(std::abs(crossings_hz(out, 2400, 9600) - 1000) < 80);
  fs::remove(wav);
}

TEST_CASE("접촉 소리: 플레이에서 떨어진 상자가 땅에 부딪혀 소리 사건을 내고, 설정은 씬에 남고 되돌린다") {
  Fx f;
  f.run("scene.create", R"({"name":"상자","shape":"box","position":[0,3,0],"components":{"body":{"type":"dynamic","sound_material":"metal"}}})");
  CHECK(f.last_error.empty());
  f.run("play.start", R"({"mode":"none","paused":true})");
  f.run("play.step", R"({"frames":120})");
  Json info = f.run("audio.contact.info");
  CHECK(info.num("events", 0) >= 1);
  bool metal_on_ground = false;
  for (const Json& r : info["recent"].arr())
    if (r.str("kind") == "impact" && r.str("a") == "metal" && r.str("b") == "concrete") metal_on_ground = true;
  CHECK(metal_on_ground);
  f.run("play.stop", R"({"keep":"none"})");
  // 설정: 끄면 사건이 소리가 되지 않고, 되돌리면 돌아온다
  f.run("audio.contact.set", R"({"enabled":false,"ground":"grass"})");
  CHECK(f.last_error.empty());
  CHECK(!f.ed.scene().audio()["contact"].flag("enabled", true));
  const Json saved = f.ed.scene().to_json();
  CHECK(prism::editor::Scene::from_json(saved).audio()["contact"].str("ground") == "grass");
  f.run("audio.contact.test", R"({"a":"metal","b":"metal"})");
  CHECK(!f.last_error.empty());
  f.run("edit.undo");
  CHECK(!f.ed.scene().audio()["contact"].is_obj());
  f.run("audio.contact.test", R"({"a":"metal","b":"metal"})");
  CHECK(f.last_error.empty());
}
