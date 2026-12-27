#include "prism/gfx/raytrace.hpp"

#include "prism/gpu/half.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <set>

namespace prism::gfx {
namespace {

using F3 = std::array<float, 3>;
constexpr int kBins = 12;
constexpr uint32_t kMaxLeaf = 4;
constexpr uint32_t kRtWaterBit = 1u << 24;
constexpr uint32_t kRtGlassBit = 1u << 25;
constexpr uint32_t kRtBlendBit = 1u << 26;

struct Box {
  F3 lo{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
  F3 hi{-std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max()};
  void add(const F3& p) {
    for (int i = 0; i < 3; ++i) {
      lo[size_t(i)] = std::min(lo[size_t(i)], p[size_t(i)]);
      hi[size_t(i)] = std::max(hi[size_t(i)], p[size_t(i)]);
    }
  }
  void add(const Box& b) {
    add(b.lo);
    add(b.hi);
  }
  bool empty() const { return lo[0] > hi[0]; }
  float area() const {
    if (empty()) return 0;
    const float x = hi[0] - lo[0], y = hi[1] - lo[1], z = hi[2] - lo[2];
    return 2 * (x * y + y * z + z * x);
  }
};

struct Item {
  Box box;
  F3 c;
  uint32_t index;
};

float bits(uint32_t v) { return std::bit_cast<float>(v); }
uint32_t ubits(float v) { return std::bit_cast<uint32_t>(v); }

void put_node(std::vector<float>& nodes, uint32_t i, const Box& b, uint32_t a, uint32_t count) {
  float* n = nodes.data() + size_t(i) * 8;
  n[0] = b.lo[0];
  n[1] = b.lo[1];
  n[2] = b.lo[2];
  n[3] = bits(a);
  n[4] = b.hi[0];
  n[5] = b.hi[1];
  n[6] = b.hi[2];
  n[7] = bits(count);
}

// items[begin, end)를 node에 짓는다 (칸 나누기 SAH). 잎의 a는 items 안 자리(begin).
void build_node(std::vector<Item>& items, uint32_t begin, uint32_t end, uint32_t node, std::vector<float>& nodes) {
  Box bounds, cb;
  for (uint32_t i = begin; i < end; ++i) {
    bounds.add(items[i].box);
    cb.add(items[i].c);
  }
  const uint32_t n = end - begin;
  if (n <= kMaxLeaf) {
    put_node(nodes, node, bounds, begin, n);
    return;
  }
  int best_axis = -1, best_split = 0;
  float best_cost = float(n) * bounds.area();  // 잎 비용 (삼각형 시험 1, 마디 시험 1로 본다)
  for (int axis = 0; axis < 3; ++axis) {
    const float lo = cb.lo[size_t(axis)], ext = cb.hi[size_t(axis)] - lo;
    if (ext <= 1e-12f) continue;
    Box bin_box[kBins];
    uint32_t bin_n[kBins] = {};
    for (uint32_t i = begin; i < end; ++i) {
      const int b = std::min(kBins - 1, int((items[i].c[size_t(axis)] - lo) / ext * kBins));
      bin_box[b].add(items[i].box);
      ++bin_n[b];
    }
    float right_area[kBins];
    uint32_t right_n[kBins];
    Box acc;
    uint32_t cnt = 0;
    for (int b = kBins - 1; b > 0; --b) {
      acc.add(bin_box[b]);
      cnt += bin_n[b];
      right_area[b] = acc.area();
      right_n[b] = cnt;
    }
    Box left;
    uint32_t ln = 0;
    for (int b = 0; b < kBins - 1; ++b) {
      left.add(bin_box[b]);
      ln += bin_n[b];
      if (!ln || !right_n[b + 1]) continue;
      const float cost = bounds.area() + left.area() * float(ln) + right_area[b + 1] * float(right_n[b + 1]);
      if (cost < best_cost) {
        best_cost = cost;
        best_axis = axis;
        best_split = b;
      }
    }
  }
  uint32_t mid = begin;
  if (best_axis >= 0) {
    const size_t ax = size_t(best_axis);
    const float lo = cb.lo[ax], ext = cb.hi[ax] - lo;
    auto cut = std::partition(items.begin() + begin, items.begin() + end, [&](const Item& item) {
      return std::min(kBins - 1, int((item.c[ax] - lo) / ext * kBins)) <= best_split;
    });
    mid = uint32_t(cut - items.begin());
  } else {
    // SAH가 나누지 말라고 해도 잎이 너무 크면 가장 긴 축의 가운데로 나눈다 (중심이 다 같으면 잎으로 둔다)
    int axis = 0;
    for (int a = 1; a < 3; ++a)
      if (cb.hi[size_t(a)] - cb.lo[size_t(a)] > cb.hi[size_t(axis)] - cb.lo[size_t(axis)]) axis = a;
    if (n <= 16 || cb.hi[size_t(axis)] - cb.lo[size_t(axis)] <= 1e-12f) {
      put_node(nodes, node, bounds, begin, n);
      return;
    }
    mid = begin + n / 2;
    std::nth_element(items.begin() + begin, items.begin() + mid, items.begin() + end,
                     [&](const Item& a, const Item& b) { return a.c[size_t(axis)] < b.c[size_t(axis)]; });
  }
  if (mid == begin || mid == end) mid = begin + n / 2;
  const uint32_t left = uint32_t(nodes.size() / 8);
  nodes.resize(nodes.size() + 16);
  put_node(nodes, node, bounds, left, 0);
  build_node(items, begin, mid, left, nodes);
  build_node(items, mid, end, left + 1, nodes);
}

// 상자들로 BVH를 짓는다. order[i]는 i번째 잎 자리에 놓인 원래 번호.
std::vector<float> build_bvh(std::vector<Item>& items, std::vector<uint32_t>& order) {
  std::vector<float> nodes(8, 0.0f);
  if (!items.empty()) build_node(items, 0, uint32_t(items.size()), 0, nodes);
  order.resize(items.size());
  for (size_t i = 0; i < items.size(); ++i) order[i] = items[i].index;
  return nodes;
}

F3 sub(const F3& a, const F3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
F3 cross(const F3& a, const F3& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
float dot(const F3& a, const F3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// 셰이더의 rt_box와 같다: 들어가는 t (닿지 않으면 큰 값)
float box_enter(const float* n, const F3& o, const F3& inv, float tmax) {
  float t0 = 0, t1 = tmax;
  for (int i = 0; i < 3; ++i) {
    const float a = (n[i] - o[size_t(i)]) * inv[size_t(i)];
    const float b = (n[4 + i] - o[size_t(i)]) * inv[size_t(i)];
    t0 = std::max(t0, std::min(a, b));
    t1 = std::min(t1, std::max(a, b));
  }
  return t0 <= t1 ? t0 : 1e30f;
}

// 셰이더의 rt_tri와 같다 (양면, Möller–Trumbore). 닿지 않으면 -1.
float tri_hit(const float* t, const F3& o, const F3& d, float* bu = nullptr, float* bv = nullptr) {
  const F3 v0{t[0], t[1], t[2]}, e1{t[4], t[5], t[6]}, e2{t[8], t[9], t[10]};
  const F3 p = cross(d, e2);
  const float det = dot(e1, p);
  if (std::fabs(det) < 1e-12f) return -1;
  const float inv = 1.0f / det;
  const F3 s = sub(o, v0);
  const float u = dot(s, p) * inv;
  if (u < 0 || u > 1) return -1;
  const F3 q = cross(s, e1);
  const float v = dot(d, q) * inv;
  if (v < 0 || u + v > 1) return -1;
  if (bu) *bu = u;
  if (bv) *bv = v;
  return dot(e2, q) * inv;
}

// pack2x16float과 같은 꼴 (x가 낮은 16비트)
uint32_t pack_uv(const std::array<float, 2>& uv) {
  return uint32_t(gpu::to_half(uv[0])) | (uint32_t(gpu::to_half(uv[1])) << 16);
}
std::array<float, 2> unpack_uv(uint32_t v) {
  return {gpu::from_half(uint16_t(v & 0xffffu)), gpu::from_half(uint16_t(v >> 16))};
}

F3 inv_dir(const F3& d) {
  F3 r;
  for (size_t i = 0; i < 3; ++i) r[i] = 1.0f / (std::fabs(d[i]) < 1e-20f ? (d[i] < 0 ? -1e-20f : 1e-20f) : d[i]);
  return r;
}

std::array<float, 12> inverse3x4(const std::array<float, 12>& m) {
  const double a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9], i = m[10];
  const double A = e * i - f * h, B = -(d * i - f * g), C = d * h - e * g;
  double det = a * A + b * B + c * C;
  if (std::fabs(det) < 1e-30) det = 1e-30;
  const double s = 1.0 / det;
  const double r[9] = {A * s, -(b * i - c * h) * s, (b * f - c * e) * s,
                       B * s, (a * i - c * g) * s,  -(a * f - c * d) * s,
                       C * s, -(a * h - b * g) * s, (a * e - b * d) * s};
  const double t[3] = {m[3], m[7], m[11]};
  std::array<float, 12> out{};
  for (int row = 0; row < 3; ++row) {
    out[size_t(row * 4 + 0)] = float(r[row * 3 + 0]);
    out[size_t(row * 4 + 1)] = float(r[row * 3 + 1]);
    out[size_t(row * 4 + 2)] = float(r[row * 3 + 2]);
    out[size_t(row * 4 + 3)] = float(-(r[row * 3 + 0] * t[0] + r[row * 3 + 1] * t[1] + r[row * 3 + 2] * t[2]));
  }
  return out;
}

// 다시 맞추기에 쓰는 삼각형 상자 (프레임마다 새로 잡지 않게)
std::vector<Box>& refit_boxes() {
  thread_local std::vector<Box> boxes;
  return boxes;
}

}  // namespace

uint32_t rt_pack_color(float r, float g, float b) {
  auto q = [](float v) { return uint32_t(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
  return q(r) | (q(g) << 8) | (q(b) << 16) | 0xff000000u;
}

uint32_t rt_pack_material(float roughness, float metallic) {
  auto q = [](float v) { return uint32_t(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
  return q(metallic) | (q(roughness) << 8);
}

uint32_t rt_pack_emission(float r, float g, float b) {
  const float top = std::max({r, g, b});
  if (!(top > 1e-6f) || !std::isfinite(top)) return 0;
  const int e = std::clamp(int(std::ceil(std::log2(top))), -63, 62);  // 지수 칸이 127이 되지 않아 NaN 무늬가 없다
  const float k = 255.0f / std::exp2(float(e));
  auto q = [k](float v) { return uint32_t(std::lround(std::clamp(v * k, 0.0f, 255.0f))); };
  return q(r) | (q(g) << 8) | (q(b) << 16) | (uint32_t(e + 64) << 24);
}

std::shared_ptr<const RtMesh> build_rt_mesh(std::span<const RtTriangle> triangles, bool keep_order) {
  if (triangles.empty()) return nullptr;
  std::vector<Item> items;
  items.reserve(triangles.size());
  for (size_t i = 0; i < triangles.size(); ++i) {
    Item it;
    for (const auto& v : triangles[i].v) it.box.add(v);
    for (size_t k = 0; k < 3; ++k)
      it.c[k] = (triangles[i].v[0][k] + triangles[i].v[1][k] + triangles[i].v[2][k]) / 3.0f;
    it.index = uint32_t(i);
    items.push_back(it);
  }
  auto mesh = std::make_shared<RtMesh>();
  std::vector<uint32_t> order;
  mesh->nodes = build_bvh(items, order);
  mesh->tris.resize(order.size() * kRtTriFloats);
  for (size_t i = 0; i < order.size(); ++i) {
    const RtTriangle& t = triangles[order[i]];
    float* o = mesh->tris.data() + i * kRtTriFloats;
    const F3 e1 = sub(t.v[1], t.v[0]), e2 = sub(t.v[2], t.v[0]);
    o[0] = t.v[0][0];
    o[1] = t.v[0][1];
    o[2] = t.v[0][2];
    o[3] = bits(t.albedo);
    o[4] = e1[0];
    o[5] = e1[1];
    o[6] = e1[2];
    // 유리: 재질 b에 투과·255, a에 굴절률 (0 얇은 판, 1..255 → 1.0..2.5)
    const bool glass = t.water <= 0 && t.transmission > 0;
    const bool blend = t.blend && !glass;
    const uint32_t ior = t.ior > 0 ? 1u + uint32_t(std::lround(std::clamp((t.ior - 1.0f) / 1.5f, 0.0f, 1.0f) * 254.0f)) : 0u;
    o[7] = bits(glass ? (t.material & 0xffffu) | (uint32_t(std::lround(std::clamp(t.transmission, 0.0f, 1.0f) * 255.0f)) << 16) | (ior << 24)
                      : t.water <= 0 && t.orm != kRtNoTile ? (t.material & 0xffffu) | ((t.orm + 1u) << 16) : t.material);
    o[8] = e2[0];
    o[9] = e2[1];
    o[10] = e2[2];
    o[11] = t.water > 0 ? t.water : bits(t.emission);
    o[12] = bits(pack_uv(t.uv[0]));
    o[13] = bits(pack_uv(t.uv[1]));
    o[14] = bits(pack_uv(t.uv[2]));
    o[15] = bits(t.water > 0 ? kRtNoTile | kRtWaterBit
                             : (t.tile == kRtNoTile && !blend ? t.tile : t.tile | (uint32_t(t.alpha_cutoff) << 16)) |
                                   (glass ? kRtGlassBit : 0u) | (blend ? kRtBlendBit : 0u));
  }
  mesh->lo = {mesh->nodes[0], mesh->nodes[1], mesh->nodes[2]};
  mesh->hi = {mesh->nodes[4], mesh->nodes[5], mesh->nodes[6]};
  if (keep_order) mesh->order = std::move(order);
  return mesh;
}

bool refit_rt_mesh(const RtMesh& rest, std::span<const std::array<float, 3>> corners, RtMesh& out) {
  const uint32_t n = rest.triangle_count();
  if (!n || rest.order.size() != n || corners.size() != size_t(n) * 3) return false;
  out.nodes = rest.nodes;
  out.tris = rest.tris;
  out.dynamic = true;
  std::vector<Box>& boxes = refit_boxes();
  boxes.resize(n);
  for (uint32_t i = 0; i < n; ++i) {
    const F3* v = &corners[size_t(rest.order[i]) * 3];
    const F3 e1 = sub(v[1], v[0]), e2 = sub(v[2], v[0]);
    float* o = out.tris.data() + size_t(i) * kRtTriFloats;
    Box b;
    for (size_t k = 0; k < 3; ++k) {
      o[k] = v[0][k];
      o[4 + k] = e1[k];
      o[8 + k] = e2[k];
      b.add(v[k]);
    }
    boxes[i] = b;
  }
  // 자식 번호는 늘 부모보다 크다: 뒤에서부터 돌면 자식이 먼저 맞는다
  for (uint32_t i = out.node_count(); i-- > 0;) {
    const float* p = out.nodes.data() + size_t(i) * 8;
    const uint32_t a = ubits(p[3]), count = ubits(p[7]);
    Box b;
    if (count) {
      for (uint32_t k = a; k < a + count; ++k) b.add(boxes[k]);
    } else {
      for (uint32_t c = a; c < a + 2; ++c) {
        const float* q = out.nodes.data() + size_t(c) * 8;
        b.add(F3{q[0], q[1], q[2]});
        b.add(F3{q[4], q[5], q[6]});
      }
    }
    put_node(out.nodes, i, b, a, count);
  }
  out.lo = {out.nodes[0], out.nodes[1], out.nodes[2]};
  out.hi = {out.nodes[4], out.nodes[5], out.nodes[6]};
  return true;
}

void RtScene::append(const Held& meshes) {
  for (const auto& [ptr, mesh] : meshes) {
    const uint32_t node_base = uint32_t(nodes_.size() / 8), tri_base = uint32_t(tris_.size() / kRtTriFloats);
    root_[ptr] = {node_base, tri_base};
    const size_t at = nodes_.size();
    nodes_.insert(nodes_.end(), mesh->nodes.begin(), mesh->nodes.end());
    for (size_t i = at; i < nodes_.size(); i += 8) {
      const uint32_t count = ubits(nodes_[i + 7]);
      nodes_[i + 3] = bits(ubits(nodes_[i + 3]) + (count ? tri_base : node_base));
    }
    tris_.insert(tris_.end(), mesh->tris.begin(), mesh->tris.end());
  }
}

bool RtScene::pack(std::span<const RtInstance> instances) {
  // 쓰는 메시들이 앞과 같은지 (그대로인 것과 움직이는 것을 따로 본다)
  std::set<const RtMesh*> want, want_moving;
  for (const RtInstance& in : instances)
    if (in.mesh && in.mesh->node_count() && in.mesh->triangle_count()) (in.mesh->dynamic ? want_moving : want).insert(in.mesh.get());
  auto same = [](const std::set<const RtMesh*>& a, const Held& b) {
    return a.size() == b.size() && std::all_of(a.begin(), a.end(), [&](const RtMesh* m) { return b.count(m) != 0; });
  };
  auto hold = [&](const std::set<const RtMesh*>& a, Held& b) {
    Held next;
    for (const RtInstance& in : instances)
      if (a.count(in.mesh.get())) next[in.mesh.get()] = in.mesh;
    b = std::move(next);
  };
  const bool still = same(want, held_) && !nodes_.empty();
  const bool changed = !still || !same(want_moving, moving_);
  if (changed) {
    ++geometry_version_;
    root_.clear();
    if (!still) {
      ++still_version_;
      hold(want, held_);
      nodes_.clear();
      tris_.clear();
      append(held_);
      if (nodes_.empty()) nodes_.assign(8, 0.0f);
      if (tris_.empty()) {
        tris_.assign(kRtTriFloats, 0.0f);
        tris_[15] = bits(kRtNoTile);
      }
      still_nodes_ = nodes_.size();
      still_tris_ = tris_.size();
      nodes_from_ = tris_from_ = 0;
      still_root_ = root_;
    } else {
      root_ = still_root_;
      nodes_.resize(still_nodes_);
      tris_.resize(still_tris_);
      nodes_from_ = still_nodes_;
      tris_from_ = still_tris_;
    }
    hold(want_moving, moving_);
    append(moving_);
  }
  // 위층: 인스턴스 월드 상자
  std::vector<Item> items;
  std::vector<std::array<float, 12>> inv;
  std::vector<Base> roots;
  std::vector<uint32_t> source;
  for (size_t n = 0; n < instances.size(); ++n) {
    const RtInstance& in = instances[n];
    if (!in.mesh || !root_.count(in.mesh.get())) continue;
    source.push_back(uint32_t(n));
    Item it;
    for (int c = 0; c < 8; ++c) {
      const F3 p{(c & 1) ? in.mesh->hi[0] : in.mesh->lo[0], (c & 2) ? in.mesh->hi[1] : in.mesh->lo[1],
                 (c & 4) ? in.mesh->hi[2] : in.mesh->lo[2]};
      const auto& m = in.m;
      it.box.add(F3{m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3], m[4] * p[0] + m[5] * p[1] + m[6] * p[2] + m[7],
                    m[8] * p[0] + m[9] * p[1] + m[10] * p[2] + m[11]});
    }
    for (size_t k = 0; k < 3; ++k) it.c[k] = 0.5f * (it.box.lo[k] + it.box.hi[k]);
    it.index = uint32_t(inv.size());
    items.push_back(it);
    inv.push_back(inverse3x4(in.m));
    roots.push_back(root_.at(in.mesh.get()));
  }
  std::vector<uint32_t> order;
  const std::vector<float> tlas = items.empty() ? std::vector<float>{} : build_bvh(items, order);
  const uint32_t tlas_nodes = uint32_t(tlas.size() / 8);
  const uint32_t inst_base = 1 + tlas_nodes * 2;
  top_.assign(size_t(inst_base) * 4 + order.size() * 16, 0.0f);
  order_.clear();
  top_[0] = bits(tlas_nodes);
  top_[1] = bits(uint32_t(order.size()));
  top_[2] = bits(inst_base);
  std::copy(tlas.begin(), tlas.end(), top_.begin() + 4);
  for (size_t i = 0; i < order.size(); ++i) {
    float* o = top_.data() + (size_t(inst_base) + i * 4) * 4;
    std::copy(inv[order[i]].begin(), inv[order[i]].end(), o);
    o[12] = bits(roots[order[i]].node);
    o[13] = bits(roots[order[i]].tri);
    order_.push_back(source[order[i]]);
  }
  stats_.meshes = uint32_t(held_.size() + moving_.size());
  stats_.instances = uint32_t(order.size());
  stats_.triangles = held_.empty() && moving_.empty() ? 0 : uint32_t(tris_.size() / kRtTriFloats);
  stats_.nodes = held_.empty() && moving_.empty() ? 0 : uint32_t(nodes_.size() / 8);
  stats_.top_nodes = tlas_nodes;
  stats_.bytes = (nodes_.size() + tris_.size() + top_.size()) * sizeof(float);
  return changed;
}

RtHit RtScene::trace(std::array<float, 3> o, std::array<float, 3> d, float tmax, bool any, bool see_water) const {
  RtHit best;
  if (top_.size() < 4) return best;
  const uint32_t tlas_nodes = ubits(top_[0]), inst_base = ubits(top_[2]);
  if (!tlas_nodes) return best;
  float best_t = tmax;
  const F3 inv = inv_dir(d);
  uint32_t stack[64];
  int sp = 0;
  stack[sp++] = 0;
  while (sp > 0) {
    const float* n = top_.data() + 4 + size_t(stack[--sp]) * 8;
    if (box_enter(n, o, inv, best_t) >= best_t) continue;
    const uint32_t a = ubits(n[3]), count = ubits(n[7]);
    if (!count) {
      stack[sp++] = a + 1;
      stack[sp++] = a;
      continue;
    }
    for (uint32_t k = a; k < a + count; ++k) {
      const float* m = top_.data() + (size_t(inst_base) + size_t(k) * 4) * 4;
      const F3 lo{m[0] * o[0] + m[1] * o[1] + m[2] * o[2] + m[3], m[4] * o[0] + m[5] * o[1] + m[6] * o[2] + m[7],
                  m[8] * o[0] + m[9] * o[1] + m[10] * o[2] + m[11]};
      const F3 ld{m[0] * d[0] + m[1] * d[1] + m[2] * d[2], m[4] * d[0] + m[5] * d[1] + m[6] * d[2],
                  m[8] * d[0] + m[9] * d[1] + m[10] * d[2]};
      const F3 linv = inv_dir(ld);
      uint32_t bs[64];
      int bp = 0;
      bs[bp++] = ubits(m[12]);
      while (bp > 0) {
        const float* bn = nodes_.data() + size_t(bs[--bp]) * 8;
        if (box_enter(bn, lo, linv, best_t) >= best_t) continue;
        const uint32_t ba = ubits(bn[3]), bc = ubits(bn[7]);
        if (!bc) {
          if (bp + 2 > 64) continue;
          bs[bp++] = ba + 1;
          bs[bp++] = ba;
          continue;
        }
        for (uint32_t ti = ba; ti < ba + bc; ++ti) {
          const float* t = tris_.data() + size_t(ti) * kRtTriFloats;
          if (ubits(t[15]) & kRtGlassBit) continue;  // CPU 광선은 유리를 지나간다
          if (!see_water && (ubits(t[15]) & kRtWaterBit)) continue;
          float bu = 0, bv = 0;
          const float th = tri_hit(t, lo, ld, &bu, &bv);
          if (th > 0 && th < best_t) {
            best_t = th;
            best.hit = true;
            best.t = th;
            best.albedo = ubits(t[3]);
            best.material = ubits(t[7]);
            best.tile = ubits(t[15]) & 0xffffu;
            best.water = (ubits(t[15]) & kRtWaterBit) ? t[11] : 0.0f;
            const auto a0 = unpack_uv(ubits(t[12])), a1 = unpack_uv(ubits(t[13])), a2 = unpack_uv(ubits(t[14]));
            for (size_t c = 0; c < 2; ++c) best.uv[c] = a0[c] * (1 - bu - bv) + a1[c] * bu + a2[c] * bv;
            const F3 nn = cross(F3{t[4], t[5], t[6]}, F3{t[8], t[9], t[10]});
            F3 w{m[0] * nn[0] + m[4] * nn[1] + m[8] * nn[2], m[1] * nn[0] + m[5] * nn[1] + m[9] * nn[2],
                 m[2] * nn[0] + m[6] * nn[1] + m[10] * nn[2]};
            const float len = std::sqrt(dot(w, w));
            if (len > 0)
              for (float& x : w) x /= len;
            best.normal = w;
            best.front = dot(w, d) < 0;
            if (any) return best;
          }
        }
      }
    }
    if (sp + 2 > 64) break;
  }
  return best;
}

RtHit rt_brute_force(std::span<const RtTriangle> triangles, std::array<float, 3> o, std::array<float, 3> d,
                     float tmax) {
  RtHit best;
  float best_t = tmax;
  for (const RtTriangle& tri : triangles) {
    float t[kRtTriFloats];
    const F3 e1 = sub(tri.v[1], tri.v[0]), e2 = sub(tri.v[2], tri.v[0]);
    t[0] = tri.v[0][0];
    t[1] = tri.v[0][1];
    t[2] = tri.v[0][2];
    t[4] = e1[0];
    t[5] = e1[1];
    t[6] = e1[2];
    t[8] = e2[0];
    t[9] = e2[1];
    t[10] = e2[2];
    const float th = tri_hit(t, o, d);
    if (th > 0 && th < best_t) {
      best_t = th;
      best.hit = true;
      best.t = th;
      best.albedo = tri.albedo;
      best.material = tri.material;
      best.tile = tri.tile;
      F3 nn = cross(e1, e2);
      const float len = std::sqrt(dot(nn, nn));
      if (len > 0)
        for (float& x : nn) x /= len;
      best.normal = nn;
    }
  }
  return best;
}

namespace {
float to_srgb(float c) {
  c = std::clamp(c, 0.0f, 1.0f);
  return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
}
}  // namespace

uint32_t RtAtlas::add(const std::string& key, uint32_t w, uint32_t h, std::span<const float> rgb,
                      std::span<const float> alpha) {
  if (auto it = keys_.find(key); it != keys_.end()) return it->second;
  if (!w || !h || rgb.size() < size_t(w) * h * 3) return kRtNoTile;
  const bool has_alpha = alpha.size() >= size_t(w) * h;
  const uint32_t tile = uint32_t(keys_.size());
  if (tile >= kPerRow * kPerRow) return kRtNoTile;
  if (levels_.empty())
    for (uint32_t l = 0; l < kLevels; ++l) levels_.emplace_back(size_t(kSize >> l) * (kSize >> l) * 4, uint8_t(0));
  // 칸 크기로 (가장 가까운 화소, 그림이 작으면 되풀이) 선형 값을 모으고 단마다 상자 평균
  std::vector<float> cur(size_t(kTile) * kTile * 3), cov(size_t(kTile) * kTile, 1.0f);
  for (uint32_t y = 0; y < kTile; ++y)
    for (uint32_t x = 0; x < kTile; ++x) {
      const uint32_t sx = std::min(w - 1, x * w / kTile), sy = std::min(h - 1, y * h / kTile);
      for (size_t c = 0; c < 3; ++c) cur[(size_t(y) * kTile + x) * 3 + c] = rgb[(size_t(sy) * w + sx) * 3 + c];
      if (has_alpha) cov[size_t(y) * kTile + x] = std::clamp(alpha[size_t(sy) * w + sx], 0.0f, 1.0f);
    }
  const uint32_t tx = tile % kPerRow, ty = tile / kPerRow;
  for (uint32_t l = 0, n = kTile; l < kLevels; ++l, n /= 2) {
    std::vector<uint8_t>& lv = levels_[l];
    const uint32_t row = kSize >> l;
    for (uint32_t y = 0; y < n; ++y)
      for (uint32_t x = 0; x < n; ++x) {
        uint8_t* o = &lv[((size_t(ty) * n + y) * row + size_t(tx) * n + x) * 4];
        for (size_t c = 0; c < 3; ++c) o[c] = uint8_t(std::lround(to_srgb(cur[(size_t(y) * n + x) * 3 + c]) * 255.0f));
        o[3] = uint8_t(std::lround(cov[size_t(y) * n + x] * 255.0f));
      }
    if (n > 1) {
      std::vector<float> nc(size_t(n / 2) * (n / 2));
      for (uint32_t y = 0; y < n / 2; ++y)
        for (uint32_t x = 0; x < n / 2; ++x)
          nc[size_t(y) * (n / 2) + x] = 0.25f * (cov[size_t(2 * y) * n + 2 * x] + cov[size_t(2 * y) * n + 2 * x + 1] +
                                                 cov[size_t(2 * y + 1) * n + 2 * x] + cov[size_t(2 * y + 1) * n + 2 * x + 1]);
      cov.swap(nc);
      std::vector<float> next(size_t(n / 2) * (n / 2) * 3);
      for (uint32_t y = 0; y < n / 2; ++y)
        for (uint32_t x = 0; x < n / 2; ++x)
          for (size_t c = 0; c < 3; ++c)
            next[(size_t(y) * (n / 2) + x) * 3 + c] =
                0.25f * (cur[((size_t(2 * y) * n) + 2 * x) * 3 + c] + cur[((size_t(2 * y) * n) + 2 * x + 1) * 3 + c] +
                         cur[((size_t(2 * y + 1) * n) + 2 * x) * 3 + c] + cur[((size_t(2 * y + 1) * n) + 2 * x + 1) * 3 + c]);
      cur.swap(next);
    }
  }
  averages_.push_back({cur[0], cur[1], cur[2]});
  keys_.emplace(key, tile);
  ++version_;
  return tile;
}

std::array<float, 3> RtAtlas::average(uint32_t tile) const {
  return tile < averages_.size() ? averages_[tile] : std::array<float, 3>{1, 1, 1};
}

}  // namespace prism::gfx
