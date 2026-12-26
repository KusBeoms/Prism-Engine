// 서로 피하기. 설명은 nav_avoid.hpp.
#include "prism/editor/nav_avoid.hpp"

#include <algorithm>
#include <cmath>

namespace prism::editor::nav {
namespace {

constexpr double kSide = 4;       // 이웃을 찾는 칸 (m)
constexpr size_t kNeighbors = 10;
constexpr double kEps = 1e-9;

double cross(double ax, double az, double bx, double bz) { return ax * bz - az * bx; }
uint64_t cell_key(int64_t x, int64_t z) { return uint64_t(uint32_t(int32_t(x))) << 32 | uint32_t(int32_t(z)); }
int64_t cell_of(double v) { return int64_t(std::floor(v / kSide)); }

}  // namespace

// i번째 줄 위에서, 앞의 줄들과 원(r)을 지키면서 바라는 값에 가장 가까운 점
bool Avoider::along(size_t i, double r, double wx, double wz, bool direction, double& x, double& z) const {
  const Line& l = lines_[i];
  const double dot = l.px * l.dx + l.pz * l.dz, disc = dot * dot + r * r - (l.px * l.px + l.pz * l.pz);
  if (disc < 0) return false;
  const double root = std::sqrt(disc);
  double lo = -dot - root, hi = -dot + root;
  for (size_t k = 0; k < i; ++k) {
    const Line& o = lines_[k];
    const double den = cross(l.dx, l.dz, o.dx, o.dz), nom = cross(o.dx, o.dz, l.px - o.px, l.pz - o.pz);
    if (std::abs(den) < kEps) {
      if (nom < 0) return false;
      continue;
    }
    const double t = nom / den;
    if (den >= 0) hi = std::min(hi, t);
    else lo = std::max(lo, t);
    if (lo > hi) return false;
  }
  const double t = direction ? (wx * l.dx + wz * l.dz > 0 ? hi : lo) : std::clamp(l.dx * (wx - l.px) + l.dz * (wz - l.pz), lo, hi);
  x = l.px + t * l.dx;
  z = l.pz + t * l.dz;
  return true;
}

// 줄을 모두 지키는 답. 못 지키는 첫 줄의 번호 (다 지키면 줄 수)
size_t Avoider::inside(double r, double wx, double wz, bool direction, double& x, double& z) const {
  const double w = std::hypot(wx, wz);
  if (direction) x = wx * r, z = wz * r;
  else if (w > r) x = wx / w * r, z = wz / w * r;
  else x = wx, z = wz;
  for (size_t i = 0; i < lines_.size(); ++i) {
    const Line& l = lines_[i];
    if (cross(l.dx, l.dz, l.px - x, l.pz - z) <= 0) continue;
    const double bx = x, bz = z;
    if (!along(i, r, wx, wz, direction, x, z)) {
      x = bx, z = bz;
      return i;
    }
  }
  return lines_.size();
}

// 모두 지킬 수 없을 때: 가장 많이 어기는 줄을 되도록 덜 어기는 답
void Avoider::least(size_t begin, double r, double& x, double& z) {
  all_ = lines_;
  double worst = 0;
  for (size_t i = begin; i < all_.size(); ++i) {
    const Line& l = all_[i];
    if (cross(l.dx, l.dz, l.px - x, l.pz - z) <= worst) continue;
    lines_.clear();
    for (size_t k = 0; k < i; ++k) {
      const Line& o = all_[k];
      const double det = cross(l.dx, l.dz, o.dx, o.dz);
      Line n{};
      if (std::abs(det) < kEps) {
        if (l.dx * o.dx + l.dz * o.dz > 0) continue;  // 같은 쪽
        n.px = (l.px + o.px) / 2, n.pz = (l.pz + o.pz) / 2;
      } else {
        const double t = cross(o.dx, o.dz, l.px - o.px, l.pz - o.pz) / det;
        n.px = l.px + t * l.dx, n.pz = l.pz + t * l.dz;
      }
      const double dx = o.dx - l.dx, dz = o.dz - l.dz, len = std::hypot(dx, dz);
      if (len < kEps) continue;
      n.dx = dx / len, n.dz = dz / len;
      lines_.push_back(n);
    }
    const double bx = x, bz = z;
    if (inside(r, -l.dz, l.dx, true, x, z) < lines_.size()) x = bx, z = bz;  // 숫자 오차일 때만
    worst = cross(l.dx, l.dz, l.px - x, l.pz - z);
  }
  lines_.swap(all_);
}

void Avoider::solve(std::span<Mover> list, double ahead) {
  grid_.clear();
  for (uint32_t i = 0; i < list.size(); ++i) grid_.push_back({cell_key(cell_of(list[i].x), cell_of(list[i].z)), i});
  std::sort(grid_.begin(), grid_.end());
  for (uint32_t i = 0; i < list.size(); ++i) {
    Mover& a = list[i];
    a.ox = a.wx, a.oz = a.wz;
    if (!a.yields) continue;
    near_.clear();
    const int64_t cx = cell_of(a.x), cz = cell_of(a.z);
    for (int64_t ix = cx - 1; ix <= cx + 1; ++ix)
      for (int64_t iz = cz - 1; iz <= cz + 1; ++iz) {
        const uint64_t key = cell_key(ix, iz);
        for (auto it = std::lower_bound(grid_.begin(), grid_.end(), std::pair<uint64_t, uint32_t>{key, 0}); it != grid_.end() && it->first == key; ++it) {
          const Mover& o = list[it->second];
          if (it->second == i || o.y > a.y + a.height || a.y > o.y + o.height) continue;
          near_.push_back({(o.x - a.x) * (o.x - a.x) + (o.z - a.z) * (o.z - a.z), it->second});
        }
      }
    const size_t count = std::min(near_.size(), kNeighbors);
    std::partial_sort(near_.begin(), near_.begin() + std::ptrdiff_t(count), near_.end());
    lines_.clear();
    static constexpr double kC = 0.70710678118654752;
    static constexpr double kDir[8][2] = {{1, 0}, {kC, kC}, {0, 1}, {-kC, kC}, {-1, 0}, {-kC, -kC}, {0, -1}, {kC, -kC}};
    if (count)
      for (int k = 0; k < 8; ++k)
        if (a.walls >> k & 1) {
          const double nx = kDir[k][0], nz = kDir[k][1], most = std::max(0.0, a.gx * nx + a.gz * nz);
          lines_.push_back({nx * most, nz * most, -nz, nx});
        }
    const size_t walls = lines_.size();
    const bool still = std::hypot(a.wx, a.wz) < 0.1;
    for (size_t k = 0; k < count; ++k) {
      const Mover& o = list[near_[k].second];
      const double horizon = still || std::hypot(o.wx, o.wz) < 0.1 ? std::min(0.4, ahead) : ahead;  // 서 있는 것 옆은 바짝 지나간다
      double px = o.x - a.x, pz = o.z - a.z;
      if (near_[k].first < 1e-6) px = i < near_[k].second ? 1e-3 : -1e-3, pz = 0;  // 똑같은 자리
      const double vx = a.vx - o.vx, vz = a.vz - o.vz, d2 = px * px + pz * pz, r = a.radius + o.radius;
      Line l{};
      double ux = 0, uz = 0;
      if (d2 > r * r) {
        const double wx = vx - px / horizon, wz = vz - pz / horizon, w2 = wx * wx + wz * wz, dot = wx * px + wz * pz;
        if (dot < 0 && dot * dot > r * r * w2) {  // 앞쪽 둥근 끝
          const double w = std::max(std::sqrt(w2), kEps), nx = wx / w, nz = wz / w;
          l.dx = nz, l.dz = -nx;
          ux = (r / horizon - w) * nx, uz = (r / horizon - w) * nz;
        } else {  // 옆 다리
          const double leg = std::sqrt(d2 - r * r);
          if (cross(px, pz, wx, wz) > 0) l.dx = (px * leg - pz * r) / d2, l.dz = (px * r + pz * leg) / d2;
          else l.dx = -(px * leg + pz * r) / d2, l.dz = -(-px * r + pz * leg) / d2;
          const double along_leg = vx * l.dx + vz * l.dz;
          ux = along_leg * l.dx - vx, uz = along_leg * l.dz - vz;
        }
      } else {  // 이미 겹쳤다: 0.2초 안에 떨어진다
        const double inv = 1 / 0.2, wx = vx - px * inv, wz = vz - pz * inv, w = std::max(std::hypot(wx, wz), kEps), nx = wx / w, nz = wz / w;
        l.dx = nz, l.dz = -nx;
        ux = (r * inv - w) * nx, uz = (r * inv - w) * nz;
      }
      const double share = o.yields ? 0.5 : 1.0;
      l.px = a.vx + ux * share, l.pz = a.vz + uz * share;
      lines_.push_back(l);
    }
    // 정면으로 마주 선 둘이 서로 멈추지 않게 아주 조금 비껴 본다
    const double tilt = 0.02 * (1 + double(i % 5)), wx = a.wx - a.wz * tilt, wz = a.wz + a.wx * tilt;
    double x = 0, z = 0;
    if (const size_t bad = inside(a.max_speed, wx, wz, false, x, z); bad < lines_.size()) least(std::max(bad, walls), a.max_speed, x, z);
    if (std::isfinite(x) && std::isfinite(z)) a.ox = x, a.oz = z;
  }
}

}  // namespace prism::editor::nav
