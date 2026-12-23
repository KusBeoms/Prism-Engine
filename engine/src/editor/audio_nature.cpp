// 자리가 있는 자연 소리 합성: 파도·호수·강·폭포·불 (이어지는 소리), 천둥·폭발 (한 번). 녹음을 쓰지 않는다.
//  - 파도: 부풀고(낮은 소리) 부서지고(밝은 소리) 쓸려 가는(쉬익) 주기 둘을 어긋나게 겹친다. 파고가 높을수록 느리고 크다
//  - 호수: 같은 식을 짧고 작게, 찰랑이는 거품을 더한다
//  - 강: 띠를 거른 잡음과 물거품 울림(민나르트). 빠를수록 거품이 잦고 밝다
//  - 폭포: 넓은 띠 잡음과 낮은 울림
//  - 불: 낮은 너울, 쉬익, 타닥(짧은 울림, 크기가 들쭉날쭉). 타는 넓이가 넓을수록 잦다
//  - 천둥: 번개까지의 거리만큼 늦게. 가까우면 찢는 소리와 밝은 우르릉, 멀면 공기가 높은 소리를 먹어 낮고 길다
//  - 물에 빠짐: 철썩(수면을 치는 순간), 잠시 뒤 물속 빈자리가 닫히는 낮은 퐁(민나르트), 되떨어지는 물방울
//  - 폭발: 터지는 순간의 딱, 내려가는 낮은 울림, 잦아드는 잡음, 떨어지는 부스러기
// 오디오 스레드는 메모리를 잡지 않는다 (칸은 만들 때 한 번).
#include <algorithm>
#include <chrono>
#include <cmath>

#include "audio_dsp.hpp"
#include "prism/editor/audio.hpp"

namespace prism::editor::audio {
namespace {

constexpr int kBlasts = 16;

double wall_seconds() {
  return double(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()) * 1e-6;
}

// 짧은 울림 하나 (거품, 타닥)
struct Ping {
  float re = 0, im = 0, cr = 1, ci = 0;
  int left = 0;
  void start(float hz, float tau, float amp, int rate) {
    const float w = float(2 * dsp::kPi) * std::min(hz, 0.45f * float(rate)) / float(rate);
    const float r = std::exp(-1.0f / (tau * float(rate)));
    cr = r * std::cos(w), ci = r * std::sin(w);
    re = 0, im = amp;
    left = int(tau * 7.0f * float(rate)) + 1;
  }
  float next() {
    if (left <= 0) return 0;
    --left;
    const float x = re * cr - im * ci;
    im = re * ci + im * cr;
    re = x;
    return re;  // 0에서 시작해 튀지 않는다
  }
};
struct Pings {
  std::array<Ping, 12> p{};
  void add(float hz, float tau, float amp, int rate) {
    for (Ping& x : p)
      if (x.left <= 0) {
        x.start(hz, tau, amp, rate);
        return;
      }
  }
  float next() {
    float s = 0;
    for (Ping& x : p) s += x.next();
    return s;
  }
};

struct Rng {
  uint32_t s = 0x2F6E2B1u;
  float uni() {
    s ^= s << 13, s ^= s >> 17, s ^= s << 5;
    return float(s >> 8) * (1.0f / 16777216.0f);
  }
  float noise() { return uni() * 2.0f - 1.0f; }
};

}  // namespace

struct Nature {
  struct Voice {
    bool active = false, wanted = false;
    NatureSource src;
    dsp::Spatial sp;
    Bands3 occ_target{1, 1, 1};
    double amp = 0;  // 지금 크기 (목표를 0.15초쯤에 걸쳐 따라간다)
    float a = 0, b = 0, c = 0, d = 0;  // 필터 상태
    float slow = 0, slow_target = 0;   // 느린 흔들림
    int slow_left = 0;
    std::array<float, 2> phase{0.0f, 0.55f}, period{7, 8.5f}, height{1, 0.8f};  // 파도 주기 둘
    Pings pings;
  };
  struct Boom {
    bool active = false;
    Blast b;
    double pushed = 0;       // 넣은 때 (장치가 닫힌 동안 쌓인 옛 소리를 버린다)
    bool started = false;    // 오디오 스레드가 기다림을 셌다
    int64_t wait = 0;        // 남은 표본
    double t = 0;            // 소리가 난 뒤 (초)
    double length = 4;
    double distance = 0;
    float near = 0;          // 천둥: 1 가까움 .. 0 멂
    float env = 0, lp1 = 0, lp2 = 0, hp = 0, sub = 0;
    double next_clap = 0;
    dsp::Spatial sp;
    Pings debris;
  };
  std::array<Voice, kMaxNature> voices;
  std::array<Boom, kBlasts> booms;
  std::array<NatureSource, kMaxNature> now{};
  int count = 0;
  Rng rng;

  // 한 표본 (세기 1쯤에서 제곱평균 0.2 안팎)
  float step(Voice& v, int rate, const std::array<float, 4>& k);
  float thunder(Boom& b, int rate, float dt);
  float explosion(Boom& b, int rate, float dt);
  float splash(Boom& b, int rate, float dt);
};

float Nature::step(Voice& v, int rate, const std::array<float, 4>& k) {
  const float n = rng.noise();
  if (--v.slow_left <= 0) {
    v.slow_target = rng.noise();
    v.slow_left = int((0.15f + 0.6f * rng.uni()) * float(rate));
  }
  v.slow += k[3] * (v.slow_target - v.slow);
  const float s = v.src.speed;
  switch (v.src.kind) {
    case NatureKind::Waves:
    case NatureKind::Lake: {
      const bool sea = v.src.kind == NatureKind::Waves;
      float swell = 0, bright = 0;
      for (size_t i = 0; i < 2; ++i) {
        v.phase[i] += 1.0f / (v.period[i] * float(rate));
        if (v.phase[i] >= 1) {
          v.phase[i] -= 1;
          v.period[i] = sea ? (4.0f + 2.0f * std::min(s, 3.0f)) * (0.8f + 0.5f * rng.uni()) : 1.2f + 1.6f * rng.uni();
          v.height[i] = 0.5f + 0.5f * rng.uni();
        }
        const float p = v.phase[i];
        float e, br;  // 부풂 → 부서짐 → 쓸려 감
        if (p < 0.4f) e = p * p * 2.2f, br = 0.1f * p;
        else if (p < 0.46f) e = 0.35f + (p - 0.4f) * 10.8f, br = (p - 0.4f) * 15.0f;
        else {
          const float q = (1.0f - p) * (1.0f / 0.54f);
          e = q * q, br = 0.5f + 0.4f * q;
        }
        swell += e * v.height[i];
        bright = std::max(bright, br * e);
      }
      v.a += k[0] * (n - v.a);                          // 낮은 우웅
      v.b += (k[1] + (k[2] - k[1]) * bright) * (n - v.b);  // 부서질수록 밝다
      float y = (v.a * 2.2f + v.b * 0.8f) * (0.12f + swell);
      if (!sea) {
        if (rng.uni() < 6.0f / float(rate)) v.pings.add(500 + 900 * rng.uni(), 0.008f + 0.02f * rng.uni(), 0.25f * rng.uni(), rate);
        y += v.pings.next();
      }
      return y;
    }
    case NatureKind::River: {
      v.a += k[0] * (n - v.a);
      v.b += k[1] * (n - v.b);
      v.c += k[2] * (n - v.c);
      const float body = v.b - v.a, hiss = v.c - v.b;
      const float fast = std::min(1.0f, s / 3.0f);
      if (rng.uni() < (15.0f + 60.0f * fast) / float(rate))
        v.pings.add(350 + 1400 * rng.uni() * rng.uni() + 400 * fast, 0.006f + 0.025f * rng.uni(), 0.3f * rng.uni() * rng.uni(), rate);
      return (body * (0.9f + 0.25f * v.slow) + hiss * (0.15f + 0.5f * fast)) * 1.5f + v.pings.next();
    }
    case NatureKind::Waterfall: {
      v.a += k[0] * (n - v.a);
      v.b += k[1] * (v.a - v.b);
      v.c += k[2] * (n - v.c);
      return v.b * 3.5f * (1.0f + 0.25f * v.slow) + v.c * 0.8f;
    }
    case NatureKind::Fire: {
      v.a += k[0] * (n - v.a);
      v.b += k[0] * (v.a - v.b);
      v.c += k[2] * (n - v.c);
      const float rate_s = std::min(70.0f, 5.0f + 5.0f * std::sqrt(v.src.size));
      if (rng.uni() < rate_s / float(rate)) {
        const float u = rng.uni();
        v.pings.add(900 + 4500 * rng.uni(), 0.0004f + 0.003f * rng.uni() * rng.uni(), 0.08f + 1.6f * u * u * u * u * u, rate);
      }
      const float flutter = std::max(0.2f, 1.0f + 0.8f * v.slow);
      return v.b * 3.0f * flutter + (n - v.c) * 0.06f * flutter + v.pings.next();
    }
  }
  return 0;
}

float Nature::thunder(Boom& b, int rate, float dt) {
  // 갈래마다 다른 때 닿는 소리: 무작위로 다시 커지며 잦아든다
  if (b.t >= b.next_clap) {
    const float left = float(1.0 - b.t / b.length);
    b.env = std::max(b.env, (b.t == 0 ? 1.0f : 0.25f + 0.65f * rng.uni()) * std::max(0.0f, left));
    b.next_clap = b.t + 0.12 + (0.25 + 0.5 * b.t) * double(rng.uni());
  }
  b.env -= b.env * dt * (1.1f + 1.4f * b.near);
  const float fc = 70.0f + 700.0f * b.near * b.near * std::max(0.1f, b.env);
  const float k = dsp::one_pole(fc, rate), n = rng.noise();
  b.lp1 += k * (n - b.lp1);
  b.lp2 += k * (b.lp1 - b.lp2);
  const float fade = float(std::min(1.0, (b.length - b.t) * 1.5));
  // 거른 잡음은 폭이 좁을수록 작아지므로 되돌린다
  float y = b.lp2 * 0.6f / std::sqrt(k * 0.09f + 1e-6f) * b.env * fade;
  if (b.t < 0.25 && b.near > 0.3f) {  // 찢는 소리
    b.hp += dsp::one_pole(1500, rate) * (n - b.hp);
    const float e = float(1.0 - b.t / 0.25);
    y += (n - b.hp) * e * e * (rng.uni() < 0.3f ? 1.0f : 0.35f) * (b.near - 0.3f) * 0.8f;
  }
  return y;
}

float Nature::explosion(Boom& b, int rate, float dt) {
  const float t = float(b.t), big = std::max(0.5f, b.b.size / 4.0f), slow = std::cbrt(big);
  const float e = std::exp(-2.6f * t / slow), n = rng.noise();
  const float k = dsp::one_pole(90 + 1500 * std::exp(-7 * t / slow), rate);
  b.lp1 += k * (n - b.lp1);
  b.lp2 += k * (b.lp1 - b.lp2);
  b.sub += float(2 * dsp::kPi) * (28 + 45 * std::exp(-5 * t)) / slow * dt;
  float y = b.lp2 * 0.3f / std::sqrt(k * 0.09f + 1e-6f) * e + 0.5f * std::sin(b.sub) * std::exp(-4 * t / slow);
  if (t < 0.02f) y += n * (1 - t / 0.02f) * 0.7f;
  if (t > 0.25f && t < 2.2f && rng.uni() < 45.0f * (1 - t / 2.2f) / float(rate))
    b.debris.add(500 + 3500 * rng.uni(), 0.001f + 0.006f * rng.uni(), 0.12f * rng.uni(), rate);
  const float fade = float(std::min(1.0, (b.length - b.t) * 2.0));
  return (y * std::min(1.0f, t * 1000.0f) + b.debris.next()) * fade;
}

float Nature::splash(Boom& b, int rate, float dt) {
  const float t = float(b.t), size = std::clamp(b.b.size, 0.03f, 5.0f), hard = std::min(1.0f, b.b.speed / 8.0f), n = rng.noise();
  // 철썩: 클수록 낮고 길다
  const float slow = std::cbrt(size / 0.3f);
  const float k = dsp::one_pole((900 + 3500 * hard) / slow * std::exp(-5 * t / slow) + 250, rate);
  b.lp1 += k * (n - b.lp1);
  b.hp += dsp::one_pole(120 / slow, rate) * (b.lp1 - b.hp);
  const float slap = std::min(1.0f, t * 400.0f) * std::exp(-9 * t / slow);
  float y = (b.lp1 - b.hp) * 0.45f / std::sqrt(k * 0.5f + 1e-4f) * slap * (0.4f + 0.6f * hard);
  // 빈자리가 닫히며 갇힌 공기의 울림: 반지름이 물체의 1/8쯤인 거품, 닫히며 조금 높아진다
  const float at = 0.09f * slow;
  if (t > at) {
    const float s = t - at, hz = std::clamp(3.26f / (size * 0.125f), 45.0f, 900.0f) * (1.0f + 0.5f * std::min(1.0f, s / (0.15f * slow)));
    b.sub += float(2 * dsp::kPi) * hz * dt;
    y += 0.55f * std::sin(b.sub) * std::min(1.0f, s * 150.0f) * std::exp(-11 * s / slow);
  }
  // 되떨어지는 물방울과 잔거품
  const float rest = 1.0f - t / float(b.length);
  if (t > 0.12f && rng.uni() < (20.0f + 110.0f * hard * std::min(2.0f, slow)) * rest * rest / float(rate))
    b.debris.add(500 + 2300 * rng.uni() * rng.uni(), 0.004f + 0.012f * rng.uni(), 0.16f * rng.uni() * rng.uni(), rate);
  const float fade = std::min(1.0f, float(b.length - b.t) * 5.0f);
  return (y + b.debris.next()) * fade;
}

Mixer::SpaceState::SpaceState() : send(16384, 0.0f), nature(std::make_unique<Nature>()) {}
Mixer::SpaceState::~SpaceState() = default;

const char* nature_kind_name(NatureKind k) {
  switch (k) {
    case NatureKind::Waves: return "waves";
    case NatureKind::Lake: return "lake";
    case NatureKind::River: return "river";
    case NatureKind::Waterfall: return "waterfall";
    case NatureKind::Fire: return "fire";
  }
  return "";
}

void Mixer::set_nature(const NatureSource* sources, int count) {
  std::lock_guard lock(m_);
  Nature& N = *space_->nature;
  N.count = std::clamp(count, 0, kMaxNature);
  std::copy_n(sources, N.count, N.now.begin());
}

std::vector<NatureSource> Mixer::nature() const {
  std::lock_guard lock(m_);
  const Nature& N = *space_->nature;
  return {N.now.begin(), N.now.begin() + N.count};
}

void Mixer::blast(const Blast& b) {
  if (b.gain <= 0) return;
  const double now = wall_seconds();
  std::lock_guard lock(m_);
  for (Nature::Boom& x : space_->nature->booms) {
    // 장치가 닫혀 아무도 꺼내지 않은 옛 소리 자리는 다시 쓴다
    if (x.active && (x.started || now - x.pushed < 2.0)) continue;
    x = {};
    x.active = true;
    x.b = b;
    x.pushed = now;
    return;
  }
}

int Mixer::pending_blasts(BlastKind kind) const {
  std::lock_guard lock(m_);
  int n = 0;
  for (const Nature::Boom& x : space_->nature->booms) n += x.active && x.b.kind == kind && (!x.started || x.wait > 0);
  return n;
}
int Mixer::pending_blasts() const { return pending_blasts(BlastKind::Thunder) + pending_blasts(BlastKind::Explosion) + pending_blasts(BlastKind::Splash); }

void Mixer::mix_nature(float* out, int frames, int rate, float* send) {
  SpaceState& S = *space_;
  Nature& N = *S.nature;
  const SpaceSettings& set = S.settings;
  const Ambience& amb = S.amb;
  const float a_low = dsp::one_pole(300, rate), a_high = dsp::one_pole(3000, rate);
  const float dt = 1.0f / float(rate);
  const double block = double(frames) / double(rate);
  const float follow = float(1.0 - std::exp(-block / 0.15));

  // ---- 물·불 ----
  for (Nature::Voice& v : N.voices) v.wanted = false;
  for (int i = 0; i < N.count; ++i) {
    const NatureSource& s = N.now[size_t(i)];
    Nature::Voice* slot = nullptr;
    for (Nature::Voice& v : N.voices) {
      if (v.active && v.src.id == s.id && v.src.kind == s.kind) {
        slot = &v;
        break;
      }
      if (!v.active && !slot) slot = &v;
    }
    if (!slot) continue;  // 그치는 소리가 자리를 비우면 다음 블록에 들어온다
    if (!slot->active) {
      *slot = {};
      slot->active = true;
      slot->sp.occ = s.occlusion;
      slot->phase[0] = N.rng.uni();
      slot->phase[1] = std::fmod(slot->phase[0] + 0.5f, 1.0f);
    }
    slot->src = s;
    slot->occ_target = s.occlusion;
    slot->wanted = true;
  }
  for (Nature::Voice& v : N.voices) {
    if (!v.active) continue;
    const double d = xf::length(v.src.pos - listener_.pos);
    const double target = v.wanted ? v.src.gain(d) * master_ : 0.0;
    v.amp += double(follow) * (target - v.amp);
    if (!v.wanted && v.amp < 1e-4) {
      v.active = false;
      continue;
    }
    for (size_t b = 0; b < 3; ++b) v.sp.occ[b] += follow * (v.occ_target[b] - v.sp.occ[b]);
    dsp::place(v.src.pos, listener_, v.amp, v.amp * 0.4, set, rate, v.sp);
    std::array<float, 4> k{};
    k[3] = dsp::one_pole(1.5, rate);
    switch (v.src.kind) {
      case NatureKind::Waves: k[0] = dsp::one_pole(160, rate), k[1] = dsp::one_pole(350, rate), k[2] = dsp::one_pole(5000, rate); break;
      case NatureKind::Lake: k[0] = dsp::one_pole(300, rate), k[1] = dsp::one_pole(500, rate), k[2] = dsp::one_pole(2500, rate); break;
      case NatureKind::River: k[0] = dsp::one_pole(250, rate), k[1] = dsp::one_pole(1100, rate), k[2] = dsp::one_pole(6000, rate); break;
      case NatureKind::Waterfall: k[0] = dsp::one_pole(180, rate), k[1] = dsp::one_pole(180, rate), k[2] = dsp::one_pole(4500, rate); break;
      case NatureKind::Fire: k[0] = dsp::one_pole(110, rate), k[2] = dsp::one_pole(4000, rate), k[3] = dsp::one_pole(4, rate); break;
    }
    for (int i = 0; i < frames; ++i)
      dsp::emit(v.sp, N.step(v, rate, k), float(i + 1) / float(frames), a_low, a_high, true, out, i, send);
    dsp::end_block(v.sp);
  }

  // ---- 천둥·폭발 ----
  if (amb.random_thunder && amb.w.thunder > 0 && N.rng.uni() < float(1.0 - std::exp(-double(amb.w.thunder) / 60.0 * block))) {
    for (Nature::Boom& x : N.booms) {
      if (x.active) continue;
      x = {};
      x.active = true;
      const double az = 2 * dsp::kPi * double(N.rng.uni()), dist = 300 + 2500 * double(N.rng.uni());
      x.b.pos = listener_.pos + DVec3{std::sin(az) * dist * 0.87, dist * 0.5, std::cos(az) * dist * 0.87};
      x.b.gain = amb.gain;
      x.pushed = wall_seconds();
      break;
    }
  }
  for (Nature::Boom& x : N.booms) {
    if (!x.active) continue;
    const bool thunder = x.b.kind == BlastKind::Thunder, splash = x.b.kind == BlastKind::Splash;
    if (!x.started) {
      if (wall_seconds() - x.pushed > 2.0) {  // 장치가 닫힌 동안 친 것
        x.active = false;
        continue;
      }
      x.started = true;
      x.distance = xf::length(x.b.pos - listener_.pos);
      x.wait = int64_t(x.distance / std::max(1.0, set.speed_of_sound) * rate);
      if (thunder) {
        x.near = float(std::exp(-x.distance / 1800.0));
        x.length = 3.5 + 2.5 * double(N.rng.uni()) + std::min(5.0, x.distance / 1500.0);
      } else if (splash) {
        x.length = 0.9 + 0.8 * std::cbrt(double(std::clamp(x.b.size, 0.03f, 5.0f)));
        x.sp.occ = x.b.occlusion;
      } else {
        x.length = 2.5 + 1.2 * std::cbrt(double(x.b.size) / 4.0);
        x.sp.occ = x.b.occlusion;
      }
    }
    int at = 0;
    if (x.wait > 0) {
      const int64_t skip = std::min<int64_t>(x.wait, frames);
      x.wait -= skip;
      at = int(skip);
      if (at >= frames) continue;
    }
    double amp;
    if (thunder) {
      amp = 0.15 + 0.75 * std::exp(-x.distance / 2200.0);
      // 닫힌 곳에서도 낮은 우르릉은 벽을 넘어온다
      constexpr Bands3 kLeak{0.35f, 0.1f, 0.03f};
      for (size_t b = 0; b < 3; ++b) x.sp.occ[b] = amb.sky + (1 - amb.sky) * std::max(amb.roof[b], kLeak[b]);
    } else if (splash) {
      // 물체가 클수록, 빠를수록 크다 (사람 크기가 5 m/s로 빠지면 가까이에서 0.6쯤)
      const double size = std::clamp(double(x.b.size), 0.03, 5.0), ref = 2.0 + 6.0 * size;
      amp = std::min(1.0, 0.9 * std::pow(size, 0.6) * std::min(1.5, 0.15 + double(x.b.speed) / 5.0)) * ref / (ref + x.distance);
    } else {
      const double ref = 5.0 * double(x.b.size);
      amp = std::min(1.2, std::pow(double(x.b.size) / 4.0, 0.3)) * ref / (ref + x.distance);
      // 먼 폭발은 공기가 높은 소리를 먹는다
      x.sp.occ[2] = x.b.occlusion[2] * float(std::exp(-x.distance / 500.0));
    }
    amp *= double(x.b.gain) * master_;
    dsp::place(x.b.pos, listener_, amp, amp * 0.35, set, rate, x.sp);
    for (int i = at; i < frames && x.t < x.length; ++i) {
      const float y = thunder ? N.thunder(x, rate, dt) : splash ? N.splash(x, rate, dt) : N.explosion(x, rate, dt);
      dsp::emit(x.sp, y, float(i + 1) / float(frames), a_low, a_high, true, out, i, send);
      x.t += double(dt);
    }
    dsp::end_block(x.sp);
    if (x.t >= x.length) x.active = false;
  }
}

}  // namespace prism::editor::audio
