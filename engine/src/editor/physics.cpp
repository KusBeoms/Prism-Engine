// 강체 물리 (C5-1 315–319). 규칙은 prism/editor/physics.hpp 머리말에 있다.
#include "prism/editor/physics.hpp"

#include <algorithm>
#include <cmath>
#include <deque>
#include <map>
#include <numbers>
#include <set>

namespace prism::editor::phys {
namespace {

using xf::cross;
using xf::dot;
using xf::length;
using xf::M3;
using xf::normalize;

// ---- 볼록 껍질 ----

struct Face {
  int a, b, c;
  DVec3 n;
  double off;
  bool alive = true;
};

Face make_face(const std::vector<DVec3>& p, int a, int b, int c) {
  Face f{a, b, c, {}, 0};
  const DVec3 n = cross(p[size_t(b)] - p[size_t(a)], p[size_t(c)] - p[size_t(a)]);
  const double l = length(n);
  f.n = l > 1e-300 ? n * (1.0 / l) : DVec3{0, 1, 0};
  f.off = dot(f.n, p[size_t(a)]);
  return f;
}

std::vector<DVec3> pick_points(std::span<const DVec3> pts, int max_points) {
  std::vector<DVec3> out;
  if (int(pts.size()) <= max_points) {
    out.assign(pts.begin(), pts.end());
  } else {
    // 고르게 퍼진 방향마다 가장 먼 점 (껍질 위 점만 남는다)
    const int n = std::max(8, max_points);
    std::set<size_t> pick;
    const double golden = xf::kPiD * (3.0 - std::sqrt(5.0));
    for (int i = 0; i < n; ++i) {
      const double y = 1.0 - 2.0 * (i + 0.5) / n, r = std::sqrt(std::max(0.0, 1.0 - y * y)), t = golden * i;
      const DVec3 d{std::cos(t) * r, y, std::sin(t) * r};
      size_t best = 0;
      double bd = -1e300;
      for (size_t k = 0; k < pts.size(); ++k) {
        const double s = dot(pts[k], d);
        if (s > bd) {
          bd = s;
          best = k;
        }
      }
      pick.insert(best);
    }
    for (size_t k : pick) out.push_back(pts[k]);
  }
  // 거의 같은 점 빼기
  xf::Box bb;
  for (const DVec3& q : out) bb.add(q);
  const double eps = std::max(1e-9, length(bb.size()) * 1e-6);
  std::vector<DVec3> uniq;
  for (const DVec3& q : out) {
    bool dup = false;
    for (const DVec3& u : uniq)
      if (length(u - q) < eps) {
        dup = true;
        break;
      }
    if (!dup) uniq.push_back(q);
  }
  return uniq;
}

// 축 정렬 상자 안 점 q와 가장 가까운 삼각형 위 점
DVec3 closest_on_triangle(DVec3 p, DVec3 a, DVec3 b, DVec3 c) {
  const DVec3 ab = b - a, ac = c - a, ap = p - a;
  const double d1 = dot(ab, ap), d2 = dot(ac, ap);
  if (d1 <= 0 && d2 <= 0) return a;
  const DVec3 bp = p - b;
  const double d3 = dot(ab, bp), d4 = dot(ac, bp);
  if (d3 >= 0 && d4 <= d3) return b;
  const double vc = d1 * d4 - d3 * d2;
  if (vc <= 0 && d1 >= 0 && d3 <= 0) return a + ab * (d1 / (d1 - d3));
  const DVec3 cp = p - c;
  const double d5 = dot(ab, cp), d6 = dot(ac, cp);
  if (d6 >= 0 && d5 <= d6) return c;
  const double vb = d5 * d2 - d1 * d6;
  if (vb <= 0 && d2 >= 0 && d6 <= 0) return a + ac * (d2 / (d2 - d6));
  const double va = d3 * d6 - d5 * d4;
  if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
  const double den = 1.0 / (va + vb + vc);
  return a + ab * (vb * den) + ac * (vc * den);
}

// ---- 몸체를 월드로 ----

struct Plane {
  DVec3 n;
  double off;
};

struct Posed {
  Shape shape;
  DVec3 c;  // 구 가운데·상자 가운데 (월드)
  double r = 0;
  M3 axes;  // 상자 축 (열)
  DVec3 half;
  std::vector<DVec3> verts;    // 상자·볼록 꼭짓점 (월드)
  std::vector<Plane> planes;   // 상자·볼록 평면 (월드, 바깥쪽)
  const TriMesh* mesh = nullptr;
  const Body* body = nullptr;
  xf::Box box;
};

DVec3 to_world(const Body& b, DVec3 local) { return b.pos + b.rot * local; }

Posed pose(const Body& b) {
  Posed p;
  p.body = &b;
  const Collider& col = b.col;
  p.shape = col.shape;
  if (col.shape == Shape::Mesh && b.dynamic) p.shape = col.hull ? Shape::Convex : Shape::Box;
  if (p.shape == Shape::Convex && (!col.hull || col.hull->faces.empty())) p.shape = Shape::Box;
  switch (p.shape) {
    case Shape::Sphere:
      p.c = to_world(b, col.center);
      p.r = col.radius;
      p.box.add(p.c - DVec3{p.r, p.r, p.r});
      p.box.add(p.c + DVec3{p.r, p.r, p.r});
      break;
    case Shape::Box: {
      p.c = to_world(b, col.center);
      p.axes = b.rot;
      p.half = col.half;
      for (int i = 0; i < 8; ++i) {
        const DVec3 l{i & 1 ? col.half.x : -col.half.x, i & 2 ? col.half.y : -col.half.y, i & 4 ? col.half.z : -col.half.z};
        p.verts.push_back(p.c + b.rot * l);
      }
      for (int k = 0; k < 3; ++k) {
        const DVec3 ax = b.rot.col(k);
        const double h = xf::get(col.half, k);
        p.planes.push_back({ax, dot(ax, p.c) + h});
        p.planes.push_back({-ax, -dot(ax, p.c) + h});
      }
      for (const DVec3& v : p.verts) p.box.add(v);
      break;
    }
    case Shape::Convex: {
      const Hull& h = *col.hull;
      for (const DVec3& q : h.points) p.verts.push_back(to_world(b, q));
      for (size_t f = 0; f < h.normals.size(); ++f) {
        const DVec3 n = b.rot * h.normals[f];
        p.planes.push_back({n, h.offsets[f] + dot(n, b.pos)});
      }
      for (const DVec3& v : p.verts) p.box.add(v);
      p.c = p.box.center();
      break;
    }
    case Shape::Mesh: {
      p.mesh = col.mesh.get();
      if (p.mesh) {
        // 움직이지 않는 몸체: 상자는 꼭짓점을 월드로 옮겨 잰다
        for (const DVec3& c : p.mesh->bounds.corners()) p.box.add(to_world(b, c));
      }
      break;
    }
  }
  return p;
}

bool overlap(const xf::Box& a, const xf::Box& b, double m) {
  return a.lo.x <= b.hi.x + m && b.lo.x <= a.hi.x + m && a.lo.y <= b.hi.y + m && b.lo.y <= a.hi.y + m &&
         a.lo.z <= b.hi.z + m && b.lo.z <= a.hi.z + m;
}

// 점이 볼록 안이면 가장 얕은 면 (깊이 > 0)
bool inside(const std::vector<Plane>& planes, DVec3 q, DVec3* n, double* depth) {
  double best = -1e300;
  const Plane* bp = nullptr;
  for (const Plane& pl : planes) {
    const double s = dot(pl.n, q) - pl.off;
    if (s >= 0) return false;
    if (s > best) {
      best = s;
      bp = &pl;
    }
  }
  if (!bp) return false;
  *n = bp->n;
  *depth = -best;
  return true;
}

// 상자 위 가장 가까운 점
DVec3 closest_on_box(const Posed& b, DVec3 q, bool* in) {
  const DVec3 d = q - b.c;
  DVec3 r = b.c;
  *in = true;
  for (int k = 0; k < 3; ++k) {
    const DVec3 ax = b.axes.col(k);
    const double h = xf::get(b.half, k);
    double s = dot(d, ax);
    if (s > h) {
      s = h;
      *in = false;
    } else if (s < -h) {
      s = -h;
      *in = false;
    }
    r = r + ax * s;
  }
  return r;
}

struct Out {
  std::vector<Contact>& list;
  int a, b;
  void add(DVec3 point, DVec3 normal, double depth) { list.push_back({a, b, point, normal, depth}); }
};

// 구(A)와 볼록·상자(B). 법선은 B에서 A
void sphere_poly(const Posed& s, const Posed& p, Out& out) {
  if (p.shape == Shape::Box) {
    bool in = false;
    const DVec3 q = closest_on_box(p, s.c, &in);
    if (!in) {
      const DVec3 d = s.c - q;
      const double l = length(d);
      if (l >= s.r || l < 1e-12) return;
      out.add(q, d * (1.0 / l), s.r - l);
      return;
    }
  }
  double best = -1e300;
  const Plane* bp = nullptr;
  for (const Plane& pl : p.planes) {
    const double v = dot(pl.n, s.c) - pl.off;
    if (v > best) {
      best = v;
      bp = &pl;
    }
  }
  if (!bp || best >= s.r) return;
  out.add(s.c - bp->n * best, bp->n, s.r - best);
}

void poly_poly(const Posed& a, const Posed& b, Out& out) {
  // 면 법선 축으로 분리 축 검사: 가장 적게 겹친 축 하나를 모든 접촉의 법선으로 쓴다 (모서리에서 옆으로 튀지 않게)
  auto extent = [](const std::vector<DVec3>& vs, DVec3 n, double* lo, double* hi) {
    *lo = 1e300;
    *hi = -1e300;
    for (const DVec3& v : vs) {
      const double s = dot(v, n);
      *lo = std::min(*lo, s);
      *hi = std::max(*hi, s);
    }
  };
  double best = 1e300;
  DVec3 axis{0, 1, 0};
  auto test = [&](DVec3 n) {
    double alo, ahi, blo, bhi;
    extent(a.verts, n, &alo, &ahi);
    extent(b.verts, n, &blo, &bhi);
    const double o1 = bhi - alo;  // A가 n 쪽에 있을 때 겹침
    const double o2 = ahi - blo;  // A가 -n 쪽
    if (o1 <= 0 || o2 <= 0) return false;
    if (o1 < best) {
      best = o1;
      axis = n;
    }
    if (o2 < best) {
      best = o2;
      axis = -n;
    }
    return true;
  };
  for (const Plane& pl : b.planes)
    if (!test(pl.n)) return;
  for (const Plane& pl : a.planes)
    if (!test(pl.n)) return;
  double alo, ahi, blo, bhi;
  extent(a.verts, axis, &alo, &ahi);
  extent(b.verts, axis, &blo, &bhi);
  // 옆면 위에 딱 놓인 꼭짓점(면이 맞닿은 모서리)도 넣도록 조금 너그럽게
  auto near_inside = [](const std::vector<Plane>& planes, DVec3 q) {
    constexpr double kTol = 0.01;
    for (const Plane& pl : planes)
      if (dot(pl.n, q) - pl.off > kTol) return false;
    return true;
  };
  const size_t start = out.list.size();
  for (const DVec3& v : a.verts) {
    const double d = bhi - dot(v, axis);
    if (d > 0 && near_inside(b.planes, v)) out.add(v, axis, d);
  }
  for (const DVec3& v : b.verts) {
    const double d = dot(v, axis) - alo;
    if (d > 0 && near_inside(a.planes, v)) out.add(v, axis, d);
  }
  if (out.list.size() == start) {
    // 꼭짓점이 서로 안 들어간 겹침 (모서리끼리): 가운데 사이 점 하나
    const DVec3 mid = (a.c + b.c) * 0.5;
    out.add(mid - axis * (best * 0.5), axis, best);
  }
  // 너무 많으면 깊은 것부터 12개
  if (out.list.size() - start > 12) {
    std::sort(out.list.begin() + std::ptrdiff_t(start), out.list.end(),
              [](const Contact& x, const Contact& y) { return x.depth > y.depth; });
    out.list.resize(start + 12);
  }
}

template <class Fn>
void each_triangle(const Posed& m, const xf::Box& near, Fn&& fn) {
  const TriMesh& tm = *m.mesh;
  const Body& b = *m.body;
  // 월드 상자를 몸체 기준으로 옮겨 삼각형을 거른다
  xf::Box local;
  const M3 rt = b.rot.transposed();
  for (const DVec3& c : near.corners()) local.add(rt * (c - b.pos));
  for (size_t i = 0; i + 2 < tm.idx.size(); i += 3) {
    const DVec3& a = tm.v[tm.idx[i]];
    const DVec3& c1 = tm.v[tm.idx[i + 1]];
    const DVec3& c2 = tm.v[tm.idx[i + 2]];
    if (std::max({a.x, c1.x, c2.x}) < local.lo.x || std::min({a.x, c1.x, c2.x}) > local.hi.x) continue;
    if (std::max({a.y, c1.y, c2.y}) < local.lo.y || std::min({a.y, c1.y, c2.y}) > local.hi.y) continue;
    if (std::max({a.z, c1.z, c2.z}) < local.lo.z || std::min({a.z, c1.z, c2.z}) > local.hi.z) continue;
    fn(to_world(b, a), to_world(b, c1), to_world(b, c2));
  }
}

void sphere_mesh(const Posed& s, const Posed& m, Out& out) {
  if (!m.mesh) return;
  int added = 0;
  each_triangle(m, s.box, [&](DVec3 a, DVec3 b, DVec3 c) {
    if (added >= 8) return;
    const DVec3 q = closest_on_triangle(s.c, a, b, c);
    const DVec3 d = s.c - q;
    const double l = length(d);
    if (l >= s.r) return;
    DVec3 n = l > 1e-9 ? d * (1.0 / l) : normalize(cross(b - a, c - a));
    out.add(q, n, s.r - l);
    ++added;
  });
}

void poly_mesh(const Posed& p, const Posed& m, Out& out) {
  if (!m.mesh) return;
  const double thick = std::max(0.05, std::min({p.box.size().x, p.box.size().y, p.box.size().z}) * 0.5);
  const size_t start = out.list.size();
  each_triangle(m, p.box, [&](DVec3 a, DVec3 b, DVec3 c) {
    DVec3 n = cross(b - a, c - a);
    const double nl = length(n);
    if (nl < 1e-12) return;
    n = n * (1.0 / nl);
    // 몸체 가운데 쪽을 바깥으로 (양면)
    if (dot(p.c - a, n) < 0) n = -n;
    for (const DVec3& v : p.verts) {
      const double s = dot(v - a, n);
      if (s >= 0 || s < -thick) continue;
      const DVec3 q = v - n * s;
      // 삼각형 안인가 (무게중심 좌표)
      const DVec3 c0 = cross(b - a, q - a), c1 = cross(c - b, q - b), c2 = cross(a - c, q - c);
      const double s0 = dot(c0, n), s1 = dot(c1, n), s2 = dot(c2, n);
      const bool in = (s0 >= -1e-9 && s1 >= -1e-9 && s2 >= -1e-9) || (s0 <= 1e-9 && s1 <= 1e-9 && s2 <= 1e-9);
      if (in) out.add(v, n, -s);
    }
    DVec3 pn;
    double d = 0;
    for (const DVec3& v : {a, b, c})
      if (inside(p.planes, v, &pn, &d)) out.add(v, -pn, d);
  });
  if (out.list.size() - start > 12) {
    std::sort(out.list.begin() + std::ptrdiff_t(start), out.list.end(),
              [](const Contact& x, const Contact& y) { return x.depth > y.depth; });
    out.list.resize(start + 12);
  }
}

// i(움직임)와 j의 접촉. 법선은 j에서 i
void collide(const Posed& pi, const Posed& pj, Out& out) {
  const Shape a = pi.shape, b = pj.shape;
  const bool apoly = a == Shape::Box || a == Shape::Convex, bpoly = b == Shape::Box || b == Shape::Convex;
  if (a == Shape::Sphere && b == Shape::Sphere) {
    const DVec3 d = pi.c - pj.c;
    const double l = length(d);
    if (l >= pi.r + pj.r) return;
    const DVec3 n = l > 1e-9 ? d * (1.0 / l) : DVec3{0, 1, 0};
    out.add(pj.c + n * pj.r, n, pi.r + pj.r - l);
  } else if (a == Shape::Sphere && bpoly) {
    sphere_poly(pi, pj, out);
  } else if (apoly && b == Shape::Sphere) {
    const size_t s = out.list.size();
    sphere_poly(pj, pi, out);
    for (size_t k = s; k < out.list.size(); ++k) {
      out.list[k].normal = -out.list[k].normal;
      out.list[k].point = out.list[k].point - out.list[k].normal * out.list[k].depth;
    }
  } else if (apoly && bpoly) {
    poly_poly(pi, pj, out);
  } else if (a == Shape::Sphere && b == Shape::Mesh) {
    sphere_mesh(pi, pj, out);
  } else if (apoly && b == Shape::Mesh) {
    poly_mesh(pi, pj, out);
  }
}

DVec3 ground_normal(const std::function<double(double, double)>& g, double x, double z) {
  if (!g) return {0, 1, 0};
  const double h = 0.25;
  const double gx0 = g(x - h, z), gx1 = g(x + h, z), gz0 = g(x, z - h), gz1 = g(x, z + h);
  if (std::isnan(gx0) || std::isnan(gx1) || std::isnan(gz0) || std::isnan(gz1)) return {0, 1, 0};
  return normalize({(gx0 - gx1) / (2 * h), 1.0, (gz0 - gz1) / (2 * h)});
}

void ground_contacts(const World& w, const Posed& p, int i, std::vector<Contact>& list) {
  if (!w.has_ground) return;
  auto height = [&](double x, double z) { return w.ground ? w.ground(x, z) : 0.0; };
  auto test = [&](DVec3 q) {
    const double g = height(q.x, q.z);
    if (std::isnan(g) || q.y >= g) return;
    const DVec3 n = ground_normal(w.ground, q.x, q.z);
    list.push_back({i, -1, q, n, (g - q.y) * n.y});
  };
  if (p.shape == Shape::Sphere) {
    const double g = height(p.c.x, p.c.z);
    if (std::isnan(g) || p.c.y - p.r >= g + 0.5) return;
    const DVec3 n = ground_normal(w.ground, p.c.x, p.c.z);
    // 땅을 평면으로 보고 구 가운데까지 거리
    const double dist = (p.c.y - g) * n.y;
    if (dist >= p.r) return;
    list.push_back({i, -1, p.c - n * dist, n, p.r - dist});
    return;
  }
  for (const DVec3& v : p.verts) test(v);
}

M3 inv_inertia_world(const Body& b) {
  if (!b.dynamic) return M3{{{0, 0, 0}, {0, 0, 0}, {0, 0, 0}}};
  M3 d{{{b.inv_inertia_local.x, 0, 0}, {0, b.inv_inertia_local.y, 0}, {0, 0, b.inv_inertia_local.z}}};
  return b.rot * d * b.rot.transposed();
}

DVec3 core_center(const Body& b) {
  const Collider& c = b.col;
  if (c.shape == Shape::Sphere || !c.hull || c.hull->points.empty()) return c.center;
  DVec3 m{0, 0, 0};
  for (const DVec3& q : c.hull->points) m = m + q;
  return m * (1.0 / double(c.hull->points.size()));
}
// 몸체 안에 드는 가장 큰 공 (빠른 몸체의 길을 볼 때)
double core_radius(const Body& b) {
  const Collider& c = b.col;
  if (c.shape == Shape::Sphere) return c.radius;
  if (c.hull && !c.hull->offsets.empty()) {
    const DVec3 m = core_center(b);
    double r = 1e300;
    for (size_t f = 0; f < c.hull->normals.size(); ++f) r = std::min(r, c.hull->offsets[f] - dot(c.hull->normals[f], m));
    return std::max(1e-3, r);
  }
  return std::max(1e-3, std::min({c.half.x, c.half.y, c.half.z}));
}

void orthonormalize(M3& r) {
  DVec3 x = normalize(r.col(0));
  DVec3 y = r.col(1);
  y = normalize(y - x * dot(x, y));
  const DVec3 z = cross(x, y);
  for (int i = 0; i < 3; ++i) {
    r.m[i][0] = xf::get(x, i);
    r.m[i][1] = xf::get(y, i);
    r.m[i][2] = xf::get(z, i);
  }
}

}  // namespace

Hull convex_hull(std::span<const DVec3> input, int max_points) {
  Hull out;
  std::vector<DVec3> p = pick_points(input, std::max(8, max_points));
  if (p.size() < 4) return out;
  xf::Box bb;
  for (const DVec3& q : p) bb.add(q);
  const double scale = std::max(1e-9, length(bb.size()));
  const double eps = scale * 1e-7;
  // 처음 사면체
  size_t i0 = 0;
  for (size_t k = 1; k < p.size(); ++k)
    if (p[k].x < p[i0].x) i0 = k;
  size_t i1 = i0;
  double best = 0;
  for (size_t k = 0; k < p.size(); ++k)
    if (double d = length(p[k] - p[i0]); d > best) {
      best = d;
      i1 = k;
    }
  if (best < eps) return out;
  size_t i2 = i0;
  best = 0;
  for (size_t k = 0; k < p.size(); ++k)
    if (double d = length(cross(p[i1] - p[i0], p[k] - p[i0])); d > best) {
      best = d;
      i2 = k;
    }
  if (best < eps * scale) return out;
  const DVec3 pn = normalize(cross(p[i1] - p[i0], p[i2] - p[i0]));
  size_t i3 = i0;
  best = 0;
  for (size_t k = 0; k < p.size(); ++k)
    if (double d = std::abs(dot(p[k] - p[i0], pn)); d > best) {
      best = d;
      i3 = k;
    }
  if (best < eps * 10) return out;  // 납작하다
  std::vector<Face> faces;
  const int a = int(i0), b = int(i1), c = int(i2), d = int(i3);
  const DVec3 centroid = (p[i0] + p[i1] + p[i2] + p[i3]) * 0.25;
  auto add = [&](int x, int y, int z) {
    Face f = make_face(p, x, y, z);
    if (dot(f.n, centroid) - f.off > 0) f = make_face(p, x, z, y);
    faces.push_back(f);
  };
  add(a, b, c);
  add(a, b, d);
  add(a, c, d);
  add(b, c, d);
  std::vector<bool> used(p.size(), false);
  used[i0] = used[i1] = used[i2] = used[i3] = true;
  for (size_t k = 0; k < p.size(); ++k) {
    if (used[k]) continue;
    std::vector<size_t> vis;
    for (size_t f = 0; f < faces.size(); ++f)
      if (faces[f].alive && dot(faces[f].n, p[k]) - faces[f].off > eps) vis.push_back(f);
    if (vis.empty()) continue;
    std::set<std::pair<int, int>> edges;
    for (size_t f : vis) {
      const Face& fc = faces[f];
      edges.insert({fc.a, fc.b});
      edges.insert({fc.b, fc.c});
      edges.insert({fc.c, fc.a});
    }
    for (size_t f : vis) faces[f].alive = false;
    for (const auto& [e0, e1] : edges)
      if (!edges.count({e1, e0})) faces.push_back(make_face(p, e0, e1, int(k)));
    used[k] = true;
    if (faces.size() > 20000) break;
  }
  // 쓰는 점만 남긴다
  std::vector<int> remap(p.size(), -1);
  for (const Face& f : faces) {
    if (!f.alive) continue;
    for (int v : {f.a, f.b, f.c})
      if (remap[size_t(v)] < 0) {
        remap[size_t(v)] = int(out.points.size());
        out.points.push_back(p[size_t(v)]);
      }
    out.faces.push_back({remap[size_t(f.a)], remap[size_t(f.b)], remap[size_t(f.c)]});
    out.normals.push_back(f.n);
    out.offsets.push_back(f.off);
  }
  // 모서리: 이웃한 두 면이 거의 같은 평면이면 뺀다 (상자의 대각선)
  std::map<std::pair<int, int>, std::vector<size_t>> by_edge;
  for (size_t f = 0; f < out.faces.size(); ++f) {
    const auto& t = out.faces[f];
    for (int e = 0; e < 3; ++e) {
      const int x = t[size_t(e)], y = t[size_t((e + 1) % 3)];
      by_edge[{std::min(x, y), std::max(x, y)}].push_back(f);
    }
  }
  for (const auto& [e, fs] : by_edge) {
    if (fs.size() == 2 && dot(out.normals[fs[0]], out.normals[fs[1]]) > 0.9999) continue;
    out.edges.push_back(e);
  }
  return out;
}

namespace {
// 꺼 둔 몸체는 나무에서 빼고 상자는 아무것도 닿지 않는 먼 곳에 둔다: 가까운 짝, 광선, 질의가 모두 여기서 시작한다
xf::Box tree_box(const Body& b) {
  if (!b.off) return world_bounds(b);
  const DVec3 p{1e12, 1e12, 1e12};
  return {p, p};
}
}  // namespace

void World::touch(size_t i) {
  boxes[i] = tree_box(bodies[i]);
  if (bodies[i].off) tree.remove(uint32_t(i));
  else tree.move(uint32_t(i), boxes[i]);
}

void attach(Joint& j, const Body* a, const Body* b, DVec3 point, const M3& frame) {
  const auto side = [&](const Body* o, DVec3& at, M3& f) {
    at = o ? o->rot.transposed() * (point - o->pos) : point;
    f = o ? o->rot.transposed() * frame : frame;
  };
  side(a, j.at_a, j.frame_a);
  side(b, j.at_b, j.frame_b);
  j.warm = {};
}

void World::wake(size_t i) {
  if (i >= bodies.size()) return;
  const auto up = [](Body& b) {
    b.sleeping = false;
    b.still = 0;
  };
  up(bodies[i]);
  if (!bodies[i].jointed || island_.size() != bodies.size()) return;
  for (size_t k = 0; k < bodies.size(); ++k)
    if (island_[k] == island_[i]) up(bodies[k]);
}

void World::prepare() {
  // 관절로 이어진 무리: 함께 잠들고 함께 깬다 (멈춘 몸체는 무리를 잇지 않는다)
  island_.resize(bodies.size());
  for (size_t i = 0; i < bodies.size(); ++i) {
    island_[i] = int(i);
    bodies[i].jointed = false;
  }
  apart_.clear();
  was_.clear();
  const auto top = [&](int i) {
    while (island_[size_t(i)] != i) i = island_[size_t(i)] = island_[size_t(island_[size_t(i)])];
    return i;
  };
  for (const Joint& j : joints) {
    if (j.broken) continue;
    for (const int i : {j.a, j.b})
      if (i >= 0) bodies[size_t(i)].jointed = true;
    if (j.a < 0 || j.b < 0) continue;
    if (!j.collide) apart_.push_back(uint64_t(std::min(j.a, j.b)) << 32 | uint64_t(std::max(j.a, j.b)));
    if (bodies[size_t(j.a)].dynamic && bodies[size_t(j.b)].dynamic) island_[size_t(top(j.a))] = top(j.b);
  }
  for (size_t i = 0; i < bodies.size(); ++i) island_[i] = top(int(i));
  for (const auto& [a, b] : apart) apart_.push_back(uint64_t(std::min(a, b)) << 32 | uint64_t(std::max(a, b)));
  std::sort(apart_.begin(), apart_.end());
  boxes.clear();
  for (size_t i = 0; i < bodies.size(); ++i) boxes.push_back(tree_box(bodies[i]));
  tree.build(boxes);
  for (size_t i = 0; i < bodies.size(); ++i)
    if (bodies[i].off) tree.remove(uint32_t(i));
  for (Body& b : bodies) {
    if (!b.dynamic) {
      b.inv_mass = 0;
      b.inv_inertia_local = {0, 0, 0};
      continue;
    }
    const double m = std::max(1e-4, b.mass);
    b.inv_mass = 1.0 / m;
    DVec3 ext{1, 1, 1};  // 상자 전체 크기
    const Collider& c = b.col;
    if (c.shape == Shape::Sphere) {
      const double i = 0.4 * m * c.radius * c.radius;
      b.inv_inertia_local = {1 / i, 1 / i, 1 / i};
      continue;
    }
    if (c.shape == Shape::Box) {
      ext = c.half * 2.0;
    } else if (c.hull && !c.hull->points.empty()) {
      xf::Box hb;
      for (const DVec3& q : c.hull->points) hb.add(q);
      ext = hb.size();
    } else {
      ext = c.half * 2.0;
    }
    const double x2 = ext.x * ext.x, y2 = ext.y * ext.y, z2 = ext.z * ext.z;
    const DVec3 I{m / 12 * (y2 + z2), m / 12 * (x2 + z2), m / 12 * (x2 + y2)};
    b.inv_inertia_local = {1 / std::max(1e-9, I.x), 1 / std::max(1e-9, I.y), 1 / std::max(1e-9, I.z)};
  }
}

void World::step(double dt) {
  if (dt <= 0) return;
  const size_t n = bodies.size();
  if (boxes.size() != n || recut_) prepare();  // 끊어진 관절은 다음 단계부터 서로 부딪힌다
  recut_ = false;
  // 1. 중력과 준 힘
  for (Body& b : bodies) {
    if (!b.dynamic || b.off) continue;
    if (b.force != DVec3{} || b.torque != DVec3{}) {
      b.sleeping = false;
      b.still = 0;
      b.vel = b.vel + b.force * (b.inv_mass * dt);
      b.ang = b.ang + inv_inertia_world(b) * b.torque * dt;
      b.force = b.torque = {0, 0, 0};
    }
    if (!b.sleeping) b.vel = b.vel + gravity * (b.gravity * dt);
  }
  // 2. 접촉
  static thread_local std::vector<int> slot;
  static thread_local std::vector<uint32_t> near;
  std::deque<Posed> posed;  // 가까운 짝이 있는 몸체만 월드로 옮긴다
  slot.assign(n, -1);
  auto at = [&](size_t i) -> const Posed& {
    if (slot[i] < 0) {
      slot[i] = int(posed.size());
      posed.push_back(pose(bodies[i]));
    }
    return posed[size_t(slot[i])];
  };
  contacts.clear();
  for (size_t i = 0; i < n; ++i) {
    const Body& bi = bodies[i];
    if (!bi.dynamic || bi.off) continue;
    if (!bi.sleeping) ground_contacts(*this, at(i), int(i), contacts);
    near.clear();
    xf::Box around = boxes[i];
    around.lo = around.lo - DVec3{0.02, 0.02, 0.02};
    around.hi = around.hi + DVec3{0.02, 0.02, 0.02};
    tree.query(around, near);
    std::sort(near.begin(), near.end());  // 푸는 차례는 늘 같게
    for (const size_t j : near) {
      if (j == i) continue;
      const Body& bj = bodies[j];
      if (bj.dynamic && j < i) continue;  // 둘 다 움직이면 한 번만
      if (bi.sleeping && (!bj.dynamic || bj.sleeping) && !bj.kinematic) continue;
      if (!overlap(boxes[i], boxes[j], 0.02) || !meets(bi, bj)) continue;
      if (bi.jointed && bj.jointed && std::binary_search(apart_.begin(), apart_.end(), uint64_t(std::min(i, j)) << 32 | uint64_t(std::max(i, j)))) continue;
      Out out{contacts, int(i), int(j)};
      collide(at(i), at(j), out);
    }
  }
  // 잠든 몸체를 깨운다 (깨어 움직이는 몸체가 닿으면)
  for (const Contact& c : contacts) {
    if (c.b < 0) continue;
    Body& a = bodies[size_t(c.a)];
    Body& b = bodies[size_t(c.b)];
    if (b.kinematic && a.sleeping && (length(b.vel) > 1e-6 || length(b.ang) > 1e-6)) {
      a.sleeping = false;
      a.still = 0;
      continue;
    }
    if (!a.dynamic || !b.dynamic) continue;
    if (a.sleeping != b.sleeping) {
      Body& awake = a.sleeping ? b : a;
      if (length(awake.vel) > sleep_speed * 2 || length(awake.ang) > sleep_speed * 2) {
        a.sleeping = b.sleeping = false;
        a.still = b.still = 0;
      }
    }
  }
  if (!joints.empty()) {  // 이어진 무리에 깨어 움직이는 것이 있으면 모두 깬다
    static thread_local std::vector<uint8_t> up;
    up.assign(n, 0);
    for (size_t i = 0; i < n; ++i)
      if (bodies[i].jointed && bodies[i].dynamic && !bodies[i].sleeping && !bodies[i].off) up[size_t(island_[i])] = 1;
    for (const Joint& j : joints) {
      if (j.broken || j.a < 0) continue;
      const Body* o = j.b < 0 ? nullptr : &bodies[size_t(j.b)];
      const bool pushed = (j.motor_max > 0 && std::abs(j.motor) > 1e-9) || (o && o->kinematic && (length(o->vel) > 1e-6 || length(o->ang) > 1e-6)) ||
                          (bodies[size_t(j.a)].kinematic && (length(bodies[size_t(j.a)].vel) > 1e-6 || length(bodies[size_t(j.a)].ang) > 1e-6));
      if (!pushed) continue;
      for (const int i : {j.a, j.b})
        if (i >= 0 && bodies[size_t(i)].dynamic) up[size_t(island_[size_t(i)])] = 1;
    }
    for (size_t i = 0; i < n; ++i)
      if (bodies[i].jointed && bodies[i].sleeping && up[size_t(island_[i])]) {
        bodies[i].sleeping = false;
        bodies[i].still = 0;
      }
  }
  // 3. 속도 풀기
  struct Row {
    DVec3 ra, rb, n, t1, t2;
    double mn, mt1, mt2, bias, bounce, mu;
    double jn = 0, jt1 = 0, jt2 = 0;
    double vn0 = 0;
  };
  std::vector<Row> rows(contacts.size());
  static thread_local std::vector<M3> invI;
  invI.resize(n);
  for (size_t k = 0; k < n; ++k)
    if (bodies[k].dynamic && !bodies[k].sleeping) invI[k] = inv_inertia_world(bodies[k]);
    else invI[k] = M3{{{0, 0, 0}, {0, 0, 0}, {0, 0, 0}}};
  static const Body kGround = [] {
    Body g;
    g.dynamic = false;
    g.friction = 0.6;
    return g;
  }();
  static const M3 kZero{{{0, 0, 0}, {0, 0, 0}, {0, 0, 0}}};
  auto body = [&](int i) -> const Body& { return i < 0 ? kGround : bodies[size_t(i)]; };
  auto inv = [&](int i) -> const M3& { return i < 0 ? kZero : invI[size_t(i)]; };
  auto vel_at = [&](int i, DVec3 r) {
    if (i < 0) return DVec3{0, 0, 0};
    const Body& b = bodies[size_t(i)];
    return b.vel + cross(b.ang, r);
  };
  auto eff = [&](int ia, int ib, DVec3 ra, DVec3 rb, DVec3 d) {
    const Body& A = body(ia);
    const Body& B = body(ib);
    double k = A.inv_mass + B.inv_mass;
    k += dot(cross(inv(ia) * cross(ra, d), ra), d);
    k += dot(cross(inv(ib) * cross(rb, d), rb), d);
    return k > 1e-12 ? 1.0 / k : 0.0;
  };
  const auto pair_key = [](const Contact& c) { return uint64_t(uint32_t(c.a + 1)) << 32 | uint32_t(c.b + 1); };
  constexpr double kSlop = 0.005, kBeta = 0.2, kBiasMax = 2.0;
  for (size_t k = 0; k < contacts.size(); ++k) {
    const Contact& c = contacts[k];
    Row& r = rows[k];
    const Body& A = body(c.a);
    const Body& B = body(c.b);
    r.n = c.normal;
    r.ra = c.point - A.pos;
    r.rb = c.b < 0 ? DVec3{0, 0, 0} : c.point - B.pos;
    const DVec3 tseed = std::abs(r.n.y) < 0.9 ? DVec3{0, 1, 0} : DVec3{1, 0, 0};
    r.t1 = normalize(cross(r.n, tseed));
    r.t2 = cross(r.n, r.t1);
    r.mn = eff(c.a, c.b, r.ra, r.rb, r.n);
    r.mt1 = eff(c.a, c.b, r.ra, r.rb, r.t1);
    r.mt2 = eff(c.a, c.b, r.ra, r.rb, r.t2);
    r.mu = std::sqrt(std::max(0.0, A.friction) * std::max(0.0, B.friction));
    const double vn = dot(vel_at(c.a, r.ra) - vel_at(c.b, r.rb), r.n);
    r.vn0 = vn;
    const double e = std::max(A.restitution, B.restitution);
    const double bounce = vn < -1.0 ? -e * vn : 0.0;
    r.bounce = bounce;
    r.bias = std::max(bounce, std::min(kBiasMax, kBeta / dt * std::max(0.0, c.depth - kSlop)));
  }
  auto apply = [&](int i, DVec3 r, DVec3 j) {
    if (i < 0) return;
    Body& b = bodies[size_t(i)];
    if (!b.dynamic) return;
    b.vel = b.vel + j * b.inv_mass;
    b.ang = b.ang + invI[size_t(i)] * cross(r, j);
  };
  // 관절마다 줄 여러 개: 한 방향의 빠르기를 bias로 맞춘다. soft는 스프링 (충격량에 비례해 물러선다)
  struct Hold {
    DVec3 ra, rb, d;
    bool turn = false;  // 도는 줄 (d는 축)
    bool real = false;  // bias가 자리를 고치는 값이 아니라 진짜 빠르기·힘이다 (모터, 스프링)
    int joint = 0, slot = 0;
    double m = 0, bias = 0, soft = 0, lo = -1e300, hi = 1e300, j = 0;
  };
  static thread_local std::vector<Hold> holds;
  holds.clear();
  for (size_t k = 0; k < joints.size(); ++k) {
    Joint& J = joints[k];
    J.force = 0;
    if (J.broken || J.a < 0 || bodies[size_t(J.a)].off || (J.b >= 0 && bodies[size_t(J.b)].off)) continue;
    const Body& A = body(J.a);
    const Body& B = body(J.b);
    if ((!A.dynamic || A.sleeping) && (!B.dynamic || B.sleeping)) continue;
    const DVec3 pa = A.pos + A.rot * J.at_a, pb = J.b < 0 ? J.at_b : B.pos + B.rot * J.at_b;
    const M3 fa = A.rot * J.frame_a, fb = J.b < 0 ? J.frame_b : B.rot * J.frame_b;
    const DVec3 gap = pa - pb;
    const DVec3 rb0 = J.b < 0 ? DVec3{0, 0, 0} : pb - B.pos;
    constexpr double kPull = 0.2,  kPullMax = 8;
    int row = 0;
    const auto add = [&](DVec3 d, bool turn, double error, DVec3 ra, DVec3 rb, double lo, double hi) -> Hold& {
      Hold h;
      h.d = d, h.turn = turn, h.ra = ra, h.rb = rb, h.lo = lo, h.hi = hi;
      h.joint = int(k), h.slot = row;
      double w = 0;
      if (turn) w = dot(inv(J.a) * d, d) + dot(inv(J.b) * d, d);
      else {
        const double e = eff(J.a, J.b, ra, rb, d);
        w = e > 0 ? 1 / e : 0;
      }
      h.m = w > 1e-12 ? 1 / w : 0;
      h.bias = std::clamp(-kPull / dt * error, -kPullMax, kPullMax);
      h.j = std::clamp(J.warm[size_t(row)], lo * dt, hi * dt);
      holds.push_back(h);
      return holds.back();
    };
    // soft: k·c의 스프링을 음해법으로. error는 지금 늘어난 만큼
    const auto spring = [&](Hold& h, double error, double kk, double cc) {
      const double g = dt * (cc + dt * kk);
      h.real = true;
      h.soft = g > 1e-12 ? 1 / g : 0;
      h.bias = -error * dt * kk * h.soft;
      const double w = (h.m > 0 ? 1 / h.m : 0) + h.soft;
      h.m = g > 1e-12 && w > 1e-12 ? 1 / w : 0;
    };
    const double inf = 1e300;
    const DVec3 ax = fa.col(0), bx = fb.col(0);
    const DVec3 axis_error = cross(bx, ax);  // 작은 각에서 a가 b보다 더 돈 만큼 (축이 어긋난 것만)
    const auto lock_point = [&] {
      for (int i = 0; i < 3; ++i, ++row) {
        const DVec3 d{i == 0 ? 1.0 : 0.0, i == 1 ? 1.0 : 0.0, i == 2 ? 1.0 : 0.0};
        add(d, false, xf::get(gap, i), pa - A.pos, rb0, -inf, inf);
      }
    };
    const auto lock_turn = [&] {
      // b에서 a로 돈 만큼 (월드 벡터)
      DVec3 e = (cross(fb.col(0), fa.col(0)) + cross(fb.col(1), fa.col(1)) + cross(fb.col(2), fa.col(2))) * 0.5;
      for (int i = 0; i < 3; ++i, ++row) {
        const DVec3 d{i == 0 ? 1.0 : 0.0, i == 1 ? 1.0 : 0.0, i == 2 ? 1.0 : 0.0};
        add(d, true, xf::get(e, i), {}, {}, -inf, inf);
      }
    };
    const auto twist_angle = [&] {  // 축 둘레로 돈 각
      const DVec3 y = fa.col(1) - bx * dot(fa.col(1), bx);
      return std::atan2(dot(y, fb.col(2)), dot(y, fb.col(1)));
    };
    // 한 축의 한계·모터·되돌리는 스프링
    const auto along = [&](DVec3 d, bool turn, double value, double limit, DVec3 ra, DVec3 rb) {
      if (J.motor_max > 0) {
        Hold& h = add(d, turn, 0, ra, rb, -J.motor_max, J.motor_max);
        h.bias = J.motor;
        h.real = true;
      }
      ++row;
      if (J.limited) {
        if (value < J.lo + limit) add(d, turn, 0, ra, rb, 0, inf).bias = std::min(kPullMax, (J.lo - value) * (value < J.lo ? kPull : 1.0) / dt);
        ++row;
        if (value > J.hi - limit) add(d, turn, 0, ra, rb, -inf, 0).bias = std::max(-kPullMax, (J.hi - value) * (value > J.hi ? kPull : 1.0) / dt);
        ++row;
      } else {
        row += 2;
      }
    };
    const DVec3 va = vel_at(J.a, pa - A.pos), vb = vel_at(J.b, rb0);
    const DVec3 spin = A.ang - (J.b < 0 ? DVec3{0, 0, 0} : B.ang);
    switch (J.type) {
      case JointType::Fixed:
        lock_point();
        lock_turn();
        break;
      case JointType::Hinge: {
        lock_point();
        for (const DVec3& d : {fb.col(1), fb.col(2)}) add(d, true, dot(axis_error, d), {}, {}, -inf, inf), ++row;
        // 한 바퀴를 넘겨도 이어지게 지난 값에서 가까운 각으로
        J.value += std::remainder(twist_angle() - J.value, 2 * std::numbers::pi);
        J.speed = dot(spin, bx);
        if (J.pose > 0 && !(J.motor_max > 0)) {
          spring(add(bx, true, 0, {}, {}, -inf, inf), J.value, J.pose, J.pose_damping);
        }
        along(bx, true, J.value, 0.1, {}, {});
        break;
      }
      case JointType::Ball: {
        lock_point();
        const double open = std::atan2(length(axis_error), dot(ax, bx));
        J.speed = length(spin);
        J.value = open;
        if (J.limited && open > J.hi - 0.1 && length(axis_error) > 1e-9)
          add(normalize(axis_error), true, 0, {}, {}, -inf, 0).bias = std::max(-kPullMax, (J.hi - open) * (open > J.hi ? kPull : 1.0) / dt);
        ++row;
        if (J.twist >= 0) {
          // 벌어진 만큼을 가장 짧게 되돌린 뒤 축 둘레로 돈 각. 그 빠르기는 두 축의 가운데 둘레로 잰다
          const double c = std::max(0.05, 1 + dot(ax, bx));
          const DVec3 v = cross(ax, bx), y = fa.col(1), y1 = y + cross(v, y) + cross(v, cross(v, y)) * (1 / c), mid = (ax + bx) * (1 / c);
          const double t = std::atan2(dot(y1, fb.col(2)), dot(y1, fb.col(1)));
          if (t > J.twist - 0.1) add(mid, true, 0, {}, {}, -inf, 0).bias = std::max(-kPullMax, (J.twist - t) * (t > J.twist ? kPull : 1.0) / dt);
          ++row;
          if (t < -J.twist + 0.1) add(mid, true, 0, {}, {}, 0, inf).bias = std::min(kPullMax, (-J.twist - t) * (t < -J.twist ? kPull : 1.0) / dt);
          ++row;
        } else {
          row += 2;
        }
        if (J.pose > 0 || J.pose_damping > 0) {
          const DVec3 e = (cross(fb.col(0), fa.col(0)) + cross(fb.col(1), fa.col(1)) + cross(fb.col(2), fa.col(2))) * 0.5;
          for (int i = 0; i < 3; ++i, ++row) spring(add({i == 0 ? 1.0 : 0.0, i == 1 ? 1.0 : 0.0, i == 2 ? 1.0 : 0.0}, true, 0, {}, {}, -inf, inf), xf::get(e, i), J.pose, J.pose_damping);
        }
        break;
      }
      case JointType::Slider: {
        const DVec3 arm = pa - (J.b < 0 ? pb : B.pos);  // 상대 쪽 팔은 a의 자리까지 (밀린 채로 돌아도 맞게)
        const DVec3 rb = J.b < 0 ? DVec3{0, 0, 0} : arm;
        for (const DVec3& d : {fb.col(1), fb.col(2)}) add(d, false, dot(gap, d), pa - A.pos, rb, -inf, inf), ++row;
        lock_turn();
        J.value = dot(gap, bx);
        J.speed = dot(va - vb, bx);
        along(bx, false, J.value, 0.05, pa - A.pos, rb);
        break;
      }
      case JointType::Spring: {
        const double l = length(gap);
        J.value = l;
        if (l < 1e-9) break;
        const DVec3 d = gap * (1 / l);
        J.speed = dot(va - vb, d);
        spring(add(d, false, 0, pa - A.pos, rb0, -inf, inf), l - J.rest, J.stiffness, J.damping);
        ++row;
        if (J.limited) {
          if (l > J.hi - 0.05) add(d, false, 0, pa - A.pos, rb0, -inf, 0).bias = std::max(-kPullMax, (J.hi - l) * (l > J.hi ? kPull : 1.0) / dt);
          ++row;
          if (l < J.lo + 0.05) add(d, false, 0, pa - A.pos, rb0, 0, inf).bias = std::min(kPullMax, (J.lo - l) * (l < J.lo ? kPull : 1.0) / dt);
        }
        break;
      }
    }
  }
  const auto give = [&](const Hold& h, double j) {
    const Joint& J = joints[size_t(h.joint)];
    if (h.turn) {
      if (body(J.a).dynamic) bodies[size_t(J.a)].ang = bodies[size_t(J.a)].ang + inv(J.a) * h.d * j;
      if (body(J.b).dynamic) bodies[size_t(J.b)].ang = bodies[size_t(J.b)].ang - inv(J.b) * h.d * j;
    } else {
      apply(J.a, h.ra, h.d * j);
      apply(J.b, h.rb, h.d * -j);
    }
  };
  const auto hold = [&](Hold& h) {
    const Joint& J = joints[size_t(h.joint)];
    const double v = h.turn ? dot(body(J.a).ang - body(J.b).ang, h.d) : dot(vel_at(J.a, h.ra) - vel_at(J.b, h.rb), h.d);
    const double old = h.j;
    h.j = std::clamp(old + (h.bias - v - h.soft * old) * h.m, h.lo > -1e299 ? h.lo * dt : h.lo, h.hi < 1e299 ? h.hi * dt : h.hi);
    give(h, h.j - old);
  };
  // 관절에 매인 것의 접촉은 지난 단계의 충격량에서 시작한다. 쌓인 뼈대는 한 단계의 되풀이로 다 풀리지 않는다
  if (!holds.empty()) {
    for (size_t k = 0; k < contacts.size(); ++k) {
      const Contact& c = contacts[k];
      if (!body(c.a).jointed && !body(c.b).jointed) continue;
      const uint64_t key = pair_key(c);
      const auto first = std::lower_bound(was_.begin(), was_.end(), key, [](const Touch& t, uint64_t v) { return t.key < v; });
      Touch* best = nullptr;
      double near_by = 0.03;
      for (auto t = first; t != was_.end() && t->key == key; ++t)
        if (const double l = t->used ? 1.0 : length(t->point - c.point); l < near_by && dot(t->normal, c.normal) > 0.95) near_by = l, best = &*t;
      if (!best) continue;
      best->used = true;
      Row& r = rows[k];
      r.jn = best->jn, r.jt1 = best->jt1, r.jt2 = best->jt2;
      const DVec3 j = r.n * r.jn + r.t1 * r.jt1 + r.t2 * r.jt2;
      apply(c.a, r.ra, j);
      apply(c.b, r.rb, j * -1);
    }
  }
  const auto touch_row = [&](size_t k) {
    const Contact& c = contacts[k];
    Row& r = rows[k];
    // 마찰 (지금 법선 충격량 안에서)
    for (int t = 0; t < 2; ++t) {
      const DVec3 td = t == 0 ? r.t1 : r.t2;
      double& acc = t == 0 ? r.jt1 : r.jt2;
      const double mt = t == 0 ? r.mt1 : r.mt2;
      const double vt = dot(vel_at(c.a, r.ra) - vel_at(c.b, r.rb), td);
      double dj = -vt * mt;
      const double lim = r.mu * r.jn;
      const double old = acc;
      acc = std::clamp(old + dj, -lim, lim);
      dj = acc - old;
      apply(c.a, r.ra, td * dj);
      apply(c.b, r.rb, td * -dj);
    }
    const double vn = dot(vel_at(c.a, r.ra) - vel_at(c.b, r.rb), r.n);
    double dj = (r.bias - vn) * r.mn;
    const double old = r.jn;
    r.jn = std::max(0.0, old + dj);
    dj = r.jn - old;
    apply(c.a, r.ra, r.n * dj);
    apply(c.b, r.rb, r.n * -dj);
  };
  for (const Hold& h : holds) give(h, h.j);
  const int rounds = holds.empty() ? iterations : std::max(iterations, joint_iterations);
  for (int it = 0; it < rounds; ++it) {
    for (Hold& h : holds) hold(h);
    if (it < rounds - iterations) continue;  // 접촉은 마지막 몇 번만 (늘 같은 횟수)
    for (size_t k = 0; k < contacts.size(); ++k) touch_row(k);
  }
  // 소리·보기용 접촉 값
  for (size_t k = 0; k < contacts.size(); ++k) {
    Contact& c = contacts[k];
    const Row& r = rows[k];
    c.impulse = r.jn;
    c.approach = std::max(0.0, -r.vn0);
    const DVec3 dv = vel_at(c.a, r.ra) - vel_at(c.b, r.rb);
    c.slip = length(dv - r.n * dot(dv, r.n));
    DVec3 w = body(c.a).dynamic ? body(c.a).ang : DVec3{0, 0, 0};
    if (c.b >= 0) w = w - body(c.b).ang;
    const DVec3 wt = w - r.n * dot(w, r.n);  // 법선 둘레 돌기는 구르기가 아니다
    c.roll = length(wt) * length(r.ra);
  }
  // 4. 빠른 몸체는 길에서 처음 닿는 자리까지만 간다 (다음 단계가 거기서 부딪힘을 푼다)
  static thread_local std::vector<double> part;  // 몸체마다 갈 몫
  part.assign(n, 1.0);
  static thread_local std::vector<uint32_t> fast;
  fast.clear();
  for (size_t i = 0; i < n; ++i)
    if (bodies[i].dynamic && !bodies[i].off && !bodies[i].sleeping && length(bodies[i].vel) * dt > core_radius(bodies[i]) * 0.5) fast.push_back(uint32_t(i));
  for (const size_t i : fast) {
    const Body& b = bodies[i];
    const double core = core_radius(b);
    const DVec3 c = b.pos + b.rot * core_center(b);
    const Probe ball = Probe::sphere(c, core);
    xf::Box path;
    for (const DVec3& q : {c, c + b.vel * dt}) {
      path.add(q - DVec3{core, core, core});
      path.add(q + DVec3{core, core, core});
    }
    near.clear();
    tree.query(path, near);
    for (const uint32_t j : fast) near.push_back(j);  // 마주 오는 빠른 것은 지금 상자가 길 밖에 있을 수 있다
    std::sort(near.begin(), near.end());
    near.erase(std::unique(near.begin(), near.end()), near.end());
    for (const size_t j : near) {
      const Body& o = bodies[j];
      if (j == i || !meets(b, o)) continue;
      const DVec3 go = (o.dynamic || o.kinematic) && !o.sleeping ? (b.vel - o.vel) * dt : b.vel * dt;
      RayHit h;
      const double slack = std::min(0.004, core * 0.2);
      if (sweep(ball, go, o, &h, slack) && h.t > 0) part[i] = std::min(part[i], h.t / length(go));
    }
  }
  // 5. 적분·잠들기
  for (size_t index = 0; index < n; ++index) {
    Body& b = bodies[index];
    b.from = b.pos;
    if (b.off) continue;
    if (b.kinematic && !b.dynamic) {
      b.pos = b.pos + b.vel * dt;
      const DVec3 w = b.ang;
      const M3 skew{{{0, -w.z, w.y}, {w.z, 0, -w.x}, {-w.y, w.x, 0}}};
      const M3 dr = skew * b.rot;
      for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) b.rot.m[i][j] += dr.m[i][j] * dt;
      orthonormalize(b.rot);
      touch(index);
      continue;
    }
    if (!b.dynamic || b.sleeping) continue;
    b.vel = b.vel * (1.0 / (1.0 + dt * 0.05));
    b.ang = b.ang * (1.0 / (1.0 + dt * 0.3));
    b.pos = b.pos + b.vel * (dt * part[index]);
    const DVec3 w = b.ang;
    const M3 skew{{{0, -w.z, w.y}, {w.z, 0, -w.x}, {-w.y, w.x, 0}}};
    const M3 dr = skew * b.rot;
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j) b.rot.m[i][j] += dr.m[i][j] * dt;
    orthonormalize(b.rot);
    touch(index);
    if (b.jointed) {  // 매달린 것은 흔들림의 끝에서 느려지고, 쌓인 뼈대는 제자리에서 떤다: 벗어난 만큼으로 잰다
      const double far = sleep_speed * 0.2 * dt * sleep_frames * b.settle;
      double turned = 0;
      for (int i = 0; i < 3; ++i) turned = std::max(turned, length(b.rot.col(i) - b.rest_rot.col(i)));
      if (b.still > 0 && length(b.pos - b.rest_pos) < far && turned < far * 4) {
        ++b.still;
      } else {
        b.still = 1;
        b.rest_pos = b.pos;
        b.rest_rot = b.rot;
      }
    } else if (length(b.vel) < sleep_speed && length(b.ang) < sleep_speed * 2) {
      if (++b.still >= sleep_frames) {
        b.sleeping = true;
        b.vel = b.ang = {0, 0, 0};
      }
    } else {
      b.still = 0;
    }
  }
  if (joints.empty()) return;
  // 5. 자리를 고치느라 준 빠르기는 자리를 옮겼으니 걷어낸다. 남겨 두면 포개진 뼈대가 스스로 기어 다닌다
  if (!holds.empty()) {
    for (Hold& h : holds)
      if (!h.real) h.bias = h.lo == 0 ? std::min(h.bias, 0.0) : h.hi == 0 ? std::max(h.bias, 0.0) : 0.0;
    for (int it = 0; it < 6; ++it) {
      for (Hold& h : holds) hold(h);
      for (size_t k = 0; k < contacts.size(); ++k) {
        const Contact& c = contacts[k];
        if (!body(c.a).jointed && !body(c.b).jointed) continue;
        rows[k].bias = rows[k].bounce;
        touch_row(k);
      }
    }
  }
  if (!holds.empty()) {
    for (Joint& J : joints) J.warm = {};
    static thread_local std::vector<DVec3> pull;
    pull.assign(joints.size(), {});
    for (const Hold& h : holds) {
      joints[size_t(h.joint)].warm[size_t(h.slot)] = h.j;
      if (!h.turn) pull[size_t(h.joint)] = pull[size_t(h.joint)] + h.d * h.j;
    }
    bool cut = false;
    for (size_t k = 0; k < joints.size(); ++k) {
      Joint& J = joints[k];
      J.force = length(pull[k]) / dt;
      if (J.break_force > 0 && !J.broken && J.force > J.break_force) J.broken = cut = true;
    }
    if (cut) recut_ = true;
  }
  was_.clear();
  if (!holds.empty()) {
    for (size_t k = 0; k < contacts.size(); ++k)
      if (const Contact& c = contacts[k]; body(c.a).jointed || body(c.b).jointed) was_.push_back({pair_key(c), c.point, c.normal, rows[k].jn, rows[k].jt1, rows[k].jt2});
    std::stable_sort(was_.begin(), was_.end(), [](const Touch& a, const Touch& b) { return a.key < b.key; });
  }
  // 6. 이음매가 많이 벌어지면 넘친 만큼 자리를 바로 당긴다 (빠르기는 건드리지 않아 힘이 생기지 않는다).
  // 조금 벌어진 것은 위의 풀이에 맡긴다: 접촉을 모르고 당기면 바닥에 쌓인 뼈대가 기어 다닌다
  static thread_local std::vector<uint8_t> shifted;
  shifted.assign(n, 0);
  const auto push = [&](int i, DVec3 r, DVec3 p) {
    if (i < 0 || !bodies[size_t(i)].dynamic || bodies[size_t(i)].sleeping) return;
    Body& b = bodies[size_t(i)];
    b.pos = b.pos + p * b.inv_mass;
    const DVec3 w = inv_inertia_world(b) * cross(r, p);
    const M3 skew{{{0, -w.z, w.y}, {w.z, 0, -w.x}, {-w.y, w.x, 0}}};
    const M3 dr = skew * b.rot;
    for (int k = 0; k < 3; ++k)
      for (int c = 0; c < 3; ++c) b.rot.m[k][c] += dr.m[k][c];
    orthonormalize(b.rot);
    shifted[size_t(i)] = 1;
  };
  for (int it = 0; it < 12 && !holds.empty(); ++it) {
    double worst = 0;
    for (const Joint& J : joints) {
      if (J.broken || J.a < 0 || J.type == JointType::Spring || bodies[size_t(J.a)].off || (J.b >= 0 && bodies[size_t(J.b)].off)) continue;
      const Body& A = body(J.a);
      const Body& B = body(J.b);
      const DVec3 ra = A.rot * J.at_a, pa = A.pos + ra, pb = J.b < 0 ? J.at_b : B.pos + B.rot * J.at_b;
      DVec3 e = pa - pb;
      if (J.type == JointType::Slider) {
        const DVec3 x = (J.b < 0 ? J.frame_b : B.rot * J.frame_b).col(0);
        e = e - x * dot(e, x);
      }
      const double l = length(e), over = l - kSlop;
      if (over < 1e-4) continue;
      worst = std::max(worst, over);
      const DVec3 d = e * (1 / l), rb = J.b < 0 ? DVec3{0, 0, 0} : pa - e - B.pos;
      const auto light = [&](int i, DVec3 r) {
        if (i < 0 || !bodies[size_t(i)].dynamic || bodies[size_t(i)].sleeping) return 0.0;
        const Body& o = bodies[size_t(i)];
        return o.inv_mass + dot(cross(inv_inertia_world(o) * cross(r, d), r), d);
      };
      const double w = light(J.a, ra) + light(J.b, rb);
      if (w < 1e-12) continue;
      const DVec3 p = d * (-std::min(over, 0.2) / w);
      push(J.a, ra, p);
      push(J.b, rb, p * -1);
    }
    if (worst < 5e-4) break;
  }
  for (size_t i = 0; i < n; ++i)
    if (shifted[i]) touch(i);
  static thread_local std::vector<uint8_t> busy;  // 이어진 무리는 모두 멈춘 뒤에 함께 잔다
  busy.assign(n, 0);
  for (size_t i = 0; i < n; ++i)
    if (bodies[i].jointed && bodies[i].dynamic && !bodies[i].off && !bodies[i].sleeping && bodies[i].still < sleep_frames) busy[size_t(island_[i])] = 1;
  for (size_t i = 0; i < n; ++i) {
    Body& b = bodies[i];
    if (!b.jointed || !b.dynamic || b.sleeping || busy[size_t(island_[i])]) continue;
    b.sleeping = true;
    b.vel = b.ang = {0, 0, 0};
  }
}

xf::Box world_bounds(const Body& b) { return pose(b).box; }

void contacts_between(const Body& a, const Body& b, std::vector<Contact>& out) {
  Out o{out, 0, 1};
  collide(pose(a), pose(b), o);
}

bool raycast(const Body& b, DVec3 from, DVec3 dir, double max, RayHit* hit) {
  const M3 rt = b.rot.transposed();
  const DVec3 o = rt * (from - b.pos), d = rt * dir;  // 몸체 기준
  const Collider& col = b.col;
  double best = max;
  DVec3 n{0, 1, 0};
  bool found = false;
  // 볼록: 평면마다 들어가는 때와 나가는 때
  double in = -1e300, out = 1e300;
  DVec3 in_n{0, 1, 0};
  bool miss = false;
  auto clip = [&](DVec3 pn, double off) {
    const double den = dot(pn, d), num = off - dot(pn, o);
    if (std::abs(den) < 1e-12) {
      if (num < 0) miss = true;
      return;
    }
    const double t = num / den;
    if (den < 0) {
      if (t > in) {
        in = t;
        in_n = pn;
      }
    } else {
      out = std::min(out, t);
    }
  };
  Shape shape = col.shape;
  if (shape == Shape::Mesh && !col.mesh) return false;
  if (shape == Shape::Convex && (!col.hull || col.hull->faces.empty())) shape = Shape::Box;
  switch (shape) {
    case Shape::Sphere: {
      const DVec3 m = o - col.center;
      const double k = dot(m, d), c = dot(m, m) - col.radius * col.radius, disc = k * k - c;
      if (c <= 0 || k > 0 || disc < 0) return false;
      const double t = -k - std::sqrt(disc);
      if (t < 0 || t > max) return false;
      best = t;
      n = normalize(m + d * t);
      found = true;
      break;
    }
    case Shape::Box:
      for (int k = 0; k < 3; ++k) {
        DVec3 ax{0, 0, 0};
        xf::set(ax, k, 1);
        const double c = xf::get(col.center, k), h = xf::get(col.half, k);
        clip(ax, c + h);
        clip(-ax, h - c);
      }
      break;
    case Shape::Convex:
      for (size_t f = 0; f < col.hull->normals.size(); ++f) clip(col.hull->normals[f], col.hull->offsets[f]);
      break;
    case Shape::Mesh: {
      const TriMesh& tm = *col.mesh;
      xf::Box seg;
      seg.add(o);
      seg.add(o + d * max);
      if (!overlap(seg, tm.bounds, 1e-6)) return false;
      for (size_t i = 0; i + 2 < tm.idx.size(); i += 3) {
        const DVec3 a = tm.v[tm.idx[i]], e1 = tm.v[tm.idx[i + 1]] - a, e2 = tm.v[tm.idx[i + 2]] - a;
        const DVec3 p = cross(d, e2);
        const double det = dot(e1, p);
        if (std::abs(det) < 1e-14) continue;
        const DVec3 s = o - a;
        const double u = dot(s, p) / det;
        if (u < -1e-9 || u > 1 + 1e-9) continue;
        const DVec3 q = cross(s, e1);
        const double v = dot(d, q) / det;
        if (v < -1e-9 || u + v > 1 + 1e-9) continue;
        const double t = dot(e2, q) / det;
        if (t < 0 || t >= best) continue;
        best = t;
        n = normalize(cross(e1, e2));
        if (dot(n, d) > 0) n = -n;
        found = true;
      }
      break;
    }
  }
  if (shape == Shape::Box || shape == Shape::Convex) {
    if (miss || in > out || in < 0 || in > max) return false;
    best = in;
    n = in_n;
    found = true;
  }
  if (!found) return false;
  *hit = {best, from + dir * best, b.rot * n};
  return true;
}

bool raycast_ground(const World& w, DVec3 from, DVec3 dir, double max, RayHit* hit) {
  if (!w.has_ground) return false;
  if (!w.ground) {
    if (from.y < 0 || dir.y > -1e-12) return false;
    const double t = -from.y / dir.y;
    if (t > max) return false;
    *hit = {t, from + dir * t, {0, 1, 0}};
    return true;
  }
  auto above = [&](double t) {  // 땅에서 솟은 높이. 땅이 없는 곳은 위에 있는 것으로 본다
    const DVec3 p = from + dir * t;
    const double g = w.ground(p.x, p.z);
    return std::isnan(g) ? 1e300 : p.y - g;
  };
  if (above(0) < 0) return false;
  const double flat = std::sqrt(dir.x * dir.x + dir.z * dir.z);
  if (flat < 1e-9) {  // 곧장 위아래
    const double t = above(0);
    if (dir.y > 0 || t > max) return false;
    const DVec3 p = from + dir * t;
    *hit = {t, p, ground_normal(w.ground, p.x, p.z)};
    return true;
  }
  const double step = std::clamp(max / 256.0, 0.25, 4.0);
  double lo = 0;
  while (lo < max) {
    double hi = std::min(max, lo + step);
    if (above(hi) >= 0) {
      lo = hi;
      continue;
    }
    for (int i = 0; i < 24; ++i) {
      const double mid = (lo + hi) * 0.5;
      (above(mid) >= 0 ? lo : hi) = mid;
    }
    const DVec3 p = from + dir * lo;
    *hit = {lo, p, ground_normal(w.ground, p.x, p.z)};
    return true;
  }
  return false;
}

std::vector<std::pair<DVec3, DVec3>> wire_lines(const Body& b, int seg) {
  std::vector<std::pair<DVec3, DVec3>> out;
  const Posed p = pose(b);
  const Collider& c = b.col;
  switch (p.shape) {
    case Shape::Box: {
      const auto& v = p.verts;
      const int e[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
      for (const auto& k : e) out.push_back({v[size_t(k[0])], v[size_t(k[1])]});
      break;
    }
    case Shape::Sphere: {
      seg = std::max(8, seg);
      for (int ax = 0; ax < 3; ++ax) {
        const DVec3 u = b.rot.col((ax + 1) % 3), w = b.rot.col((ax + 2) % 3);
        for (int i = 0; i < seg; ++i) {
          const double t0 = 2 * xf::kPiD * i / seg, t1 = 2 * xf::kPiD * (i + 1) / seg;
          out.push_back({p.c + (u * std::cos(t0) + w * std::sin(t0)) * p.r, p.c + (u * std::cos(t1) + w * std::sin(t1)) * p.r});
        }
      }
      break;
    }
    case Shape::Convex:
      for (const auto& [x, y] : c.hull->edges) out.push_back({p.verts[size_t(x)], p.verts[size_t(y)]});
      break;
    case Shape::Mesh: {
      if (!c.mesh) break;
      const TriMesh& m = *c.mesh;
      std::set<std::pair<uint32_t, uint32_t>> seen;
      for (size_t i = 0; i + 2 < m.idx.size() && out.size() < 20000; i += 3)
        for (int e = 0; e < 3; ++e) {
          const uint32_t x = m.idx[i + size_t(e)], y = m.idx[i + size_t((e + 1) % 3)];
          if (!seen.insert({std::min(x, y), std::max(x, y)}).second) continue;
          out.push_back({to_world(b, m.v[x]), to_world(b, m.v[y])});
        }
      break;
    }
  }
  return out;
}

}  // namespace prism::editor::phys
