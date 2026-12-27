// 몸체 상자의 나무(BodyTree)와 모양 질의(겹침, 쓸기). 볼록끼리의 거리는 GJK로 재고, 쓸기는 그 거리만큼씩 나아가며 닿는 때를 찾는다.
#include <algorithm>
#include <cmath>

#include "prism/editor/physics.hpp"

namespace prism::editor::phys {
namespace {

using xf::cross;
using xf::dot;
using xf::length;
using xf::normalize;

double area(const xf::Box& b) {
  const DVec3 s = b.size();
  return s.x * s.y + s.y * s.z + s.z * s.x;
}
xf::Box both(const xf::Box& a, const xf::Box& b) {
  xf::Box r = a;
  r.add(b.lo);
  r.add(b.hi);
  return r;
}
bool meet(const xf::Box& a, const xf::Box& b) {
  return a.lo.x <= b.hi.x && b.lo.x <= a.hi.x && a.lo.y <= b.hi.y && b.lo.y <= a.hi.y && a.lo.z <= b.hi.z && b.lo.z <= a.hi.z;
}
xf::Box fat(const xf::Box& b) {
  const DVec3 s = b.size();
  const double m = std::clamp(std::max({s.x, s.y, s.z}) * 0.1, 0.02, 0.5);
  return {b.lo - DVec3{m, m, m}, b.hi + DVec3{m, m, m}};
}

// 원점에서 가장 가까운 단체(점 1~4) 위의 점. 쓰는 점만 남기고 무게를 준다. 사면체 안이면 참
struct Simplex {
  DVec3 w[4], a[4];  // 차이(민코프스키)와 A 쪽 점
  double l[4] = {1, 0, 0, 0};
  int n = 0;
  void keep(std::initializer_list<int> ids, std::initializer_list<double> weights) {
    DVec3 nw[4], na[4];
    int k = 0;
    for (int i : ids) {
      nw[k] = w[i];
      na[k++] = a[i];
    }
    k = 0;
    for (double x : weights) l[k++] = x;
    n = k;
    std::copy(nw, nw + n, w);
    std::copy(na, na + n, a);
  }
  DVec3 point() const {
    DVec3 p{0, 0, 0};
    for (int i = 0; i < n; ++i) p = p + w[i] * l[i];
    return p;
  }
  DVec3 on_a() const {
    DVec3 p{0, 0, 0};
    for (int i = 0; i < n; ++i) p = p + a[i] * l[i];
    return p;
  }
};

void solve2(Simplex& s, int i, int j) {
  const DVec3 d = s.w[j] - s.w[i];
  const double dd = dot(d, d), t = dd > 0 ? -dot(s.w[i], d) / dd : 0;
  if (t <= 0) s.keep({i}, {1});
  else if (t >= 1) s.keep({j}, {1});
  else s.keep({i, j}, {1 - t, t});
}

void solve3(Simplex& s, int i, int j, int k) {
  const DVec3 a = s.w[i], b = s.w[j], c = s.w[k], ab = b - a, ac = c - a;
  const double d1 = -dot(ab, a), d2 = -dot(ac, a);
  if (d1 <= 0 && d2 <= 0) return s.keep({i}, {1});
  const double d3 = -dot(ab, b), d4 = -dot(ac, b);
  if (d3 >= 0 && d4 <= d3) return s.keep({j}, {1});
  const double vc = d1 * d4 - d3 * d2;
  if (vc <= 0 && d1 >= 0 && d3 <= 0) return solve2(s, i, j);
  const double d5 = -dot(ab, c), d6 = -dot(ac, c);
  if (d6 >= 0 && d5 <= d6) return s.keep({k}, {1});
  const double vb = d5 * d2 - d1 * d6;
  if (vb <= 0 && d2 >= 0 && d6 <= 0) return solve2(s, i, k);
  const double va = d3 * d6 - d5 * d4;
  if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) return solve2(s, j, k);
  const double sum = va + vb + vc;
  if (!(sum > 0)) return solve2(s, i, j);  // 한 줄로 선 세 점
  s.keep({i, j, k}, {va / sum, vb / sum, vc / sum});
}

bool solve4(Simplex& s) {
  static constexpr int kFace[4][4] = {{0, 1, 2, 3}, {0, 1, 3, 2}, {0, 2, 3, 1}, {1, 2, 3, 0}};
  Simplex best;
  double near = 1e300;
  bool outside = false;
  for (const auto& f : kFace) {
    const DVec3 n = cross(s.w[f[1]] - s.w[f[0]], s.w[f[2]] - s.w[f[0]]);
    const double o = -dot(n, s.w[f[0]]), d = dot(n, s.w[f[3]] - s.w[f[0]]);
    if (std::abs(d) > 1e-14 * length(n) && o * d > 0) continue;  // 원점이 안쪽
    outside = true;
    Simplex t = s;
    solve3(t, f[0], f[1], f[2]);
    const DVec3 p = t.point();
    if (const double dd = dot(p, p); dd < near) {
      near = dd;
      best = t;
    }
  }
  if (!outside) return true;
  s = best;
  return false;
}

// 두 볼록의 거리 (겹치면 0). normal은 B에서 A, on_b는 B 위의 가장 가까운 점
template <class SA, class SB>
double gjk(SA&& sa, SB&& sb, DVec3* normal, DVec3* on_b) {
  Simplex s;
  DVec3 d{1, 0, 0};
  s.a[0] = sa(-d);
  s.w[0] = s.a[0] - sb(d);
  s.n = 1;
  DVec3 v = s.w[0];
  for (int it = 0; it < 48; ++it) {
    const double vv = dot(v, v);
    if (vv < 1e-18) return 0;
    const DVec3 a = sa(-v), w = a - sb(v);
    if (vv - dot(v, w) <= 1e-9 * vv) break;  // 더 가까워지지 않는다
    bool same = false;
    for (int i = 0; i < s.n; ++i) same |= s.w[i] == w;
    if (same) break;
    s.w[s.n] = w;
    s.a[s.n++] = a;
    Simplex t = s;
    if (t.n == 2) solve2(t, 0, 1);
    else if (t.n == 3) solve3(t, 0, 1, 2);
    else if (solve4(t)) return 0;
    const DVec3 next = t.point();
    if (dot(next, next) >= vv) break;
    s = t;
    v = next;
  }
  const double l = length(v);
  if (l < 1e-9) return 0;
  *normal = v * (1.0 / l);
  *on_b = s.on_a() - v;
  return l;
}

struct Hold {  // 볼록 하나: 월드 점들과 부풀림
  const DVec3* p;
  size_t n;
  double r;
  DVec3 operator()(DVec3 d) const {
    size_t best = 0;
    double far = -1e300;
    for (size_t i = 0; i < n; ++i)
      if (const double x = dot(p[i], d); x > far) {
        far = x;
        best = i;
      }
    return p[best];
  }
};

xf::Box bounds(const Probe& p) {
  xf::Box b;
  for (int i = 0; i < p.count; ++i) {
    b.add(p.points[size_t(i)] - DVec3{p.r, p.r, p.r});
    b.add(p.points[size_t(i)] + DVec3{p.r, p.r, p.r});
  }
  return b;
}

// 몸체를 볼록 조각마다 fn(Hold) (메시는 box에 걸친 삼각형마다). fn이 참이면 그만둔다
template <class Fn>
void parts(const Body& b, const xf::Box& box, Fn&& fn) {
  const Collider& c = b.col;
  auto at = [&](DVec3 q) { return b.pos + b.rot * q; };
  static thread_local std::vector<DVec3> pts;
  pts.clear();
  if (c.shape == Shape::Sphere) {
    pts.push_back(at(c.center));
    fn(Hold{pts.data(), 1, c.radius});
  } else if (c.shape == Shape::Mesh && c.mesh && !b.dynamic) {
    xf::Box local;
    const xf::M3 rt = b.rot.transposed();
    for (const DVec3& q : box.corners()) local.add(rt * (q - b.pos));
    const TriMesh& m = *c.mesh;
    for (size_t i = 0; i + 2 < m.idx.size(); i += 3) {
      xf::Box t;
      for (size_t k = 0; k < 3; ++k) t.add(m.v[m.idx[i + k]]);
      if (!meet(t, local)) continue;
      const DVec3 tri[3] = {at(m.v[m.idx[i]]), at(m.v[m.idx[i + 1]]), at(m.v[m.idx[i + 2]])};
      if (fn(Hold{tri, 3, 0})) return;
    }
  } else if (c.hull && !c.hull->faces.empty() && c.shape != Shape::Box) {
    for (const DVec3& q : c.hull->points) pts.push_back(at(q));
    fn(Hold{pts.data(), pts.size(), 0});
  } else {
    for (int i = 0; i < 8; ++i)
      pts.push_back(at(c.center + DVec3{i & 1 ? c.half.x : -c.half.x, i & 2 ? c.half.y : -c.half.y, i & 4 ? c.half.z : -c.half.z}));
    fn(Hold{pts.data(), 8, 0});
  }
}

}  // namespace

// ---------------------------------------------------------------- 나무

int BodyTree::split(std::vector<uint32_t>& ids, size_t lo, size_t hi, std::span<const xf::Box> boxes, int up) {
  const int me = int(nodes_.size());
  nodes_.push_back({});
  nodes_[size_t(me)].up = up;
  if (hi - lo == 1) {
    nodes_[size_t(me)].item = ids[lo];
    nodes_[size_t(me)].box = fat(boxes[ids[lo]]);
    leaf_[ids[lo]] = me;
    return me;
  }
  xf::Box c;
  for (size_t i = lo; i < hi; ++i) c.add(boxes[ids[i]].center());
  const DVec3 s = c.size();
  const int axis = s.x >= s.y && s.x >= s.z ? 0 : s.y >= s.z ? 1 : 2;
  const size_t mid = (lo + hi) / 2;
  std::nth_element(ids.begin() + std::ptrdiff_t(lo), ids.begin() + std::ptrdiff_t(mid), ids.begin() + std::ptrdiff_t(hi), [&](uint32_t x, uint32_t y) {
    const double cx = xf::get(boxes[x].center(), axis), cy = xf::get(boxes[y].center(), axis);
    return cx != cy ? cx < cy : x < y;
  });
  const int a = split(ids, lo, mid, boxes, me), b = split(ids, mid, hi, boxes, me);
  Item& n = nodes_[size_t(me)];
  n.a = a;
  n.b = b;
  n.box = both(nodes_[size_t(a)].box, nodes_[size_t(b)].box);
  return me;
}

void BodyTree::build(std::span<const xf::Box> boxes) {
  nodes_.clear();
  free_.clear();
  root_ = -1;
  leaf_.assign(boxes.size(), -1);
  std::vector<uint32_t> ids;
  for (uint32_t i = 0; i < boxes.size(); ++i) ids.push_back(i);
  nodes_.reserve(boxes.size() * 2);
  if (!ids.empty()) root_ = split(ids, 0, ids.size(), boxes, -1);
}

void BodyTree::take(int leaf) {
  const int p = nodes_[size_t(leaf)].up;
  if (p < 0) {
    root_ = -1;
    return;
  }
  const Item& pn = nodes_[size_t(p)];
  const int other = pn.a == leaf ? pn.b : pn.a, g = pn.up;
  nodes_[size_t(other)].up = g;
  if (g < 0) root_ = other;
  else (nodes_[size_t(g)].a == p ? nodes_[size_t(g)].a : nodes_[size_t(g)].b) = other;
  free_.push_back(p);
  for (int i = g; i >= 0; i = nodes_[size_t(i)].up)
    nodes_[size_t(i)].box = both(nodes_[size_t(nodes_[size_t(i)].a)].box, nodes_[size_t(nodes_[size_t(i)].b)].box);
}

void BodyTree::insert(int leaf) {
  if (root_ < 0) {
    root_ = leaf;
    nodes_[size_t(leaf)].up = -1;
    return;
  }
  const xf::Box box = nodes_[size_t(leaf)].box;
  int i = root_;
  while (nodes_[size_t(i)].a >= 0) {  // 넓이가 덜 느는 쪽으로
    const Item& n = nodes_[size_t(i)];
    const double all = area(both(n.box, box)), grow = 2 * (all - area(n.box));
    auto cost = [&](int c) {
      const Item& k = nodes_[size_t(c)];
      return area(both(k.box, box)) - (k.a >= 0 ? area(k.box) : 0) + grow;
    };
    const double ca = cost(n.a), cb = cost(n.b);
    if (2 * all < ca && 2 * all < cb) break;
    i = ca <= cb ? n.a : n.b;
  }
  int p;
  if (free_.empty()) {
    p = int(nodes_.size());
    nodes_.push_back({});
  } else {
    p = free_.back();
    free_.pop_back();
  }
  const int up = nodes_[size_t(i)].up;
  nodes_[size_t(p)] = {both(nodes_[size_t(i)].box, box), up, i, leaf, 0};
  nodes_[size_t(i)].up = nodes_[size_t(leaf)].up = p;
  if (up < 0) root_ = p;
  else (nodes_[size_t(up)].a == i ? nodes_[size_t(up)].a : nodes_[size_t(up)].b) = p;
  for (int k = up; k >= 0; k = nodes_[size_t(k)].up) nodes_[size_t(k)].box = both(nodes_[size_t(k)].box, box);
}

void BodyTree::remove(uint32_t item) {
  const int leaf = leaf_[item];
  if (nodes_[size_t(leaf)].up == kOut) return;
  take(leaf);
  nodes_[size_t(leaf)].up = kOut;
}

void BodyTree::move(uint32_t item, const xf::Box& box) {
  const int leaf = leaf_[item];
  if (nodes_[size_t(leaf)].up == kOut) {
    nodes_[size_t(leaf)].box = fat(box);
    insert(leaf);
    return;
  }
  const xf::Box& have = nodes_[size_t(leaf)].box;
  const xf::Box want = fat(box);
  const bool in = have.lo.x <= box.lo.x && have.lo.y <= box.lo.y && have.lo.z <= box.lo.z && have.hi.x >= box.hi.x && have.hi.y >= box.hi.y && have.hi.z >= box.hi.z;
  if (in && area(have) <= area(want) * 4 + 1e-9) return;
  take(leaf);
  nodes_[size_t(leaf)].box = want;
  insert(leaf);
}

void BodyTree::query(const xf::Box& box, std::vector<uint32_t>& out) const {
  if (root_ < 0) return;
  stack_.assign(1, root_);
  while (!stack_.empty()) {
    const Item& n = nodes_[size_t(stack_.back())];
    stack_.pop_back();
    if (!meet(n.box, box)) continue;
    if (n.a < 0) {
      out.push_back(n.item);
      continue;
    }
    stack_.push_back(n.a);
    stack_.push_back(n.b);
  }
}

void BodyTree::query(DVec3 from, DVec3 dir, double max, std::vector<uint32_t>& out) const {
  if (root_ < 0) return;
  auto crosses = [&](const xf::Box& b) {
    double t0 = 0, t1 = max;
    for (int k = 0; k < 3; ++k) {
      const double o = xf::get(from, k), d = xf::get(dir, k), lo = xf::get(b.lo, k), hi = xf::get(b.hi, k);
      if (std::abs(d) < 1e-12) {
        if (o < lo || o > hi) return false;
        continue;
      }
      const double a = (lo - o) / d, c = (hi - o) / d;
      t0 = std::max(t0, std::min(a, c));
      t1 = std::min(t1, std::max(a, c));
      if (t0 > t1) return false;
    }
    return true;
  };
  stack_.assign(1, root_);
  while (!stack_.empty()) {
    const Item& n = nodes_[size_t(stack_.back())];
    stack_.pop_back();
    if (!crosses(n.box)) continue;
    if (n.a < 0) {
      out.push_back(n.item);
      continue;
    }
    stack_.push_back(n.a);
    stack_.push_back(n.b);
  }
}

// ---------------------------------------------------------------- 모양 질의

Probe Probe::sphere(DVec3 center, double r) {
  Probe p;
  p.points[0] = center;
  p.r = r;
  return p;
}
Probe Probe::capsule(DVec3 a, DVec3 b, double r) {
  Probe p;
  p.points[0] = a;
  p.points[1] = b;
  p.count = 2;
  p.r = r;
  return p;
}
Probe Probe::box(DVec3 center, DVec3 half, const xf::M3& rot) {
  Probe p;
  p.count = 8;
  for (int i = 0; i < 8; ++i)
    p.points[size_t(i)] = center + rot * DVec3{i & 1 ? half.x : -half.x, i & 2 ? half.y : -half.y, i & 4 ? half.z : -half.z};
  return p;
}

bool overlaps(const Probe& p, const Body& b) {
  const Hold a{p.points.data(), size_t(p.count), p.r};
  bool hit = false;
  parts(b, bounds(p), [&](const Hold& h) {
    DVec3 n, q;
    return hit = gjk(a, h, &n, &q) <= a.r + h.r;
  });
  return hit;
}

bool sweep(const Probe& p, DVec3 motion, const Body& b, RayHit* hit, double slack) {
  const double far = length(motion);
  xf::Box path = bounds(p);
  path = both(path, {path.lo + motion, path.hi + motion});
  bool found = false;
  double best = 1;
  parts(b, path, [&](const Hold& h) {
    double t = 0;
    DVec3 n{0, 1, 0}, q;
    const double skin = p.r + h.r - slack;
    Probe at = p;
    for (int it = 0; it < 64; ++it) {
      const double d = gjk(Hold{at.points.data(), size_t(at.count), 0}, h, &n, &q) - skin;
      if (d <= 1e-5) {
        if (t == 0 && slack > 0) return false;  // 이미 닿은 것은 접촉 풀이의 몫
        if (it && dot(n, motion) >= 0) return false;
        if (t > best || (found && t == best)) return false;
        best = t;
        found = true;
        if (d + skin <= 0) n = far > 0 ? motion * (-1.0 / far) : DVec3{0, 1, 0};
        hit->t = t * far;
        hit->normal = n;
        hit->point = q + n * h.r;
        return t == 0;
      }
      const double toward = -dot(n, motion);
      if (toward <= 1e-12) return false;  // 멀어진다
      t += d / toward;
      if (t >= best) return false;
      for (int i = 0; i < at.count; ++i) at.points[size_t(i)] = p.points[size_t(i)] + motion * t;
    }
    return false;
  });
  return found;
}

bool sweep_ground(const World& w, const Probe& p, DVec3 motion, RayHit* hit) {
  if (!w.has_ground) return false;
  auto height = [&](DVec3 q) { return w.ground ? w.ground(q.x, q.z) : 0.0; };
  auto slope = [&](DVec3 q) {
    if (!w.ground) return DVec3{0, 1, 0};
    const double h = 0.25, a = w.ground(q.x - h, q.z), b = w.ground(q.x + h, q.z), c = w.ground(q.x, q.z - h), d = w.ground(q.x, q.z + h);
    if (std::isnan(a) || std::isnan(b) || std::isnan(c) || std::isnan(d)) return DVec3{0, 1, 0};
    return normalize({(a - b) / (2 * h), 1.0, (c - d) / (2 * h)});
  };
  // 점마다: 땅 평면에서 r보다 가까우면 닿은 것
  auto deep = [&](double t, DVec3* n, DVec3* q) {
    double least = 1e300;
    for (int i = 0; i < p.count; ++i) {
      const DVec3 c = p.points[size_t(i)] + motion * t;
      const double g = height(c);
      if (std::isnan(g)) continue;
      const DVec3 s = slope(c);
      if (const double d = (c.y - g) * s.y - p.r; d < least) {
        least = d;
        *n = s;
        *q = c - s * (d + p.r);
      }
    }
    return least;
  };
  const double far = length(motion);
  const int steps = w.ground ? std::clamp(int(std::ceil(far / 0.25)), 1, 4096) : 1;
  DVec3 n, q;
  double lo = 0;
  for (int i = 0; i <= steps; ++i) {
    const double t = double(i) / steps;
    if (deep(t, &n, &q) > 1e-9) {
      lo = t;
      continue;
    }
    double hi = t;
    if (i)
      for (int k = 0; k < 24; ++k) {
        const double m = (lo + hi) * 0.5;
        (deep(m, &n, &q) > 1e-9 ? lo : hi) = m;
      }
    deep(hi, &n, &q);
    hit->t = hi * far;
    hit->normal = n;
    hit->point = q;
    return true;
  }
  return false;
}

}  // namespace prism::editor::phys
