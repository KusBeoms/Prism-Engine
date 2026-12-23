// 물 (자연현상 7단계): 미리 설정과 Gerstner 파도 식. 셰이더 shaders/water.wgsl의 water_disp와 한 줄씩 같다.
#include "prism/gfx/water.hpp"

#include <algorithm>
#include <cmath>

namespace prism::gfx {
namespace {

constexpr double kPi = 3.14159265358979323846;

struct Preset {
  std::string_view name;
  WaterParams p;
};

const std::array<Preset, 4>& presets() {
  static const std::array<Preset, 4> list = [] {
    std::array<Preset, 4> a{};
    a[0].name = "ocean";
    a[0].p.kind = WaterKind::Ocean;
    a[0].p.color = {0.015, 0.09, 0.16};
    a[0].p.clarity = 14;
    a[0].p.waves = 1;
    a[0].p.choppiness = 0.7;
    a[0].p.foam = 0.6;
    a[1].name = "lake";
    a[1].p.kind = WaterKind::Lake;
    a[1].p.color = {0.04, 0.16, 0.14};
    a[1].p.clarity = 6;
    a[1].p.waves = 1;
    a[1].p.choppiness = 0.4;
    a[1].p.foam = 0.25;
    a[2].name = "river";
    a[2].p.kind = WaterKind::River;
    a[2].p.color = {0.12, 0.13, 0.08};
    a[2].p.clarity = 1.5;
    a[2].p.waves = 1;
    a[2].p.choppiness = 0.3;
    a[2].p.foam = 0.35;
    a[2].p.flow_speed = 1.5;
    a[2].p.roughness = 0.06;
    a[3].name = "waterfall";
    a[3].p.kind = WaterKind::Waterfall;
    a[3].p.color = {0.5, 0.58, 0.6};
    a[3].p.clarity = 0.6;
    a[3].p.waves = 0;
    a[3].p.choppiness = 0;
    a[3].p.foam = 1;
    a[3].p.flow_speed = 6;
    a[3].p.roughness = 0.12;
    return a;
  }();
  return list;
}

uint32_t hash32(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352du;
  x ^= x >> 15;
  x *= 0x846ca68bu;
  x ^= x >> 16;
  return x;
}
double hash01(uint32_t x) { return double(hash32(x)) / 4294967296.0; }

}  // namespace

bool water_preset(std::string_view name, WaterParams& out) {
  for (const Preset& p : presets())
    if (p.name == name) {
      out = p.p;
      return true;
    }
  return false;
}

std::span<const std::string_view> water_preset_names() {
  static const std::array<std::string_view, 4> names = [] {
    std::array<std::string_view, 4> n{};
    for (size_t i = 0; i < presets().size(); ++i) n[i] = presets()[i].name;
    return n;
  }();
  return names;
}

WaterWaves water_waves(const WaterParams& p, double wind_speed, double wind_direction_deg, uint32_t seed) {
  WaterWaves out;
  const double u = std::clamp(wind_speed, 0.0, 40.0);
  // 바람이 만드는 유의 파고 (Pierson-Moskowitz 어림 0.21 U²/g)와 가장 센 파장 (2π U² / g / 0.77²)
  double hs = 0.21 * u * u / kWaterGravity;
  double peak = std::max(2.0 * kPi * u * u / kWaterGravity / (0.77 * 0.77), 1.0);
  double lo = 1.2, hi = 160;  // 파장 범위 (m)
  switch (p.kind) {
    case WaterKind::Ocean: hs = std::max(hs, 0.08); break;
    case WaterKind::Lake:  // 바람이 닿는 거리가 짧아 짧은 파도만 작게
      hs = std::min(hs * 0.12, 0.35) + 0.01;
      peak = std::min(peak, 4.0);
      hi = 12;
      break;
    case WaterKind::River:
      hs = std::min(hs * 0.04, 0.08) + 0.005;
      peak = std::min(peak, 2.0);
      hi = 4;
      break;
    case WaterKind::Waterfall: hs = 0; break;
  }
  hs *= std::max(0.0, p.waves);
  const double wind_az = wind_direction_deg * kPi / 180;
  // 꼭대기 뾰족함은 바람이 셀수록 (잔잔한 날 파도는 둥글다)
  const double choppy = std::clamp(p.choppiness, 0.0, 1.0) * std::clamp(u / 8.0, 0.15, 1.0);
  double weights[kWaterWaves];
  double total = 0;
  for (int i = 0; i < kWaterWaves; ++i) {
    WaterWave& w = out.w[size_t(i)];
    // 파장: lo..hi를 로그로 고르게 (씨앗으로 조금 흔듦), 방향: 바람 쪽 둘레로 퍼짐 (짧은 파도일수록 넓게)
    const double f = (double(i) + 0.3 + 0.4 * hash01(seed * 977u + uint32_t(i) * 13u)) / double(kWaterWaves);
    const double lambda = lo * std::pow(hi / lo, f);
    const double spread = (0.35 + 0.9 * (1.0 - f)) * (hash01(seed * 331u + uint32_t(i) * 7u + 1u) * 2 - 1);
    const double az = wind_az + spread;
    w.dir_x = std::sin(az);
    w.dir_z = std::cos(az);
    w.k = 2 * kPi / lambda;
    w.omega = std::sqrt(kWaterGravity * w.k);
    w.phase0 = 2 * kPi * hash01(seed * 131u + uint32_t(i) * 29u + 3u);
    // 높이 무게: 가장 센 파장 둘레 로그 정규 분포 × 바람 쪽일수록 큼
    const double d = std::log(lambda / peak);
    const double c = std::cos(spread);
    weights[i] = std::exp(-d * d / (2 * 0.55 * 0.55)) * (0.15 + 0.85 * c * c);
    total += weights[i];
  }
  double sum2 = 0;
  for (int i = 0; i < kWaterWaves; ++i) {
    WaterWave& w = out.w[size_t(i)];
    // 유의 파고 Hs = 4·√(Σ a²/2)를 맞추도록 무게의 제곱근으로 나눈다
    w.amp = total > 0 ? hs / 4.0 * std::sqrt(2.0 * weights[i] / total) : 0.0;
    sum2 += w.amp * w.amp;
    // 가로 밀림: 꼭대기가 겹쳐 고리가 생기지 않게 q·k·amp ≤ 1/N
    w.q = w.amp > 0 ? choppy / (w.k * w.amp * kWaterWaves) : 0.0;
  }
  out.significant_height = 4.0 * std::sqrt(sum2 / 2.0);
  return out;
}

std::array<double, 3> water_displacement(const WaterWaves& waves, double x0, double z0, double t) {
  std::array<double, 3> d{0, 0, 0};
  for (const WaterWave& w : waves.w) {
    if (w.amp <= 0) continue;
    const double th = w.k * (w.dir_x * x0 + w.dir_z * z0) - w.omega * t + w.phase0;
    const double c = std::cos(th), s = std::sin(th);
    d[0] += w.q * w.amp * w.dir_x * c;
    d[2] += w.q * w.amp * w.dir_z * c;
    d[1] += w.amp * s;
  }
  return d;
}

double water_height(const WaterWaves& waves, double x, double z, double t) {
  // 고정점 되풀이: x0 = x − 가로 밀림(x0). q·k·amp 합이 1보다 작아 수렴한다
  double x0 = x, z0 = z;
  for (int i = 0; i < 8; ++i) {
    const std::array<double, 3> d = water_displacement(waves, x0, z0, t);
    x0 = x - d[0];
    z0 = z - d[2];
  }
  return water_displacement(waves, x0, z0, t)[1];
}

double water_phase(const WaterWave& w, double ox, double oz, double t) {
  const double th = w.k * (w.dir_x * ox + w.dir_z * oz) - w.omega * t + w.phase0;
  const double two_pi = 2 * kPi;
  return th - two_pi * std::floor(th / two_pi);
}

std::shared_ptr<const WaterStrip> water_strip(std::span<const std::array<double, 3>> points, double width, bool closed) {
  // 겹친 점을 빼고 길이를 잰다
  std::vector<std::array<double, 3>> pts;
  std::vector<double> at;
  auto dist = [](const std::array<double, 3>& a, const std::array<double, 3>& b) {
    return std::hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]);
  };
  for (const auto& p : points) {
    const double d = pts.empty() ? 0 : dist(pts.back(), p);
    if (!pts.empty() && d < 1e-6) continue;
    at.push_back(pts.empty() ? 0 : at.back() + d);
    pts.push_back(p);
  }
  if (pts.size() < 2) return nullptr;
  auto s = std::make_shared<WaterStrip>();
  s->width = std::max(0.01, width);
  s->length = at.back();
  s->closed = closed && dist(pts.front(), pts.back()) < 1e-3;
  const double step = std::max(0.75, s->width / 16);
  const int n = std::clamp(int(std::ceil(s->length / step)), 1, kWaterStripRows);
  s->rows.resize(size_t(n) + 1);
  size_t seg = 0;
  for (int i = 0; i <= n; ++i) {
    WaterStripRow& r = s->rows[size_t(i)];
    r.along = s->length * i / n;
    while (seg + 2 < pts.size() && at[seg + 1] <= r.along) ++seg;
    const double t = std::clamp((r.along - at[seg]) / (at[seg + 1] - at[seg]), 0.0, 1.0);
    for (size_t k = 0; k < 3; ++k) r.p[k] = pts[seg][k] + (pts[seg + 1][k] - pts[seg][k]) * t;
  }
  std::array<double, 2> right{1, 0};
  s->lo = {s->rows[0].p[0], s->rows[0].p[2]};
  s->hi = s->lo;
  for (int i = 0; i <= n; ++i) {
    // 앞뒤 줄의 차이로 흐르는 쪽을 잰다 (꺾인 곳에서도 폭이 끊기지 않는다)
    const int a = i > 0 ? i - 1 : s->closed ? n - 1 : 0, b = i < n ? i + 1 : s->closed ? 1 : n;
    const auto &p = s->rows[size_t(a)].p, &q = s->rows[size_t(b)].p;
    WaterStripRow& r = s->rows[size_t(i)];
    const double dx = q[0] - p[0], dy = q[1] - p[1], dz = q[2] - p[2];
    const double h = std::hypot(dx, dz), l = std::hypot(h, dy);
    if (h > 1e-9) right = {-dz / h, dx / h};  // 흐름 × 위
    if (l > 1e-9) r.flow = {dx / l, dy / l, dz / l};
    r.right = right;
    s->lo = {std::min(s->lo[0], r.p[0]), std::min(s->lo[1], r.p[2])};
    s->hi = {std::max(s->hi[0], r.p[0]), std::max(s->hi[1], r.p[2])};
  }
  // 급하게 꺾인 바깥쪽: 옆 줄과 15도 넘게 벌어지면 사이에 부채꼴 줄을 넣어 둥글게 잇는다
  const double half = s->width / 2, gap = s->length / n;
  std::vector<WaterStripRow> rows;
  rows.reserve(s->rows.size() + 16);
  for (size_t i = 0; i < s->rows.size(); ++i) {
    const WaterStripRow& r = s->rows[i];
    if (i) {
      const WaterStripRow q = rows.back();
      const double turn = std::atan2(q.right[0] * r.right[1] - q.right[1] * r.right[0], q.right[0] * r.right[0] + q.right[1] * r.right[1]);
      const int k = int(std::abs(turn) / (15 * kPi / 180));
      for (int j = 1; j <= k; ++j) {
        const double t = double(j) / (k + 1), c = std::cos(turn * t), z = std::sin(turn * t);
        WaterStripRow m = q;
        for (size_t d = 0; d < 3; ++d) m.p[d] += (r.p[d] - q.p[d]) * t;
        m.right = {q.right[0] * c - q.right[1] * z, q.right[0] * z + q.right[1] * c};
        const double fy = q.flow[1] + (r.flow[1] - q.flow[1]) * t, h = std::sqrt(std::max(0.0, 1 - fy * fy));
        m.flow = {m.right[1] * h, fy, -m.right[0] * h};
        m.along = q.along + (r.along - q.along) * t;
        rows.push_back(m);
      }
    }
    rows.push_back(r);
  }
  s->rows = std::move(rows);
  // 안쪽: 가운데 선의 다른 자리가 더 가까워지는 데(중심축)까지만 뻗는다. 그 너머는 그 자리의 줄이 덮는다
  for (WaterStripRow& r : s->rows) r.left = r.reach = half;
  const size_t last = s->rows.size() - 1;
  const double window = std::min(half * 16 + gap, s->closed ? s->length / 2 : s->length);
  auto limit = [&](WaterStripRow& a, const WaterStripRow& b, bool order) {  // order: b가 a보다 아래쪽(하류)
    const double dx = b.p[0] - a.p[0], dz = b.p[2] - a.p[2], side = dx * a.right[0] + dz * a.right[1];
    if (std::abs(side) < 1e-9) return;
    // 꺾인 바깥쪽은 자르지 않는다 (모서리 옆 줄의 기운 방향 때문에 잘못 걸린다). 거의 마주 보는 줄은 늘 안쪽이다
    const double cross = a.right[0] * b.right[1] - a.right[1] * b.right[0], dot = a.right[0] * b.right[0] + a.right[1] * b.right[1];
    if (dot > -0.9 && side * cross * (order ? 1 : -1) <= 0) return;
    double& reach = side > 0 ? a.reach : a.left;
    reach = std::min(reach, (dx * dx + dz * dz) / (2 * std::abs(side)));
  };
  for (size_t i = 0; i <= last; ++i)
    for (size_t j = i + 1;; ++j) {
      if (j > last && (!s->closed || j - last >= i)) break;
      WaterStripRow &a = s->rows[i], &b = s->rows[j > last ? j - last : j];
      if (b.along + (j > last ? s->length : 0.0) - a.along > window) break;
      limit(a, b, true);
      limit(b, a, false);
    }
  for (size_t k = 0; k < 2; ++k) {
    s->lo[k] -= s->width / 2;
    s->hi[k] += s->width / 2;
  }
  return s;
}

size_t water_strip_indices(int r0, int r1, int nx, int skip, std::vector<uint32_t>& out) {
  const size_t before = out.size();
  // 줄 r의 k번째로 쓰는 정점의 칸 (끝 줄은 모두, 안쪽 줄은 skip마다 하나와 마지막)
  auto step_of = [&](int r) { return r == r0 || r == r1 ? 1 : skip; };
  auto next = [&](int c, int step) { return std::min(nx, c + step); };
  for (int r = r0; r < r1;) {
    const int q = std::min(r1, r + skip);
    const uint32_t a = uint32_t(r) * uint32_t(nx + 1), b = uint32_t(q) * uint32_t(nx + 1);
    const int sa = step_of(r), sb = step_of(q);
    int i = 0, j = 0;
    while (i < nx || j < nx) {
      // 다음 정점이 더 가까운 쪽을 먼저 나아간다
      const int ni = next(i, sa), nj = next(j, sb);
      if (j == nx || (i < nx && ni <= nj)) {
        out.insert(out.end(), {a + uint32_t(i), a + uint32_t(ni), b + uint32_t(j)});
        i = ni;
      } else {
        out.insert(out.end(), {b + uint32_t(j), a + uint32_t(i), b + uint32_t(nj)});
        j = nj;
      }
    }
    r = q;
  }
  return out.size() - before;
}

std::optional<double> water_strip_at(const WaterStrip& s, double x, double z) {
  if (x < s.lo[0] || x > s.hi[0] || z < s.lo[1] || z > s.hi[1]) return std::nullopt;
  double best = s.width * s.width / 4 + 1e-9;
  std::optional<double> level;
  const size_t n = s.rows.size() - 1;
  const double gap = s.length / double(n), half = s.width / 2;
  for (size_t i = 0; i < n; ++i) {
    const auto &a = s.rows[i].p, &b = s.rows[i + 1].p;
    const double ux = b[0] - a[0], uz = b[2] - a[2], uu = ux * ux + uz * uz;
    if (uu < 1e-18) continue;
    double t = ((x - a[0]) * ux + (z - a[2]) * uz) / uu;
    const bool past_end = !s.closed && ((i == 0 && t < 0) || (i + 1 == n && t > 1));  // 양 끝은 곧게 자른다
    t = std::clamp(t, 0.0, 1.0);
    const double dx = x - a[0] - ux * t, dz = z - a[2] - uz * t, d = dx * dx + dz * dz;
    if (d >= best) {
      // 멀면 띠에 닿을 수 없는 줄을 건너뛴다 (가운데 선은 한 줄에 gap보다 멀리 가지 않는다)
      if (const double far = std::sqrt(d) - half; far > 2 * gap) i += size_t(far / gap) - 1;
      continue;
    }
    best = d;
    level = past_end ? std::nullopt : std::optional<double>(a[1] + (b[1] - a[1]) * t);
  }
  return level;
}

double water_slope(const WaterWaves& waves) {
  double sum = 0;
  for (const WaterWave& w : waves.w) sum += 0.5 * w.k * w.k * w.amp * w.amp;
  return std::sqrt(sum);
}

}  // namespace prism::gfx
