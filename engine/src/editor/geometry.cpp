#include "prism/editor/geometry.hpp"

#include <cmath>
#include <map>

namespace prism::editor {

using xf::Box;
using xf::kPiD;

namespace {

struct Builder {
  Primitive p;
  void tri(DVec3 a, DVec3 b, DVec3 c) {
    const DVec3 n = xf::normalize(xf::cross(b - a, c - a));
    tri(a, b, c, n, n, n);
  }
  void tri(DVec3 a, DVec3 b, DVec3 c, DVec3 na, DVec3 nb, DVec3 nc) {
    p.positions.insert(p.positions.end(), {a, b, c});
    p.normals.insert(p.normals.end(), {na, nb, nc});
  }
  void quad(DVec3 a, DVec3 b, DVec3 c, DVec3 d) {  // 반시계(바깥에서 볼 때)
    tri(a, b, c);
    tri(a, c, d);
  }
  Primitive done() {
    for (const DVec3& v : p.positions) p.bounds.add(v);
    return std::move(p);
  }
};

Primitive make_box() {
  Builder b;
  const double h = 0.5;
  const DVec3 c[8] = {{-h, -h, -h}, {h, -h, -h}, {h, h, -h}, {-h, h, -h},
                      {-h, -h, h},  {h, -h, h},  {h, h, h},  {-h, h, h}};
  b.quad(c[4], c[5], c[6], c[7]);  // +z
  b.quad(c[1], c[0], c[3], c[2]);  // -z
  b.quad(c[5], c[1], c[2], c[6]);  // +x
  b.quad(c[0], c[4], c[7], c[3]);  // -x
  b.quad(c[3], c[7], c[6], c[2]);  // +y
  b.quad(c[0], c[1], c[5], c[4]);  // -y
  return b.done();
}

Primitive make_plane() {
  Builder b;
  const double h = 0.5;
  b.quad({-h, 0, h}, {h, 0, h}, {h, 0, -h}, {-h, 0, -h});  // 위
  b.quad({-h, 0, -h}, {h, 0, -h}, {h, 0, h}, {-h, 0, h});  // 아래(뒤에서도 보이게)
  Primitive p = b.done();
  p.bounds.lo.y = -0.005;
  p.bounds.hi.y = 0.005;
  return p;
}

Primitive make_sphere() {
  Builder b;
  const int seg = 24, rings = 12;
  auto at = [&](int i, int j) {
    const double th = kPiD * double(j) / rings, ph = 2 * kPiD * double(i) / seg;
    return DVec3{0.5 * std::sin(th) * std::cos(ph), 0.5 * std::cos(th), -0.5 * std::sin(th) * std::sin(ph)};
  };
  for (int j = 0; j < rings; ++j)
    for (int i = 0; i < seg; ++i) {
      const DVec3 a = at(i, j), c = at(i + 1, j + 1), d = at(i, j + 1), e = at(i + 1, j);
      auto n = [](DVec3 v) { return xf::normalize(v); };
      if (j > 0) b.tri(a, d, e, n(a), n(d), n(e));
      if (j < rings - 1) b.tri(e, d, c, n(e), n(d), n(c));
    }
  return b.done();
}

// 원기둥(top_r == bottom_r)과 원뿔(top_r == 0)
Primitive make_round(double top_r, double bottom_r) {
  Builder b;
  const int seg = 24;
  auto ring = [&](int i, double y, double r) {
    const double a = 2 * kPiD * double(i) / seg;
    return DVec3{r * std::cos(a), y, -r * std::sin(a)};
  };
  const double slope = (bottom_r - top_r);  // 높이 1에 대한 반지름 차
  for (int i = 0; i < seg; ++i) {
    const DVec3 b0 = ring(i, -0.5, bottom_r), b1 = ring(i + 1, -0.5, bottom_r);
    const DVec3 t0 = ring(i, 0.5, top_r), t1 = ring(i + 1, 0.5, top_r);
    auto side_n = [&](int k) {
      const double a = 2 * kPiD * double(k) / seg;
      return xf::normalize(DVec3{std::cos(a), slope, -std::sin(a)});
    };
    if (top_r > 0) b.tri(b0, b1, t1, side_n(i), side_n(i + 1), side_n(i + 1));
    b.tri(b0, t1, t0, side_n(i), side_n(i + 1), side_n(i));
    if (top_r > 0) b.tri({0, 0.5, 0}, t0, t1);
    b.tri({0, -0.5, 0}, b1, b0);
  }
  return b.done();
}

// 광원 아이콘: 팔면체
Primitive make_octa() {
  Builder b;
  const double r = 0.5;
  const DVec3 px{r, 0, 0}, nx{-r, 0, 0}, py{0, r, 0}, ny{0, -r, 0}, pz{0, 0, r}, nz{0, 0, -r};
  b.tri(pz, px, py); b.tri(px, nz, py); b.tri(nz, nx, py); b.tri(nx, pz, py);
  b.tri(px, pz, ny); b.tri(nz, px, ny); b.tri(nx, nz, ny); b.tri(pz, nx, ny);
  return b.done();
}

// 카메라 아이콘: -z를 보는 사각뿔 + 몸통
Primitive make_camera() {
  Builder b;
  const DVec3 apex{0, 0, 0};
  const double w = 0.35, h = 0.25, d = -0.6;
  const DVec3 c0{-w, -h, d}, c1{w, -h, d}, c2{w, h, d}, c3{-w, h, d};
  b.tri(apex, c0, c1); b.tri(apex, c1, c2); b.tri(apex, c2, c3); b.tri(apex, c3, c0);
  b.quad(c3, c2, c1, c0);
  // 몸통 상자 (뒤쪽)
  const double bw = 0.2, bh = 0.2, z0 = 0.0, z1 = 0.4;
  const DVec3 k[8] = {{-bw, -bh, z0}, {bw, -bh, z0}, {bw, bh, z0}, {-bw, bh, z0},
                      {-bw, -bh, z1}, {bw, -bh, z1}, {bw, bh, z1}, {-bw, bh, z1}};
  b.quad(k[4], k[5], k[6], k[7]);
  b.quad(k[5], k[1], k[2], k[6]);
  b.quad(k[0], k[4], k[7], k[3]);
  b.quad(k[3], k[7], k[6], k[2]);
  b.quad(k[0], k[1], k[5], k[4]);
  return b.done();
}

DVec3 vec3_of(const Json& j, DVec3 d) {
  if (!j.is_arr() || j.size() != 3) return d;
  for (size_t i = 0; i < 3; ++i)
    if (!j[i].is_num()) return d;
  return {j[0].as_num(), j[1].as_num(), j[2].as_num()};
}

Json json_of(DVec3 v) {
  Json a = Json::array();
  a.push(v.x);
  a.push(v.y);
  a.push(v.z);
  return a;
}

}  // namespace

const Primitive& primitive(std::string_view shape) {
  static const std::map<std::string, Primitive, std::less<>> kAll = [] {
    std::map<std::string, Primitive, std::less<>> m;
    m.emplace("box", make_box());
    m.emplace("plane", make_plane());
    m.emplace("sphere", make_sphere());
    m.emplace("cylinder", make_round(0.5, 0.5));
    m.emplace("cone", make_round(0.0, 0.5));
    m.emplace("light", make_octa());
    m.emplace("camera", make_camera());
    return m;
  }();
  auto it = kAll.find(shape);
  return it != kAll.end() ? it->second : kAll.find("box")->second;
}

xf::Trs node_trs(const Node& node) {
  const Json& t = node.components["transform"];
  xf::Trs r;
  if (!t.is_obj()) return r;
  r.position = vec3_of(t["position"], r.position);
  r.rotation = vec3_of(t["rotation"], r.rotation);
  r.scale = vec3_of(t["scale"], r.scale);
  return r;
}

void set_trs(Json& transform, const xf::Trs& t) {
  if (!transform.is_obj()) transform = Json::object();
  transform.set("position", json_of(t.position));
  transform.set("rotation", json_of(t.rotation));
  transform.set("scale", json_of(t.scale));
}

xf::Affine node_world(const Scene& scene, NodeId id) {
  xf::Affine w;
  int guard = 0;
  for (const Node* n = scene.get(id); n && guard < 10000; n = n->parent ? scene.get(n->parent) : nullptr, ++guard)
    w = node_trs(*n).affine() * w;
  return w;
}

std::string node_shape(const Node& node) {
  const Json& m = node.components["mesh"];
  if (m.is_obj()) return m.str("shape", "box");
  if (node.components.has("light")) return "light";
  if (node.components.has("camera")) return "camera";
  return {};
}

xf::Affine shape_local(const Node& node) {
  xf::Affine a;
  const Json& m = node.components["mesh"];
  if (!m.is_obj()) return a;
  const DVec3 size = vec3_of(m["size"], {1, 1, 1});
  for (int i = 0; i < 3; ++i) {
    a.l.m[0][i] = 0;
    a.l.m[1][i] = 0;
    a.l.m[2][i] = 0;
  }
  a.l.m[0][0] = size.x;
  a.l.m[1][1] = size.y;
  a.l.m[2][2] = size.z;
  a.t = vec3_of(m["offset"], {0, 0, 0});
  return a;
}

xf::Box node_local_bounds(const Node& node) {
  const std::string shape = node_shape(node);
  if (shape.empty()) {
    Box b;
    b.add({-0.15, -0.15, -0.15});
    b.add({0.15, 0.15, 0.15});
    return b;
  }
  return xf::transform_box(shape_local(node), primitive(shape).bounds);
}

xf::Box node_world_bounds(const Scene& scene, NodeId id) {
  const Node* n = scene.get(id);
  if (!n) return {};
  return xf::transform_box(node_world(scene, id), node_local_bounds(*n));
}

Hit pick(const Scene& scene, const xf::Ray& ray, const std::function<bool(const Node&)>& accept) {
  Hit best;
  for (const auto& [id, node] : scene.nodes()) {
    if (accept && !accept(node)) continue;
    const xf::Affine world = node_world(scene, id);
    const Box local = node_local_bounds(node);
    const double t_box = xf::ray_obb(ray, world, local);
    if (t_box < 0 || (best.id && t_box > best.t)) continue;
    const std::string shape = node_shape(node);
    if (!node.components["mesh"].is_obj()) {
      // 광원·카메라·빈 노드: 상자에 맞으면 고른다. 법선은 상자 면 대신 광선 반대쪽
      best = {id, t_box, ray.at(t_box), -ray.dir};
      continue;
    }
    const Primitive& p = primitive(shape);
    const xf::Affine m = world * shape_local(node);
    for (size_t i = 0; i + 2 < p.positions.size(); i += 3) {
      const DVec3 a = m.point(p.positions[i]), b = m.point(p.positions[i + 1]), c = m.point(p.positions[i + 2]);
      const double t = xf::ray_triangle(ray, a, b, c);
      if (t < 0 || (best.id && t >= best.t)) continue;
      DVec3 n = xf::normalize(xf::cross(b - a, c - a));
      if (xf::dot(n, ray.dir) > 0) n = -n;
      best = {id, t, ray.at(t), n};
    }
  }
  return best;
}

}  // namespace prism::editor
