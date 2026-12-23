#include "prism/gfx/stars.hpp"

#include <algorithm>
#include <cmath>

namespace prism::gfx {
namespace {

constexpr double kDeg = 3.14159265358979323846 / 180;

constexpr CatalogStar kStars[] = {
#include "star_catalog.inc"
};

// 궤도 요소와 100년마다의 변화: 긴반지름(천문단위), 이심률, 기울기, 평균 황경, 근일점 황경, 승교점 황경 (도)
// 출처: E. M. Standish, "Keplerian Elements for Approximate Positions of the Major Planets", 표 1 (1800~2050년)
// https://ssd.jpl.nasa.gov/planets/approx_pos.html
struct Orbit {
  double at[6], rate[6];
};
constexpr Orbit kEarth = {{1.00000261, 0.01671123, -0.00001531, 100.46457166, 102.93768193, 0.0},
                          {0.00000562, -0.00004392, -0.01294668, 35999.37244981, 0.32327364, 0.0}};
constexpr Orbit kOrbits[kPlanetCount] = {
    {{0.38709927, 0.20563593, 7.00497902, 252.25032350, 77.45779628, 48.33076593},
     {0.00000037, 0.00001906, -0.00594749, 149472.67411175, 0.16047689, -0.12534081}},
    {{0.72333566, 0.00677672, 3.39467605, 181.97909950, 131.60246718, 76.67984255},
     {0.00000390, -0.00004107, -0.00078890, 58517.81538729, 0.00268329, -0.27769418}},
    {{1.52371034, 0.09339410, 1.84969142, -4.55343205, -23.94362959, 49.55953891},
     {0.00001847, 0.00007882, -0.00813131, 19140.30268499, 0.44441088, -0.29257343}},
    {{5.20288700, 0.04838624, 1.30439695, 34.39644051, 14.72847983, 100.47390909},
     {-0.00011607, -0.00013253, -0.00183714, 3034.74612775, 0.21252668, 0.20469106}},
    {{9.53667594, 0.05386179, 2.48599187, 49.95424423, 92.59887831, 113.66242448},
     {-0.00125060, -0.00050991, 0.00193609, 1222.49362201, -0.41897216, -0.28867794}},
    {{19.18916464, 0.04725744, 0.77263783, 313.23810451, 170.95427630, 74.01692503},
     {-0.00196176, -0.00004397, -0.00242939, 428.48202785, 0.40805281, 0.04240589}},
};

using D3 = std::array<double, 3>;
double dot(const D3& a, const D3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// 해를 도는 자리 (J2000 황도, 천문단위)
D3 heliocentric(const Orbit& o, double centuries) {
  double e[6];
  for (int i = 0; i < 6; ++i) e[i] = o.at[i] + o.rate[i] * centuries;
  const double w = (e[4] - e[5]) * kDeg, node = e[5] * kDeg, inc = e[2] * kDeg;
  const double M = std::remainder(e[3] - e[4], 360.0) * kDeg;
  double E = M + e[1] * std::sin(M);
  for (int i = 0; i < 12; ++i) E -= (E - e[1] * std::sin(E) - M) / (1 - e[1] * std::cos(E));
  const double x = e[0] * (std::cos(E) - e[1]), y = e[0] * std::sqrt(1 - e[1] * e[1]) * std::sin(E);
  const double cw = std::cos(w), sw = std::sin(w), cn = std::cos(node), sn = std::sin(node), ci = std::cos(inc), si = std::sin(inc);
  return {(cw * cn - sw * sn * ci) * x + (-sw * cn - cw * sn * ci) * y,
          (cw * sn + sw * cn * ci) * x + (-sw * sn + cw * cn * ci) * y, sw * si * x + cw * si * y};
}

}  // namespace

std::span<const CatalogStar> star_catalog() { return kStars; }

uint32_t stars_brighter_than(double limit) {
  const auto* end = std::partition_point(std::begin(kStars), std::end(kStars), [limit](const CatalogStar& s) { return s.mag < limit * 100; });
  return uint32_t(end - std::begin(kStars));
}

std::array<Planet, kPlanetCount> planets(double jd) {
  std::array<Planet, kPlanetCount> out{};
  static constexpr std::string_view kNames[] = {"mercury", "venus", "mars", "jupiter", "saturn", "uranus"};
  static constexpr std::string_view kTitles[] = {"수성", "금성", "화성", "목성", "토성", "천왕성"};
  static constexpr double kBv[] = {0.93, 0.82, 1.36, 0.83, 1.04, 0.56};
  const double T = (jd - 2451545.0) / 36525.0;
  const D3 earth = heliocentric(kEarth, T);
  const double re = std::sqrt(dot(earth, earth)), eps = 23.43928 * kDeg;
  for (size_t i = 0; i < kPlanetCount; ++i) {
    D3 p{}, g{};
    double delta = 0;
    for (int k = 0; k < 2; ++k) {  // 둘째 번에는 빛이 오는 시간만큼 앞의 자리
      p = heliocentric(kOrbits[i], T - delta * 0.0057755183 / 36525.0);
      for (size_t c = 0; c < 3; ++c) g[c] = p[c] - earth[c];
      delta = std::sqrt(dot(g, g));
    }
    const double r = std::sqrt(dot(p, p));
    // 위상각: 행성에서 본 해와 지구 사이 (도)
    const double a = std::acos(std::clamp((r * r + delta * delta - re * re) / (2 * r * delta), -1.0, 1.0)) / kDeg;
    // 겉보기 등급 (천문연감이 예전에 쓰던 위상각 다항식. 토성 고리는 셈하지 않는다)
    double m = 0;
    switch (i) {
      case 0: m = -0.42 + a * (0.0380 + a * (-0.000273 + a * 0.000002)); break;
      case 1: m = -4.40 + a * (0.0009 + a * (0.000239 - a * 0.00000065)); break;
      case 2: m = -1.52 + 0.016 * a; break;
      case 3: m = -9.40 + 0.005 * a; break;
      case 4: m = -8.88; break;
      default: m = -7.19; break;
    }
    Planet& q = out[i];
    q.name = kNames[i];
    q.title = kTitles[i];
    q.bv = kBv[i];
    q.magnitude = m + 5 * std::log10(r * delta);
    q.distance = delta;
    q.elongation = std::acos(std::clamp(-dot(g, earth) / (delta * re), -1.0, 1.0)) / kDeg;
    q.dir = {g[0] / delta, (g[1] * std::cos(eps) - g[2] * std::sin(eps)) / delta, (g[1] * std::sin(eps) + g[2] * std::cos(eps)) / delta};
  }
  return out;
}

std::array<double, 9> precession(double jd) {
  const double T = (jd - 2451545.0) / 36525.0, as = kDeg / 3600;
  const double zeta = (2306.2181 + (0.30188 + 0.017998 * T) * T) * T * as, z = (2306.2181 + (1.09468 + 0.018203 * T) * T) * T * as;
  const double th = (2004.3109 - (0.42665 + 0.041833 * T) * T) * T * as;
  const double ca = std::cos(zeta), sa = std::sin(zeta), cz = std::cos(z), sz = std::sin(z), ct = std::cos(th), st = std::sin(th);
  return {ca * ct * cz - sa * sz, -sa * ct * cz - ca * sz, -st * cz,
          ca * ct * sz + sa * cz, -sa * ct * sz + ca * cz, -st * sz,
          ca * st,                -sa * st,                ct};
}

std::array<double, 2> horizon_position(const D3& d, const TimeOfDay& t) {
  const auto P = precession(julian_day(t.year, t.month, t.day, t.hour - t.utc_offset));
  const auto R = equatorial_from_world(local_sidereal_time(t), t.latitude, t.north_azimuth);
  D3 e{}, w{};
  for (size_t i = 0; i < 3; ++i) e[i] = P[i * 3] * d[0] + P[i * 3 + 1] * d[1] + P[i * 3 + 2] * d[2];
  for (size_t i = 0; i < 3; ++i) w[i] = R[i] * e[0] + R[i + 3] * e[1] + R[i + 6] * e[2];
  const double az = std::atan2(w[0], w[2]) / kDeg;
  return {std::asin(std::clamp(w[1], -1.0, 1.0)) / kDeg, az < 0 ? az + 360 : az};
}

}  // namespace prism::gfx
