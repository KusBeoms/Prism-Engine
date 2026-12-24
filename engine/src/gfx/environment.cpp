#include "prism/gfx/environment.hpp"

#include <algorithm>
#include <cmath>

namespace prism::gfx {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg = kPi / 180.0;

double wrap360(double a) {
  a = std::fmod(a, 360.0);
  return a < 0 ? a + 360.0 : a;
}

// 그레고리력 날짜 ↔ 1970-01-01부터의 날 수 (Howard Hinnant의 식)
int64_t days_from_civil(int64_t y, int64_t m, int64_t d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const int64_t yoe = y - era * 400;
  const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}
void civil_from_days(int64_t z, int& y, int& m, int& d) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const int64_t doe = z - era * 146097;
  const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const int64_t mp = (5 * doy + 2) / 153;
  d = int(doy - (153 * mp + 2) / 5 + 1);
  m = int(mp < 10 ? mp + 3 : mp - 9);
  y = int(yoe + era * 400 + (m <= 2));
}

struct RaDec {
  double ra = 0, dec = 0;  // 라디안
};

// 적경·적위 → 지평 좌표 (고도, 나침반 방위: 북 0 동 90), 도
std::array<double, 2> horizon(RaDec e, double jd, double latitude, double longitude) {
  const double T = (jd - 2451545.0) / 36525.0;
  const double gmst =
      wrap360(280.46061837 + 360.98564736629 * (jd - 2451545.0) + 0.000387933 * T * T - T * T * T / 38710000.0);
  const double ha = (gmst + longitude) * kDeg - e.ra;
  const double lat = latitude * kDeg;
  const double sin_alt = std::sin(lat) * std::sin(e.dec) + std::cos(lat) * std::cos(e.dec) * std::cos(ha);
  const double alt = std::asin(std::clamp(sin_alt, -1.0, 1.0));
  // 남에서 서로 잰 방위를 북에서 동으로 바꾼다
  const double az = std::atan2(std::sin(ha), std::cos(ha) * std::sin(lat) - std::tan(e.dec) * std::cos(lat));
  return {alt / kDeg, wrap360(az / kDeg + 180.0)};
}

double obliquity(double T) {
  const double omega = (125.04 - 1934.136 * T) * kDeg;
  const double eps0 = 23.0 + (26.0 + (21.448 - T * (46.815 + T * (0.00059 - T * 0.001813))) / 60.0) / 60.0;
  return (eps0 + 0.00256 * std::cos(omega)) * kDeg;
}

// 해의 겉보기 황경(도)과 적경·적위 (NOAA 식)
RaDec sun_position(double jd, double& lambda_deg) {
  const double T = (jd - 2451545.0) / 36525.0;
  const double L0 = wrap360(280.46646 + T * (36000.76983 + T * 0.0003032));
  const double M = (357.52911 + T * (35999.05029 - 0.0001537 * T)) * kDeg;
  const double C = std::sin(M) * (1.914602 - T * (0.004817 + 0.000014 * T)) +
                   std::sin(2 * M) * (0.019993 - 0.000101 * T) + std::sin(3 * M) * 0.000289;
  const double omega = (125.04 - 1934.136 * T) * kDeg;
  lambda_deg = L0 + C - 0.00569 - 0.00478 * std::sin(omega);
  const double lambda = lambda_deg * kDeg;
  const double eps = obliquity(T);
  return {std::atan2(std::cos(eps) * std::sin(lambda), std::cos(lambda)), std::asin(std::sin(eps) * std::sin(lambda))};
}

// 달의 황경·황위와 적경·적위 (Meeus·Schlyter 저정밀, 1도 안팎)
RaDec moon_position(double jd, double& lambda_deg) {
  const double d = jd - 2451545.0;
  const double T = d / 36525.0;
  const double L = 218.316 + 13.176396 * d;
  const double M = (134.963 + 13.064993 * d) * kDeg;
  const double F = (93.272 + 13.229350 * d) * kDeg;
  const double D = (297.850 + 12.190749 * d) * kDeg;
  const double Ms = (357.529 + 0.98560028 * d) * kDeg;
  double lon = L + 6.289 * std::sin(M) - 1.274 * std::sin(M - 2 * D) + 0.658 * std::sin(2 * D) - 0.186 * std::sin(Ms) -
               0.059 * std::sin(2 * M - 2 * D) - 0.057 * std::sin(M - 2 * D + Ms) + 0.053 * std::sin(M + 2 * D) +
               0.046 * std::sin(2 * D - Ms) + 0.041 * std::sin(M - Ms) - 0.035 * std::sin(D) -
               0.031 * std::sin(M + Ms);
  const double lat = 5.128 * std::sin(F) - 0.173 * std::sin(F - 2 * D) - 0.055 * std::sin(M - F - 2 * D) -
                     0.046 * std::sin(M + F - 2 * D) + 0.033 * std::sin(F + 2 * D) + 0.017 * std::sin(2 * M + F);
  lambda_deg = wrap360(lon);
  const double lo = lambda_deg * kDeg, la = lat * kDeg, eps = obliquity(T);
  return {std::atan2(std::sin(lo) * std::cos(eps) - std::tan(la) * std::sin(eps), std::cos(lo)),
          std::asin(std::sin(la) * std::cos(eps) + std::cos(la) * std::sin(eps) * std::sin(lo))};
}

double lerp(double a, double b, double t) { return a + (b - a) * t; }

// 가장 짧은 쪽으로 도는 각 섞기
double lerp_angle(double a, double b, double t) {
  double d = std::fmod(b - a, 360.0);
  if (d > 180) d -= 360;
  if (d < -180) d += 360;
  return a + d * t;
}

// 정수 격자 해시 → 0..1. 32비트 정수 해시라 GPU 셰이더(particles.wgsl의 hash01)와 같은 값이다.
uint32_t hash_u32(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352du;
  x ^= x >> 15;
  x *= 0x846ca68bu;
  x ^= x >> 16;
  return x;
}

double hash01(int64_t x, int64_t y, int64_t z, uint32_t seed) {
  const uint32_t h = hash_u32(uint32_t(x) ^ hash_u32(uint32_t(y) ^ hash_u32(uint32_t(z) ^ hash_u32(seed))));
  return double(h) * (1.0 / 4294967296.0);
}

// 값 잡음 −1..1 (세 겹 부드럽게 섞기)
double value_noise(double x, double y, double z, uint32_t seed) {
  const double fx = std::floor(x), fy = std::floor(y), fz = std::floor(z);
  const int64_t ix = int64_t(fx), iy = int64_t(fy), iz = int64_t(fz);
  auto s = [](double t) { return t * t * (3 - 2 * t); };
  const double tx = s(x - fx), ty = s(y - fy), tz = s(z - fz);
  double c[2][2][2];
  for (int i = 0; i < 2; ++i)
    for (int j = 0; j < 2; ++j)
      for (int k = 0; k < 2; ++k) c[i][j][k] = hash01(ix + i, iy + j, iz + k, seed);
  const double x00 = lerp(c[0][0][0], c[1][0][0], tx), x10 = lerp(c[0][1][0], c[1][1][0], tx);
  const double x01 = lerp(c[0][0][1], c[1][0][1], tx), x11 = lerp(c[0][1][1], c[1][1][1], tx);
  return lerp(lerp(x00, x10, ty), lerp(x01, x11, ty), tz) * 2 - 1;
}

struct Preset {
  std::string_view name;
  WeatherState w;
};

WeatherState make(double cover, CloudType type, double precip, double temp, double humidity,
                  double fog, double wind, double gust, double lightning = 0, double dust = 0) {
  WeatherState w;
  w.cloud_cover = cover;
  w.cloud_type = type;
  w.precipitation = precip;
  w.temperature = temp;
  w.humidity = humidity;
  w.fog = fog;
  w.wind_speed = wind;
  w.gust = gust;
  w.lightning_rate = lightning;
  w.dust = dust;
  return w;
}

// 무엇이 내릴지는 기온이 정한다 (precip_kind auto): 비 12°C 위, 눈 -3°C 아래
const std::vector<Preset>& presets() {
  using C = CloudType;
  static const std::vector<Preset> p = {
      {"clear", make(0.05, C::Cumulus, 0, 22, 0.35, 0, 3, 0.2)},
      {"partly_cloudy", make(0.35, C::Cumulus, 0, 20, 0.45, 0, 4, 0.3)},
      {"overcast", make(0.9, C::Stratocumulus, 0, 15, 0.7, 0.05, 5, 0.3)},
      {"fog", make(0.7, C::Stratus, 0, 10, 0.95, 0.8, 1, 0.1)},
      {"drizzle", make(0.95, C::Stratus, 0.2, 12, 0.9, 0.2, 3, 0.2)},
      {"rain", make(0.95, C::Stratocumulus, 0.6, 14, 0.9, 0.15, 6, 0.4)},
      {"shower", make(0.7, C::Cumulonimbus, 0.8, 20, 0.8, 0.05, 7, 0.5)},
      {"thunderstorm", make(1.0, C::Cumulonimbus, 1.0, 22, 0.9, 0.1, 12, 0.7, 6)},
      {"snow", make(0.95, C::Stratus, 0.6, -3, 0.85, 0.15, 3, 0.2)},
      {"blizzard", make(1.0, C::Stratus, 1.0, -10, 0.8, 0.5, 18, 0.8)},
      {"sandstorm", make(0.2, C::Cirrus, 0, 32, 0.1, 0, 15, 0.7, 0, 0.9)},
  };
  return p;
}

}  // namespace

double snow_share(PrecipKind kind, double temperature) {
  switch (kind) {
    case PrecipKind::Rain: return 0;
    case PrecipKind::Sleet: return 0.5;
    case PrecipKind::Snow: return 1;
    case PrecipKind::Auto: break;
  }
  return std::clamp((2.0 - temperature) / 3.0, 0.0, 1.0);
}

std::string_view precip_name(double share) { return share < 0.1 ? "rain" : share > 0.9 ? "snow" : "sleet"; }

double julian_day(int year, int month, int day, double hour_utc) {
  // 날 수로 바꾸면 날짜 넘김과 음수 시각이 한 식으로 된다 (1970-01-01 0시 = JD 2440587.5)
  return 2440587.5 + double(days_from_civil(year, month, day)) + hour_utc / 24.0;
}

double local_sidereal_time(const TimeOfDay& t) {
  const double jd = julian_day(t.year, t.month, t.day, t.hour - t.utc_offset);
  const double T = (jd - 2451545.0) / 36525.0;
  const double gmst =
      wrap360(280.46061837 + 360.98564736629 * (jd - 2451545.0) + 0.000387933 * T * T - T * T * T / 38710000.0);
  return wrap360(gmst + t.longitude);
}

std::array<double, 9> equatorial_from_world(double lst_deg, double latitude_deg, double north_azimuth_deg) {
  // 적도 좌표로 본 천정 Z, 북 N, 동 E와 월드의 북·동·위를 짝짓는다: 적도 = N·(북·w) + E·(동·w) + Z·(위·w)
  const double th = lst_deg * kDeg, ph = latitude_deg * kDeg, na = north_azimuth_deg * kDeg;
  const double Z[3] = {std::cos(ph) * std::cos(th), std::cos(ph) * std::sin(th), std::sin(ph)};
  const double N[3] = {-std::sin(ph) * std::cos(th), -std::sin(ph) * std::sin(th), std::cos(ph)};
  const double E[3] = {-std::sin(th), std::cos(th), 0};
  const double north[3] = {std::sin(na), 0, std::cos(na)}, east[3] = {-std::cos(na), 0, std::sin(na)}, up[3] = {0, 1, 0};
  std::array<double, 9> r{};
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) r[size_t(i * 3 + j)] = N[i] * north[j] + E[i] * east[j] + Z[i] * up[j];
  return r;
}

double star_limiting_magnitude(double sun_elevation, double light_pollution, double moon_elevation, double moon_illumination) {
  auto ss = [](double a, double b, double x) {
    const double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
    return t * t * (3 - 2 * t);
  };
  double m = 6.5 - 3.5 * std::clamp(light_pollution, 0.0, 1.0);
  m -= 1.5 * std::clamp(moon_illumination, 0.0, 1.0) * ss(-2, 10, moon_elevation);
  m -= 5.0 * ss(-18, -6, sun_elevation);  // 천문 박명 → 시민 박명: 밝은 별만 남는다
  return m;
}

SkyBodies sky_bodies(const TimeOfDay& t) {
  SkyBodies b;
  b.julian_day = julian_day(t.year, t.month, t.day, t.hour - t.utc_offset);
  double sun_lambda = 0, moon_lambda = 0;
  const RaDec sun = sun_position(b.julian_day, sun_lambda);
  const RaDec moon = moon_position(b.julian_day, moon_lambda);
  const auto sh = horizon(sun, b.julian_day, t.latitude, t.longitude);
  const auto mh = horizon(moon, b.julian_day, t.latitude, t.longitude);
  b.sun_elevation = sh[0];
  b.sun_azimuth = wrap360(t.north_azimuth - sh[1]);
  b.moon_elevation = mh[0];
  b.moon_azimuth = wrap360(t.north_azimuth - mh[1]);
  const double elong = wrap360(moon_lambda - sun_lambda);
  b.moon_phase = elong / 360.0;
  b.moon_illumination = (1 - std::cos(elong * kDeg)) / 2;
  return b;
}

TimeOfDay advance(const TimeOfDay& t, double hours) {
  TimeOfDay r = t;
  const double total = t.hour + hours;
  const double days = std::floor(total / 24.0);
  r.hour = total - days * 24.0;
  if (r.hour >= 24.0) r.hour = 0;  // 부동소수 끝
  civil_from_days(days_from_civil(t.year, t.month, t.day) + int64_t(days), r.year, r.month, r.day);
  return r;
}

std::vector<std::string_view> weather_preset_names() {
  std::vector<std::string_view> out;
  for (const Preset& p : presets()) out.push_back(p.name);
  return out;
}

bool weather_preset(std::string_view name, WeatherState& out) {
  for (const Preset& p : presets())
    if (p.name == name) {
      out = p.w;
      return true;
    }
  return false;
}

WeatherState mix(const WeatherState& a, const WeatherState& b, double t) {
  t = std::clamp(t, 0.0, 1.0);
  WeatherState r;
  r.cloud_cover = lerp(a.cloud_cover, b.cloud_cover, t);
  r.cloud_type = t < 0.5 ? a.cloud_type : b.cloud_type;
  r.precipitation = lerp(a.precipitation, b.precipitation, t);
  r.precip_kind = t < 0.5 ? a.precip_kind : b.precip_kind;
  if (t <= 0 || t >= 1) {
    r.snow = t <= 0 ? a.snow : b.snow;
  } else if (const double pa = a.precipitation * (1 - t), pb = b.precipitation * t; pa + pb > 1e-9) {
    r.snow = (snow_share(a) * pa + snow_share(b) * pb) / (pa + pb);
  }
  r.wetness = lerp(a.wetness, b.wetness, t);
  r.puddles = lerp(a.puddles, b.puddles, t);
  r.snow_cover = lerp(a.snow_cover, b.snow_cover, t);
  r.temperature = lerp(a.temperature, b.temperature, t);
  r.humidity = lerp(a.humidity, b.humidity, t);
  r.fog = lerp(a.fog, b.fog, t);
  r.wind_direction = wrap360(lerp_angle(a.wind_direction, b.wind_direction, t));
  r.wind_speed = lerp(a.wind_speed, b.wind_speed, t);
  r.gust = lerp(a.gust, b.gust, t);
  r.lightning_rate = lerp(a.lightning_rate, b.lightning_rate, t);
  r.dust = lerp(a.dust, b.dust, t);
  return r;
}

void WeatherSim::change_to(const WeatherState& target, double secs) {
  to = target;
  if (secs <= 0) {
    const WeatherState keep = current;
    current = target;
    current.wetness = keep.wetness;
    current.puddles = keep.puddles;
    current.snow_cover = keep.snow_cover;
    from = current;
    progress = 1;
    seconds = 0;
    return;
  }
  from = current;
  progress = 0;
  seconds = secs;
}

void WeatherSim::step(double dt, double scene_hours, const Accumulation& acc) {
  if (progress < 1) {
    progress = seconds > 0 ? std::min(1.0, progress + std::max(0.0, dt) / seconds) : 1.0;
    const WeatherState keep = current;
    current = mix(from, to, progress);
    current.wetness = keep.wetness;
    current.puddles = keep.puddles;
    current.snow_cover = keep.snow_cover;
  }
  const double h = std::max(0.0, scene_hours);
  if (h <= 0) return;
  WeatherState& w = current;
  const double p = std::clamp(w.precipitation, 0.0, 1.0);
  const double snow = p * snow_share(w), rain = p - snow;
  // 마르는 빠르기: 따뜻하고 바람 불고 건조할수록 빠르다
  const double dry = (1 + std::max(0.0, w.temperature) / 20.0 + w.wind_speed / 10.0) * (1 - 0.5 * w.humidity);
  if (rain > 0.01)
    w.wetness += rain * acc.wet_per_hour * h;
  else
    w.wetness -= acc.dry_per_hour * dry * h;
  if (rain > 0.2)
    w.puddles += (rain - 0.2) / 0.8 * acc.puddle_per_hour * h;
  else
    w.puddles -= acc.puddle_dry_per_hour * dry * h;
  if (snow > 0.01 && w.temperature <= 1) w.snow_cover += snow * acc.snow_per_hour * h;
  if (w.temperature > 0 && w.snow_cover > 0) {
    const double melt = std::min(w.snow_cover, acc.melt_per_hour * (w.temperature / 10.0) * h);
    w.snow_cover -= melt;
    w.wetness += melt;  // 녹은 눈은 땅을 적신다
  }
  w.wetness = std::clamp(w.wetness, 0.0, 1.0);
  w.puddles = std::clamp(std::min(w.puddles, w.wetness), 0.0, 1.0);  // 웅덩이는 젖은 땅에만
  w.snow_cover = std::clamp(w.snow_cover, 0.0, 1.0);
}

std::array<double, 3> wind_at(const WeatherState& w, std::array<double, 3> p, double t, uint32_t seed) {
  const double az = w.wind_direction * kDeg;
  const double dx = std::sin(az), dz = std::cos(az);
  const double speed = std::max(0.0, w.wind_speed);
  // 바람을 따라 흘러가는 좌표: 돌풍 덩어리가 바람과 같이 움직인다
  const double along = p[0] * dx + p[2] * dz - speed * t;
  const double across = -p[0] * dz + p[2] * dx;
  constexpr double kScale = 1.0 / 30.0;  // 돌풍 덩어리 크기 30 m 남짓
  const double n1 = value_noise(along * kScale, across * kScale, p[1] * kScale, seed) * 0.65 +
                    value_noise(along * kScale * 2.3, across * kScale * 2.3, p[1] * kScale * 2.3, seed + 1) * 0.35;
  const double n2 = value_noise(along * kScale * 0.7 + 17.3, across * kScale * 0.7, t * 0.05, seed + 2);
  const double g = std::clamp(w.gust, 0.0, 1.0);
  const double s = speed * std::max(0.0, 1 + g * n1);
  const double turn = g * 0.35 * n2;  // 돌풍마다 방향이 조금 흔들린다 (라디안)
  const double c = std::cos(turn), sn = std::sin(turn);
  const double vx = dx * c + dz * sn, vz = -dx * sn + dz * c;
  return {vx * s, g * speed * 0.08 * n2, vz * s};
}

namespace {

constexpr double kLightningSlot = 2.0;  // 초. 시간을 칸으로 나누고 칸마다 번개가 많아야 하나

// k번째 칸의 번개 (없으면 거짓). 칸에 번개가 있을 확률 = rate/60 × 칸 길이, 시작 시각은 해시로
bool lightning_in_slot(int64_t k, double rate, uint32_t seed, LightningFlash& f) {
  if (hash01(k, 7, 3, seed) >= std::clamp(rate / 60.0 * kLightningSlot, 0.0, 1.0)) return false;
  f.intensity = 1;
  f.started = (double(k) + hash01(k, 11, 5, seed) * 0.8) * kLightningSlot;
  f.azimuth = hash01(k, 13, 9, seed) * 360.0;
  f.elevation = 15 + hash01(k, 17, 2, seed) * 45;
  f.distance = 800 + hash01(k, 19, 4, seed) * 6000;
  f.seed = seed;
  return true;
}

}  // namespace

void lightning_strikes(double t0, double t1, double rate, uint32_t seed, std::vector<LightningFlash>& out) {
  if (rate <= 0 || !(t1 > t0)) return;
  for (int64_t k = int64_t(std::floor(t0 / kLightningSlot)); k <= int64_t(std::floor(t1 / kLightningSlot)); ++k)
    if (LightningFlash f; lightning_in_slot(k, rate, seed, f) && f.started > t0 && f.started <= t1) out.push_back(f);
}

std::array<double, 3> lightning_direction(const LightningFlash& f) {
  const double az = f.azimuth * kDeg, el = f.elevation * kDeg;
  return {std::sin(az) * std::cos(el), std::sin(el), std::cos(az) * std::cos(el)};
}

double lightning_pulse(const LightningFlash& f, double t) {
  if (t < 0 || t > 0.6) return 0;
  const auto k = int64_t(std::floor(f.started / kLightningSlot));
  const double pulses[3][2] = {{0.0, 1.0}, {0.12 + 0.05 * hash01(k, 1, 1, f.seed), 0.7}, {0.3 + 0.08 * hash01(k, 2, 1, f.seed), 0.45}};
  double v = 0;
  for (const auto& pl : pulses)
    if (const double dt = t - pl[0]; dt >= 0) v = std::max(v, pl[1] * std::exp(-dt * 18.0));
  return std::clamp(v, 0.0, 1.0);
}

std::vector<BoltSegment> lightning_bolt(const LightningFlash& f, double cloud_base, int detail) {
  using P = std::array<double, 3>;
  detail = std::clamp(detail, 2, 8);
  const auto key = int64_t(std::llround(f.started * 1000));
  int64_t n = 0;
  auto rnd = [&] { return hash01(key, ++n, 23, f.seed) * 2 - 1; };  // -1..1
  const double top = std::max(300.0, cloud_base);
  const double flat = std::max(100.0, f.distance * std::cos(f.elevation * kDeg)), az = f.azimuth * kDeg;
  const P foot{std::sin(az) * flat, 0, std::cos(az) * flat};
  std::vector<BoltSegment> out;
  // 두 점 사이를 반씩 나누며 가운데를 길이에 비례해 민다
  auto path = [&](P a, P b, int levels, double rough) {
    std::vector<P> p{a, b};
    for (int l = 0; l < levels; ++l) {
      std::vector<P> q;
      q.reserve(p.size() * 2);
      for (size_t i = 0; i + 1 < p.size(); ++i) {
        const double len = std::hypot(p[i + 1][0] - p[i][0], p[i + 1][1] - p[i][1], p[i + 1][2] - p[i][2]) * rough;
        q.push_back(p[i]);
        q.push_back({(p[i][0] + p[i + 1][0]) / 2 + rnd() * len, (p[i][1] + p[i + 1][1]) / 2 + rnd() * len * 0.35,
                     (p[i][2] + p[i + 1][2]) / 2 + rnd() * len});
      }
      q.push_back(p.back());
      p = std::move(q);
    }
    return p;
  };
  // 줄을 토막으로: 밝기는 from에서 to로
  auto emit = [&](const std::vector<P>& p, double width, double from, double to) {
    const double m = double(p.size() - 1);
    for (size_t i = 0; i + 1 < p.size(); ++i) {
      BoltSegment s;
      for (size_t c = 0; c < 3; ++c) {
        s.a[c] = float(p[i][c]);
        s.b[c] = float(p[i + 1][c]);
      }
      s.width = float(width);
      s.brightness = float(from + (to - from) * double(i) / m);
      out.push_back(s);
    }
  };
  // 가지: 줄 위의 점에서 비스듬히 아래로 갈라져 나와 땅에 닿기 전에 사라진다
  auto branch = [&](auto&& self, const std::vector<P>& p, int levels, double reach, double width, double bright, int depth) -> void {
    const int count = depth == 0 ? 7 : 2;
    for (int i = 0; i < count; ++i) {
      const double at = 0.08 + 0.72 * (double(i) + 0.5 + 0.45 * rnd()) / count;
      const P& a = p[std::min(p.size() - 2, size_t(at * double(p.size() - 1)))];
      const double len = reach * (0.55 + 0.35 * rnd()) * (1 - 0.4 * at), side = (rnd() + 1) * kDeg * 180;
      const double down = std::min(a[1] * 0.85, len * (0.75 + 0.2 * rnd()));
      const P b{a[0] + std::sin(side) * len * 0.75, a[1] - down, a[2] + std::cos(side) * len * 0.75};
      const std::vector<P> q = path(a, b, levels, 0.16);
      emit(q, width, bright, bright * 0.15);
      if (depth == 0) self(self, q, std::max(2, levels - 1), len * 0.45, width * 0.6, bright * 0.55, 1);
    }
  };
  const P sky{foot[0] + rnd() * top * 0.25, top, foot[2] + rnd() * top * 0.25};
  const std::vector<P> trunk = path(sky, foot, detail, 0.13);
  emit(trunk, 1, 1, 1);
  if (detail > 4) branch(branch, trunk, detail - 3, top * 0.42, 0.5, 0.45, 0);
  return out;
}

LightningFlash lightning_flash(double seconds, double rate, uint32_t seed) {
  LightningFlash f;
  if (rate <= 0) return f;
  const int64_t k0 = int64_t(std::floor(seconds / kLightningSlot));
  for (int64_t k = k0; k >= k0 - 1; --k) {  // 앞 칸에서 시작한 번개가 아직 깜박일 수 있다
    LightningFlash s;
    if (!lightning_in_slot(k, rate, seed, s)) continue;
    const double v = lightning_pulse(s, seconds - s.started);
    if (v > f.intensity) {
      f = s;
      f.intensity = std::clamp(v, 0.0, 1.0);
    }
  }
  return f;
}

RenderSettings apply_environment(const RenderSettings& look, const EnvironmentSettings& env, const TimeOfDay& now,
                                 const WeatherState& w) {
  RenderSettings r = look;
  r.air_temperature = env.weather ? w.temperature : env.state.temperature;  // 그리기 설정에서 직접 켠 비도 같은 기온을 따른다
  if (env.clock) {
    const SkyBodies b = sky_bodies(now);
    r.sun_elevation = std::clamp(b.sun_elevation, -90.0, 90.0);
    r.sun_azimuth = b.sun_azimuth;
    if (env.auto_street_lights && b.sun_elevation < 2) r.street_lights = true;
    // 밤하늘 (자연현상 8단계): 별이 항성시로 돌고, 달은 진짜 자리·위상
    r.sky_lst = local_sidereal_time(now);
    r.sky_day = b.julian_day;
    r.sky_latitude = now.latitude;
    r.sky_north = now.north_azimuth;
    r.moon_real = true;
    r.moon_elevation = b.moon_elevation;
    r.moon_azimuth = b.moon_azimuth;
    r.moon_phase = b.moon_phase;
  }
  if (env.weather) {
    const double cover = std::clamp(w.cloud_cover, 0.0, 1.0);
    const double p = std::clamp(w.precipitation, 0.0, 1.0);
    r.clouds = cover > 0.01;
    r.cloud_cover = cover;
    r.cloud_density = std::clamp(0.55 + 0.25 * cover + 0.2 * p, 0.0, 1.0);
    r.cloud_speed = std::clamp(w.wind_speed * 2.0, 0.0, 200.0);  // 구름 높이의 바람은 땅보다 빠르다
    // 구름 종류마다 높이·두께·덩어리 크기 (볼륨 구름, 자연현상 3단계)
    struct Layer {
      double bottom, thickness, scale, detail;
    };
    static constexpr Layer kLayers[] = {
        {1200, 1500, 2.0, 0.35},  // 적운
        {900, 700, 3.0, 0.3},     // 층적운
        {500, 450, 5.0, 0.15},    // 층운
        {900, 7000, 4.0, 0.3},    // 적란운
        {3500, 600, 1.2, 0.45},   // 고적운
        {8000, 400, 6.0, 0.6},    // 권운
    };
    const Layer& L = kLayers[std::clamp(int(w.cloud_type), 0, 5)];
    r.cloud_type = int(w.cloud_type);
    r.cloud_height = L.bottom;
    r.cloud_thickness = L.thickness;
    r.cloud_scale = L.scale;
    r.cloud_detail = L.detail;
    r.cloud_wind = w.wind_direction;
    // 젖음·웅덩이·내리는 것 (자연현상 5단계): 손 값보다 큰 쪽
    r.surface_wetness = std::max(look.surface_wetness, std::clamp(w.wetness, 0.0, 1.0));
    r.puddles = std::max(look.puddles, std::clamp(w.puddles, 0.0, 1.0));
    r.snow_cover = std::max(look.snow_cover, std::clamp(w.snow_cover, 0.0, 1.0));
    // 무지개 (자연현상 8단계): 비가 오고 하늘이 아주 덮이지 않았고 해가 낮게(42도 아래) 떠 있을 때
    {
      auto ss = [](double a, double b, double x) {
        const double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
        return t * t * (3 - 2 * t);
      };
      const double e = r.sun_elevation;
      const double rb = ss(0.05, 0.3, p) * std::clamp(1 - 2 * snow_share(w), 0.0, 1.0) * (1 - ss(0.6, 0.92, cover)) *
                        ss(0, 4, e) * (1 - ss(36, 42, e));
      r.rainbow = std::max(look.rainbow, rb);
    }
    if (p > look.rain) {
      r.rain = p;
      r.precip_kind = int(w.precip_kind);
      r.precip_snow = w.snow;
    }
    // 비·눈·안개·먼지는 땅 가까운 공기를 뿌옇게 한다 (1/km). 거의 다 높이 안개로 넣어 위를 보면 구름이 보이게 한다:
    // 안개는 얇게(150 m), 먼지는 300 m, 비·눈은 구름 밑까지(800 m) 옅어진다. 거리 안개는 조금만
    const double snowy = std::min(1.0, 2 * snow_share(w));
    const double h_fog = w.fog * 40, h_rain = p * (2.5 + 4.0 * snowy), h_dust = w.dust * 30;
    const double extra_height = h_fog + h_rain + h_dust;
    const double extra_distance = w.fog * 0.6 + p * 0.3 * (1 + snowy) + w.dust * 1.5;
    if (extra_distance + extra_height > 1e-4) {
      const double falloff = (h_fog * 150 + h_rain * 800 + h_dust * 300) / std::max(1e-9, extra_height);
      if (!r.fog) {
        r.fog = true;
        r.fog_distance_density = 0;
        r.fog_height_density = 0;
        r.fog_height_falloff = falloff;
      } else {
        // 장면 안개와 섞는다 (짙은 쪽의 두께를 따른다)
        const double base = r.fog_height_density;
        r.fog_height_falloff = (base * r.fog_height_falloff + extra_height * falloff) / std::max(1e-9, base + extra_height);
      }
      r.fog_distance_density += extra_distance;
      r.fog_height_density += extra_height;
      if (w.dust > 0.01) {
        const double k = std::clamp(w.dust, 0.0, 1.0);
        const std::array<double, 3> sand{0.8, 0.65, 0.45};
        for (size_t i = 0; i < 3; ++i) r.fog_color[i] = lerp(r.fog_color[i], sand[i], k);
      }
    }
    // 흐릴수록 해 직사광이 줄고, 하늘빛도 조금 준다 (볼륨 구름 단계에서 구름 그림자·환경광이 대신한다)
    r.sun_intensity *= std::clamp(1 - 0.88 * cover * cover * cover - 0.1 * p, 0.06, 1.0);
    r.env_intensity *= std::clamp(1 - 0.35 * cover * cover - 0.1 * p, 0.5, 1.0);
  }
  return r;
}

double snow_share(const RenderSettings& s) {
  return s.precip_snow >= 0 ? s.precip_snow : snow_share(PrecipKind(std::clamp(s.precip_kind, 0, 3)), s.air_temperature);
}

}  // namespace prism::gfx
