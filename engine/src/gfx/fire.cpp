#include "prism/gfx/fire.hpp"

#include <algorithm>
#include <cmath>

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

}  // namespace prism::gfx
