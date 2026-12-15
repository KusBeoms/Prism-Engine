#include "prism/editor/decal.hpp"

#include <algorithm>
#include <cmath>

#include "prism/city/city_model.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/state.hpp"

namespace prism::editor {

using xf::Box;

namespace {

constexpr double kLift = 0.005;          // 표면에서 띄우는 거리(m): 깊이 다툼을 막는다
constexpr size_t kMaxVertices = 300000;  // 조각 메시 한도

double num_or(const Json& j, double d) { return j.is_num() ? j.as_num() : d; }

// 볼록 다각형을 축 평면 하나로 자른다: keep(p) = sign * p[axis] <= 0.5
void clip(std::vector<DVec3>& poly, int axis, double sign) {
  if (poly.empty()) return;
  std::vector<DVec3> out;
  out.reserve(poly.size() + 2);
  auto dist = [&](const DVec3& p) { return 0.5 - sign * xf::get(p, axis); };  // 0 이상이면 안쪽
  for (size_t i = 0; i < poly.size(); ++i) {
    const DVec3& a = poly[i];
    const DVec3& b = poly[(i + 1) % poly.size()];
    const double da = dist(a), db = dist(b);
    if (da >= 0) out.push_back(a);
    if ((da >= 0) != (db >= 0)) out.push_back(a + (b - a) * (da / (da - db)));
  }
  poly = std::move(out);
}

bool overlaps(const Box& a, const Box& b) {
  return !(a.empty() || b.empty() || a.hi.x < b.lo.x || b.hi.x < a.lo.x || a.hi.y < b.lo.y || b.hi.y < a.lo.y ||
           a.hi.z < b.lo.z || b.hi.z < a.lo.z);
}

struct Builder {
  xf::Affine frame, inv;
  DVec3 up;
  double cos_max = 0;
  std::vector<DecalVertex> out;

  // n: 바깥 법선(월드). 위를 너무 비켜 보면 버린다.
  void add(DVec3 a, DVec3 b, DVec3 c, DVec3 n) {
    if (out.size() >= kMaxVertices) return;
    if (xf::dot(n, up) < cos_max) return;
    std::vector<DVec3> poly = {inv.point(a), inv.point(b), inv.point(c)};
    // 빠른 거르기: 세 점이 모두 한 면 바깥이면 버린다
    for (int ax = 0; ax < 3; ++ax) {
      const double p0 = xf::get(poly[0], ax), p1 = xf::get(poly[1], ax), p2 = xf::get(poly[2], ax);
      if ((p0 > 0.5 && p1 > 0.5 && p2 > 0.5) || (p0 < -0.5 && p1 < -0.5 && p2 < -0.5)) return;
    }
    for (int ax = 0; ax < 3; ++ax) {
      clip(poly, ax, 1);
      clip(poly, ax, -1);
    }
    if (poly.size() < 3) return;
    auto vert = [&](const DVec3& q) {
      DecalVertex v;
      v.position = frame.point(q) + n * kLift;
      v.normal = n;
      v.uv = {float(std::clamp(q.x + 0.5, 0.0, 1.0)), float(std::clamp(q.z + 0.5, 0.0, 1.0))};
      return v;
    };
    for (size_t i = 1; i + 1 < poly.size(); ++i) {
      out.push_back(vert(poly[0]));
      out.push_back(vert(poly[i]));
      out.push_back(vert(poly[i + 1]));
    }
  }
};

}  // namespace

DecalSettings decal_settings(const Node& node) {
  DecalSettings s;
  const Json& d = node.components["decal"];
  if (!d.is_obj()) return s;
  s.material = d.str("material");
  if (const Json& c = d["color"]; c.is_arr() && c.size() == 3) s.color = {c[0].as_num(), c[1].as_num(), c[2].as_num()};
  if (const Json& z = d["size"]; z.is_arr() && z.size() == 2) {
    s.width = std::max(1e-3, z[0].as_num());
    s.height = std::max(1e-3, z[1].as_num());
  }
  s.depth = std::max(1e-3, num_or(d["depth"], s.depth));
  s.opacity = std::clamp(num_or(d["opacity"], s.opacity), 0.0, 1.0);
  s.angle = std::clamp(num_or(d["angle"], s.angle), 0.0, 180.0);
  s.world = d.flag("world", true);
  return s;
}

Box decal_box(const Node& node) {
  const DecalSettings s = decal_settings(node);
  Box b;
  b.add({-s.width / 2, -s.depth / 2, -s.height / 2});
  b.add({s.width / 2, s.depth / 2, s.height / 2});
  return b;
}

xf::Affine decal_frame(const Scene& scene, NodeId id) {
  const Node* n = scene.get(id);
  if (!n) return {};
  const DecalSettings s = decal_settings(*n);
  xf::Affine size;
  size.l.m[0][0] = s.width;
  size.l.m[1][1] = s.depth;
  size.l.m[2][2] = s.height;
  return node_world(scene, id) * size;
}

std::vector<DecalVertex> decal_surface(const Scene& scene, NodeId id, const DecalWorld& world) {
  const Node* self = scene.get(id);
  if (!self || !self->components["decal"].is_obj()) return {};
  const DecalSettings s = decal_settings(*self);
  Builder b;
  b.frame = decal_frame(scene, id);
  if (std::abs(xf::det(b.frame.l)) < 1e-12) return {};
  b.inv = xf::inverse(b.frame);
  b.up = xf::normalize(b.frame.l.col(1));
  b.cos_max = std::cos(s.angle * xf::kDeg) - 1e-9;
  Box unit;
  unit.add({-0.5, -0.5, -0.5});
  unit.add({0.5, 0.5, 0.5});
  const Box wbox = xf::transform_box(b.frame, unit);

  // 메시 노드 (다른 데칼과 숨긴 노드는 빼고)
  for (const auto& [nid, node] : scene.nodes()) {
    if (nid == id || !node.components["mesh"].is_obj() || node.components["decal"].is_obj()) continue;
    if (effective_flags(scene, nid).hidden) continue;
    if (!overlaps(node_world_bounds(scene, nid), wbox)) continue;
    const Primitive& p = primitive(node_shape(node));
    const xf::Affine m = node_world(scene, nid) * shape_local(node);
    const xf::M3 nm = xf::inverse(m.l).transposed();  // 법선 행렬
    for (size_t i = 0; i + 2 < p.positions.size(); i += 3) {
      const DVec3 a = m.point(p.positions[i]), c1 = m.point(p.positions[i + 1]), c2 = m.point(p.positions[i + 2]);
      DVec3 n = xf::normalize(xf::cross(c1 - a, c2 - a));
      if (xf::length(n) < 0.5) continue;  // 납작한 삼각형
      if (i + 2 < p.normals.size()) {
        const DVec3 vn = nm * (p.normals[i] + p.normals[i + 1] + p.normals[i + 2]);
        if (xf::dot(vn, n) < 0) n = -n;
      }
      b.add(a, c1, c2, n);
    }
  }
  // 바깥 표면 (도시·땅): 감김 방향을 모르므로 위를 보는 쪽을 앞으로 친다
  if (world && s.world) {
    std::vector<DVec3> tris;
    world(wbox, tris);
    for (size_t i = 0; i + 2 < tris.size(); i += 3) {
      DVec3 n = xf::normalize(xf::cross(tris[i + 1] - tris[i], tris[i + 2] - tris[i]));
      if (xf::length(n) < 0.5) continue;
      if (xf::dot(n, b.up) < 0) n = -n;
      b.add(tris[i], tris[i + 1], tris[i + 2], n);
    }
  }
  return std::move(b.out);
}

DecalWorld editor_decal_world(Editor& editor, bool with_city) {
  return [&editor, with_city](const Box& box, std::vector<DVec3>& tris) {
    const size_t start = tris.size();
    city::CityModel& city = editor.city_model();
    if (with_city && city.ok()) {
      const double cell = city.cell_size() > 0 ? city.cell_size() : 64.0;
      // 삼각형은 무게중심이 든 칸에 있으니 한 칸 넓혀 본다
      const int x0 = int(std::floor(box.lo.x / cell)) - 1, x1 = int(std::floor(box.hi.x / cell)) + 1;
      const int z0 = int(std::floor(box.lo.z / cell)) - 1, z1 = int(std::floor(box.hi.z / cell)) + 1;
      const auto& cells = city.cells();
      for (int cx = x0; cx <= x1; ++cx)
        for (int cz = z0; cz <= z1; ++cz) {
          auto it = cells.find({cx, cz});
          if (it == cells.end()) continue;
          const auto& t = it->second.triangles;
          for (size_t i = 0; i + 2 < t.size(); i += 3) {
            Box tb;
            for (size_t k = 0; k < 3; ++k) tb.add({t[i + k].px, t[i + k].py, t[i + k].pz});
            if (!overlaps(tb, box)) continue;
            for (size_t k = 0; k < 3; ++k) tris.push_back({t[i + k].px, t[i + k].py, t[i + k].pz});
          }
        }
    }
    if (tris.size() > start) return;
    // 도시가 없는 자리: 땅 높이(없으면 y=0)의 평면
    const DVec3 c = box.center();
    double y = 0;
    if (editor.ground_height) {
      y = editor.ground_height(c.x, c.z, box.hi.y);
      if (std::isnan(y)) return;
    }
    if (y < box.lo.y || y > box.hi.y) return;
    const DVec3 a{box.lo.x, y, box.lo.z}, b{box.hi.x, y, box.lo.z}, d{box.hi.x, y, box.hi.z}, e{box.lo.x, y, box.hi.z};
    tris.insert(tris.end(), {a, e, d, a, d, b});
  };
}

DVec3 decal_rotation(DVec3 normal, DVec3 forward) {
  const DVec3 y = xf::normalize(normal);
  if (xf::length(y) < 0.5) return {0, 0, 0};
  // 데칼의 +z(그림 아래쪽) = forward의 반대를 면에 눕힌 것
  DVec3 z = -forward - y * xf::dot(-forward, y);
  if (xf::length(z) < 1e-6) {
    const DVec3 alt = std::abs(y.y) < 0.9 ? DVec3{0, 1, 0} : DVec3{0, 0, 1};
    z = alt - y * xf::dot(alt, y);
  }
  z = xf::normalize(z);
  const DVec3 x = xf::cross(y, z);
  xf::M3 r;
  for (int i = 0; i < 3; ++i) {
    r.m[i][0] = xf::get(x, i);
    r.m[i][1] = xf::get(y, i);
    r.m[i][2] = xf::get(z, i);
  }
  return xf::to_euler_deg(r);
}

}  // namespace prism::editor
