#include "prism/city/preview_mesh.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "prism/city/ground_cover.hpp"
#include "prism/city/place_types.hpp"
#include "preview_parts.hpp"

namespace prism::city {
using namespace parts;
namespace {

using Color = std::array<float, 3>;
struct P3 {
  double x, y, z;
};

P3 sub(P3 a, P3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
P3 cross(P3 a, P3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
P3 normalized(P3 v) {
  const double l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
  return l > 0 ? P3{v.x / l, v.y / l, v.z / l} : P3{0, 1, 0};
}

void push(std::vector<PreviewVertex>& out, P3 p, P3 n, Color c) {
  out.push_back({float(p.x), float(p.y), float(p.z), float(n.x), float(n.y), float(n.z), c[0], c[1], c[2]});
}

// 반시계(바깥에서 볼 때) 삼각형 하나. 법선은 면에서 구한다.
void tri(std::vector<PreviewVertex>& out, P3 a, P3 b, P3 c, Color col) {
  const P3 n = normalized(cross(sub(b, a), sub(c, a)));
  push(out, a, n, col);
  push(out, b, n, col);
  push(out, c, n, col);
}

// 바닥이 xz 다각형 4점(어느 감김이든), 높이 y0..y1인 기둥
void prism4(std::vector<PreviewVertex>& out, std::array<std::array<double, 2>, 4> q, double y0, double y1, Color side, Color top) {
  double area = 0;
  for (std::size_t i = 0; i < 4; ++i) area += q[i][0] * q[(i + 1) % 4][1] - q[(i + 1) % 4][0] * q[i][1];
  // 위에서(+y) 볼 때 반시계가 되려면 xz 평면에서 부호 면적이 음수여야 한다(x→z 순서가 y축을 아래로 돌린다).
  if (area > 0) std::reverse(q.begin(), q.end());
  auto at = [&](std::size_t i, double y) { return P3{q[i][0], y, q[i][1]}; };
  tri(out, at(0, y1), at(1, y1), at(2, y1), top);
  tri(out, at(0, y1), at(2, y1), at(3, y1), top);
  for (std::size_t i = 0; i < 4; ++i) {
    const std::size_t j = (i + 1) % 4;
    tri(out, at(i, y0), at(j, y0), at(j, y1), side);
    tri(out, at(i, y0), at(j, y1), at(i, y1), side);
  }
}

Color mix(Color a, Color b, double t) {
  const float f = float(std::clamp(t, 0.0, 1.0));
  return {a[0] + (b[0] - a[0]) * f, a[1] + (b[1] - a[1]) * f, a[2] + (b[2] - a[2]) * f};
}

Color surface_color(const std::string& s) {
  if (s == "asphalt") return {0.20f, 0.20f, 0.22f};
  if (s == "shoulder") return {0.30f, 0.30f, 0.31f};
  if (s == "median") return {0.36f, 0.50f, 0.30f};
  if (s == "sidewalk") return {0.64f, 0.62f, 0.58f};
  if (s == "curb") return {0.74f, 0.73f, 0.70f};
  if (s == "marking") return {0.96f, 0.95f, 0.86f};
  if (s == "crosswalk") return {0.93f, 0.93f, 0.93f};
  if (s == "deck") return {0.52f, 0.49f, 0.45f};
  return {0.8f, 0.2f, 0.8f};
}

// 건물 벽색: 주인 id로 고른다(같은 도시는 늘 같은 색)
Color building_color(const std::string& owner) {
  static constexpr Color kWallColors[] = {{0.78f, 0.70f, 0.58f}, {0.66f, 0.42f, 0.34f}, {0.58f, 0.62f, 0.68f},
                                     {0.84f, 0.80f, 0.72f}, {0.48f, 0.52f, 0.46f}, {0.72f, 0.56f, 0.40f}};
  std::uint32_t h = 2166136261u;
  for (unsigned char c : owner) h = (h ^ c) * 16777619u;
  return kWallColors[h % (sizeof kWallColors / sizeof kWallColors[0])];
}

}  // namespace

namespace parts {
void add_terrain(PreviewMesh& m, const Terrain& t, const std::vector<std::array<float, 3>>& layers, double lo, double hi, QuadRange q) {
  if (t.cols < 2 || t.rows < 2) return;
  const auto cols = std::size_t(t.cols), rows = std::size_t(t.rows);
  // 빛깔의 높낮이 기준은 편집하기 전 땅이다. 봉우리를 올려도 온 도시의 빛깔이 바뀌지 않는다
  const double span = std::max(hi - lo, 1.0);
  auto pos = [&](std::size_t i, std::size_t j) {
    return P3{t.x0 + double(i) * t.cell, t.h[j * cols + i], t.z0 + double(j) * t.cell};
  };
  auto normal = [&](std::size_t i, std::size_t j) {
    const std::size_t i0 = i ? i - 1 : i, i1 = std::min(i + 1, cols - 1);
    const std::size_t j0 = j ? j - 1 : j, j1 = std::min(j + 1, rows - 1);
    const double dx = (t.h[j * cols + i1] - t.h[j * cols + i0]) / (double(i1 - i0) * t.cell);
    const double dz = (t.h[j1 * cols + i] - t.h[j0 * cols + i]) / (double(j1 - j0) * t.cell);
    return normalized({-dx, 1, -dz});
  };
  const Color grass{0.30f, 0.50f, 0.22f}, hill{0.52f, 0.50f, 0.34f}, graded{0.46f, 0.42f, 0.36f};
  auto color = [&](std::size_t i, std::size_t j) {
    const std::size_t k = j * cols + i;
    Color c = mix(grass, hill, (t.h[k] - lo) / span);
    if (k < layers.size()) {
      // 칠한 층: 흙·풀·바위 무게만큼 그 색으로 섞는다
      static constexpr Color kLayer[3] = {{0.42f, 0.32f, 0.22f}, {0.28f, 0.52f, 0.20f}, {0.50f, 0.50f, 0.50f}};
      const auto& w = layers[k];
      const float sum = std::min(1.0f, w[0] + w[1] + w[2]);
      if (sum > 1e-4f) {
        Color paint{0, 0, 0};
        for (std::size_t l = 0; l < 3; ++l)
          for (std::size_t ch = 0; ch < 3; ++ch) paint[ch] += kLayer[l][ch] * w[l] / (w[0] + w[1] + w[2]);
        c = mix(c, paint, sum);
      }
    }
    if (k < t.road.size() && t.road[k]) c = mix(c, graded, 0.6);
    return c;
  };
  for (std::size_t j = q.j0; j + 1 < rows && j < q.j1; ++j)
    for (std::size_t i = q.i0; i + 1 < cols && i < q.i1; ++i) {
      // 위에서 볼 때 반시계: (i,j) → (i,j+1) → (i+1,j+1) → (i+1,j)
      const std::array<std::array<std::size_t, 2>, 6> v{{{i, j}, {i, j + 1}, {i + 1, j + 1}, {i, j}, {i + 1, j + 1}, {i + 1, j}}};
      for (auto [a, b] : v) push(m.triangles, pos(a, b), normal(a, b), color(a, b));
    }
  m.min_x = t.x0;
  m.min_z = t.z0;
  m.max_x = t.x0 + double(cols - 1) * t.cell;
  m.max_z = t.z0 + double(rows - 1) * t.cell;
}

// 리본 조각은 감김이 정해져 있지 않으니 양면으로 넣는다(뒤쪽 면은 법선을 뒤집는다).
// 지형과 같은 높이에 깔리는 면이 깜빡이지 않게 살짝 띄운다.
static double num_of(const Json& j) { return j.as_num(); }
static double num_of(double v) { return v; }
template <class List>
static void add_ribbon_list(PreviewMesh& m, const std::string& surface, const List& p, const List& idx) {
  constexpr double kLift = 0.06;
  const Color col = surface_color(surface);
  auto at = [&](std::size_t i) {
    const auto k = std::size_t(num_of(idx[i])) * 3;
    return P3{num_of(p[k]), num_of(p[k + 1]) + kLift, num_of(p[k + 2])};
  };
  for (std::size_t i = 0; i + 2 < idx.size(); i += 3) {
    const P3 a = at(i), b = at(i + 1), c = at(i + 2);
    tri(m.triangles, a, b, c, col);
    tri(m.triangles, a, c, b, col);
    ++m.ribbon_triangles;
  }
}
void add_ribbon(PreviewMesh& m, const std::string& surface, const std::vector<double>& pos, const std::vector<double>& idx) { add_ribbon_list(m, surface, pos, idx); }
void add_ribbons(PreviewMesh& m, const Json& ribbons) {
  for (const auto& chunk : ribbons.arr()) add_ribbon_list(m, chunk["surface"].as_str(), chunk["positions"].arr(), chunk["indices"].arr());
}

static double num(const Json& o, const char* k) { return o[k].as_num(); }

void add_collider(PreviewMesh& m, const Json& c, double dy) {
  const Color prop{0.46f, 0.42f, 0.38f}, leaf{0.16f, 0.42f, 0.18f}, roof{0.36f, 0.33f, 0.32f};
    const auto& s = c["shape"];
    const std::string& t = s["t"].as_str();
    const std::string& owner = c["owner"].as_str();
    const double y0 = num(c, "y0") + dy, y1 = num(c, "y1") + dy;
    if (t == "circle") {
      // 나무: 줄기 원 대신 잎 덩어리 상자를 세운다
      const double cx = num(s, "cx"), cz = num(s, "cz"), r = 1.8;
      prism4(m.triangles, {{{cx - r, cz - r}, {cx + r, cz - r}, {cx + r, cz + r}, {cx - r, cz + r}}}, y0 + 1.6, y0 + 5.5, leaf, leaf);
      ++m.trees;
      return;
    }
    std::array<std::array<double, 2>, 4> q{};
    if (t == "obb") {
      Obb o;
      o.cx = num(s, "cx"), o.cz = num(s, "cz"), o.hw = num(s, "hw"), o.hd = num(s, "hd"), o.rot = num(s, "rotDeg");
      const auto cs = corners(o);
      for (std::size_t i = 0; i < 4; ++i) q[i] = {cs[i][0], cs[i][1]};
    } else if (t == "aabb") {
      const double x0 = num(s, "x0"), z0 = num(s, "z0"), x1 = num(s, "x1"), z1 = num(s, "z1");
      q = {{{x0, z0}, {x1, z0}, {x1, z1}, {x0, z1}}};
    } else {
      return;
    }
    if (y1 - y0 > 3.5) {
      prism4(m.triangles, q, y0, y1, building_color(owner), roof);
      ++m.buildings;
    } else {
      prism4(m.triangles, q, y0, y1, prop, prop);
      ++m.props;
    }
}

// 칠한 풀·나무. 나무는 줄기 상자 + 잎 상자, 풀 포기는 엇갈린 잎 3장(양면)
void add_foliage(PreviewMesh& m, const Foliage& f) {
  const Color trunk{0.36f, 0.26f, 0.18f}, leaf{0.18f, 0.44f, 0.20f}, blade{0.36f, 0.58f, 0.24f};
  for (const auto& it : f.items) {
    const double s = it.scale;
    if (it.tree) {
      const double tr = 0.18 * s, cr = 1.5 * s;
      prism4(m.triangles, {{{it.x - tr, it.z - tr}, {it.x + tr, it.z - tr}, {it.x + tr, it.z + tr}, {it.x - tr, it.z + tr}}}, it.y, it.y + 2.0 * s, trunk, trunk);
      const double c = std::cos(it.yaw) * cr, sn = std::sin(it.yaw) * cr;
      prism4(m.triangles, {{{it.x - c + sn, it.z - sn - c}, {it.x + c + sn, it.z + sn - c}, {it.x + c - sn, it.z + sn + c}, {it.x - c - sn, it.z - sn + c}}},
             it.y + 1.8 * s, it.y + 5.0 * s, leaf, leaf);
      ++m.painted_trees;
      continue;
    }
    const double h = 0.45 * s, w = 0.18 * s;
    for (int k = 0; k < 3; ++k) {
      const double a = it.yaw + double(k) * 2.0943951023931953;
      const double dx = std::cos(a) * w, dz = std::sin(a) * w;
      const P3 p0{it.x - dx, it.y, it.z - dz}, p1{it.x + dx, it.y, it.z + dz}, top{it.x + dz * 0.3, it.y + h, it.z - dx * 0.3};
      tri(m.triangles, p0, p1, top, blade);
      tri(m.triangles, p0, top, p1, blade);
    }
    ++m.grass;
  }
  m.foliage_capped = f.capped;
}
}  // namespace parts

PreviewMesh preview_mesh(const CityBuildResult& r, const Json* terrain) {
  PreviewMesh m;
  const Json& c = r.base.compiled;
  const Terrain& t = r.base.debug.terrainFinal;
  std::vector<std::array<float, 3>> layers;
  if (terrain && terrain->is_obj() && (*terrain)["paint"].is_arr()) layers = layer_weights(t, (*terrain)["paint"]);
  // 미리 세어 한 번에 잡는다. 늘려 가며 넣으면 옮겨 담는 동안 두 벌이 되어 꼭대기가 높아진다 (4 km, WASM 힙 2004 → 1665 MB)
  std::size_t want = t.cols > 1 && t.rows > 1 ? std::size_t(t.cols - 1) * std::size_t(t.rows - 1) * 6 : 0;
  for (const auto& chunk : c["ribbons"].arr()) want += chunk["indices"].arr().size() / 3 * 6;  // 양면
  want += c["colliders"].arr().size() * 30;                                                     // 상자: 옆 넷과 위
  m.triangles.reserve(want);
  add_terrain(m, t, layers, r.base.debug.base_lo, r.base.debug.base_hi);
  add_ribbons(m, c["ribbons"]);
  for (const auto& col : c["colliders"].arr()) add_collider(m, col);
  if (terrain && terrain->is_obj() && (*terrain)["foliage"].is_arr()) add_foliage(m, scatter_foliage(t, (*terrain)["foliage"], c["colliders"]));
  return m;
}

std::uint64_t parts::hash_cell(const std::vector<PreviewVertex>& v) {
  // 8바이트씩 섞는다 (4 km에서 한 바이트씩은 0.5초가 넘는다)
  std::uint64_t h = 1469598103934665603ull ^ v.size();
  const auto* p = reinterpret_cast<const unsigned char*>(v.data());
  const std::size_t n = v.size() * sizeof(PreviewVertex);
  std::size_t i = 0;
  for (; i + 8 <= n; i += 8) {
    std::uint64_t w;
    std::memcpy(&w, p + i, 8);
    h = (h ^ w) * 0x9E3779B97F4A7C15ull;
    h ^= h >> 29;
  }
  for (; i < n; ++i) h = (h ^ p[i]) * 1099511628211ull;
  return h;
}

std::map<CellKey, PreviewCell> split_cells(const PreviewMesh& m, double cell) {
  std::map<CellKey, PreviewCell> out;
  const auto& t = m.triangles;
  const auto key = [&](std::size_t i) {
    const double cx = (double(t[i].px) + t[i + 1].px + t[i + 2].px) / 3.0;
    const double cz = (double(t[i].pz) + t[i + 1].pz + t[i + 2].pz) / 3.0;
    return CellKey{int(std::floor(cx / cell)), int(std::floor(cz / cell))};
  };
  // 먼저 세어 칸마다 꼭 맞게 잡는다 (늘리며 넣으면 남는 자리가 최대 절반이다)
  std::map<CellKey, std::size_t> count;
  for (std::size_t i = 0; i + 2 < t.size(); i += 3) count[key(i)] += 3;
  for (const auto& [k, n] : count) out[k].triangles.reserve(n);
  for (std::size_t i = 0; i + 2 < t.size(); i += 3) {
    auto& v = out[key(i)].triangles;
    v.insert(v.end(), t.begin() + std::ptrdiff_t(i), t.begin() + std::ptrdiff_t(i + 3));
  }
  for (auto& [k, c] : out) c.hash = hash_cell(c.triangles);
  return out;
}

CellDiff diff_cells(const std::map<CellKey, PreviewCell>& before, const std::map<CellKey, PreviewCell>& after) {
  CellDiff d;
  d.total = after.size();
  for (const auto& [k, c] : after) {
    auto it = before.find(k);
    if (it == before.end() || it->second.hash != c.hash) d.changed.push_back(k);
  }
  for (const auto& [k, c] : before)
    if (!after.count(k)) d.removed.push_back(k);
  return d;
}

std::string cell_name(CellKey k) { return std::to_string(k.first) + "_" + std::to_string(k.second); }

}  // namespace prism::city
