// 부딪힘·긁힘·굴림 소리 (소리 개편 2단계). audio.hpp 설명 참고.
//
// 모달 합성: 재질마다 고유 진동 모드(높이·감쇠·세기)를 두고, 접촉 힘으로 그 모드를 울린다.
//  - 부딪힘: 짧은 힘 펄스. 두 재질이 단단할수록 펄스가 짧아 높은 모드까지 울린다. 짧은 딸깍(잡음)도 더한다.
//  - 긁힘: 거칠기로 거른 잡음을 모드에 계속 넣는다. 미끄러지는 속도가 빠를수록 크고 높다.
//  - 굴림: 표면 요철에 따른 작은 부딪힘을 주기적으로(속도 ÷ 요철 간격) 넣고, 낮은 울림을 더한다.
// 녹음(impact/scrape/roll)이 있는 면은 그 면의 모드 대신 녹음을 튼다.
// 오디오 스레드에서는 메모리를 새로 잡지 않는다: 고리와 소리 칸은 Mixer를 만들 때 한 번 만든다.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstring>

#include "prism/editor/audio.hpp"
#include "prism/editor/xform.hpp"
#include "audio_dsp.hpp"

namespace prism::editor::audio {
namespace {

using dsp::kPi;
constexpr int kImpactVoices = 32;
constexpr int kContinuousVoices = 16;
constexpr int kRing = 256;
constexpr int kRecent = 16;

// 판 모양 물체의 모드 높이 비율 (대략: 자유 판·막대 굽힘 모드 사이 값). 물체마다 조금씩 흔든다
constexpr float kRatios[kMaxModes] = {1.0f, 1.59f, 2.14f, 2.30f, 2.65f, 2.92f, 3.16f, 3.50f, 4.15f, 4.60f, 5.13f, 5.80f};

uint32_t hash32(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352dU;
  x ^= x >> 15;
  x *= 0x846ca68bU;
  x ^= x >> 16;
  return x;
}
float unit(uint32_t& s) {  // 0..1
  s = s * 1664525u + 1013904223u;
  return float(s >> 8) / float(1u << 24);
}

struct Osc {
  float re = 0, im = 0;  // 상태
  float cr = 1, ci = 0;  // 한 표본마다 돌리고 줄이는 수 (r·e^{iω})
  float gain = 0;        // 들어오는 힘을 얼마나 받나
};

struct Bank {
  std::array<Osc, kMaxModes> o;
  int n = 0;
  void setup(const ModeSet& m, int rate, float scale) {
    n = 0;
    for (int i = 0; i < m.count; ++i) {
      if (m.freq[size_t(i)] <= 20 || m.freq[size_t(i)] >= 0.45f * float(rate)) continue;
      Osc& x = o[size_t(n++)];
      const double w = 2 * kPi * m.freq[size_t(i)] / rate;
      const double r = std::exp(-double(m.decay[size_t(i)]) / rate);
      x.cr = float(r * std::cos(w));
      x.ci = float(r * std::sin(w));
      x.re = x.im = 0;
      x.gain = m.amp[size_t(i)] * scale;
    }
  }
  // 모드마다 힘 펄스 스펙트럼으로 무게를 줘서 친다 (tau: 펄스 길이 초)
  void strike(const ModeSet& m, float amount, float tau) {
    int k = 0;
    for (int i = 0; i < m.count && k < n; ++i) {
      if (m.freq[size_t(i)] <= 20) continue;
      const float ft = m.freq[size_t(i)] * tau * 1.5f;
      o[size_t(k)].im += amount * o[size_t(k)].gain / (1.0f + ft * ft);
      ++k;
    }
  }
  float step(float in) {
    float y = 0;
    for (int i = 0; i < n; ++i) {
      Osc& x = o[size_t(i)];
      const float re = x.re * x.cr - x.im * x.ci + in * x.gain;
      const float im = x.re * x.ci + x.im * x.cr;
      x.re = re;
      x.im = im;
      y += im;
    }
    return y;
  }
  float energy() const {
    float e = 0;
    for (int i = 0; i < n; ++i) e += o[size_t(i)].re * o[size_t(i)].re + o[size_t(i)].im * o[size_t(i)].im;
    return e;
  }
};

struct ClipPlay {
  std::shared_ptr<const Pcm> pcm;
  double cursor = 0;
  double rate = 1;
  bool loop = false;
  bool done = true;
  float next(int out_rate) {
    if (done || !pcm || pcm->data.empty()) return 0;
    const Pcm& p = *pcm;
    const size_t nf = p.data.size() / size_t(p.channels);
    if (cursor >= double(nf)) {
      if (!loop) {
        done = true;
        return 0;
      }
      cursor = std::fmod(cursor, double(nf));
    }
    const size_t a = size_t(cursor);
    float s = 0;
    for (int c = 0; c < p.channels; ++c) s += p.data[a * size_t(p.channels) + size_t(c)];
    cursor += rate * double(p.rate) / double(out_rate);
    return s / float(p.channels);
  }
};

// 2극 상태 변수 필터 (띠 통과·낮은 통과)
struct Svf {
  float lp = 0, bp = 0;
  float run(float x, float f, float q) {
    const float hp = x - lp - q * bp;
    bp += f * hp;
    lp += f * bp;
    return bp;
  }
};

struct Spatial {
  float l = 0, r = 0;          // 이번 블록 목표 크기
  float last_l = 0, last_r = 0;
  bool started = false;
  bool binaural = false;
  float send = 0;              // 잔향 보내기
  dsp::Binaural bin;
  dsp::ThreeBand tb;
  Bands3 occ{1, 1, 1};
};

void spatial(const DVec3& pos, const Listener& l, double max_d, double gain, const SpaceSettings& set, int rate, Spatial& sp) {
  const DVec3 to = pos - l.pos;
  const double d = xf::length(to);
  double att = 1.0;
  if (d > 1.0) {
    const double u = std::clamp((d - 1.0) / std::max(1e-3, max_d - 1.0), 0.0, 1.0);
    att = (1.0 - u) * (1.0 - u) / std::max(1.0, d * 0.25);
  }
  sp.binaural = set.hrtf;
  if (sp.binaural) {
    sp.bin.set(dsp::head_dir(to, l), rate, std::max(1.0, set.speed_of_sound));
    sp.l = sp.r = float(gain * att);
  } else {
    const double pan = d > 1e-6 ? std::clamp(xf::dot(to * (1.0 / d), l.right), -1.0, 1.0) : 0.0;
    const double ang = (pan + 1.0) * kPi * 0.25;
    sp.l = float(gain * att * std::cos(ang));
    sp.r = float(gain * att * std::sin(ang));
  }
  sp.send = float(gain * std::min(1.0, att * 2.0) * 0.5) * (set.occlusion ? sp.occ[1] : 1.0f);
  if (!sp.started) {
    sp.last_l = sp.l;
    sp.last_r = sp.r;
    sp.started = true;
  }
}

// 한 표본을 3대역(벽 너머)·머리 전달 함수 거쳐 내보낸다
inline void emit(Spatial& sp, float y, float k, float a_low, float a_high, bool occl, float* out, int i, float* send) {
  send[i] += y * sp.send;
  if (occl) y = sp.tb.run(y, sp.occ, a_low, a_high);
  const float gl = sp.last_l + (sp.l - sp.last_l) * k, gr = sp.last_r + (sp.r - sp.last_r) * k;
  if (sp.binaural) {
    float l = 0, r = 0;
    sp.bin.run(y, k, l, r);
    out[2 * i] += l * gl;
    out[2 * i + 1] += r * gr;
  } else {
    out[2 * i] += y * gl;
    out[2 * i + 1] += y * gr;
  }
}

}  // namespace

struct Mixer::Contacts {
  struct Impact {
    bool active = false;
    DVec3 pos;
    std::array<Bank, 2> bank;
    std::array<ClipPlay, 2> clip;
    float click = 0;       // 남은 딸깍 크기
    float click_decay = 0; // 표본마다 곱
    Svf click_f;
    float click_fc = 0.5f;
    float level = 0;       // 훔칠 때 비교용
    float clip_gain = 0;
    double age = 0;        // 초
    Spatial sp;
  };
  struct Continuous {
    bool active = false;
    ContactKind kind = ContactKind::Slide;
    uint64_t key = 0;
    DVec3 pos;
    std::array<Bank, 2> bank;
    std::array<ModeSet, 2> modes;
    std::array<ClipPlay, 2> clip;
    float amp = 0, amp_target = 0;
    float fc = 0.1f, fc_target = 0.1f;  // 정규화한 필터 계수
    float speed = 0;
    float bump_rate = 0;  // 굴림: 초당 작은 부딪힘
    float roughness = 0.5f;
    double since_update = 0;  // 초
    double hold = 0.12;
    Svf noise_f, rumble_f;
    Spatial sp;
  };
  std::array<ContactEvent, kRing> ring;
  int head = 0, count = 0;
  std::array<Impact, kImpactVoices> impacts;
  std::array<Continuous, kContinuousVoices> cont;
  ContactSettings settings;
  ContactStats stats;
  std::array<ContactStats::Recent, kRecent> recent{};
  int recent_n = 0, recent_head = 0;
  uint32_t rng = 0x9E3779B9u;
  float noise() { return unit(rng) * 2.0f - 1.0f; }

  void note(const ContactEvent& e) {
    ContactStats::Recent& r = recent[size_t(recent_head)];
    r.kind = e.kind;
    r.a = e.s[0].preset;
    r.b = e.s[1].preset;
    r.strength = e.strength;
    r.speed = e.speed;
    recent_head = (recent_head + 1) % kRecent;
    recent_n = std::min(recent_n + 1, kRecent);
  }

  void start_impact(const ContactEvent& e, int rate) {
    const float g = float(settings.gain * std::min(1.5, 0.35 * std::sqrt(std::max(0.0, e.strength))));
    // 빈 칸, 없으면 가장 조용한 칸을 쓴다
    Impact* v = nullptr;
    for (Impact& x : impacts)
      if (!x.active) {
        v = &x;
        break;
      }
    if (!v) {
      v = &impacts[0];
      for (Impact& x : impacts)
        if (x.level < v->level) v = &x;
    }
    *v = Impact{};
    v->active = true;
    v->pos = e.pos;
    v->sp.occ = e.occlusion;
    // 두 재질의 단단함 조화 평균 → 힘 펄스 길이 (0.3 ms ~ 8 ms)
    const float h = 2.0f / (1.0f / std::max(0.02f, e.s[0].hardness) + 1.0f / std::max(0.02f, e.s[1].hardness));
    const float tau = 0.008f + (0.0003f - 0.008f) * std::clamp(h, 0.0f, 1.0f);
    for (int i = 0; i < 2; ++i) {
      const Surface& s = e.s[size_t(i)];
      if (s.clip) {
        ClipPlay& c = v->clip[size_t(i)];
        c.pcm = s.clip;
        c.cursor = 0;
        c.rate = 0.95 + 0.1 * double(unit(rng));
        c.loop = false;
        c.done = false;
        v->bank[size_t(i)].n = 0;
        continue;
      }
      v->bank[size_t(i)].setup(s.modes, rate, 1.0f);
      v->bank[size_t(i)].strike(s.modes, g * 0.5f, tau);
    }
    v->click = g * 0.25f * h;
    v->click_decay = float(std::exp(-1.0 / (double(std::max(tau, 0.0005f)) * rate)));
    v->click_fc = std::clamp(float(2.0 * std::sin(kPi * std::min(0.45, 1.0 / (2.0 * tau) / rate))), 0.01f, 1.2f);
    v->level = g;
    v->clip_gain = g;
  }

  void update_continuous(const ContactEvent& e, int rate) {
    Continuous* v = nullptr;
    for (Continuous& x : cont)
      if (x.active && x.key == e.key && x.kind == e.kind) {
        v = &x;
        break;
      }
    if (!v) {
      for (Continuous& x : cont)
        if (!x.active) {
          v = &x;
          break;
        }
      if (!v) {  // 가장 작은 것을 훔친다
        v = &cont[0];
        for (Continuous& x : cont)
          if (x.amp_target < v->amp_target) v = &x;
      }
      *v = Continuous{};
      v->active = true;
      v->kind = e.kind;
      v->key = e.key;
      for (int i = 0; i < 2; ++i) {
        v->modes[size_t(i)] = e.s[size_t(i)].modes;
        v->bank[size_t(i)].setup(e.s[size_t(i)].modes, rate, 1.0f);
        if (e.s[size_t(i)].clip) {
          ClipPlay& c = v->clip[size_t(i)];
          c.pcm = e.s[size_t(i)].clip;
          c.loop = true;
          c.done = false;
          c.cursor = double(unit(rng)) * 1000.0;
        }
      }
    }
    v->pos = e.pos;
    v->sp.occ = e.occlusion;
    v->since_update = 0;
    v->hold = std::max(0.12, std::min(30.0, e.hold));
    v->speed = float(e.speed);
    v->roughness = std::max(e.s[0].roughness, e.s[1].roughness);
    const double force = std::max(0.0, e.strength);
    const double sp = std::max(0.0, e.speed);
    if (e.kind == ContactKind::Slide) {
      v->amp_target = float(settings.gain * std::min(1.0, 0.08 * std::sqrt(force) * std::pow(sp, 0.7)));
      const double fc = std::clamp(150.0 + sp * (1500.0 + 3000.0 * (1.0 - v->roughness)), 150.0, 8000.0);
      v->fc_target = float(2.0 * std::sin(kPi * std::min(0.45, fc / rate)));
    } else {
      v->amp_target = float(settings.gain * std::min(1.0, 0.06 * std::sqrt(force) * std::pow(sp, 0.8)));
      const double fc = std::clamp(60.0 + sp * 200.0, 60.0, 600.0);
      v->fc_target = float(2.0 * std::sin(kPi * std::min(0.45, fc / rate)));
      const double spacing = 0.003 + 0.03 * v->roughness;  // 요철 간격 (m)
      v->bump_rate = float(std::min(2000.0, sp / spacing));
    }
    for (int i = 0; i < 2; ++i)
      if (v->clip[size_t(i)].pcm) v->clip[size_t(i)].rate = std::clamp(0.7 + 0.3 * sp, 0.5, 2.0);
  }

  void clear() {
    count = 0;
    for (Impact& x : impacts) x.active = false;
    for (Continuous& x : cont) x.active = false;
  }
};

const char* contact_kind_name(ContactKind k) {
  switch (k) {
    case ContactKind::Impact: return "impact";
    case ContactKind::Slide: return "slide";
    case ContactKind::Roll: return "roll";
  }
  return "impact";
}

ModeSet make_modes(const acoustics::Acoustic& a, double size_m, uint32_t seed) {
  ModeSet m;
  // 기본 높이: 재질 속 소리 빠르기 √(E/ρ)에 크기를 나눈다 (경험 계수 0.12). 60 Hz ~ 6 kHz
  const double c = std::sqrt(std::max(1.0, double(a.young)) / std::max(1.0, double(a.density)));
  const double f0 = std::clamp(0.12 * c / std::max(0.02, size_m), 60.0, 6000.0);
  uint32_t s = hash32(seed ^ 0xA5A5u);
  m.count = kMaxModes;
  for (int i = 0; i < kMaxModes; ++i) {
    const double jitter = 1.0 + (double(unit(s)) - 0.5) * 0.08;
    const double f = f0 * kRatios[i] * (i ? jitter : 1.0);
    const double w = 2 * kPi * f;
    m.freq[size_t(i)] = float(f);
    m.decay[size_t(i)] = float(std::max(0.5, 0.5 * (double(a.damping_alpha) + double(a.damping_beta) * w * w)));
    m.amp[size_t(i)] = float((0.5 + 0.5 * double(unit(s))) / (1.0 + 0.3 * i));
  }
  return m;
}

Mixer::Mixer() : space_(std::make_shared<SpaceState>()), contacts_(std::make_unique<Contacts>()) {}
Mixer::~Mixer() = default;

void Mixer::contact(const ContactEvent& e) {
  std::lock_guard lock(m_);
  Contacts& C = *contacts_;
  ++C.stats.events;
  if (!C.settings.enabled) return;
  if (C.count >= kRing) {
    ++C.stats.dropped;
    return;
  }
  C.ring[size_t((C.head + C.count) % kRing)] = e;
  ++C.count;
  C.note(e);
}

void Mixer::set_contact_settings(const ContactSettings& s) {
  std::lock_guard lock(m_);
  contacts_->settings = s;
  if (!s.enabled) contacts_->clear();
}
ContactSettings Mixer::contact_settings() const {
  std::lock_guard lock(m_);
  return contacts_->settings;
}
ContactStats Mixer::contact_stats() const {
  std::lock_guard lock(m_);
  const Contacts& C = *contacts_;
  ContactStats st = C.stats;
  st.impacts = 0;
  st.continuous = 0;
  for (const auto& x : C.impacts) st.impacts += x.active ? 1 : 0;
  for (const auto& x : C.cont) st.continuous += x.active ? 1 : 0;
  for (int i = 0; i < C.recent_n; ++i) st.recent.push_back(C.recent[size_t((C.recent_head - C.recent_n + i + kRecent) % kRecent)]);
  return st;
}

std::shared_ptr<const Pcm> Mixer::clip(const std::string& path) {
  if (path.empty()) return nullptr;
  {
    std::lock_guard lock(m_);
    if (auto it = cache_.find(path); it != cache_.end()) return it->second;
  }
  std::string why;
  auto pcm = load_clip(path, &why);
  if (!pcm) return nullptr;
  std::lock_guard lock(m_);
  cache_[path] = pcm;
  return pcm;
}

void Mixer::reset_contacts() { contacts_->clear(); }

void Mixer::mix_contacts(float* out, int frames, int rate, float* send) {
  Contacts& C = *contacts_;
  const SpaceSettings& set = space_->settings;
  const float a_low = dsp::one_pole(300, rate), a_high = dsp::one_pole(3000, rate);
  const bool occl = set.occlusion;
  // 사건 꺼내기
  while (C.count > 0) {
    const ContactEvent& e = C.ring[size_t(C.head)];
    if (e.kind == ContactKind::Impact) C.start_impact(e, rate);
    else C.update_continuous(e, rate);
    C.head = (C.head + 1) % kRing;
    --C.count;
  }
  const double block = double(frames) / double(rate);
  const double maxd = C.settings.max_distance;
  for (auto& v : C.impacts) {
    if (!v.active) continue;
    spatial(v.pos, listener_, maxd, master_, set, rate, v.sp);
    float peak = 0;
    for (int i = 0; i < frames; ++i) {
      float y = v.bank[0].step(0) + v.bank[1].step(0);
      y += (v.clip[0].next(rate) + v.clip[1].next(rate)) * v.clip_gain;
      if (v.click > 1e-5f) {
        y += v.click_f.run(C.noise() * v.click, v.click_fc, 1.0f);
        v.click *= v.click_decay;
      }
      const float k = float(i + 1) / float(frames);
      emit(v.sp, y, k, a_low, a_high, occl, out, i, send);
      peak = std::max(peak, std::abs(y));
    }
    v.sp.bin.end_block();
    v.sp.last_l = v.sp.l;
    v.sp.last_r = v.sp.r;
    v.age += block;
    v.level = std::max(peak, std::sqrt(v.bank[0].energy() + v.bank[1].energy()));
    const bool clips = !v.clip[0].done || !v.clip[1].done;
    if ((v.level < 1e-4f && !clips && v.click < 1e-5f) || v.age > 6.0) v.active = false;
  }
  for (auto& v : C.cont) {
    if (!v.active) continue;
    v.since_update += block;
    if (v.since_update > v.hold) v.amp_target = 0;  // 물리가 더 알려 주지 않으면 멈춘다
    spatial(v.pos, listener_, maxd, master_, set, rate, v.sp);
    const float a0 = v.amp, a1 = v.amp_target;
    const float f0 = v.fc, f1 = v.fc_target;
    const float bump_p = v.bump_rate / float(rate);
    for (int i = 0; i < frames; ++i) {
      const float k = float(i + 1) / float(frames);
      const float amp = a0 + (a1 - a0) * k;
      const float fc = f0 + (f1 - f0) * k;
      float y = 0;
      if (v.kind == ContactKind::Slide) {
        const float bp = v.noise_f.run(C.noise(), fc, 0.7f);
        const float drive = bp * amp;
        y = drive * 0.6f + (v.bank[0].step(drive * 0.05f) + v.bank[1].step(drive * 0.05f));
      } else {
        // 굴림: 작은 부딪힘을 확률로 넣고, 낮은 울림을 더한다
        if (unit(C.rng) < bump_p) {
          const float kick = amp * (0.3f + 0.7f * unit(C.rng)) * 0.15f;
          for (int b = 0; b < 2; ++b)
            for (int m = 0; m < v.bank[size_t(b)].n; ++m) v.bank[size_t(b)].o[size_t(m)].im += kick * v.bank[size_t(b)].o[size_t(m)].gain;
        }
        const float rum = v.rumble_f.run(C.noise(), fc, 1.0f);
        y = rum * amp * 0.5f + v.bank[0].step(0) + v.bank[1].step(0);
      }
      const float speed_gain = amp;
      y += (v.clip[0].next(rate) + v.clip[1].next(rate)) * speed_gain;
      emit(v.sp, y, k, a_low, a_high, occl, out, i, send);
    }
    v.sp.bin.end_block();
    v.amp = a1;
    v.fc = f1;
    v.sp.last_l = v.sp.l;
    v.sp.last_r = v.sp.r;
    const bool quiet = v.bank[0].energy() + v.bank[1].energy() < 1e-8f || v.since_update > v.hold + 3.0;
    if (v.amp_target <= 1e-5f && v.amp <= 1e-5f && quiet) v.active = false;
  }
}

}  // namespace prism::editor::audio
