// 길 찾기·차로·군중 (C5-1 300–303). 설명은 nav.hpp.
#include "prism/editor/nav.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <unordered_map>

namespace prism::editor::nav {
namespace {

uint64_t mix(uint64_t h, uint64_t v) {
  h ^= v + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
  return h * 0xff51afd7ed558ccdULL;
}
uint64_t mixd(uint64_t h, double v) { return mix(h, std::bit_cast<uint64_t>(std::round(v * 1000.0) / 1000.0)); }

int64_t floor_div(int64_t a, int64_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

// 칸 번호 28비트씩, 겹 8비트
uint64_t pack(const NavMesh::Ref& r) {
  return (uint64_t(r.ix) & 0xfffffff) << 36 | (uint64_t(r.iz) & 0xfffffff) << 8 | uint64_t(r.layer & 0xff);
}
NavMesh::Ref unpack(uint64_t k) {
  auto wide = [](uint64_t v) { return int64_t(v << 36) >> 36; };
  return {wide(k >> 36), wide(k >> 8 & 0xfffffff), int(k & 0xff)};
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
  seen_ = nullptr;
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

BuildStats NavMesh::build(const Inputs& in, const Settings& s_in, bool force, int max_tiles) {
  const auto t0 = std::chrono::steady_clock::now();
  Settings s = s_in;
  const int n = std::max(1, int(std::lround(s.tile / s.cell)));
  s.tile = n * s.cell;
  if (settings_hash(s) != settings_hash(s_)) {
    tiles_.clear();  // 칸 크기가 바뀌면 타일 자리도 바뀐다
    stamp_.clear();
  }
  s_ = s;
  n_ = n;
  seen_ = nullptr;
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
  std::map<TileKey, std::vector<const Inputs::Solid*>> solid_bucket;
  for (const Inputs::Solid& o : in.solids) {
    const int ax = std::max(tx0, int(std::floor((o.x0 - grow) / ts))), bx = std::min(tx1, int(std::floor((o.x1 + grow) / ts)));
    const int az = std::max(tz0, int(std::floor((o.z0 - grow) / ts))), bz = std::min(tz1, int(std::floor((o.z1 + grow) / ts)));
    for (int tx = ax; tx <= bx; ++tx)
      for (int tz = az; tz <= bz; ++tz) solid_bucket[{tx, tz}].push_back(&o);
  }
  const double flat = 1 / std::sqrt(1 + s.max_slope * s.max_slope);  // 걸을 수 있는 윗면의 법선 y
  std::vector<Inputs::Top> tops;
  std::vector<uint8_t> near;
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
      const auto sit = solid_bucket.find(key);
      if (sit != solid_bucket.end())
        for (const Inputs::Solid* o : sit->second) h = mix(h, o->key);
      auto it = tiles_.find(key);
      if (!force && it != tiles_.end() && it->second.hash == h) {
        ++st.kept;
        continue;
      }
      if (max_tiles > 0 && st.rebuilt >= max_tiles) {
        ++st.waiting;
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
      if (sit != solid_bucket.end() && in.tops && in.stands) {
        near.assign(size_t(n) * size_t(n), 0);
        for (const Inputs::Solid* o : sit->second) {
          const int i0 = std::max(0, int(std::floor((o->x0 - grow - t.x0) / s.cell))), i1 = std::min(n - 1, int(std::floor((o->x1 + grow - t.x0) / s.cell)));
          const int j0 = std::max(0, int(std::floor((o->z0 - grow - t.z0) / s.cell))), j1 = std::min(n - 1, int(std::floor((o->z1 + grow - t.z0) / s.cell)));
          for (int j = j0; j <= j1; ++j)
            for (int i = i0; i <= i1; ++i) near[size_t(j) * size_t(n) + size_t(i)] = 1;
        }
        for (uint32_t ci = 0; ci < near.size(); ++ci) {
          if (!near[ci]) continue;
          const double x = t.x0 + (int(ci) % n + 0.5) * s.cell, z = t.z0 + (int(ci) / n + 0.5) * s.cell;
          const bool ground = t.area[ci] != kBlocked;
          tops.clear();
          in.tops(x, z, tops);
          std::sort(tops.begin(), tops.end(), [](const auto& a, const auto& b) { return a.y < b.y; });
          if (ground) {  // 땅 위의 낮은 판은 땅과 한 겹이다
            double y = double(t.y[ci]);
            for (const Inputs::Top& p : tops)
              if (p.y > y && p.y <= y + s.max_step && p.up >= flat) y = p.y;
            t.y[ci] = float(y);
            if (!in.stands(x, y, z)) t.area[ci] = kBlocked;
          }
          size_t first = t.upper.size();
          for (size_t k = 0; k < tops.size() && t.upper.size() - first < 200; ++k) {
            const Inputs::Top& p = tops[k];
            if (p.up < flat || (ground && p.y <= double(t.y[ci]) + 1e-6 && p.y >= double(t.y[ci]) - s.max_step)) continue;
            if (k + 1 < tops.size() && tops[k + 1].y <= p.y + s.max_step && tops[k + 1].up >= flat) continue;  // 바로 위의 판을 밟는다
            if (in.stands(x, p.y, z)) t.upper.push_back({ci, float(p.y)});
          }
        }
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
  for (const auto& [k, t] : tiles_) st.walk_m2 += a * double(t.upper.size());
  st.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  last_ = st;
  return st;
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
  PathSearch p;
  size_t budget = max_expand + 1;
  p.begin(*this, from, to, {avoid_road, false, max_expand});
  if (p.state() == PathSearch::State::Running) p.run(*this, budget);
  if (p.state() == PathSearch::State::Found) return p.points();
  if (error) *error = p.error();
  return {};
}

// --- 여러 겹 ---

const Tile* NavMesh::tile_at(int64_t ix, int64_t iz, size_t* cell) const {
  const int64_t tx = floor_div(ix, n_), tz = floor_div(iz, n_);
  const TileKey key{int(tx), int(tz)};
  if (!seen_ || seen_key_ != key) {
    const auto it = tiles_.find(key);
    if (it == tiles_.end()) return nullptr;
    seen_ = &it->second;
    seen_key_ = key;
  }
  *cell = size_t(iz - tz * n_) * size_t(n_) + size_t(ix - tx * n_);
  return seen_;
}

namespace {
std::pair<size_t, size_t> uppers(const Tile& t, size_t cell) {
  if (t.upper.empty()) return {0, 0};
  const auto a = std::lower_bound(t.upper.begin(), t.upper.end(), uint32_t(cell), [](const Tile::Upper& u, uint32_t c) { return u.cell < c; });
  auto b = a;
  while (b != t.upper.end() && b->cell == cell) ++b;
  return {size_t(a - t.upper.begin()), size_t(b - t.upper.begin())};
}
}  // namespace

double NavMesh::climb() const { return std::max(s_.max_step, s_.max_slope * s_.cell * std::numbers::sqrt2) + 1e-3; }

double NavMesh::height(const Ref& r) const {
  size_t c = 0;
  const Tile* t = tile_at(r.ix, r.iz, &c);
  if (!t) return 0;
  if (r.layer == 0) return double(t->y[c]);
  const auto [a, b] = uppers(*t, c);
  return a + size_t(r.layer) <= b ? double(t->upper[a + size_t(r.layer) - 1].y) : 0;
}

int NavMesh::step_to(int64_t ix, int64_t iz, double y, bool from_ground, bool allow_road, double* ny, bool* road) const {
  size_t c = 0;
  const Tile* t = tile_at(ix, iz, &c);
  if (!t) return -1;
  int found = -1;
  double best = climb();
  *road = false;
  if (const uint8_t a = t->area[c]; a == kWalk || (allow_road && a == kRoad)) {
    const double d = std::abs(double(t->y[c]) - y);
    if (from_ground || d <= best) {  // 땅끼리는 가파름을 칸이 이미 갈랐다
      found = 0;
      best = d;
      *ny = double(t->y[c]);
      *road = a == kRoad;
    }
  }
  const auto [a, b] = uppers(*t, c);
  for (size_t k = a; k < b; ++k) {
    const double d = std::abs(double(t->upper[k].y) - y);
    if (d > climb() || (found >= 0 && d >= best)) continue;
    found = int(k - a) + 1;
    best = d;
    *ny = double(t->upper[k].y);
    *road = false;
  }
  return found;
}

std::optional<NavMesh::Spot> NavMesh::spot(DVec3 p, double radius) const {
  const int64_t cx = int64_t(std::floor(p.x / s_.cell)), cz = int64_t(std::floor(p.z / s_.cell));
  const int64_t rmax = int64_t(std::ceil(radius / s_.cell));
  std::optional<Spot> out;
  double best = 1e300;
  for (int64_t r = 0; r <= rmax; ++r) {
    // 둘레가 지금 답보다 멀면 그만 본다
    if (out && double(r - 1) * s_.cell > best) break;
    for (int64_t dz = -r; dz <= r; ++dz)
      for (int64_t dx = -r; dx <= r; dx += (std::abs(dz) == r || dx == r) ? 1 : 2 * r) {
        size_t c = 0;
        const Tile* t = tile_at(cx + dx, cz + dz, &c);
        if (!t) continue;
        const double px = r ? (double(cx + dx) + 0.5) * s_.cell : p.x, pz = r ? (double(cz + dz) + 0.5) * s_.cell : p.z;
        const double flat = std::hypot(px - p.x, pz - p.z);
        if (flat > radius + s_.cell) continue;
        auto offer = [&](int layer, double y) {
          const double d = flat + std::max(0.0, std::abs(y - p.y) - climb());
          if (d >= best) return;
          best = d;
          out = Spot{{cx + dx, cz + dz, layer}, {px, y, pz}};
        };
        if (t->area[c] == kWalk || t->area[c] == kRoad) offer(0, double(t->y[c]));
        const auto [a, b] = uppers(*t, c);
        for (size_t k = a; k < b; ++k) offer(int(k - a) + 1, double(t->upper[k].y));
      }
  }
  return out;
}

bool NavMesh::walk_line(const Ref& from, DVec3 a, DVec3 b, bool allow_road, Ref* end) const {
  const double len = std::hypot(b.x - a.x, b.z - a.z);
  const int steps = std::max(1, int(std::ceil(len / (s_.cell * 0.4))));
  Ref at = from;
  double y = height(from);
  for (int i = 0; i <= steps; ++i) {
    const double t = double(i) / steps;
    const int64_t ix = int64_t(std::floor((a.x + (b.x - a.x) * t) / s_.cell)), iz = int64_t(std::floor((a.z + (b.z - a.z) * t) / s_.cell));
    if (ix == at.ix && iz == at.iz && i) continue;
    bool road = false;
    const int l = step_to(ix, iz, y, at.layer == 0, allow_road, &y, &road);
    if (l < 0) return false;
    at = {ix, iz, l};
  }
  if (end) *end = at;
  return true;
}

// --- 나눠서 도는 길 찾기 ---

PathSearch::State PathSearch::fail(const char* why) {
  error_ = why;
  return state_ = State::Failed;
}

void PathSearch::grow() {
  const size_t want = std::max<size_t>(1024, table_.size() * 2);
  table_.assign(want, 0);
  for (uint32_t i = 0; i < used_; ++i) {
    size_t k = size_t(cells_[i].key * 0x9e3779b97f4a7c15ULL >> 20) & (want - 1);
    while (table_[k]) k = (k + 1) & (want - 1);
    table_[k] = i + 1;
  }
}

uint32_t PathSearch::slot(uint64_t key, bool* fresh) {
  if (size_t(used_ + 1) * 2 > table_.size()) grow();
  const size_t mask = table_.size() - 1;
  size_t k = size_t(key * 0x9e3779b97f4a7c15ULL >> 20) & mask;
  while (table_[k]) {
    if (cells_[table_[k] - 1].key == key) {
      *fresh = false;
      return table_[k] - 1;
    }
    k = (k + 1) & mask;
  }
  *fresh = true;
  if (used_ == cells_.size()) cells_.emplace_back();
  cells_[used_] = {};
  cells_[used_].key = key;
  table_[k] = used_ + 1;
  return used_++;
}

float PathSearch::guess(int64_t ix, int64_t iz) const {
  const float dx = float(std::abs(ix - goal_.ix)), dz = float(std::abs(iz - goal_.iz));
  return dx + dz + (std::numbers::sqrt2_v<float> - 2) * std::min(dx, dz);
}

PathSearch::State PathSearch::begin(const NavMesh& mesh, DVec3 from, DVec3 to, const Options& o) {
  o_ = o;
  points_.clear();
  open_.clear();
  std::fill(table_.begin(), table_.end(), 0);
  used_ = 0;
  expanded_ = 0;
  error_ = "";
  if (mesh.empty()) return fail("걸을 수 있는 곳을 아직 만들지 않았다 (nav.build)");
  const auto a = mesh.spot(from, 3), b = mesh.spot(to, 3);
  if (!a) return fail("출발점 3 m 안에 걸을 수 있는 곳이 없다");
  if (!b && !o.partial) return fail("도착점 3 m 안에 걸을 수 있는 곳이 없다");
  from_ = a->p;
  to_ = b ? b->p : to;
  const double c = mesh.settings().cell;
  goal_ = b ? b->ref : NavMesh::Ref{int64_t(std::floor(to.x / c)), int64_t(std::floor(to.z / c)), 0xff};
  bool fresh = false;
  const uint32_t s = slot(pack(a->ref), &fresh);
  cells_[s].y = float(a->p.y);
  cells_[s].parent = s;
  best_ = s;
  best_h_ = guess(a->ref.ix, a->ref.iz);
  open_.push_back({best_h_, s});
  return state_ = State::Running;
}

PathSearch::State PathSearch::run(const NavMesh& mesh, size_t& budget) {
  if (state_ != State::Running) return state_;
  const auto later = [](const Open& a, const Open& b) { return a.f > b.f; };
  const uint64_t goal = pack(goal_);
  while (!open_.empty()) {
    if (!budget) return state_;
    std::pop_heap(open_.begin(), open_.end(), later);
    const uint32_t cur = open_.back().cell;
    open_.pop_back();
    if (cells_[cur].closed) continue;
    cells_[cur].closed = true;
    if (cells_[cur].key == goal) return finish(mesh, cur, State::Found);
    --budget;
    if (++expanded_ > o_.max_expand) {
      if (o_.partial) return finish(mesh, best_, State::Partial);
      return fail("길 찾기가 너무 오래 걸려 멈췄다 (너무 멀거나 막혀 있다)");
    }
    const NavMesh::Ref r = unpack(cells_[cur].key);
    const double y = double(cells_[cur].y);
    const float g = cells_[cur].g;
    // 곧은 넷을 먼저 보고, 양옆이 열린 모서리만 (모서리를 깎지 않는다)
    static constexpr int kDir[8][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}, {1, 1}, {-1, 1}, {-1, -1}, {1, -1}};
    bool side[4] = {};
    for (int d = 0; d < 8; ++d) {
      if (d >= 4 && !(side[d - 4] && side[(d - 3) & 3])) continue;
      const int64_t nx = r.ix + kDir[d][0], nz = r.iz + kDir[d][1];
      double ny = 0;
      bool road = false;
      const int l = mesh.step_to(nx, nz, y, r.layer == 0, true, &ny, &road);
      if (l < 0) continue;
      if (d < 4) side[d] = true;
      const float ng = g + (d >= 4 ? std::numbers::sqrt2_v<float> : 1.0f) * (road && o_.avoid_road ? 3.0f : 1.0f);
      bool fresh = false;
      const uint32_t k = slot(pack({nx, nz, l}), &fresh);
      Cell& cell = cells_[k];
      if (!fresh && (cell.closed || cell.g <= ng)) continue;
      cell.g = ng;
      cell.y = float(ny);
      cell.parent = cur;
      const float h = guess(nx, nz);
      if (h < best_h_) best_h_ = h, best_ = k;
      open_.push_back({ng + h, k});
      std::push_heap(open_.begin(), open_.end(), later);
    }
  }
  if (o_.partial) return finish(mesh, best_, State::Partial);
  return fail("이어진 길이 없다 (막혀 있거나 다른 섬이다)");
}

PathSearch::State PathSearch::finish(const NavMesh& mesh, uint32_t last, State s) {
  const double c = mesh.settings().cell;
  raw_.clear();
  refs_.clear();
  for (uint32_t k = last;; k = cells_[k].parent) {
    const NavMesh::Ref r = unpack(cells_[k].key);
    refs_.push_back(r);
    raw_.push_back({(double(r.ix) + 0.5) * c, double(cells_[k].y), (double(r.iz) + 0.5) * c});
    if (cells_[k].parent == k) break;
  }
  std::reverse(raw_.begin(), raw_.end());
  std::reverse(refs_.begin(), refs_.end());
  raw_.front() = from_;
  if (s == State::Found) {
    if (raw_.size() == 1) raw_.push_back(to_), refs_.push_back(refs_.front());
    else raw_.back() = to_;
  }
  // 곧게 펴기: 곧게 걸어 같은 겹에 닿는 먼 점으로 건너뛴다 (두 배씩 늘려 보고 사이를 좁힌다)
  const auto sees = [&](size_t i, size_t j) {
    size_t cell = 0;
    const Tile* t = mesh.tile_at(refs_[i].ix, refs_[i].iz, &cell);
    const bool on_road = t && refs_[i].layer == 0 && t->area[cell] == kRoad;
    NavMesh::Ref end;
    return mesh.walk_line(refs_[i], raw_[i], raw_[j], !o_.avoid_road || on_road, &end) && end == refs_[j];
  };
  points_.assign(1, raw_.front());
  size_t i = 0;
  while (i + 1 < raw_.size()) {
    size_t good = i + 1, step = 2, bad = raw_.size();
    if (sees(i, raw_.size() - 1)) good = raw_.size() - 1;
    else
      while (i + step < raw_.size()) {
        if (!sees(i, i + step)) {
          bad = i + step;
          break;
        }
        good = i + step;
        step *= 2;
      }
    while (good + 1 < bad && good + 1 < raw_.size()) {
      const size_t mid = good + (std::min(bad, raw_.size()) - good) / 2;
      if (mid == good) break;
      if (sees(i, mid)) good = mid;
      else bad = mid;
    }
    // 곧은 길 위에서 높이가 꺾이는 곳은 건너뛰어도 된다: 발은 캐릭터가 땅에 붙인다
    points_.push_back(raw_[good]);
    i = good;
  }
  return state_ = s;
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
