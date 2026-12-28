#include "prism/editor/soft.hpp"
#include "prism/editor/geometry.hpp"

#include "prism/editor/decal.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/water.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <unordered_set>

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
  Primitive p = b.done();
  // 위도·경도 UV (그림이 이음매 하나로 감싼다): 같은 차례로 삼각형마다
  auto uv = [&](int i, int j) { return std::array<float, 2>{float(i) / float(seg), float(j) / float(rings)}; };
  p.uvs.reserve(p.positions.size());
  for (int j = 0; j < rings; ++j)
    for (int i = 0; i < seg; ++i) {
      if (j > 0)
        for (auto t : {uv(i, j), uv(i, j + 1), uv(i + 1, j)}) p.uvs.push_back(t);
      if (j < rings - 1)
        for (auto t : {uv(i + 1, j), uv(i, j + 1), uv(i + 1, j + 1)}) p.uvs.push_back(t);
    }
  if (p.uvs.size() != p.positions.size()) p.uvs.clear();
  return p;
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
    b.tri(b0, b1, t1, side_n(i), side_n(i + 1), side_n(i + 1));
    if (top_r > 0) b.tri(b0, t1, t0, side_n(i), side_n(i + 1), side_n(i));  // 원뿔은 꼭짓점이 겹쳐 이 삼각형이 없다
    if (top_r > 0) b.tri({0, 0.5, 0}, t0, t1);
    b.tri({0, -0.5, 0}, b1, b0);
  }
  return b.done();
}

// 계단: 단위 상자 안에서 -z 쪽으로 올라간다 (6단)
Primitive make_stairs() {
  Builder b;
  const int n = 6;
  for (int i = 0; i < n; ++i) {
    const double z1 = 0.5 - double(i) / n, z0 = 0.5 - double(i + 1) / n, y1 = -0.5 + double(i + 1) / n;
    const double x0 = -0.5, x1 = 0.5, y0 = -0.5;
    const DVec3 c[8] = {{x0, y0, z0}, {x1, y0, z0}, {x1, y1, z0}, {x0, y1, z0},
                        {x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}};
    b.quad(c[4], c[5], c[6], c[7]);  // +z (디딤판 앞)
    if (i == n - 1) b.quad(c[1], c[0], c[3], c[2]);  // 맨 뒤
    b.quad(c[5], c[1], c[2], c[6]);  // +x
    b.quad(c[0], c[4], c[7], c[3]);  // -x
    b.quad(c[3], c[7], c[6], c[2]);  // 위
    b.quad(c[0], c[1], c[5], c[4]);  // 아래
  }
  return b.done();
}

// 경사로: 바닥과 -z 쪽 벽, +z 아래에서 -z 위로 오르는 비탈
Primitive make_ramp() {
  Builder b;
  const double h = 0.5;
  const DVec3 a{-h, -h, h}, bb{h, -h, h}, c{h, -h, -h}, d{-h, -h, -h}, e{h, h, -h}, f{-h, h, -h};
  b.quad(d, c, bb, a);  // 아래
  b.quad(c, d, f, e);   // 뒤(-z)
  b.quad(a, bb, e, f);  // 비탈
  b.tri(bb, c, e);      // +x
  b.tri(a, f, d);       // -x
  return b.done();
}

Primitive build_mesh_primitive(const MeshData& m) {
  Builder bld;
  for (const MeshData::Sub& s : m.subs) {
    const uint32_t first = uint32_t(bld.p.positions.size());
    const auto col = s.material < m.materials.size() ? m.materials[s.material].color : std::array<float, 3>{0.8f, 0.8f, 0.8f};
    const DVec3 c{col[0], col[1], col[2]};
    for (uint32_t i = 0; i + 2 < s.count; i += 3) {
      DVec3 p[3], n[3], vc[3] = {c, c, c};
      for (uint32_t k = 0; k < 3; ++k) {
        const uint32_t v = m.indices[s.first + i + k];
        if (v < m.colors.size()) vc[k] = xf::mul(c, DVec3{m.colors[v][0], m.colors[v][1], m.colors[v][2]});
        p[k] = {m.positions[v][0], m.positions[v][1], m.positions[v][2]};
        n[k] = v < m.normals.size() ? DVec3{m.normals[v][0], m.normals[v][1], m.normals[v][2]} : DVec3{0, 1, 0};
      }
      bld.tri(p[0], p[1], p[2], n[0], n[1], n[2]);
      bld.p.colors.insert(bld.p.colors.end(), {vc[0], vc[1], vc[2]});
      if (!m.uvs.empty())
        for (uint32_t k = 0; k < 3; ++k) {
          const uint32_t v = m.indices[s.first + i + k];
          bld.p.uvs.push_back(v < m.uvs.size() ? m.uvs[v] : std::array<float, 2>{0, 0});
        }
    }
    const uint32_t count = uint32_t(bld.p.positions.size()) - first;
    if (count) bld.p.slots.push_back({first, count, s.material});
  }
  Primitive prim = bld.done();
  if (prim.positions.empty()) prim.bounds.add({0, 0, 0});
  return prim;
}

// 메시 에셋을 삼각형 목록으로 (재질 색을 정점색으로)
const Primitive* asset_primitive(std::string_view id) {
  static std::map<std::string, Primitive, std::less<>> cache;
  if (auto it = cache.find(id); it != cache.end()) return &it->second;
  const MeshAsset* a = mesh_store().resolve(id);
  if (!a) return nullptr;
  return &cache.emplace(std::string(id), build_mesh_primitive(a->data)).first->second;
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

Primitive mesh_primitive(const MeshData& m) { return build_mesh_primitive(m); }

std::vector<uint32_t> mesh_primitive_vertices(const MeshData& m) {
  std::vector<uint32_t> out;
  out.reserve(m.indices.size());
  for (const MeshData::Sub& s : m.subs)  // build_mesh_primitive와 같은 차례
    for (uint32_t i = 0; i + 2 < s.count; i += 3)
      for (uint32_t k = 0; k < 3; ++k) out.push_back(m.indices[s.first + i + k]);
  return out;
}

uint32_t Primitive::slot_of(size_t vertex) const {
  for (const Slot& s : slots)
    if (vertex >= s.first && vertex < size_t(s.first) + s.count) return s.material;
  return 0;
}

std::array<float, 2> box_uv(const DVec3& p, const DVec3& n) {
  const double ax = std::abs(n.x), ay = std::abs(n.y), az = std::abs(n.z);
  double u, v;
  if (ax >= ay && ax >= az) {
    u = n.x > 0 ? -p.z : p.z;
    v = p.y;
  } else if (ay >= az) {
    u = p.x;
    v = n.y > 0 ? -p.z : p.z;
  } else {
    u = n.z > 0 ? p.x : -p.x;
    v = p.y;
  }
  return {float(u + 0.5), float(0.5 - v)};
}

const Primitive& primitive(std::string_view shape) {
  if (SoftShape s; parse_soft_shape(shape, &s)) {  // 천·밧줄: 크기와 칸 수마다 하나
    static std::map<std::string, Primitive, std::less<>> made;
    auto it = made.find(shape);
    if (it == made.end()) {
      if (made.size() > 256) made.erase(made.begin());
      it = made.emplace(std::string(shape), soft_primitive(s)).first;
    }
    return it->second;
  }
  if (shape.starts_with("asset:"))
    if (const Primitive* p = asset_primitive(shape.substr(6))) return *p;
  static const std::map<std::string, Primitive, std::less<>> kAll = [] {
    std::map<std::string, Primitive, std::less<>> m;
    m.emplace("box", make_box());
    m.emplace("plane", make_plane());
    m.emplace("sphere", make_sphere());
    m.emplace("cylinder", make_round(0.5, 0.5));
    m.emplace("cone", make_round(0.0, 0.5));
    m.emplace("stairs", make_stairs());
    m.emplace("ramp", make_ramp());
    m.emplace("light", make_octa());
    m.emplace("camera", make_camera());
    m.emplace("sound", make_octa());
    return m;
  }();
  auto it = kAll.find(shape);
  return it != kAll.end() ? it->second : kAll.find("box")->second;
}

xf::Trs node_trs(const Node& node) {
  if (node.posed) {
    const auto& p = node.pose;
    return {{p[0], p[1], p[2]}, {p[3], p[4], p[5]}, {p[6], p[7], p[8]}};
  }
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

void visit_all(const Scene& scene, const PlaceVisit& visit) {
  size_t seen = 0;
  const std::function<void(NodeId, const xf::Affine&)> walk = [&](NodeId id, const xf::Affine& parent) {
    const Node* n = scene.get(id);
    if (!n) return;
    const xf::Affine w = parent * node_trs(*n).affine();
    ++seen;
    visit(*n, w, true);
    for (NodeId c : n->children) walk(c, w);
  };
  for (NodeId id : scene.roots()) walk(id, {});
  if (seen == scene.size()) return;
  // 망가진 파일: 부모 목록에 없는 노드도 빠뜨리지 않는다
  std::unordered_set<NodeId> reached;
  for (NodeId id : scene.roots())
    for (NodeId s : scene.subtree(id)) reached.insert(s);
  for (const auto& [id, n] : scene.nodes())
    if (!reached.count(id)) visit(n, node_world(scene, id), true);
}

void visit_changed(const Scene& scene, std::vector<NodeId>& changed, const PlaceVisit& visit) {
  std::sort(changed.begin(), changed.end());
  changed.erase(std::unique(changed.begin(), changed.end()), changed.end());
  // 위에 있는 것부터: 조상이 움직였으면 아래 노드는 그때 한 번만 들른다
  std::vector<std::pair<int, NodeId>> order;
  order.reserve(changed.size());
  for (NodeId id : changed) {
    int depth = 0;
    const Node* n = scene.get(id);
    if (!n) continue;
    for (; n->parent && depth < 10000; ++depth)
      if (!(n = scene.get(n->parent))) break;
    order.push_back({depth, id});
  }
  std::sort(order.begin(), order.end());
  std::unordered_set<NodeId> done;
  const std::function<void(const Node&, const xf::Affine&)> walk = [&](const Node& n, const xf::Affine& parent) {
    if (!done.insert(n.id).second) return;
    const xf::Affine w = parent * node_trs(n).affine();
    if (!visit(n, w, std::binary_search(changed.begin(), changed.end(), n.id))) return;
    for (NodeId c : n.children)
      if (const Node* child = scene.get(c)) walk(*child, w);
  };
  // 부모의 월드 변형도 위에서부터 곱한다 (visit_all과 끝자리까지 같게)
  const std::function<xf::Affine(NodeId, int)> world = [&](NodeId id, int guard) -> xf::Affine {
    const Node* n = id && guard < 10000 ? scene.get(id) : nullptr;
    return n ? world(n->parent, guard + 1) * node_trs(*n).affine() : xf::Affine{};
  };
  for (const auto& [depth, id] : order)
    if (!done.count(id)) {
      const Node& n = *scene.get(id);
      walk(n, world(n.parent, 0));
    }
}

uint64_t place_hash(const xf::Affine& w) {
  uint64_t h = 0;
  const auto add = [&h](double v) { h ^= std::bit_cast<uint64_t>(v) + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2); };
  for (const auto& row : w.l.m)
    for (double v : row) add(v);
  add(w.t.x);
  add(w.t.y);
  add(w.t.z);
  return h;
}

std::string node_shape(const Node& node) {
  const Json& m = node.components["mesh"];
  if (m.is_obj()) {
    if (SoftShape s; soft_shape(node, &s)) return soft_shape_name(s);
    if (const std::string asset = m.str("asset"); !asset.empty()) return "asset:" + asset;
    return m.str("shape", "box");
  }
  if (node.components.has("light")) return "light";
  if (node.components.has("camera")) return "camera";
  if (node.components.has("sound")) return "sound";
  return {};
}

xf::Affine shape_local(const Node& node) {
  xf::Affine a;
  const Json& m = node.components["mesh"];
  if (!m.is_obj() || soft_shape(node)) return a;  // 천·밧줄의 크기는 제 컴포넌트에 있다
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

// 곡선 점 (노드 안 좌표). smooth면 캣멀롬으로 잘게 나눈다.
std::vector<DVec3> curve_points(const Node& c) {
  const Json& cv = c.components["curve"];
  std::vector<DVec3> p;
  for (auto& q : cv["points"].is_arr() ? cv["points"].arr() : Json::Array{})
    if (q.is_arr() && q.size() == 3) p.push_back({q[0].as_num(), q[1].as_num(), q[2].as_num()});
  const bool closed = cv.flag("closed", false);
  if (p.size() < 2 || !cv.flag("smooth", true)) {
    if (closed && p.size() > 2) p.push_back(p.front());
    return p;
  }
  const size_t n = p.size();
  auto at = [&](long i) -> DVec3 {
    if (closed) return p[size_t((i % long(n) + long(n)) % long(n))];
    return p[size_t(std::clamp(i, 0L, long(n) - 1))];
  };
  std::vector<DVec3> out;
  const long segs = closed ? long(n) : long(n) - 1;
  constexpr int kSub = 8;
  for (long i = 0; i < segs; ++i) {
    const DVec3 p0 = at(i - 1), p1 = at(i), p2 = at(i + 1), p3 = at(i + 2);
    for (int k = 0; k < kSub; ++k) {
      const double t = double(k) / kSub, t2 = t * t, t3 = t2 * t;
      out.push_back((p1 * 2.0 + (p2 - p0) * t + (p0 * 2.0 - p1 * 5.0 + p2 * 4.0 - p3) * t2 + (p1 * 3.0 - p0 - p2 * 3.0 + p3) * t3) * 0.5);
    }
  }
  out.push_back(closed ? p.front() : p.back());
  return out;
}

xf::Box node_local_bounds(const Node& node) {
  const std::string shape = node_shape(node);
  if (shape.empty() && node.components["curve"].is_obj()) {
    Box b;
    for (DVec3 p : curve_points(node)) b.add(p);
    if (const Json& w = node.components["water"]; !b.empty() && w.is_obj()) {  // 곡선 강: 폭만큼 넓게
      const double r = w.num("width", 8) / 2;
      b.add(b.lo - DVec3{r, 0, r});
      b.add(b.hi + DVec3{r, 0, r});
    }
    if (!b.empty()) {
      b.add(b.lo - DVec3{0.15, 0.15, 0.15});
      b.add(b.hi + DVec3{0.15, 0.15, 0.15});
      return b;
    }
  }
  if (shape.empty() && node.components["decal"].is_obj()) {
    // 데칼: 고르기에는 얇은 판 (비추는 두께 전체로 하면 밑의 표면을 가린다)
    Box b = decal_box(node);
    const double t = std::min(0.05, (b.hi.y - b.lo.y) / 2);
    b.lo.y = -t;
    b.hi.y = t;
    return b;
  }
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

namespace {

// 노드 하나를 광선에 대 보고, 지금까지의 best보다 가까우면 바꾼다
void pick_node(const Scene& scene, const xf::Ray& ray, const Node& node, Hit& best) {
  const NodeId id = node.id;
  const xf::Affine world = node_world(scene, id);
  const Box local = node_local_bounds(node);
  const double t_box = xf::ray_obb(ray, world, local);
  if (t_box < 0 || (best.id && t_box > best.t)) return;
  const std::string shape = node_shape(node);
  if (shape.empty() && node.components["water"].is_obj() && node.components["curve"].is_obj()) {
    // 곡선 강: 수면 띠에 맞으면 고른다
    if (const auto s = water_node_strip(node, world)) {
      const double r = s->width / 2;
      for (size_t i = 1; i < s->rows.size(); ++i) {
        const auto &p = s->rows[i - 1], &q = s->rows[i];
        auto at = [r](const gfx::WaterStripRow& w, double side) {
          return DVec3{w.p[0] + w.right[0] * r * side, w.p[1], w.p[2] + w.right[1] * r * side};
        };
        for (const auto& tri : {std::array<DVec3, 3>{at(p, -1), at(p, 1), at(q, -1)}, std::array<DVec3, 3>{at(p, 1), at(q, 1), at(q, -1)}}) {
          const double t = xf::ray_triangle(ray, tri[0], tri[1], tri[2]);
          if (t >= 0 && (!best.id || t < best.t)) best = {id, t, ray.at(t), {0, 1, 0}, 0};
        }
      }
      return;
    }
  }
  if (shape.empty() && node.components["curve"].is_obj()) {
    // 곡선: 선분에서 0.3m 안을 지나면 고른다
    const auto pts = curve_points(node);
    for (size_t i = 1; i < pts.size(); ++i) {
      const DVec3 a = world.point(pts[i - 1]), b = world.point(pts[i]);
      const DVec3 u = b - a, w0 = ray.origin - a;
      const double A = xf::dot(u, u), B = xf::dot(u, ray.dir), D = xf::dot(u, w0), E = xf::dot(ray.dir, w0);
      const double den = A - B * B;
      double s = den > 1e-12 ? std::clamp((D - B * E) / den, 0.0, 1.0) : 0.0;
      if (A <= 1e-12) s = 0;
      const DVec3 q = a + u * s;
      const double t = xf::dot(q - ray.origin, ray.dir);
      if (t < 0 || xf::length(ray.at(t) - q) > 0.3 || (best.id && t > best.t)) continue;
      best = {id, t, ray.at(t), -ray.dir, 0};
    }
    return;
  }
  if (!node.components["mesh"].is_obj()) {
    // 광원·카메라·빈 노드: 상자에 맞으면 고른다. 법선은 상자 면 대신 광선 반대쪽
    best = {id, t_box, ray.at(t_box), -ray.dir, 0};
    return;
  }
  const Primitive& p = primitive(shape);
  const xf::Affine m = world * shape_local(node);
  for (size_t i = 0; i + 2 < p.positions.size(); i += 3) {
    const DVec3 a = m.point(p.positions[i]), b = m.point(p.positions[i + 1]), c = m.point(p.positions[i + 2]);
    const double t = xf::ray_triangle(ray, a, b, c);
    if (t < 0 || (best.id && t >= best.t)) continue;
    DVec3 n = xf::normalize(xf::cross(b - a, c - a));
    if (xf::dot(n, ray.dir) > 0) n = -n;
    best = {id, t, ray.at(t), n, p.slot_of(i)};
  }
}

}  // namespace

Hit pick(const Scene& scene, const xf::Ray& ray, const std::function<bool(const Node&)>& accept) {
  Hit best;
  for (const auto& [id, node] : scene.nodes())
    if (!accept || accept(node)) pick_node(scene, ray, node, best);
  return best;
}

void PickBoxes::update(const Scene& scene) {
  updated_ = 0;
  const uint64_t meshes = mesh_store().revision();
  const bool same = &scene == scene_ && meshes == meshes_;  // 메시를 불러오면 모양의 크기가 달라진다
  const bool known = scene.changes_since(seen_, &changed_);
  scene_ = &scene;
  seen_ = scene.change_count();
  meshes_ = meshes;
  const auto fill = [&](Entry& e, const Node& n, const xf::Affine& w, uint64_t place) {
    e.id = n.id;
    e.place = place;
    e.box = xf::transform_box(w, node_local_bounds(n));
    if (std::abs(xf::det(w.l)) < 1e-30) {  // 납작하게 눌린 노드: 상자로 미리 거르지 않는다
      e.box.lo = {-1e300, -1e300, -1e300};
      e.box.hi = {1e300, 1e300, 1e300};
    }
    ++updated_;
  };
  const auto at = [&](NodeId id) {
    return std::lower_bound(entries_.begin(), entries_.end(), id, [](const Entry& e, NodeId v) { return e.id < v; });
  };
  if (same && known) {
    // 지운 노드는 한 번에 빼고, 새 노드는 끝에 모았다가 차례를 맞춘다
    bool gone = false, added = false;
    for (NodeId id : changed_)
      if (!scene.has(id))
        if (auto it = at(id); it != entries_.end() && it->id == id) gone = true;
    if (gone) std::erase_if(entries_, [&](const Entry& e) { return !scene.has(e.id); });
    std::vector<Entry> fresh;
    visit_changed(scene, changed_, [&](const Node& n, const xf::Affine& w, bool own) {
      const uint64_t place = place_hash(w);
      auto it = at(n.id);
      if (it == entries_.end() || it->id != n.id) {
        added = true;
        fill(fresh.emplace_back(), n, w, place);
        return true;
      }
      const bool moved = it->place != place;
      if (moved || own) fill(*it, n, w, place);
      return moved;
    });
    if (added) {
      std::sort(fresh.begin(), fresh.end(), [](const Entry& a, const Entry& b) { return a.id < b.id; });
      const std::ptrdiff_t mid = std::ssize(entries_);
      entries_.insert(entries_.end(), fresh.begin(), fresh.end());
      std::inplace_merge(entries_.begin(), entries_.begin() + mid, entries_.end(),
                         [](const Entry& a, const Entry& b) { return a.id < b.id; });
    }
    return;
  }
  entries_.clear();
  entries_.reserve(scene.size());
  visit_all(scene, [&](const Node& n, const xf::Affine& w, bool) {
    fill(entries_.emplace_back(), n, w, place_hash(w));
    return true;
  });
  std::sort(entries_.begin(), entries_.end(), [](const Entry& a, const Entry& b) { return a.id < b.id; });
}

Hit PickBoxes::pick(const Scene& scene, const xf::Ray& ray, const std::function<bool(const Node&)>& accept) {
  update(scene);
  Hit best;
  const auto touches = [&ray](const xf::Box& b) {
    double near = 0, far = 1e300;
    for (int i = 0; i < 3; ++i) {
      const double o = xf::get(ray.origin, i), d = xf::get(ray.dir, i);
      // 상자를 아주 조금 부풀린다: 여기서 거르는 것은 확실히 빗나간 것뿐이고, 맞았는지는 pick_node가 정한다
      const double lo = xf::get(b.lo, i), hi = xf::get(b.hi, i), pad = 1e-6 * (1 + std::max(std::abs(lo), std::abs(hi)));
      if (std::abs(d) < 1e-300) {
        if (o < lo - pad || o > hi + pad) return false;
        continue;
      }
      const double a = (lo - pad - o) / d, c = (hi + pad - o) / d;
      near = std::max(near, std::min(a, c));
      far = std::min(far, std::max(a, c));
      if (far < near) return false;
    }
    return true;
  };
  for (const Entry& e : entries_) {
    if (!touches(e.box)) continue;
    const Node* n = scene.get(e.id);
    if (n && (!accept || accept(*n))) pick_node(scene, ray, *n, best);
  }
  return best;
}

}  // namespace prism::editor
