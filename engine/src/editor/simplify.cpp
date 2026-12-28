#include "prism/editor/simplify.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>

namespace prism::editor {
namespace {

struct Clusters {
  std::vector<uint32_t> id;      // 정점마다 모인 점 번호
  std::vector<DVec3> center;     // 모인 점 자리 (평균)
};

// 갈래(kind, 10비트)가 다른 정점은 같은 칸이어도 따로 모은다
template <class Pos, class Kind>
Clusters cluster(size_t n, Pos pos, double cell, Kind kind) {
  Clusters c;
  c.id.resize(n);
  std::unordered_map<uint64_t, uint32_t> map;
  map.reserve(n);
  std::vector<double> count;
  const double inv = 1.0 / std::max(cell, 1e-9);
  for (size_t i = 0; i < n; ++i) {
    const DVec3 p = pos(i);
    const auto q = [&](double v) { return uint64_t(int64_t(std::floor(v * inv)) & 0x3FFFF); };
    const uint64_t key = q(p.x) | (q(p.y) << 18) | (q(p.z) << 36) | (uint64_t(kind(i)) << 54);
    auto [it, fresh] = map.emplace(key, uint32_t(c.center.size()));
    if (fresh) {
      c.center.push_back({0, 0, 0});
      count.push_back(0);
    }
    c.id[i] = it->second;
    c.center[it->second] = c.center[it->second] + p;
    count[it->second] += 1;
  }
  for (size_t k = 0; k < c.center.size(); ++k) c.center[k] = c.center[k] * (1.0 / count[k]);
  return c;
}

template <class Pos>
Clusters cluster(size_t n, Pos pos, double cell) {
  return cluster(n, pos, cell, [](size_t) { return 0u; });
}

DVec3 face_normal(DVec3 a, DVec3 b, DVec3 c) {
  const DVec3 n = xf::cross(b - a, c - a);
  const double l = xf::length(n);
  return l > 1e-12 ? n * (1.0 / l) : DVec3{0, 1, 0};
}

DVec3 pos_of(const SoupVertex& v) { return {v.px, v.py, v.pz}; }

void push(std::vector<SoupVertex>& out, DVec3 p, DVec3 n, float r, float g, float b) {
  out.push_back({float(p.x), float(p.y), float(p.z), float(n.x), float(n.y), float(n.z), r, g, b});
}

double diagonal(const std::vector<SoupVertex>& tris) {
  if (tris.empty()) return 0;
  DVec3 lo = pos_of(tris[0]), hi = lo;
  for (const auto& v : tris) {
    const DVec3 p = pos_of(v);
    lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
    hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
  }
  return xf::length(hi - lo);
}

size_t clustered_triangles(const Clusters& c, size_t n) {
  size_t k = 0;
  for (size_t i = 0; i + 2 < n; i += 3)
    if (c.id[i] != c.id[i + 1] && c.id[i + 1] != c.id[i + 2] && c.id[i] != c.id[i + 2]) ++k;
  return k;
}

// 삼각형 수가 target 이하가 되는 가장 작은 칸
template <class Pos>
double find_cell(size_t n, Pos pos, double diag, size_t target) {
  double lo = diag * 1e-4, hi = diag;
  for (int i = 0; i < 18; ++i) {
    const double mid = std::sqrt(lo * hi);
    if (clustered_triangles(cluster(n, pos, mid), n) <= target) hi = mid;
    else lo = mid;
  }
  return hi;
}

}  // namespace

std::vector<SoupVertex> cluster_soup(const std::vector<SoupVertex>& tris, double cell) {
  const Clusters c = cluster(tris.size(), [&](size_t i) { return pos_of(tris[i]); }, cell);
  std::vector<SoupVertex> out;
  for (size_t i = 0; i + 2 < tris.size(); i += 3) {
    const uint32_t a = c.id[i], b = c.id[i + 1], d = c.id[i + 2];
    if (a == b || b == d || a == d) continue;
    const DVec3 pa = c.center[a], pb = c.center[b], pc = c.center[d];
    const DVec3 n = face_normal(pa, pb, pc);
    push(out, pa, n, tris[i].r, tris[i].g, tris[i].b);
    push(out, pb, n, tris[i + 1].r, tris[i + 1].g, tris[i + 1].b);
    push(out, pc, n, tris[i + 2].r, tris[i + 2].g, tris[i + 2].b);
  }
  return out;
}

std::vector<SoupVertex> simplify_soup(const std::vector<SoupVertex>& tris, size_t target_triangles) {
  if (tris.size() / 3 <= target_triangles) return tris;
  const double diag = diagonal(tris);
  if (diag <= 0) return tris;
  const double cell = find_cell(tris.size(), [&](size_t i) { return pos_of(tris[i]); }, diag, std::max<size_t>(1, target_triangles));
  return cluster_soup(tris, cell);
}

std::vector<SoupVertex> column_impostor(const std::vector<SoupVertex>& tris, double x0, double z0, double size, int grid) {
  struct Column {
    double top = -1e300, base = 1e300;
    double r = 0, g = 0, b = 0, w = 0;  // 윗면 색 (넓이 가중)
    bool any = false;
  };
  const int g = std::max(1, grid);
  const double step = size / double(g);
  std::vector<Column> cols(size_t(g * g));
  for (size_t i = 0; i + 2 < tris.size(); i += 3) {
    const DVec3 a = pos_of(tris[i]), b = pos_of(tris[i + 1]), c = pos_of(tris[i + 2]);
    const DVec3 m = (a + b + c) * (1.0 / 3.0);
    const int ix = int(std::floor((m.x - x0) / step)), iz = int(std::floor((m.z - z0) / step));
    if (ix < 0 || iz < 0 || ix >= g || iz >= g) continue;
    Column& col = cols[size_t(iz * g + ix)];
    col.any = true;
    col.top = std::max({col.top, a.y, b.y, c.y});
    col.base = std::min({col.base, a.y, b.y, c.y});
    const DVec3 cr = xf::cross(b - a, c - a);
    const double area = xf::length(cr) * 0.5;
    // 위를 보는 면의 색이 기둥 색 (지붕·땅)
    const double up = area * std::max(0.05, cr.y / std::max(1e-12, xf::length(cr)));
    col.r += up * (tris[i].r + tris[i + 1].r + tris[i + 2].r) / 3.0;
    col.g += up * (tris[i].g + tris[i + 1].g + tris[i + 2].g) / 3.0;
    col.b += up * (tris[i].b + tris[i + 1].b + tris[i + 2].b) / 3.0;
    col.w += up;
  }
  std::vector<SoupVertex> out;
  auto quad = [&](DVec3 p0, DVec3 p1, DVec3 p2, DVec3 p3, DVec3 n, float r, float gg, float b) {
    push(out, p0, n, r, gg, b);
    push(out, p1, n, r, gg, b);
    push(out, p2, n, r, gg, b);
    push(out, p0, n, r, gg, b);
    push(out, p2, n, r, gg, b);
    push(out, p3, n, r, gg, b);
  };
  for (int iz = 0; iz < g; ++iz)
    for (int ix = 0; ix < g; ++ix) {
      const Column& col = cols[size_t(iz * g + ix)];
      if (!col.any) continue;
      const float r = float(col.w > 0 ? col.r / col.w : 0.6), gg = float(col.w > 0 ? col.g / col.w : 0.6),
                  b = float(col.w > 0 ? col.b / col.w : 0.6);
      const double xa = x0 + double(ix) * step, xb = xa + step, za = z0 + double(iz) * step, zb = za + step, h = col.top;
      // 윗면 (반시계, 위에서 보아)
      quad({xa, h, za}, {xa, h, zb}, {xb, h, zb}, {xb, h, za}, {0, 1, 0}, r, gg, b);
      // 옆면: 이웃이 낮거나 없으면 그 높이(없으면 이 기둥 바닥)까지
      const float sr = r * 0.8f, sg = gg * 0.8f, sb = b * 0.8f;
      auto low_of = [&](int jx, int jz) {
        if (jx < 0 || jz < 0 || jx >= g || jz >= g) return col.base;
        const Column& o = cols[size_t(jz * g + jx)];
        return o.any ? o.top : col.base;
      };
      double lo = low_of(ix + 1, iz);
      if (lo < h - 0.05) quad({xb, lo, za}, {xb, h, za}, {xb, h, zb}, {xb, lo, zb}, {1, 0, 0}, sr, sg, sb);
      lo = low_of(ix - 1, iz);
      if (lo < h - 0.05) quad({xa, lo, zb}, {xa, h, zb}, {xa, h, za}, {xa, lo, za}, {-1, 0, 0}, sr, sg, sb);
      lo = low_of(ix, iz + 1);
      if (lo < h - 0.05) quad({xb, lo, zb}, {xb, h, zb}, {xa, h, zb}, {xa, lo, zb}, {0, 0, 1}, sr, sg, sb);
      lo = low_of(ix, iz - 1);
      if (lo < h - 0.05) quad({xa, lo, za}, {xa, h, za}, {xb, h, za}, {xb, lo, za}, {0, 0, -1}, sr, sg, sb);
    }
  return out;
}

const Primitive& lod_primitive(std::string_view shape, double ratio) {
  static std::mutex mu;
  static std::map<std::string, Primitive> cache;
  const Primitive& src = primitive(shape);
  ratio = std::clamp(ratio, 0.001, 1.0);
  const std::string key = std::string(shape) + "#" + std::to_string(int(std::lround(ratio * 1000))) + "#" +
                          std::to_string(src.positions.size()) + "#" + std::to_string(uintptr_t(&src));
  std::lock_guard<std::mutex> lock(mu);
  if (auto it = cache.find(key); it != cache.end()) return it->second;
  const size_t n = src.positions.size();
  const size_t target = std::max<size_t>(1, size_t(double(n / 3) * ratio));
  if (ratio >= 1.0 || n / 3 <= target) return cache.emplace(key, src).first->second;
  const double diag = (src.bounds.hi.x >= src.bounds.lo.x ? xf::length(src.bounds.hi - src.bounds.lo) : 1.0);
  auto pos = [&](size_t i) { return src.positions[i]; };
  const double cell = find_cell(n, pos, diag > 0 ? diag : 1.0, target);
  const Clusters c = cluster(n, pos, cell);
  Primitive out;
  out.bounds = src.bounds;
  // 슬롯마다 따로 (재질 범위를 지킨다)
  std::vector<Primitive::Slot> slots = src.slots;
  if (slots.empty()) slots.push_back({0, uint32_t(n), 0});
  for (const auto& sl : slots) {
    Primitive::Slot ns{uint32_t(out.positions.size()), 0, sl.material};
    for (size_t i = sl.first; i + 2 < size_t(sl.first + sl.count) && i + 2 < n; i += 3) {
      const uint32_t a = c.id[i], b = c.id[i + 1], d = c.id[i + 2];
      if (a == b || b == d || a == d) continue;
      const DVec3 nn = face_normal(c.center[a], c.center[b], c.center[d]);
      for (size_t k = 0; k < 3; ++k) {
        out.positions.push_back(c.center[c.id[i + k]]);
        out.normals.push_back(nn);
        if (i + k < src.colors.size()) out.colors.push_back(src.colors[i + k]);
        if (i + k < src.uvs.size()) out.uvs.push_back(src.uvs[i + k]);
      }
    }
    ns.count = uint32_t(out.positions.size()) - ns.first;
    if (ns.count) out.slots.push_back(ns);
  }
  if (out.positions.empty()) out = src;  // 모두 사라지면 원래 것
  if (out.slots.size() <= 1 && src.slots.empty()) out.slots.clear();
  return cache.emplace(key, std::move(out)).first->second;
}

Primitive cluster_primitive(const Primitive& src, double cell, std::vector<uint32_t>* from) {
  if (from) from->clear();
  const size_t n = src.positions.size();
  // 같은 쪽(여섯 방향)을 보는 정점끼리만 모은다: 판은 제 평면에 남아서, 벽에 붙은 얇은 조각이 벽 뒤로 들어가지 않는다
  const auto facing = [&](size_t i) {
    if (i >= src.normals.size()) return 0u;
    const DVec3 m = src.normals[i];
    const double x = std::abs(m.x), y = std::abs(m.y), z = std::abs(m.z);
    if (y >= x && y >= z) return m.y < 0 ? 1u : 0u;
    return x >= z ? (m.x < 0 ? 3u : 2u) : (m.z < 0 ? 5u : 4u);
  };
  const Clusters c = cluster(n, [&](size_t i) { return src.positions[i]; }, cell, facing);
  Primitive out;
  out.bounds = src.bounds;
  std::vector<Primitive::Slot> slots = src.slots;
  if (slots.empty()) slots.push_back({0, uint32_t(n), 0});
  for (const auto& sl : slots) {
    Primitive::Slot ns{uint32_t(out.positions.size()), 0, sl.material};
    for (size_t i = sl.first; i + 2 < size_t(sl.first) + sl.count && i + 2 < n; i += 3) {
      if (c.id[i] == c.id[i + 1] || c.id[i + 1] == c.id[i + 2] || c.id[i] == c.id[i + 2]) continue;
      if (from) from->push_back(uint32_t(i / 3));
      for (size_t k = i; k < i + 3; ++k) {
        out.positions.push_back(c.center[c.id[k]]);
        out.normals.push_back(k < src.normals.size() ? src.normals[k] : DVec3{0, 1, 0});
        if (k < src.colors.size()) out.colors.push_back(src.colors[k]);
        if (k < src.uvs.size()) out.uvs.push_back(src.uvs[k]);
      }
    }
    ns.count = uint32_t(out.positions.size()) - ns.first;
    if (ns.count) out.slots.push_back(ns);
  }
  return out;
}

int lod_level(const city::Json& lod, double distance, double* ratio) {
  if (ratio) *ratio = 1.0;
  if (!lod.is_obj() || !lod["levels"].is_arr()) return 0;
  const city::Json& levels = lod["levels"];
  int level = 0;
  for (size_t i = 0; i < levels.size(); ++i) {
    const city::Json& l = levels[i];
    if (!l.is_obj()) continue;
    if (distance >= l.num("distance", 0)) {
      level = int(i) + 1;
      if (ratio) *ratio = std::clamp(l.num("ratio", 1.0), 0.001, 1.0);
    }
  }
  return level;
}

std::string lod_shape_name(const std::string& shape, double ratio) {
  const long r = std::lround(std::clamp(ratio, 0.001, 1.0) * 1000);
  if (r >= 1000) return shape;
  return shape + "#lod:" + std::to_string(r);
}

bool parse_lod_shape(std::string_view name, std::string* shape, double* ratio) {
  const size_t at = name.rfind("#lod:");
  if (at == std::string_view::npos) return false;
  const std::string_view num = name.substr(at + 5);
  if (num.empty() || num.size() > 4) return false;
  long v = 0;
  for (char ch : num) {
    if (ch < '0' || ch > '9') return false;
    v = v * 10 + (ch - '0');
  }
  if (v < 1 || v > 1000) return false;
  if (shape) *shape = std::string(name.substr(0, at));
  if (ratio) *ratio = double(v) / 1000.0;
  return true;
}

}  // namespace prism::editor
