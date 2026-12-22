// 소리 섞기 (C5-1 343·344). audio.hpp 설명 참고.
#include "prism/editor/audio.hpp"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

#include "prism/editor/geometry.hpp"
#include "audio_dsp.hpp"

namespace prism::editor::audio {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kRate = 48000;

uint32_t le32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
uint16_t le16(const uint8_t* p) { return uint16_t(uint16_t(p[0]) | uint16_t(p[1]) << 8); }

std::shared_ptr<Pcm> builtin(const std::string& clip, std::string* error) {
  auto pcm = std::make_shared<Pcm>();
  pcm->rate = kRate;
  pcm->channels = 1;
  auto& d = pcm->data;
  if (clip.rfind("tone:", 0) == 0) {
    char* end = nullptr;
    const double hz = std::strtod(clip.c_str() + 5, &end);
    if (!(hz >= 20 && hz <= 20000)) {
      if (error) *error = "tone 높이는 20~20000 Hz: " + clip;
      return nullptr;
    }
    // 1초에 정수 번 돌게 맞춰 되풀이 이음매가 없다
    const double f = std::max(1.0, std::round(hz));
    d.resize(kRate);
    for (size_t i = 0; i < d.size(); ++i) d[i] = float(0.5 * std::sin(2.0 * kPi * f * double(i) / kRate));
    return pcm;
  }
  if (clip == "noise") {
    d.resize(size_t(kRate) * 2);
    uint32_t s = 0x2545F491u;
    for (float& x : d) {
      s = s * 1664525u + 1013904223u;
      x = float((double(s >> 8) / double(1u << 24)) * 2.0 - 1.0) * 0.35f;
    }
    return pcm;
  }
  if (clip == "hum") {
    d.resize(kRate);
    for (size_t i = 0; i < d.size(); ++i) {
      const double t = double(i) / kRate;
      d[i] = float(0.3 * std::sin(2 * kPi * 110 * t) + 0.15 * std::sin(2 * kPi * 220 * t) + 0.08 * std::sin(2 * kPi * 330 * t));
    }
    return pcm;
  }
  if (clip == "chime") {
    d.resize(size_t(kRate) * 3 / 2);
    for (size_t i = 0; i < d.size(); ++i) {
      const double t = double(i) / kRate;
      const double env = std::exp(-3.0 * t) * std::min(1.0, t * 200.0);
      d[i] = float(env * (0.35 * std::sin(2 * kPi * 880 * t) + 0.2 * std::sin(2 * kPi * 1320 * t) + 0.1 * std::sin(2 * kPi * 1760 * t)));
    }
    return pcm;
  }
  if (error) *error = "모르는 내장 소리: " + clip + " (tone:440·noise·hum·chime 또는 .wav 경로)";
  return nullptr;
}

}  // namespace

bool decode_wav(const uint8_t* b, size_t n, Pcm* out, std::string* error) {
  auto fail = [&](const char* why) {
    if (error) *error = why;
    return false;
  };
  if (n < 12 || std::memcmp(b, "RIFF", 4) != 0 || std::memcmp(b + 8, "WAVE", 4) != 0) return fail("WAV(RIFF/WAVE) 파일이 아님");
  int fmt_tag = 0, channels = 0, bits = 0;
  uint32_t rate = 0;
  const uint8_t* data = nullptr;
  size_t data_size = 0;
  for (size_t p = 12; p + 8 <= n;) {
    const uint32_t len = le32(b + p + 4);
    const uint8_t* body = b + p + 8;
    const size_t avail = n - (p + 8);
    if (std::memcmp(b + p, "fmt ", 4) == 0) {
      if (len < 16 || avail < 16) return fail("fmt 조각이 짧음");
      fmt_tag = le16(body);
      channels = le16(body + 2);
      rate = le32(body + 4);
      bits = le16(body + 14);
      if (fmt_tag == 0xFFFE && len >= 26 && avail >= 26) fmt_tag = le16(body + 24);  // WAVE_FORMAT_EXTENSIBLE
    } else if (std::memcmp(b + p, "data", 4) == 0) {
      data = body;
      data_size = std::min<size_t>(len, avail);
    }
    p += 8 + size_t(len) + (len & 1u);
  }
  if (!data) return fail("data 조각이 없음");
  if (channels < 1 || channels > 16 || rate < 1000 || rate > 384000) return fail("채널 수나 표본율이 이상함");
  const bool flt = fmt_tag == 3;
  if (!(fmt_tag == 1 || flt)) return fail("PCM이나 32비트 실수 WAV만 읽는다 (압축 WAV는 못 읽음)");
  if (flt ? bits != 32 : (bits != 8 && bits != 16 && bits != 24 && bits != 32)) return fail("표본 비트 수를 읽지 못함");
  const size_t bytes = size_t(bits / 8);
  const size_t count = data_size / bytes;
  out->rate = int(rate);
  out->channels = channels;
  out->data.resize(count - count % size_t(channels));
  for (size_t i = 0; i < out->data.size(); ++i) {
    const uint8_t* s = data + i * bytes;
    float v = 0;
    if (flt) {
      std::memcpy(&v, s, 4);
    } else if (bits == 8) {
      v = float(int(s[0]) - 128) / 128.0f;
    } else if (bits == 16) {
      v = float(int16_t(le16(s))) / 32768.0f;
    } else if (bits == 24) {
      const int32_t x = int32_t(uint32_t(s[0]) << 8 | uint32_t(s[1]) << 16 | uint32_t(s[2]) << 24) >> 8;
      v = float(x) / 8388608.0f;
    } else {
      v = float(double(int32_t(le32(s))) / 2147483648.0);
    }
    out->data[i] = std::isfinite(v) ? std::clamp(v, -1.0f, 1.0f) : 0.0f;
  }
  return true;
}

std::shared_ptr<const Pcm> load_clip(const std::string& clip, std::string* error) {
  if (clip.empty()) {
    if (error) *error = "소리(clip)가 비었음";
    return nullptr;
  }
  std::string low = clip;
  for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
  if (low.size() < 4 || low.compare(low.size() - 4, 4, ".wav") != 0) return builtin(clip, error);
  std::ifstream f(clip, std::ios::binary);
  if (!f) {
    if (error) *error = "소리 파일을 열지 못함: " + clip;
    return nullptr;
  }
  std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  auto pcm = std::make_shared<Pcm>();
  std::string why;
  if (!decode_wav(bytes.data(), bytes.size(), pcm.get(), &why)) {
    if (error) *error = clip + ": " + why;
    return nullptr;
  }
  return pcm;
}

Spec spec_of(const Json& s) {
  Spec r;
  if (!s.is_obj()) return r;
  r.clip = s.str("clip", r.clip);
  r.volume = std::clamp(s.num("volume", r.volume), 0.0, 4.0);
  r.loop = s.flag("loop", r.loop);
  r.min_distance = std::max(0.0, s.num("min_distance", r.min_distance));
  r.max_distance = std::max(r.min_distance + 1e-3, s.num("max_distance", r.max_distance));
  r.autoplay = s.flag("autoplay", r.autoplay);
  r.enabled = s.flag("enabled", r.enabled);
  return r;
}

double attenuation(const Spec& s, double d) {
  if (d <= s.min_distance) return 1.0;
  if (d >= s.max_distance) return 0.0;
  const double u = (d - s.min_distance) / (s.max_distance - s.min_distance);
  return (1.0 - u) * (1.0 - u);
}

bool Mixer::play(NodeId id, const Spec& spec, std::string* error) {
  std::shared_ptr<const Pcm> pcm;
  {
    std::lock_guard lock(m_);
    if (auto it = cache_.find(spec.clip); it != cache_.end()) pcm = it->second;
  }
  if (!pcm) {
    pcm = load_clip(spec.clip, error);
    if (!pcm) return false;
    std::lock_guard lock(m_);
    cache_[spec.clip] = pcm;
  }
  std::lock_guard lock(m_);
  Voice v;
  v.pcm = std::move(pcm);
  v.spec = spec;
  if (auto it = voices_.find(id); it != voices_.end() && it->second.dsp) {
    v.dsp = it->second.dsp;  // 같은 노드를 다시 틀면 상태 칸을 다시 쓴다
    v.pos = it->second.pos;
    v.has_pos = it->second.has_pos;
  } else {
    v.dsp = std::make_shared<VoiceDsp>();
  }
  voices_[id] = std::move(v);
  return true;
}

void Mixer::stop(NodeId id) {
  std::lock_guard lock(m_);
  voices_.erase(id);
}

void Mixer::stop_all() {
  std::lock_guard lock(m_);
  voices_.clear();
  reset_contacts();
}

bool Mixer::playing(NodeId id) const {
  std::lock_guard lock(m_);
  auto it = voices_.find(id);
  return it != voices_.end() && !it->second.done;
}

void Mixer::update(const Scene& sc, const Listener& l, double dt_in) {
  std::vector<std::pair<NodeId, Spec>> reload;
  {
    std::lock_guard lock(m_);
    SpaceState& S = *space_;
    // 지난 update 뒤 시간 (도플러 속도)
    double dt = dt_in;
    const double now = double(std::chrono::duration_cast<std::chrono::microseconds>(
                                  std::chrono::steady_clock::now().time_since_epoch()).count()) * 1e-6;
    if (dt <= 0) dt = S.clock_prev < 0 ? 0 : now - S.clock_prev;
    S.clock_prev = now;
    const bool vel_ok = dt > 1e-4 && dt < 0.5;
    const double c = std::max(1.0, S.settings.speed_of_sound);
    // 소리 빠르기의 절반보다 빠르면 순간 이동(카메라를 옮김)으로 보고 도플러를 넣지 않는다
    auto velocity = [&](const DVec3& from, const DVec3& to) {
      const DVec3 v = (to - from) * (1.0 / dt);
      return xf::length(v) > 0.5 * c ? DVec3{0, 0, 0} : v;
    };
    if (S.listener_has_prev && vel_ok) S.listener_vel = velocity(S.listener_prev, l.pos);
    else S.listener_vel = {0, 0, 0};
    S.listener_prev = l.pos;
    S.listener_has_prev = true;
    listener_ = l;
    for (auto it = voices_.begin(); it != voices_.end();) {
      const Node* n = sc.get(it->first);
      const Json& comp = n ? n->components["sound"] : Json();
      if (!n || !comp.is_obj() || it->second.done) {
        S.occlusion.erase(it->first);
        it = voices_.erase(it);
        continue;
      }
      const Spec s = spec_of(comp);
      if (!s.enabled) {
        it = voices_.erase(it);
        continue;
      }
      if (s.clip != it->second.spec.clip) reload.push_back({it->first, s});
      Voice& v = it->second;
      v.spec = s;
      const DVec3 p = node_world(sc, it->first).t;
      if (v.has_pos && vel_ok) v.vel = velocity(v.pos, p);
      else if (!v.has_pos || dt > 0) v.vel = {0, 0, 0};
      v.pos = p;
      v.has_pos = true;
      const DVec3 to = p - l.pos;
      v.distance = xf::length(to);
      v.gain = s.volume * attenuation(s, v.distance);
      v.pan = v.distance > 1e-6 ? std::clamp(xf::dot(to * (1.0 / v.distance), l.right), -1.0, 1.0) : 0.0;
      // 도플러: f' = f (c − v_l·d) / (c − v_s·d), d = 소리에서 듣는 사람 쪽
      if (S.settings.doppler && v.distance > 1e-3) {
        const DVec3 d = to * (-1.0 / v.distance);
        const double vl = xf::dot(S.listener_vel, d), vs = xf::dot(v.vel, d);
        v.doppler_target = std::clamp((c - vl) / std::max(1.0, c - vs), 0.5, 2.0);
      } else {
        v.doppler_target = 1;
      }
      if (auto o = S.occlusion.find(it->first); o != S.occlusion.end() && S.settings.occlusion) v.occ_target = o->second;
      else v.occ_target = {1, 1, 1};
      ++it;
    }
  }
  for (auto& [id, s] : reload) {
    std::string why;
    if (!play(id, s, &why)) stop(id);
  }
}

void Mixer::mix(float* out, int frames, int rate) {
  std::fill(out, out + size_t(std::max(frames, 0)) * 2, 0.0f);
  if (frames <= 0 || rate <= 0) return;
  std::lock_guard lock(m_);
  // 큰 블록은 잘라서 (잔향 보내기 칸 크기)
  const int chunk = int(space_->send.size());
  for (int at = 0; at < frames; at += chunk) {
    const int n = std::min(chunk, frames - at);
    float* o = out + size_t(at) * 2;
    SpaceState& S = *space_;
    if (S.env_dirty || S.reverb.rate != std::min(rate, dsp::Reverb::kMaxRate)) {
      S.reverb.configure(rate, S.env.rt60, S.env.wet, S.env.room);
      S.env_dirty = false;
    }
    std::fill(S.send.begin(), S.send.begin() + n, 0.0f);
    mix_voices(o, n, rate);
    mix_contacts(o, n, rate, S.send.data());
    if (!S.bed.idle() || S.amb.w.rain > 0 || S.amb.w.wind > 0) {
      Ambience a = S.amb;
      a.gain *= float(master_);
      S.bed.run(a, o, S.send.data(), n, rate);
    }
    mix_nature(o, n, rate, S.send.data());
    if (S.settings.reverb && S.env.wet > 1e-4f) {
      const float g = float(S.settings.reverb_gain * master_);
      for (int i = 0; i < n; ++i) {
        float l = 0, r = 0;
        S.reverb.run(S.send[size_t(i)], l, r);
        o[2 * i] += l * g;
        o[2 * i + 1] += r * g;
      }
    }
  }
  for (int i = 0; i < frames * 2; ++i) out[i] = std::clamp(out[i], -1.0f, 1.0f);
}

void Mixer::mix_voices(float* out, int frames, int rate) {
  SpaceState& S = *space_;
  const SpaceSettings& set = S.settings;
  const double c = std::max(1.0, set.speed_of_sound);
  const float a_low = dsp::one_pole(300, rate), a_high = dsp::one_pole(3000, rate);
  for (auto& [id, v] : voices_) {
    if (v.done || !v.pcm || v.pcm->data.empty()) continue;
    if (!v.dsp) continue;
    VoiceDsp& D = *v.dsp;
    const Pcm& p = *v.pcm;
    const size_t nf = p.data.size() / size_t(p.channels);
    const DVec3 to = v.pos - listener_.pos;
    const bool binaural = set.hrtf;
    if (binaural) D.bin.set(dsp::head_dir(to, listener_), rate, c);
    // 같은 힘 좌우 나누기 (머리 전달 함수를 끄면)
    const double ang = (v.pan + 1.0) * kPi * 0.25;
    const float gain = float(master_ * v.gain);
    const float tl = binaural ? gain : float(gain * std::cos(ang));
    const float tr = binaural ? gain : float(gain * std::sin(ang));
    if (!v.started) {
      v.last_l = tl;
      v.last_r = tr;
      v.started = true;
      v.doppler = v.doppler_target;
      v.occ = v.occ_target;
    }
    const Bands3 occ0 = v.occ, occ1 = v.occ_target;
    const double dop0 = v.doppler, dop1 = v.doppler_target;
    // 잔향 보내기: 거리로 덜 줄인다 (먼 소리도 방은 울린다)
    const float send_g = float(master_ * v.spec.volume * attenuation(v.spec, v.distance * 0.5) * 0.5) * occ1[1];
    // 초기 반사 탭: 벽 점을 거친 길이 (본 스레드가 넣은 반사 점)
    struct Tap {
      float delay, l, r;
    };
    std::array<Tap, 6> taps{};
    int ntap = 0;
    if (set.reflections && S.env.refl_count > 0 && v.distance > 1e-3) {
      for (int k = 0; k < S.env.refl_count; ++k) {
        const auto& rf = S.env.refl[size_t(k)];
        const double L = xf::length(v.pos - rf.point) + xf::length(rf.point - listener_.pos);
        const double extra = (L - v.distance) / c * rate;
        if (extra < 1 || extra >= double(D.hist.size() - 4)) continue;
        const float g = float(master_ * v.spec.volume * attenuation(v.spec, L) * (rf.gain[0] + rf.gain[1] + rf.gain[2]) / 3.0);
        const DVec3 to_p = rf.point - listener_.pos;
        const double dl = xf::length(to_p);
        const double pan = dl > 1e-6 ? std::clamp(xf::dot(to_p * (1.0 / dl), listener_.right), -1.0, 1.0) : 0.0;
        const double a2 = (pan + 1.0) * kPi * 0.25;
        taps[size_t(ntap++)] = {float(extra), float(g * std::cos(a2)), float(g * std::sin(a2))};
      }
    }
    const int hn = int(D.hist.size());
    for (int i = 0; i < frames; ++i) {
      if (v.cursor >= double(nf)) {
        if (v.spec.loop) v.cursor = std::fmod(v.cursor, double(nf));
        else {
          v.done = true;
          break;
        }
      }
      const size_t a = size_t(v.cursor);
      const size_t b = a + 1 < nf ? a + 1 : (v.spec.loop ? 0 : a);
      const float fr = float(v.cursor - double(a));
      float s = 0;
      for (int ch = 0; ch < p.channels; ++ch) {
        const float x0 = p.data[a * size_t(p.channels) + size_t(ch)], x1 = p.data[b * size_t(p.channels) + size_t(ch)];
        s += x0 + (x1 - x0) * fr;
      }
      s /= float(p.channels);
      const float k = float(i + 1) / float(frames);
      D.hist[size_t(D.hist_w)] = s;
      const Bands3 g3{occ0[0] + (occ1[0] - occ0[0]) * k, occ0[1] + (occ1[1] - occ0[1]) * k, occ0[2] + (occ1[2] - occ0[2]) * k};
      const float y = D.tb.run(s, g3, a_low, a_high);
      const float gl = v.last_l + (tl - v.last_l) * k, gr = v.last_r + (tr - v.last_r) * k;
      if (binaural) {
        float l = 0, r = 0;
        D.bin.run(y, k, l, r);
        out[2 * i] += l * gl;
        out[2 * i + 1] += r * gr;
      } else {
        out[2 * i] += y * gl;
        out[2 * i + 1] += y * gr;
      }
      for (int t = 0; t < ntap; ++t) {
        const float pos = float(D.hist_w) - taps[size_t(t)].delay;
        int i0 = int(std::floor(pos));
        const float f = pos - float(i0);
        i0 = (i0 % hn + hn) % hn;
        const float x = D.hist[size_t(i0)] + (D.hist[size_t((i0 + 1) % hn)] - D.hist[size_t(i0)]) * f;
        out[2 * i] += x * taps[size_t(t)].l;
        out[2 * i + 1] += x * taps[size_t(t)].r;
      }
      S.send[size_t(i)] += s * send_g;
      D.hist_w = (D.hist_w + 1) % hn;
      v.cursor += double(p.rate) / double(rate) * (dop0 + (dop1 - dop0) * double(k));
    }
    D.bin.end_block();
    v.last_l = tl;
    v.last_r = tr;
    v.doppler = dop1;
    v.occ = occ1;
  }
}

std::vector<VoiceInfo> Mixer::voices() const {
  std::lock_guard lock(m_);
  std::vector<VoiceInfo> r;
  for (auto& [id, v] : voices_) {
    VoiceInfo vi;
    vi.id = id;
    vi.clip = v.spec.clip;
    vi.playing = !v.done;
    vi.gain = v.gain;
    vi.doppler = v.doppler_target;
    vi.occlusion = v.occ_target;
    vi.pan = v.pan;
    vi.distance = v.distance;
    if (v.pcm && v.pcm->rate > 0) {
      vi.time = v.cursor / double(v.pcm->rate);
      vi.length = v.pcm->seconds();
    }
    r.push_back(vi);
  }
  return r;
}

Bands3 bands3(const acoustics::Bands& o) {
  return {(o[0] + o[1]) * 0.5f, (o[2] + o[3] + o[4]) / 3.0f, (o[5] + o[6]) * 0.5f};
}

void Mixer::set_space_settings(const SpaceSettings& s) {
  std::lock_guard lock(m_);
  space_->settings = s;
}
SpaceSettings Mixer::space_settings() const {
  std::lock_guard lock(m_);
  return space_->settings;
}
void Mixer::set_environment(const Environment& e) {
  std::lock_guard lock(m_);
  space_->env = e;
  space_->env_dirty = true;
}
Environment Mixer::environment() const {
  std::lock_guard lock(m_);
  return space_->env;
}
void Mixer::set_occlusion(NodeId id, const Bands3& g) {
  std::lock_guard lock(m_);
  space_->occlusion[id] = g;
  if (auto it = voices_.find(id); it != voices_.end() && space_->settings.occlusion) it->second.occ_target = g;
}

void Mixer::set_ambience(const Ambience& a) {
  std::lock_guard lock(m_);
  space_->amb = a;
}
Ambience Mixer::ambience() const {
  std::lock_guard lock(m_);
  return space_->amb;
}

void Mixer::set_listener(const Listener& l) {
  std::lock_guard lock(m_);
  listener_ = l;
}
Listener Mixer::listener() const {
  std::lock_guard lock(m_);
  return listener_;
}
void Mixer::set_device(bool open, int rate) {
  std::lock_guard lock(m_);
  device_ = open;
  rate_ = rate;
}
bool Mixer::device_open() const {
  std::lock_guard lock(m_);
  return device_;
}
int Mixer::device_rate() const {
  std::lock_guard lock(m_);
  return rate_;
}
void Mixer::set_master(double g) {
  std::lock_guard lock(m_);
  master_ = std::clamp(g, 0.0, 4.0);
}
double Mixer::master() const {
  std::lock_guard lock(m_);
  return master_;
}

}  // namespace prism::editor::audio
