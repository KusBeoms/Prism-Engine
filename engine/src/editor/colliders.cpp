#include "prism/editor/colliders.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <mutex>

#include "prism/editor/geometry.hpp"
#include "prism/editor/soft.hpp"
#include "prism/editor/state.hpp"

namespace prism::editor {
namespace {

using xf::cross;
using xf::dot;
using xf::length;
using xf::M3;

DVec3 vec3(const Json& a, DVec3 fallback) {
  if (!a.is_arr() || a.size() != 3) return fallback;
  return {a[0].as_num(), a[1].as_num(), a[2].as_num()};
}

Json num3(DVec3 v) {
  auto r = [](double x) { return std::round(x * 10000.0) / 10000.0; };
  const double xyz[3] = {r(v.x), r(v.y), r(v.z)};
  return Json::numbers(std::begin(xyz), std::end(xyz));
}

bool has_shape(const Node& n) { return n.components["mesh"].is_obj(); }

// 노드 안 좌표의 메시 점 (도형 변형까지)
std::vector<DVec3> local_points(const Node& n) {
  std::vector<DVec3> out;
  if (!has_shape(n)) return out;
  const Primitive& prim = primitive(node_shape(n));
  const xf::Affine sl = shape_local(n);
  out.reserve(prim.positions.size());
  for (const DVec3& p : prim.positions) out.push_back(sl.point(p));
  return out;
}

// 껍질·메시는 무겁다: 노드 모양·크기가 같으면 다시 쓴다
struct ShapeCache {
  std::mutex mu;
  std::map<std::string, std::shared_ptr<const phys::Hull>> hulls;
  std::map<std::string, std::shared_ptr<const phys::TriMesh>> meshes;
};
ShapeCache& cache() {
  static ShapeCache c;
  return c;
}
std::string shape_key(const Node& n, const ColliderSpec& s, DVec3 scale) {
  char b[160];
  std::snprintf(b, sizeof b, "|%.5g,%.5g,%.5g|%.5g,%.5g,%.5g", scale.x, scale.y, scale.z, s.center.x, s.center.y, s.center.z);
  return node_shape(n) + n.components["mesh"].stringify() + b;
}

}  // namespace

const char* body_kind_name(BodyKind k) {
  switch (k) {
    case BodyKind::Static: return "static";
    case BodyKind::Dynamic: return "dynamic";
    case BodyKind::Kinematic: return "kinematic";
    default: return "none";
  }
}

BodyKind body_kind(const Node& n) {
  if (soft_shape(n)) return BodyKind::None;  // 천과 밧줄은 따로 푼다
  if (n.components["wheel"].is_obj()) return BodyKind::None;  // 바퀴는 탈것이 광선으로 푼다
  const Json& c = n.components["collider"];
  if (c.is_obj() && !c.flag("enabled", true)) return BodyKind::None;
  const Json& b = n.components["body"];
  if (b.is_obj()) {
    const std::string t = b.str("type", "dynamic");
    if (t == "static") return BodyKind::Static;
    if (t == "kinematic") return BodyKind::Kinematic;
    return BodyKind::Dynamic;
  }
  if (has_shape(n) || c.is_obj()) return BodyKind::Static;
  return BodyKind::None;
}

ColliderSpec fit_collider(const Node& n, const std::string& shape) {
  ColliderSpec s;
  s.shape = shape == "sphere" || shape == "convex" || shape == "mesh" ? shape : "box";
  const xf::Box b = node_local_bounds(n);
  if (b.empty()) return s;
  s.center = (b.lo + b.hi) * 0.5;
  s.size = {std::max(0.01, b.hi.x - b.lo.x), std::max(0.01, b.hi.y - b.lo.y), std::max(0.01, b.hi.z - b.lo.z)};
  if (s.shape == "sphere") s.radius = std::max({s.size.x, s.size.y, s.size.z}) * 0.5;
  return s;
}

ColliderSpec collider_spec(const Node& n) {
  const Json& c = n.components["collider"];
  if (!c.is_obj()) {
    // 저절로: 구 도형은 구, 나머지는 감싸는 상자
    const std::string sh = node_shape(n);
    return fit_collider(n, sh == "sphere" ? "sphere" : "box");
  }
  ColliderSpec s = fit_collider(n, c.str("shape", "box"));
  s.center = vec3(c["center"], s.center);
  const DVec3 sz = vec3(c["size"], s.size);
  s.size = {std::max(0.01, sz.x), std::max(0.01, sz.y), std::max(0.01, sz.z)};
  s.radius = std::max(0.005, c.num("radius", s.radius));
  s.trigger = c.flag("trigger", false);
  s.fitted = true;
  return s;
}

Json collider_json(const ColliderSpec& s, bool enabled) {
  Json j = Json::object();
  j.set("shape", s.shape);
  j.set("center", num3(s.center));
  j.set("size", num3(s.size));
  j.set("radius", std::round(s.radius * 10000.0) / 10000.0);
  j.set("enabled", enabled);
  return j;
}

namespace {
// 노드 월드 변환을 크기와 돌림으로 나눈다 (기울어짐은 무시)
void split_world(const xf::Affine& w, DVec3* scale, M3* rot) {
  DVec3 s{length(w.l.col(0)), length(w.l.col(1)), length(w.l.col(2))};
  M3 r = w.l;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) r.m[i][j] /= std::max(1e-12, xf::get(s, j));
  if (xf::det(r) < 0) {  // 거울: 한 축을 뒤집어 오른손 돌림으로
    s.z = -s.z;
    for (int i = 0; i < 3; ++i) r.m[i][2] = -r.m[i][2];
  }
  // 직교로 다듬기
  const DVec3 x = xf::normalize(r.col(0));
  DVec3 y = r.col(1);
  y = xf::normalize(y - x * dot(x, y));
  const DVec3 z = cross(x, y);
  for (int i = 0; i < 3; ++i) {
    r.m[i][0] = xf::get(x, i);
    r.m[i][1] = xf::get(y, i);
    r.m[i][2] = xf::get(z, i);
  }
  *scale = s;
  *rot = r;
}
}  // namespace

bool pose_body(const Scene& sc, NodeBody& nb) {
  const xf::Affine w = node_world(sc, nb.id);
  DVec3 s;
  M3 r;
  split_world(w, &s, &r);
  if (length(s - nb.scale) > 1e-6 * (1.0 + length(nb.scale))) return false;
  nb.body.rot = r;
  nb.body.pos = w.point(nb.spec.center);
  return true;
}

std::optional<NodeBody> node_body(const Scene& sc, NodeId id) {
  const Node* n = sc.get(id);
  if (!n) return std::nullopt;
  NodeBody nb;
  nb.id = id;
  nb.kind = body_kind(*n);
  if (nb.kind == BodyKind::None) return std::nullopt;
  nb.spec = collider_spec(*n);
  const xf::Affine w = node_world(sc, id);
  DVec3 s;
  M3 r;
  split_world(w, &s, &r);
  nb.scale = s;
  const DVec3 as{std::abs(s.x), std::abs(s.y), std::abs(s.z)};
  phys::Body& b = nb.body;
  b.id = id;
  b.rot = r;
  b.pos = w.point(nb.spec.center);
  b.dynamic = nb.kind == BodyKind::Dynamic;
  b.kinematic = nb.kind == BodyKind::Kinematic;
  b.layer = uint8_t(std::max(0, layer_index(sc, n->components["collider"].str("layer"))));
  const Json& bj = n->components["body"];
  if (bj.is_obj()) {
    b.mass = std::max(1e-4, bj.num("mass", 1.0));
    b.friction = std::clamp(bj.num("friction", 0.5), 0.0, 2.0);
    b.restitution = std::clamp(bj.num("bounce", 0.0), 0.0, 1.0);
    b.gravity = bj.num("gravity", 1.0);
    if (nb.kind != BodyKind::Static) {
      b.vel = vec3(bj["velocity"], {0, 0, 0});
      b.ang = vec3(bj["angular_velocity"], {0, 0, 0}) * xf::kDeg;
    }
  }
  const std::string& shape = nb.spec.shape;
  phys::Collider& col = b.col;
  if (shape == "sphere") {
    col.shape = phys::Shape::Sphere;
    col.radius = std::max(0.005, nb.spec.radius * std::max({as.x, as.y, as.z}));
  } else if (shape == "convex" || shape == "mesh") {
    const std::vector<DVec3> lp = local_points(*n);
    // 몸체 기준 점: rᵀ(w(p) − 가운데) = 크기 × (p − c)
    auto body_point = [&](DVec3 p) { return xf::mul(p - nb.spec.center, s); };
    const std::string key = shape_key(*n, nb.spec, s);
    ShapeCache& C = cache();
    std::lock_guard<std::mutex> lock(C.mu);
    if (shape == "mesh" && !b.dynamic && lp.size() >= 3) {
      auto it = C.meshes.find(key);
      if (it == C.meshes.end()) {
        auto tm = std::make_shared<phys::TriMesh>();
        tm->v.reserve(lp.size());
        for (const DVec3& p : lp) {
          tm->v.push_back(body_point(p));
          tm->bounds.add(tm->v.back());
        }
        for (uint32_t i = 0; i + 2 < uint32_t(lp.size()); i += 3) {
          tm->idx.push_back(i);
          tm->idx.push_back(i + 1);
          tm->idx.push_back(i + 2);
        }
        if (C.meshes.size() > 256) C.meshes.clear();
        it = C.meshes.emplace(key, std::move(tm)).first;
      }
      col.shape = phys::Shape::Mesh;
      col.mesh = it->second;
    } else {
      auto it = C.hulls.find(key);
      if (it == C.hulls.end()) {
        std::vector<DVec3> bp;
        bp.reserve(lp.size());
        for (const DVec3& p : lp) bp.push_back(body_point(p));
        auto h = std::make_shared<phys::Hull>(phys::convex_hull(bp, 128));
        if (C.hulls.size() > 256) C.hulls.clear();
        it = C.hulls.emplace(key, std::move(h)).first;
      }
      if (!it->second->faces.empty()) {
        col.shape = phys::Shape::Convex;
        col.hull = it->second;
      } else {  // 납작하거나 점이 모자라면 상자
        col.shape = phys::Shape::Box;
        col.half = {std::max(0.005, nb.spec.size.x * 0.5 * as.x), std::max(0.005, nb.spec.size.y * 0.5 * as.y),
                    std::max(0.005, nb.spec.size.z * 0.5 * as.z)};
      }
    }
  } else {
    col.shape = phys::Shape::Box;
    col.half = {std::max(0.005, nb.spec.size.x * 0.5 * as.x), std::max(0.005, nb.spec.size.y * 0.5 * as.y),
                std::max(0.005, nb.spec.size.z * 0.5 * as.z)};
  }
  return nb;
}

int layer_index(const Scene& sc, std::string_view name) {
  if (name.empty() || name == kDefaultLayer) return 0;
  const Json& l = sc.physics()["layers"];
  for (size_t i = 0; l.is_arr() && i < l.size() && i < 31; ++i)
    if (l[i].as_str() == name) return int(i) + 1;
  return -1;
}

std::array<uint32_t, 32> layer_masks(const Scene& sc) {
  std::array<uint32_t, 32> m;
  m.fill(~0u);
  const Json& off = sc.physics()["off"];
  for (size_t i = 0; off.is_arr() && i < off.size(); ++i) {
    if (!off[i].is_arr() || off[i].size() != 2) continue;
    const int a = layer_index(sc, off[i][0].as_str()), b = layer_index(sc, off[i][1].as_str());
    if (a < 0 || b < 0) continue;
    m[size_t(a)] &= ~(1u << b);
    m[size_t(b)] &= ~(1u << a);
  }
  return m;
}

std::vector<NodeBody> scene_bodies(const Scene& sc) {
  std::vector<NodeBody> out;
  for (const auto& [id, n] : sc.nodes()) {
    if (body_kind(n) == BodyKind::None) continue;
    if (!n.components["body"].is_obj() && !n.components["collider"].is_obj()) {  // 움직이는 몸체에 달린 장식은 제 몸체와 부딪히지 않게 뺀다
      bool rides = false;
      for (const Node* up = n.parent ? sc.get(n.parent) : nullptr; up && !rides; up = up->parent ? sc.get(up->parent) : nullptr)
        rides = up->components["body"].is_obj() && (body_kind(*up) == BodyKind::Dynamic || body_kind(*up) == BodyKind::Kinematic);
      if (rides) continue;
    }
    const NodeFlags f = effective_flags(sc, id);
    if (f.hidden && !f.off_only) continue;
    if (auto nb = node_body(sc, id)) {
      nb->body.off = f.off;
      out.push_back(std::move(*nb));
    }
  }
  return out;
}

xf::Trs body_trs(const Scene& sc, const NodeBody& nb, const phys::Body& now) {
  const Node* n = sc.get(nb.id);
  xf::Trs trs = n ? node_trs(*n) : xf::Trs{};
  // 새 월드: 돌림 now.rot, 크기 그대로, 원점 = 가운데 − 돌림·(크기 × 충돌체 가운데)
  M3 l = now.rot;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) l.m[i][j] *= xf::get(nb.scale, j);
  const DVec3 origin = now.pos - l * nb.spec.center;
  xf::Affine world{l, origin};
  xf::Affine local = world;
  if (n && n->parent) local = xf::inverse(node_world(sc, n->parent)) * world;
  trs.position = local.t;
  // 부모 기준 돌림: 노드 크기로 나눈다
  M3 r = local.l;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) r.m[i][j] /= (std::abs(xf::get(trs.scale, j)) > 1e-12 ? xf::get(trs.scale, j) : 1.0);
  trs.rotation = xf::to_euler_deg(r);
  return trs;
}

const char* body_schema() {
  return R"J({"type":"object","additionalProperties":false,"properties":{
    "type":{"type":"string","enum":["dynamic","static","kinematic"],"default":"dynamic","title":"종류 (움직임·고정·스스로 움직임)"},
    "mass":{"type":"number","exclusiveMinimum":0,"maximum":1000000,"default":1,"title":"무게 (kg)"},
    "friction":{"type":"number","minimum":0,"maximum":2,"default":0.5,"title":"마찰"},
    "bounce":{"type":"number","minimum":0,"maximum":1,"default":0,"title":"튀기"},
    "gravity":{"type":"number","minimum":-10,"maximum":10,"default":1,"title":"중력 배율"},
    "sound_material":{"type":"string","maxLength":64,"default":"","title":"소리 재질 (프리셋 이름이나 재질 id, 비면 메시 재질)"},
    "velocity":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"default":[0,0,0],"title":"처음 속도 (m/s)","x-unit":"length"},
    "angular_velocity":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"default":[0,0,0],"title":"처음 돌기 (도/s)"}}})J";
}

const char* collider_schema() {
  return R"J({"type":"object","additionalProperties":false,"properties":{
    "shape":{"type":"string","enum":["box","sphere","convex","mesh"],"default":"box","title":"모양 (상자·구·볼록·메시)"},
    "center":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"default":[0,0,0],"title":"가운데 (노드 안)","x-unit":"length"},
    "size":{"type":"array","items":{"type":"number","exclusiveMinimum":0,"maximum":100000},"minItems":3,"maxItems":3,"default":[1,1,1],"title":"상자 크기 (노드 안)","x-unit":"length"},
    "radius":{"type":"number","exclusiveMinimum":0,"maximum":100000,"default":0.5,"title":"구 반지름 (노드 안)","x-unit":"length"},
    "layer":{"type":"string","maxLength":40,"default":"","title":"충돌 층 (비면 기본. physics.layer.add로 만든다)"},
    "trigger":{"type":"boolean","default":false,"title":"막지 않고 닿은 것만 알림 (스크립트 onContact)"},
    "enabled":{"type":"boolean","default":true,"title":"켜기"}}})J";
}

}  // namespace prism::editor
