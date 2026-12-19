// 소리 공간 처리 조각 (소리 개편 3단계, 엔진 안에서만 쓴다): 3대역 크기, 머리 전달 함수(Brown·Duda 구 머리 모델),
// 잔향(지연선 8개 되먹임 망). 모두 오디오 스레드에서 돈다: 메모리는 만들 때만 잡는다.
//
// 머리 모델: C. P. Brown, R. O. Duda, "A Structural Model for Binaural Sound Synthesis" (IEEE TSAP 1998)의
// 머리 그늘 필터 H(s) = (α(θ)s + β)/(s + β), β = 2c/a, α(θ) = (1 + α_min/2) + (1 − α_min/2)·cos(θ/θ_min·π)
// (α_min 0.1, θ_min 150°)와 우드워스 귀 사이 시간 차. 귀바퀴는 반사 하나로 위·아래 느낌만 준다. 측정 데이터는 쓰지 않는다.
// 잔향: Jot식 되먹임 지연망. 줄마다 1극 필터로 가운데·높은 대역을 따로 줄여 대역별 RT60을 맞춘다.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <vector>

#include "prism/editor/audio.hpp"
#include "prism/editor/xform.hpp"

namespace prism::editor::audio::dsp {

inline constexpr double kPi = 3.14159265358979323846;

// 3대역 나누기: 300 Hz 아래 낮음, 3 kHz 위 높음, 사이 가운데
struct ThreeBand {
  float low = 0, high_lp = 0;
  float run(float x, const Bands3& g, float a_low, float a_high) {
    low += a_low * (x - low);
    high_lp += a_high * (x - high_lp);
    const float high = x - high_lp;
    const float mid = x - low - high;
    return g[0] * low + g[1] * mid + g[2] * high;
  }
};
inline float one_pole(double hz, int rate) { return float(1.0 - std::exp(-2.0 * kPi * hz / rate)); }

// 머리 전달 함수 한 소리 몫. dir: 듣는 사람 둘레 방향 (x 오른쪽, y 위, z 앞), 단위 벡터
struct Binaural {
  static constexpr int kRing = 128;  // 귀 사이 시간 차·귀바퀴 반사 (192 kHz에서도 0.66 ms를 담는다)
  std::array<float, kRing> ring{};
  int w = 0;
  struct Ear {
    float b0 = 1, b1 = 0, a1 = 0, x1 = 0, y1 = 0;
    float delay = 0, delay_prev = 0;  // 표본
  };
  std::array<Ear, 2> ear;  // 0 왼쪽, 1 오른쪽
  float pinna_delay = 8, pinna_gain = 0.15f;
  bool ready = false;

  void set(const DVec3& dir, int rate, double c) {
    const double a = 0.0875;  // 머리 반지름 (m)
    const double beta = 2 * c / a, K = 2.0 * rate;
    for (int e = 0; e < 2; ++e) {
      const double ax = e == 0 ? -1.0 : 1.0;  // 귀 축
      const double cosang = std::clamp(dir.x * ax, -1.0, 1.0);
      const double theta = std::acos(cosang);  // 0 = 귀를 바로 향함
      const double amin = 0.1, tmin = 150.0 * kPi / 180.0;
      const double alpha = (1 + amin / 2) + (1 - amin / 2) * std::cos(std::min(theta / tmin, 1.0) * kPi);
      Ear& E = ear[size_t(e)];
      E.b0 = float((alpha * K + beta) / (K + beta));
      E.b1 = float((beta - alpha * K) / (K + beta));
      E.a1 = float((beta - K) / (K + beta));
      // 우드워스 시간 차 (귀에서 먼 쪽이 늦다)
      const double ang_from_ear = theta;
      const double t = ang_from_ear < kPi / 2 ? (a / c) * (1 - std::cos(ang_from_ear)) : (a / c) * (ang_from_ear - kPi / 2 + 1);
      E.delay_prev = ready ? E.delay : float(t * rate);
      E.delay = float(std::min(t * rate, double(kRing - 4)));
    }
    // 귀바퀴: 위에서 오면 반사가 짧고, 아래에서 오면 길다 (0.1~0.35 ms)
    const double elev = std::asin(std::clamp(dir.y, -1.0, 1.0));
    pinna_delay = float(std::min((0.0001 + 0.00025 * (0.5 - elev / kPi)) * rate, double(kRing - 4)));
    ready = true;
  }
  static float tap(const std::array<float, kRing>& r, int w, float d) {
    const float pos = float(w) - d;
    const int i0 = int(std::floor(pos));
    const float fr = pos - float(i0);
    const float x0 = r[size_t((i0 % kRing + kRing) % kRing)];
    const float x1 = r[size_t(((i0 + 1) % kRing + kRing) % kRing)];
    return x0 + (x1 - x0) * fr;
  }
  // k: 블록 안 자리 0..1 (시간 차를 블록 동안 이어 바꾼다)
  void run(float x, float k, float& l, float& r) {
    ring[size_t(w)] = x;
    float out[2];
    for (int e = 0; e < 2; ++e) {
      Ear& E = ear[size_t(e)];
      const float d = E.delay_prev + (E.delay - E.delay_prev) * k;
      float v = tap(ring, w, d);
      v -= pinna_gain * tap(ring, w, d + pinna_delay);
      const float y = E.b0 * v + E.b1 * E.x1 - E.a1 * E.y1;
      E.x1 = v;
      E.y1 = y;
      out[e] = y;
    }
    w = (w + 1) % kRing;
    l = out[0];
    r = out[1];
  }
  void end_block() {
    for (Ear& E : ear) E.delay_prev = E.delay;
  }
};

// 지연선 8개 되먹임 망 (하다마드 섞기)
struct Reverb {
  static constexpr int kLines = 8;
  static constexpr int kMaxRate = 96000;
  static constexpr double kMaxDelay = 0.2;  // 초
  std::array<std::vector<float>, kLines> line;
  std::array<int, kLines> len{}, pos{};
  std::array<float, kLines> b0{}, a1{}, z{};
  std::vector<float> pre;  // 미리 지연 (잔향이 바로 붙지 않게)
  int pre_len = 1, pre_pos = 0;
  int rate = 0;
  float wet = 0;
  Bands3 rt{0.3f, 0.3f, 0.3f};
  float room = 5;

  Reverb() {
    for (auto& l : line) l.assign(size_t(kMaxRate * kMaxDelay) + 8, 0.0f);
    pre.assign(size_t(kMaxRate * 0.05) + 8, 0.0f);
  }
  void configure(int r, const Bands3& rt60, float wet_gain, float room_m) {
    rate = std::min(r, kMaxRate);
    rt = rt60;
    wet = wet_gain;
    room = room_m;
    // 서로 소인 길이 (ms), 방이 클수록 길게 (0.5배 ~ 2배)
    static constexpr double kMs[kLines] = {29.7, 37.1, 41.1, 43.7, 53.3, 59.9, 67.7, 73.1};
    const double scale = std::clamp(double(room_m) / 8.0, 0.5, 2.0);
    for (int i = 0; i < kLines; ++i) {
      int n = int(kMs[i] * scale * 0.001 * rate);
      n = std::clamp(n, 16, int(line[size_t(i)].size()) - 2);
      if (n != len[size_t(i)]) {
        len[size_t(i)] = n;
        pos[size_t(i)] %= n;
      }
      const double sec = double(n) / rate;
      const double g_mid = std::pow(10.0, -3.0 * sec / std::max(0.05, double(rt60[1])));
      const double g_high = std::pow(10.0, -3.0 * sec / std::max(0.05, double(rt60[2])));
      // 1극 필터: 0 Hz에서 g_mid, 나이퀴스트에서 g_high
      const double a = (g_mid - g_high) / (g_mid + g_high);
      a1[size_t(i)] = float(-a);
      b0[size_t(i)] = float(g_mid * (1 - a));
    }
    pre_len = std::clamp(int(std::min(0.04, 0.004 + room_m / 343.0) * rate), 1, int(pre.size()) - 1);
    pre_pos %= pre_len;
  }
  void run(float in, float& l, float& r) {
    if (!rate) {
      l = r = 0;
      return;
    }
    const float x = pre[size_t(pre_pos)];
    pre[size_t(pre_pos)] = in;
    pre_pos = (pre_pos + 1) % pre_len;
    float o[kLines];
    for (int i = 0; i < kLines; ++i) o[i] = line[size_t(i)][size_t(pos[size_t(i)])];
    // 하다마드 8 (정규화 1/√8)
    float h[kLines];
    for (int i = 0; i < kLines; ++i) h[i] = o[i];
    for (int len2 = 1; len2 < kLines; len2 <<= 1)
      for (int i = 0; i < kLines; i += len2 << 1)
        for (int j = i; j < i + len2; ++j) {
          const float a = h[j], b = h[j + len2];
          h[j] = a + b;
          h[j + len2] = a - b;
        }
    const float norm = 0.35355339f;
    for (int i = 0; i < kLines; ++i) {
      float v = h[i] * norm + x * 0.35f;
      // 줄 끝 필터 (대역별 줄어듦)
      z[size_t(i)] = b0[size_t(i)] * v - a1[size_t(i)] * z[size_t(i)];
      line[size_t(i)][size_t(pos[size_t(i)])] = z[size_t(i)];
      pos[size_t(i)] = (pos[size_t(i)] + 1) % len[size_t(i)];
    }
    l = wet * (o[0] + o[2] + o[4] + o[6]) * 0.5f;
    r = wet * (o[1] + o[3] + o[5] + o[7]) * 0.5f;
  }
  void clear() {
    for (auto& v : line) std::fill(v.begin(), v.end(), 0.0f);
    std::fill(pre.begin(), pre.end(), 0.0f);
    z.fill(0);
  }
};

// 듣는 사람 둘레 방향 (x 오른쪽, y 위, z 앞)
inline DVec3 head_dir(const DVec3& to, const Listener& l) {
  const double d = xf::length(to);
  if (d < 1e-6) return {0, 0, 1};
  const DVec3 u = to * (1.0 / d);
  const DVec3 right = xf::length(l.right) > 1e-9 ? xf::normalize(l.right) : DVec3{1, 0, 0};
  DVec3 fwd = xf::length(l.forward) > 1e-9 ? xf::normalize(l.forward) : DVec3{0, 0, -1};
  const DVec3 up = xf::normalize(xf::cross(right, fwd));
  return {xf::dot(u, right), xf::dot(u, up), xf::dot(u, fwd)};
}

}  // namespace prism::editor::audio::dsp

namespace prism::editor::audio {

// 소리 노드 하나의 공간 처리 상태 (본 스레드가 play()에서 만든다)
struct VoiceDsp {
  dsp::ThreeBand tb;
  dsp::Binaural bin;
  std::vector<float> hist;  // 지난 소리 (초기 반사용, 0.15초)
  int hist_w = 0;
  VoiceDsp() : hist(size_t(dsp::Reverb::kMaxRate * 0.15) + 8, 0.0f) {}
};

struct Mixer::SpaceState {
  SpaceSettings settings;
  Environment env;
  bool env_dirty = true;
  dsp::Reverb reverb;
  std::vector<float> send;  // 블록마다 잔향으로 보내는 모노
  std::map<NodeId, Bands3> occlusion;
  DVec3 listener_prev{0, 0, 0}, listener_vel{0, 0, 0};
  bool listener_has_prev = false;
  double clock_prev = -1;
  SpaceState() : send(16384, 0.0f) {}
};

}  // namespace prism::editor::audio
