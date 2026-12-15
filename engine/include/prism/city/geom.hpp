#pragma once
// 2D 기하 도우미 (city/gen/geom.ts 이식). 좌표 x(동+)·z(남+).
// 규칙: 접선 t, 오른쪽 법선 nR = (-tz, tx). 곡률 부호 + 이면 오른쪽으로 도는 중.
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "prism/city/js.hpp"
#include "prism/city/jsmath.hpp"

namespace prism::city {
using P2 = std::array<double, 2>;
inline constexpr double kEps = 1e-9;

inline double wrap_pi(double a) {
  while (a > js::kPi) a -= 2 * js::kPi;
  while (a < -js::kPi) a += 2 * js::kPi;
  return a;
}
inline double clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
inline double lerp(double a, double b, double t) { return a + (b - a) * t; }
inline double smooth01(double t) { const double u = clamp(t, 0, 1); return u * u * (3 - 2 * u); }
inline double hyp(double x, double z) { return std::sqrt(x * x + z * z); }

P2 cr_point(const P2& p0, const P2& p1, const P2& p2, const P2& p3, double u);
std::vector<P2> flatten_catmull_span(const P2& p0, const P2& p1, const P2& p2, const P2& p3, double max_err, int& budget);

struct Dense {
  int n = 0;
  std::vector<double> x, z, s;
  std::vector<int> ctrl;
  bool capped = false;
};
Dense sample_control_path(const std::vector<P2>& pts, bool catmull, double max_err, double step, double cap);
void tangents(const std::vector<double>& x, const std::vector<double>& z, std::vector<double>& tx, std::vector<double>& tz);
std::vector<double> curvatures(const std::vector<double>& x, const std::vector<double>& z, const std::vector<double>& s,
                               const std::vector<double>& tx, const std::vector<double>& tz, double win);

struct SegHit { double t, u, x, z; };
std::optional<SegHit> seg_intersect(const P2& a, const P2& b, const P2& c, const P2& d, double tol = 1e-9);
struct LineHit { double t, u; };
std::optional<LineHit> line_intersect(const P2& o1, const P2& d1, const P2& o2, const P2& d2);
double signed_area(const std::vector<P2>& p);
inline double polygon_area(const std::vector<P2>& p) { return std::fabs(signed_area(p)); }
bool point_in_polygon(double x, double z, const std::vector<P2>& p);
P2 polygon_centroid(const std::vector<P2>& p);
double dist_point_seg(double px, double pz, const P2& a, const P2& b);
double dist_to_polyline(double px, double pz, const std::vector<P2>& pts);
std::vector<P2> trim_loops(std::vector<P2> pts, bool closed);
std::vector<P2> offset_polyline(const std::vector<P2>& pts, double d, double miter = 2.5);
std::vector<P2> offset_polygon(const std::vector<P2>& poly, double d, double miter = 2.5);
inline std::vector<P2> inset_polygon(const std::vector<P2>& poly, double d, double miter = 2.5) { return offset_polygon(poly, -d, miter); }
std::vector<int> triangulate_polygon(const std::vector<P2>& poly);

/** 공간 해시: 칸별 목록. 조회 결과는 중복될 수 있고 칸 순서는 결정적이다 */
template <class T>
class SpatialHash {
 public:
  explicit SpatialHash(double cell) : cell_(cell) {}
  void insert(double x0, double z0, double x1, double z1, const T& v) {
    const auto i0 = idx(js::min(x0, x1)), i1 = idx(js::max(x0, x1)), j0 = idx(js::min(z0, z1)), j1 = idx(js::max(z0, z1));
    for (auto i = i0; i <= i1; ++i)
      for (auto j = j0; j <= j1; ++j) cells_[key(i, j)].push_back(v);
  }
  std::vector<T> query(double x0, double z0, double x1, double z1) const {
    std::vector<T> out;
    const auto i0 = idx(js::min(x0, x1)), i1 = idx(js::max(x0, x1)), j0 = idx(js::min(z0, z1)), j1 = idx(js::max(z0, z1));
    for (auto i = i0; i <= i1; ++i)
      for (auto j = j0; j <= j1; ++j) {
        const auto it = cells_.find(key(i, j));
        if (it != cells_.end()) out.insert(out.end(), it->second.begin(), it->second.end());
      }
    return out;
  }

 private:
  std::int64_t idx(double v) const { return static_cast<std::int64_t>(std::floor(v / cell_)); }
  static std::int64_t key(std::int64_t i, std::int64_t j) { return (i + 32768) * 65536 + (j + 32768); }
  double cell_;
  std::unordered_map<std::int64_t, std::vector<T>> cells_;
};

/** JS 의 [...new Set(list)] : 처음 나온 순서를 지키며 중복 제거 */
template <class T>
std::vector<T> uniq(const std::vector<T>& v) {
  std::vector<T> out;
  out.reserve(v.size());
  std::unordered_set<T> seen;
  for (const auto& x : v) if (seen.insert(x).second) out.push_back(x);
  return out;
}
}  // namespace prism::city
