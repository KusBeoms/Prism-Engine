// 소리 (C5-1 343·344): 노드에 붙은 sound 컴포넌트를 공간 소리로 섞는다.
//
//  - sound 컴포넌트: clip(소리 파일 .wav 경로 또는 내장 "tone:440"·"noise"·"chime"), 크기, 되풀이,
//    가까운 거리(이 안은 다 들림)·먼 거리(이 밖은 안 들림), 켬, 저절로 재생(플레이를 시작하면).
//  - 듣는 자리는 앱이 매 프레임 카메라로 넣는다. 거리로 줄이고 카메라 오른쪽 축으로 좌우를 나눈다.
//  - Mixer는 장치와 상관없다: 앱(SDL3 소리, 웹 Web Audio)이 오디오 스레드에서 mix()로 소리를 당겨 간다.
//    장치가 없어도(테스트·헤드리스) 재생 상태·크기·좌우는 그대로 돈다.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "prism/editor/scene.hpp"
#include "prism/math.hpp"

namespace prism::editor::audio {

struct Pcm {
  int rate = 48000;
  int channels = 1;
  std::vector<float> data;  // 채널 섞어 늘어놓음
  double seconds() const { return channels > 0 && rate > 0 ? double(data.size()) / double(channels) / double(rate) : 0.0; }
};

// WAV (PCM 8·16·24·32비트 정수, 32비트 실수; 채널 아무 수)를 읽는다
bool decode_wav(const uint8_t* bytes, size_t size, Pcm* out, std::string* error);
// 내장 소리 또는 .wav 파일
std::shared_ptr<const Pcm> load_clip(const std::string& clip, std::string* error);

struct Spec {
  std::string clip = "tone:440";
  double volume = 0.8;
  bool loop = true;
  double min_distance = 2;
  double max_distance = 25;
  bool autoplay = false;
  bool enabled = true;
};
Spec spec_of(const Json& sound);
// 거리에 따른 크기 0..1: 가까운 거리 안은 1, 먼 거리 밖은 0, 사이는 (1-u)² (u = 0..1)
double attenuation(const Spec& s, double distance);

struct Listener {
  DVec3 pos{0, 0, 0};
  DVec3 right{1, 0, 0};
};

struct VoiceInfo {
  NodeId id = 0;
  std::string clip;
  bool playing = false;
  double gain = 0;      // 크기 × 거리 줄임
  double pan = 0;       // -1 왼쪽 .. 1 오른쪽
  double distance = 0;
  double time = 0;      // 클립 안 자리(초)
  double length = 0;
};

class Mixer {
 public:
  // 그 노드 소리를 처음부터. 클립을 못 읽으면 거짓
  bool play(NodeId id, const Spec& spec, std::string* error);
  void stop(NodeId id);
  void stop_all();
  bool playing(NodeId id) const;
  // 앱 매 프레임 (또는 명령 뒤): 자리·크기·좌우를 맞추고, 지워졌거나 꺼진 노드의 소리는 멈춘다
  void update(const Scene& scene, const Listener& listener);
  void update(const Scene& scene) { update(scene, listener()); }
  // 오디오 스레드: 두 채널(왼·오) 늘어놓은 float frames개를 채운다 (덮어씀)
  void mix(float* out, int frames, int rate);
  std::vector<VoiceInfo> voices() const;

  void set_listener(const Listener& l);
  Listener listener() const;
  // 앱이 장치를 열면 알린다 (패널이 "소리 장치 없음"을 보인다)
  void set_device(bool open, int rate);
  bool device_open() const;
  int device_rate() const;
  void set_master(double gain);
  double master() const;

 private:
  struct Voice {
    std::shared_ptr<const Pcm> pcm;
    Spec spec;
    double cursor = 0;  // 클립 프레임 자리
    double gain = 0, pan = 0, distance = 0;
    float last_l = 0, last_r = 0;  // 앞 블록 끝 크기 (튀는 소리 없게 블록마다 이어 바꾼다)
    bool started = false;
    bool done = false;
  };
  mutable std::mutex m_;
  std::map<NodeId, Voice> voices_;
  std::map<std::string, std::shared_ptr<const Pcm>> cache_;
  Listener listener_;
  bool device_ = false;
  int rate_ = 0;
  double master_ = 1.0;
};

}  // namespace prism::editor::audio
