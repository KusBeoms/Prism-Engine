// 환경: 시간대·날씨·바람 (자연현상 1단계). GPU를 쓰지 않는 순수 계산이라 엔진·에디터·게임·시험이 같이 쓴다.
//
//  - 시간대: 날짜·시각·위도·경도에서 해와 달의 자리(천문 계산, NOAA 해 위치 식과 Meeus 저정밀 달 식), 달 위상.
//  - 날씨: 구름 덮임·비·눈·젖음·바람 같은 값 한 벌(WeatherState). 미리 설정 사이를 정한 시간에 걸쳐 바꾸고,
//    비가 오면 젖음·웅덩이가, 영하에 눈이 오면 눈 덮임이 장면 시간을 따라 쌓인다. 같은 씨앗·같은 걸음이면 같은 결과다.
//  - 바람: 날씨의 바람 방향·세기에 바람 방향으로 흘러가는 돌풍 잡음을 더한 값. 어디서 읽어도(CPU·GPU) 같은 식이다.
//
// 방위는 엔진 규칙(RenderSettings::sun_azimuth와 같다: +z에서 +x 쪽으로 도)이다. 북쪽은 north_azimuth 방향이고
// 기본 0이면 +z가 북, −x가 동이다 (오른손 좌표에서 북쪽을 볼 때 오른쪽). 나침반 방위 = north_azimuth − 엔진 방위.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "prism/gfx/render_settings.hpp"

namespace prism::gfx {

// ---- 시간대 ----

struct TimeOfDay {
  int year = 2026, month = 6, day = 21;
  double hour = 12;              // 그 지역 시각 (0..24, 소수는 분·초)
  double latitude = 37.5665;     // 도 (북 +)
  double longitude = 126.978;    // 도 (동 +)
  double utc_offset = 9;         // 그 지역 시각 - UTC (시간)
  double north_azimuth = 0;      // 엔진 방위로 본 북쪽 (도)
  bool operator==(const TimeOfDay&) const = default;
};

struct SkyBodies {
  double sun_elevation = 0, sun_azimuth = 0;    // 도 (엔진 방위)
  double moon_elevation = 0, moon_azimuth = 0;  // 도 (엔진 방위)
  double moon_phase = 0;          // 0 삭(그믐) → 0.25 상현 → 0.5 보름 → 0.75 하현 → 1
  double moon_illumination = 0;   // 비치는 쪽 비율 0..1
  double julian_day = 0;          // 그 순간의 율리우스일 (UTC)
};

// 율리우스일 (그레고리력, UTC 시각)
double julian_day(int year, int month, int day, double hour_utc);
// 해와 달의 자리
SkyBodies sky_bodies(const TimeOfDay& t);
// 시각에 hours를 더한다 (날짜가 넘어가면 날짜도 바꾼다, 음수도 된다)
TimeOfDay advance(const TimeOfDay& t, double hours);
// 지방 항성시 (도, 0..360): 그리니치 평균 항성시 + 경도. 별하늘이 하루(항성일)에 한 바퀴 돈다 (밤하늘, 자연현상 8단계)
double local_sidereal_time(const TimeOfDay& t);
// 월드 방향(엔진 좌표, y 위) → 적도 좌표 방향 (x 춘분점, z 천구 북극) 3×3 행렬 (행 우선).
// lst는 지방 항성시(도), latitude 위도(도), north_azimuth 엔진 방위로 본 북쪽(도). 셰이더가 별·은하수를 찾는 데 쓴다
std::array<double, 9> equatorial_from_world(double lst_deg, double latitude_deg, double north_azimuth_deg);
// 맨눈 한계 등급: 맑고 어두운 시골 하늘 6.5에서 빛 공해(최대 −3.5), 떠 있는 달빛(보름이면 −1.5), 박명(최대 −5)이 낮춘다
double star_limiting_magnitude(double sun_elevation, double light_pollution, double moon_elevation, double moon_illumination);

// ---- 날씨 ----

enum class CloudType { Cumulus = 0, Stratocumulus, Stratus, Cumulonimbus, Altocumulus, Cirrus };
// 이름은 render_settings.hpp의 kCloudTypeNames (그리기 설정 cloud_type과 같은 번호)
// 내리는 것은 하나(강수)이고, 무엇으로 내릴지는 기온이 정한다 (Auto). Rain·Sleet·Snow는 연출용으로 못 박은 것.
enum class PrecipKind { Rain = 0, Sleet, Snow, Auto };
inline constexpr std::array<std::string_view, 4> kPrecipKindNames{"rain", "sleet", "snow", "auto"};
// 내리는 것 가운데 눈의 몫 0(비)..1(눈). Auto: -1°C 아래는 모두 눈, 2°C 위는 모두 비, 그 사이는 곧게 섞는다
// (문턱이 없으니 기온이 흔들려도 비와 눈이 번갈아 깜빡이지 않는다)
double snow_share(PrecipKind kind, double temperature);
// 사람에게 보일 이름: rain, sleet, snow
std::string_view precip_name(double share);

struct WeatherState {
  double cloud_cover = 0.3;       // 0 맑음 .. 1 흐림
  CloudType cloud_type = CloudType::Cumulus;
  double precipitation = 0;       // 비·눈 세기 0..1
  PrecipKind precip_kind = PrecipKind::Auto;
  double snow = -1;               // 날씨를 섞는 동안의 눈 몫 (mix가 정한다, 저장하지 않음). 음수면 기온으로 정한다
  double wetness = 0;             // 땅이 젖은 정도 0..1 (쌓이는 값)
  double puddles = 0;             // 웅덩이 물 높이 0..1 (쌓이는 값)
  double snow_cover = 0;          // 눈 덮임 0..1 (쌓이는 값)
  double temperature = 18;        // °C
  double humidity = 0.5;          // 0..1
  double fog = 0;                 // 안개 짙기 0..1
  double wind_direction = 45;     // 바람이 불어 가는 쪽 (엔진 방위, 도)
  double wind_speed = 4;          // m/s
  double gust = 0.3;              // 돌풍 세기 (바람 세기 대비 0..1)
  double lightning_rate = 0;      // 1분에 번개 수
  double dust = 0;                // 먼지·모래 짙기 0..1
  bool operator==(const WeatherState&) const = default;
};

// 미리 설정: clear, partly_cloudy, overcast, fog, drizzle, rain, shower, thunderstorm, snow, blizzard, sandstorm
std::vector<std::string_view> weather_preset_names();
// 미리 설정 하나 (모르는 이름이면 false). 쌓이는 값(wetness·puddles·snow_cover)은 0으로 둔다
bool weather_preset(std::string_view name, WeatherState& out);
// 이 날씨에 내리는 것 가운데 눈의 몫
inline double snow_share(const WeatherState& w) { return w.snow >= 0 ? w.snow : snow_share(w.precip_kind, w.temperature); }
// a에서 b로 섞는다 (0..1). 종류 값은 절반에서 바뀐다. 눈의 몫은 내리는 양으로 무게를 준다
// (맑은 여름에서 눈으로 바꿀 때 기온이 내려가는 동안 비가 쏟아지지 않는다)
WeatherState mix(const WeatherState& a, const WeatherState& b, double t);

// 쌓이는 값의 빠르기 (장면 시간 1시간당)
struct Accumulation {
  double wet_per_hour = 6;        // 비 세기 1에서 젖음이 0→1에 10분
  double dry_per_hour = 0.5;      // 그치면 2시간에 마른다 (따뜻하고 바람 불면 더 빨리)
  double puddle_per_hour = 2;     // 비 세기 1에서 30분에 가득
  double puddle_dry_per_hour = 0.25;
  double snow_per_hour = 1;       // 눈 세기 1에서 1시간에 가득
  double melt_per_hour = 0.5;     // 영상 10°C에서 녹는 빠르기 (기온에 비례)
  bool operator==(const Accumulation&) const = default;
};

// 날씨의 시간 흐름: 미리 설정 사이를 바꾸고 쌓이는 값을 더한다. 같은 값으로 같은 걸음을 밟으면 같은 결과다.
struct WeatherSim {
  WeatherState current;
  WeatherState from, to;      // 바꾸는 중이면 from → to
  double progress = 1;        // 0..1 (1이면 끝)
  double seconds = 0;         // 바꾸는 데 걸리는 실제 시간(초)
  // 바꾸기 시작: seconds가 0이면 바로
  void change_to(const WeatherState& target, double seconds);
  // dt초가 지났고, 장면 시간은 scene_hours만큼 흘렀다 (쌓이는 값에 쓴다)
  void step(double dt, double scene_hours, const Accumulation& acc = {});
  bool changing() const { return progress < 1; }
};

// ---- 바람 ----

// 위치 p(m)와 시각 t(초)의 바람 속도 (m/s, 엔진 좌표 x·y·z). 돌풍은 바람 방향으로 흘러가는 잡음이다.
std::array<double, 3> wind_at(const WeatherState& w, std::array<double, 3> p, double t, uint32_t seed = 1);

// ---- 번개 ----

// 번개 한 번 (자연현상 5단계): 시각 seconds에 번쩍이는 밝기 0..1과 쪽. rate는 1분에 번개 수.
// 같은 seed와 시각이면 늘 같은 값이다 (결정적). 번개는 두세 번 깜박이며 0.4초쯤 간다.
struct LightningFlash {
  double intensity = 0;     // 0..1
  double azimuth = 0;       // 도 (엔진 방위)
  double elevation = 30;    // 도
  double distance = 3000;   // m (천둥 늦음: 소리 쪽이 쓴다)
  double started = -1;      // 이 번개가 시작한 시각 (초, 없으면 -1)
  uint32_t seed = 1;
};
LightningFlash lightning_flash(double seconds, double rate_per_minute, uint32_t seed = 1);
// (t0, t1] 사이에 치기 시작한 번개를 out 뒤에 차례로 더한다 (화면 번쩍임과 같은 번개, 천둥이 쓴다)
void lightning_strikes(double t0, double t1, double rate_per_minute, uint32_t seed, std::vector<LightningFlash>& out);
// 번개 f가 친 지 dt초 뒤의 밝기 0..1 (깜박임 세 번). 0.6초 뒤에는 0
double lightning_pulse(const LightningFlash& f, double dt);

// 번개 줄기의 한 토막. 자리는 (보는 사람 x, 땅 0, 보는 사람 z)에서 잰 m
struct BoltSegment {
  std::array<float, 3> a{}, b{};
  float width = 1;       // 본줄기 1, 가지는 가늘다
  float brightness = 1;  // 가지 끝으로 갈수록 어둡다
};
// 번개 f의 줄기: 천둥이 나는 쪽·수평 거리에 구름 밑(cloud_base, m)에서 땅까지 꺾인 본줄기와 가지.
// detail은 본줄기를 반씩 꺾는 횟수(2..8), 4 이하면 가지가 없다. 같은 번개면 늘 같은 모양이다
std::vector<BoltSegment> lightning_bolt(const LightningFlash& f, double cloud_base, int detail = 7);

// 번개가 보이는 쪽 (엔진 방위·높이에서 단위 벡터 x, y, z)
std::array<double, 3> lightning_direction(const LightningFlash& f);

// ---- 그리기 설정에 덮기 ----

// 환경 설정 (씬에 저장): 시간대와 날씨를 켤지, 그리기 설정에 무엇을 덮을지
struct EnvironmentSettings {
  bool clock = false;             // 참이면 시간대가 해 높이·방위를 정한다 (거짓이면 그리기 설정의 손 값)
  TimeOfDay time;
  double time_scale = 60;         // 실제 1초에 흐르는 장면 초 (60이면 1초에 1분)
  bool running = false;           // 시간이 흐르는가
  bool auto_street_lights = true; // 해가 지면 가로등을 켠다 (clock일 때)
  bool weather = false;           // 참이면 날씨가 구름·안개·해 세기를 정한다
  std::string preset = "partly_cloudy";
  WeatherState state;             // 설정한 날씨 (미리 설정을 고르면 그 값)
  Accumulation accumulation;
  uint32_t seed = 1;
  bool operator==(const EnvironmentSettings&) const = default;
};

// 지금 하늘·날씨를 그리기 설정에 덮는다: 해 자리, 가로등, 구름(덮임·짙기·바람), 안개(비·눈·안개·먼지),
// 해·하늘빛 세기(흐릴수록 줄어든다). 볼륨 구름·비 입자 같은 효과는 뒤 단계가 같은 값을 읽는다.
RenderSettings apply_environment(const RenderSettings& look, const EnvironmentSettings& env, const TimeOfDay& now,
                                 const WeatherState& weather);

// 그리기 설정으로 본 눈의 몫 (0 비 .. 1 눈). 방울·물결·렌즈 빗방울·눈 자국이 모두 이 값을 읽는다
double snow_share(const RenderSettings& s);

}  // namespace prism::gfx
