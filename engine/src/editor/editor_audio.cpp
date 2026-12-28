// 소리 명령 (C5-1 343·344, 플러그인 prism.audio).
//  - 소리 놓기는 scene.create {shape:"sound"} (sound 컴포넌트가 붙은 빈 노드), 값은 scene.set sound.
//  - audio.play·audio.stop: 에디터 안에서 듣기 (기록에 남지 않는다). 플레이를 시작하면 autoplay 소리가 저절로 돈다.
//  - audio.info: 소리 노드마다 재생 중인지, 지금 듣는 자리에서 크기·좌우·거리. audio.clip.check: 파일을 읽어 본다.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "editor_impl.hpp"
#include "prism/editor/acoustics.hpp"
#include "prism/editor/audio.hpp"
#include "prism/editor/fx.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/material.hpp"
#include "prism/editor/physics.hpp"
#include "prism/editor/play.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

constexpr const char* kPlugin = "prism.audio";

std::string schema(const char* title, const char* props, const char* extra = "") {
  return std::string(R"J({"type":"object","title":")J") + title + R"J(","x-group":"audio","additionalProperties":false,)J" + extra +
         R"J("properties":{)J" + props + "}}";
}

double r3(double v) { return std::round(v * 1000.0) / 1000.0; }

}  // namespace

static audio::ContactSettings contact_settings_of(const Json& audio_json);

static audio::SpaceSettings space_settings_of(const Json& audio_json) {
  audio::SpaceSettings s;
  const Json& j = audio_json["space"];
  if (!j.is_obj()) return s;
  s.reverb = j.flag("reverb", s.reverb);
  s.reflections = j.flag("reflections", s.reflections);
  s.occlusion = j.flag("occlusion", s.occlusion);
  s.doppler = j.flag("doppler", s.doppler);
  s.hrtf = j.flag("hrtf", s.hrtf);
  s.reverb_gain = std::clamp(j.num("reverb_gain", s.reverb_gain), 0.0, 4.0);
  s.speed_of_sound = std::clamp(j.num("speed_of_sound", s.speed_of_sound), 50.0, 2000.0);
  return s;
}

struct AmbienceSettings {
  bool follow_weather = true;
  audio::WeatherSound manual;
  float gain = 1;
  float water = 1, fire = 1, explosion = 1;
};
static AmbienceSettings ambience_settings_of(const Json& audio_json) {
  AmbienceSettings s;
  const Json& j = audio_json["ambience"];
  if (!j.is_obj()) return s;
  s.follow_weather = j.flag("follow_weather", s.follow_weather);
  s.manual.rain = float(std::clamp(j.num("rain", 0), 0.0, 1.0));
  s.manual.snow = float(std::clamp(j.num("snow", 0), 0.0, 1.0));
  s.manual.wind = float(std::clamp(j.num("wind", 0), 0.0, 60.0));
  s.manual.gust = float(std::clamp(j.num("gust", 0.3), 0.0, 1.0));
  s.manual.thunder = float(std::clamp(j.num("thunder", 0), 0.0, 60.0));
  s.manual.wet = float(std::clamp(j.num("wet", 0), 0.0, 1.0));
  s.gain = float(std::clamp(j.num("gain", 1), 0.0, 4.0));
  s.water = float(std::clamp(j.num("water_gain", 1), 0.0, 4.0));
  s.fire = float(std::clamp(j.num("fire_gain", 1), 0.0, 4.0));
  s.explosion = float(std::clamp(j.num("explosion_gain", 1), 0.0, 4.0));
  return s;
}

static double seconds_now() {
  return double(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()) * 1e-6;
}

void Editor::audio_tick() {
  // 씬 소리 설정은 씬이 바뀌었을 때만 다시 읽는다 (매 프레임 JSON·문자열 조회 없음)
  if (audio_cfg_scene_ != active_scene() || audio_cfg_rev_ != scene().revision()) {
    const Json& au = scene().audio();
    audio_cfg_scene_ = active_scene();
    audio_cfg_rev_ = scene().revision();
    audio_->set_contact_settings(contact_settings_of(au));
    audio_->set_space_settings(space_settings_of(au));
    const AmbienceSettings as = ambience_settings_of(au);
    amb_manual_ = as.manual;
    amb_follow_ = as.follow_weather;
    amb_gain_ = as.gain;
    amb_water_gain_ = as.water;
    amb_fire_gain_ = as.fire;
    amb_explosion_gain_ = as.explosion;
    const std::string ground = contact_settings_of(au).ground;
    amb_hardness_ = float(acoustics::preset_values(ground).hardness);
    amb_water_ = ground == "water";
  }
  audio::Listener l;
  l.pos = view_eye;
  l.right = xf::length(view_right) > 1e-9 ? view_right * (1.0 / xf::length(view_right)) : DVec3{1, 0, 0};
  l.forward = xf::length(view_forward) > 1e-9 ? view_forward * (1.0 / xf::length(view_forward)) : DVec3{0, 0, -1};
  audio_->update(scene(), l);
  audio_space_tick(false);
  // 비·바람 바탕 소리: 날씨(있으면)나 손으로 준 값, 하늘이 열린 몫·지붕은 공간 살피기에서
  const audio::Environment env = audio_->environment();
  audio::Ambience a;
  const bool by_weather = amb_follow_ && weather_sound_set_;
  a.w = by_weather ? weather_sound_ : amb_manual_;
  // 날씨 번개를 따를 때는 environment_tick이 화면 번개마다 천둥을 넣는다
  a.random_thunder = !(by_weather && env_synced_.weather);
  a.gain = amb_gain_;
  a.sky = env.sky;
  a.roof = env.roof;
  a.hardness = amb_hardness_;
  a.water = amb_water_;
  audio_->set_ambience(a);
}

void Editor::audio_space_tick(bool force) {
  const double now = seconds_now();
  const std::string ground = contact_settings_of(scene().audio()).ground;
  const city::CityModel& cm = city_model(active_scene());
  const bool changed = !space_built_ || space_scene_ != active_scene() || space_scene_rev_ != scene().revision() ||
                       space_mat_rev_ != material_store().revision() || space_city_rev_ != cm.revision() || space_ground_ != ground;
  bool rebuilt = false;
  // 온 씬의 상자를 다시 모으는 일이라 큰 씬에서는 수십 ms다. 편집 중에는 끄는 동안 미루고 손을 멈추면 한 번 한다
  // (끝없이 고치고 있으면 5초마다)
  if (space_scene_seen_ != scene().revision()) {
    space_scene_seen_ = scene().revision();
    space_changed_at_ = now;
  }
  const double since = now - space_built_at_;
  const bool due = playing() ? since > 0.5 : (since > 0.5 && now - space_changed_at_ > 0.3) || since > 5;
  if (changed && (force || !space_built_ || due)) {
    std::function<double(double, double)> g;
    if (ground_height) g = [this](double x, double z) { return ground_height ? ground_height(x, z, 1e9) : std::nan(""); };
    space_->rebuild(scene(), cm.ok() ? cm.building_boxes() : std::vector<city::BuildingBox>{}, std::move(g), ground);
    space_built_ = true;
    space_built_at_ = now;
    space_scene_ = active_scene();
    space_scene_rev_ = scene().revision();
    space_mat_rev_ = material_store().revision();
    space_city_rev_ = cm.revision();
    space_ground_ = ground;
    rebuilt = true;
  }
  if (!(force || rebuilt || now - space_probed_at_ >= 0.1 || xf::length(view_eye - space_probed_eye_) > 1.0)) return;
  space_probed_at_ = now;
  space_probed_eye_ = view_eye;
  const audio::SpaceSettings ss = audio_->space_settings();
  audio_->set_environment(space_->probe(view_eye));
  nature_tick();
  if (!ss.occlusion) return;
  for (const audio::VoiceInfo& v : audio_->voices())
    if (scene().get(v.id)) audio_->set_occlusion(v.id, space_->occlusion(node_world(scene(), v.id).t, view_eye));
}

namespace {

struct Nearest {
  DVec3 p{0, 0, 0};
  double size = 1;   // 넓이의 제곱근 (m)
  double width = 1;  // 흐름에 가로인 폭 (m)
};

// 물 판·띠에서 eye에 가장 가까운 자리. 폭포는 떨어지는 발치만 본다
Nearest nearest_water(const WaterBody& w, const DVec3& eye) {
  Nearest n;
  const bool fall = w.params.kind == gfx::WaterKind::Waterfall;
  if (w.strip) {
    const std::vector<gfx::WaterStripRow>& rows = w.strip->rows;
    n.width = w.strip->width;
    n.size = std::sqrt(std::max(1e-6, w.strip->width * w.strip->length));
    double best = 1e300;
    for (size_t i = fall ? rows.size() - 1 : 0; i < rows.size(); ++i) {
      const gfx::WaterStripRow& r = rows[i];
      const double side = std::clamp((eye.x - r.p[0]) * r.right[0] + (eye.z - r.p[2]) * r.right[1], -n.width / 2, n.width / 2);
      const DVec3 p{r.p[0] + r.right[0] * side, r.p[1], r.p[2] + r.right[1] * side};
      if (const double d = xf::length(p - eye); d < best) best = d, n.p = p;
    }
    return n;
  }
  const double sx = xf::length(w.world.vector({1, 0, 0})), sz = xf::length(w.world.vector({0, 0, 1}));
  n.width = sx;
  n.size = std::sqrt(std::max(1e-6, sx * sz));
  if (sx < 1e-6 || sz < 1e-6) {
    n.p = w.world.t;
    return n;
  }
  // 판의 두 축은 서로 수직이다 (늘린 크기만 다르다)
  const DVec3 d = eye - w.world.t, ax = w.world.vector({1, 0, 0}), az = w.world.vector({0, 0, 1});
  const double u = std::clamp(xf::dot(d, ax) / (sx * sx), -0.5, 0.5);
  double v = std::clamp(xf::dot(d, az) / (sz * sz), -0.5, 0.5);
  if (fall) v = az.y > 0 ? -0.5 : 0.5;  // 낮은 쪽 끝
  n.p = w.world.t + ax * u + az * v;
  return n;
}

}  // namespace

void Editor::splash_sound(const DVec3& at, double radius, double speed) {
  const float gain = amb_gain_ * amb_water_gain_;
  if (gain <= 0) return;
  audio::Blast b;
  b.kind = audio::BlastKind::Splash;
  b.pos = at + DVec3{0, 0.2, 0};
  b.size = float(radius);
  b.speed = float(speed);
  b.gain = gain;
  if (audio_->space_settings().occlusion) b.occlusion = space_->occlusion(b.pos, view_eye);
  audio_->blast(b);
}

// 듣는 자리에서 들리는 물·불을 골라 섞기 엔진에 넣는다 (공간 살피기와 같은 때, 초당 10번쯤)
void Editor::nature_tick() {
  if (nature_scene_ != active_scene() || nature_rev_ != scene().revision()) {
    nature_scene_ = active_scene();
    nature_rev_ = scene().revision();
    nature_water_ = water_bodies(scene());
    nature_flames_ = particle_emitters(scene());
    std::erase_if(nature_flames_, [](const ParticleEmitter& e) {
      const gfx::ParticleParams& p = e.params;
      return !e.emitting || p.rate < 1 || p.emissive <= 0 || p.gravity >= 0 || p.size_start < 0.1 || p.blend != gfx::ParticleBlend::Add;
    });
  }
  std::array<audio::NatureSource, audio::kMaxNature> best;
  int count = 0;
  const DVec3 eye = view_eye;
  auto offer = [&](const audio::NatureSource& s) {
    const double g = s.gain(xf::length(s.pos - eye));
    if (g < 0.002) return;
    if (count < audio::kMaxNature) {
      best[size_t(count++)] = s;
      return;
    }
    size_t low = 0;
    for (size_t i = 1; i < best.size(); ++i)
      if (best[i].gain(xf::length(best[i].pos - eye)) < best[low].gain(xf::length(best[low].pos - eye))) low = i;
    if (best[low].gain(xf::length(best[low].pos - eye)) < g) best[low] = s;
  };
  if (const float gain = amb_gain_ * amb_water_gain_; gain > 0 && !nature_water_.empty()) {
    const gfx::WeatherState wx = env_synced_.weather ? weather_at(eye) : gfx::WeatherState{};
    for (const WaterBody& w : nature_water_) {
      audio::NatureSource s;
      s.id = w.id;
      const double flow = std::max(0.0, w.params.flow_speed);
      if (w.params.kind == gfx::WaterKind::Ocean || w.params.kind == gfx::WaterKind::Lake) {
        const bool sea = w.params.kind == gfx::WaterKind::Ocean;
        const double hs = gfx::water_waves(w.params, wx.wind_speed, wx.wind_direction, env_synced_.seed).significant_height;
        s.kind = sea ? audio::NatureKind::Waves : audio::NatureKind::Lake;
        s.speed = float(hs);
        s.level = float(sea ? std::min(0.8, 0.05 + 0.22 * hs) : std::min(0.15, 0.02 + 0.25 * hs));
        s.ref = sea ? 14.0f : 3.0f;
        if (sea) {
          // 파도는 물가에서 부서진다: 듣는 자리 둘레에서 땅이 수면 아래로 내려가는 가장 가까운 곳.
          // 물 위에 있거나 땅 높이를 모르면 바로 아래 수면
          const double level = w.world.t.y;
          s.pos = {eye.x, level, eye.z};
          auto land = [&](double x, double z) {
            const double h = ground_height ? ground_height(x, z, 1e9) : std::nan("");
            return std::isfinite(h) && h > level;
          };
          if (land(eye.x, eye.z)) {
            constexpr std::array<double, 7> kRing{5, 12, 25, 50, 100, 200, 400};
            bool found = false;
            for (size_t r = 0; r < kRing.size() && !found; ++r)
              for (int k = 0; k < 16 && !found; ++k) {
                const double a = k * 3.14159265358979 / 8;
                const double x = eye.x + std::sin(a) * kRing[r], z = eye.z + std::cos(a) * kRing[r];
                if (!land(x, z)) s.pos = {x, level, z}, found = true;
              }
            if (!found) continue;  // 물가가 멀다
          }
        } else {
          s.pos = nearest_water(w, eye).p;
        }
      } else {
        if (flow <= 0.01) continue;  // 고인 물은 소리가 없다
        const Nearest n = nearest_water(w, eye);
        const bool fall = w.params.kind == gfx::WaterKind::Waterfall;
        s.kind = fall ? audio::NatureKind::Waterfall : audio::NatureKind::River;
        s.pos = n.p;
        s.speed = float(flow);
        s.size = float(fall ? n.size : n.width);
        s.level = float(fall ? std::min(0.9, (0.2 + 0.04 * n.size) * std::min(1.5, 0.5 + flow / 6))
                             : std::min(0.6, 0.18 * std::pow(flow, 0.9) * std::pow(n.width / 8, 0.25)));
        s.ref = float(fall ? 5 + 0.3 * n.size : 2.5 + 0.3 * n.width);
      }
      s.pos.y += 0.2;  // 수면 바로 위 (물가 땅에 묻히지 않게)
      s.level *= gain;
      offer(s);
    }
  }
  if (const float gain = amb_gain_ * amb_fire_gain_; gain > 0 && !(fx.fires.empty() && fx.surfaces.empty())) {
    auto surface = [&](uint64_t key, const FxRuntime::Surface& f) {
      DVec3 sum{0, 0, 0};
      double weight = 0;
      int n = 0;
      for (size_t i = 0; i < f.fire.size(); ++i) {
        if (f.fire.state(i) != gfx::FireGrid::kBurning) continue;
        const DVec3 p = fire_point_now(f, i), d = p - eye;
        const double w = 1 / (1 + xf::dot(d, d));
        sum = sum + p * w;
        weight += w;
        ++n;
      }
      if (n == 0) return;
      audio::NatureSource s;
      s.kind = audio::NatureKind::Fire;
      s.id = key;
      s.pos = sum * (1 / weight);
      s.size = float(n * f.fire.spacing() * f.fire.spacing());
      s.level = float(std::min(0.8, 0.12 * std::pow(double(s.size), 0.35))) * gain;
      s.ref = float(2.5 + 0.35 * std::sqrt(double(s.size)));
      offer(s);
    };
    for (const auto& [key, f] : fx.surfaces) surface(key, f);
    for (const FireArea& a : fire_areas(scene())) {
      const auto it = fx.fires.find(a.id);
      if (it == fx.fires.end()) continue;
      const gfx::FireGrid& g = it->second.grid;
      const auto [nx, nz] = fire_grid_size(a);
      if (g.nx() != nx || g.nz() != nz || g.count(gfx::FireGrid::kBurning) == 0) continue;
      // 가까운 칸일수록 무겁게 본 가운데
      const DVec3 o = fire_cell_center(a, 0, 0), dx = a.world.vector({1.0 / nx, 0, 0}), dz = a.world.vector({0, 0, 1.0 / nz});
      DVec3 sum{0, 0, 0};
      double weight = 0;
      int cells = 0;
      for (int z = 0; z < nz; ++z)
        for (int x = 0; x < nx; ++x) {
          if (g.state(x, z) != gfx::FireGrid::kBurning) continue;
          const DVec3 p = o + dx * double(x) + dz * double(z), d = p - eye;
          const double w = 1 / (1 + xf::dot(d, d));
          sum = sum + p * w;
          weight += w;
          ++cells;
        }
      audio::NatureSource s;
      s.kind = audio::NatureKind::Fire;
      s.id = a.id;
      s.pos = sum * (1 / weight) + DVec3{0, 0.5, 0};
      s.size = float(cells * a.cell_size * a.cell_size);
      s.level = float(std::min(0.8, 0.12 * std::pow(double(s.size), 0.35))) * gain;
      s.ref = float(2.5 + 0.35 * std::sqrt(double(s.size)));
      offer(s);
    }
  }
  // 불꽃 입자만 놓은 모닥불·횃불: 스스로 빛나며 떠오르는 굵은 입자를 불로 본다 (불티·연기·폭죽은 아니다)
  if (const float gain = amb_gain_ * amb_fire_gain_; gain > 0) {
    for (const ParticleEmitter& e : nature_flames_) {
      const gfx::ParticleParams& p = e.params;
      const double x = p.shape == gfx::EmitShape::Point ? 0 : p.shape_size[0] * xf::length(e.world.vector({1, 0, 0}));
      const double z = p.shape == gfx::EmitShape::Point ? 0 : p.shape_size[2] * xf::length(e.world.vector({0, 0, 1}));
      audio::NatureSource s;
      s.kind = audio::NatureKind::Fire;
      s.id = e.id;
      s.pos = e.world.t + DVec3{0, 0.2, 0};
      s.size = float((x + p.size_start) * (z + p.size_start));
      s.level = float(std::min(0.8, 0.12 * std::pow(double(s.size), 0.35))) * gain;
      s.ref = float(2.5 + 0.35 * std::sqrt(double(s.size)));
      offer(s);
    }
  }
  if (audio_->space_settings().occlusion)
    for (int i = 0; i < count; ++i) best[size_t(i)].occlusion = space_->occlusion(best[size_t(i)].pos, eye);
  audio_->set_nature(best.data(), count);
}

void Editor::sound_explosion(DVec3 at, double size) {
  audio_tick();  // 설정과 듣는 자리를 맞춘다
  audio::Blast b;
  b.kind = audio::BlastKind::Explosion;
  b.pos = at;
  b.size = float(size);
  b.gain = amb_gain_ * amb_explosion_gain_;
  if (audio_->space_settings().occlusion) b.occlusion = space_->occlusion(at + DVec3{0, 0.5, 0}, view_eye);
  audio_->blast(b);
}

namespace {

// 몸체 크기 (가장 긴 변, m)
double body_size(const phys::Body& b) {
  switch (b.col.shape) {
    case phys::Shape::Sphere: return 2 * b.col.radius;
    case phys::Shape::Box: return 2 * std::max({b.col.half.x, b.col.half.y, b.col.half.z});
    default: {
      const xf::Box w = phys::world_bounds(b);
      if (w.empty()) return 1;
      const DVec3 d = w.hi - w.lo;
      return std::max({d.x, d.y, d.z});
    }
  }
}

}  // namespace

static audio::ContactSettings contact_settings_of(const Json& audio_json) {
  audio::ContactSettings s;
  const Json& c = audio_json["contact"];
  if (!c.is_obj()) return s;
  s.enabled = c.flag("enabled", s.enabled);
  s.gain = std::clamp(c.num("gain", s.gain), 0.0, 4.0);
  s.min_impulse = std::clamp(c.num("min_impulse", s.min_impulse), 0.0, 100.0);
  s.max_distance = std::clamp(c.num("max_distance", s.max_distance), 1.0, 10000.0);
  const std::string g = c.str("ground", s.ground);
  if (acoustics::find_preset(g)) s.ground = g;
  return s;
}

void Editor::play_contact_sounds() {
  PlayData& pd = *play_data_;
  Scene* sc = scene(play_info_.scene);
  if (!sc) return;
  // 설정은 플레이 씬이 바뀌었을 때만 다시 읽는다 (물리 걸음마다 JSON을 읽지 않는다)
  if (pd.contact_cfg_rev != sc->revision()) {
    pd.contact_cfg = contact_settings_of(sc->audio());
    pd.contact_cfg_rev = sc->revision();
    audio_->set_contact_settings(pd.contact_cfg);
  }
  const audio::ContactSettings& cs = pd.contact_cfg;
  if (!cs.enabled) return;
  phys::World& w = pd.world;
  // 몸체마다 소리 재질 (월드를 다시 만들었거나 재질이 바뀌었을 때만)
  if (pd.sounds_rev != material_store().revision() || pd.world_sounds.size() != w.bodies.size() || pd.ground_preset != cs.ground) {
    pd.world_sounds.assign(w.bodies.size(), {});
    for (size_t i = 0; i < w.bodies.size(); ++i) {
      PlayData::BodySound& bs = pd.world_sounds[i];
      const NodeId id = i < pd.world_nodes.size() ? pd.world_nodes[i].id : 0;
      bs.values = id ? acoustics::of_node(*sc, id).values : acoustics::preset_values("concrete");
      bs.modes = audio::make_modes(bs.values, body_size(w.bodies[i]), uint32_t(id ? id : 100000 + i));
      for (const std::string& c : bs.values.impact_clips)
        if (auto p = audio_->clip(c)) bs.impact_clips.push_back(std::move(p));
      bs.scrape_clip = audio_->clip(bs.values.scrape_clip);
      bs.roll_clip = audio_->clip(bs.values.roll_clip);
    }
    pd.ground_sound = {};
    pd.ground_sound.values = acoustics::preset_values(cs.ground);
    pd.ground_sound.modes = audio::make_modes(pd.ground_sound.values, 8.0, 7);
    pd.ground_preset = cs.ground;
    pd.sounds_rev = material_store().revision();
  }
  // 두 몸체 쌍마다 모은다 (자리는 남겨 두고 다시 쓴다)
  size_t used = 0;
  for (const phys::Contact& c : w.contacts) {
    const uint64_t key = (uint64_t(uint32_t(c.a + 1)) << 32) | uint64_t(uint32_t(c.b + 1));
    PlayData::PairAgg* g = nullptr;
    for (size_t k = 0; k < used; ++k)
      if (pd.pair_agg[k].key == key) {
        g = &pd.pair_agg[k];
        break;
      }
    if (!g) {
      if (used == pd.pair_agg.size()) pd.pair_agg.emplace_back();
      g = &pd.pair_agg[used++];
      *g = {};
      g->key = key;
      g->a = c.a;
      g->b = c.b;
    }
    g->point = g->point + c.point;
    g->impulse += c.impulse;
    g->approach = std::max(g->approach, c.approach);
    g->slip = std::max(g->slip, c.slip);
    g->roll = std::max(g->roll, c.roll);
    ++g->n;
  }
  const double now = play_info_.time;
  const DVec3 ear = view_eye;
  if (!space_built_) audio_space_tick(true);
  const bool occl = audio_->space_settings().occlusion;
  auto fill_surface = [](audio::Surface& s, const PlayData::BodySound& bs, audio::ContactKind kind) {
    s.modes = bs.modes;
    s.hardness = bs.values.hardness;
    s.roughness = bs.values.roughness;
    s.preset = {};
    std::strncpy(s.preset.data(), bs.values.preset.c_str(), s.preset.size() - 1);
    s.clip = nullptr;
    if (kind == audio::ContactKind::Slide) s.clip = bs.scrape_clip;
    else if (kind == audio::ContactKind::Roll) s.clip = bs.roll_clip;
  };
  for (size_t k = 0; k < used; ++k) {
    const PlayData::PairAgg& g = pd.pair_agg[k];
    const DVec3 p = g.point * (1.0 / std::max(1, g.n));
    const auto touched = pd.pair_touch.find(g.key);
    const bool was_touching = touched != pd.pair_touch.end() && now - touched->second < kPlayStep * 2.5;
    pd.pair_touch[g.key] = now;
    if (xf::length(p - ear) > cs.max_distance) continue;
    PlayData::BodySound& A = g.a >= 0 && size_t(g.a) < pd.world_sounds.size() ? pd.world_sounds[size_t(g.a)] : pd.ground_sound;
    PlayData::BodySound& B = g.b >= 0 && size_t(g.b) < pd.world_sounds.size() ? pd.world_sounds[size_t(g.b)] : pd.ground_sound;
    audio::ContactEvent e;
    e.key = g.key;
    e.pos = p;
    if (occl) {
      const audio::Bands3 o = space_->occlusion(p, ear);
      e.occlusion = {o[0], o[1], o[2]};
    }
    // 부딪힘: 새로 닿았거나 세게 다가왔을 때. 같은 쌍은 50 ms에 한 번
    const bool hit = g.approach > 0.3 && g.impulse >= cs.min_impulse && (!was_touching || g.approach > 1.0);
    if (hit) {
      double& last = pd.pair_impact[g.key];
      if (now - last > 0.05 || last == 0) {
        last = now;
        e.kind = audio::ContactKind::Impact;
        e.strength = g.impulse;
        e.speed = g.approach;
        fill_surface(e.s[0], A, e.kind);
        fill_surface(e.s[1], B, e.kind);
        auto pick = [](PlayData::BodySound& bs) -> std::shared_ptr<const audio::Pcm> {
          if (bs.impact_clips.empty()) return nullptr;
          return bs.impact_clips[size_t(bs.next_clip++ % bs.impact_clips.size())];
        };
        e.s[0].clip = pick(A);
        e.s[1].clip = pick(B);
        audio_->contact(e);
      }
    }
    // 긁힘·굴림: 닿은 채 움직일 때 단계마다 값을 알린다 (끊기면 소리가 스스로 줄어든다)
    const double force = g.impulse / kPlayStep;
    if (was_touching && force > 1e-3) {
      if (g.roll > 0.1 && g.slip < 0.5 * g.roll + 0.05) {
        e.kind = audio::ContactKind::Roll;
        e.speed = g.roll;
      } else if (g.slip > 0.05) {
        e.kind = audio::ContactKind::Slide;
        e.speed = g.slip;
      } else {
        continue;
      }
      e.strength = force;
      fill_surface(e.s[0], A, e.kind);
      fill_surface(e.s[1], B, e.kind);
      audio_->contact(e);
    }
  }
  // 오래 안 닿은 쌍은 지운다
  for (auto it = pd.pair_touch.begin(); it != pd.pair_touch.end();)
    if (now - it->second > 1.0) {
      pd.pair_impact.erase(it->first);
      it = pd.pair_touch.erase(it);
    } else {
      ++it;
    }
}

// 바탕 소리 상태 (audio.ambience.set·info가 돌려준다)
static Json ambience_json(Editor& E) {
  const audio::Ambience a = E.audio().ambience();
  const AmbienceSettings s = ambience_settings_of(E.scene().audio());
  Json r = Json::object();
  r.set("source", s.follow_weather && E.weather_sound_active() ? "weather" : "manual");
  r.set("rain", r3(a.w.rain));
  r.set("snow", r3(a.w.snow));
  r.set("wind", r3(a.w.wind));
  r.set("gust", r3(a.w.gust));
  r.set("thunder", r3(a.w.thunder));
  r.set("wet", r3(a.w.wet));
  r.set("sky", r3(a.sky));
  Json roof = Json::array();
  for (float x : a.roof) roof.push(r3(double(x)));
  r.set("roof", std::move(roof));
  r.set("hardness", r3(a.hardness));
  r.set("thunder_coming", double(E.audio().pending_blasts(audio::BlastKind::Thunder)));
  Json sources = Json::array();
  for (const audio::NatureSource& n : E.audio().nature()) {
    const double d = xf::length(n.pos - E.audio().listener().pos);
    Json j = Json::object();
    j.set("id", double(n.id));
    const Node* node = E.scene().get(n.id);
    j.set("name", node ? node->name : std::string());
    j.set("kind", audio::nature_kind_name(n.kind));
    Json p = Json::array();
    for (double x : {n.pos.x, n.pos.y, n.pos.z}) p.push(r3(x));
    j.set("position", std::move(p));
    j.set("distance", r3(d));
    j.set("gain", r3(n.gain(d)));
    Json o = Json::array();
    for (float x : n.occlusion) o.push(r3(double(x)));
    j.set("occlusion", std::move(o));
    sources.push(std::move(j));
  }
  r.set("sources", std::move(sources));
  Json st = Json::object();
  st.set("follow_weather", s.follow_weather);
  st.set("rain", r3(s.manual.rain));
  st.set("snow", r3(s.manual.snow));
  st.set("wind", r3(s.manual.wind));
  st.set("gust", r3(s.manual.gust));
  st.set("thunder", r3(s.manual.thunder));
  st.set("wet", r3(s.manual.wet));
  st.set("gain", r3(s.gain));
  st.set("water_gain", r3(s.water));
  st.set("fire_gain", r3(s.fire));
  st.set("explosion_gain", r3(s.explosion));
  r.set("settings", std::move(st));
  return r;
}

void Editor::Impl::register_audio_commands() {
  Editor& E = ed;

  // ids (없으면 고른 것) 가운데 sound가 붙은 노드. all이면 씬의 모든 소리
  auto sources = [this, &E](const Json& a, bool all) {
    std::vector<NodeId> out;
    const Scene& sc = E.scene();
    if (all) {
      for (const NodeId id : sc.with("sound"))
        if (sc.get(id)->components["sound"].is_obj()) out.push_back(id);
      return out;
    }
    for (NodeId id : ids_or_selection(a, "ids"))
      for (NodeId x : sc.subtree(id))
        if (const Node* n = sc.get(x); n && n->components["sound"].is_obj() &&
                                        std::find(out.begin(), out.end(), x) == out.end())
          out.push_back(x);
    return out;
  };

  def("audio.play", "소리 노드를 처음부터 재생한다 (344). ids가 없으면 고른 노드(아래 포함)의 소리, all이면 씬의 켜진 소리 모두. "
      "듣는 자리는 3D 뷰 카메라. 기록에 남지 않는다",
      schema("소리 재생",
             R"J("ids":{"type":"array","items":{"type":"integer","minimum":1},"title":"소리 노드"},
                "all":{"type":"boolean","default":false,"title":"모두"})J", R"J("x-history":false,)J")
          .c_str(),
      [&E, sources](const Json& a) -> Out {
        const std::vector<NodeId> ids = sources(a, a.flag("all", false));
        if (ids.empty()) return err("재생할 소리가 없음 (scene.create {\"shape\":\"sound\"}로 놓거나 소리 노드를 고른다)");
        Json started = Json::array(), failed = Json::array();
        for (NodeId id : ids) {
          const audio::Spec sp = audio::spec_of(E.scene().get(id)->components["sound"]);
          if (!sp.enabled) continue;
          std::string why;
          if (E.audio().play(id, sp, &why)) started.push(double(id));
          else {
            Json f = Json::object();
            f.set("id", double(id));
            f.set("error", why);
            failed.push(std::move(f));
            E.notify("warn", why, "audio", id);
          }
        }
        E.audio_tick();
        if (started.size() == 0 && failed.size() > 0) return err(failed[0].str("error"));
        Json r = Json::object();
        r.set("playing", std::move(started));
        r.set("failed", std::move(failed));
        r.set("device", E.audio().device_open());
        return ok(std::move(r));
      },
      kPlugin);

  def("audio.stop", "소리를 멈춘다 (344). ids가 없고 고른 노드에도 소리가 없으면 모두",
      schema("소리 멈춤",
             R"J("ids":{"type":"array","items":{"type":"integer","minimum":1},"title":"소리 노드"},
                "all":{"type":"boolean","default":false,"title":"모두"})J", R"J("x-history":false,)J")
          .c_str(),
      [&E, sources](const Json& a) -> Out {
        std::vector<NodeId> ids = a.flag("all", false) ? std::vector<NodeId>{} : sources(a, false);
        size_t n = 0;
        if (ids.empty()) {
          n = E.audio().voices().size();
          E.audio().stop_all();
        } else {
          for (NodeId id : ids)
            if (E.audio().playing(id)) {
              E.audio().stop(id);
              ++n;
            }
        }
        Json r = Json::object();
        r.set("stopped", double(n));
        return ok(std::move(r));
      },
      kPlugin);

  def("audio.set", "소리 전체 크기 (모든 소리에 곱한다). 기록에 남지 않는다",
      schema("소리 전체 크기", R"J("master":{"type":"number","minimum":0,"maximum":4,"title":"전체 크기"})J",
             R"J("x-history":false,"required":["master"],)J")
          .c_str(),
      [&E](const Json& a) -> Out {
        E.audio().set_master(a.num("master", 1));
        Json r = Json::object();
        r.set("master", E.audio().master());
        return ok(std::move(r));
      },
      kPlugin);

  def("audio.info", "소리 상태: 장치가 열렸는지, 전체 크기, 듣는 자리, 소리 노드마다 값과 재생 중인지·지금 들리는 크기·좌우(-1 왼쪽, 1 오른쪽)·거리",
      schema("소리 상태", "", R"J("x-readonly":true,)J").c_str(),
      [&E](const Json&) -> Out {
        E.audio_tick();
        const Scene& sc = E.scene();
        const audio::Listener l = E.audio().listener();
        std::map<NodeId, audio::VoiceInfo> playing;
        for (const audio::VoiceInfo& v : E.audio().voices()) playing[v.id] = v;
        Json r = Json::object();
        r.set("device", E.audio().device_open());
        r.set("rate", double(E.audio().device_rate()));
        r.set("master", E.audio().master());
        Json lj = Json::array();
        for (double x : {l.pos.x, l.pos.y, l.pos.z}) lj.push(r3(x));
        r.set("listener", std::move(lj));
        Json list = Json::array();
        size_t count = 0;
        for (const auto& [id, n] : sc.nodes()) {
          if (!n.components["sound"].is_obj()) continue;
          if (++count > 1000) break;
          const audio::Spec sp = audio::spec_of(n.components["sound"]);
          Json s = Json::object();
          s.set("id", double(id));
          s.set("name", n.name);
          s.set("clip", sp.clip);
          s.set("volume", sp.volume);
          s.set("loop", sp.loop);
          s.set("min_distance", sp.min_distance);
          s.set("max_distance", sp.max_distance);
          s.set("enabled", sp.enabled);
          s.set("autoplay", sp.autoplay);
          const DVec3 p = node_world(sc, id).t;
          const double d = xf::length(p - l.pos);
          s.set("distance", r3(d));
          auto it = playing.find(id);
          s.set("playing", it != playing.end() && it->second.playing);
          s.set("gain", r3(it != playing.end() ? it->second.gain : sp.volume * audio::attenuation(sp, d)));
          if (it != playing.end()) {
            s.set("pan", r3(it->second.pan));
            s.set("time", r3(it->second.time));
            s.set("length", r3(it->second.length));
          }
          list.push(std::move(s));
        }
        r.set("sources", std::move(list));
        return ok(std::move(r));
      },
      kPlugin);

  def("audio.clip.check", "소리 파일(.wav)이나 내장 소리(tone:440·noise·hum·chime)를 읽어 본다: 길이·표본율·채널",
      schema("소리 파일 확인", R"J("clip":{"type":"string","minLength":1,"maxLength":1024,"title":"소리"})J",
             R"J("x-readonly":true,"required":["clip"],)J")
          .c_str(),
      [](const Json& a) -> Out {
        std::string why;
        const auto pcm = audio::load_clip(a.str("clip"), &why);
        if (!pcm) return err(why);
        Json r = Json::object();
        r.set("seconds", r3(pcm->seconds()));
        r.set("rate", double(pcm->rate));
        r.set("channels", double(pcm->channels));
        return ok(std::move(r));
      },
      kPlugin);

  def("audio.material.presets", "소리 재질 프리셋 목록: 이름, 한국어 이름, 값(흡음·산란·투과 손실 옥타브 7칸 125 Hz~8 kHz, 밀도·영률·감쇠·단단함·거칠기)과 값의 출처",
      schema("소리 재질 프리셋", "", R"J("x-readonly":true,"x-result":{"type":"object","properties":{"bands_hz":{"type":"array","items":{"type":"number"}},"presets":{"type":"array","items":{"type":"object","properties":{"name":{"type":"string"},"title":{"type":"string"},"source":{"type":"string"},"values":{"type":"object"}}}}}},)J").c_str(),
      [](const Json&) -> Out {
        Json r = Json::object();
        Json hz = Json::array();
        for (double f : acoustics::kBandHz) hz.push(f);
        r.set("bands_hz", std::move(hz));
        Json list = Json::array();
        for (const acoustics::Preset& p : acoustics::presets()) {
          Json j = Json::object();
          j.set("name", std::string(p.name));
          j.set("title", std::string(p.title));
          j.set("source", std::string(p.source));
          j.set("values", acoustics::to_json(p.values));
          list.push(std::move(j));
        }
        r.set("presets", std::move(list));
        return ok(std::move(r));
      },
      kPlugin);

  def("audio.material.of", "노드가 실제로 쓰는 소리 재질과 어디서 왔는지 (from: body = 몸체의 sound_material, material = 재질의 소리 값, "
      "guess = 재질 이름·PBR로 짐작, default = 재질 없음). id가 없으면 고른 노드",
      schema("노드의 소리 재질", R"J("id":{"type":"integer","minimum":1,"title":"노드 (없으면 고른 것)"})J",
             R"J("x-readonly":true,"x-result":{"type":"object","properties":{"id":{"type":"integer"},"from":{"type":"string","enum":["body","material","guess","default"]},"material":{"type":"string"},"values":{"type":"object"}}},)J")
          .c_str(),
      [this, &E](const Json& a) -> Out {
        NodeId id = a["id"].is_num() ? NodeId(a["id"].as_num()) : 0;
        if (!id) {
          const std::vector<NodeId> sel = ids_or_selection(Json::object(), "ids");
          if (!sel.empty()) id = sel.front();
        }
        if (!id || !E.scene().get(id)) return err("노드를 주거나 고른다");
        const acoustics::NodeAcoustic na = acoustics::of_node(E.scene(), id);
        Json r = Json::object();
        r.set("id", double(id));
        r.set("from", na.from);
        r.set("material", na.material_id);
        r.set("values", acoustics::to_json(na.values));
        return ok(std::move(r));
      },
      kPlugin);

  def("audio.material.set",
      "재질의 소리 값을 바꾼다 (준 칸만, reset이면 먼저 프리셋으로). material.set {acoustic}과 같은 일을 칸 하나씩 고르기 쉽게 한 것. "
      "그 재질을 쓰는 모든 물체의 부딪힘·반사·투과가 바로 바뀐다. 되돌릴 수 있다",
      (std::string(R"J({"type":"object","title":"재질 소리 값 바꾸기","x-group":"audio","x-panel":"재질 소리 값","x-undo":{"read":"material.state","write":"material.restore"},
          "additionalProperties":false,"required":["material"],"properties":{
          "material":{"type":"string","minLength":1,"maxLength":64,"title":"재질","x-asset":"material"},)J") +
       acoustics::overrides_properties() + "}}")
          .c_str(),
      [this, &E](const Json& a) -> Out {
        const Material* cur = material_store().resolve(a.str("material"));
        if (!cur) return err("없는 재질: " + a.str("material"));
        Json patch = Json::object();
        for (const auto& [k, v] : a.obj())
          if (k != "material") patch.set(k, v);
        Material m = *cur;
        m.acoustic = acoustics::merge_overrides(m.acoustic, patch);
        const Material* put = material_store().put(std::move(m));
        if (const std::string dir = library_dir(); !dir.empty()) {
          std::string error;
          if (!material_store().save(*put, dir, &error)) E.notify("warn", "재질을 저장하지 못함: " + error, "material");
        }
        E.set_label("재질 소리 값: " + put->name);
        Json r = Json::object();
        r.set("material", put->id);
        r.set("acoustic", acoustics::sanitize_overrides(put->acoustic));
        r.set("values", acoustics::to_json(acoustics::resolve(put->acoustic)));
        return ok(std::move(r));
      },
      kPlugin);

  // ---------------- 소리 설정 원본 (되돌리기용) ----------------
  def("audio.get", "지금 씬의 소리 설정 원본 (되돌리기용 날것). 없으면 audio는 null",
      R"J({"type":"object","title":"소리 설정 원본 읽기","x-readonly":true,"x-group":"audio","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) -> Out {
        Json r = Json::object();
        r.set("scene", E.active_scene());
        r.set("audio", E.scene().audio());
        return ok(std::move(r));
      },
      kPlugin);
  def("audio.put", "씬의 소리 설정 원본을 통째로 쓴다 (되돌리기용 날것, 기록 안 함). audio가 null이면 기본값으로",
      R"J({"type":"object","title":"소리 설정 원본 쓰기","x-ui":"none","x-ui-why":"되돌리기 기록이 쓰는 날것 명령","x-history":false,"x-group":"audio","additionalProperties":false,
          "required":["scene","audio"],"properties":{"scene":{"type":"string"},"audio":{}}})J",
      [&E](const Json& a) -> Out {
        Scene* sc = E.scene(a.str("scene"));
        if (!sc) return err("없는 씬: " + a.str("scene"));
        sc->raw_set_audio(a["audio"].is_obj() ? a["audio"] : Json());
        E.audio_tick();
        return ok();
      },
      kPlugin);

  // ---------------- 부딪힘·긁힘·굴림 (2단계) ----------------
  static const std::string presets_enum = [] {
    std::string e = "[";
    for (const acoustics::Preset& p : acoustics::presets()) e += (e.size() > 1 ? ",\"" : "\"") + std::string(p.name) + "\"";
    return e + "]";
  }();
  // 고르기 칸의 한국어 이름: 제목 괄호 안에 고를 값과 같은 순서로
  static const std::string presets_titles = [] {
    std::string t;
    for (const acoustics::Preset& p : acoustics::presets()) t += (t.empty() ? "" : ", ") + std::string(p.title);
    return t;
  }();
  def("audio.contact.set",
      "플레이 중 물리 접촉에서 나는 부딪힘·긁힘·굴림 소리 설정 (준 칸만): 켜기, 크기, 가장 약한 부딪힘(N·s), 소리를 만드는 거리(m), "
      "땅의 소리 재질. 씬에 남고 되돌릴 수 있다",
      (std::string(R"J({"type":"object","title":"접촉 소리 설정","x-group":"audio","x-merge":true,"x-undo":{"read":"audio.get","write":"audio.put"},"additionalProperties":false,"properties":{
          "enabled":{"type":"boolean","default":true,"title":"접촉 소리 켜기"},
          "gain":{"type":"number","minimum":0,"maximum":4,"default":1,"title":"크기"},
          "min_impulse":{"type":"number","minimum":0,"maximum":100,"default":0.02,"title":"가장 약한 부딪힘 (N·s)"},
          "max_distance":{"type":"number","minimum":1,"maximum":10000,"default":60,"title":"소리를 만드는 거리 (m)"},
          "ground":{"type":"string","enum":)J") + presets_enum + R"J(,"default":"concrete","title":"땅 소리 재질 ()J" + presets_titles + R"J()"}}})J")
          .c_str(),
      [&E](const Json& a) -> Out {
        Json au = E.scene().audio().is_obj() ? E.scene().audio() : Json::object();
        Json c = au["contact"].is_obj() ? au["contact"] : Json::object();
        for (const auto& [k, v] : a.obj()) c.set(k, v);
        au.set("contact", std::move(c));
        E.scene().raw_set_audio(std::move(au));
        E.set_label("접촉 소리 설정");
        E.audio_tick();
        const audio::ContactSettings s = E.audio().contact_settings();
        Json r = Json::object();
        r.set("enabled", s.enabled);
        r.set("gain", s.gain);
        r.set("min_impulse", s.min_impulse);
        r.set("max_distance", s.max_distance);
        r.set("ground", s.ground);
        return ok(std::move(r));
      },
      kPlugin);

  def("audio.contact.test",
      "두 재질이 부딪히거나(impact) 긁히거나(slide) 구르는(roll) 소리를 바로 들어 본다 (플레이 없이). a·b는 프리셋 이름이나 재질 id. "
      "speed는 m/s, strength는 부딪힘 충격량(N·s) 또는 누르는 힘(N), size는 물체 크기(m, 높이를 정한다), seconds는 긁힘·굴림 길이. 기록에 남지 않는다",
      R"J({"type":"object","title":"접촉 소리 들어 보기","x-group":"audio","x-history":false,"additionalProperties":false,"required":["a","b"],"properties":{
          "a":{"type":"string","minLength":1,"maxLength":64,"title":"재질 A (프리셋이나 재질 id)"},
          "b":{"type":"string","minLength":1,"maxLength":64,"title":"재질 B (프리셋이나 재질 id)"},
          "kind":{"type":"string","enum":["impact","slide","roll"],"default":"impact","title":"종류 (부딪힘·긁힘·굴림)"},
          "speed":{"type":"number","minimum":0,"maximum":50,"default":2,"title":"속도 (m/s)"},
          "strength":{"type":"number","minimum":0,"maximum":10000,"default":1,"title":"세기 (N·s 또는 N)"},
          "size_a":{"type":"number","minimum":0.01,"maximum":100,"default":0.3,"title":"A 크기 (m)"},
          "size_b":{"type":"number","minimum":0.01,"maximum":100,"default":2,"title":"B 크기 (m)"},
          "seconds":{"type":"number","minimum":0.1,"maximum":10,"default":1.5,"title":"긁힘·굴림 길이 (초)"}}})J",
      [&E](const Json& a) -> Out {
        audio::ContactEvent e;
        const std::string kind = a.str("kind", "impact");
        e.kind = kind == "slide" ? audio::ContactKind::Slide : kind == "roll" ? audio::ContactKind::Roll : audio::ContactKind::Impact;
        e.key = 0xFFFF0000u + uint64_t(e.kind);
        e.pos = E.audio().listener().pos;
        e.speed = a.num("speed", 2);
        e.strength = a.num("strength", 1);
        e.hold = a.num("seconds", 1.5);
        for (int i = 0; i < 2; ++i) {
          const std::string name = a.str(i ? "b" : "a");
          acoustics::Acoustic v;
          if (acoustics::find_preset(name)) {
            v = acoustics::preset_values(name);
          } else if (const Material* m = material_store().resolve(name)) {
            v = m->acoustic.is_obj() && m->acoustic.size() ? acoustics::resolve(m->acoustic) : acoustics::preset_values(acoustics::guess_preset(*m));
          } else {
            return err("모르는 재질: " + name + " (프리셋 이름이나 재질 id)");
          }
          audio::Surface& s = e.s[size_t(i)];
          s.modes = audio::make_modes(v, a.num(i ? "size_b" : "size_a", i ? 2.0 : 0.3), uint32_t(1 + i));
          s.hardness = v.hardness;
          s.roughness = v.roughness;
          std::strncpy(s.preset.data(), v.preset.c_str(), s.preset.size() - 1);
          if (e.kind == audio::ContactKind::Impact && !v.impact_clips.empty()) s.clip = E.audio().clip(v.impact_clips.front());
          if (e.kind == audio::ContactKind::Slide) s.clip = E.audio().clip(v.scrape_clip);
          if (e.kind == audio::ContactKind::Roll) s.clip = E.audio().clip(v.roll_clip);
        }
        E.audio_tick();
        if (!E.audio().contact_settings().enabled) return err("접촉 소리가 꺼져 있음 (audio.contact.set {\"enabled\":true})");
        E.audio().contact(e);
        Json r = Json::object();
        r.set("kind", audio::contact_kind_name(e.kind));
        r.set("a", std::string(e.s[0].preset.data()));
        r.set("b", std::string(e.s[1].preset.data()));
        Json f = Json::array();
        for (int i = 0; i < 3; ++i) f.push(std::round(double(e.s[0].modes.freq[size_t(i)])));
        r.set("a_modes_hz", std::move(f));
        r.set("device", E.audio().device_open());
        return ok(std::move(r));
      },
      kPlugin);

  def("audio.contact.info", "접촉 소리 상태: 설정, 지금 우는 부딪힘·긁힘·굴림 소리 수, 받은·버린 사건 수, 마지막 사건들(종류, 두 재질, 세기, 속도)",
      schema("접촉 소리 상태", "", R"J("x-readonly":true,)J").c_str(),
      [&E](const Json&) -> Out {
        E.audio_tick();
        const audio::ContactSettings s = E.audio().contact_settings();
        const audio::ContactStats st = E.audio().contact_stats();
        Json r = Json::object();
        r.set("enabled", s.enabled);
        r.set("gain", s.gain);
        r.set("ground", s.ground);
        r.set("impacts", double(st.impacts));
        r.set("continuous", double(st.continuous));
        r.set("events", double(st.events));
        r.set("dropped", double(st.dropped));
        Json rec = Json::array();
        for (const auto& x : st.recent) {
          Json j = Json::object();
          j.set("kind", audio::contact_kind_name(x.kind));
          j.set("a", std::string(x.a.data()));
          j.set("b", std::string(x.b.data()));
          j.set("strength", r3(x.strength));
          j.set("speed", r3(x.speed));
          rec.push(std::move(j));
        }
        r.set("recent", std::move(rec));
        return ok(std::move(r));
      },
      kPlugin);

  // ---------------- 비·바람 바탕 소리 (4단계) ----------------
  def("audio.ambience.set",
      "비·바람·천둥 바탕 소리 설정 (준 칸만). follow_weather가 켜져 있으면(기본) 날씨(자연현상)를 따르고, 날씨가 없거나 끄면 "
      "손으로 준 rain(0..1)·snow(0..1)·wind(m/s)·gust(0..1)·thunder(1분 번개 수)·wet(땅 젖음 0..1)를 쓴다. gain은 바탕 소리 크기, "
      "water_gain·fire_gain·explosion_gain은 물 판·불 영역·폭발 자리에서 나는 소리 크기(0이면 끔, gain도 곱한다). 날씨를 따르면 천둥은 화면 번개마다 "
      "그쪽에서 거리만큼 늦게 난다. "
      "지붕 밑이면 비가 둔해지고, 빗방울 소리는 땅 소리 재질(audio.contact.set ground)을 따른다. 씬에 남고 되돌릴 수 있다",
      R"J({"type":"object","title":"비·바람 소리 설정","x-group":"audio","x-merge":true,"x-undo":{"read":"audio.get","write":"audio.put"},"additionalProperties":false,"properties":{
          "follow_weather":{"type":"boolean","default":true,"title":"날씨 따르기"},
          "rain":{"type":"number","minimum":0,"maximum":1,"default":0,"title":"비 (0..1)"},
          "snow":{"type":"number","minimum":0,"maximum":1,"default":0,"title":"눈 (0..1)"},
          "wind":{"type":"number","minimum":0,"maximum":60,"default":0,"title":"바람 (m/s)"},
          "gust":{"type":"number","minimum":0,"maximum":1,"default":0.3,"title":"돌풍 (0..1)"},
          "thunder":{"type":"number","minimum":0,"maximum":60,"default":0,"title":"천둥 (1분 번개 수)"},
          "wet":{"type":"number","minimum":0,"maximum":1,"default":0,"title":"땅 젖음 (0..1)"},
          "gain":{"type":"number","minimum":0,"maximum":4,"default":1,"title":"바탕 소리 크기"},
          "water_gain":{"type":"number","minimum":0,"maximum":4,"default":1,"title":"물 소리 크기"},
          "fire_gain":{"type":"number","minimum":0,"maximum":4,"default":1,"title":"불 소리 크기"},
          "explosion_gain":{"type":"number","minimum":0,"maximum":4,"default":1,"title":"폭발 소리 크기"}}})J",
      [&E](const Json& a) -> Out {
        Json au = E.scene().audio().is_obj() ? E.scene().audio() : Json::object();
        Json c = au["ambience"].is_obj() ? au["ambience"] : Json::object();
        for (const auto& [k, v] : a.obj()) c.set(k, v);
        au.set("ambience", std::move(c));
        E.scene().raw_set_audio(std::move(au));
        E.set_label("비·바람 소리 설정");
        E.audio_tick();
        return ok(ambience_json(E));
      },
      kPlugin);
  def("audio.ambience.info",
      "지금 바탕 소리: 쓰는 값(비·눈·바람·돌풍·천둥·젖음)과 어디서 왔는지(weather = 날씨, manual = 손으로 준 값), 하늘이 열린 몫(0 지붕 밑 .. 1 열린 하늘), "
      "지붕 너머 남는 몫(세 대역), 땅 단단함, 아직 들리지 않은 천둥 수, 들리는 물·불(종류·자리·거리·크기·벽 너머 남는 몫), 설정",
      R"J({"type":"object","title":"지금 바탕 소리","x-readonly":true,"x-group":"audio","additionalProperties":false,"properties":{},
          "x-result":{"type":"object","properties":{"source":{"type":"string","enum":["weather","manual"]},"rain":{"type":"number"},"snow":{"type":"number"},
            "wind":{"type":"number"},"gust":{"type":"number"},"thunder":{"type":"number"},"wet":{"type":"number"},"sky":{"type":"number"},
            "roof":{"type":"array","items":{"type":"number"}},"hardness":{"type":"number"},"thunder_coming":{"type":"integer","title":"오는 천둥"},
            "sources":{"type":"array","title":"물·불 소리","items":{"type":"object","properties":{"id":{"type":"integer","title":"노드"},"name":{"type":"string"},
              "kind":{"type":"string","enum":["waves","lake","river","waterfall","fire"]},"position":{"type":"array","items":{"type":"number"}},
              "distance":{"type":"number"},"gain":{"type":"number"},"occlusion":{"type":"array","title":"벽 너머 남는 몫","items":{"type":"number"}}}}},
            "settings":{"type":"object"}}}})J",
      [&E](const Json&) -> Out {
        E.audio_tick();
        E.nature_tick();
        return ok(ambience_json(E));
      },
      kPlugin);

  // ---------------- 공간 음향 (3단계) ----------------
  def("audio.env.set",
      "공간 음향 설정 (준 칸만): 잔향, 초기 반사, 벽 너머 막힘(투과 손실), 도플러, 머리 전달(HRTF, 끄면 좌우 크기만), 잔향 크기, 소리 빠르기(m/s). "
      "씬에 남고 되돌릴 수 있다",
      R"J({"type":"object","title":"공간 음향 설정","x-group":"audio","x-merge":true,"x-undo":{"read":"audio.get","write":"audio.put"},"additionalProperties":false,"properties":{
          "reverb":{"type":"boolean","default":true,"title":"잔향"},
          "reflections":{"type":"boolean","default":true,"title":"초기 반사"},
          "occlusion":{"type":"boolean","default":true,"title":"벽 너머 막힘"},
          "doppler":{"type":"boolean","default":true,"title":"도플러"},
          "hrtf":{"type":"boolean","default":true,"title":"머리 전달 (HRTF)"},
          "reverb_gain":{"type":"number","minimum":0,"maximum":4,"default":1,"title":"잔향 크기"},
          "speed_of_sound":{"type":"number","minimum":50,"maximum":2000,"default":343,"title":"소리 빠르기 (m/s)"}}})J",
      [&E](const Json& a) -> Out {
        Json au = E.scene().audio().is_obj() ? E.scene().audio() : Json::object();
        Json c = au["space"].is_obj() ? au["space"] : Json::object();
        for (const auto& [k, v] : a.obj()) c.set(k, v);
        au.set("space", std::move(c));
        E.scene().raw_set_audio(std::move(au));
        E.set_label("공간 음향 설정");
        E.audio_tick();
        const audio::SpaceSettings s = E.audio().space_settings();
        Json r = Json::object();
        r.set("reverb", s.reverb);
        r.set("reflections", s.reflections);
        r.set("occlusion", s.occlusion);
        r.set("doppler", s.doppler);
        r.set("hrtf", s.hrtf);
        r.set("reverb_gain", s.reverb_gain);
        r.set("speed_of_sound", s.speed_of_sound);
        return ok(std::move(r));
      },
      kPlugin);

  def("audio.env.info",
      "듣는 자리의 공간: 방 크기(m), 막힌 정도(0 열린 들판 .. 1 닫힌 방), 잔향 시간 RT60(초, 낮음 <300 Hz·가운데·높음 >3 kHz), 잔향 크기, "
      "초기 반사(반사점과 세 대역 크기), 모은 벽 상자 수, 소리마다 벽 너머 남는 몫(세 대역)·도플러 배율, 설정",
      R"J({"type":"object","title":"지금 공간","x-readonly":true,"x-group":"audio","additionalProperties":false,"properties":{},
          "x-result":{"type":"object","properties":{"room":{"type":"number"},"enclosure":{"type":"number"},
            "rt60":{"type":"array","items":{"type":"number"}},"wet":{"type":"number"},"boxes":{"type":"number"},
            "reflections":{"type":"array"},"voices":{"type":"array"},"settings":{"type":"object"}}}})J",
      [&E](const Json&) -> Out {
        E.audio_tick();
        E.audio_space_tick(true);
        const audio::Environment env = E.audio().environment();
        auto bands = [](const audio::Bands3& b) {
          Json j = Json::array();
          for (float x : b) j.push(r3(double(x)));
          return j;
        };
        Json r = Json::object();
        r.set("room", r3(env.room));
        r.set("enclosure", r3(env.enclosure));
        r.set("rt60", bands(env.rt60));
        r.set("wet", r3(env.wet));
        r.set("boxes", double(E.audio_space().boxes()));
        Json refl = Json::array();
        for (int i = 0; i < env.refl_count; ++i) {
          Json j = Json::object();
          Json p = Json::array();
          p.push(r3(env.refl[size_t(i)].point.x)), p.push(r3(env.refl[size_t(i)].point.y)), p.push(r3(env.refl[size_t(i)].point.z));
          j.set("point", std::move(p));
          j.set("gain", bands(env.refl[size_t(i)].gain));
          refl.push(std::move(j));
        }
        r.set("reflections", std::move(refl));
        Json vs = Json::array();
        for (const audio::VoiceInfo& v : E.audio().voices()) {
          Json j = Json::object();
          j.set("id", double(v.id));
          j.set("occlusion", bands(v.occlusion));
          j.set("doppler", r3(v.doppler));
          vs.push(std::move(j));
        }
        r.set("voices", std::move(vs));
        const audio::SpaceSettings s = E.audio().space_settings();
        Json st = Json::object();
        st.set("reverb", s.reverb);
        st.set("reflections", s.reflections);
        st.set("occlusion", s.occlusion);
        st.set("doppler", s.doppler);
        st.set("hrtf", s.hrtf);
        st.set("reverb_gain", s.reverb_gain);
        st.set("speed_of_sound", s.speed_of_sound);
        r.set("settings", std::move(st));
        return ok(std::move(r));
      },
      kPlugin);
}

}  // namespace prism::editor
