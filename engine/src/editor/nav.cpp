// 길 찾기·차로·군중 (C5-1 300–303). 설명은 nav.hpp.
#include "prism/editor/nav.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <queue>
#include <unordered_map>

namespace prism::editor::nav {
namespace {

uint64_t mix(uint64_t h, uint64_t v) {
  h ^= v + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
  return h * 0xff51afd7ed558ccdULL;
}
uint64_t mixd(uint64_t h, double v) { return mix(h, std::bit_cast<uint64_t>(std::round(v * 1000.0) / 1000.0)); }

int64_t floor_div(int64_t a, int64_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

uint64_t pack(int64_t ix, int64_t iz) {
  return (uint64_t(uint32_t(int32_t(ix))) << 32) | uint64_t(uint32_t(int32_t(iz)));
}
void unpack(uint64_t k, int64_t* ix, int64_t* iz) {
  *ix = int32_t(uint32_t(k >> 32));
  *iz = int32_t(uint32_t(k & 0xffffffffu));
}

const Json::Array& items(const Json& j) {
  static const Json::Array kEmpty;
  return j.is_arr() ? j.arr() : kEmpty;
}

DVec3 scale(DVec3 v, double k) { return {v.x * k, v.y * k, v.z * k}; }

double length2(DVec3 a, DVec3 b) { return std::hypot(a.x - b.x, a.z - b.z); }

}  // namespace

Settings settings_of(const Json& n) {
  Settings s;
  if (!n.is_obj()) return s;
  s.cell = std::clamp(n.num("cell", s.cell), 0.1, 4.0);
  s.agent_radius = std::clamp(n.num("agent_radius", s.agent_radius), 0.0, 5.0);
  s.agent_height = std::clamp(n.num("agent_height", s.agent_height), 0.2, 10.0);
  s.max_slope = std::clamp(n.num("max_slope", s.max_slope), 0.0, 10.0);
  s.max_step = std::clamp(n.num("max_step", s.max_step), 0.0, 5.0);
  s.use_city = n.flag("use_city", true);
  s.size = std::clamp(n.num("size", s.size), 8.0, 2048.0);
  const Json& c = n["center"];
  if (c.is_arr() && c.size() == 2 && c[0].is_num() && c[1].is_num()) s.center_x = c[0].as_num(), s.center_z = c[1].as_num();
  return s;
}

uint64_t settings_hash(const Settings& s) {
  uint64_t h = 1469598103934665603ULL;
  for (double v : {s.cell, s.agent_radius, s.agent_height, s.max_slope, s.max_step, s.tile}) h = mixd(h, v);
  return h;
}

const char* area_name(Area a) {
  switch (a) {
    case kWalk: return "walk";
    case kRoad: return "road";
    case kSteep: return "steep";
    default: return "blocked";
  }
}

void Obstacle::finish() {
  double ex = hw, ez = hd;
  if (kind == 1) ex = ez = std::hypot(hw, hd);
  if (kind == 2) ex = ez = r;
  x0 = cx - ex, x1 = cx + ex, z0 = cz - ez, z1 = cz + ez;
}

bool Obstacle::covers(double x, double z, double grow) const {
  const double dx = x - cx, dz = z - cz;
  if (kind == 2) return dx * dx + dz * dz <= (r + grow) * (r + grow);
  if (kind == 0) return std::abs(dx) <= hw + grow && std::abs(dz) <= hd + grow;
  const double a = rot_deg * std::numbers::pi / 180;
  const double lx = dx * std::cos(a) - dz * std::sin(a), lz = dx * std::sin(a) + dz * std::cos(a);
  return std::abs(lx) <= hw + grow && std::abs(lz) <= hd + grow;
}

// --- 걸을 수 있는 칸 ---

void NavMesh::clear() {
  tiles_.clear();
  stamp_.clear();
  ++epoch_;
  last_ = {};
}

void NavMesh::mark_dirty(double x0, double z0, double x1, double z1) {
  const double ts = s_.tile;
  for (int64_t tx = int64_t(std::floor(x0 / ts)) - 1; tx <= int64_t(std::floor(x1 / ts)) + 1; ++tx)
    for (int64_t tz = int64_t(std::floor(z0 / ts)) - 1; tz <= int64_t(std::floor(z1 / ts)) + 1; ++tz) ++stamp_[{int(tx), int(tz)}];
}

BuildStats NavMesh::build(const Inputs& in, const Settings& s_in, bool force) {
  const auto t0 = std::chrono::steady_clock::now();
  Settings s = s_in;
  const int n = std::max(1, int(std::lround(s.tile / s.cell)));
  s.tile = n * s.cell;
  if (settings_hash(s) != settings_hash(s_)) {
    tiles_.clear();  // 칸 크기가 바뀌면 타일 자리도 바뀐다
    stamp_.clear();
  }
  s_ = s;
  const double ts = s.tile, grow = s.agent_radius;
  const int tx0 = int(std::floor(in.x0 / ts)), tx1 = int(std::floor((in.x1 - 1e-9) / ts));
  const int tz0 = int(std::floor(in.z0 / ts)), tz1 = int(std::floor((in.z1 - 1e-9) / ts));
  // 막는 것을 타일에 나눈다
  std::map<TileKey, std::vector<const Obstacle*>> bucket;
  for (const Obstacle& o : in.obstacles) {
    const int ax = std::max(tx0, int(std::floor((o.x0 - grow) / ts))), bx = std::min(tx1, int(std::floor((o.x1 + grow) / ts)));
    const int az = std::max(tz0, int(std::floor((o.z0 - grow) / ts))), bz = std::min(tz1, int(std::floor((o.z1 + grow) / ts)));
    for (int tx = ax; tx <= bx; ++tx)
      for (int tz = az; tz <= bz; ++tz) bucket[{tx, tz}].push_back(&o);
  }
  BuildStats st;
  const uint64_t sh = settings_hash(s);
  std::set<TileKey> live;
  for (int tx = tx0; tx <= tx1; ++tx)
    for (int tz = tz0; tz <= tz1; ++tz) {
      const TileKey key{tx, tz};
      live.insert(key);
      ++st.tiles;
      const auto bit = bucket.find(key);
      static const std::vector<const Obstacle*> kNone;
      const std::vector<const Obstacle*>& obs = bit == bucket.end() ? kNone : bit->second;
      uint64_t h = mix(mix(sh, epoch_), stamp_[key]);
      if (in.fingerprint) h = mix(h, in.fingerprint(tx * ts, tz * ts, (tx + 1) * ts, (tz + 1) * ts));
      for (const Obstacle* o : obs) {
        h = mix(h, o->key);
        for (double v : {o->cx, o->cz, o->hw, o->hd, o->rot_deg, o->r, o->y0, o->y1}) h = mixd(h, v);
      }
      auto it = tiles_.find(key);
      if (!force && it != tiles_.end() && it->second.hash == h) {
        ++st.kept;
        continue;
      }
      ++st.rebuilt;
      Tile t;
      t.n = n;
      t.x0 = tx * ts;
      t.z0 = tz * ts;
      t.hash = h;
      t.area.assign(size_t(n) * size_t(n), kBlocked);
      t.y.assign(size_t(n) * size_t(n), 0.0f);
      // 모서리 높이
      const size_t m = size_t(n) + 1;
      std::vector<double> cy(m * m, std::nan(""));
      for (size_t j = 0; j < m; ++j)
        for (size_t i = 0; i < m; ++i)
          if (auto g = in.ground(t.x0 + double(i) * s.cell, t.z0 + double(j) * s.cell)) cy[j * m + i] = *g;
      for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i) {
          const size_t c00 = size_t(j) * m + size_t(i), c10 = c00 + 1, c01 = c00 + m, c11 = c01 + 1;
          const size_t ci = size_t(j) * size_t(n) + size_t(i);
          if (std::isnan(cy[c00]) || std::isnan(cy[c10]) || std::isnan(cy[c01]) || std::isnan(cy[c11])) continue;
          const double y = (cy[c00] + cy[c10] + cy[c01] + cy[c11]) * 0.25;
          t.y[ci] = float(y);
          const double rise = std::max({std::abs(cy[c10] - cy[c00]), std::abs(cy[c01] - cy[c00]), std::abs(cy[c11] - cy[c10]),
                                        std::abs(cy[c11] - cy[c01])});
          const double x = t.x0 + (i + 0.5) * s.cell, z = t.z0 + (j + 0.5) * s.cell;
          bool blocked = false;
          for (const Obstacle* o : obs)
            if (o->y1 > y + s.max_step && o->y0 < y + s.agent_height && o->covers(x, z, grow)) {
              blocked = true;
              break;
            }
          Area a = blocked ? kBlocked : rise / s.cell > s.max_slope ? kSteep : (in.road && in.road(x, z)) ? kRoad : kWalk;
          t.area[ci] = a;
        }
      tiles_[key] = std::move(t);
    }
  for (auto it = tiles_.begin(); it != tiles_.end();) {
    if (!live.count(it->first)) {
      it = tiles_.erase(it);
      ++st.removed;
    } else {
      ++it;
    }
  }
  const double a = s.cell * s.cell;
  for (const auto& [k, t] : tiles_)
    for (uint8_t v : t.area) {
      if (v == kWalk) st.walk_m2 += a;
      else if (v == kRoad) st.road_m2 += a;
      else if (v == kSteep) st.steep_m2 += a;
      else st.blocked_m2 += a;
    }
  st.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  last_ = st;
  return st;
}

TileKey NavMesh::tile_of(double x, double z) const {
  return {int(std::floor(x / s_.tile)), int(std::floor(z / s_.tile))};
}

Area NavMesh::cell_area(int64_t ix, int64_t iz) const {
  if (tiles_.empty()) return kBlocked;
  const int n = tiles_.begin()->second.n;
  const int64_t tx = floor_div(ix, n), tz = floor_div(iz, n);
  auto it = tiles_.find({int(tx), int(tz)});
  if (it == tiles_.end()) return kBlocked;
  const int64_t lx = ix - tx * n, lz = iz - tz * n;
  return Area(it->second.area[size_t(lz) * size_t(n) + size_t(lx)]);
}

bool NavMesh::cell_ok(int64_t ix, int64_t iz, bool allow_road) const {
  const Area a = cell_area(ix, iz);
  return a == kWalk || (allow_road && a == kRoad);
}

Area NavMesh::area_at(double x, double z) const {
  return cell_area(int64_t(std::floor(x / s_.cell)), int64_t(std::floor(z / s_.cell)));
}

std::optional<double> NavMesh::height_at(double x, double z) const {
  if (tiles_.empty()) return std::nullopt;
  const int64_t ix = int64_t(std::floor(x / s_.cell)), iz = int64_t(std::floor(z / s_.cell));
  const int n = tiles_.begin()->second.n;
  const int64_t tx = floor_div(ix, n), tz = floor_div(iz, n);
  auto it = tiles_.find({int(tx), int(tz)});
  if (it == tiles_.end()) return std::nullopt;
  return double(it->second.y[size_t(iz - tz * n) * size_t(n) + size_t(ix - tx * n)]);
}

std::optional<DVec3> NavMesh::nearest(double x, double z, double radius, bool allow_road) const {
  const int64_t cx = int64_t(std::floor(x / s_.cell)), cz = int64_t(std::floor(z / s_.cell));
  const int64_t rmax = int64_t(std::ceil(radius / s_.cell));
  for (int64_t r = 0; r <= rmax; ++r) {
    double best = 1e300;
    std::optional<DVec3> out;
    for (int64_t dz = -r; dz <= r; ++dz)
      for (int64_t dx = -r; dx <= r; ++dx) {
        if (std::max(std::abs(dx), std::abs(dz)) != r) continue;
        if (!cell_ok(cx + dx, cz + dz, allow_road)) continue;
        const double px = (double(cx + dx) + 0.5) * s_.cell, pz = (double(cz + dz) + 0.5) * s_.cell;
        const double d = std::hypot(px - x, pz - z);
        if (d < best && d <= radius + s_.cell) {
          best = d;
          out = DVec3{px, height_at(px, pz).value_or(0), pz};
        }
      }
    if (out) return out;
  }
  return std::nullopt;
}

bool NavMesh::clear_line(double ax, double az, double bx, double bz, bool allow_road) const {
  const double len = std::hypot(bx - ax, bz - az);
  const int steps = std::max(1, int(std::ceil(len / (s_.cell * 0.4))));
  for (int i = 0; i <= steps; ++i) {
    const double t = double(i) / steps;
    const double x = ax + (bx - ax) * t, z = az + (bz - az) * t;
    if (!cell_ok(int64_t(std::floor(x / s_.cell)), int64_t(std::floor(z / s_.cell)), allow_road)) return false;
  }
  return true;
}

std::vector<DVec3> NavMesh::path(DVec3 from, DVec3 to, std::string* error, bool avoid_road, size_t max_expand) const {
  auto fail = [&](const char* why) {
    if (error) *error = why;
    return std::vector<DVec3>{};
  };
  if (tiles_.empty()) return fail("걸을 수 있는 곳을 아직 만들지 않았다 (nav.build)");
  const double c = s_.cell;
  auto a = cell_ok(int64_t(std::floor(from.x / c)), int64_t(std::floor(from.z / c)), true) ? std::optional<DVec3>(from)
                                                                                           : nearest(from.x, from.z, 3.0);
  auto b = cell_ok(int64_t(std::floor(to.x / c)), int64_t(std::floor(to.z / c)), true) ? std::optional<DVec3>(to)
                                                                                     : nearest(to.x, to.z, 3.0);
  if (!a) return fail("출발점 3 m 안에 걸을 수 있는 곳이 없다");
  if (!b) return fail("도착점 3 m 안에 걸을 수 있는 곳이 없다");
  const int64_t sx = int64_t(std::floor(a->x / c)), sz = int64_t(std::floor(a->z / c));
  const int64_t gx = int64_t(std::floor(b->x / c)), gz = int64_t(std::floor(b->z / c));
  const uint64_t goal = pack(gx, gz);
  auto hcost = [&](int64_t x, int64_t z) {
    const double dx = double(std::abs(x - gx)), dz = double(std::abs(z - gz));
    return (dx + dz) + (std::numbers::sqrt2 - 2) * std::min(dx, dz);
  };
  struct Open {
    double f;
    uint64_t k;
    bool operator>(const Open& o) const { return f > o.f; }
  };
  std::priority_queue<Open, std::vector<Open>, std::greater<Open>> open;
  std::unordered_map<uint64_t, double> g;
  std::unordered_map<uint64_t, uint64_t> parent;
  const uint64_t start = pack(sx, sz);
  g[start] = 0;
  open.push({hcost(sx, sz), start});
  size_t expanded = 0;
  bool found = start == goal;
  while (!open.empty() && !found) {
    const Open cur = open.top();
    open.pop();
    int64_t x, z;
    unpack(cur.k, &x, &z);
    const double gc = g[cur.k];
    if (cur.f > gc + hcost(x, z) + 1e-9) continue;
    if (++expanded > max_expand) return fail("길 찾기가 너무 오래 걸려 멈췄다 (너무 멀거나 막혀 있다)");
    for (int dz = -1; dz <= 1; ++dz)
      for (int dx = -1; dx <= 1; ++dx) {
        if (!dx && !dz) continue;
        const int64_t nx = x + dx, nz = z + dz;
        if (!cell_ok(nx, nz, true)) continue;
        if (dx && dz && (!cell_ok(x + dx, z, true) || !cell_ok(x, z + dz, true))) continue;  // 모서리를 깎지 않는다
        double step = (dx && dz) ? std::numbers::sqrt2 : 1.0;
        if (avoid_road && cell_area(nx, nz) == kRoad) step *= 3.0;
        const uint64_t nk = pack(nx, nz);
        const double ng = gc + step;
        auto it = g.find(nk);
        if (it != g.end() && it->second <= ng) continue;
        g[nk] = ng;
        parent[nk] = cur.k;
        if (nk == goal) {
          found = true;
          break;
        }
        open.push({ng + hcost(nx, nz), nk});
      }
  }
  if (!found) return fail("이어진 길이 없다 (막혀 있거나 다른 섬이다)");
  std::vector<DVec3> cells;
  for (uint64_t k = goal;;) {
    int64_t x, z;
    unpack(k, &x, &z);
    const double px = (double(x) + 0.5) * c, pz = (double(z) + 0.5) * c;
    cells.push_back({px, height_at(px, pz).value_or(0), pz});
    if (k == start) break;
    k = parent[k];
  }
  std::reverse(cells.begin(), cells.end());
  cells.front() = {a->x, height_at(a->x, a->z).value_or(a->y), a->z};
  cells.back() = {b->x, height_at(b->x, b->z).value_or(b->y), b->z};
  // 곧게 펴기: 보이는 가장 먼 점으로 건너뛴다
  std::vector<DVec3> out{cells.front()};
  size_t i = 0;
  while (i + 1 < cells.size()) {
    size_t j = cells.size() - 1;
    while (j > i + 1 && !clear_line(cells[i].x, cells[i].z, cells[j].x, cells[j].z, !avoid_road || cell_area(int64_t(std::floor(cells[i].x / c)), int64_t(std::floor(cells[i].z / c))) == kRoad))
      --j;
    out.push_back(cells[j]);
    i = j;
  }
  return out;
}

// --- 차로 그래프 ---

std::string edge_key(DVec3 a, DVec3 b) {
  char buf[96];
  auto r = [](double v) { return std::round(v * 10.0) / 10.0 + 0.0; };
  std::snprintf(buf, sizeof buf, "%.1f,%.1f>%.1f,%.1f", r(a.x), r(a.z), r(b.x), r(b.z));
  return buf;
}

void Graph::index() {
  out.assign(nodes.size(), {});
  automatic = off = added = 0;
  for (size_t i = 0; i < edges.size(); ++i) {
    const GEdge& e = edges[i];
    if (e.added) ++added;
    else ++automatic;
    if (!e.on) {
      ++off;
      continue;
    }
    out[size_t(e.a)].push_back(int(i));
    if (!e.one_way) out[size_t(e.b)].push_back(int(i));
  }
}

int Graph::nearest_node(DVec3 p, double radius) const {
  int best = -1;
  double bd = radius;
  for (size_t i = 0; i < nodes.size(); ++i) {
    const double d = std::hypot(nodes[i].p.x - p.x, nodes[i].p.y - p.y, nodes[i].p.z - p.z);
    if (d <= bd) {
      bd = d;
      best = int(i);
    }
  }
  return best;
}

int Graph::find(const std::string& key) const {
  for (size_t i = 0; i < edges.size(); ++i)
    if (edges[i].key == key) return int(i);
  return -1;
}

Graph read_graph(const Json& compiled, const std::string& mode, const Json& nav) {
  Graph g;
  std::unordered_map<int, int> remap;
  std::unordered_map<int, const Json*> by_id;
  if (compiled.is_obj())
    for (const Json& n : items(compiled["nodes"])) by_id[int(n.num("id", -1))] = &n;
  auto node = [&](int id) -> int {
    auto it = remap.find(id);
    if (it != remap.end()) return it->second;
    auto j = by_id.find(id);
    if (j == by_id.end()) return -1;
    const int k = int(g.nodes.size());
    g.nodes.push_back({{j->second->num("x", 0), j->second->num("y", 0), j->second->num("z", 0)}});
    remap[id] = k;
    return k;
  };
  if (compiled.is_obj())
    for (const Json& e : items(compiled["edges"])) {
      if (e.str("mode") != mode) continue;
      const int a = node(int(e.num("a", -1))), b = node(int(e.num("b", -1)));
      if (a < 0 || b < 0 || a == b) continue;
      GEdge ge;
      ge.a = a, ge.b = b;
      ge.one_way = e.flag("oneWay", false);
      ge.len = std::hypot(g.nodes[size_t(a)].p.x - g.nodes[size_t(b)].p.x, g.nodes[size_t(a)].p.y - g.nodes[size_t(b)].p.y,
                          g.nodes[size_t(a)].p.z - g.nodes[size_t(b)].p.z);
      ge.key = edge_key(g.nodes[size_t(a)].p, g.nodes[size_t(b)].p);
      g.edges.push_back(std::move(ge));
    }
  if (mode == "car" && nav.is_obj()) {
    std::set<std::string> off;
    for (const Json& k : items(nav["lanes_off"]))
      if (k.is_str()) off.insert(k.as_str());
    for (GEdge& e : g.edges) {
      const std::string rev = edge_key(g.nodes[size_t(e.b)].p, g.nodes[size_t(e.a)].p);
      if (off.count(e.key) || (!e.one_way && off.count(rev))) e.on = false;
    }
    auto vec = [](const Json& v) -> std::optional<DVec3> {
      if (!v.is_arr() || v.size() != 3) return std::nullopt;
      return DVec3{v[0].as_num(), v[1].as_num(), v[2].as_num()};
    };
    for (const Json& add : items(nav["lanes_add"])) {
      const auto pa = vec(add["a"]), pb = vec(add["b"]);
      if (!pa || !pb) continue;
      auto at = [&](DVec3 p) {
        int k = g.nearest_node(p, 1.5);
        if (k < 0) {
          k = int(g.nodes.size());
          g.nodes.push_back({p});
        }
        return k;
      };
      const int a = at(*pa), b = at(*pb);
      if (a == b) continue;
      GEdge ge;
      ge.a = a, ge.b = b;
      ge.one_way = !add.flag("two_way", false);
      ge.added = true;
      ge.len = std::hypot(g.nodes[size_t(a)].p.x - g.nodes[size_t(b)].p.x, g.nodes[size_t(a)].p.y - g.nodes[size_t(b)].p.y,
                          g.nodes[size_t(a)].p.z - g.nodes[size_t(b)].p.z);
      ge.key = edge_key(g.nodes[size_t(a)].p, g.nodes[size_t(b)].p);
      ge.on = !off.count(ge.key);
      g.edges.push_back(std::move(ge));
    }
  }
  g.index();
  return g;
}

void clip(Graph& g, double x0, double z0, double x1, double z1) {
  auto inside = [&](int n) {
    const DVec3 p = g.nodes[size_t(n)].p;
    return p.x >= x0 && p.x <= x1 && p.z >= z0 && p.z <= z1;
  };
  std::erase_if(g.edges, [&](const GEdge& e) { return !inside(e.a) || !inside(e.b); });
  // 쓰지 않는 노드를 뺀다 (번호를 다시 매긴다)
  std::vector<int> remap(g.nodes.size(), -1);
  std::vector<GNode> kept;
  for (GEdge& e : g.edges)
    for (int* end : {&e.a, &e.b}) {
      if (remap[size_t(*end)] < 0) {
        remap[size_t(*end)] = int(kept.size());
        kept.push_back(g.nodes[size_t(*end)]);
      }
      *end = remap[size_t(*end)];
    }
  g.nodes = std::move(kept);
  g.index();
}

// --- 군중·교통 ---

namespace {
// 연결에서 노드 쪽으로 가는가
int edge_end(const GEdge& e, bool forward) { return forward ? e.b : e.a; }
int edge_start(const GEdge& e, bool forward) { return forward ? e.a : e.b; }
DVec3 on_edge(const Graph& g, const GEdge& e, bool forward, double t) {
  const DVec3 a = g.nodes[size_t(edge_start(e, forward))].p, b = g.nodes[size_t(edge_end(e, forward))].p;
  const double u = e.len > 1e-9 ? std::clamp(t / e.len, 0.0, 1.0) : 0.0;
  return a + scale(b - a, u);
}
DVec3 dir_of(const Graph& g, const GEdge& e, bool forward) {
  const DVec3 d = g.nodes[size_t(edge_end(e, forward))].p - g.nodes[size_t(edge_start(e, forward))].p;
  const double l = std::hypot(d.x, d.z);
  return l > 1e-9 ? DVec3{d.x / l, 0, d.z / l} : DVec3{1, 0, 0};
}
}  // namespace

void Crowd::place_car(Agent& a, const Graph& g) {
  std::vector<int> usable;
  for (size_t i = 0; i < g.edges.size(); ++i)
    if (g.edges[i].on && g.edges[i].len > 1.0) usable.push_back(int(i));
  if (usable.empty()) {
    a.edge = -1;
    return;
  }
  const GEdge& e = g.edges[size_t(usable[std::uniform_int_distribution<size_t>(0, usable.size() - 1)(rng_)])];
  a.edge = int(&e - g.edges.data());
  a.forward = e.one_way ? true : std::uniform_int_distribution<int>(0, 1)(rng_) == 0;
  a.t = std::uniform_real_distribution<double>(0, e.len)(rng_);
  a.pos = on_edge(g, e, a.forward, a.t);
  a.dir = dir_of(g, e, a.forward);
}

void Crowd::place_person(Agent& a, const Graph& ped, const NavMesh& mesh) {
  a.path.clear();
  a.path_i = 0;
  if (!ped.edges.empty()) {
    const size_t i = std::uniform_int_distribution<size_t>(0, ped.edges.size() - 1)(rng_);
    const GEdge& e = ped.edges[i];
    a.edge = int(i);
    a.forward = std::uniform_int_distribution<int>(0, 1)(rng_) == 0;
    a.t = std::uniform_real_distribution<double>(0, std::max(e.len, 1e-3))(rng_);
    a.pos = on_edge(ped, e, a.forward, a.t);
    a.dir = dir_of(ped, e, a.forward);
    return;
  }
  a.edge = -1;
  // 칸 위 아무 데나
  const auto& tiles = mesh.tiles();
  if (tiles.empty()) return;
  for (int tries = 0; tries < 40; ++tries) {
    auto it = tiles.begin();
    std::advance(it, std::uniform_int_distribution<size_t>(0, tiles.size() - 1)(rng_));
    const Tile& t = it->second;
    const double ts = t.n * mesh.settings().cell;
    const double x = t.x0 + std::uniform_real_distribution<double>(0, ts)(rng_);
    const double z = t.z0 + std::uniform_real_distribution<double>(0, ts)(rng_);
    if (auto p = mesh.nearest(x, z, 4.0, false)) {
      a.pos = *p;
      return;
    }
  }
}

void Crowd::start(uint32_t seed, int people, int cars, const Graph& lanes, const Graph& ped, const NavMesh& mesh) {
  rng_.seed(seed);
  agents_.clear();
  time_ = 0;
  for (int i = 0; i < cars; ++i) {
    Agent a;
    a.kind = 1;
    a.max_speed = std::uniform_real_distribution<double>(8.0, 13.0)(rng_);
    a.speed = a.max_speed * 0.5;
    place_car(a, lanes);
    if (a.edge >= 0) agents_.push_back(std::move(a));
  }
  for (int i = 0; i < people; ++i) {
    Agent a;
    a.kind = 0;
    a.max_speed = std::uniform_real_distribution<double>(1.1, 1.6)(rng_);
    a.speed = a.max_speed;
    a.lateral = std::uniform_real_distribution<double>(-0.5, 0.5)(rng_);
    place_person(a, ped, mesh);
    if (a.edge >= 0 || !mesh.empty()) agents_.push_back(std::move(a));
  }
  running_ = true;
}

void Crowd::stop() {
  agents_.clear();
  running_ = false;
  time_ = 0;
}

void Crowd::next_edge(Agent& a, const Graph& g, int node) {
  const int from_edge = a.edge;
  std::vector<std::pair<int, bool>> choices;  // (연결, 앞으로)
  for (int ei : g.out[size_t(node)]) {
    const GEdge& e = g.edges[size_t(ei)];
    if (ei == from_edge) continue;  // 되돌아가지 않는다 (막다른 길이 아니면)
    choices.push_back({ei, e.a == node});
  }
  if (choices.empty()) {
    const GEdge& e = g.edges[size_t(from_edge)];
    if (!e.one_way) {
      a.forward = !a.forward;  // 돌아선다
      a.t = 0;
      return;
    }
    a.edge = -1;  // 막다른 일방통행: 다른 곳에 다시 놓는다
    return;
  }
  const auto& [ei, fwd] = choices[std::uniform_int_distribution<size_t>(0, choices.size() - 1)(rng_)];
  a.edge = ei;
  a.forward = fwd;
  a.t = 0;
}

void Crowd::step_car(Agent& a, double dt, const Graph& g) {
  if (a.edge < 0 || size_t(a.edge) >= g.edges.size() || !g.edges[size_t(a.edge)].on) {
    place_car(a, g);
    return;
  }
  const GEdge& e = g.edges[size_t(a.edge)];
  // 같은 연결 같은 방향 앞차
  double gap = 1e9, lead_speed = a.max_speed;
  for (const Agent& o : agents_) {
    if (&o == &a || o.kind != 1 || o.edge != a.edge || o.forward != a.forward || o.t <= a.t) continue;
    if (o.t - a.t < gap) gap = o.t - a.t, lead_speed = o.speed;
  }
  double want = a.max_speed;
  if (gap < 30) want = std::min(want, std::max(0.0, (gap - 6.0) * 0.8 + lead_speed * 0.5));
  if (gap < 6.0) want = 0;
  const double dv = want - a.speed;
  a.speed += std::clamp(dv, -8.0 * dt, 3.0 * dt);
  a.speed = std::max(0.0, a.speed);
  a.t += a.speed * dt;
  int guard = 0;
  while (a.edge >= 0 && a.t >= g.edges[size_t(a.edge)].len && guard++ < 8) {
    const double rest = a.t - g.edges[size_t(a.edge)].len;
    const int node = edge_end(g.edges[size_t(a.edge)], a.forward);
    next_edge(a, g, node);
    if (a.edge < 0) break;
    a.t = rest;
  }
  if (a.edge < 0) {
    place_car(a, g);
    a.speed = 0;
    a.wait = 1;
    return;
  }
  const GEdge& ne = g.edges[size_t(a.edge)];
  a.pos = on_edge(g, ne, a.forward, a.t);
  a.dir = dir_of(g, ne, a.forward);
  (void)e;
}

void Crowd::step_person(Agent& a, double dt, const Graph& ped, const NavMesh& mesh) {
  if (!ped.edges.empty()) {
    if (a.edge < 0 || size_t(a.edge) >= ped.edges.size()) {
      place_person(a, ped, mesh);
      return;
    }
    a.t += a.speed * dt;
    int guard = 0;
    while (a.edge >= 0 && a.t >= ped.edges[size_t(a.edge)].len && guard++ < 8) {
      const double rest = a.t - ped.edges[size_t(a.edge)].len;
      next_edge(a, ped, edge_end(ped.edges[size_t(a.edge)], a.forward));
      if (a.edge < 0) break;
      a.t = rest;
    }
    if (a.edge < 0) {
      place_person(a, ped, mesh);
      return;
    }
    const GEdge& e = ped.edges[size_t(a.edge)];
    a.dir = dir_of(ped, e, a.forward);
    a.pos = on_edge(ped, e, a.forward, a.t) + scale(DVec3{-a.dir.z, 0, a.dir.x}, a.lateral);
    return;
  }
  // 칸 길 찾기로 걷기
  if (a.wait > 0) {
    a.wait -= dt;
    return;
  }
  if (a.path_i >= a.path.size()) {
    a.path.clear();
    a.path_i = 0;
    std::uniform_real_distribution<double> d(-40, 40);
    for (int tries = 0; tries < 6 && a.path.empty(); ++tries) {
      const auto goal = mesh.nearest(a.pos.x + d(rng_), a.pos.z + d(rng_), 5.0, false);
      if (!goal) continue;
      std::string why;
      a.path = mesh.path(a.pos, *goal, &why, true, 60000);
    }
    if (a.path.empty()) {
      a.wait = 1.0;
      return;
    }
    a.path_i = 1;
  }
  double move = a.speed * dt;
  while (move > 0 && a.path_i < a.path.size()) {
    const DVec3 target = a.path[a.path_i];
    const double d = length2(a.pos, target);
    if (d <= move) {
      a.pos = target;
      move -= d;
      ++a.path_i;
    } else {
      const DVec3 dir{(target.x - a.pos.x) / d, 0, (target.z - a.pos.z) / d};
      a.dir = dir;
      a.pos = {a.pos.x + dir.x * move, a.pos.y, a.pos.z + dir.z * move};
      a.pos.y = mesh.height_at(a.pos.x, a.pos.z).value_or(a.pos.y);
      move = 0;
    }
  }
}

void Crowd::step(double dt, const Graph& lanes, const Graph& ped, const NavMesh& mesh) {
  if (!running_ || dt <= 0) return;
  dt = std::min(dt, 0.1);
  time_ += dt;
  for (Agent& a : agents_) {
    if (a.kind == 1) {
      if (a.wait > 0) {
        a.wait -= dt;
        continue;
      }
      step_car(a, dt, lanes);
    } else {
      step_person(a, dt, ped, mesh);
    }
  }
}

CrowdStats Crowd::stats() const {
  CrowdStats s;
  s.time = time_;
  double sum = 0;
  for (const Agent& a : agents_) {
    if (a.kind == 1) {
      ++s.cars;
      sum += a.speed;
      if (a.speed < 0.1) ++s.stuck;
    } else {
      ++s.people;
    }
  }
  s.mean_car_speed = s.cars ? sum / s.cars : 0;
  return s;
}

}  // namespace prism::editor::nav
