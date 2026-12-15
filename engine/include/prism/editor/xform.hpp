// 노드 변형 수학 (double): 위치·회전(도, XYZ 순서)·크기 → 행렬, 부모 사슬, 광선, 상자.
// 에디터 코어(피벗 옮기기·바닥 떨어뜨리기)와 뷰포트(고르기·기즈모·스냅)가 같이 쓴다. 헤더만 있다.
// 규칙: 오른손 좌표계, y 위쪽. 회전 [rx, ry, rz]는 X축, Y축, Z축 순서로 돈다: R = Rz · Ry · Rx.
// 좌표는 에디터 월드(미터). 렌더는 이것을 큰 월드(도시 기준점 + 이것)로 옮겨 카메라 상대로 그린다.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "prism/math.hpp"

namespace prism {

// DVec3 연산 (prism 이름공간에 둬야 어디서나 찾힌다)
inline DVec3 operator*(DVec3 v, double s) { return {v.x * s, v.y * s, v.z * s}; }
inline DVec3 operator*(double s, DVec3 v) { return v * s; }
inline DVec3 operator-(DVec3 v) { return {-v.x, -v.y, -v.z}; }

}  // namespace prism

namespace prism::xf {

inline constexpr double kPiD = 3.14159265358979323846;
inline constexpr double kDeg = kPiD / 180.0;
inline DVec3 mul(DVec3 a, DVec3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
inline double dot(DVec3 a, DVec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline DVec3 cross(DVec3 a, DVec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double length(DVec3 v) { return std::sqrt(dot(v, v)); }
inline DVec3 normalize(DVec3 v) {
  const double l = length(v);
  return l > 0 ? v * (1.0 / l) : DVec3{};
}
inline double get(DVec3 v, int i) { return i == 0 ? v.x : i == 1 ? v.y : v.z; }
inline void set(DVec3& v, int i, double x) { (i == 0 ? v.x : i == 1 ? v.y : v.z) = x; }
inline DVec3 axis(int i) { return {i == 0 ? 1.0 : 0.0, i == 1 ? 1.0 : 0.0, i == 2 ? 1.0 : 0.0}; }

// 3x3 행렬 (행 우선: m[행][열])
struct M3 {
  double m[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
  DVec3 operator*(DVec3 v) const {
    return {m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z, m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
            m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z};
  }
  M3 operator*(const M3& o) const {
    M3 r;
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j) r.m[i][j] = m[i][0] * o.m[0][j] + m[i][1] * o.m[1][j] + m[i][2] * o.m[2][j];
    return r;
  }
  M3 transposed() const {
    M3 r;
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j) r.m[i][j] = m[j][i];
    return r;
  }
  DVec3 col(int j) const { return {m[0][j], m[1][j], m[2][j]}; }
};

inline M3 rot_x(double rad) {
  M3 r;
  const double c = std::cos(rad), s = std::sin(rad);
  r.m[1][1] = c; r.m[1][2] = -s; r.m[2][1] = s; r.m[2][2] = c;
  return r;
}
inline M3 rot_y(double rad) {
  M3 r;
  const double c = std::cos(rad), s = std::sin(rad);
  r.m[0][0] = c; r.m[0][2] = s; r.m[2][0] = -s; r.m[2][2] = c;
  return r;
}
inline M3 rot_z(double rad) {
  M3 r;
  const double c = std::cos(rad), s = std::sin(rad);
  r.m[0][0] = c; r.m[0][1] = -s; r.m[1][0] = s; r.m[1][1] = c;
  return r;
}
// 단위 축(정규화된) 둘레로 rad만큼
inline M3 rot_axis(DVec3 a, double rad) {
  a = normalize(a);
  const double c = std::cos(rad), s = std::sin(rad), t = 1 - c;
  M3 r;
  r.m[0][0] = t * a.x * a.x + c;       r.m[0][1] = t * a.x * a.y - s * a.z; r.m[0][2] = t * a.x * a.z + s * a.y;
  r.m[1][0] = t * a.x * a.y + s * a.z; r.m[1][1] = t * a.y * a.y + c;       r.m[1][2] = t * a.y * a.z - s * a.x;
  r.m[2][0] = t * a.x * a.z - s * a.y; r.m[2][1] = t * a.y * a.z + s * a.x; r.m[2][2] = t * a.z * a.z + c;
  return r;
}

// 도 단위 [rx, ry, rz] → R = Rz · Ry · Rx
inline M3 euler_deg(DVec3 deg) { return rot_z(deg.z * kDeg) * rot_y(deg.y * kDeg) * rot_x(deg.x * kDeg); }

// R = Rz · Ry · Rx 를 도 단위 [rx, ry, rz]로 되돌린다
inline DVec3 to_euler_deg(const M3& r) {
  const double sy = std::clamp(-r.m[2][0], -1.0, 1.0);
  double x = 0, y = std::asin(sy), z = 0;
  if (std::abs(sy) < 0.999999) {
    x = std::atan2(r.m[2][1], r.m[2][2]);
    z = std::atan2(r.m[1][0], r.m[0][0]);
  } else {  // 짐벌 잠김: z를 0으로 두고 x에 몰아 준다
    x = std::atan2(-r.m[1][2], r.m[1][1]);
  }
  auto tidy = [](double d) {
    d = std::remainder(d / kDeg, 360.0);
    return std::abs(d) < 1e-9 ? 0.0 : d;
  };
  return {tidy(x), tidy(y), tidy(z)};
}

// 아핀 변형: p' = l · p + t (l은 회전·크기, 기울어짐도 담을 수 있다)
struct Affine {
  M3 l;
  DVec3 t;
  DVec3 point(DVec3 p) const { return l * p + t; }
  DVec3 vector(DVec3 v) const { return l * v; }
  Affine operator*(const Affine& o) const { return {l * o.l, l * o.t + t}; }
};

inline double det(const M3& a) {
  return a.m[0][0] * (a.m[1][1] * a.m[2][2] - a.m[1][2] * a.m[2][1]) -
         a.m[0][1] * (a.m[1][0] * a.m[2][2] - a.m[1][2] * a.m[2][0]) +
         a.m[0][2] * (a.m[1][0] * a.m[2][1] - a.m[1][1] * a.m[2][0]);
}

inline M3 inverse(const M3& a) {
  const double d = det(a);
  M3 r;
  if (std::abs(d) < 1e-300) return r;
  const double k = 1.0 / d;
  r.m[0][0] = (a.m[1][1] * a.m[2][2] - a.m[1][2] * a.m[2][1]) * k;
  r.m[0][1] = (a.m[0][2] * a.m[2][1] - a.m[0][1] * a.m[2][2]) * k;
  r.m[0][2] = (a.m[0][1] * a.m[1][2] - a.m[0][2] * a.m[1][1]) * k;
  r.m[1][0] = (a.m[1][2] * a.m[2][0] - a.m[1][0] * a.m[2][2]) * k;
  r.m[1][1] = (a.m[0][0] * a.m[2][2] - a.m[0][2] * a.m[2][0]) * k;
  r.m[1][2] = (a.m[0][2] * a.m[1][0] - a.m[0][0] * a.m[1][2]) * k;
  r.m[2][0] = (a.m[1][0] * a.m[2][1] - a.m[1][1] * a.m[2][0]) * k;
  r.m[2][1] = (a.m[0][1] * a.m[2][0] - a.m[0][0] * a.m[2][1]) * k;
  r.m[2][2] = (a.m[0][0] * a.m[1][1] - a.m[0][1] * a.m[1][0]) * k;
  return r;
}

inline Affine inverse(const Affine& a) {
  const M3 li = inverse(a.l);
  return {li, -(li * a.t)};
}

// 위치·회전(도)·크기
struct Trs {
  DVec3 position{0, 0, 0};
  DVec3 rotation{0, 0, 0};
  DVec3 scale{1, 1, 1};
  Affine affine() const {
    M3 l = euler_deg(rotation);
    for (int i = 0; i < 3; ++i) {
      l.m[i][0] *= scale.x;
      l.m[i][1] *= scale.y;
      l.m[i][2] *= scale.z;
    }
    return {l, position};
  }
};

// 아핀 변형을 위치·회전(도)·크기로 나눈다. 기울어짐은 버린다(열을 직교로 다듬는다).
inline Trs decompose(const Affine& a) {
  Trs t;
  t.position = a.t;
  const DVec3 c0 = a.l.col(0), c1 = a.l.col(1), c2 = a.l.col(2);
  const double sx = length(c0), sy = length(c1), sz = length(c2);
  if (sx < 1e-12 || sy < 1e-12 || sz < 1e-12) return t;
  const DVec3 x = c0 * (1.0 / sx);
  DVec3 y = c1 - x * dot(x, c1);
  y = normalize(y);
  DVec3 z = cross(x, y);
  M3 r;
  for (int i = 0; i < 3; ++i) {
    r.m[i][0] = get(x, i);
    r.m[i][1] = get(y, i);
    r.m[i][2] = get(z, i);
  }
  t.rotation = to_euler_deg(r);
  t.scale = {sx, sy, dot(z, c2)};
  if (t.scale.z <= 1e-12) t.scale.z = sz;  // 거울 변형은 크기를 양수로 둔다
  return t;
}

struct Ray {
  DVec3 origin;
  DVec3 dir;  // 정규화
  DVec3 at(double t) const { return origin + dir * t; }
};

struct Box {
  DVec3 lo{std::numeric_limits<double>::max(), std::numeric_limits<double>::max(), std::numeric_limits<double>::max()};
  DVec3 hi{std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest(),
           std::numeric_limits<double>::lowest()};
  bool empty() const { return lo.x > hi.x; }
  void add(DVec3 p) {
    lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
    hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
  }
  DVec3 center() const { return (lo + hi) * 0.5; }
  DVec3 size() const { return hi - lo; }
  std::array<DVec3, 8> corners() const {
    std::array<DVec3, 8> c;
    for (int i = 0; i < 8; ++i) c[size_t(i)] = {i & 1 ? hi.x : lo.x, i & 2 ? hi.y : lo.y, i & 4 ? hi.z : lo.z};
    return c;
  }
};

// 상자를 변형한 뒤 감싸는 축 정렬 상자
inline Box transform_box(const Affine& a, const Box& b) {
  Box r;
  if (b.empty()) return r;
  for (const DVec3& c : b.corners()) r.add(a.point(c));
  return r;
}

// 광선과 축 정렬 상자. 맞으면 들어가는 거리(0 이상)를 돌려주고, 아니면 음수.
inline double ray_box(const Ray& r, const Box& b) {
  double t0 = 0, t1 = std::numeric_limits<double>::max();
  for (int i = 0; i < 3; ++i) {
    const double o = get(r.origin, i), d = get(r.dir, i), lo = get(b.lo, i), hi = get(b.hi, i);
    if (std::abs(d) < 1e-15) {
      if (o < lo || o > hi) return -1;
      continue;
    }
    double a = (lo - o) / d, c = (hi - o) / d;
    if (a > c) std::swap(a, c);
    t0 = std::max(t0, a);
    t1 = std::min(t1, c);
    if (t0 > t1) return -1;
  }
  return t0;
}

// 변형된 상자(OBB)와 광선: 광선을 상자 안 좌표로 옮겨 잰다. 돌려주는 거리는 월드 거리.
inline double ray_obb(const Ray& r, const Affine& world, const Box& local) {
  const Affine inv = inverse(world);
  const DVec3 o = inv.point(r.origin), d = inv.vector(r.dir);
  const double dl = length(d);
  if (dl <= 0) return -1;
  const double t = ray_box({o, d * (1.0 / dl)}, local);
  return t < 0 ? -1 : t / dl;
}

// 광선과 삼각형 (Möller–Trumbore). 맞으면 거리, 아니면 음수.
inline double ray_triangle(const Ray& r, DVec3 a, DVec3 b, DVec3 c) {
  const DVec3 e1 = b - a, e2 = c - a, p = cross(r.dir, e2);
  const double d = dot(e1, p);
  if (std::abs(d) < 1e-14) return -1;
  const double inv = 1.0 / d;
  const DVec3 s = r.origin - a;
  const double u = dot(s, p) * inv;
  if (u < 0 || u > 1) return -1;
  const DVec3 q = cross(s, e1);
  const double v = dot(r.dir, q) * inv;
  if (v < 0 || u + v > 1) return -1;
  const double t = dot(e2, q) * inv;
  return t >= 0 ? t : -1;
}

// 광선과 평면(점 p, 법선 n). 맞으면 거리, 평행이거나 뒤면 음수.
inline double ray_plane(const Ray& r, DVec3 p, DVec3 n) {
  const double d = dot(r.dir, n);
  if (std::abs(d) < 1e-12) return -1;
  const double t = dot(p - r.origin, n) / d;
  return t >= 0 ? t : -1;
}

// 광선 위에서 직선(점 p, 방향 a)에 가장 가까운 점의 직선 쪽 매개변수 s (p + a·s)
inline double closest_on_line(const Ray& r, DVec3 p, DVec3 a) {
  a = normalize(a);
  const DVec3 w = p - r.origin;
  const double b = dot(a, r.dir), d = dot(a, w), e = dot(r.dir, w);
  const double den = 1 - b * b;
  if (std::abs(den) < 1e-9) return 0;  // 거의 나란하다
  return (b * e - d) / den;
}

// 값을 간격에 맞춘다 (간격이 0 이하면 그대로)
inline double snap(double v, double step) { return step > 0 ? std::round(v / step) * step : v; }

}  // namespace prism::xf
