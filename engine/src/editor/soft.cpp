#include "prism/editor/soft.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace prism::editor {

using namespace xf;

namespace {

constexpr int kSides = 8;  // 밧줄 둘레의 면 수 (정점은 그림이 이어지는 자리 하나 더)
constexpr double kMaxSpeed = 100;

// 점이 몸체 겉에서 r보다 가까우면 밀어낼 방향과 깊이
bool push_out(const phys::Body& b, DVec3 at, DVec3 p, double r, DVec3* n, double* depth) {
  const M3 back = b.rot.transposed();
  const DVec3 q = back * (p - at);
  switch (b.col.shape) {
    case phys::Shape::Sphere: {
      const DVec3 d = q - b.col.center;
      const double l = length(d);
      if (l >= b.col.radius + r) return false;
      *n = b.rot * (l > 1e-9 ? d * (1 / l) : DVec3{0, 1, 0});
      *depth = b.col.radius + r - l;
      return true;
    }
    case phys::Shape::Box: {
      const DVec3 d = q - b.col.center;
      double best = 1e300;
      int axis = 1;
      for (int i = 0; i < 3; ++i) {
        const double gap = get(b.col.half, i) + r - std::abs(get(d, i));
        if (gap <= 0) return false;
        if (gap < best) best = gap, axis = i;
      }
      DVec3 m = xf::axis(axis);
      if (get(d, axis) < 0) m = -m;
      *n = b.rot * m;
      *depth = best;
      return true;
    }
    case phys::Shape::Convex: {
      if (!b.col.hull) return false;
      const phys::Hull& h = *b.col.hull;
      double best = -1e300;
      size_t face = 0;
      for (size_t f = 0; f < h.normals.size(); ++f) {
        const double d = dot(h.normals[f], q) - h.offsets[f];
        if (d >= r) return false;
        if (d > best) best = d, face = f;
      }
      if (h.normals.empty()) return false;
      *n = b.rot * h.normals[face];
      *depth = r - best;
      return true;
    }
    default: return false;  // 메시는 지나간 선분으로 본다 (step_soft 끝)
  }
}

}  // namespace

DVec3 SoftShape::rest(size_t i) const {
  const int c = int(i % size_t(cols)), r = int(i / size_t(cols));
  return {rope ? 0.0 : (double(c) / (cols - 1) - 0.5) * width, -height * r / (rows - 1), 0};
}

bool soft_shape(const Node& n, SoftShape* out) {
  const Json& c = n.components["cloth"];
  const Json& r = n.components["rope"];
  if (!c.is_obj() && !r.is_obj()) return false;
  if (!out) return true;
  SoftShape s;
  if (c.is_obj()) {
    s.width = std::clamp(c.num("width", 2), 0.05, 100.0);
    s.height = std::clamp(c.num("height", 2), 0.05, 100.0);
    s.cols = std::clamp(int(c.num("columns", 16)), 2, 64) + 1;
    s.rows = std::clamp(int(c.num("rows", 16)), 2, 64) + 1;
  } else {
    s.rope = true;
    s.height = std::clamp(r.num("length", 3), 0.05, 500.0);
    s.radius = std::clamp(r.num("radius", 0.03), 0.001, 2.0);
    s.width = s.radius * 2;
    s.cols = 1;
    s.rows = std::clamp(int(r.num("segments", 24)), 2, 128) + 1;
  }
  *out = s;
  return true;
}

std::string soft_shape_name(const SoftShape& s) {
  char buf[96];
  std::snprintf(buf, sizeof buf, "soft:%d,%d,%d,%.4f,%.4f,%.4f", s.rope ? 1 : 0, s.cols, s.rows, s.width, s.height, s.radius);
  return buf;
}

bool parse_soft_shape(std::string_view name, SoftShape* out) {
  if (!name.starts_with("soft:")) return false;
  int rope = 0;
  SoftShape s;
  if (std::sscanf(std::string(name).c_str(), "soft:%d,%d,%d,%lf,%lf,%lf", &rope, &s.cols, &s.rows, &s.width, &s.height, &s.radius) != 6) return false;
  s.rope = rope != 0;
  if (s.rows < 2 || s.rows > 129 || (s.rope ? s.cols != 1 : s.cols < 2 || s.cols > 65)) return false;
  *out = s;
  return true;
}

void soft_skin(const SoftShape& s, std::span<const DVec3> pts, DVec3 origin, SoftSkin* out) {
  const size_t n = s.points();
  const auto f = [](DVec3 v) { return std::array<float, 3>{float(v.x), float(v.y), float(v.z)}; };
  if (s.rope) {
    const size_t ring = kSides + 1;
    out->position.resize(n * ring + 2);
    out->normal.resize(n * ring + 2);
    DVec3 side{1, 0, 0}, first, last;
    for (size_t i = 0; i < n; ++i) {
      DVec3 t = pts[std::min(i + 1, n - 1)] - pts[i ? i - 1 : 0];
      t = length(t) > 1e-9 ? normalize(t) : DVec3{0, -1, 0};
      if (!i) {
        first = t;
        if (std::abs(t.x) > 0.9) side = {0, 0, 1};
      }
      last = t;
      side = side - t * dot(side, t);  // 앞 테의 옆쪽을 이어 써서 꼬이지 않게
      side = length(side) > 1e-6 ? normalize(side) : normalize(cross(t, std::abs(t.y) < 0.9 ? DVec3{0, 1, 0} : DVec3{1, 0, 0}));
      const DVec3 up = cross(side, t);
      for (size_t k = 0; k < ring; ++k) {
        const double a = double(k % kSides) * 2 * kPi / kSides;
        const DVec3 d = side * std::cos(a) + up * std::sin(a);
        out->position[i * ring + k] = f(pts[i] - origin + d * s.radius);
        out->normal[i * ring + k] = f(d);
      }
    }
    out->position[n * ring] = f(pts[0] - origin);
    out->normal[n * ring] = f(-first);
    out->position[n * ring + 1] = f(pts[n - 1] - origin);
    out->normal[n * ring + 1] = f(last);
    return;
  }
  out->position.resize(n * 2);
  out->normal.resize(n * 2);
  const int w = s.cols, h = s.rows;
  for (int r = 0; r < h; ++r)
    for (int c = 0; c < w; ++c) {
      const size_t i = size_t(r) * size_t(w) + size_t(c);
      const DVec3 x = pts[c + 1 < w ? i + 1 : i] - pts[c ? i - 1 : i], y = pts[r ? i - size_t(w) : i] - pts[r + 1 < h ? i + size_t(w) : i];
      DVec3 m = cross(x, y);
      m = length(m) > 1e-12 ? normalize(m) : DVec3{0, 0, 1};
      out->position[i] = out->position[n + i] = f(pts[i] - origin);
      out->normal[i] = f(m);
      out->normal[n + i] = f(-m);
    }
}

std::vector<uint32_t> soft_corners(const SoftShape& s) {
  std::vector<uint32_t> out;
  const uint32_t n = uint32_t(s.points());
  auto quad = [&](uint32_t a, uint32_t b, uint32_t c, uint32_t d) { out.insert(out.end(), {a, b, c, a, c, d}); };  // 반시계
  if (s.rope) {
    const uint32_t ring = kSides + 1;
    for (uint32_t i = 0; i + 1 < n; ++i)
      for (uint32_t k = 0; k < kSides; ++k) quad(i * ring + k, (i + 1) * ring + k, (i + 1) * ring + k + 1, i * ring + k + 1);
    for (uint32_t k = 0; k < kSides; ++k) {
      out.insert(out.end(), {n * ring, k, k + 1});
      out.insert(out.end(), {n * ring + 1, (n - 1) * ring + k + 1, (n - 1) * ring + k});
    }
    return out;
  }
  const uint32_t w = uint32_t(s.cols);
  for (uint32_t r = 0; r + 1 < uint32_t(s.rows); ++r)
    for (uint32_t c = 0; c + 1 < w; ++c) {
      const uint32_t a = r * w + c;  // 왼쪽 위
      quad(a + w, a + w + 1, a + 1, a);
      quad(n + a, n + a + 1, n + a + w + 1, n + a + w);
    }
  return out;
}

Primitive soft_primitive(const SoftShape& s) {
  std::vector<DVec3> pts(s.points());
  for (size_t i = 0; i < pts.size(); ++i) pts[i] = s.rest(i);
  SoftSkin skin;
  soft_skin(s, pts, {}, &skin);
  Primitive p;
  const size_t n = pts.size(), ring = kSides + 1;
  for (uint32_t c : soft_corners(s)) {
    const auto& q = skin.position[c];
    const auto& m = skin.normal[c];
    p.positions.push_back({q[0], q[1], q[2]});
    p.normals.push_back({m[0], m[1], m[2]});
    p.bounds.add(p.positions.back());
    if (s.rope) {
      const double turn = 2 * kPi * s.radius;  // 둘레 한 바퀴가 그림 한 장
      const size_t i = std::min(size_t(c) / ring, n - 1);
      p.uvs.push_back({c < n * ring ? float(c % ring) / float(kSides) : 0.5f, float(s.height * double(i) / double(n - 1) / turn)});
    } else {
      const size_t i = size_t(c) % n;
      const float u = float(i % size_t(s.cols)) / float(s.cols - 1);
      p.uvs.push_back({c < n ? u : 1 - u, float(i / size_t(s.cols)) / float(s.rows - 1)});
    }
  }
  return p;
}

// ---------------------------------------------------------------- 풀이

void SoftBody::reset(const SoftShape& s, const xf::Affine& world) {
  shape = s;
  p.resize(s.points());
  for (size_t i = 0; i < p.size(); ++i) p[i] = world.point(s.rest(i));
  prev = p;
  vel.assign(p.size(), {});
  pins.clear();
  still = 0;
  asleep = false;
  ++serial;
}

void SoftBody::build(double bend) {
  edges.clear();
  const int w = shape.cols, h = shape.rows;
  const double soft = stretch * stretch * 0.02 / std::max(1e-6, mass * 100);
  auto tie = [&](int c0, int r0, int c1, int r1, double slack) {
    if (c1 < 0 || c1 >= w || r1 >= h) return;
    const uint32_t a = uint32_t(r0 * w + c0), b = uint32_t(r1 * w + c1);
    edges.push_back({a, b, length(shape.rest(a) - shape.rest(b)), slack});
  };
  for (int r = 0; r < h; ++r)
    for (int c = 0; c < w; ++c) {
      tie(c, r, c + 1, r, soft);
      tie(c, r, c, r + 1, soft);
      tie(c, r, c + 1, r + 1, soft + 1e-6 / std::max(1e-6, mass * 100));  // 어긋남은 조금 무르게 (천이 눕는다)
      tie(c, r, c - 1, r + 1, soft + 1e-6 / std::max(1e-6, mass * 100));
      if (bend > 0) {
        const double k = std::pow(10.0, 1.0 - 5.0 * std::clamp(bend, 0.0, 1.0)) * 0.01 / std::max(1e-6, mass * 100);
        tie(c, r, c + 2, r, k);
        tie(c, r, c, r + 2, k);
      }
    }
  retie();
}

void SoftBody::pin(uint32_t point, NodeId node, DVec3 at) {
  if (point >= p.size()) return;
  auto it = std::find_if(pins.begin(), pins.end(), [&](const Pin& k) { return k.point == point; });
  if (it == pins.end()) it = pins.insert(pins.end(), Pin{});
  *it = {point, node, at, p[point], p[point]};
  asleep = false;
  still = 0;
  retie();
}

void SoftBody::unpin(int point) {
  std::erase_if(pins, [&](const Pin& k) { return point < 0 || k.point == uint32_t(point); });
  asleep = false;
  still = 0;
  retie();
}

void SoftBody::retie() {
  inv_.assign(p.size(), 1 / std::max(1e-9, mass));
  leash_.assign(p.size(), {Leash{0, -1}, Leash{0, -1}});
  force_.resize(p.size());
  for (const Pin& k : pins) inv_[k.point] = 0;
  if (pins.empty()) return;
  for (size_t i = 0; i < p.size(); ++i) {
    if (inv_[i] == 0) continue;
    for (const Pin& k : pins) {  // 가까운 둘
      const double l = length(shape.rest(i) - shape.rest(k.point));
      auto& [a, b] = leash_[i];
      if (a.length < 0 || l < a.length) b = a, a = {k.point, l};
      else if (b.length < 0 || l < b.length) b = {k.point, l};
    }
  }
}

xf::Box SoftBody::bounds() const {
  xf::Box b;
  for (const DVec3& q : p) b.add(q);
  return b;
}

DVec3 SoftBody::normal(size_t i) const {
  const size_t w = size_t(shape.cols), c = i % w;
  const DVec3 x = p[c + 1 < w ? i + 1 : i] - p[c ? i - 1 : i], y = p[i >= w ? i - w : i] - p[i + w < p.size() ? i + w : i];
  const DVec3 m = cross(x, y);
  const double l = length(m);
  return l > 1e-12 ? m * (1 / l) : DVec3{0, 0, 0};
}

void step_soft(SoftBody& b, double dt, const SoftWorld& w) {
  const size_t n = b.p.size();
  if (!n || dt <= 0) return;
  const double h = dt / kSoftSubsteps, r = b.shape.rope ? b.shape.radius : b.thickness;
  // 바람과 공기 저항: 면에 수직으로 스치는 공기만 민다. 바람보다 빨라지지는 않는다
  std::fill(b.force_.begin(), b.force_.end(), DVec3{});
  if (b.wind > 0) {
    const double area = b.shape.rope ? b.shape.radius * 2 * b.shape.height / double(n) : b.shape.width * b.shape.height / double(n);
    const DVec3 mid = b.bounds().center();
    const DVec3 blow = w.wind ? w.wind(mid) : DVec3{};
    const double span = std::max(b.shape.width, b.shape.height);
    const bool wide = w.wind && span > 4;  // 큰 천은 자리마다 바람이 다르다
    for (size_t i = 0; i < n; ++i) {
      if (b.inv_[i] == 0) continue;
      const DVec3 air = wide ? w.wind(b.p[i]) : blow, rel = air - b.vel[i];
      DVec3 m;
      if (b.shape.rope) {
        const DVec3 t = b.p[std::min(i + 1, n - 1)] - b.p[i ? i - 1 : 0];
        const double l = length(t);
        const DVec3 u = l > 1e-9 ? t * (1 / l) : DVec3{0, -1, 0}, side = rel - u * dot(rel, u);
        const double s = length(side);
        m = s > 1e-9 ? side * (1 / s) : DVec3{};
      } else {
        m = b.normal(i);
      }
      const double v = dot(rel, m), push = 0.5 * 1.2 * 1.3 * area * std::abs(v) * v * b.wind * b.inv_[i];
      b.force_[i] = m * std::clamp(push, -std::abs(v) / dt * 0.5, std::abs(v) / dt * 0.5);
    }
  }
  bool meshes = false;
  for (const phys::Body* o : w.bodies) meshes = meshes || o->col.shape == phys::Shape::Mesh;
  static thread_local std::vector<DVec3> start;
  static thread_local std::vector<double> floor;
  start = b.p;
  if (w.ground) {  // 땅 높이는 단계마다 한 번만 묻는다
    floor.resize(n);
    for (size_t i = 0; i < n; ++i) floor[i] = w.ground(b.p[i].x, b.p[i].z);
  }
  const double keep = std::exp(-b.damping * h), more = 1 / (h * h);
  for (int s = 0; s < kSoftSubsteps; ++s) {
    const double at = double(s + 1) / kSoftSubsteps;
    for (size_t i = 0; i < n; ++i) {
      b.prev[i] = b.p[i];
      if (b.inv_[i] == 0) continue;
      DVec3 v = (b.vel[i] + (w.gravity * b.gravity + b.force_[i]) * h) * keep;
      if (const double l = length(v); l > kMaxSpeed) v = v * (kMaxSpeed / l);
      b.p[i] = b.p[i] + v * h;
    }
    for (const SoftBody::Pin& k : b.pins) b.p[k.point] = k.from + (k.to - k.from) * at;
    // 길이. 늘 같은 순서로 푼다 (앞뒤를 번갈면 단계 사이에 힘이 쌓여 천이 튄다)
    for (const SoftBody::Edge& e : b.edges) {
      const double wa = b.inv_[e.a], wb = b.inv_[e.b], sum = wa + wb + e.slack * more;
      if (wa + wb == 0) continue;
      const DVec3 d = b.p[e.a] - b.p[e.b];
      const double l = length(d);
      if (l < 1e-9) continue;
      const DVec3 c = d * ((l - e.rest) / (l * sum));
      b.p[e.a] = b.p[e.a] - c * wa;
      b.p[e.b] = b.p[e.b] + c * wb;
    }
    // 고정점에서 잰 길이보다 멀어지지 않게 (긴 것이 늘어지지 않는다)
    if (!b.pins.empty())
      for (size_t i = 0; i < n; ++i)
        for (const auto& k : b.leash_[i]) {
          if (k.length < 0) break;
          const DVec3 d = b.p[i] - b.p[k.pin];
          const double l = length(d), top = k.length * (1 + b.stretch);
          if (l > top && l > 1e-9) b.p[i] = b.p[k.pin] + d * (top / l);
        }
    auto touch = [&](size_t i, DVec3 m2, double depth, DVec3 vel) {
      b.p[i] = b.p[i] + m2 * depth;
      const DVec3 go = b.p[i] - b.prev[i] - vel * h, slide = go - m2 * dot(go, m2);
      const double l = length(slide);
      if (l > 1e-12) b.p[i] = b.p[i] - slide * std::min(1.0, b.friction * depth / l);
    };
    for (const phys::Body* o : w.bodies) {
      if (o->col.shape == phys::Shape::Mesh) continue;
      const bool moves = o->dynamic || o->kinematic;
      const DVec3 now = moves && !o->sleeping ? o->from + (o->pos - o->from) * at : o->pos;
      for (size_t i = 0; i < n; ++i) {
        DVec3 m2;
        double depth = 0;
        if (b.inv_[i] == 0 || !push_out(*o, now, b.p[i], r, &m2, &depth)) continue;
        touch(i, m2, depth, moves ? o->vel + cross(o->ang, b.p[i] - now) : DVec3{});
      }
    }
    for (const SoftCapsule& c : w.capsules) {
      const DVec3 lag = c.vel * (dt * (at - 1)), a = c.a + lag, axis = c.b - c.a;
      const double ll = dot(axis, axis);
      for (size_t i = 0; i < n; ++i) {
        if (b.inv_[i] == 0) continue;
        const double t = ll > 1e-12 ? std::clamp(dot(b.p[i] - a, axis) / ll, 0.0, 1.0) : 0;
        const DVec3 d = b.p[i] - (a + axis * t);
        const double l = length(d);
        if (l < c.r + r) touch(i, l > 1e-9 ? d * (1 / l) : DVec3{0, 0, 1}, c.r + r - l, c.vel);
      }
    }
    if (w.ground)
      for (size_t i = 0; i < n; ++i) {
        if (b.inv_[i] == 0) continue;
        const double y = floor[i];
        if (b.p[i].y < y + r) touch(i, {0, 1, 0}, y + r - b.p[i].y, {});
      }
    for (size_t i = 0; i < n; ++i) b.vel[i] = (b.p[i] - b.prev[i]) * (1 / h);
  }
  // 메시 충돌체: 이번 단계에 지나간 선분이 면을 뚫었으면 그 앞에 세운다
  if (meshes)
    for (const phys::Body* o : w.bodies) {
      if (o->col.shape != phys::Shape::Mesh) continue;
      for (size_t i = 0; i < n; ++i) {
        if (b.inv_[i] == 0) continue;
        const DVec3 d = b.p[i] - start[i];
        const double l = length(d);
        if (l < 1e-9) continue;
        phys::RayHit hit;
        if (!phys::raycast(*o, start[i], d * (1 / l), l + r, &hit)) continue;
        b.p[i] = hit.point + hit.normal * r;
        b.vel[i] = b.vel[i] - hit.normal * std::min(0.0, dot(b.vel[i], hit.normal));
        b.vel[i] = b.vel[i] * std::max(0.0, 1 - b.friction);
      }
    }
  for (SoftBody::Pin& k : b.pins) k.from = k.to;
  double far = 0;
  for (size_t i = 0; i < n; ++i) far = std::max(far, dot(b.p[i] - start[i], b.p[i] - start[i]));
  b.speed = std::sqrt(far) / dt;
  ++b.serial;
}

// ---------------------------------------------------------------- 컴포넌트

const char* cloth_schema() {
  return R"J({"type":"object","additionalProperties":false,"properties":{
    "width":{"type":"number","minimum":0.05,"maximum":100,"default":2,"title":"너비 (m)","x-unit":"length"},
    "height":{"type":"number","minimum":0.05,"maximum":100,"default":2,"title":"높이 (m)","x-unit":"length"},
    "columns":{"type":"integer","minimum":2,"maximum":64,"default":16,"title":"가로 칸 수"},
    "rows":{"type":"integer","minimum":2,"maximum":64,"default":16,"title":"세로 칸 수"},
    "pins":{"type":"string","enum":["top","corners","left","frame","none"],"default":"top","title":"고정하는 곳 (위쪽·위 두 귀퉁이·왼쪽·둘레·없음)"},
    "mass":{"type":"number","exclusiveMinimum":0,"maximum":100,"default":0.3,"title":"무게 (kg/m²)"},
    "stretch":{"type":"number","minimum":0,"maximum":1,"default":0,"title":"늘어나는 정도"},
    "bend":{"type":"number","minimum":0,"maximum":1,"default":0.2,"title":"빳빳함"},
    "damping":{"type":"number","minimum":0,"maximum":20,"default":0.3,"title":"잦아드는 빠르기"},
    "friction":{"type":"number","minimum":0,"maximum":2,"default":0.4,"title":"마찰"},
    "thickness":{"type":"number","minimum":0.001,"maximum":1,"default":0.03,"title":"부딪힐 때 띄우는 거리 (m)","x-unit":"length"},
    "wind":{"type":"number","minimum":0,"maximum":10,"default":1,"title":"바람 타는 정도"},
    "gravity":{"type":"number","minimum":-10,"maximum":10,"default":1,"title":"중력 배율"},
    "enabled":{"type":"boolean","default":true,"title":"켜기"}}})J";
}
const char* rope_schema() {
  return R"J({"type":"object","additionalProperties":false,"properties":{
    "length":{"type":"number","minimum":0.05,"maximum":500,"default":3,"title":"길이 (m)","x-unit":"length"},
    "radius":{"type":"number","minimum":0.001,"maximum":2,"default":0.03,"title":"반지름 (m)","x-unit":"length"},
    "segments":{"type":"integer","minimum":2,"maximum":128,"default":24,"title":"마디 수"},
    "to":{"type":"string","maxLength":120,"default":"","title":"다른 끝을 맬 노드 이름 (비면 늘어진다)"},
    "pinned":{"type":"boolean","default":true,"title":"첫 끝을 이 노드에 맨다"},
    "mass":{"type":"number","exclusiveMinimum":0,"maximum":1000,"default":0.5,"title":"무게 (kg/m)"},
    "stretch":{"type":"number","minimum":0,"maximum":1,"default":0,"title":"늘어나는 정도"},
    "bend":{"type":"number","minimum":0,"maximum":1,"default":0.1,"title":"빳빳함"},
    "damping":{"type":"number","minimum":0,"maximum":20,"default":0.3,"title":"잦아드는 빠르기"},
    "friction":{"type":"number","minimum":0,"maximum":2,"default":0.6,"title":"마찰"},
    "wind":{"type":"number","minimum":0,"maximum":10,"default":1,"title":"바람 타는 정도"},
    "gravity":{"type":"number","minimum":-10,"maximum":10,"default":1,"title":"중력 배율"},
    "enabled":{"type":"boolean","default":true,"title":"켜기"}}})J";
}

double soft_values(const Node& n, SoftBody* b) {
  const bool rope = !n.components["cloth"].is_obj();
  const Json& c = n.components[rope ? "rope" : "cloth"];
  const SoftShape& s = b->shape;
  b->mass = std::max(1e-6, (rope ? c.num("mass", 0.5) * s.height : c.num("mass", 0.3) * s.width * s.height) / double(s.points()));
  b->stretch = std::clamp(c.num("stretch", 0), 0.0, 1.0);
  b->damping = std::max(0.0, c.num("damping", 0.3));
  b->friction = std::max(0.0, c.num("friction", rope ? 0.6 : 0.4));
  b->thickness = std::max(0.001, c.num("thickness", 0.03));
  b->wind = std::max(0.0, c.num("wind", 1));
  b->gravity = c.num("gravity", 1);
  return c.num("bend", rope ? 0.1 : 0.2);
}

std::vector<int> soft_pins(const Node& n, const SoftShape& s) {
  std::vector<int> out;
  if (s.rope) {
    if (n.components["rope"].flag("pinned", true)) out.push_back(0);
    if (!n.components["rope"].str("to").empty()) out.push_back(-1);
    return out;
  }
  const std::string how = n.components["cloth"].str("pins", "top");
  for (int r = 0; r < s.rows; ++r)
    for (int c = 0; c < s.cols; ++c) {
      const bool side = c == 0 || c == s.cols - 1;
      if (how == "top" ? r == 0 : how == "corners" ? r == 0 && side : how == "left" ? c == 0 : how == "frame" && (side || r == 0 || r == s.rows - 1)) out.push_back(r * s.cols + c);
    }
  return out;
}

}  // namespace prism::editor
