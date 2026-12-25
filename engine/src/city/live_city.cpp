// 끄는 동안의 도시 미리보기 (live_city.hpp)
#include "live_city.hpp"

#include <algorithm>
#include <cmath>

#include "prism/city/place_types.hpp"
#include "prism/city/placement.hpp"
#include "prism/city/ribbons.hpp"
#include "preview_parts.hpp"

namespace prism::city {
namespace {

const Json::Array& items(const Json& j) {
  static const Json::Array none;
  return j.is_arr() ? j.arr() : none;
}
// 원본 뒤에 새로 붙은 것
Json tail_of(const Json& now, const Json& base) {
  Json out = Json::array();
  const auto& a = items(now);
  for (std::size_t i = items(base).size(); i < a.size(); ++i) out.push(a[i]);
  return out;
}
constexpr double kPadReach = 30;      // 대지 둘레를 고르는 가장 먼 거리 (apply_pads)
constexpr double kJunctionReach = 70; // 교차로가 도로를 자르는 가장 먼 거리 (kTMax)
constexpr double kSameY = 0.002;      // 이보다 적게 바뀐 도로 높이는 그대로 둔다
CellKey cell_of(const PreviewVertex* v, double cell) {  // split_cells와 같은 무게중심 칸
  const double cx = (double(v[0].px) + v[1].px + v[2].px) / 3.0, cz = (double(v[0].pz) + v[1].pz + v[2].pz) / 3.0;
  return {int(std::floor(cx / cell)), int(std::floor(cz / cell))};
}
double corridor_reach(double cut, double fill) { return std::min(80.0, 14 * std::max({cut, fill, 0.5})); }

}  // namespace

void LiveCity::Box::add(double x, double z, double r) {
  x0 = std::min(x0, x - r), z0 = std::min(z0, z - r), x1 = std::max(x1, x + r), z1 = std::max(z1, z + r);
}
void LiveCity::Box::add(const Box& b) {
  if (b.empty()) return;
  add(b.x0, b.z0);
  add(b.x1, b.z1);
}
LiveCity::Box LiveCity::Box::grown(double r) const {
  if (empty()) return *this;
  return {x0 - r, z0 - r, x1 + r, z1 + r};
}

LiveCity::LiveCity(const CityBuildResult& built, const CitySource& source, const Json& json, double cell, std::map<CellKey, PreviewCell>& cells)
    : built_(built), source_(source), json_(json), cell_(cell), cells_(cells) {
  const auto& d = built.base.debug;
  stable_ = pre_ = d.terrainPre;
  final_ = d.terrainFinal;
  for (const auto& g : d.roads) roads_.push_back(make_road(g));
  for (const auto& e : source.edits)
    if (e.kind == "corridor") corridors_[e.roadId] = &e;
  const auto& cols = items(built.base.compiled["colliders"]);
  for (std::size_t i = 0; i < cols.size(); ++i) {
    const Json& s = cols[i]["shape"];
    Box b;
    if (s.str("t") == "aabb") b.add(s.num("x0", 0), s.num("z0", 0)), b.add(s.num("x1", 0), s.num("z1", 0));
    else b.add(s.num("cx", 0), s.num("cz", 0), s.str("t") == "circle" ? 2 : std::hypot(s.num("hw", 0), s.num("hd", 0)));
    for (int x = int(std::floor(b.x0 / cell_)); x <= int(std::floor(b.x1 / cell_)); ++x)
      for (int z = int(std::floor(b.z0 / cell_)); z <= int(std::floor(b.z1 / cell_)); ++z) colliders_[{x, z}].push_back(i);
  }
  blocks_ = foliage_blocks(built.base.compiled["colliders"]);
  if (const Json& paint = json["terrain"]["paint"]; paint.is_arr()) layers0_ = layers_ = layer_weights(final_, paint);
}

LiveCity::Road LiveCity::make_road(RoadGeo g) {
  Road r;
  for (int i = 0; i < g.n; ++i) {
    const auto k = std::size_t(i);
    const auto [hl, hr] = half_widths(g, i);
    r.box.add(g.x[k], g.z[k], std::max(hl, hr));
  }
  r.geo = std::move(g);
  return r;
}

void LiveCity::mark(const Box& b) {
  if (b.empty()) return;
  const double tx1 = final_.x0 + (final_.cols - 1) * final_.cell, tz1 = final_.z0 + (final_.rows - 1) * final_.cell;
  const Box c{std::max(b.x0, final_.x0), std::max(b.z0, final_.z0), std::min(b.x1, tx1), std::min(b.z1, tz1)};
  if (c.empty() || c.z0 > c.z1) return;
  for (int x = int(std::floor(c.x0 / cell_)); x <= int(std::floor(c.x1 / cell_)); ++x)
    for (int z = int(std::floor(c.z0 / cell_)); z <= int(std::floor(c.z1 / cell_)); ++z) dirty_.insert({x, z});
}

LiveCity::Box LiveCity::edit_box(const TerrainEdit& e) const {
  Box b;
  const double r = e.kind == "path" ? e.width / 2 + e.shoulder + corridor_reach(e.cut, e.fill) : e.r;
  for (const auto& p : e.pts) b.add(p[0], p[1], r);
  return b;
}

void LiveCity::copy_box(const Terrain& from, Terrain& to, const Box& b) const {
  if (b.empty() || to.cols < 1) return;
  const int i0 = std::max(0, int(std::floor((b.x0 - to.x0) / to.cell))), i1 = std::min(to.cols - 1, int(std::ceil((b.x1 - to.x0) / to.cell)));
  const int j0 = std::max(0, int(std::floor((b.z0 - to.z0) / to.cell))), j1 = std::min(to.rows - 1, int(std::ceil((b.z1 - to.z0) / to.cell)));
  for (int j = j0; j <= j1 && i0 <= i1; ++j) {
    const auto at = std::ptrdiff_t(j) * to.cols + i0;
    std::copy_n(from.h.begin() + at, i1 - i0 + 1, to.h.begin() + at);
  }
}

// 새 지형 편집을 pre_에 넣고 바뀐 곳을 돌려준다
LiveCity::Box LiveCity::update_heights(const std::vector<TerrainEdit>& tail) {
  Box out;
  const Terrain& base = built_.base.debug.terrainPre;
  const bool dabs = tail.size() == 1 && tail[0].kind == "brush" && !tail[0].times.empty() && tail[0].times.size() == tail[0].pts.size();
  if (dabs) {
    const TerrainEdit& e = tail[0];
    auto at = [&](std::size_t k) {
      Box b;
      b.add(e.pts[k][0], e.pts[k][1], e.r);
      return b;
    };
    // 앞에 받은 획의 끝난 자국들이 그대로면 이어서 쌓는다
    bool goes_on = last_ && last_->mode == e.mode && last_->r == e.r && last_->strength == e.strength && last_->amount == e.amount &&
                   last_->pts.size() <= e.pts.size() && !last_->pts.empty() &&
                   std::equal(last_->pts.begin(), last_->pts.end(), e.pts.begin()) &&
                   std::equal(last_->times.begin(), last_->times.begin() + std::ptrdiff_t(stable_dabs_), e.times.begin());
    if (goes_on && last_->times == e.times) return out;
    if (!goes_on) {
      copy_box(base, stable_, touched_);
      copy_box(base, pre_, touched_);
      out.add(touched_);
      touched_ = {};
      stable_dabs_ = 0;
      target_ = sample_bilinear(base, e.pts[0][0], e.pts[0][1]);
    }
    // 마지막 자국은 시간이 더 늘 수 있으니 stable_에는 그 앞까지만 넣는다
    TerrainEdit part = e;
    part.pts.assign(e.pts.begin() + std::ptrdiff_t(stable_dabs_), e.pts.end() - 1);
    part.times.assign(e.times.begin() + std::ptrdiff_t(stable_dabs_), e.times.end() - 1);
    Box now;
    for (std::size_t k = stable_dabs_; k < e.pts.size(); ++k) now.add(at(k));
    apply_dabs(stable_, part, 0, target_);
    stable_dabs_ = e.pts.size() - 1;
    copy_box(stable_, pre_, now);
    apply_dabs(pre_, e, stable_dabs_, target_);
    touched_.add(now);
    out.add(now);
    last_ = e;
    return out;
  }
  if (tail.empty() && touched_.empty()) return out;
  copy_box(base, stable_, touched_);
  copy_box(base, pre_, touched_);
  out.add(touched_);
  touched_ = {};
  stable_dabs_ = 0;
  last_.reset();
  for (const auto& e : tail) touched_.add(edit_box(e));
  apply_pre_edits(pre_, tail);
  out.add(touched_);
  return out;
}

// 원본이 바뀐 도로와 바뀐 땅을 지나는 도로를 다시 푼다. 도로 때문에 땅이 바뀔 수 있는 곳을 돌려준다
LiveCity::Box LiveCity::update_roads(const Json& next, const Box& ground) {
  Box out;
  std::map<std::string, const Json*> base, now;
  for (const auto& r : items(json_["roads"])) base[r.str("id")] = &r;
  Json changed = Json::array();
  for (const auto& r : items(next["roads"])) {
    const std::string id = r.str("id");
    now[id] = &r;
    const auto done = road_json_.find(id);
    const auto old = base.find(id);
    const Json* shown = done != road_json_.end() ? &done->second : old != base.end() ? old->second : nullptr;
    if (!shown || !(*shown == r)) changed.push(r);
  }
  auto touch = [&](const RoadGeo& g, int a, int b, bool moved) {
    if (a > b) return;
    const auto it = corridors_.find(g.id);
    const double reach = it != corridors_.end() ? corridor_reach(it->second->cut, it->second->fill) + it->second->shoulder : corridor_reach(3, 3) + 1.5;
    Box line;
    for (int i = std::max(0, a); i <= std::min(b, g.n - 1); ++i) {
      const auto k = std::size_t(i);
      const auto [hl, hr] = half_widths(g, i);
      const double w = std::max(hl, hr);
      line.add(g.x[k], g.z[k], w + reach);
      Box here;
      here.add(g.x[k], g.z[k], w + 12);
      moved_ = moved_ || moved;
      mark(here);
    }
    out.add(line);
  };
  auto replace = [&](Road* slot, std::optional<RoadGeo> g, bool redrawn) {
    const RoadGeo& a = slot->geo;
    if (!g) {
      touch(a, 0, a.n - 1, true);
      slot->geo.n = 0;
      slot->box = {};
      return;
    }
    // 앞뒤로 같은 토막은 빼고 가운데 바뀐 토막만
    auto same = [&](int i, int j) {
      const auto p = std::size_t(i), q = std::size_t(j);
      return std::abs(a.x[p] - g->x[q]) < 1e-6 && std::abs(a.z[p] - g->z[q]) < 1e-6 && std::abs(a.y[p] - g->y[q]) < kSameY;
    };
    const int n = std::min(a.n, g->n);
    int head = 0, tail = 0;
    while (head < n && same(head, head)) ++head;
    while (tail < n - head && same(a.n - 1 - tail, g->n - 1 - tail)) ++tail;
    if (head == a.n && head == g->n) return;  // 달라진 것이 없다
    if (redrawn) {
      // 점을 옮기면 길이가 달라져 그 뒤 표본이 조금씩 밀린다. 끝에서 잰 거리로 견주면 같은 길은 같은 길이다
      tail = 0;
      while (tail < n - head) {
        const auto p = std::size_t(a.n - 1 - tail);
        const double s = g->length - (a.length - a.s[p]);
        if (s < 0) break;
        const auto q = point_at(*g, s);
        if (std::hypot(q.x - a.x[p], q.z - a.z[p]) > 0.02 || std::abs(q.y - a.y[p]) > 0.03) break;
        ++tail;
      }
    }
    touch(a, head - 1, a.n - tail, redrawn);
    touch(*g, head - 1, g->n - std::max(0, tail - 1), redrawn);
    const bool was = slot->redrawn;
    *slot = make_road(std::move(*g));
    slot->redrawn = was || redrawn;
  };
  // 새로 그렸거나 점을 옮긴 도로
  if (changed.size()) {
    Json mini = Json::object(), terrain = Json::object();
    const auto& g = json_["terrain"]["grid"];
    Json grid = Json::object();
    for (const char* k : {"cell", "x0", "z0", "cols", "rows"}) grid.set(k, g[k]);
    terrain.set("grid", std::move(grid));
    mini.set("terrain", std::move(terrain));
    mini.set("bounds", json_["bounds"]);
    mini.set("roads", changed);
    keep_.push_back(std::make_unique<CitySource>(read_source(std::move(mini), false)));
    for (const auto& r : changed.arr()) road_json_[r.str("id")] = r;
    for (const auto& rs : keep_.back()->roads) {
      auto res = resolve_road(rs, pre_);
      auto it = std::find_if(roads_.begin(), roads_.end(), [&](const Road& r) { return r.geo.id == rs.id; });
      if (it == roads_.end()) {
        if (!res.road) continue;
        roads_.push_back({});
        roads_.back().geo.id = rs.id;
        it = roads_.end() - 1;
      }
      replace(&*it, std::move(res.road), true);
    }
  }
  // 없어진 새 도로 (점을 하나 뺐다)
  for (auto& r : roads_)
    if (r.geo.n > 0 && !now.count(r.geo.id)) {
      replace(&r, std::nullopt, true);
      road_json_.erase(r.geo.id);
    }
  // 바뀐 땅을 지나는 도로는 높이가 따라 바뀐다
  if (!ground.empty())
    for (auto& r : roads_)
      if (r.geo.n > 0 && r.geo.src && r.box.hits(ground.grown(final_.cell * 2))) replace(&r, resolve_road(*r.geo.src, pre_).road, false);
  // 쓰지 않는 원본은 버린다 (도로를 끄는 동안 쌓이지 않게)
  std::erase_if(keep_, [&](const std::unique_ptr<CitySource>& s) {
    for (const auto& rs : s->roads)
      for (const auto& r : roads_)
        if (r.geo.src == &rs) return false;
    return true;
  });
  return out;
}

// 자리가 바뀐 도로가 물린 교차로가 닿는 곳 (그런 교차로가 아니면 빈 상자)
LiveCity::Box LiveCity::junction_box(const JunctionGeom& j) const {
  Box b;
  double trim = 0;
  bool redrawn = false;
  for (const auto& a : j.arms) {
    trim = std::max(trim, a.trim);
    for (const auto& r : roads_) redrawn = redrawn || (r.redrawn && r.geo.id == a.roadId);
  }
  if (redrawn) b.add(j.x, j.z, trim + 15);
  return b;
}

// dirty 안의 땅을 pre_에서 다시 깎고, 바뀐 칸을 표시하고, 도로 띠를 다시 만든다
void LiveCity::rebuild_ground(const Box& dirty) {
  ribbons_.clear();
  Terrain& t = final_;
  if (t.cols < 2 || t.rows < 2) return;
  const int i0 = std::max(0, int(std::floor((dirty.x0 - t.x0) / t.cell))), i1 = std::min(t.cols - 1, int(std::ceil((dirty.x1 - t.x0) / t.cell)));
  const int j0 = std::max(0, int(std::floor((dirty.z0 - t.z0) / t.cell))), j1 = std::min(t.rows - 1, int(std::ceil((dirty.z1 - t.z0) / t.cell)));
  if (i0 > i1 || j0 > j1) return;
  Terrain crop;
  crop.cell = t.cell, crop.x0 = t.x0 + i0 * t.cell, crop.z0 = t.z0 + j0 * t.cell;
  crop.cols = i1 - i0 + 1, crop.rows = j1 - j0 + 1;
  for (int j = j0; j <= j1; ++j) {
    const auto at = std::ptrdiff_t(j) * t.cols + i0;
    crop.h.insert(crop.h.end(), pre_.h.begin() + at, pre_.h.begin() + at + crop.cols);
    crop.road.insert(crop.road.end(), pre_.road.begin() + at, pre_.road.begin() + at + crop.cols);
  }
  // 둘레의 도로만 모아 교차로를 찾는다
  std::vector<RoadGeo> near;
  const Box wide = dirty.grown(kJunctionReach);
  for (const auto& r : roads_)
    if (r.geo.n > 1 && r.box.hits(wide)) near.push_back(r.geo);
  std::vector<Rej> ignore;
  const std::array<double, 4> window{wide.x0, wide.z0, wide.x1, wide.z1};
  clusters_.clear();
  std::vector<JunctionGeom> juncs;
  std::vector<const Cluster*> with_arms;
  if (!near.empty()) {
    for (auto& c : detect_clusters(near, source_.nodes, source_.ramps, ignore, &window))
      if (!c.members.empty()) clusters_.push_back(std::move(c));
    for (auto& c : clusters_) {
      build_arms(c, near);
      if (c.arms.empty()) continue;
      juncs.push_back(build_junction(c, near));
      with_arms.push_back(&c);
    }
  }
  for (const auto& g : near) {
    const auto it = corridors_.find(g.id);
    const double cut = it != corridors_.end() ? it->second->cut : 3, fill = it != corridors_.end() ? it->second->fill : 3,
                 shoulder = it != corridors_.end() ? it->second->shoulder : 1.5;
    for (const auto& run : corridor_runs(g, pre_)) carve_corridor(crop, run, cut, fill, shoulder);
  }
  for (const auto& j : juncs) raster_junction(crop, j);
  // 건물 대지는 땅이 오르내린 만큼 따라간다
  const Terrain& pre0 = built_.base.debug.terrainPre;
  std::vector<PadRec> pads;
  for (const PadRec& p : built_.base.debug.pads) {
    Box b;
    b.add(p.cx, p.cz, std::hypot(p.hw, p.hd) + kPadReach);
    if (!b.hits(dirty)) continue;
    pads.push_back(p);
    const double dy = sample_bilinear(pre_, p.cx, p.cz) - sample_bilinear(pre0, p.cx, p.cz);
    if (dy != 0) pads.back().y = std::round((p.y + dy) * 20) / 20;
  }
  apply_pads(crop, pads);
  for (int j = 0; j < crop.rows; ++j)
    for (int i = 0; i < crop.cols; ++i) {
      const auto a = std::size_t(j) * std::size_t(crop.cols) + std::size_t(i);
      const auto b = std::size_t(j + j0) * std::size_t(t.cols) + std::size_t(i + i0);
      if (std::abs(t.h[b] - crop.h[a]) < 1e-9 && t.road[b] == crop.road[a]) continue;
      t.h[b] = crop.h[a];
      t.road[b] = crop.road[a];
      Box here;
      here.add(crop.x0 + i * crop.cell, crop.z0 + j * crop.cell, t.cell * 1.01);  // 법선은 옆 점까지 본다
      mark(here);
    }
  // 도로가 옮겨 가면 거기 물리던(그리고 새로 물리는) 교차로 둘레도 다시 그린다
  if (moved_) {
    std::vector<Box> now;
    for (const auto& j : juncs) now.push_back(junction_box(j));
    std::erase_if(now, [](const Box& b) { return b.empty(); });
    if (junction_boxes_.empty())
      for (const auto& j : built_.base.debug.junctions) junction_boxes_.push_back(junction_box(j));
    for (const auto& b : junction_boxes_) mark(b);
    for (const auto& b : now) mark(b);
    junction_boxes_ = std::move(now);
    moved_ = false;
  }
  if (dirty_.empty() || near.empty()) return;
  auto needed = [&](const Box& b) {
    for (int x = int(std::floor(b.x0 / cell_)); x <= int(std::floor(b.x1 / cell_)); ++x)
      for (int z = int(std::floor(b.z0 / cell_)); z <= int(std::floor(b.z1 / cell_)); ++z)
        if (dirty_.count({x, z})) return true;
    return false;
  };
  MeshSet mesh(64, false, 4000000);
  if (cell_ == 64) mesh.only = &dirty_;
  RibbonCtx ctx{mesh, final_, kDefaultThin};
  for (const auto& pc : road_pieces(near, with_arms)) {
    const RoadGeo& g = near[std::size_t(pc.ri)];
    bool use = false;
    for (int i = locate(g, pc.sa).i; !use && i <= std::min(g.n - 1, locate(g, pc.sb).i + 1); ++i) {
      const auto [hl, hr] = half_widths(g, i);
      Box b;
      b.add(g.x[std::size_t(i)], g.z[std::size_t(i)], std::max(hl, hr) + 12);
      use = needed(b);
    }
    if (use) emit_piece(ctx, g, pc);
  }
  for (const auto& j : juncs) {
    Box b;
    b.add(j.x, j.z, kJunctionReach);
    if (needed(b)) emit_junction(ctx, j);
  }
  PreviewMesh m;
  parts::add_ribbons(m, mesh.chunks());
  for (std::size_t i = 0; i + 2 < m.triangles.size(); i += 3) {
    const auto* v = &m.triangles[i];
    const CellKey k = cell_of(v, cell_);
    if (!dirty_.count(k)) continue;
    auto& to = ribbons_[k];
    to.insert(to.end(), v, v + 3);
  }
}

void LiveCity::rebuild_cell(CellKey k, const Json& next, const std::map<CellKey, std::vector<PreviewVertex>>& ribbons) {
  const Terrain& t = final_;
  const double x0 = k.first * cell_, z0 = k.second * cell_;
  auto idx = [&](double v, double o) { return std::size_t(std::max(0.0, std::floor((v - o) / t.cell))); };
  PreviewMesh m;
  const auto& d = built_.base.debug;
  if (x0 + cell_ > t.x0 && z0 + cell_ > t.z0) {
    const std::size_t i0 = idx(x0, t.x0), j0 = idx(z0, t.z0);
    parts::add_terrain(m, t, layers_, d.base_lo, d.base_hi, {i0, j0, idx(x0 + cell_, t.x0) + 1, idx(z0 + cell_, t.z0) + 1});
  }
  if (const auto it = ribbons.find(k); it != ribbons.end()) m.triangles.insert(m.triangles.end(), it->second.begin(), it->second.end());
  const auto& cols = items(built_.base.compiled["colliders"]);
  if (const auto it = colliders_.find(k); it != colliders_.end())
    for (std::size_t i : it->second) {
      const Json& s = cols[i]["shape"];
      const bool box = s.str("t") == "aabb";
      const double cx = box ? (s.num("x0", 0) + s.num("x1", 0)) / 2 : s.num("cx", 0), cz = box ? (s.num("z0", 0) + s.num("z1", 0)) / 2 : s.num("cz", 0);
      const double half = box ? std::min(s.num("x1", 0) - s.num("x0", 0), s.num("z1", 0) - s.num("z0", 0)) / 2 : std::min(s.num("hw", 0), s.num("hd", 0));
      bool under = false;
      for (const auto& r : roads_) {
        Box c;
        c.add(cx, cz, half);
        if (!r.redrawn || r.geo.n < 2 || !r.box.hits(c)) continue;
        const Nearest nr = nearest_on_road(r.geo, cx, cz);
        const auto [hl, hr] = half_widths(r.geo, locate(r.geo, nr.s).i);
        if (nr.dist < std::max(hl, hr) + half) under = true;
      }
      if (under) continue;
      const bool in = inside_grid(t, cx, cz);
      parts::add_collider(m, cols[i], in ? sample_bilinear(t, cx, cz) - sample_bilinear(d.terrainFinal, cx, cz) : 0);
    }
  if (const Json& f = next["terrain"]["foliage"]; items(f).size()) {
    const GroundBox clip{x0 - 3, z0 - 3, x0 + cell_ + 3, z0 + cell_ + 3};
    std::vector<GroundBox> blocks;
    for (const auto& b : blocks_)
      if (b.x0 <= clip.x1 && b.x1 >= clip.x0 && b.z0 <= clip.z1 && b.z1 >= clip.z0) blocks.push_back(b);
    parts::add_foliage(m, scatter_foliage(t, f, blocks, &clip));
  }
  PreviewCell cell;
  for (std::size_t i = 0; i + 2 < m.triangles.size(); i += 3)
    if (cell_of(&m.triangles[i], cell_) == k) cell.triangles.insert(cell.triangles.end(), &m.triangles[i], &m.triangles[i] + 3);
  cell.hash = parts::hash_cell(cell.triangles);
  auto it = cells_.find(k);
  if (!saved_.count(k)) saved_[k] = it == cells_.end() ? std::nullopt : std::optional<PreviewCell>(std::move(it->second));
  if (cell.triangles.empty()) {
    if (it != cells_.end()) cells_.erase(it);
  } else {
    cells_[k] = std::move(cell);
  }
}

bool LiveCity::update(const Json& next) {
  dirty_.clear();
  const Json edits = tail_of(next["terrain"]["edits"], json_["terrain"]["edits"]);
  std::vector<TerrainEdit> tail;
  if (edits.size()) {
    Json mini = Json::object(), terrain = Json::object(), grid = Json::object();
    for (const char* k : {"cell", "x0", "z0", "cols", "rows"}) grid.set(k, json_["terrain"]["grid"][k]);
    terrain.set("grid", std::move(grid));
    terrain.set("edits", edits);
    mini.set("terrain", std::move(terrain));
    tail = read_source(std::move(mini), false).edits;
  }
  const Box ground = update_heights(tail);
  Box dirty = ground;
  dirty.add(update_roads(next, ground));

  // 땅 층과 풀·나무는 새 획이 닿는 곳만
  auto stroke_box = [](const Json& list) {
    Box b;
    for (const auto& e : items(list))
      for (const auto& p : items(e["pts"])) b.add(p[0].as_num(), p[1].as_num(), e.num("r", 0));
    return b;
  };
  if (Json paint = tail_of(next["terrain"]["paint"], json_["terrain"]["paint"]); !(paint == paint_) && (paint.size() || paint_.size())) {
    if (layers0_.empty()) layers0_.assign(final_.h.size(), {0, 0, 0});
    layers_ = layers0_;
    for (const auto& e : paint.arr()) paint_layer(final_, e, layers_);
    const Box now = stroke_box(paint);
    mark(paint_box_.grown(final_.cell));
    mark(now.grown(final_.cell));
    paint_box_ = now;
    paint_ = std::move(paint);
  }
  if (Json fol = tail_of(next["terrain"]["foliage"], json_["terrain"]["foliage"]); !(fol == foliage_) && (fol.size() || foliage_.size())) {
    const Box now = stroke_box(fol);
    mark(foliage_box_);
    mark(now);
    foliage_box_ = now;
    foliage_ = std::move(fol);
  }
  if (dirty.empty()) {
    if (dirty_.empty()) return false;
    // 땅과 도로는 그대로이고 도로 띠만 다시 필요하다
    for (const auto& k : dirty_) dirty.add(k.first * cell_, k.second * cell_), dirty.add((k.first + 1) * cell_, (k.second + 1) * cell_);
  }
  rebuild_ground(dirty);
  for (const auto& k : dirty_) rebuild_cell(k, next, ribbons_);
  return !dirty_.empty();
}

void LiveCity::restore() {
  for (auto& [k, c] : saved_) {
    if (c) cells_[k] = std::move(*c);
    else cells_.erase(k);
  }
  saved_.clear();
}

}  // namespace prism::city
