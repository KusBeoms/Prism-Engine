// 환경 명령 (자연현상 1단계): 시간대·날씨·바람. 사람(에디터 환경 창)과 AI(MCP)가 같은 명령을 부른다.
//   environment.get/put  씬의 환경 설정 원본 (되돌리기용 날것)
//   time.get/set         날짜·시각·위치·시간 흐름 → 해와 달의 자리, 달 위상
//   weather.get/set      날씨 값 한 벌 (구름 덮임·비·눈·젖음·기온·안개·번개·먼지)
//   weather.preset       미리 설정으로 바꾸기 (정한 시간에 걸쳐)
//   weather.presets      미리 설정 목록과 값
//   wind.get/set/sample  바람 방향·세기·돌풍, 한 점의 바람 속도
// 설정은 씬 JSON의 environment에 저장한다 (형식 버전 3). 흐르는 시각과 바뀌는 날씨는 Editor::environment()가 들고 있고
// 앱이 매 프레임 environment_tick으로 진행한다. 그리기는 look_settings()로 설정에 덮어 쓴다.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>

#include "prism/gfx/stars.hpp"
#include "editor_impl.hpp"
#include "prism/editor/weather_zones.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

double r3(double v) { return std::round(v * 1000.0) / 1000.0; }

template <size_t N>
int name_index(const std::array<std::string_view, N>& names, const std::string& s, int d) {
  for (size_t i = 0; i < N; ++i)
    if (names[i] == s) return int(i);
  return d;
}

std::string date_text(const gfx::TimeOfDay& t) {
  char buf[32];
  std::snprintf(buf, sizeof buf, "%04d-%02d-%02d", t.year, t.month, t.day);
  return buf;
}

// "YYYY-MM-DD" → 날짜 (틀리면 false)
bool parse_date(const std::string& s, gfx::TimeOfDay& t) {
  int y = 0, m = 0, d = 0;
  if (std::sscanf(s.c_str(), "%d-%d-%d", &y, &m, &d) != 3) return false;
  if (y < -4000 || y > 9999 || m < 1 || m > 12 || d < 1 || d > 31) return false;
  static constexpr int kDays[12] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (d > kDays[m - 1]) return false;
  const bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
  if (m == 2 && d == 29 && !leap) return false;
  t.year = y;
  t.month = m;
  t.day = d;
  return true;
}

Json state_json(const gfx::WeatherState& w) {
  Json j = Json::object();
  j.set("cloud_cover", r3(w.cloud_cover));
  j.set("cloud_type", std::string(gfx::kCloudTypeNames[size_t(w.cloud_type)]));
  j.set("precipitation", r3(w.precipitation));
  j.set("precip_kind", std::string(gfx::kPrecipKindNames[size_t(w.precip_kind)]));
  j.set("wetness", r3(w.wetness));
  j.set("puddles", r3(w.puddles));
  j.set("snow_cover", r3(w.snow_cover));
  j.set("temperature", r3(w.temperature));
  j.set("humidity", r3(w.humidity));
  j.set("fog", r3(w.fog));
  j.set("wind_direction", r3(w.wind_direction));
  j.set("wind_speed", r3(w.wind_speed));
  j.set("gust", r3(w.gust));
  j.set("lightning_rate", r3(w.lightning_rate));
  j.set("dust", r3(w.dust));
  return j;
}

void apply_state(gfx::WeatherState& w, const Json& j) {
  if (!j.is_obj()) return;
  w.cloud_cover = std::clamp(j.num("cloud_cover", w.cloud_cover), 0.0, 1.0);
  if (j["cloud_type"].is_str())
    w.cloud_type = gfx::CloudType(name_index(gfx::kCloudTypeNames, j.str("cloud_type"), int(w.cloud_type)));
  w.precipitation = std::clamp(j.num("precipitation", w.precipitation), 0.0, 1.0);
  if (j["precip_kind"].is_str())
    w.precip_kind = gfx::PrecipKind(name_index(gfx::kPrecipKindNames, j.str("precip_kind"), int(w.precip_kind)));
  w.wetness = std::clamp(j.num("wetness", w.wetness), 0.0, 1.0);
  w.puddles = std::clamp(j.num("puddles", w.puddles), 0.0, 1.0);
  w.snow_cover = std::clamp(j.num("snow_cover", w.snow_cover), 0.0, 1.0);
  w.temperature = std::clamp(j.num("temperature", w.temperature), -60.0, 60.0);
  w.humidity = std::clamp(j.num("humidity", w.humidity), 0.0, 1.0);
  w.fog = std::clamp(j.num("fog", w.fog), 0.0, 1.0);
  if (j["wind_direction"].is_num()) w.wind_direction = std::fmod(std::fmod(j.num("wind_direction", 0), 360.0) + 360.0, 360.0);
  w.wind_speed = std::clamp(j.num("wind_speed", w.wind_speed), 0.0, 100.0);
  w.gust = std::clamp(j.num("gust", w.gust), 0.0, 1.0);
  w.lightning_rate = std::clamp(j.num("lightning_rate", w.lightning_rate), 0.0, 120.0);
  w.dust = std::clamp(j.num("dust", w.dust), 0.0, 1.0);
}

Json accumulation_json(const gfx::Accumulation& a) {
  Json j = Json::object();
  j.set("wet_per_hour", a.wet_per_hour);
  j.set("dry_per_hour", a.dry_per_hour);
  j.set("puddle_per_hour", a.puddle_per_hour);
  j.set("puddle_dry_per_hour", a.puddle_dry_per_hour);
  j.set("snow_per_hour", a.snow_per_hour);
  j.set("melt_per_hour", a.melt_per_hour);
  return j;
}

void apply_accumulation(gfx::Accumulation& a, const Json& j) {
  if (!j.is_obj()) return;
  a.wet_per_hour = std::clamp(j.num("wet_per_hour", a.wet_per_hour), 0.0, 1000.0);
  a.dry_per_hour = std::clamp(j.num("dry_per_hour", a.dry_per_hour), 0.0, 1000.0);
  a.puddle_per_hour = std::clamp(j.num("puddle_per_hour", a.puddle_per_hour), 0.0, 1000.0);
  a.puddle_dry_per_hour = std::clamp(j.num("puddle_dry_per_hour", a.puddle_dry_per_hour), 0.0, 1000.0);
  a.snow_per_hour = std::clamp(j.num("snow_per_hour", a.snow_per_hour), 0.0, 1000.0);
  a.melt_per_hour = std::clamp(j.num("melt_per_hour", a.melt_per_hour), 0.0, 1000.0);
}

// 설정 ↔ 씬 JSON
Json settings_json(const gfx::EnvironmentSettings& s) {
  Json j = Json::object();
  j.set("clock", s.clock);
  Json t = Json::object();
  t.set("date", date_text(s.time));
  t.set("hour", s.time.hour);
  t.set("latitude", s.time.latitude);
  t.set("longitude", s.time.longitude);
  t.set("utc_offset", s.time.utc_offset);
  t.set("north_azimuth", s.time.north_azimuth);
  j.set("time", std::move(t));
  j.set("time_scale", s.time_scale);
  j.set("running", s.running);
  j.set("auto_street_lights", s.auto_street_lights);
  j.set("weather", s.weather);
  j.set("preset", s.preset);
  j.set("state", state_json(s.state));
  j.set("accumulation", accumulation_json(s.accumulation));
  j.set("seed", double(s.seed));
  return j;
}

void apply_settings(gfx::EnvironmentSettings& s, const Json& j) {
  if (!j.is_obj()) return;
  s.clock = j.flag("clock", s.clock);
  if (const Json& t = j["time"]; t.is_obj()) {
    if (t["date"].is_str()) parse_date(t.str("date"), s.time);
    s.time.hour = std::clamp(t.num("hour", s.time.hour), 0.0, 23.9999);
    s.time.latitude = std::clamp(t.num("latitude", s.time.latitude), -90.0, 90.0);
    s.time.longitude = std::clamp(t.num("longitude", s.time.longitude), -180.0, 180.0);
    s.time.utc_offset = std::clamp(t.num("utc_offset", s.time.utc_offset), -14.0, 14.0);
    s.time.north_azimuth = t.num("north_azimuth", s.time.north_azimuth);
  }
  s.time_scale = std::clamp(j.num("time_scale", s.time_scale), 0.0, 86400.0);
  s.running = j.flag("running", s.running);
  s.auto_street_lights = j.flag("auto_street_lights", s.auto_street_lights);
  s.weather = j.flag("weather", s.weather);
  if (j["preset"].is_str()) s.preset = j.str("preset");
  apply_state(s.state, j["state"]);
  apply_accumulation(s.accumulation, j["accumulation"]);
  s.seed = uint32_t(std::clamp(j.num("seed", double(s.seed)), 0.0, 4294967295.0));
}

void save(Editor& E, const gfx::EnvironmentSettings& s, const char* label) {
  const gfx::EnvironmentSettings defaults = [] {
    gfx::EnvironmentSettings d;
    gfx::weather_preset(d.preset, d.state);
    return d;
  }();
  if (s == E.environment_settings()) return;
  E.scene().raw_set_environment(s == defaults ? Json() : settings_json(s));
  E.set_label(label);
}

Json bodies_json(const gfx::TimeOfDay& t) {
  const gfx::SkyBodies b = gfx::sky_bodies(t);
  Json sun = Json::object();
  sun.set("elevation", r3(b.sun_elevation));
  sun.set("azimuth", r3(b.sun_azimuth));
  Json moon = Json::object();
  moon.set("elevation", r3(b.moon_elevation));
  moon.set("azimuth", r3(b.moon_azimuth));
  moon.set("phase", r3(b.moon_phase));
  moon.set("illumination", r3(b.moon_illumination));
  Json r = Json::object();
  r.set("sun", std::move(sun));
  r.set("moon", std::move(moon));
  r.set("night", b.sun_elevation < -6);  // 시민 박명이 끝나면 밤
  return r;
}

Json time_result(Editor& E) {
  const gfx::EnvironmentSettings s = E.environment_settings();
  const Editor::EnvironmentRuntime& rt = E.environment();
  Json r = Json::object();
  r.set("clock", s.clock);
  r.set("running", s.running);
  r.set("time_scale", s.time_scale);
  r.set("auto_street_lights", s.auto_street_lights);
  r.set("date", date_text(s.time));
  r.set("hour", r3(s.time.hour));
  r.set("latitude", s.time.latitude);
  r.set("longitude", s.time.longitude);
  r.set("utc_offset", s.time.utc_offset);
  r.set("north_azimuth", s.time.north_azimuth);
  Json now = Json::object();
  now.set("date", date_text(rt.now));
  now.set("hour", r3(rt.now.hour));
  r.set("now", std::move(now));
  Json b = bodies_json(rt.now);
  r.set("sun", b["sun"]);
  r.set("moon", b["moon"]);
  r.set("night", b["night"]);
  Json planets = Json::array();
  const gfx::TimeOfDay& t = rt.now;
  for (const gfx::Planet& p : gfx::planets(gfx::julian_day(t.year, t.month, t.day, t.hour - t.utc_offset))) {
    const auto at = gfx::horizon_position(p.dir, t);
    Json j = Json::object();
    j.set("name", std::string(p.name));
    j.set("title", std::string(p.title));
    j.set("elevation", r3(at[0]));
    j.set("azimuth", r3(at[1]));
    j.set("magnitude", r3(p.magnitude));
    j.set("elongation", r3(p.elongation));
    planets.push(std::move(j));
  }
  r.set("planets", std::move(planets));
  return r;
}

Json weather_result(Editor& E) {
  const gfx::EnvironmentSettings s = E.environment_settings();
  const Editor::EnvironmentRuntime& rt = E.environment();
  Json r = Json::object();
  r.set("enabled", s.weather);
  r.set("preset", s.preset);
  r.set("seed", double(s.seed));
  r.set("state", state_json(s.state));
  r.set("current", state_json(rt.weather.current));
  r.set("at_view", state_json(E.weather_at(E.view_eye)));
  // 카메라 자리에 지금 내리는 것 (날씨를 꺼 두었으면 그리기 설정에서 켠 비)
  const gfx::RenderSettings look = E.look_settings();
  r.set("falling", look.rain > 0.001 ? std::string(gfx::precip_name(gfx::snow_share(look))) : std::string("none"));
  r.set("changing", rt.weather.changing());
  r.set("progress", r3(rt.weather.progress));
  r.set("seconds_left", r3(rt.weather.changing() ? (1 - rt.weather.progress) * rt.weather.seconds : 0.0));
  r.set("accumulation", accumulation_json(s.accumulation));
  Json zones = Json::array();
  for (const WeatherZone& z : weather_zones(E.scene())) {
    Json zj = Json::object();
    zj.set("id", double(z.id));
    const Node* n = E.scene().get(z.id);
    zj.set("name", n ? n->name : std::string());
    zj.set("preset", z.preset);
    zj.set("weight_at_view", r3(weather_zone_weight(z, E.view_eye)));
    zones.push(std::move(zj));
  }
  r.set("zones", std::move(zones));
  return r;
}

Json wind_result(Editor& E) {
  const gfx::EnvironmentSettings s = E.environment_settings();
  const gfx::WeatherState w = E.weather_at(E.view_eye);
  Json r = Json::object();
  r.set("enabled", s.weather);
  r.set("direction", r3(s.state.wind_direction));
  r.set("speed", r3(s.state.wind_speed));
  r.set("gust", r3(s.state.gust));
  r.set("at_view", [&] {
    Json a = Json::object();
    a.set("direction", r3(w.wind_direction));
    a.set("speed", r3(w.wind_speed));
    a.set("gust", r3(w.gust));
    return a;
  }());
  return r;
}

// 사람에게 보일 미리 설정 이름 (에디터 단추, MCP 결과)
const char* preset_title(std::string_view name) {
  static constexpr std::pair<std::string_view, const char*> kTitles[] = {
      {"clear", "맑음"}, {"partly_cloudy", "구름 조금"}, {"overcast", "흐림"}, {"fog", "안개"}, {"drizzle", "이슬비"}, {"rain", "비"},
      {"shower", "소나기"}, {"thunderstorm", "뇌우"}, {"snow", "눈"}, {"blizzard", "눈보라"}, {"sandstorm", "모래바람"}};
  for (const auto& [n, title] : kTitles)
    if (n == name) return title;
  return "";
}

constexpr const char* kUndo = R"("x-undo":{"read":"environment.get","write":"environment.put"})";

constexpr const char* kStateProps = R"J(
  "cloud_cover":{"type":"number","minimum":0,"maximum":1,"title":"구름 덮임 (0 맑음, 1 흐림)"},
  "cloud_type":{"type":"string","enum":["cumulus","stratocumulus","stratus","cumulonimbus","altocumulus","cirrus"],"title":"구름 종류 (적운, 층적운, 층운, 적란운, 고적운, 권운)"},
  "precipitation":{"type":"number","minimum":0,"maximum":1,"title":"강수 세기 (무엇이 내릴지는 기온이 정한다)"},
  "precip_kind":{"type":"string","enum":["auto","rain","sleet","snow"],"title":"내리는 것 못 박기 (기온으로, 비, 진눈깨비, 눈)","description":"auto면 기온이 정한다. 나머지는 기온과 상관없이 내리게 하는 연출용"},
  "wetness":{"type":"number","minimum":0,"maximum":1,"title":"땅 젖음 (비가 오면 쌓인다)"},
  "puddles":{"type":"number","minimum":0,"maximum":1,"title":"웅덩이 물 높이 (비가 오면 쌓인다)"},
  "snow_cover":{"type":"number","minimum":0,"maximum":1,"title":"눈 덮임 (영하에 눈이 오면 쌓인다)"},
  "temperature":{"type":"number","minimum":-60,"maximum":60,"title":"기온(°C, 2도 위는 비, -1도 아래는 눈, 그 사이는 진눈깨비)"},
  "humidity":{"type":"number","minimum":0,"maximum":1,"title":"습도"},
  "fog":{"type":"number","minimum":0,"maximum":1,"title":"안개 짙기"},
  "wind_direction":{"type":"number","minimum":-360,"maximum":360,"title":"바람이 불어 가는 쪽(도)"},
  "wind_speed":{"type":"number","minimum":0,"maximum":100,"title":"바람 세기(m/s)"},
  "gust":{"type":"number","minimum":0,"maximum":1,"title":"돌풍 세기 (바람 대비)"},
  "lightning_rate":{"type":"number","minimum":0,"maximum":120,"title":"번개 (1분에 몇 번)"},
  "dust":{"type":"number","minimum":0,"maximum":1,"title":"먼지·모래 짙기"})J";

constexpr const char* kStateResult = R"J({"type":"object","properties":{
  "cloud_cover":{"type":"number"},"cloud_type":{"type":"string"},"precipitation":{"type":"number"},"precip_kind":{"type":"string"},
  "wetness":{"type":"number"},"puddles":{"type":"number"},"snow_cover":{"type":"number"},"temperature":{"type":"number"},
  "humidity":{"type":"number"},"fog":{"type":"number"},"wind_direction":{"type":"number"},"wind_speed":{"type":"number"},
  "gust":{"type":"number"},"lightning_rate":{"type":"number"},"dust":{"type":"number"}}})J";

std::string time_result_schema() {
  return R"J({"type":"object","required":["clock","running","date","hour","now","sun","moon","night"],"properties":{
    "clock":{"type":"boolean","description":"시간대가 해 자리를 정하는가"},
    "running":{"type":"boolean","description":"시간이 흐르는가"},
    "time_scale":{"type":"number","description":"실제 1초에 흐르는 장면 초"},
    "auto_street_lights":{"type":"boolean"},
    "date":{"type":"string","description":"설정한 날짜 YYYY-MM-DD"},
    "hour":{"type":"number","description":"설정한 시각 (0..24)"},
    "latitude":{"type":"number"},"longitude":{"type":"number"},"utc_offset":{"type":"number"},"north_azimuth":{"type":"number"},
    "now":{"type":"object","description":"지금 장면 시각 (흐르는 중이면 설정과 다르다)","properties":{"date":{"type":"string"},"hour":{"type":"number"}}},
    "sun":{"type":"object","properties":{"elevation":{"type":"number","description":"도"},"azimuth":{"type":"number","description":"도 (엔진 방위)"}}},
    "moon":{"type":"object","properties":{"elevation":{"type":"number"},"azimuth":{"type":"number"},
      "phase":{"type":"number","description":"0 삭, 0.5 보름"},"illumination":{"type":"number","description":"비치는 쪽 비율"}}},
    "night":{"type":"boolean","description":"해가 지평선 6도 아래"},
    "planets":{"type":"array","title":"행성","description":"맨눈 행성 (수성·금성·화성·목성·토성·천왕성)","items":{"type":"object","properties":{
      "name":{"type":"string"},"title":{"type":"string"},"elevation":{"type":"number","description":"도"},"azimuth":{"type":"number","description":"도 (엔진 방위)"},
      "magnitude":{"type":"number","title":"등급","description":"겉보기 등급 (작을수록 밝다)"},"elongation":{"type":"number","title":"해에서 떨어진 각(도)","description":"해에서 떨어진 각(도)"}}}}}})J";
}

std::string weather_result_schema() {
  return std::string(R"J({"type":"object","required":["enabled","preset","state","current","changing"],"properties":{
    "enabled":{"type":"boolean","description":"날씨가 그리기에 들어가는가"},
    "preset":{"type":"string","description":"고른 미리 설정 (값을 손으로 고치면 custom)"},
    "seed":{"type":"number"},
    "state":)J") + kStateResult + R"J(,
    "current":)J" + kStateResult + R"J(,
    "at_view":)J" + kStateResult + R"J(,
    "falling":{"type":"string","enum":["none","rain","sleet","snow"],"title":"지금 내리는 것","description":"카메라 자리에 지금 내리는 것 (기온이 정한다): 없음, 비, 진눈깨비, 눈"},
    "changing":{"type":"boolean","description":"날씨가 바뀌는 중"},
    "progress":{"type":"number"},"seconds_left":{"type":"number"},
    "accumulation":{"type":"object"},
    "zones":{"type":"array","items":{"type":"object","properties":{"id":{"type":"number"},"name":{"type":"string"},"preset":{"type":"string"},"weight_at_view":{"type":"number"}}}}}})J";
}

}  // namespace

// ---- Editor 쪽 (상태, 매 프레임, 그리기 값) ----

gfx::EnvironmentSettings Editor::environment_settings() const {
  gfx::EnvironmentSettings s;
  gfx::weather_preset(s.preset, s.state);
  auto it = scenes_.find(active_);
  if (it != scenes_.end()) apply_settings(s, it->second->environment());
  return s;
}

void Editor::environment_sync() {
  const gfx::EnvironmentSettings s = environment_settings();
  if (!env_init_ || env_scene_ != active_) {
    env_ = {};
    env_.now = s.time;
    env_.weather.current = env_.weather.from = env_.weather.to = s.state;
    env_synced_ = s;
    env_scene_ = active_;
    env_init_ = true;
    return;
  }
  if (s == env_synced_) return;
  if (!(s.time == env_synced_.time)) env_.now = s.time;  // 시각을 고쳤다 (흐르던 시각은 거기서 다시)
  if (!(s.state == env_synced_.state)) {
    const gfx::WeatherState& a = s.state;
    const gfx::WeatherState& b = env_synced_.state;
    // 쌓이는 값을 손으로 고쳤으면 바로 그 값으로
    if (a.wetness != b.wetness) env_.weather.current.wetness = a.wetness;
    if (a.puddles != b.puddles) env_.weather.current.puddles = a.puddles;
    if (a.snow_cover != b.snow_cover) env_.weather.current.snow_cover = a.snow_cover;
    env_.weather.change_to(a, environment_transition_seconds);
  }
  environment_transition_seconds = 0;
  env_synced_ = s;
}

const Editor::EnvironmentRuntime& Editor::environment() {
  environment_sync();
  return env_;
}

void Editor::environment_tick(double dt) {
  environment_sync();
  dt = std::clamp(dt, 0.0, 1.0);  // 멈췄다 돌아온 큰 걸음은 자른다
  const gfx::EnvironmentSettings& s = env_synced_;
  const double scene_hours = dt * s.time_scale / 3600.0;
  if (s.clock && s.running) env_.now = gfx::advance(env_.now, scene_hours);
  if (s.weather) env_.weather.step(dt, scene_hours, s.accumulation);
  const double before = env_.seconds;
  env_.seconds += dt;
  // 소리 고리 (소리 개편 4단계의 Editor::set_weather_sound): 듣는 자리(카메라 눈)의 날씨를 바탕 소리에 넣는다
  if (s.weather) {
    const gfx::WeatherState w = weather_at(view_eye);
    const float p = float(std::clamp(w.precipitation, 0.0, 1.0));
    audio::WeatherSound ws;
    ws.snow = p * float(gfx::snow_share(w));
    ws.rain = p - ws.snow;
    ws.wind = float(std::max(0.0, w.wind_speed));
    ws.gust = float(std::clamp(w.gust, 0.0, 1.0));
    ws.thunder = float(std::max(0.0, w.lightning_rate));
    ws.wet = float(std::clamp(w.wetness, 0.0, 1.0));
    set_weather_sound(ws);
    // 화면 번개(look_settings의 lightning_flash)와 같은 번개마다 천둥 하나
    if (amb_follow_ && amb_gain_ > 0 && w.lightning_rate > 0) {
      strikes_.clear();
      gfx::lightning_strikes(before, env_.seconds, w.lightning_rate, s.seed, strikes_);
      for (const gfx::LightningFlash& f : strikes_) thunder(f);
    }
  } else if (weather_sound_active()) {
    clear_weather_sound();
  }
  fx_tick(dt);  // 불 번짐·폭발·자국 (자연현상 9단계)
}

void Editor::thunder(const gfx::LightningFlash& f) {
  const auto d = gfx::lightning_direction(f);
  audio::Blast b;
  b.pos = view_eye + DVec3{d[0], d[1], d[2]} * f.distance;
  b.gain = amb_gain_;
  audio_->blast(b);
}

void Editor::strike_lightning(double azimuth, double elevation, double distance) {
  environment_sync();
  gfx::LightningFlash& f = env_.strike;
  f.azimuth = azimuth;
  f.elevation = elevation;
  f.distance = distance;
  f.started = env_.seconds;
  f.seed = env_synced_.seed;
  if (amb_gain_ > 0) thunder(f);
}

gfx::WeatherState Editor::weather_at(DVec3 p) {
  environment_sync();
  return blend_weather_zones(env_.weather.current, weather_zones(scene()), p);
}

gfx::RenderSettings Editor::look_settings() {
  environment_sync();
  gfx::RenderSettings r = render_settings();
  r.air_temperature = env_synced_.state.temperature;  // 날씨를 꺼 두어도 손으로 켠 비가 기온을 따른다
  gfx::LightningFlash f;
  if (env_synced_.clock || env_synced_.weather) {
    const gfx::WeatherState w = weather_at(view_eye);
    r = gfx::apply_environment(r, env_synced_, env_.now, w);
    // 번개 (자연현상 5단계): 실제 흐른 시간으로 깜박인다 (장면 시간 배율과 상관없이)
    if (env_synced_.weather && w.lightning_rate > 0) f = gfx::lightning_flash(env_.seconds, w.lightning_rate, env_synced_.seed);
  }
  if (env_.strike.started >= 0)
    if (const double v = gfx::lightning_pulse(env_.strike, env_.seconds - env_.strike.started); v > f.intensity) {
      f = env_.strike;
      f.intensity = v;
    }
  if (f.intensity > 0) {
    r.lightning = f.intensity;
    r.lightning_azimuth = f.azimuth;
    r.lightning_elevation = f.elevation;
    r.lightning_distance = f.distance;
    r.lightning_started = f.started;
  }
  return r;
}

// ---- 명령 ----

void Editor::Impl::register_environment_commands() {
  Editor& E = ed;

  def("environment.get", "지금 씬의 환경 설정 원본 (되돌리기용 날것). 없으면 environment는 null",
      R"J({"type":"object","title":"환경 설정 원본 읽기","x-readonly":true,"x-group":"environment","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        Json r = Json::object();
        r.set("scene", E.active_scene());
        r.set("environment", E.scene().environment());
        return ok(std::move(r));
      }, "prism.environment");
  def("environment.put", "씬의 환경 설정 원본을 통째로 쓴다 (되돌리기용 날것, 기록 안 함). environment가 null이면 기본값으로",
      R"J({"type":"object","title":"환경 설정 원본 쓰기","x-history":false,"x-group":"environment","x-ui":"none",
          "x-ui-why":"되돌리기·다시 하기가 부르는 날것. 사람은 time.set·weather.set·wind.set으로 바꾼다","additionalProperties":false,
          "required":["scene","environment"],"properties":{"scene":{"type":"string"},"environment":{}}})J",
      [&E](const Json& a) {
        Scene* sc = E.scene(a.str("scene"));
        if (!sc) return err("없는 씬: " + a.str("scene"));
        sc->raw_set_environment(a["environment"].is_obj() ? a["environment"] : Json());
        return ok();
      }, "prism.environment");

  static const std::string time_get_schema =
      std::string(R"J({"type":"object","title":"시간대 읽기","x-readonly":true,"x-group":"time","additionalProperties":false,"properties":{},"x-result":)J") +
      time_result_schema() + "}";
  def("time.get",
      "시간대를 읽는다: 설정(날짜·시각·위치·흐름)과 지금 장면 시각, 해와 달·행성의 자리(고도·방위, 도), 달 위상, 밤인지",
      time_get_schema.c_str(), [&E](const Json&) { return ok(time_result(E)); }, "prism.time");

  static const std::string time_set_schema = std::string(R"J({"type":"object","title":"시간대 바꾸기","x-group":"time","x-merge":true,)J") + kUndo +
      R"J(,"additionalProperties":false,"properties":{
        "clock":{"type":"boolean","title":"시간대가 해 자리를 정하기 (끄면 그리기 설정의 해 높이·방위)"},
        "date":{"type":"string","pattern":"^-?[0-9]{1,4}-[0-9]{2}-[0-9]{2}$","title":"날짜 (YYYY-MM-DD)"},
        "hour":{"type":"number","minimum":0,"maximum":24,"title":"시각 (0~24, 소수는 분)"},
        "latitude":{"type":"number","minimum":-90,"maximum":90,"title":"위도(도, 북 +)"},
        "longitude":{"type":"number","minimum":-180,"maximum":180,"title":"경도(도, 동 +)"},
        "utc_offset":{"type":"number","minimum":-14,"maximum":14,"title":"UTC와의 시차(시간)"},
        "north_azimuth":{"type":"number","minimum":-360,"maximum":360,"title":"북쪽 방향 (엔진 방위, 도)"},
        "running":{"type":"boolean","title":"시간 흐르기"},
        "time_scale":{"type":"number","minimum":0,"maximum":86400,"title":"실제 1초에 흐르는 장면 초 (60이면 1분)"},
        "auto_street_lights":{"type":"boolean","title":"해가 지면 가로등 켜기"}},
      "x-result":)J" + time_result_schema() + "}";
  def("time.set",
      "시간대를 바꾼다 (준 칸만): 날짜·시각·위도·경도·시차로 해와 달 자리를 정하고(clock), 시간을 흐르게 한다(running, time_scale). "
      "시각이나 날짜를 주면 흐르던 장면 시각도 거기서 다시 시작한다. 결과는 time.get과 같다",
      time_set_schema.c_str(), [&E](const Json& a) {
        gfx::EnvironmentSettings s = E.environment_settings();
        if (a["date"].is_str() && !parse_date(a.str("date"), s.time)) return err("날짜가 틀림 (YYYY-MM-DD): " + a.str("date"));
        if (a["hour"].is_num()) s.time.hour = std::clamp(a.num("hour", 12), 0.0, 23.9999);
        s.time.latitude = std::clamp(a.num("latitude", s.time.latitude), -90.0, 90.0);
        s.time.longitude = std::clamp(a.num("longitude", s.time.longitude), -180.0, 180.0);
        s.time.utc_offset = std::clamp(a.num("utc_offset", s.time.utc_offset), -14.0, 14.0);
        s.time.north_azimuth = a.num("north_azimuth", s.time.north_azimuth);
        s.clock = a.flag("clock", s.clock);
        s.running = a.flag("running", s.running);
        s.time_scale = std::clamp(a.num("time_scale", s.time_scale), 0.0, 86400.0);
        s.auto_street_lights = a.flag("auto_street_lights", s.auto_street_lights);
        // 시각을 주면 시간대를 켠다 (시각만 바꾸고 해가 안 움직이면 헷갈린다)
        if (!a["clock"].is_bool() && (a["hour"].is_num() || a["date"].is_str())) s.clock = true;
        save(E, s, "시간대");
        return ok(time_result(E));
      }, "prism.time");

  static const std::string weather_get_schema =
      std::string(R"J({"type":"object","title":"날씨 읽기","x-readonly":true,"x-group":"weather","additionalProperties":false,"properties":{},"x-result":)J") +
      weather_result_schema() + "}";
  def("weather.get",
      "날씨를 읽는다: 설정한 값(state), 지금 값(current: 바뀌는 중이면 섞는 중, 쌓인 젖음·웅덩이·눈), "
      "카메라 자리의 값(at_view: 날씨 구역을 섞은 값), 바뀌는 진행, 날씨 구역 목록",
      weather_get_schema.c_str(), [&E](const Json&) { return ok(weather_result(E)); }, "prism.weather");

  static const std::string weather_set_schema = std::string(R"J({"type":"object","title":"날씨 바꾸기","x-group":"weather","x-merge":true,)J") + kUndo +
      R"J(,"additionalProperties":false,"properties":{
        "enabled":{"type":"boolean","title":"날씨 켜기 (구름·안개·해 세기에 들어간다)"},
        "seconds":{"type":"number","minimum":0,"maximum":3600,"default":0,"title":"바뀌는 데 걸리는 시간(초)"},
        "seed":{"type":"integer","minimum":0,"maximum":4294967295,"title":"씨앗 (돌풍 잡음)"},
        "accumulation":{"type":"object","title":"쌓이는 빠르기 (장면 1시간당)","additionalProperties":false,"properties":{
          "wet_per_hour":{"type":"number","minimum":0,"maximum":1000},"dry_per_hour":{"type":"number","minimum":0,"maximum":1000},
          "puddle_per_hour":{"type":"number","minimum":0,"maximum":1000},"puddle_dry_per_hour":{"type":"number","minimum":0,"maximum":1000},
          "snow_per_hour":{"type":"number","minimum":0,"maximum":1000},"melt_per_hour":{"type":"number","minimum":0,"maximum":1000}}},)J" +
      kStateProps + R"J(},"x-result":)J" + weather_result_schema() + "}";
  def("weather.set",
      "날씨 값을 바꾼다 (준 칸만). 강수(precipitation)가 비로 내릴지 눈으로 내릴지는 기온(temperature)이 정한다: 2°C 위는 비, -1°C 아래는 눈, 그 사이는 진눈깨비. 값을 바꾸면 미리 설정 이름은 custom이 된다. seconds를 주면 그 시간에 걸쳐 바뀐다. "
      "젖음·웅덩이·눈 덮임을 주면 쌓인 값을 바로 그 값으로 한다. 결과는 weather.get과 같다",
      weather_set_schema.c_str(), [&E](const Json& a) {
        gfx::EnvironmentSettings s = E.environment_settings();
        const gfx::WeatherState before = s.state;
        apply_state(s.state, a);
        apply_accumulation(s.accumulation, a["accumulation"]);
        s.weather = a.flag("enabled", s.weather);
        if (a["seed"].is_num()) s.seed = uint32_t(a.num("seed", 1));
        gfx::WeatherState warmer = before;  // 기온만 고치면 꺼 둔 날씨를 켜지 않는다 (손으로 켠 비도 이 기온을 따른다)
        warmer.temperature = s.state.temperature;
        const bool only_temperature = warmer == s.state;
        if (!(before == s.state)) {
          s.preset = "custom";
          if (!a["enabled"].is_bool() && !only_temperature) s.weather = true;
        }
        E.environment_transition_seconds = a.num("seconds", 0);
        save(E, s, "날씨");
        return ok(weather_result(E));
      }, "prism.weather");

  def("weather.strike",
      "번개를 지금 한 번 친다 (날씨를 꺼 두어도 된다): 하늘이 번쩍이고, 그쪽에 구름 밑에서 땅까지 줄기가 보이고, 거리만큼 늦게 천둥이 난다. "
      "azimuth를 안 주면 보는 쪽이다. 씬에 남지 않고 되돌리기 기록에도 남지 않는다",
      R"J({"type":"object","title":"번개 치기","x-group":"weather","x-history":false,"additionalProperties":false,"properties":{
        "azimuth":{"type":"number","minimum":-360,"maximum":360,"title":"쪽 (엔진 방위, 도)"},
        "elevation":{"type":"number","minimum":1,"maximum":80,"default":20,"title":"높이 (도)"},
        "distance":{"type":"number","minimum":100,"maximum":10000,"default":2000,"title":"거리 (m)"}},
        "x-result":{"type":"object","properties":{"azimuth":{"type":"number","title":"쪽(도)"},"distance":{"type":"number","title":"거리(m)"},"thunder_delay":{"type":"number","title":"천둥이 들릴 때까지(초)"}}}})J",
      [&E](const Json& a) {
        const double dist = std::clamp(a.num("distance", 2000), 100.0, 10000.0);
        const DVec3 v = E.view_forward;
        const double az = a.num("azimuth", std::atan2(v.x, v.z) * 180 / 3.14159265358979);
        E.strike_lightning(az, std::clamp(a.num("elevation", 20), 1.0, 80.0), dist);
        Json r = Json::object();
        r.set("azimuth", r3(az));
        r.set("distance", r3(dist));
        r.set("thunder_delay", r3(dist / 343.0));
        return ok(std::move(r));
      }, "prism.weather");

  def("weather.preset",
      "미리 설정으로 날씨를 바꾼다: clear 맑음, partly_cloudy 구름 조금, overcast 흐림, fog 안개, drizzle 이슬비, rain 비, "
      "shower 소나기, thunderstorm 뇌우, snow 눈, blizzard 눈보라, sandstorm 모래바람. seconds에 걸쳐 바뀐다 (0이면 바로). "
      "바람 방향은 그대로 둔다 (keep_wind가 거짓이면 미리 설정의 방향). 날씨를 켠다",
      (std::string(R"J({"type":"object","title":"날씨 미리 설정","x-group":"weather",)J") + kUndo +
       R"J(,"additionalProperties":false,"required":["name"],"properties":{
        "name":{"type":"string","enum":["clear","partly_cloudy","overcast","fog","drizzle","rain","shower","thunderstorm","snow","blizzard","sandstorm"],"title":"날씨"},
        "seconds":{"type":"number","minimum":0,"maximum":3600,"default":10,"title":"바뀌는 데 걸리는 시간(초)"},
        "keep_wind":{"type":"boolean","default":true,"title":"바람 방향 그대로"}},"x-result":)J" + weather_result_schema() + "}")
          .c_str(),
      [&E](const Json& a) {
        gfx::EnvironmentSettings s = E.environment_settings();
        gfx::WeatherState w;
        if (!gfx::weather_preset(a.str("name"), w)) return err("없는 날씨: " + a.str("name"));
        if (a.flag("keep_wind", true)) w.wind_direction = s.state.wind_direction;
        w.wetness = s.state.wetness;  // 쌓인 값은 날씨가 바꾸지 않는다 (시간이 바꾼다)
        w.puddles = s.state.puddles;
        w.snow_cover = s.state.snow_cover;
        s.state = w;
        s.preset = a.str("name");
        s.weather = true;
        E.environment_transition_seconds = a.num("seconds", 10);
        save(E, s, "날씨 미리 설정");
        return ok(weather_result(E));
      }, "prism.weather");

  def("weather.presets", "날씨 미리 설정 목록과 각 값",
      (std::string(R"J({"type":"object","title":"날씨 미리 설정 목록","x-readonly":true,"x-group":"weather","additionalProperties":false,"properties":{},
          "x-result":{"type":"object","required":["presets"],"properties":{"presets":{"type":"array","items":{"type":"object","properties":{"name":{"type":"string"},"title":{"type":"string"},"state":)J") +
       kStateResult + "}}}}}}")
          .c_str(),
      [](const Json&) {
        Json list = Json::array();
        for (std::string_view n : gfx::weather_preset_names()) {
          gfx::WeatherState w;
          gfx::weather_preset(n, w);
          Json p = Json::object();
          p.set("name", std::string(n));
          p.set("title", preset_title(n));
          p.set("state", state_json(w));
          list.push(std::move(p));
        }
        Json r = Json::object();
        r.set("presets", std::move(list));
        return ok(std::move(r));
      }, "prism.weather");

  static const std::string wind_result_schema = R"J({"type":"object","required":["enabled","direction","speed","gust"],"properties":{
      "enabled":{"type":"boolean","description":"날씨가 켜져 있는가 (꺼져 있어도 값은 바람장에 쓴다)"},
      "direction":{"type":"number","description":"바람이 불어 가는 쪽 (엔진 방위, 도)"},
      "speed":{"type":"number","description":"m/s"},"gust":{"type":"number","description":"돌풍 세기 0..1"},
      "at_view":{"type":"object","description":"카메라 자리 (날씨 구역을 섞은 값)"}}})J";
  def("wind.get", "바람 방향·세기·돌풍을 읽는다 (날씨의 바람 값)",
      (std::string(R"J({"type":"object","title":"바람 읽기","x-readonly":true,"x-group":"wind","additionalProperties":false,"properties":{},"x-result":)J") +
       wind_result_schema + "}")
          .c_str(),
      [&E](const Json&) { return ok(wind_result(E)); }, "prism.wind");

  def("wind.set",
      "바람을 바꾼다 (준 칸만): 불어 가는 쪽(엔진 방위, 도), 세기(m/s), 돌풍 세기. 풀·나무·천·입자·비·구름이 같은 바람을 읽는다. "
      "seconds에 걸쳐 바뀐다",
      (std::string(R"J({"type":"object","title":"바람 바꾸기","x-group":"wind","x-merge":true,)J") + kUndo + R"J(,"additionalProperties":false,"properties":{
        "direction":{"type":"number","minimum":-360,"maximum":360,"title":"불어 가는 쪽(도)"},
        "speed":{"type":"number","minimum":0,"maximum":100,"title":"세기(m/s)"},
        "gust":{"type":"number","minimum":0,"maximum":1,"title":"돌풍 세기 (바람 대비)"},
        "seconds":{"type":"number","minimum":0,"maximum":3600,"default":0,"title":"바뀌는 데 걸리는 시간(초)"}},"x-result":)J" +
       wind_result_schema + "}")
          .c_str(),
      [&E](const Json& a) {
        gfx::EnvironmentSettings s = E.environment_settings();
        Json st = Json::object();
        if (a["direction"].is_num()) st.set("wind_direction", a.num("direction", 0));
        if (a["speed"].is_num()) st.set("wind_speed", a.num("speed", 0));
        if (a["gust"].is_num()) st.set("gust", a.num("gust", 0));
        const gfx::WeatherState before = s.state;
        apply_state(s.state, st);
        if (!(before == s.state) && s.preset != "custom") s.preset = "custom";
        E.environment_transition_seconds = a.num("seconds", 0);
        save(E, s, "바람");
        return ok(wind_result(E));
      }, "prism.wind");

  def("wind.sample",
      "한 점의 바람 속도(m/s, x·y·z)를 읽는다. 돌풍 잡음까지 넣은 값으로, 그리기(풀·입자)가 쓰는 식과 같다. "
      "time을 안 주면 지금 시각",
      R"J({"type":"object","title":"바람 재기","x-readonly":true,"x-group":"wind","additionalProperties":false,"required":["position"],"properties":{
        "position":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"자리 (에디터 좌표, m)"},
        "time":{"type":"number","title":"시각(초)"}},
        "x-result":{"type":"object","required":["velocity","speed"],"properties":{
          "velocity":{"type":"array","items":{"type":"number"},"description":"m/s (x, y, z)"},
          "speed":{"type":"number","description":"m/s"},"direction":{"type":"number","description":"수평 방향 (엔진 방위, 도)"}}}})J",
      [&E](const Json& a) {
        const Json& p = a["position"];
        const DVec3 pos{p[0].as_num(), p[1].as_num(), p[2].as_num()};
        const gfx::WeatherState w = E.weather_at(pos);
        const double t = a.num("time", E.environment().seconds);
        const std::array<double, 3> v = gfx::wind_at(w, {pos.x, pos.y, pos.z}, t, E.environment_settings().seed);
        Json r = Json::object();
        r.set("velocity", Json::numbers(v.begin(), v.end()));
        r.set("speed", r3(std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])));
        double dir = std::atan2(v[0], v[2]) * 180.0 / 3.14159265358979323846;
        if (dir < 0) dir += 360;
        r.set("direction", r3(dir));
        return ok(std::move(r));
      }, "prism.wind");
}

}  // namespace prism::editor
