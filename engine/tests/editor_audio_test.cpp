// C5-1 소리 (343·344): WAV 읽기(16·24비트·float, 여러 채널), 거리 줄임 곡선, 소리 놓기·값 고치기,
// 재생·멈춤 명령, 듣는 자리에 따른 크기·좌우, 지우거나 끄면 멈춤, 플레이를 시작하면 저절로 재생.
#include <cmath>
#include <cstdint>
#include <cstring>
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
  bool fails(const char* name, const std::string& args = "{}") {
    std::string error;
    ed.run(name, Json::parse(args), "editor", &error);
    return !error.empty();
  }
  NodeId sound(double x, double y, double z) {
    Json r = run("scene.create", R"({"shape":"sound","position":[)" + std::to_string(x) + "," + std::to_string(y) + "," +
                                     std::to_string(z) + "]}");
    return NodeId(r.num("id", 0));
  }
  Json source(NodeId id) {
    const Json info = run("audio.info");
    for (const Json& s : info["sources"].arr())
      if (NodeId(s.num("id", 0)) == id) return s;
    return Json();
  }
  // 듣는 자리: 원점, 오른쪽은 +X
  void listen_at(DVec3 pos) {
    ed.view_eye = pos;
    ed.view_right = {1, 0, 0};
    ed.audio_tick();
  }
  // 한 블록을 섞어 왼·오 에너지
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

void put16(std::vector<uint8_t>& b, uint32_t v) { b.push_back(uint8_t(v)), b.push_back(uint8_t(v >> 8)); }
void put32(std::vector<uint8_t>& b, uint32_t v) { put16(b, v & 0xffff), put16(b, v >> 16); }
std::vector<uint8_t> wav(int fmt, int channels, int rate, int bits, const std::vector<uint8_t>& data) {
  std::vector<uint8_t> b;
  for (char c : std::string("RIFF")) b.push_back(uint8_t(c));
  put32(b, uint32_t(36 + data.size()));
  for (char c : std::string("WAVEfmt ")) b.push_back(uint8_t(c));
  put32(b, 16);
  put16(b, uint32_t(fmt));
  put16(b, uint32_t(channels));
  put32(b, uint32_t(rate));
  put32(b, uint32_t(rate * channels * bits / 8));
  put16(b, uint32_t(channels * bits / 8));
  put16(b, uint32_t(bits));
  for (char c : std::string("data")) b.push_back(uint8_t(c));
  put32(b, uint32_t(data.size()));
  b.insert(b.end(), data.begin(), data.end());
  return b;
}

}  // namespace

TEST_CASE("audio: WAV 16·24비트·float를 읽고, 틀린 파일은 까닭을 낸다 (343)") {
  // 16비트 두 채널, 두 프레임: (0.5, -0.5), (0, 1)
  std::vector<uint8_t> d16;
  put16(d16, 16384), put16(d16, uint32_t(uint16_t(int16_t(-16384)))), put16(d16, 0), put16(d16, 32767);
  audio::Pcm p;
  std::string error;
  CHECK(audio::decode_wav(wav(1, 2, 22050, 16, d16).data(), wav(1, 2, 22050, 16, d16).size(), &p, &error));
  CHECK(p.rate == 22050 && p.channels == 2 && p.data.size() == 4);
  CHECK(std::abs(p.data[0] - 0.5f) < 1e-3 && std::abs(p.data[1] + 0.5f) < 1e-3 && std::abs(p.data[3] - 1.0f) < 1e-3);
  CHECK(std::abs(p.seconds() - 2.0 / 22050.0) < 1e-9);
  // 24비트 한 채널: -0.25
  std::vector<uint8_t> d24 = {0x00, 0x00, 0xE0};
  const auto w24 = wav(1, 1, 8000, 24, d24);
  CHECK(audio::decode_wav(w24.data(), w24.size(), &p, &error));
  CHECK(p.data.size() == 1 && std::abs(p.data[0] + 0.25f) < 1e-4);
  // float 한 채널: 0.75
  std::vector<uint8_t> df(4);
  const float f = 0.75f;
  std::memcpy(df.data(), &f, 4);
  const auto wf = wav(3, 1, 48000, 32, df);
  CHECK(audio::decode_wav(wf.data(), wf.size(), &p, &error));
  CHECK(p.data.size() == 1 && p.data[0] == 0.75f);
  // 틀린 파일
  const uint8_t junk[] = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'A', 'V', 'I', ' '};
  error.clear();
  CHECK(!audio::decode_wav(junk, sizeof junk, &p, &error));
  CHECK(!error.empty());
  // 내장 소리
  CHECK(audio::load_clip("tone:440", &error) != nullptr);
  CHECK(audio::load_clip("noise", &error) != nullptr);
  CHECK(audio::load_clip("없는파일.wav", &error) == nullptr);
}

TEST_CASE("audio: 거리 줄임은 가까운 거리 안 1, 먼 거리 밖 0, 사이는 부드럽게 (343)") {
  audio::Spec s;
  s.min_distance = 2;
  s.max_distance = 12;
  CHECK(audio::attenuation(s, 0) == 1.0);
  CHECK(audio::attenuation(s, 2) == 1.0);
  CHECK(std::abs(audio::attenuation(s, 7) - 0.25) < 1e-9);
  CHECK(audio::attenuation(s, 12) == 0.0);
  CHECK(audio::attenuation(s, 50) == 0.0);
  CHECK(audio::attenuation(s, 4) > audio::attenuation(s, 9));
}

TEST_CASE("audio: 소리를 놓고 재생하면 오른쪽 소리는 오른쪽에서, 멀면 안 들리고, 멈추면 조용하다 (343·344)") {
  Fx fx;
  fx.listen_at({0, 0, 0});
  const NodeId s = fx.sound(6, 0, 0);
  CHECK(s != 0);
  const prism::editor::Node* n = fx.ed.scene().get(s);
  CHECK(n && n->components["sound"].is_obj());
  CHECK(n->components["sound"].str("clip", "") == "tone:440");
  CHECK(!fx.source(s).flag("playing", true));
  // 고치기는 scene.set (되돌리기 됨)
  fx.run("scene.set", R"({"ids":[)" + std::to_string(s) + R"(],"component":"sound","key":"max_distance","value":20})");
  CHECK(fx.ed.scene().get(s)->components["sound"].num("max_distance", 0) == 20);
  CHECK(fx.fails("audio.clip.check", R"({"clip":"없는파일.wav"})"));
  CHECK(fx.run("audio.clip.check", R"({"clip":"chime"})").num("seconds", 0) > 0);

  Json r = fx.run("audio.play", R"({"ids":[)" + std::to_string(s) + "]}");
  CHECK(r["playing"].size() == 1);
  CHECK(fx.ed.audio().playing(s));
  fx.listen_at({0, 0, 0});
  Json info = fx.source(s);
  CHECK(info.flag("playing", false));
  CHECK(std::abs(info.num("distance", 0) - 6) < 1e-6);
  CHECK(info.num("pan", 0) > 0.9);  // 바로 오른쪽
  const double gain = info.num("gain", 0);
  CHECK(gain > 0.2 && gain < 0.8);  // 크기 0.8 × 거리 줄임
  fx.energy(256);                   // 크기를 맞춰 가는 앞 블록
  auto [l, rr] = fx.energy();
  // 머리 그늘: 440 Hz에서는 머리가 소리를 조금만 가린다 (Brown–Duda 모형으로 약 1.8 dB)
  CHECK(rr > 1.3 * l && rr > 1.0);

  // 왼쪽으로 돌아서면 (오른쪽 축이 -X) 왼쪽에서 들린다
  fx.ed.view_right = {-1, 0, 0};
  fx.ed.audio_tick();
  fx.energy(256);
  auto [l2, r2] = fx.energy();
  CHECK(l2 > 1.3 * r2);

  // 멀어지면 안 들린다
  fx.listen_at({200, 0, 0});
  CHECK(fx.source(s).num("gain", 1) == 0);
  fx.energy(256);
  auto [l3, r3] = fx.energy();
  CHECK(l3 + r3 < 1e-6);
  CHECK(fx.ed.audio().playing(s));  // 재생은 이어진다

  // 멈춤
  fx.listen_at({0, 0, 0});
  CHECK(fx.run("audio.stop", "{\"all\":true}").num("stopped", 0) == 1);
  CHECK(!fx.ed.audio().playing(s));
  auto [l4, r4] = fx.energy();
  CHECK(l4 + r4 == 0);
  // 재생은 기록에 남지 않는다: 되돌리기는 max_distance 바꿈부터
  fx.run("edit.undo");
  CHECK(fx.ed.scene().get(s)->components["sound"].num("max_distance", 0) == 25);
}

TEST_CASE("audio: 끄거나 지우면 멈추고, 전체 크기·노드 아래 소리, 플레이를 시작하면 저절로 재생 (344)") {
  Fx fx;
  fx.listen_at({0, 0, 0});
  const NodeId a = fx.sound(1, 0, 0), b = fx.sound(-1, 0, 0);
  // 그룹 아래 소리: 부모를 골라 재생
  Json g = fx.run("scene.create", R"({"shape":"empty","name":"묶음"})");
  const NodeId grp = NodeId(g.num("id", 0));
  fx.run("scene.reparent", R"({"ids":[)" + std::to_string(b) + R"(],"parent":)" + std::to_string(grp) + "}");
  fx.run("selection.set", R"({"ids":[)" + std::to_string(grp) + "]}");
  CHECK(fx.run("audio.play")["playing"].size() == 1);
  CHECK(fx.ed.audio().playing(b) && !fx.ed.audio().playing(a));
  // 끄면 멈춘다
  fx.run("scene.set", R"({"ids":[)" + std::to_string(b) + R"(],"component":"sound","key":"enabled","value":false})");
  fx.ed.audio_tick();
  CHECK(!fx.ed.audio().playing(b));
  // 모두 재생은 켜진 것만
  CHECK(fx.run("audio.play", "{\"all\":true}")["playing"].size() == 1);
  CHECK(fx.ed.audio().playing(a));
  // 전체 크기 0이면 조용하다
  fx.run("audio.set", R"({"master":0})");
  fx.energy(256);
  auto [l, r] = fx.energy();
  CHECK(l + r < 1e-9);
  fx.run("audio.set", R"({"master":1})");
  // 지우면 멈춘다
  fx.run("scene.delete", R"({"ids":[)" + std::to_string(a) + "]}");
  fx.ed.audio_tick();
  CHECK(!fx.ed.audio().playing(a));
  CHECK(fx.ed.audio().voices().empty());
  // 되풀이하지 않는 소리는 끝나면 멈춘다
  const NodeId c = fx.sound(0, 0, 1);
  fx.run("scene.set", R"({"ids":[)" + std::to_string(c) + R"(],"component":"sound","value":{"clip":"tone:440","loop":false}})");
  fx.run("audio.play", R"({"ids":[)" + std::to_string(c) + "]}");
  fx.energy(48000);
  fx.energy(4800);
  fx.ed.audio_tick();
  CHECK(!fx.ed.audio().playing(c));

  // 플레이: autoplay 소리가 저절로 돌고, 끝내면 멈춘다
  fx.run("scene.set", R"({"ids":[)" + std::to_string(c) + R"(],"component":"sound","key":"autoplay","value":true})");
  fx.run("scene.set", R"({"ids":[)" + std::to_string(c) + R"(],"component":"sound","key":"loop","value":true})");
  fx.run("play.start", R"({"mode":"none"})");
  CHECK(fx.ed.audio().playing(c));
  fx.run("play.stop", R"({"keep":"none"})");
  CHECK(!fx.ed.audio().playing(c));
  // 재생할 소리가 없으면 까닭을 낸다
  fx.run("selection.set", R"({"ids":[]})");
  fx.run("scene.delete", R"({"ids":[)" + std::to_string(c) + "," + std::to_string(b) + "]}");
  CHECK(fx.fails("audio.play", "{\"all\":true}"));
}
