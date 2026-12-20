// 메시 소켓 (sockets.hpp): 겉면 자리 찾기, 소켓 축, 붙은 노드 따라가기.
#include "prism/editor/sockets.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

#include "prism/editor/anim.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/mesh.hpp"

namespace prism::editor::sockets {
namespace {

DVec3 vec_of(const Json& j, DVec3 d) {
  if (!j.is_arr() || j.size() != 3 || !j[0].is_num() || !j[1].is_num() || !j[2].is_num()) return d;
  return {j[0].as_num(), j[1].as_num(), j[2].as_num()};
}

Json json_of(DVec3 v) {
  Json a = Json::array();
  a.push(v.x);
  a.push(v.y);
  a.push(v.z);
  return a;
}

DVec3 pos(const MeshData& m, uint32_t i) {
  const auto& p = m.positions[i];
  return {double(p[0]), double(p[1]), double(p[2])};
}

// Ericson, Real-Time Collision Detection 5.1.5: 삼각형 abc에서 p에 가장 가까운 점의 무게
DVec3 closest_bary(DVec3 p, DVec3 a, DVec3 b, DVec3 c) {
  const DVec3 ab = b - a, ac = c - a, ap = p - a;
  const double d1 = xf::dot(ab, ap), d2 = xf::dot(ac, ap);
  if (d1 <= 0 && d2 <= 0) return {1, 0, 0};
  const DVec3 bp = p - b;
  const double d3 = xf::dot(ab, bp), d4 = xf::dot(ac, bp);
  if (d3 >= 0 && d4 <= d3) return {0, 1, 0};
  const double vc = d1 * d4 - d3 * d2;
  if (vc <= 0 && d1 >= 0 && d3 <= 0) {
    const double v = d1 / (d1 - d3);
    return {1 - v, v, 0};
  }
  const DVec3 cp = p - c;
  const double d5 = xf::dot(ab, cp), d6 = xf::dot(ac, cp);
  if (d6 >= 0 && d5 <= d6) return {0, 0, 1};
  const double vb = d5 * d2 - d1 * d6;
  if (vb <= 0 && d2 >= 0 && d6 <= 0) {
    const double w = d2 / (d2 - d6);
    return {1 - w, 0, w};
  }
  const double va = d3 * d6 - d5 * d4;
  if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) {
    const double w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
    return {0, 1 - w, w};
  }
  const double denom = 1.0 / (va + vb + vc);
  const double v = vb * denom, w = vc * denom;
  return {1 - v - w, v, w};
}

size_t triangles(const MeshData& m) { return m.indices.size() / 3; }

bool valid_triangle(const MeshData& m, uint32_t t) {
  if (size_t(t) >= triangles(m)) return false;
  for (int k = 0; k < 3; ++k)
    if (m.indices[size_t(t) * 3 + size_t(k)] >= m.positions.size()) return false;
  return true;
}

}  // namespace

std::vector<Socket> parse(const Json& component) {
  std::vector<Socket> out;
  const Json& list = component["list"];
  if (!list.is_arr()) return out;
  for (const Json& j : list.arr()) {
    if (!j.is_obj()) continue;
    Socket s;
    s.name = j.str("name");
    if (s.name.empty()) continue;
    s.triangle = uint32_t(std::max(0.0, j.num("triangle", 0)));
    s.bary = vec_of(j["bary"], s.bary);
    const double sum = s.bary.x + s.bary.y + s.bary.z;
    if (std::abs(sum) > 1e-12) s.bary = s.bary * (1.0 / sum);
    else s.bary = {1, 0, 0};
    s.offset = j.num("offset", 0);
    s.align = j.flag("align", true);
    out.push_back(std::move(s));
  }
  return out;
}

Json to_json(const std::vector<Socket>& list) {
  Json arr = Json::array();
  for (const Socket& s : list) {
    Json j = Json::object();
    j.set("name", s.name);
    j.set("triangle", double(s.triangle));
    j.set("bary", json_of(s.bary));
    j.set("offset", s.offset);
    j.set("align", s.align);
    arr.push(std::move(j));
  }
  Json c = Json::object();
  c.set("list", std::move(arr));
  return c;
}

const Socket* find(const std::vector<Socket>& list, const std::string& name) {
  for (const Socket& s : list)
    if (s.name == name) return &s;
  return nullptr;
}

bool posed_mesh(const Scene& sc, NodeId id, MeshData* out) {
  const Node* n = sc.get(id);
  if (!n) return false;
  if (n->components["skin"].is_obj() && anim::skinned_mesh(sc, id, out)) return true;
  return node_edit_mesh(*n, out);
}

bool closest(const MeshData& m, DVec3 p, Closest* out) {
  bool found = false;
  double best = std::numeric_limits<double>::max();
  for (uint32_t t = 0; size_t(t) < triangles(m); ++t) {
    if (!valid_triangle(m, t)) continue;
    const DVec3 a = pos(m, m.indices[size_t(t) * 3]), b = pos(m, m.indices[size_t(t) * 3 + 1]),
                c = pos(m, m.indices[size_t(t) * 3 + 2]);
    const DVec3 w = closest_bary(p, a, b, c);
    const DVec3 q = a * w.x + b * w.y + c * w.z;
    const double d = xf::length(q - p);
    if (d < best - 1e-12) {
      best = d;
      found = true;
      *out = {t, w, q, d};
    }
  }
  return found;
}

bool at_vertex(const MeshData& m, uint32_t vertex, Closest* out) {
  for (uint32_t t = 0; size_t(t) < triangles(m); ++t) {
    if (!valid_triangle(m, t)) continue;
    for (int k = 0; k < 3; ++k)
      if (m.indices[size_t(t) * 3 + size_t(k)] == vertex) {
        DVec3 w{0, 0, 0};
        xf::set(w, k, 1.0);
        *out = {t, w, pos(m, vertex), 0};
        return true;
      }
  }
  return false;
}

bool frame(const MeshData& m, const Socket& s, xf::Affine* out) {
  if (!valid_triangle(m, s.triangle)) return false;
  const size_t i = size_t(s.triangle) * 3;
  const DVec3 a = pos(m, m.indices[i]), b = pos(m, m.indices[i + 1]), c = pos(m, m.indices[i + 2]);
  const DVec3 p = a * s.bary.x + b * s.bary.y + c * s.bary.z;
  DVec3 n = xf::normalize(xf::cross(b - a, c - a));  // 앞면은 반시계
  if (xf::length(n) < 0.5) n = {0, 1, 0};
  xf::Affine f;
  f.t = p + n * s.offset;
  if (s.align) {
    // y = 법선, x = 첫 모서리를 법선에 수직으로, z = x × y
    DVec3 x = b - a;
    x = xf::normalize(x - n * xf::dot(x, n));
    if (xf::length(x) < 0.5) x = std::abs(n.x) < 0.9 ? xf::normalize(xf::cross({0, 0, 1}, n)) : DVec3{0, 0, 1};
    const DVec3 z = xf::cross(x, n);
    for (int r = 0; r < 3; ++r) {
      f.l.m[r][0] = xf::get(x, r);
      f.l.m[r][1] = xf::get(n, r);
      f.l.m[r][2] = xf::get(z, r);
    }
  }
  *out = f;
  return true;
}

std::vector<WorldSocket> world_sockets(const Scene& sc, NodeId id) {
  std::vector<WorldSocket> out;
  const Node* n = sc.get(id);
  if (!n) return out;
  const std::vector<Socket> list = parse(n->components["sockets"]);
  if (list.empty()) return out;
  MeshData m;
  const bool have = posed_mesh(sc, id, &m);
  const xf::Affine w = node_world(sc, id);
  // 법선은 역전치로 (크기가 고르지 않아도 겉면에 수직)
  const xf::M3 nt = xf::inverse(w.l).transposed();
  for (const Socket& s : list) {
    WorldSocket ws;
    ws.name = s.name;
    xf::Affine f;
    if (have && frame(m, s, &f)) {
      ws.valid = true;
      ws.point = w.point(f.t);
      const size_t i = size_t(s.triangle) * 3;
      const DVec3 a = pos(m, m.indices[i]), b = pos(m, m.indices[i + 1]), c = pos(m, m.indices[i + 2]);
      ws.normal = xf::normalize(nt * xf::normalize(xf::cross(b - a, c - a)));
    }
    out.push_back(std::move(ws));
  }
  return out;
}

int update_attached(Scene& sc, NodeId only) {
  std::vector<NodeId> ids;
  if (only) {
    if (const Node* n = sc.get(only); n && n->components["attach"].is_obj()) ids.push_back(only);
  } else {
    for (const auto& [id, n] : sc.nodes())
      if (n.components["attach"].is_obj()) ids.push_back(id);
  }
  if (ids.empty()) return 0;
  struct Target {
    bool have = false;
    MeshData mesh;
    std::vector<Socket> list;
  };
  std::map<NodeId, Target> cache;  // 같은 부모의 메시는 한 번만 굽는다
  int changed = 0;
  for (NodeId id : ids) {
    const Node* n = sc.get(id);
    if (!n || !n->parent) continue;
    auto [it, fresh] = cache.try_emplace(n->parent);
    Target& t = it->second;
    if (fresh) {
      const Node* p = sc.get(n->parent);
      t.list = parse(p->components["sockets"]);
      t.have = !t.list.empty() && posed_mesh(sc, n->parent, &t.mesh);
    }
    if (!t.have) continue;
    const Json& at = n->components["attach"];
    const Socket* s = find(t.list, at.str("socket"));
    if (!s) continue;
    xf::Affine f;
    if (!frame(t.mesh, *s, &f)) continue;
    xf::Trs off;
    off.position = vec_of(at["position"], {0, 0, 0});
    off.rotation = vec_of(at["rotation"], {0, 0, 0});
    xf::Trs local = xf::decompose(f * off.affine());
    const xf::Trs now = node_trs(*n);
    local.scale = now.scale;
    if (xf::length(local.position - now.position) < 1e-9 && xf::length(local.rotation - now.rotation) < 1e-7) continue;
    Json tr = n->components["transform"];
    set_trs(tr, local);
    sc.set_component(id, "transform", std::move(tr));
    ++changed;
  }
  return changed;
}

}  // namespace prism::editor::sockets
