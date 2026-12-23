// 소리 (C5-1 343·344): 노드에 붙은 sound 컴포넌트를 공간 소리로 섞는다.
//
//  - sound 컴포넌트: clip(소리 파일 .wav 경로 또는 내장 "tone:440"·"noise"·"chime"), 크기, 되풀이,
//    가까운 거리(이 안은 다 들림)·먼 거리(이 밖은 안 들림), 켬, 저절로 재생(플레이를 시작하면).
//  - 듣는 자리는 앱이 매 프레임 카메라로 넣는다. 거리로 줄이고 카메라 오른쪽 축으로 좌우를 나눈다.
//  - Mixer는 장치와 상관없다: 앱(SDL3 소리, 웹 Web Audio)이 오디오 스레드에서 mix()로 소리를 당겨 간다.
//    장치가 없어도(테스트·헤드리스) 재생 상태·크기·좌우는 그대로 돈다.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "prism/editor/acoustics.hpp"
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

// ---- 부딪힘·긁힘·굴림 소리 (소리 개편 2단계) ----
// 재질의 고유 진동 모드 (모달 합성). 몸체를 만들 때 한 번 구해 둔다
inline constexpr int kMaxModes = 12;
struct ModeSet {
  int count = 0;
  std::array<float, kMaxModes> freq{};   // Hz
  std::array<float, kMaxModes> decay{};  // 1/s (레일리 ½(α + βω²))
  std::array<float, kMaxModes> amp{};
};
// size_m: 몸체 크기(가장 긴 변). seed: 같은 물체는 늘 같은 소리 (몸체 id)
ModeSet make_modes(const acoustics::Acoustic& a, double size_m, uint32_t seed);

enum class ContactKind { Impact, Slide, Roll };
const char* contact_kind_name(ContactKind k);

// 접촉한 한쪽 면: 울림 모드, 단단함·거칠기, 녹음(있으면 합성 대신)
struct Surface {
  ModeSet modes;
  float hardness = 0.5f;
  float roughness = 0.4f;
  std::array<char, 24> preset{};  // 프리셋 이름 (오디오 스레드가 복사해도 메모리를 잡지 않게 고정 길이)
  std::shared_ptr<const Pcm> clip;  // 부딪힘: 고른 impact 녹음, 긁힘·굴림: 되풀이 녹음
};

struct ContactEvent {
  ContactKind kind = ContactKind::Impact;
  uint64_t key = 0;     // 같은 두 몸체 쌍 (긁힘·굴림은 같은 key로 이어진다)
  DVec3 pos{0, 0, 0};
  double strength = 0;  // 부딪힘: 충격량 N·s, 긁힘·굴림: 누르는 힘 N
  double speed = 0;     // 부딪힘: 다가온 속도, 긁힘: 미끄러짐, 굴림: 굴러가는 표면 속도 (m/s)
  double hold = 0;      // 긁힘·굴림: 다음 사건 없이 이만큼(초) 이어 낸다 (0이면 0.12초, 들어 보기용)
  std::array<float, 3> occlusion{1, 1, 1};  // 벽 너머 3대역 크기 (본 스레드가 광선으로 구한다)
  std::array<Surface, 2> s;
};

struct ContactSettings {
  bool enabled = true;
  double gain = 1.0;
  double min_impulse = 0.02;   // 이보다 약한 부딪힘은 소리 없음 (N·s)
  double max_distance = 60;    // 이보다 먼 접촉은 소리를 만들지 않는다 (m)
  std::string ground = "concrete";  // 땅(높이 함수·y=0 평면)의 소리 재질 프리셋
};

struct ContactStats {
  int impacts = 0;      // 지금 우는 부딪힘 소리
  int continuous = 0;   // 지금 나는 긁힘·굴림 소리
  uint64_t events = 0;  // 받은 사건 수 (누적)
  uint64_t dropped = 0; // 고리가 차서 버린 사건
  struct Recent {
    ContactKind kind = ContactKind::Impact;
    std::array<char, 24> a{}, b{};
    double strength = 0, speed = 0;
  };
  std::vector<Recent> recent;  // 마지막 사건들 (새것이 뒤, 16개까지)
};

struct Listener {
  DVec3 pos{0, 0, 0};
  DVec3 right{1, 0, 0};
  DVec3 forward{0, 0, -1};
};

// ---- 공간 음향 (소리 개편 3단계) ----
// 낮음(125·250 Hz), 가운데(500 Hz~2 kHz), 높음(4·8 kHz) 세 대역 크기
using Bands3 = std::array<float, 3>;
Bands3 bands3(const acoustics::Bands& octave);  // 옥타브 7칸 → 3대역 평균

struct SpaceSettings {
  bool reverb = true;       // 잔향
  bool reflections = true;  // 초기 반사
  bool occlusion = true;    // 벽 너머 소리 (투과 손실)
  bool doppler = true;
  bool hrtf = true;         // 머리 전달 함수 (꺼지면 같은 힘 좌우 나누기)
  double reverb_gain = 1.0;
  double speed_of_sound = 343;  // m/s
};

// 본 스레드가 듣는 자리 둘레를 광선으로 살펴 넣는 값 (audio_space.cpp의 Space가 만든다)
struct Environment {
  Bands3 rt60{0.3f, 0.3f, 0.3f};  // 잔향 시간 (초)
  float wet = 0;                  // 잔향 크기 0..1 (막힌 정도로)
  float room = 0;                 // 방 크기 (평균 거리, m)
  float enclosure = 0;            // 광선이 벽에 닿은 몫 0..1
  struct Reflection {
    DVec3 point{0, 0, 0};
    Bands3 gain{0, 0, 0};  // 반사 크기 (흡음·산란을 뺀 거울 반사 몫)
  };
  std::array<Reflection, 6> refl{};
  int refl_count = 0;
  float sky = 1;           // 위쪽 광선이 하늘로 빠지는 몫 (지붕 밑이면 0, 비 소리)
  Bands3 roof{1, 1, 1};    // 지붕이 있으면 그 너머로 남는 몫 (투과 손실)
};

// ---- 비·바람 바탕 소리 (소리 개편 4단계) ----
// 날씨가 매 프레임 넣는 값 (자연현상 쪽 Editor::set_weather_sound). 날씨를 따르면 바탕 소리가 이 값을 쓴다
struct WeatherSound {
  float rain = 0;     // 비 세기 0..1 (진눈깨비는 비와 눈을 나눠 넣는다)
  float snow = 0;     // 눈 세기 0..1 (떨어지는 소리는 거의 없고 바람 소리를 먹는다)
  float wind = 0;     // 바람 빠르기 m/s
  float gust = 0.3f;  // 돌풍 세기 0..1
  float thunder = 0;  // 1분에 번개 수
  float wet = 0;      // 땅이 젖은 정도 0..1 (빗방울이 물 튀는 소리)
};
// 오디오 스레드가 쓰는 바탕 소리 값 (본 스레드가 날씨·설정·공간 살피기로 만든다)
struct Ambience {
  WeatherSound w;
  float gain = 1;
  float sky = 1;              // 듣는 자리 위가 열린 몫
  Bands3 roof{1, 1, 1};       // 지붕 너머 남는 몫
  float hardness = 0.5f;      // 땅 재질 단단함 (빗방울 소리 밝기)
  bool water = false;         // 땅이 물이면 빗방울이 거품 소리
  bool random_thunder = true; // w.thunder로 무작위 천둥을 친다 (날씨 번개를 따를 때는 끄고 blast로 하나씩 넣는다)
};

// ---- 자리가 있는 자연 소리: 물·불 (이어지는 소리)과 천둥·폭발 (한 번) ----
// 모두 녹음 없이 만든다. 본 스레드가 초당 몇 번 듣는 자리에서 가까운 것을 골라 넣고 오디오 스레드가 만든다
enum class NatureKind : uint8_t { Waves, Lake, River, Waterfall, Fire };
const char* nature_kind_name(NatureKind k);  // waves, lake, river, waterfall, fire
inline constexpr int kMaxNature = 12;        // 한꺼번에 들리는 물·불 (작은 것부터 뺀다)
struct NatureSource {
  NatureKind kind = NatureKind::River;
  NodeId id = 0;
  DVec3 pos{0, 0, 0};     // 소리 나는 자리: 물은 듣는 사람에게 가장 가까운 물가, 폭포는 발치, 불은 타는 칸들의 가운데
  float level = 0;        // 가까이에서의 크기 0..1
  float ref = 4;          // 이 거리(m)에서 절반이 된다 (큰 물일수록 멀리 들린다)
  float size = 1;         // 불: 타는 넓이 m², 물: 폭이나 넓이의 제곱근 m (소리 결)
  float speed = 1;        // 강·폭포: 흐름 m/s, 바다·호수: 유의 파고 m
  Bands3 occlusion{1, 1, 1};
  // 지금 듣는 자리에서의 크기
  double gain(double distance) const { return level * ref / (ref + distance); }
};
enum class BlastKind : uint8_t { Thunder, Explosion, Splash };
struct Blast {
  BlastKind kind = BlastKind::Thunder;
  DVec3 pos{0, 0, 0};     // 듣는 자리까지의 거리 ÷ 소리 빠르기만큼 늦게 들린다
  float size = 4;         // 폭발: 불덩이 반지름 m, 물에 빠짐: 물체 반지름 m
  float speed = 0;        // 물에 빠짐: 수면에 닿은 빠르기 m/s
  float gain = 1;
  Bands3 occlusion{1, 1, 1};  // 폭발·물에 빠짐만. 천둥은 넓은 하늘에서 오므로 지붕(Ambience의 sky·roof)이 막는다
};

struct VoiceInfo {
  NodeId id = 0;
  std::string clip;
  bool playing = false;
  double gain = 0;      // 크기 × 거리 줄임
  double pan = 0;       // -1 왼쪽 .. 1 오른쪽
  double distance = 0;
  double time = 0;      // 클립 안 자리(초)
  double doppler = 1;   // 재생 빠르기 배율 (다가오면 1보다 크다)
  Bands3 occlusion{1, 1, 1};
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
  // dt: 앞 update 뒤 지난 초 (도플러 속도). 0 이하면 시계로 잰다
  void update(const Scene& scene, const Listener& listener, double dt = -1);
  void update(const Scene& scene) { update(scene, listener()); }
  // 오디오 스레드: 두 채널(왼·오) 늘어놓은 float frames개를 채운다 (덮어씀)
  void mix(float* out, int frames, int rate);
  std::vector<VoiceInfo> voices() const;

  void set_listener(const Listener& l);
  // 공간 음향: 설정, 환경(본 스레드가 초당 몇 번), 소리 노드마다 벽 너머 크기 (3대역, 1 = 그대로)
  void set_space_settings(const SpaceSettings& s);
  SpaceSettings space_settings() const;
  void set_environment(const Environment& e);
  Environment environment() const;
  void set_occlusion(NodeId id, const Bands3& gains);
  // 비·바람 바탕 소리 (4단계): 본 스레드가 넣고 오디오 스레드가 만든다. 모두 0이면 아무것도 하지 않는다
  void set_ambience(const Ambience& a);
  Ambience ambience() const;
  // 물·불: 이번에 들릴 것 전부 (빠진 것은 서서히 그친다). kMaxNature개까지
  void set_nature(const NatureSource* sources, int count);
  std::vector<NatureSource> nature() const;
  // 천둥·폭발 하나. 칸(16)이 차면 버린다
  void blast(const Blast& b);
  int pending_blasts() const;
  int pending_blasts(BlastKind kind) const;  // 아직 들리지 않은 것 (거리만큼 기다리는 중)
  Listener listener() const;
  // 앱이 장치를 열면 알린다 (패널이 "소리 장치 없음"을 보인다)
  void set_device(bool open, int rate);
  bool device_open() const;
  int device_rate() const;
  void set_master(double gain);
  double master() const;

  // 접촉 소리: 본 스레드(물리)가 사건을 넣고, 오디오 스레드가 mix()에서 꺼내 소리로 만든다.
  // 고리는 크기가 정해져 있고(넘치면 버린다), 소리 칸도 미리 만들어 둔다 (부딪힘 32, 긁힘·굴림 16).
  void contact(const ContactEvent& e);
  void set_contact_settings(const ContactSettings& s);
  ContactSettings contact_settings() const;
  ContactStats contact_stats() const;
  // 녹음을 읽어 둔다 (본 스레드). 못 읽으면 null
  std::shared_ptr<const Pcm> clip(const std::string& path);

  Mixer();
  ~Mixer();
  Mixer(const Mixer&) = delete;
  Mixer& operator=(const Mixer&) = delete;

 private:
  struct Voice {
    std::shared_ptr<const Pcm> pcm;
    Spec spec;
    double cursor = 0;  // 클립 프레임 자리
    double gain = 0, pan = 0, distance = 0;
    float last_l = 0, last_r = 0;  // 앞 블록 끝 크기 (튀는 소리 없게 블록마다 이어 바꾼다)
    bool started = false;
    bool done = false;
    // 공간 (3단계)
    DVec3 pos{0, 0, 0}, vel{0, 0, 0};
    bool has_pos = false;
    double doppler = 1, doppler_target = 1;
    Bands3 occ{1, 1, 1}, occ_target{1, 1, 1};
    std::shared_ptr<struct VoiceDsp> dsp;  // audio_dsp.hpp (머리 전달 함수·3대역·지난 소리)
  };
  struct SpaceState;  // audio_dsp.hpp
  std::shared_ptr<SpaceState> space_;
  struct Contacts;  // audio_contact.cpp
  void mix_contacts(float* out, int frames, int rate, float* send);  // m_ 잡은 채로, send: 잔향으로 보낼 모노
  void mix_nature(float* out, int frames, int rate, float* send);  // m_ 잡은 채로 (audio_nature.cpp)
  void reset_contacts();                                // m_ 잡은 채로
  void mix_voices(float* out, int frames, int rate);    // m_ 잡은 채로 (audio.cpp)
  std::unique_ptr<Contacts> contacts_;
  mutable std::mutex m_;
  std::map<NodeId, Voice> voices_;
  std::map<std::string, std::shared_ptr<const Pcm>> cache_;
  Listener listener_;
  bool device_ = false;
  int rate_ = 0;
  double master_ = 1.0;
};

}  // namespace prism::editor::audio
