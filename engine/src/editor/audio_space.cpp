// 공간 음향 살피기 (소리 개편 3단계). audio_space.hpp 설명 참고.
#include "prism/editor/audio_space.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "prism/editor/colliders.hpp"
#include "prism/editor/geometry.hpp"

namespace prism::editor::audio {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kMaxRay = 100.0;  // 이보다 멀면 열린 공간으로 본다 (m)

// 축 정렬 상자와 광선: [t0, t1]과 들어가는 면 법선
bool slab(const DVec3& o, const DVec3& d, const DVec3& lo, const DVec3& hi, double& t0, double& t1, DVec3& n0, DVec3& n1) {
  t0 = -std::numeric_limits<double>::infinity();
  t1 = std::numeric_limits<double>::infinity();
  const double oo[3] = {o.x, o.y, o.z}, dd[3] = {d.x, d.y, d.z}, ll[3] = {lo.x, lo.y, lo.z}, hh[3] = {hi.x, hi.y, hi.z};
  for (int a = 0; a < 3; ++a) {
    if (std::abs(dd[a]) < 1e-12) {
      if (oo[a] < ll[a] || oo[a] > hh[a]) return false;
      continue;
    }
    double ta = (ll[a] - oo[a]) / dd[a], tb = (hh[a] - oo[a]) / dd[a];
    double sa = -1;  // 들어가는 면이 낮은 쪽
    if (ta > tb) {
      std::swap(ta, tb);
      sa = 1;
    }
    if (ta > t0) {
      t0 = ta;
      n0 = {a == 0 ? sa : 0, a == 1 ? sa : 0, a == 2 ? sa : 0};
    }
    if (tb < t1) {
      t1 = tb;
      n1 = {a == 0 ? -sa : 0, a == 1 ? -sa : 0, a == 2 ? -sa : 0};
    }
    if (t0 > t1) return false;
  }
  return true;
}

// y축으로 돌린다 (c = cos, s = sin). 거꾸로는 s의 부호를 바꾼다
DVec3 rot_y(const DVec3& v, double c, double s) {
  return {v.x * c + v.z * s, v.y, -v.x * s + v.z * c};
}

}  // namespace

void Space::rebuild(const Scene& sc, const std::vector<city::BuildingBox>& buildings, std::function<double(double, double)> ground,
                    const std::string& ground_preset) {
  boxes_.clear();
  mats_.clear();
  auto mat_index = [this](const acoustics::Acoustic& a) {
    for (size_t i = 0; i < mats_.size(); ++i)
      if (mats_[i].preset == a.preset && mats_[i].absorption == a.absorption && mats_[i].transmission_db == a.transmission_db &&
          mats_[i].scattering == a.scattering)
        return int(i);
    mats_.push_back(a);
    return int(mats_.size() - 1);
  };
  ground_mat_ = mat_index(acoustics::preset_values(ground_preset));
  for (const auto& [id, n] : sc.nodes()) {
    if (!n.components["mesh"].is_obj() || n.components["sound"].is_obj()) continue;
    const BodyKind k = body_kind(n);
    if (k == BodyKind::Dynamic || k == BodyKind::Kinematic) continue;  // 움직이는 작은 물체는 방이 아니다
    const xf::Box b = node_world_bounds(sc, id);
    if (b.empty()) continue;
    Box x;
    x.lo = b.lo;
    x.hi = b.hi;
    x.mat = mat_index(acoustics::of_node(sc, id).values);
    boxes_.push_back(x);
  }
  if (!buildings.empty()) {
    const int concrete = mat_index(acoustics::preset_values("concrete"));
    for (const city::BuildingBox& bb : buildings) {
      Box x;
      x.obb = true;
      x.cx = bb.cx;
      x.cz = bb.cz;
      x.c = std::cos(bb.rot_deg * kPi / 180.0);
      x.s = std::sin(bb.rot_deg * kPi / 180.0);
      x.lo = {-bb.hw, bb.y0, -bb.hd};
      x.hi = {bb.hw, bb.y1, bb.hd};
      x.mat = concrete;
      boxes_.push_back(x);
    }
  }
  ground_ = std::move(ground);
  build_grid();
}

void Space::build_grid() {
  grid_.clear();
  always_.clear();
  min_x_ = min_z_ = std::numeric_limits<double>::infinity();
  max_x_ = max_z_ = -std::numeric_limits<double>::infinity();
  for (uint32_t i = 0; i < boxes_.size(); ++i) {
    const Box& b = boxes_[i];
    double x0 = b.lo.x, x1 = b.hi.x, z0 = b.lo.z, z1 = b.hi.z;
    if (b.obb) {
      const double ex = std::abs(b.hi.x * b.c) + std::abs(b.hi.z * b.s), ez = std::abs(b.hi.x * b.s) + std::abs(b.hi.z * b.c);
      x0 = b.cx - ex, x1 = b.cx + ex, z0 = b.cz - ez, z1 = b.cz + ez;
    }
    constexpr double kPad = 1e-3;  // 면에 딱 닿는 광선도 놓치지 않게
    x0 -= kPad, z0 -= kPad, x1 += kPad, z1 += kPad;
    const double ix0 = std::floor(x0 / kCell), ix1 = std::floor(x1 / kCell), iz0 = std::floor(z0 / kCell), iz1 = std::floor(z1 / kCell);
    if (!(ix1 - ix0 < kMaxSpan && iz1 - iz0 < kMaxSpan && std::abs(ix0) < 1e9 && std::abs(iz0) < 1e9)) {
      always_.push_back(i);
      continue;
    }
    min_x_ = std::min(min_x_, x0), max_x_ = std::max(max_x_, x1);
    min_z_ = std::min(min_z_, z0), max_z_ = std::max(max_z_, z1);
    for (int64_t ix = int64_t(ix0); ix <= int64_t(ix1); ++ix)
      for (int64_t iz = int64_t(iz0); iz <= int64_t(iz1); ++iz) grid_[cell_key(ix, iz)].push_back(i);
  }
}

const std::vector<uint32_t>& Space::gather(const DVec3& from, const DVec3& dir, double len) const {
  near_ = always_;
  if (grid_.empty()) return near_;
  // 선분을 격자에 든 것을 감싸는 네모로 자른다
  double t0 = 0, t1 = len;
  const double o[2] = {from.x, from.z}, d[2] = {dir.x, dir.z}, lo[2] = {min_x_, min_z_}, hi[2] = {max_x_, max_z_};
  for (int a = 0; a < 2; ++a) {
    if (std::abs(d[a]) < 1e-12) {
      if (o[a] < lo[a] || o[a] > hi[a]) return near_;
      continue;
    }
    double ta = (lo[a] - o[a]) / d[a], tb = (hi[a] - o[a]) / d[a];
    if (ta > tb) std::swap(ta, tb);
    t0 = std::max(t0, ta);
    t1 = std::min(t1, tb);
  }
  if (t0 > t1) return near_;
  // x 칸마다 그 칸 안에서 선분이 지나는 z 칸들
  constexpr double kPad = 1e-6;
  const double xa = o[0] + d[0] * t0, xb = o[0] + d[0] * t1;
  const int64_t ix0 = int64_t(std::floor((std::min(xa, xb) - kPad) / kCell)), ix1 = int64_t(std::floor((std::max(xa, xb) + kPad) / kCell));
  for (int64_t ix = ix0; ix <= ix1; ++ix) {
    double s0 = t0, s1 = t1;
    if (std::abs(d[0]) >= 1e-12) {
      double ta = (double(ix) * kCell - o[0]) / d[0], tb = (double(ix + 1) * kCell - o[0]) / d[0];
      if (ta > tb) std::swap(ta, tb);
      s0 = std::clamp(ta, t0, t1);
      s1 = std::clamp(tb, t0, t1);
    }
    const double za = o[1] + d[1] * s0, zb = o[1] + d[1] * s1;
    const int64_t iz0 = int64_t(std::floor((std::min(za, zb) - kPad) / kCell)), iz1 = int64_t(std::floor((std::max(za, zb) + kPad) / kCell));
    for (int64_t iz = iz0; iz <= iz1; ++iz)
      if (const auto it = grid_.find(cell_key(ix, iz)); it != grid_.end()) near_.insert(near_.end(), it->second.begin(), it->second.end());
  }
  // 상자 하나가 여러 칸에 들어 있다. 번호 순서면 거리가 같을 때도 늘 같은 상자를 고른다
  std::sort(near_.begin(), near_.end());
  near_.erase(std::unique(near_.begin(), near_.end()), near_.end());
  return near_;
}

bool Space::cast(const DVec3& from, const DVec3& dir, double max_t, Hit* hit) const {
  double best = max_t;
  bool any = false;
  for (const uint32_t i : gather(from, dir, max_t)) {
    const Box& b = boxes_[i];
    DVec3 o = from, d = dir;
    if (b.obb) {
      o = rot_y({from.x - b.cx, from.y, from.z - b.cz}, b.c, b.s);
      d = rot_y(dir, b.c, b.s);
    }
    double t0, t1;
    DVec3 n0, n1;
    if (!slab(o, d, b.lo, b.hi, t0, t1, n0, n1)) continue;
    double t;
    DVec3 n;
    if (t0 > 1e-6) {
      t = t0;
      n = n0;
    } else if (t1 > 1e-6) {  // 안에서 쏘면 나가는 면 (속이 빈 방으로 본다)
      t = t1;
      n = n1 * -1.0;
    } else {
      continue;
    }
    if (t >= best) continue;
    best = t;
    any = true;
    if (hit) {
      hit->t = t;
      hit->normal = b.obb ? rot_y(n, b.c, -b.s) : n;
      hit->mat = b.mat;
    }
  }
  // 땅
  if (dir.y < -1e-6) {
    double tg = -1;
    if (!ground_) {
      tg = -from.y / dir.y;
    } else {
      // 1 m 걸음으로 내려가며 땅 밑으로 들어가는 곳을 찾고 반으로 좁힌다
      double prev = 0;
      for (double t = 0.5; t <= best + 0.5; t += 1.0) {
        const DVec3 p = from + dir * t;
        const double g = ground_(p.x, p.z);
        if (!std::isnan(g) && p.y < g) {
          double lo = prev, hi = t;
          for (int i = 0; i < 12; ++i) {
            const double m = 0.5 * (lo + hi);
            const DVec3 q = from + dir * m;
            const double gm = ground_(q.x, q.z);
            if (!std::isnan(gm) && q.y < gm) hi = m;
            else lo = m;
          }
          tg = hi;
          break;
        }
        prev = t;
      }
    }
    if (tg > 1e-6 && tg < best) {
      best = tg;
      any = true;
      if (hit) {
        hit->t = tg;
        hit->normal = {0, 1, 0};
        hit->mat = ground_mat_;
      }
    }
  }
  return any;
}

Environment Space::probe(const DVec3& at, int rays) const {
  Environment env;
  rays = std::clamp(rays, 8, 512);
  struct H {
    DVec3 dir, point, normal;
    double t;
    int mat;
  };
  std::vector<H> hits;
  hits.reserve(size_t(rays));
  int up = 0, open_up = 0;
  double roof[3] = {0, 0, 0};
  const double golden = kPi * (3.0 - std::sqrt(5.0));
  for (int i = 0; i < rays; ++i) {
    const double y = 1.0 - 2.0 * (i + 0.5) / rays;
    const double r = std::sqrt(std::max(0.0, 1.0 - y * y));
    const double th = golden * i;
    const DVec3 d{r * std::cos(th), y, r * std::sin(th)};
    Hit h;
    const bool hit = cast(at, d, kMaxRay, &h);
    if (hit) hits.push_back({d, at + d * h.t, h.normal, h.t, h.mat});
    // 위쪽 광선: 하늘이 열린 몫과 지붕이 남기는 몫 (비 소리, 4단계)
    if (y > 0.3) {
      ++up;
      if (!hit) {
        ++open_up;
      } else {
        const Bands3 tl = bands3(mats_[size_t(h.mat)].transmission_db);
        for (int b = 0; b < 3; ++b) roof[b] += std::pow(10.0, -double(tl[size_t(b)]) / 20.0);
      }
    }
  }
  env.sky = up ? float(double(open_up) / up) : 1.0f;
  for (int b = 0; b < 3; ++b) env.roof[size_t(b)] = up > open_up ? float(roof[b] / double(up - open_up)) : 1.0f;
  env.enclosure = float(double(hits.size()) / rays);
  if (hits.empty()) {
    env.rt60 = {0.05f, 0.05f, 0.05f};
    env.wet = 0;
    env.room = float(kMaxRay);
    return env;
  }
  double mean = 0;
  for (const H& h : hits) mean += h.t;
  mean /= double(hits.size());
  env.room = float(mean);
  const double V = 4.0 / 3.0 * kPi * mean * mean * mean, S = 4.0 * kPi * mean * mean;
  for (int b = 0; b < 3; ++b) {
    double a = double(rays - int(hits.size()));  // 열린 하늘 = 다 빨아들임
    for (const H& h : hits) a += double(bands3(mats_[size_t(h.mat)].absorption)[size_t(b)]);
    a = std::clamp(a / rays, 0.01, 0.99);
    const double m = b == 2 ? 0.01 : b == 1 ? 0.001 : 0.0;  // 공기 흡수 (1/m)
    const double rt = 0.161 * V / (-S * std::log(1.0 - a) + 4.0 * m * V);
    env.rt60[size_t(b)] = float(std::clamp(rt, 0.05, 8.0));
  }
  env.wet = float(0.6 * double(env.enclosure) * double(env.enclosure));
  // 초기 반사: 가까운 것부터, 서로 40° 넘게 떨어진 것
  std::sort(hits.begin(), hits.end(), [](const H& a, const H& b) { return a.t < b.t; });
  const double sep = std::cos(40.0 * kPi / 180.0);
  for (const H& h : hits) {
    if (env.refl_count >= int(env.refl.size()) || h.t > 50) break;
    bool close = false;
    for (int k = 0; k < env.refl_count; ++k) {
      const DVec3 q = env.refl[size_t(k)].point - at;
      if (xf::dot(xf::normalize(q), h.dir) > sep) close = true;
    }
    if (close) continue;
    const acoustics::Acoustic& m = mats_[size_t(h.mat)];
    const Bands3 a3 = bands3(m.absorption);
    Environment::Reflection rf;
    rf.point = h.point;
    for (int b = 0; b < 3; ++b) rf.gain[size_t(b)] = float(std::sqrt(std::max(0.0f, 1.0f - a3[size_t(b)])) * (1.0f - m.scattering));
    env.refl[size_t(env.refl_count++)] = rf;
  }
  return env;
}

Bands3 Space::occlusion(const DVec3& from, const DVec3& to) const {
  const DVec3 seg = to - from;
  const double len = xf::length(seg);
  Bands3 g{1, 1, 1};
  if (len < 1e-6) return g;
  const DVec3 d = seg * (1.0 / len);
  double tl[3] = {0, 0, 0};
  auto add = [&](int mat) {
    const Bands3 t3 = bands3(mats_[size_t(mat)].transmission_db);
    for (int b = 0; b < 3; ++b) tl[b] += double(t3[size_t(b)]);
  };
  for (const uint32_t i : gather(from, d, len)) {
    const Box& b = boxes_[i];
    DVec3 o = from, dd = d;
    if (b.obb) {
      o = rot_y({from.x - b.cx, from.y, from.z - b.cz}, b.c, b.s);
      dd = rot_y(d, b.c, b.s);
    }
    double t0, t1;
    DVec3 n0, n1;
    if (!slab(o, dd, b.lo, b.hi, t0, t1, n0, n1)) continue;
    if (t1 < 1e-6 || t0 > len - 1e-6) continue;  // 선분 밖
    if (t0 < 1e-6 && t1 > len - 1e-6) continue;  // 둘 다 같은 상자 안 (같은 방)
    add(b.mat);
  }
  // 언덕: 소리가 마루를 넘어 휘어 온다. 가장 높이 가리는 마루를 넘는 길이 곧은 길보다 얼마나 긴가로 줄인다
  // (마에카와 10·log10(1 + 20N), N = 2δ/파장). 높은 소리일수록 더 준다. 둘 중 하나가 땅속이면 아래의 땅 투과로 본다
  auto depth = [&](const DVec3& p) {
    const double h = ground_ ? ground_(p.x, p.z) : 0.0;
    return std::isnan(h) ? -1e9 : h - p.y;
  };
  const bool hill = ground_ && depth(from) < 1 && depth(to) < 1;
  if (hill) {
    const int n = std::clamp(int(len / 2), 8, 96);
    double most = 0.3;
    DVec3 top = from;
    for (int i = 1; i < n; ++i) {
      DVec3 p = from + seg * (double(i) / n);
      if (const double e = depth(p); e > most) {
        most = e;
        top = {p.x, p.y + e, p.z};
      }
    }
    if (most > 0.3) {
      const double extra = xf::length(top - from) + xf::length(to - top) - len;
      constexpr double kHz[3] = {150, 1000, 5000};
      for (int b = 0; b < 3; ++b) tl[b] += std::min(30.0, 10 * std::log10(1 + 20 * 2 * extra * kHz[b] / 343.0));
    }
  }
  // 땅 밑을 지나면 땅이 막는다
  if (Hit h; !hill && (d.y < -1e-6 || from.y < 0 || to.y < 0)) {
    if (cast(from, d, len, &h) && h.mat == ground_mat_ && h.t < len - 1e-3) add(ground_mat_);
  }
  for (int b = 0; b < 3; ++b) g[size_t(b)] = float(std::max(0.003, std::pow(10.0, -tl[b] / 20.0)));
  return g;
}

}  // namespace prism::editor::audio
