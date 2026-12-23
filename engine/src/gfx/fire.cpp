#include "prism/gfx/fire.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace prism::gfx {
namespace {

double hash01(uint64_t x) {
  x ^= x >> 33;
  x *= 0xff51afd7ed558ccdull;
  x ^= x >> 33;
  x *= 0xc4ceb9fe1a85ec53ull;
  x ^= x >> 33;
  return double(x >> 11) / 9007199254740992.0;
}

}  // namespace

void FireGrid::reset(int nx, int nz) {
  nx_ = std::max(0, nx);
  nz_ = std::max(0, nz);
  state_.assign(size_t(nx_) * size_t(nz_), kFuel);
  timer_.assign(state_.size(), 0.0f);
  steps_ = 0;
}

bool FireGrid::ignite(int x, int z) {
  if (x < 0 || z < 0 || x >= nx_ || z >= nz_) return false;
  uint8_t& s = state_[size_t(z * nx_ + x)];
  if (s != kFuel) return false;
  s = kBurning;
  timer_[size_t(z * nx_ + x)] = 0;
  return true;
}

void FireGrid::extinguish() {
  for (size_t i = 0; i < state_.size(); ++i)
    if (state_[i] == kBurning) state_[i] = kFuel;
}

int FireGrid::count(uint8_t s) const { return int(std::count(state_.begin(), state_.end(), s)); }

FireStep FireGrid::step(double dt, const FireParams& p, double wind_x, double wind_z, double wetness, double rain,
                        uint32_t seed) {
  FireStep out;
  ++steps_;
  if (state_.empty() || dt <= 0) {
    out.burning = count(kBurning);
    out.burnt = count(kBurnt);
    return out;
  }
  const double wet = std::clamp(wetness, 0.0, 1.0), rn = std::clamp(rain, 0.0, 1.0);
  const double ws = std::hypot(wind_x, wind_z);
  const double wdx = ws > 1e-9 ? wind_x / ws : 0, wdz = ws > 1e-9 ? wind_z / ws : 0;
  // 비: 세기 1이면 타는 칸이 1초에 30% 남짓 꺼진다. 젖으면 잘 옮지 않는다
  const double put_out = 1 - std::exp(-dt * 0.35 * rn * rn * 4);
  const double dry = (1 - wet) * (1 - wet);
  std::vector<int> catch_fire;
  for (int z = 0; z < nz_; ++z)
    for (int x = 0; x < nx_; ++x) {
      const size_t i = size_t(z * nx_ + x);
      if (state_[i] != kBurning) continue;
      const uint64_t key = (uint64_t(seed) << 40) ^ (steps_ << 20) ^ uint64_t(i) * 0x9E3779B97F4A7C15ull;
      if (rn > 0 && hash01(key ^ 0xABCDull) < put_out) {
        state_[i] = kFuel;
        ++out.extinguished;
        continue;
      }
      timer_[i] += float(dt);
      if (timer_[i] >= float(p.burn_time)) {
        state_[i] = kBurnt;
        out.newly_burnt.push_back(int(i));
        continue;
      }
      for (int dz = -1; dz <= 1; ++dz)
        for (int dx = -1; dx <= 1; ++dx) {
          if (!dx && !dz) continue;
          const int ax = x + dx, az = z + dz;
          if (ax < 0 || az < 0 || ax >= nx_ || az >= nz_) continue;
          if (state_[size_t(az * nx_ + ax)] != kFuel) continue;
          const double dl = std::hypot(double(dx), double(dz));
          const double along = (dx * wdx + dz * wdz) / dl;  // 바람 쪽이면 1, 반대면 −1
          const double push = std::clamp(1 + p.wind_factor * along * ws / 4.0, 0.05, 6.0);
          const double rate = p.spread * push * dry / dl;
          const double prob = 1 - std::exp(-rate * dt);
          if (hash01(key ^ (uint64_t(dx + 1) * 3 + uint64_t(dz + 1) + 1) * 0x51ED27ull) < prob)
            catch_fire.push_back(az * nx_ + ax);
        }
    }
  for (int c : catch_fire)
    if (state_[size_t(c)] == kFuel) {
      state_[size_t(c)] = kBurning;
      timer_[size_t(c)] = 0;
      ++out.ignited;
    }
  out.burning = count(kBurning);
  out.burnt = count(kBurnt);
  return out;
}

std::vector<FirePoint> fire_surface_points(std::span<const std::array<double, 3>> tri, double& spacing, size_t limit) {
  using D3 = std::array<double, 3>;
  spacing = std::max(spacing, 0.05);
  double area = 0;
  auto cross_of = [&](size_t t) {
    const D3 &a = tri[t], &b = tri[t + 1], &c = tri[t + 2];
    const D3 u{b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v{c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    return D3{u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
  };
  auto len = [](const D3& v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); };
  for (size_t t = 0; t + 2 < tri.size(); t += 3) area += len(cross_of(t)) / 2;
  // 넓이로 간격을 먼저 어림해 큰 메시에서 표본을 헛되이 많이 만들지 않는다
  spacing = std::max(spacing, std::sqrt(area / double(std::max<size_t>(1, limit))));
  for (;; spacing *= 1.2) {
    std::vector<FirePoint> out;
    std::unordered_set<uint64_t> used;
    bool full = false;
    for (size_t t = 0; t + 2 < tri.size() && !full; t += 3) {
      const D3 n = cross_of(t);
      const double l = len(n);
      if (l < 1e-12) continue;
      const D3 &a = tri[t], &b = tri[t + 1], &c = tri[t + 2];
      auto edge = [&](const D3& p, const D3& q) { return len({p[0] - q[0], p[1] - q[1], p[2] - q[2]}); };
      const int m = std::max(1, int(std::ceil(std::max({edge(a, b), edge(b, c), edge(c, a)}) / (spacing * 0.5))));
      for (int i = 0; i < m && !full; ++i)
        for (int j = 0; j < m - i; ++j) {
          const double u = (i + 1.0 / 3) / m, v = (j + 1.0 / 3) / m, w = 1 - u - v;
          FirePoint q;
          uint64_t key = 0;
          for (size_t k = 0; k < 3; ++k) {
            q.p[k] = a[k] * w + b[k] * u + c[k] * v;
            q.n[k] = n[k] / l;
            key = key << 21 | (uint64_t(int64_t(std::floor(q.p[k] / spacing)) + (1 << 20)) & 0x1FFFFF);
          }
          if (!used.insert(key).second) continue;
          if (out.size() >= limit) {
            full = true;
            break;
          }
          out.push_back(q);
        }
    }
    if (!full) return out;
  }
}

void FireSurface::reset(std::vector<FirePoint> points, double spacing) {
  if (points.size() > 65535) points.resize(65535);
  points_ = std::move(points);
  spacing_ = spacing;
  state_.assign(points_.size(), FireGrid::kFuel);
  timer_.assign(points_.size(), 0);
  near_.assign(points_.size(), {});
  steps_ = catches_ = 0;
  const double r = spacing * 1.9;  // 칸마다 하나라 이웃 칸의 점은 대개 이 안에 든다
  for (size_t i = 0; i < points_.size(); ++i)
    for (size_t j = i + 1; j < points_.size(); ++j) {
      double d = 0;
      for (size_t k = 0; k < 3; ++k) d += (points_[i].p[k] - points_[j].p[k]) * (points_[i].p[k] - points_[j].p[k]);
      if (d > r * r) continue;
      near_[i].push_back(uint16_t(j));
      near_[j].push_back(uint16_t(i));
    }
}

bool FireSurface::ignite(size_t i) {
  if (i >= state_.size() || state_[i] != FireGrid::kFuel) return false;
  state_[i] = FireGrid::kBurning;
  timer_[i] = 0;
  return true;
}

void FireSurface::extinguish() {
  for (uint8_t& s : state_)
    if (s == FireGrid::kBurning) s = FireGrid::kFuel;
}

int FireSurface::count(uint8_t s) const { return int(std::count(state_.begin(), state_.end(), s)); }

namespace {

// 불이 d 쪽(단위)으로 옮는 정도: 바람 쪽과 위쪽은 더, 아래쪽은 덜
double fire_push(const std::array<double, 3>& d, const std::array<double, 3>& wind, const std::array<double, 3>& up, double factor) {
  double along = 0, rise = 0;
  for (size_t k = 0; k < 3; ++k) {
    along += d[k] * wind[k];
    rise += d[k] * up[k];
  }
  return std::clamp(1 + factor * along / 4.0, 0.05, 6.0) * (rise > 0 ? 1 + 2 * rise : 1 + 0.75 * rise);
}

}  // namespace

FireStep FireSurface::step(double dt, const FireParams& p, const std::array<double, 3>& wind, const std::array<double, 3>& up,
                           double wetness, double rain, uint32_t seed) {
  FireStep out;
  ++steps_;
  const double wet = std::clamp(wetness, 0.0, 1.0), rn = std::clamp(rain, 0.0, 1.0);
  const double put_out = 1 - std::exp(-dt * 0.35 * rn * rn * 4), dry = (1 - wet) * (1 - wet);
  std::vector<size_t> catch_fire;
  for (size_t i = 0; i < points_.size() && dt > 0; ++i) {
    if (state_[i] != FireGrid::kBurning) continue;
    const uint64_t key = (uint64_t(seed) << 40) ^ (steps_ << 20) ^ uint64_t(i) * 0x9E3779B97F4A7C15ull;
    if (rn > 0 && hash01(key ^ 0xABCDull) < put_out) {
      state_[i] = FireGrid::kFuel;
      ++out.extinguished;
      continue;
    }
    timer_[i] += float(dt);
    if (timer_[i] >= float(p.burn_time)) {
      state_[i] = FireGrid::kBurnt;
      out.newly_burnt.push_back(int(i));
      continue;
    }
    for (const uint16_t j : near_[i]) {
      if (state_[j] != FireGrid::kFuel) continue;
      std::array<double, 3> d{};
      double l = 0;
      for (size_t k = 0; k < 3; ++k) {
        d[k] = points_[j].p[k] - points_[i].p[k];
        l += d[k] * d[k];
      }
      l = std::sqrt(std::max(l, 1e-12));
      for (double& v : d) v /= l;
      const double rate = p.spread * fire_push(d, wind, up, p.wind_factor) * dry * std::min(1.5, spacing_ / l);
      if (hash01(key ^ (uint64_t(j) + 1) * 0x51ED27ull) < 1 - std::exp(-rate * dt)) catch_fire.push_back(j);
    }
  }
  for (const size_t c : catch_fire) out.ignited += ignite(c) ? 1 : 0;
  out.burning = count(FireGrid::kBurning);
  out.burnt = count(FireGrid::kBurnt);
  return out;
}

int FireSurface::catch_from(const std::array<double, 3>& at, double reach, double dt, const FireParams& p,
                            const std::array<double, 3>& wind, const std::array<double, 3>& up, double wetness, uint32_t seed) {
  int n = 0;
  ++catches_;
  const double wet = std::clamp(wetness, 0.0, 1.0), dry = (1 - wet) * (1 - wet);
  for (size_t i = 0; i < points_.size(); ++i) {
    if (state_[i] != FireGrid::kFuel) continue;
    std::array<double, 3> d{};
    double l = 0;
    for (size_t k = 0; k < 3; ++k) {
      d[k] = points_[i].p[k] - at[k];
      l += d[k] * d[k];
    }
    l = std::sqrt(l);
    if (l > reach) continue;
    if (l > 1e-6)
      for (double& v : d) v /= l;
    const double rate = p.spread * fire_push(d, wind, up, p.wind_factor) * dry * (1 - 0.7 * l / reach);
    const uint64_t key = (uint64_t(seed) << 40) ^ (catches_ << 20) ^ (uint64_t(i) + 77) * 0x9E3779B97F4A7C15ull;
    if (hash01(key) < 1 - std::exp(-rate * dt)) n += ignite(i) ? 1 : 0;
  }
  return n;
}

}  // namespace prism::gfx
