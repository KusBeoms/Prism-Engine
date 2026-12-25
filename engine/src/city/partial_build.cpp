// 도시를 바뀐 자리만 다시 만든다 (partial_build.hpp)
#include "prism/city/partial_build.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <iterator>
#include <set>
#include <string_view>
#include <unordered_map>

#include "preview_parts.hpp"
#include "prism/city/bytes.hpp"
#include "prism/city/ground_cover.hpp"
#include "prism/city/ribbons.hpp"

namespace prism::city {
namespace {

// ───────── 지문 ─────────
struct Hash {
  std::uint64_t h = 1469598103934665603ull;
  Hash& u(std::uint64_t v) {
    h = (h ^ v) * 0x9E3779B97F4A7C15ull;
    h ^= h >> 29;
    return *this;
  }
  Hash& d(double v) { return u(std::bit_cast<std::uint64_t>(v)); }
  Hash& s(std::string_view v) {
    u(v.size());
    std::uint64_t w = 0;
    int n = 0;
    for (unsigned char c : v) {
      w = w << 8 | c;
      if (++n == 8) u(w), w = 0, n = 0;
    }
    return n ? u(w) : *this;
  }
  template <class It>
  Hash& all(It b, It e) {
    for (; b != e; ++b) d(static_cast<double>(*b));
    return *this;
  }
  Hash& json(const Json& j) {
    u(static_cast<std::uint64_t>(j.type()));
    switch (j.type()) {
      case Json::Type::Null: break;
      case Json::Type::Bool: u(j.as_bool()); break;
      case Json::Type::Number: d(j.as_num()); break;
      case Json::Type::String: s(j.as_str()); break;
      case Json::Type::Array:
        u(j.arr().size());
        for (const auto& x : j.arr()) json(x);
        break;
      case Json::Type::Object:
        u(j.obj().size());
        for (const auto& [k, x] : j.obj()) s(k).json(x);
        break;
    }
    return *this;
  }
};

struct Box {
  double x0 = 1e300, z0 = 1e300, x1 = -1e300, z1 = -1e300;
  bool empty() const { return x0 > x1; }
  void add(double x, double z, double r = 0) {
    x0 = std::min(x0, x - r), z0 = std::min(z0, z - r), x1 = std::max(x1, x + r), z1 = std::max(z1, z + r);
  }
  bool hits(const Box& b) const { return x0 <= b.x1 && b.x0 <= x1 && z0 <= b.z1 && b.z0 <= z1; }
};

const Json::Array& items(const Json& j) {
  static const Json::Array none;
  return j.is_arr() ? j.arr() : none;
}
Json& slot(Json& obj, std::string_view key) {
  for (auto& [k, v] : obj.obj())
    if (k == key) return v;
  return obj.set(key, Json());
}
const std::string& id_of(const Json& j) { return j["id"].as_str(); }

// ───────── 결과 목록의 바뀐 줄 ─────────
struct Rec { std::string id; std::uint64_t hash; };
struct Row { std::string id; Json a, b, c; };  // 건물: placement collider building, 소품·나무: placement collider, 그 밖: a
struct Delta {
  std::vector<std::string> gone;
  std::vector<Row> fresh;
};
std::uint64_t hash_row(const Row& r) { return Hash().json(r.a).json(r.b).json(r.c).h; }
// 일감의 앞 줄들을 새 줄들로 바꾸고, 달라진 것만 d 에 적는다
void sync(std::vector<Rec>& recs, std::vector<Row> rows, Delta& d) {
  std::unordered_map<std::string_view, std::uint64_t> old;
  old.reserve(recs.size());
  for (const auto& r : recs) old.emplace(r.id, r.hash);
  std::vector<Rec> next;
  next.reserve(rows.size());
  for (auto& r : rows) {
    const std::uint64_t h = hash_row(r);
    next.push_back({r.id, h});
    const auto it = old.find(r.id);
    if (it != old.end() && it->second == h) { old.erase(it); continue; }
    d.fresh.push_back(std::move(r));
  }
  for (const auto& r : recs) if (old.count(r.id)) d.gone.push_back(r.id);
  recs = std::move(next);
}

// 목록에서 del 자리를 빼고 ins(앞 자리 번호, 값)를 끼운다. 둘 다 자리 차례로 줄 서 있다
template <class T>
void splice(std::vector<T>& v, const std::vector<std::size_t>& del, std::vector<std::pair<std::size_t, T>> ins) {
  if (del.empty() && ins.empty()) return;
  std::vector<T> out;
  out.reserve(v.size() - del.size() + ins.size());
  std::size_t at = 0, d = 0, i = 0;
  while (at < v.size() || i < ins.size()) {
    while (i < ins.size() && ins[i].first <= at) out.push_back(std::move(ins[i++].second));
    if (at >= v.size()) continue;
    if (d < del.size() && del[d] == at) { ++d, ++at; continue; }
    std::size_t to = v.size();
    if (d < del.size()) to = std::min(to, del[d]);
    if (i < ins.size()) to = std::min(to, ins[i].first);
    out.insert(out.end(), std::make_move_iterator(v.begin() + std::ptrdiff_t(at)), std::make_move_iterator(v.begin() + std::ptrdiff_t(to)));
    at = to;
  }
  v = std::move(out);
}

// ───────── 충돌체의 자리 ─────────
struct ColInfo {
  float x0, z0, x1, z1;  // 그려지는 상자가 닿는 곳
  std::uint8_t kind;     // 0 건물 1 소품 2 나무
};
ColInfo col_info(const Json& c) {
  const Json& s = c["shape"];
  if (s["t"].as_str() == "circle") {
    const double x = s["cx"].as_num(), z = s["cz"].as_num(), r = 2;
    return {float(x - r), float(z - r), float(x + r), float(z + r), 2};
  }
  const auto b = aabb_of({s["cx"].as_num(), s["cz"].as_num(), s["hw"].as_num() + 0.1, s["hd"].as_num() + 0.1, s["rotDeg"].as_num()});
  return {float(b[0]), float(b[1]), float(b[2]), float(b[3]), std::uint8_t(c["y1"].as_num() - c["y0"].as_num() > 3.5 ? 0 : 1)};
}

CellKey cell_of(const PreviewVertex* v) {  // split_cells 와 같은 무게중심 칸
  const double cx = (double(v[0].px) + v[1].px + v[2].px) / 3.0, cz = (double(v[0].pz) + v[1].pz + v[2].pz) / 3.0;
  return {int(std::floor(cx / PartialBuild::kCell)), int(std::floor(cz / PartialBuild::kCell))};
}

// ───────── 땅 점 묶음 ─────────
// 16×16 점 묶음마다 다시 셈할지 표시한다
struct Blocks {
  static constexpr int kN = 16;
  int cols = 0, rows = 0;  // 묶음 수
  const Terrain* t = nullptr;
  std::vector<std::uint8_t> on;
  explicit Blocks(const Terrain& g) : cols((g.cols + kN - 1) / kN), rows((g.rows + kN - 1) / kN), t(&g), on(std::size_t(cols) * std::size_t(rows)) {}
  void mark(const Box& b) {
    if (b.empty()) return;
    const double u0 = std::floor((b.x0 - t->x0) / t->cell), u1 = std::ceil((b.x1 - t->x0) / t->cell), v0 = std::floor((b.z0 - t->z0) / t->cell), v1 = std::ceil((b.z1 - t->z0) / t->cell);
    if (u1 < 0 || v1 < 0 || u0 > t->cols - 1 || v0 > t->rows - 1) return;
    const int i0 = int(std::max(u0, 0.0)) / kN, i1 = int(std::min(u1, double(t->cols - 1))) / kN;
    const int j0 = int(std::max(v0, 0.0)) / kN, j1 = int(std::min(v1, double(t->rows - 1))) / kN;
    for (int j = j0; j <= j1; ++j)
      for (int i = i0; i <= i1; ++i) on[std::size_t(j) * std::size_t(cols) + std::size_t(i)] = 1;
  }
  void mark_point(int i, int j) { on[std::size_t(j / kN) * std::size_t(cols) + std::size_t(i / kN)] = 1; }
  // 옆으로 이어진 묶음을 넷까지 한 창으로 묶어 fn(창)
  template <class F>
  void windows(F&& fn) const {
    for (int j = 0; j < rows; ++j)
      for (int i = 0; i < cols; ++i) {
        const auto at = [&](int k) { return on[std::size_t(j) * std::size_t(cols) + std::size_t(k)] != 0; };
        if (!at(i)) continue;
        int e = i;
        while (e + 1 < cols && e - i < 3 && at(e + 1)) ++e;
        fn(Terrain::Window{i * kN, j * kN, std::min((e + 1) * kN, t->cols) - 1, std::min((j + 1) * kN, t->rows) - 1});
        i = e;
      }
  }
};
Box box_of(const Terrain& t, const Terrain::Window& w) { return {t.x0 + w.i0 * t.cell, t.z0 + w.j0 * t.cell, t.x0 + w.i1 * t.cell, t.z0 + w.j1 * t.cell}; }
// 창 안을 from 의 값으로 되돌리고 redo(to)로 다시 셈한 뒤, 달라진 점마다 fn(i, j)
template <class Redo, class F>
void rebuild_window(const Terrain& from, Terrain& to, const Terrain::Window& w, Redo&& redo, F&& fn) {
  const auto n = std::size_t(w.i1 - w.i0 + 1);
  std::vector<double> h;
  std::vector<std::uint8_t> road;
  h.reserve(n * std::size_t(w.j1 - w.j0 + 1)), road.reserve(h.capacity());
  for (int j = w.j0; j <= w.j1; ++j) {
    const auto at = std::ptrdiff_t(j) * to.cols + w.i0;
    h.insert(h.end(), to.h.begin() + at, to.h.begin() + at + std::ptrdiff_t(n));
    road.insert(road.end(), to.road.begin() + at, to.road.begin() + at + std::ptrdiff_t(n));
    std::copy_n(from.h.begin() + at, n, to.h.begin() + at);
    std::copy_n(from.road.begin() + at, n, to.road.begin() + at);
  }
  to.window = w;
  redo(to);
  to.window = {};
  std::size_t k = 0;
  for (int j = w.j0; j <= w.j1; ++j)
    for (int i = w.i0; i <= w.i1; ++i, ++k) {
      const auto at = std::size_t(j) * std::size_t(to.cols) + std::size_t(i);
      if (std::bit_cast<std::uint64_t>(to.h[at]) != std::bit_cast<std::uint64_t>(h[k]) || to.road[at] != road[k]) fn(i, j);
    }
}

// ───────── 일감 ─────────
struct Unit : ObUnit {
  bool valid = false;
  std::uint64_t key = 0;
  ReadSet reads;
};
struct LotsWork {  // 구역 한 단계의 필지
  Unit u;
  std::vector<Lot> lots;
  std::vector<LotRej> rej;
  int tried = 0;
  std::uint64_t out = 0;
};
struct DoorWork { DoorRef ref; DoorIv iv; };
struct BuildWork {  // 구역 한 단계의 건물 (또는 원본 건물)
  Unit u;
  std::vector<Lot> extra;  // 원본 필지
  std::uint64_t extra_out = 0;
  std::vector<LotRej> rej, doorRej;
  std::vector<std::string> warns;
  std::vector<PadRec> pads;
  std::vector<Rec> recs, slots, parcels;
  std::vector<std::pair<int, Interval>> drives;
  std::vector<DoorWork> doors;
  struct Spot { double x, z, y; };
  std::vector<Spot> spots;
  int lots = 0, built = 0;
};
struct GreenWork {
  Unit u;
  std::vector<Rec> recs;
  std::optional<GreenReport> report;
  std::size_t before = 0;
  GreenAvail avail;
};
struct ZoneWork {
  ZoneSource zone;
  bool lots = true;
  LotsWork a[3];
  BuildWork b[3];
  GreenWork green;
  Box box;
};
struct SlotsWork { Unit u; std::vector<Rec> recs; };
struct PropsWork {
  Unit u;
  std::vector<Rec> recs;
  std::vector<Rej> rej;
  std::vector<StreetTree> trees;
};
struct RoadWork {  // 원본 도로 하나
  std::string id;
  int ri = -1;  // 거부되었으면 -1
  bool changed = false;
  std::vector<Rej> rejected, warnings;
  std::uint64_t plan = 0, height = 0, arms = 0;
  double cut = 3, fill = 3, shoulder = 1.5;
  bool ramp = false;
  std::vector<std::vector<CorridorVertex>> runs;
  std::vector<Box> run_box;
  std::vector<std::pair<std::uint64_t, Box>> segs;  // 깎는 토막마다 지문과 닿는 곳
  Box box;
  std::unique_ptr<SlotsWork> park = std::make_unique<SlotsWork>();
  std::unique_ptr<PropsWork> props = std::make_unique<PropsWork>();
};
struct JunctionWork {
  std::uint64_t plan = 0, full = 0;  // 자리, 높이까지 (id 는 뺀다)
  Box box;
  std::unique_ptr<PropsWork> props = std::make_unique<PropsWork>();
};
struct PieceWork {
  std::uint64_t where = 0, hash = 0;
  bool deck = false;
  std::vector<CellKey> cells;
};
struct ChunkStats {
  double vertices = 0, triangles = 0, buckets = 0;
  std::map<std::string, double> by;
};

void add_cells(std::vector<CellKey>& out, const Box& b) {
  if (b.empty()) return;
  constexpr double c = PartialBuild::kCell;
  for (int x = int(std::floor(b.x0 / c)); x <= int(std::floor(b.x1 / c)); ++x)
    for (int z = int(std::floor(b.z0 / c)); z <= int(std::floor(b.z1 / c)); ++z)
      if (std::find(out.rbegin(), out.rend(), CellKey{x, z}) == out.rend()) out.push_back({x, z});
}

std::uint64_t hash_lots(const std::vector<Lot>& lots) {
  Hash h;
  for (const auto& l : lots) {
    h.s(l.id).s(l.zone).s(l.road).s(l.side).s(l.style);
    for (double v : {l.t0, l.t1, l.depth, l.cx, l.cz, l.ux, l.uz, l.vx, l.vz, l.w, l.d, l.lat0, l.sMid, double(l.isExplicit), double(l.row.value_or(-1)),
                     double(l.corridor.value_or(-9)), l.rowLast ? double(*l.rowLast) : -1.0})
      h.d(v);
  }
  return h.h;
}

bool same_except(const Json& a, const Json& b, std::initializer_list<std::string_view> skip) {
  if (!a.is_obj() || !b.is_obj()) return a == b;
  const auto skipped = [&](const std::string& k) { return std::find(skip.begin(), skip.end(), std::string_view(k)) != skip.end(); };
  for (const auto& [k, v] : a.obj())
    if (!skipped(k) && !(b.has(k) && b[k] == v)) return false;
  for (const auto& [k, v] : b.obj())
    if (!skipped(k) && !a.has(k)) return false;
  return true;
}

constexpr const char* kPhases[] = {"front", "back", "infill"};
constexpr double kPieceReach = 12;  // 도로 띠가 도로 폭 밖으로 나가는 것(끝막이 보도)보다 넉넉히

}  // namespace

struct PartialBuild::Impl {
  Impl(CitySource& s, CityBuildResult& o, PreviewMesh& m, std::map<CellKey, PreviewCell>& c) : src(s), out(o), mesh(m), cells(c) {}

  CitySource& src;
  CityBuildResult& out;
  PreviewMesh& mesh;
  std::map<CellKey, PreviewCell>& cells;

  bool have = false, poison = false, completed = false;
  std::unique_ptr<GraphOut> graph;  // 물을 때 만든다
  Terrain stem;                      // 마지막 하나를 뺀 편집까지 넣은 땅. 붓을 끄는 동안 마지막 편집만 다시 넣는다
  std::size_t stem_n = 0;
  Work work;
  PlaceOpts opts;
  Terrain base, carved;  // 편집 전 땅, 도로까지 깎은 땅(대지 앞)
  std::vector<RoadWork> roads;
  std::vector<Cluster> clusters;          // 모든 교차로
  std::vector<std::size_t> with_arms;     // 팔이 있는 교차로 번호 (junctions 와 나란하다)
  std::vector<JunctionWork> junctions;
  std::vector<Rej> node_warn;
  std::vector<PieceWork> pieces;
  std::vector<Piece> piece_list;
  std::map<CellKey, ChunkStats> chunks;
  std::unique_ptr<PlaceCtx> ctx;
  TileGrid grid;
  std::unique_ptr<ReadTrack> reading, dirty;  // 지금 일감이 읽은 자리, 이번에 바뀐 자리
  std::unique_ptr<TileMap> dirty_trees;       // 가로수가 바뀐 자리
  std::vector<SightAxis> axes;
  std::map<std::string, std::string> style_over;
  std::vector<PropRule> rules;
  BuildWork expl;
  std::set<std::string> expl_lots;
  std::vector<std::unique_ptr<ZoneWork>> zones;  // 끝에 구역 없는 필지의 자리가 붙을 수 있다
  SlotsWork anchors;
  GreenWork edge;
  std::size_t zone_trees = 0;
  std::vector<std::vector<Interval>> drives;
  std::vector<std::vector<const DoorIv*>> doors;
  Delta d_build, d_prop, d_tree, d_slot, d_parcel;
  std::size_t n_build = 0, n_prop = 0;  // placements·colliders 는 건물, 소품, 나무 차례
  std::vector<ColInfo> cols;
  std::vector<std::array<float, 3>> layers;
  Foliage foliage;
  std::set<CellKey> dirty_cells;
  bool plan_changed = false, blocks_changed = false, ground_changed = false;

  std::vector<RoadGeo>& geos() { return out.base.debug.roads; }
  std::vector<JunctionGeom>& juncs() { return out.base.debug.junctions; }
  void mark_cells(const Box& b) {
    std::vector<CellKey> k;
    add_cells(k, b);
    dirty_cells.insert(k.begin(), k.end());
  }

  bool update(const Json& city, CellDiff& diff);
  void resolve_ground(const CitySource& next, Blocks& carve, TileMap& moved);
  void resolve_roads(CitySource& next, Blocks& carve, const TileMap& moved);
  void compare_road(const RoadGeo* a, const RoadGeo* b);
  void resolve_junctions(Blocks& carve);
  void carve_ground(const Blocks& carve, Blocks& pads);
  void rebuild_context();
  void place();
  void level_pads(Blocks& changed);
  void assemble();
  void apply_rows(Json::Array& list, Json::Array* second, Json::Array* third, std::vector<ColInfo>* info, std::size_t begin, std::size_t& count, Delta& d);
  void update_pieces();
  void rebuild_cells(CellDiff& diff);
  const std::vector<Rej>& rejects();
  void complete();

  template <class F>
  bool run(Unit& u, std::uint64_t key, bool force, F&& body);
  void drop(Unit& u);
  void mark_thing(const Obstacle& o, bool heights_only);
  void take_lots(LotsWork& w, ZoneRes res);
  void take_buildings(BuildWork& w, std::vector<PlacedBuilding>& list, const std::vector<Lot>& lots);
  void take_props(PropsWork& w, PropsResult r);
  void drop_props(PropsWork& w);
  std::vector<Row> tree_rows(const std::vector<Placement>& t);
};

// ───────── 땅 ─────────
void PartialBuild::Impl::resolve_ground(const CitySource& next, Blocks& carve, TileMap& moved) {
  auto& pre = out.base.debug.terrainPre;
  Terrain now;
  // 앞에서부터 같은 편집까지는 앞 결과에 이어 쌓는다
  const auto& a = items(src.json["terrain"]["edits"]);
  const auto& b = items(next.json["terrain"]["edits"]);
  const std::size_t n = next.edits.size();
  std::size_t same = 0;
  if (have && src.edits.size() == a.size() && n == b.size()) while (same < a.size() && same < n && a[same] == b[same]) ++same;
  if (have && same == a.size() && same == n) return;
  std::size_t from = 0;
  if (have && same == a.size() && a.size() < n) now = pre, from = same;
  else if (have && stem_n > 0 && stem_n <= same) now = stem, from = stem_n;
  else now = base;
  auto apply = [&](std::size_t to) {
    if (from < to) apply_pre_edits(now, std::vector<TerrainEdit>(next.edits.begin() + std::ptrdiff_t(from), next.edits.begin() + std::ptrdiff_t(to)));
    from = std::max(from, to);
  };
  if (n > 0 && !(stem_n == n - 1 && stem_n <= same && stem_n > 0)) {
    if (from <= n - 1) apply(n - 1), stem = now, stem_n = n - 1;
    else stem_n = 0;
  }
  apply(n);
  if (have)
    for (int j = 0; j < now.rows; ++j) {
      const auto at = std::size_t(j) * std::size_t(now.cols);
      for (int i = 0; i < now.cols; ++i) {
        const auto k = at + std::size_t(i);
        if (std::bit_cast<std::uint64_t>(now.h[k]) == std::bit_cast<std::uint64_t>(pre.h[k]) && now.road[k] == pre.road[k]) continue;
        carve.mark_point(i, j);
        const double x = now.x0 + i * now.cell, z = now.z0 + j * now.cell;
        moved.mark(x - now.cell, z - now.cell, x + now.cell, z + now.cell);
      }
    }
  pre = std::move(now);
}

// ───────── 도로 ─────────
// 달라진 표본 둘레를 '도로가 바뀐 자리'로 적는다. 배치의 색인은 표본 넷씩 묶으므로 앞뒤로 다섯을 더 본다
void PartialBuild::Impl::compare_road(const RoadGeo* a, const RoadGeo* b) {
  auto mark = [&](const RoadGeo& g, int p, int q) {
    for (int i = std::max(0, p); i < std::min(q, g.n); ++i) {
      const auto k = std::size_t(i);
      const auto [hl, hr] = half_widths(g, i);
      const double r = std::max(hl, hr) + 2;
      dirty->roads.mark(g.x[k] - r, g.z[k] - r, g.x[k] + r, g.z[k] + r);
    }
  };
  if (!a || !b) {
    if (const RoadGeo* g = a ? a : b) mark(*g, 0, g->n), plan_changed = true;
    return;
  }
  auto layer = [](const RoadGeo& g, std::size_t i) { return g.segs[g.segIdx[i]].layer; };
  auto same = [&](std::size_t i, std::size_t j) {
    if (a->s[i] != b->s[j] || a->x[i] != b->x[j] || a->z[i] != b->z[j] || a->tx[i] != b->tx[j] || a->tz[i] != b->tz[j] || a->kappa[i] != b->kappa[j] ||
        a->segIdx[i] != b->segIdx[j] || layer(*a, i) != layer(*b, j) || a->segs[a->segIdx[i]].kind != b->segs[b->segIdx[j]].kind)
      return false;
    return std::equal(a->sec.begin() + std::ptrdiff_t(i * sec::kN), a->sec.begin() + std::ptrdiff_t((i + 1) * sec::kN), b->sec.begin() + std::ptrdiff_t(j * sec::kN));
  };
  const int n = std::min(a->n, b->n);
  int p = 0, q = 0;
  if (a->cls == b->cls && a->ctrl == b->ctrl) {
    while (p < n && same(std::size_t(p), std::size_t(p))) ++p;
    if (a->n == b->n) while (q < n - p && same(std::size_t(n - 1 - q), std::size_t(n - 1 - q))) ++q;
  }
  if (p != a->n || p != b->n) {
    plan_changed = true;
    mark(*a, p - 5, a->n - q + 5);
    mark(*b, p - 5, b->n - q + 5);
  }
  // 높이는 다리 밑을 볼 때만 자리로 읽는다 (under_deck). 그 밖에는 도로의 일감이 height 지문으로 본다
  for (int i = 0; i < n; ++i) {
    const auto k = std::size_t(i);
    if (a->y[k] != b->y[k] && (layer(*a, k) != 0 || layer(*b, k) != 0)) mark(*a, i - 5, i + 5), mark(*b, i - 5, i + 5);
  }
}

void PartialBuild::Impl::resolve_roads(CitySource& next, Blocks& carve, const TileMap& moved) {
  const auto& pre = out.base.debug.terrainPre;
  const double px1 = pre.x0 + (pre.cols - 1) * pre.cell, pz1 = pre.z0 + (pre.rows - 1) * pre.cell;
  auto touched = [&](const RoadGeo& g) {
    if (moved.empty()) return false;
    for (int i = 0; i < g.n; ++i) {
      const double x = std::clamp(g.x[std::size_t(i)], pre.x0, px1), z = std::clamp(g.z[std::size_t(i)], pre.z0, pz1);
      if (moved.hits(x, z, x, z)) return true;
    }
    return false;
  };
  std::vector<RoadGeo> old_geo = std::move(geos());
  std::vector<std::string> old_ids;
  for (const auto& g : old_geo) old_ids.push_back(g.id);
  std::vector<RoadWork> old = std::move(roads);
  geos().clear();
  roads.clear();
  geos().reserve(next.roads.size());
  std::unordered_map<std::string_view, std::size_t> by_id;
  for (std::size_t i = 0; i < old.size(); ++i) by_id.emplace(old[i].id, i);
  std::vector<std::uint8_t> kept(old.size());
  std::unordered_map<std::string, const TerrainEdit*> corridors;
  for (const auto& e : next.edits)
    if (e.kind == "corridor") corridors[e.roadId] = &e;
  const auto& old_json = items(src.json["roads"]);
  const auto& new_json = items(next.json["roads"]);
  std::vector<const RoadSource*> source_of;
  for (std::size_t i = 0; i < next.roads.size(); ++i) {
    const RoadSource& rs = next.roads[i];
    const auto it = by_id.find(rs.id);
    RoadWork* was = it == by_id.end() ? nullptr : &old[it->second];
    RoadWork w;
    if (was) {
      kept[it->second] = 1;
      const bool same_source = old_json[it->second] == new_json[i];
      w = std::move(*was);
      const bool ok = w.ri >= 0;
      RoadGeo* before = ok ? &old_geo[std::size_t(w.ri)] : nullptr;
      w.changed = !(same_source && ok && !touched(*before));
      if (!w.changed) {
        w.ri = int(geos().size());
        geos().push_back(std::move(*before));
        source_of.push_back(&rs);
      } else {
        auto r = resolve_road(rs, pre);
        compare_road(before, r.road ? &*r.road : nullptr);
        w.rejected = std::move(r.rejected), w.warnings = std::move(r.warnings);
        w.ri = r.road ? int(geos().size()) : -1;
        if (r.road) geos().push_back(std::move(*r.road)), source_of.push_back(&rs);
      }
    } else {
      w.id = rs.id;
      w.changed = true;
      auto r = resolve_road(rs, pre);
      compare_road(nullptr, r.road ? &*r.road : nullptr);
      w.rejected = std::move(r.rejected), w.warnings = std::move(r.warnings);
      w.ri = r.road ? int(geos().size()) : -1;
      if (r.road) geos().push_back(std::move(*r.road)), source_of.push_back(&rs);
    }
    // 깎는 토막
    const auto ce = corridors.find(rs.id);
    const double cut = ce != corridors.end() ? ce->second->cut : 3, fill = ce != corridors.end() ? ce->second->fill : 3,
                 shoulder = ce != corridors.end() ? ce->second->shoulder : 1.5;
    if (w.changed || cut != w.cut || fill != w.fill || shoulder != w.shoulder || (w.ramp && !moved.empty())) {
      w.cut = cut, w.fill = fill, w.shoulder = shoulder;
      auto before = std::move(w.segs);
      w.runs.clear(), w.run_box.clear(), w.segs.clear();
      w.ramp = false, w.box = {};
      if (w.ri >= 0) {
        const RoadGeo& g = geos()[std::size_t(w.ri)];
        for (const auto& s : g.segs) w.ramp = w.ramp || kind_code(s.kind) == 3;
        w.runs = corridor_runs(g, pre);
        const double reach = std::min(80.0, 14 * std::max({cut, fill, 0.5})) + shoulder;
        for (std::size_t r = 0; r < w.runs.size(); ++r) {
          Box rb;
          const auto& v = w.runs[r];
          for (std::size_t k = 1; k < v.size(); ++k) {
            const auto &a = v[k - 1], &b = v[k];
            const double wide = std::max({a.hwL, a.hwR, b.hwL, b.hwR}) + reach;
            Box sb;
            sb.add(a.x, a.z, wide), sb.add(b.x, b.z, wide);
            rb.add(a.x, a.z, wide), rb.add(b.x, b.z, wide);
            Hash h;
            h.u(r).d(cut).d(fill).d(shoulder);
            for (const auto* c : {&a, &b}) h.d(c->x).d(c->z).d(c->y).d(c->wcL).d(c->wcR).d(c->hwL).d(c->hwR);
            w.segs.emplace_back(h.h, sb);
          }
          w.run_box.push_back(rb);
        }
        const auto less = [](const auto& a, const auto& b) { return a.first < b.first; };
        std::sort(w.segs.begin(), w.segs.end(), less);
        Hash hp, hy;
        hp.s(g.id).s(g.cls).u(std::uint64_t(g.n));
        for (const auto* l : {&g.s, &g.x, &g.z, &g.tx, &g.tz, &g.kappa, &g.sec}) hp.all(l->begin(), l->end());
        hp.all(g.segIdx.begin(), g.segIdx.end()).all(g.ctrl.begin(), g.ctrl.end());
        for (const auto& s : g.segs) hp.u(std::uint64_t(s.layer)).s(s.kind).u(s.oneWay);
        hy.all(g.y.begin(), g.y.end());
        w.plan = hp.h, w.height = hy.h;
        for (int i2 = 0; i2 < g.n; ++i2) {
          const auto [hl, hr] = half_widths(g, i2);
          w.box.add(g.x[std::size_t(i2)], g.z[std::size_t(i2)], std::max(hl, hr));
        }
      }
      // 한쪽에만 있는 토막의 둘레를 다시 깎는다
      std::size_t p = 0, q = 0;
      while (p < before.size() || q < w.segs.size()) {
        if (q >= w.segs.size() || (p < before.size() && before[p].first < w.segs[q].first)) carve.mark(before[p++].second);
        else if (p >= before.size() || w.segs[q].first < before[p].first) carve.mark(w.segs[q++].second);
        else ++p, ++q;
      }
    }
    roads.push_back(std::move(w));
  }
  for (std::size_t i = 0; i < old.size(); ++i) {
    if (kept[i]) continue;
    RoadWork& w = old[i];
    if (w.ri >= 0) compare_road(&old_geo[std::size_t(w.ri)], nullptr);
    for (const auto& s : w.segs) carve.mark(s.second);
    drop(w.park->u);
    sync(w.park->recs, {}, d_slot);
    drop_props(*w.props);
  }
  // 도로 번호가 밀렸으면 앞 결과가 든 번호도 옮긴다. 없어진 도로의 것은 -1 이고, 그 자리가 바뀌었으니 일감이 다시 돈다
  std::unordered_map<std::string_view, int> now;
  for (const auto& w : roads) if (w.ri >= 0) now.emplace(w.id, w.ri);
  std::vector<int> moved_to(old_geo.size(), -1);
  bool shifted = false;
  for (std::size_t i = 0; i < old_ids.size(); ++i) {
    if (const auto it = now.find(old_ids[i]); it != now.end()) moved_to[i] = it->second;
    shifted = shifted || moved_to[i] != int(i);
  }
  if (shifted) {
    auto fix = [&](int& ri) { if (ri >= 0) ri = moved_to[std::size_t(ri)]; };
    auto fix_building = [&](BuildWork& b) {
      for (auto& l : b.extra) fix(l.ri);
      b.extra_out = hash_lots(b.extra);
      for (auto& d : b.drives) fix(d.first);
      for (auto& d : b.doors) fix(d.ref.ri), fix(d.iv.ri);
    };
    fix_building(expl);
    for (auto& z : zones) {
      for (auto& a : z->a) {
        for (auto& l : a.lots) fix(l.ri);
        a.out = hash_lots(a.lots);
      }
      for (auto& b : z->b) fix_building(b);
    }
  }
  for (std::size_t i = 0; i < source_of.size(); ++i) geos()[i].src = source_of[i];
}

// ───────── 교차로 ─────────
namespace {
Box junction_box(const JunctionGeom& j) {
  Box b;
  b.add(j.x, j.z);
  for (const auto& p : j.polygon) b.add(p[0], p[1]);
  for (std::size_t i = 0; i + 2 < j.pave.size(); i += 3) b.add(j.pave[i], j.pave[i + 2]);
  for (const auto& n : j.bands)
    for (const auto* l : {&n.inner, &n.outer})
      for (const auto& p : *l) b.add(p[0], p[2]);
  for (const auto* l : {&j.crosswalks, &j.stops})
    for (const auto& q : *l)
      for (const auto& p : q) b.add(p[0], p[2]);
  if (j.island) b.add(j.island->cx, j.island->cz, j.island->r);
  return b;
}
JunctionWork junction_work(const JunctionGeom& j) {
  JunctionWork w;
  w.box = junction_box(j);
  Hash h;
  h.s(j.kind).u(std::uint64_t(j.layer)).d(j.x).d(j.z).u(j.passThrough).u(j.crosswalks.size());
  for (const auto& p : j.polygon) h.d(p[0]).d(p[1]);
  for (const auto& a : j.arms) h.s(a.roadId).u(std::uint64_t(a.dir)).d(a.sNode).d(a.trim);
  w.plan = h.h;
  h.d(j.y).d(j.dyMax).u(j.fan).all(j.pave.begin(), j.pave.end());
  for (const auto& n : j.bands)
    for (const auto* l : {&n.inner, &n.outer}) {
      h.u(l->size());
      for (const auto& p : *l) h.all(p.begin(), p.end());
    }
  for (const auto* l : {&j.crosswalks, &j.stops})
    for (const auto& q : *l)
      for (const auto& p : q) h.all(p.begin(), p.end());
  if (j.island) h.d(j.island->cx).d(j.island->cz).d(j.island->r).d(j.island->y);
  w.full = h.h;
  return w;
}
}  // namespace

void PartialBuild::Impl::resolve_junctions(Blocks& carve) {
  std::vector<JunctionWork> old = std::move(junctions);
  junctions.clear();
  std::vector<std::uint8_t> kept(old.size());
  if (plan_changed) {
    node_warn.clear();
    clusters.clear();
    for (auto& c : detect_clusters(geos(), src.nodes, src.ramps, node_warn)) if (!c.members.empty()) clusters.push_back(std::move(c));
    juncs().clear();
    with_arms.clear();
    for (std::size_t i = 0; i < clusters.size(); ++i) {
      build_arms(clusters[i], geos());
      if (clusters[i].arms.empty()) continue;
      juncs().push_back(build_junction(clusters[i], geos()));
      junctions.push_back(junction_work(juncs().back()));
      with_arms.push_back(i);
    }
    // 같은 것끼리 짝지어 소품 일감을 잇는다
    std::unordered_multimap<std::uint64_t, std::size_t> by;
    for (std::size_t i = old.size(); i-- > 0;) by.emplace(old[i].full, i);
    for (auto& w : junctions) {
      const auto [b, e] = by.equal_range(w.full);
      auto best = e;
      for (auto it = b; it != e; ++it) if (best == e || it->second < best->second) best = it;
      if (best == e) continue;
      kept[best->second] = 1;
      w.props = std::move(old[best->second].props);
      by.erase(best);
    }
  } else {
    std::vector<std::uint8_t> moved(geos().size());
    for (const auto& r : roads) if (r.ri >= 0 && r.changed) moved[std::size_t(r.ri)] = 1;
    for (std::size_t k = 0; k < with_arms.size(); ++k) {
      Cluster& c = clusters[with_arms[k]];
      if (std::none_of(c.members.begin(), c.members.end(), [&](const Member& m) { return moved[std::size_t(m.ri)]; })) {
        junctions.push_back(std::move(old[k]));
        kept[k] = 2;
        continue;
      }
      build_arms(c, geos());
      juncs()[k] = build_junction(c, geos());
      junctions.push_back(junction_work(juncs()[k]));
      if (junctions.back().full == old[k].full) kept[k] = 1;
      junctions.back().props = std::move(old[k].props);
      old[k].props = std::make_unique<PropsWork>();
    }
  }
  // 달라진 교차로의 둘레
  std::vector<std::uint64_t> fulls, plans, old_fulls, old_plans;
  for (const auto& w : junctions) fulls.push_back(w.full), plans.push_back(w.plan);
  std::vector<const JunctionWork*> before;
  for (std::size_t i = 0; i < old.size(); ++i) if (kept[i] != 2) before.push_back(&old[i]);
  auto count = [](std::vector<std::uint64_t> v) { std::sort(v.begin(), v.end()); return v; };
  for (const auto* w : before) old_fulls.push_back(w->full), old_plans.push_back(w->plan);
  fulls = count(std::move(fulls)), plans = count(std::move(plans)), old_fulls = count(std::move(old_fulls)), old_plans = count(std::move(old_plans));
  auto in = [](const std::vector<std::uint64_t>& v, std::uint64_t h) { return std::binary_search(v.begin(), v.end(), h); };
  auto touch = [&](const JunctionWork& w, bool full, bool plan) {
    if (full) carve.mark(w.box), mark_cells(w.box);
    if (plan) {
      plan_changed = true;  // 색인을 새로 만든다
      dirty->roads.mark(w.box.x0 - 20, w.box.z0 - 20, w.box.x1 + 20, w.box.z1 + 20);
    }
  };
  for (const auto* w : before) touch(*w, !in(fulls, w->full), !in(plans, w->plan));
  for (std::size_t i = 0; i < junctions.size(); ++i) {
    if (!plan_changed && i < kept.size() && kept[i] == 2) continue;
    touch(junctions[i], !in(old_fulls, junctions[i].full) && !(i < kept.size() && kept[i] == 2), !in(old_plans, junctions[i].plan) && !(i < kept.size() && kept[i] == 2));
  }
  for (std::size_t i = 0; i < old.size(); ++i)
    if (!kept[i] && old[i].props) drop_props(*old[i].props);
}

void PartialBuild::Impl::carve_ground(const Blocks& carve, Blocks& pads) {
  const auto& pre = out.base.debug.terrainPre;
  carve.windows([&](const Terrain::Window& w) {
    const Box b = box_of(carved, w);
    rebuild_window(pre, carved, w, [&](Terrain& t) {
      for (const auto& r : roads)
        for (std::size_t k = 0; r.ri >= 0 && k < r.runs.size(); ++k)
          if (r.run_box[k].hits(b)) carve_corridor(t, r.runs[k], r.cut, r.fill, r.shoulder);
      for (std::size_t k = 0; k < junctions.size(); ++k)
        if (junctions[k].box.hits(b)) raster_junction(t, juncs()[k]);
    }, [&](int i, int j) {
      pads.mark_point(i, j);
      const double x = carved.x0 + i * carved.cell, z = carved.z0 + j * carved.cell;
      dirty->ground.mark(x - carved.cell, z - carved.cell, x + carved.cell, z + carved.cell);
    });
  });
}

void PartialBuild::Impl::rebuild_context() {
  if (ctx && !plan_changed) return;
  auto next = std::make_unique<PlaceCtx>(src, geos(), juncs(), carved, opts, ctx.get());
  ctx = std::move(next);
  for (auto& r : roads) {
    Hash h;
    if (r.ri >= 0)
      if (const auto it = ctx->arms.find(r.ri); it != ctx->arms.end())
        for (const auto& a : it->second) h.u(std::uint64_t(a.dir)).d(a.sNode).d(a.trim).d(a.s0).d(a.s1).u(a.crosswalk);
    r.arms = h.h;
  }
}

// ───────── 일감 돌리기 ─────────
void PartialBuild::Impl::mark_thing(const Obstacle& o, bool heights_only) {
  std::array<double, 4> b{o.cx - o.r, o.cz - o.r, o.cx + o.r, o.cz + o.r};
  if (o.obb) b = aabb_of(*o.obb);
  if (!heights_only) dirty->things.mark(b[0], b[1], b[2], b[3]);
  dirty->heights.mark(b[0], b[1], b[2], b[3]);
}

void PartialBuild::Impl::drop(Unit& u) {
  if (!ctx) return;
  for (const auto& o : ctx->store->take(u)) if (!o.owner.empty()) mark_thing(o, false);
}

template <class F>
bool PartialBuild::Impl::run(Unit& u, std::uint64_t key, bool force, F&& body) {
  ++work.units;
  if (u.valid && !force && u.key == key && !dirty->roads.hits(u.reads.roads) && !dirty->ground.hits(u.reads.ground) && !dirty->things.hits(u.reads.things) &&
      !dirty->heights.hits(u.reads.heights))
    return false;
  ++work.ran;
  const std::vector<Obstacle> old = ctx->store->take(u);
  ctx->unit = &u;
  ctx->track = reading.get();
  body();
  ctx->track = nullptr;
  u.reads = {reading->roads.take(), reading->ground.take(), reading->things.take(), reading->heights.take()};
  u.valid = true;
  u.key = key;
  // 놓은 것이 달라진 자리. 차례가 뒤바뀐 것도 달라진 것으로 본다. 소품의 주인 이름은 아무도 읽지 않는다
  auto where = [](const Obstacle& o) {
    Hash h;
    h.s(o.kind).u(o.owner.empty());
    if (o.kind != "prop") h.s(o.owner);
    if (o.obb) h.d(o.obb->cx).d(o.obb->cz).d(o.obb->hw).d(o.obb->hd).d(o.obb->rot);
    else h.d(o.cx).d(o.cz).d(o.r);
    return h.h;
  };
  std::unordered_multimap<std::uint64_t, std::size_t> by;
  by.reserve(old.size());
  for (std::size_t i = 0; i < old.size(); ++i) by.emplace(where(old[i]), i);
  std::vector<std::uint8_t> met(old.size());
  std::size_t last = 0;
  for (const int n : u.obs) {
    const Obstacle& o = ctx->store->at(n);
    const auto [b, e] = by.equal_range(where(o));
    std::size_t best = old.size();
    for (auto it = b; it != e; ++it) if (it->second >= last && it->second < best) best = it->second;
    if (best == old.size()) { if (!o.owner.empty()) mark_thing(o, false); continue; }
    met[best] = 1;
    last = best + 1;
    if (old[best].y0 != o.y0 || old[best].y1 != o.y1) mark_thing(o, true);
  }
  for (std::size_t i = 0; i < old.size(); ++i) if (!met[i] && !old[i].owner.empty()) mark_thing(old[i], false);
  if (ctx->foreign_owner) poison = true;
  return true;
}

void PartialBuild::Impl::take_lots(LotsWork& w, ZoneRes res) {
  w.lots = std::move(res.lots);
  w.rej = std::move(res.rej);
  w.tried = res.tried;
  w.out = hash_lots(w.lots);
}

void PartialBuild::Impl::take_buildings(BuildWork& w, std::vector<PlacedBuilding>& list, const std::vector<Lot>& lots) {
  std::vector<Row> rows, parcels;
  std::set<std::string> built;
  w.doors.clear(), w.doorRej.clear(), w.spots.clear();
  for (auto& b : list) {
    if (auto d = door_ref(*ctx, b, w.doorRej)) {
      const DoorIv iv{d->ri, d->side, d->s, b.src["interior"]["door"].num("w", 0) / 2};
      w.doors.push_back({std::move(*d), iv});
    }
    built.insert(b.lot);
    w.spots.push_back({b.obb.cx, b.obb.cz, b.src.num("groundY", 0)});
    Json place = placement_json(building_placement(b)), col = building_collider(b);
    rows.push_back({id_of(b.src), std::move(place), std::move(col), std::move(b.src)});
  }
  for (const auto& l : lots) parcels.push_back({l.id, parcel_json(l, built.count(l.id) || expl_lots.count(l.id)), {}, {}});
  w.built = int(built.size());
  w.lots = int(lots.size());
  sync(w.recs, std::move(rows), d_build);
  sync(w.parcels, std::move(parcels), d_parcel);
}

void PartialBuild::Impl::take_props(PropsWork& w, PropsResult r) {
  std::vector<Row> rows;
  std::vector<StreetTree> trees;
  for (const auto& p : r.props) {
    rows.push_back({p.id, placement_json(prop_placement(p)), prop_collider(p), {}});
    if (p.kind == "tree") trees.push_back(street_tree(p));
  }
  w.rej.clear();
  for (const auto& x : r.rej) w.rej.push_back(prop_rej(x));
  auto less = [](const StreetTree& a, const StreetTree& b) { return std::tie(a.x, a.z, a.r) < std::tie(b.x, b.z, b.r); };
  std::sort(trees.begin(), trees.end(), less);
  std::vector<StreetTree> diff;
  std::set_symmetric_difference(w.trees.begin(), w.trees.end(), trees.begin(), trees.end(), std::back_inserter(diff), less);
  for (const auto& t : diff) dirty_trees->mark(t.x, t.z, t.x, t.z);
  w.trees = std::move(trees);
  sync(w.recs, std::move(rows), d_prop);
}
void PartialBuild::Impl::drop_props(PropsWork& w) {
  drop(w.u);
  if (dirty_trees) take_props(w, {});
}

std::vector<Row> PartialBuild::Impl::tree_rows(const std::vector<Placement>& t) {
  std::vector<Row> rows;
  rows.reserve(t.size());
  for (const auto& p : t) rows.push_back({p.id, placement_json(p), tree_collider(p), {}});
  return rows;
}

void PartialBuild::Impl::place() {
  // 차례를 먼저 다 매긴다. 남은 일감끼리의 차례는 그대로라 장애물 색인의 줄이 흐트러지지 않는다
  std::uint32_t ord = 0;
  auto number = [&](Unit& u) { u.ord = ++ord; };
  number(expl.u);
  for (int k = 0; k < 3; ++k)
    for (auto& z : zones) if (z->lots) number(z->a[k].u), number(z->b[k].u);
  for (auto& z : zones) if (!z->lots) number(z->b[0].u);
  for (auto& r : roads) if (r.ri >= 0) number(r.park->u);
  number(anchors.u);
  for (auto& j : junctions) number(j.props->u);
  for (auto& r : roads) if (r.ri >= 0) number(r.props->u);
  for (auto& z : zones) if (z->lots) number(z->green.u);
  number(edge.u);

  run(expl.u, 0, false, [&] {
    ExplicitRes e = place_explicit(*ctx);
    expl_lots.clear();
    for (const auto& b : e.buildings) expl_lots.insert(b.lot);
    expl.rej = std::move(e.rej), expl.warns = std::move(e.warns), expl.pads = std::move(e.pads);
    take_buildings(expl, e.buildings, {});
  });

  // ── 구역 ──
  std::unordered_map<std::string_view, std::uint64_t> plan_of;
  for (const auto& r : roads) if (r.ri >= 0) plan_of.emplace(r.id, r.plan);
  auto parcels_key = [&](const ZoneWork& z) {
    Hash h;
    for (const auto& p : src.parcels) {
      if (z.lots && !(p.zone && *p.zone == z.zone.id)) continue;
      const auto it = plan_of.find(p.road);
      h.u(it == plan_of.end() ? 0 : it->second);
    }
    return h.h;
  };
  auto buildings = [&](ZoneWork& z, int k, const char* phase) {
    BuildWork& w = z.b[k];
    const std::uint64_t key = Hash().u(z.a[k].out).u(k == 0 ? parcels_key(z) : 0).h;
    run(w.u, key, false, [&] {
      ZoneRes res;
      res.zone = z.zone;
      res.lots = z.a[k].lots;
      zone_buildings(*ctx, res, axes, style_over, phase);
      w.extra.assign(res.lots.begin() + std::ptrdiff_t(z.a[k].lots.size()), res.lots.end());
      w.extra_out = hash_lots(w.extra);
      w.rej = std::move(res.rej), w.pads = std::move(res.pads), w.drives = std::move(res.drives);
      take_buildings(w, res.buildings, res.lots);
      std::vector<Row> rows;
      for (auto& s : res.slots) { std::string id = id_of(s); rows.push_back({std::move(id), std::move(s), {}, {}}); }
      sync(w.slots, std::move(rows), d_slot);
    });
  };
  for (int k = 0; k < 3; ++k)
    for (auto& z : zones) {
      if (!z->lots) continue;
      LotsWork& a = z->a[k];
      run(a.u, k == 1 ? Hash().u(z->a[0].out).u(z->b[0].extra_out).h : 0, false, [&] {
        ZoneRes res;
        res.zone = z->zone;
        std::vector<Lot> prev;
        if (k == 1) prev = z->a[0].lots, prev.insert(prev.end(), z->b[0].extra.begin(), z->b[0].extra.end());
        zone_lots(*ctx, res, kPhases[k], &prev);
        take_lots(a, std::move(res));
      });
      buildings(*z, k, kPhases[k]);
    }
  for (auto& z : zones) if (!z->lots) buildings(*z, 0, "all");

  // ── 길가 ──
  drives.assign(geos().size(), {});
  doors.assign(geos().size(), {});
  std::unordered_map<std::string_view, int> ri_of;
  for (const auto& r : roads) if (r.ri >= 0) ri_of.emplace(r.id, r.ri);
  auto on_roads = [&](const BuildWork& b) {
    for (const auto& [ri, iv] : b.drives) if (ri < 0) poison = true; else drives[std::size_t(ri)].push_back(iv);
    for (const auto& d : b.doors) if (d.iv.ri < 0) poison = true; else doors[std::size_t(d.iv.ri)].push_back(&d.iv);
  };
  on_roads(expl);
  for (const auto& z : zones) for (const auto& b : z->b) on_roads(b);
  std::vector<std::uint64_t> drive_key;
  for (const auto& l : drives) {
    Hash h;
    for (const auto& d : l) h.d(d.s0).d(d.s1).s(d.side);
    drive_key.push_back(h.h);
  }
  auto slot_rows = [](std::vector<Json> v) {
    std::vector<Row> rows;
    for (auto& s : v) { std::string id = id_of(s); rows.push_back({std::move(id), std::move(s), {}, {}}); }
    return rows;
  };
  for (auto& r : roads)
    if (r.ri >= 0) {
      const auto ri = std::size_t(r.ri);
      run(r.park->u, Hash().u(r.plan).u(r.arms).u(drive_key[ri]).h, false, [&] { sync(r.park->recs, slot_rows(street_parking(*ctx, r.ri, drives[ri])), d_slot); });
    }
  run(anchors.u, 0, false, [&] {
    std::vector<Json> all;
    for (const auto& a : src.anchors)
      if (a.kind == "stadium") for (auto& s : anchor_parking(*ctx, a)) all.push_back(std::move(s));
    sync(anchors.recs, slot_rows(std::move(all)), d_slot);
  });
  for (std::size_t k = 0; k < junctions.size(); ++k) {
    const JunctionGeom& j = juncs()[k];
    Hash h;
    h.s(j.id).u(junctions[k].full);
    for (const auto& a : j.arms) {
      const auto it = ri_of.find(a.roadId);
      if (it == ri_of.end()) { h.u(0); continue; }
      const RoadGeo& g = geos()[std::size_t(it->second)];
      h.s(g.cls).d(g.length);
      for (const double t : {0.0, 8.0, a.trim + 4.4, a.trim + 2.0}) {
        const auto p = point_at(g, a.sNode + a.dir * t);
        h.d(p.x).d(p.y).d(p.z).d(p.tx).d(p.tz).all(p.sec.begin(), p.sec.end());
      }
    }
    run(junctions[k].props->u, h.h, false, [&] { take_props(*junctions[k].props, junction_props(*ctx, j, axes)); });
  }
  for (auto& r : roads)
    if (r.ri >= 0) {
      const auto ri = std::size_t(r.ri);
      Hash h;
      h.u(r.plan).u(r.height).u(r.arms).u(drive_key[ri]);
      for (const auto* d : doors[ri]) h.s(d->side).d(d->s).d(d->half);
      run(r.props->u, h.h, false, [&] { take_props(*r.props, road_props(*ctx, r.ri, rules, doors[ri], drives[ri], axes)); });
    }

  // ── 나무. 온 도시 상한에 닿은 구역은 앞 구역들의 수가 달라지면 다시 심는다 ──
  const std::size_t cap = opts.maxTrees ? std::size_t(*opts.maxTrees) : 80000;
  auto same_room = [&](std::size_t was, std::size_t now, std::size_t n) { return was == now || (was + n < cap && now + n < cap) || (was >= cap && now >= cap); };
  std::vector<StreetTree> street;
  bool gathered = false;
  zone_trees = 0;
  for (auto& z : zones) {
    if (!z->lots) continue;
    GreenWork& g = z->green;
    const Box& b = z->box;
    const bool shade = dirty_trees->hits(b.x0 - kStreetTreeReach, b.z0 - kStreetTreeReach, b.x1 + kStreetTreeReach, b.z1 + kStreetTreeReach);
    run(g.u, 0, shade || !same_room(g.before, zone_trees, g.recs.size()), [&] {
      if (!gathered) {
        gathered = true;
        for (const auto& j : junctions) street.insert(street.end(), j.props->trees.begin(), j.props->trees.end());
        for (const auto& r : roads) if (r.ri >= 0) street.insert(street.end(), r.props->trees.begin(), r.props->trees.end());
      }
      GreenOut o;
      green_zone(*ctx, z->zone, src.zones, street, axes, zone_trees, o, &g.avail, dirty.get());
      sync(g.recs, tree_rows(o.trees), d_tree);
      g.report = o.report.empty() ? std::nullopt : std::optional<GreenReport>(o.report[0]);
      g.before = zone_trees;
    });
    if (g.before != zone_trees && g.recs.empty()) g.before = zone_trees;
    zone_trees += g.recs.size();
  }
  run(edge.u, 0, !same_room(edge.before, zone_trees, edge.recs.size()), [&] {
    sync(edge.recs, tree_rows(edge_forest(*ctx, src.zones, axes, js::max(0, double(cap) - double(zone_trees)))), d_tree);
    edge.before = zone_trees;
  });
}

// ───────── 대지 ─────────
void PartialBuild::Impl::level_pads(Blocks& changed) {
  auto& pads = out.base.debug.pads;
  std::vector<PadRec> next = expl.pads;
  for (const auto& z : zones)
    for (const auto& b : z->b) next.insert(next.end(), b.pads.begin(), b.pads.end());
  std::unordered_map<std::string_view, const PadRec*> old;
  for (const auto& p : pads) old.emplace(p.id, &p);
  auto box = [](const PadRec& p) {
    const auto b = aabb_of({p.cx, p.cz, p.hw, p.hd, p.rot});
    return Box{b[0] - 30, b[1] - 30, b[2] + 30, b[3] + 30};
  };
  for (const auto& p : next) {
    const auto it = old.find(p.id);
    if (it != old.end()) {
      const PadRec& q = *it->second;
      const bool same = q.cx == p.cx && q.cz == p.cz && q.hw == p.hw && q.hd == p.hd && q.rot == p.rot && q.y == p.y;
      if (!same) changed.mark(box(q));
      old.erase(it);
      if (same) continue;
    }
    changed.mark(box(p));
  }
  for (const auto& [id, p] : old) changed.mark(box(*p));
  pads = std::move(next);
  std::vector<std::pair<Box, const PadRec*>> list;
  for (const auto& p : pads) list.emplace_back(box(p), &p);
  Terrain& final = out.base.debug.terrainFinal;
  const double r = final.cell * 2.01;  // 법선은 옆 점까지, 삼각형은 그 옆까지 닿는다
  std::vector<PadRec> near;
  changed.windows([&](const Terrain::Window& w) {
    const Box b = box_of(final, w);
    near.clear();
    for (const auto& [pb, p] : list) if (pb.hits(b)) near.push_back(*p);
    rebuild_window(carved, final, w, [&](Terrain& t) { apply_pads(t, near); }, [&](int i, int j) {
      ground_changed = true;
      Box v;
      v.add(final.x0 + i * final.cell, final.z0 + j * final.cell, r);
      mark_cells(v);
    });
  });
}

// ───────── 조립 ─────────
void PartialBuild::Impl::apply_rows(Json::Array& list, Json::Array* second, Json::Array* third, std::vector<ColInfo>* info, std::size_t begin, std::size_t& count, Delta& d) {
  auto touch = [&](const ColInfo& c) {
    if (c.kind == 0) blocks_changed = true;
    mark_cells({c.x0, c.z0, c.x1, c.z1});
  };
  std::sort(d.gone.begin(), d.gone.end());
  std::stable_sort(d.fresh.begin(), d.fresh.end(), [](const Row& a, const Row& b) { return a.id < b.id; });
  const std::size_t end = begin + count;
  std::vector<std::size_t> del;
  std::vector<std::pair<std::size_t, Json>> in1, in2, in3;
  std::vector<std::pair<std::size_t, ColInfo>> in4;
  auto find = [&](const std::string& id) {
    return std::size_t(std::lower_bound(list.begin() + std::ptrdiff_t(begin), list.begin() + std::ptrdiff_t(end), id,
                                        [](const Json& a, const std::string& b) { return id_of(a) < b; }) - list.begin());
  };
  std::size_t g = 0;
  const std::string* last = nullptr;
  auto remove_until = [&](const std::string* id) {
    for (; g < d.gone.size() && (!id || d.gone[g] < *id); ++g) {
      const std::size_t at = find(d.gone[g]);
      if (at >= end || id_of(list[at]) != d.gone[g]) { poison = true; continue; }
      if (info) touch((*info)[at]);
      del.push_back(at);
    }
  };
  for (auto& r : d.fresh) {
    remove_until(&r.id);
    if (last && *last == r.id) poison = true;  // 같은 id 둘: 줄 세우는 차례를 이을 수 없다
    last = &r.id;
    const std::size_t at = find(r.id);
    const bool there = at < end && id_of(list[at]) == r.id;
    std::optional<ColInfo> ci;
    if (info) ci = col_info(r.b), touch(*ci);
    if (there && g < d.gone.size() && d.gone[g] == r.id) {  // 제자리에서 바꾼다
      ++g;
      if (info) touch((*info)[at]), (*info)[at] = *ci;
      list[at] = std::move(r.a);
      if (second) (*second)[at] = std::move(r.b);
      if (third) (*third)[at] = std::move(r.c);
      continue;
    }
    if (there) poison = true;
    in1.emplace_back(at, std::move(r.a));
    if (second) in2.emplace_back(at, std::move(r.b));
    if (third) in3.emplace_back(at, std::move(r.c));
    if (info) in4.emplace_back(at, *ci);
  }
  remove_until(nullptr);
  count = count + in1.size() - del.size();
  splice(list, del, std::move(in1));
  if (second) splice(*second, del, std::move(in2));
  if (third) splice(*third, del, std::move(in3));
  if (info) splice(*info, del, std::move(in4));
  d = {};
}

void PartialBuild::Impl::assemble() {
  Json& c = out.base.compiled;
  if (!c.is_obj()) {  // 열쇠의 차례를 통째 생성과 맞춘다
    c = Json::object();
    for (const char* k : {"header", "bounds", "terrain", "roads", "junctions", "rejected"}) c.set(k, Json());
    for (const char* k : {"placements", "colliders"}) c.set(k, Json::array());
    c.set("graph", Json());
    for (const char* k : {"parking", "buildings", "parcels"}) c.set(k, Json::array());
    c.set("bounds", compiled_bounds(src));
  }
  auto list = [&](const char* k) -> Json::Array& { return slot(c, k).arr(); };
  auto &places = list("placements"), &colliders = list("colliders");
  apply_rows(places, &colliders, &list("buildings"), &cols, 0, n_build, d_build);
  apply_rows(places, &colliders, nullptr, &cols, n_build, n_prop, d_prop);
  std::size_t n = places.size() - n_build - n_prop;
  apply_rows(places, &colliders, nullptr, &cols, n_build + n_prop, n, d_tree);
  n = list("parking").size();
  apply_rows(list("parking"), nullptr, nullptr, nullptr, 0, n, d_slot);
  n = list("parcels").size();
  apply_rows(list("parcels"), nullptr, nullptr, nullptr, 0, n, d_parcel);

  // 거른 것·경고·수
  auto& rejected = out.base.rejected;
  auto& warnings = out.base.warnings;
  rejected.clear(), warnings.clear();
  auto add = [](std::vector<Rej>& to, const std::vector<Rej>& v) { to.insert(to.end(), v.begin(), v.end()); };
  double len = 0;
  for (const auto& r : roads) add(rejected, r.rejected), add(warnings, r.warnings);
  for (const auto& g : geos()) len += g.length;
  add(warnings, node_warn);
  for (const auto& j : juncs()) for (const auto& w : j.warnings) warnings.push_back({j.id, "junction-warning", w});
  for (const auto& e : src.edits)
    if (e.kind == "corridor" && std::none_of(roads.begin(), roads.end(), [&](const RoadWork& r) { return r.ri >= 0 && r.id == e.roadId; }))
      rejected.push_back({e.id, "corridor-road-missing", "회랑 편집이 가리키는 도로 " + e.roadId + " 가 없거나 거부되었다"});
  auto& st = out.base.stats;
  st.roadsIn = double(src.roads.size()), st.roadsOut = double(geos().size()), st.roadsRejected = st.roadsIn - st.roadsOut;
  st.roadLengthM = js::round(len);
  st.junctions = double(juncs().size());

  auto& ps = out.place;
  const GraphStats before = ps.graph;
  ps = {};
  ps.graph = before;
  double dev = 0;
  auto count = [&](const BuildWork& b) {
    ps.lotsAccepted += b.lots, ps.lotsBuilt += b.built;
    for (const auto& s : b.spots) dev = js::max(dev, std::fabs(sample_bilinear(out.base.debug.terrainFinal, s.x, s.z) - s.y));
  };
  count(expl);
  for (const auto& z : zones) {
    for (const auto& a : z->a) ps.lotsTried += a.tried;
    for (const auto& b : z->b) count(b);
  }
  auto props = [&](const PropsWork& w) { ps.treesStreet += int(w.trees.size()), ps.propRejected += int(w.rej.size()); };
  for (const auto& j : junctions) props(*j.props);
  for (const auto& r : roads) if (r.ri >= 0) props(*r.props);
  ps.buildings = int(n_build), ps.props = int(n_prop), ps.treesZone = int(zone_trees), ps.treesEdge = int(edge.recs.size());
  ps.parking = int(list("parking").size()), ps.colliders = int(colliders.size());
  ps.padDevMax = rnd(dev);
}

// ───────── 도로 띠와 칸 ─────────
void PartialBuild::Impl::update_pieces() {
  std::vector<const Cluster*> arms;
  for (const std::size_t i : with_arms) arms.push_back(&clusters[i]);
  piece_list = road_pieces(geos(), arms);
  std::unordered_map<std::uint64_t, std::size_t> by;
  for (std::size_t i = 0; i < pieces.size(); ++i) by.emplace(pieces[i].where, i);
  std::vector<std::uint8_t> same(pieces.size()), changed(geos().size());
  for (const auto& r : roads) if (r.ri >= 0) changed[std::size_t(r.ri)] = r.changed;
  std::vector<PieceWork> next;
  next.reserve(piece_list.size());
  for (const auto& pc : piece_list) {
    const RoadGeo& g = geos()[std::size_t(pc.ri)];
    PieceWork w;
    w.where = Hash().s(g.id).d(pc.sa).d(pc.sb).u(pc.capA).u(pc.capB).h;
    const auto it = by.find(w.where);
    if (it != by.end() && !changed[std::size_t(pc.ri)] && !pieces[it->second].deck) {
      same[it->second] = 1;
      next.push_back(std::move(pieces[it->second]));
      continue;
    }
    const int a = locate(g, pc.sa).i, b = std::min(g.n - 1, locate(g, pc.sb).i + 1);
    Hash h;
    h.u(w.where);
    const auto range = [&](const std::vector<double>& v, std::ptrdiff_t k) { h.all(v.begin() + a * k, v.begin() + (b + 1) * k); };
    for (const auto* v : {&g.s, &g.x, &g.y, &g.z, &g.tx, &g.tz, &g.kappa}) range(*v, 1);
    range(g.sec, sec::kN);
    for (const int c : g.ctrl) if (c > a && c < b) h.u(std::uint64_t(c - a));
    auto ground = [&](double x, double z) { h.d(sample_bilinear(carved, x, z)); };
    for (int i = a; i <= b; ++i) {
      const auto k = std::size_t(i);
      const SegGeo& s = g.segs[g.segIdx[k]];
      h.u(g.segIdx[k]).u(std::uint64_t(s.layer)).s(s.kind);
      if (const int kind = kind_code(s.kind); kind == 1 || kind == 3) w.deck = true, ground(g.x[k], g.z[k]);
      const auto [hl, hr] = half_widths(g, i);
      Box r;
      r.add(g.x[k], g.z[k], std::max(hl, hr) + kPieceReach);
      add_cells(w.cells, r);
    }
    if (w.deck)
      for (const double s : {pc.sa, pc.sb}) { const auto p = point_at(g, s); ground(p.x, p.z); }
    w.hash = h.h;
    if (it != by.end() && pieces[it->second].hash == w.hash) same[it->second] = 1;
    else dirty_cells.insert(w.cells.begin(), w.cells.end());
    next.push_back(std::move(w));
  }
  for (std::size_t i = 0; i < pieces.size(); ++i) if (!same[i]) dirty_cells.insert(pieces[i].cells.begin(), pieces[i].cells.end());
  pieces = std::move(next);
}

void PartialBuild::Impl::rebuild_cells(CellDiff& diff) {
  diff = {};
  const Terrain& t = out.base.debug.terrainFinal;
  const auto& d = out.base.debug;
  const auto& colliders = out.base.compiled["colliders"].arr();
  work.cells = int(dirty_cells.size());
  // 16×16 칸씩 묶어 만든다. 처음 만들 때도 온 도시 도로 띠를 한꺼번에 들지 않는다
  std::map<CellKey, std::vector<CellKey>> groups;
  for (const auto& k : dirty_cells) groups[{k.first >> 4, k.second >> 4}].push_back(k);
  PreviewMesh m;
  for (const auto& [group, list] : groups) {
    std::unordered_map<std::int64_t, int> index;
    const auto code = [](CellKey k) { return (std::int64_t(k.first) << 32) ^ std::uint32_t(k.second); };
    std::set<std::pair<int, int>> wanted;
    Box around;
    for (std::size_t i = 0; i < list.size(); ++i) {
      index.emplace(code(list[i]), int(i));
      around.add((list[i].first + 0.5) * kCell, (list[i].second + 0.5) * kCell, kCell / 2);
      for (int x = -1; x <= 1; ++x)
        for (int z = -1; z <= 1; ++z) wanted.insert({list[i].first + x, list[i].second + z});  // 가장자리 부스러기는 옆 조각의 것일 수 있다
    }
    // 이 칸들에 닿는 것 (차례는 온 목록과 같다)
    std::vector<std::vector<std::uint32_t>> things(list.size()), plants(list.size());
    auto put = [&](std::vector<std::vector<std::uint32_t>>& to, std::uint32_t n, const Box& b) {
      if (!b.hits(around)) return;
      for (int x = int(std::floor(b.x0 / kCell)); x <= int(std::floor(b.x1 / kCell)); ++x)
        for (int z = int(std::floor(b.z0 / kCell)); z <= int(std::floor(b.z1 / kCell)); ++z)
          if (const auto it = index.find(code({x, z})); it != index.end()) to[std::size_t(it->second)].push_back(n);
    };
    for (std::size_t i = 0; i < cols.size(); ++i) put(things, std::uint32_t(i), {cols[i].x0, cols[i].z0, cols[i].x1, cols[i].z1});
    for (std::size_t i = 0; i < foliage.items.size(); ++i) {
      Box b;
      b.add(foliage.items[i].x, foliage.items[i].z, 4);
      put(plants, std::uint32_t(i), b);
    }
    // 도로 띠
    std::vector<std::vector<PreviewVertex>> bands(list.size());
    {
      MeshSet set(kCell, true, 1e18);
      set.only = &wanted;
      RibbonCtx rc{set, carved, kDefaultThin};
      auto need = [&](const std::vector<CellKey>& c) { return std::any_of(c.begin(), c.end(), [&](const CellKey& k) { return wanted.count(k) > 0; }); };
      for (std::size_t i = 0; i < pieces.size(); ++i) if (need(pieces[i].cells)) emit_piece(rc, geos()[std::size_t(piece_list[i].ri)], piece_list[i]);
      const Box wide{around.x0 - kCell, around.z0 - kCell, around.x1 + kCell, around.z1 + kCell};
      for (std::size_t i = 0; i < junctions.size(); ++i) if (junctions[i].box.hits(wide)) emit_junction(rc, juncs()[i]);
      for (const auto& k : list) chunks.erase(k);
      for (const auto& v : set.views()) {
        const CellKey key{int(v.cx), int(v.cz)};
        if (index.count(code(key))) {
          auto& s = chunks[key];
          s.vertices += double(v.pos.size() / 3), s.triangles += double(v.idx.size() / 3), s.buckets += 1;
          s.by[v.surface] += double(v.pos.size() / 3);
        }
        m.triangles.clear();
        parts::add_ribbon(m, v.surface, v.pos, v.idx);
        for (std::size_t i = 0; i + 2 < m.triangles.size(); i += 3)
          if (const auto it = index.find(code(cell_of(&m.triangles[i]))); it != index.end()) {
            auto& to = bands[std::size_t(it->second)];
            to.insert(to.end(), &m.triangles[i], &m.triangles[i] + 3);
          }
      }
    }
    for (std::size_t n = 0; n < list.size(); ++n) {
      const CellKey k = list[n];
      m.triangles.clear();
      const double x0 = k.first * kCell, z0 = k.second * kCell;
      auto idx = [&](double v, double o) { return std::size_t(std::max(0.0, std::floor((v - o) / t.cell))); };
      if (x0 + kCell > t.x0 && z0 + kCell > t.z0)
        parts::add_terrain(m, t, layers, d.base_lo, d.base_hi, {idx(x0 - t.cell, t.x0), idx(z0 - t.cell, t.z0), idx(x0 + kCell, t.x0) + 2, idx(z0 + kCell, t.z0) + 2});
      m.triangles.insert(m.triangles.end(), bands[n].begin(), bands[n].end());
      std::vector<PreviewVertex>().swap(bands[n]);
      for (const auto i : things[n]) parts::add_collider(m, colliders[i]);
      if (!plants[n].empty()) {
        Foliage f;
        for (const auto i : plants[n]) f.items.push_back(foliage.items[i]);
        parts::add_foliage(m, f);
      }
      std::size_t count = 0;
      for (std::size_t i = 0; i + 2 < m.triangles.size(); i += 3) count += cell_of(&m.triangles[i]) == k;
      PreviewCell cell;
      cell.triangles.reserve(count * 3);
      for (std::size_t i = 0; i + 2 < m.triangles.size(); i += 3)
        if (cell_of(&m.triangles[i]) == k) cell.triangles.insert(cell.triangles.end(), &m.triangles[i], &m.triangles[i] + 3);
      const auto it = cells.find(k);
      if (cell.triangles.empty()) {
        if (it != cells.end()) diff.removed.push_back(k), cells.erase(it);
        continue;
      }
      cell.hash = parts::hash_cell(cell.triangles);
      if (it == cells.end()) diff.changed.push_back(k), cells.emplace(k, std::move(cell));
      else if (it->second.hash != cell.hash) diff.changed.push_back(k), it->second = std::move(cell);
    }
  }
  std::sort(diff.changed.begin(), diff.changed.end());
  std::sort(diff.removed.begin(), diff.removed.end());
  diff.total = cells.size();

  auto& st = out.base.stats;
  st.ribbonVertices = st.ribbonTriangles = st.ribbonChunks = 0;
  st.verticesBySurface.clear();
  for (const auto& [k, s] : chunks) {
    st.ribbonVertices += s.vertices, st.ribbonTriangles += s.triangles, st.ribbonChunks += s.buckets;
    for (const auto& [name, v] : s.by) st.verticesBySurface[name] += v;
  }
  if (st.ribbonVertices > BuildOptions{}.maxVertices) poison = true;  // 통째 생성은 여기서 띠를 자른다
  mesh = PreviewMesh{};
  if (t.cols >= 2 && t.rows >= 2) mesh.min_x = t.x0, mesh.min_z = t.z0, mesh.max_x = t.x0 + double(t.cols - 1) * t.cell, mesh.max_z = t.z0 + double(t.rows - 1) * t.cell;
  mesh.ribbon_triangles = int(st.ribbonTriangles);
  for (const auto& c : cols) ++(c.kind == 0 ? mesh.buildings : c.kind == 1 ? mesh.props : mesh.trees);
  mesh.grass = int(foliage.grass), mesh.painted_trees = int(foliage.trees), mesh.foliage_capped = foliage.capped;
}

// ───────── 한 번 ─────────
bool PartialBuild::Impl::update(const Json& city, CellDiff& diff) {
  CitySource next = read_source(city, false);
  completed = false;
  graph.reset();
  diff = {};
  poison = false;
  work = {};
  dirty_cells.clear();
  plan_changed = !have, blocks_changed = false, ground_changed = false;
  auto& debug = out.base.debug;
  if (!have) {
    base = terrain_from_source(next, nullptr);
    if (!base.h.empty()) {
      const auto [lo, hi] = std::minmax_element(base.h.begin(), base.h.end());
      debug.base_lo = *lo, debug.base_hi = *hi;
    }
    Box b;
    for (const auto& p : next.bounds) b.add(p[0], p[1]);
    if (b.empty()) return false;
    grid = TileGrid::over(b.x0, b.z0, b.x1, b.z1);
    reading = std::make_unique<ReadTrack>(grid);
    axes = sight_axes_of(next, opts.sightAxes);
    style_over = style_overrides(next);
    for (const auto& z : next.zones) {
      auto w = std::make_unique<ZoneWork>();
      w->zone = z;
      for (const auto& p : z.poly) w->box.add(p[0], p[1]);
      if (w->box.empty()) return false;
      zones.push_back(std::move(w));
    }
    if (auto free = free_zone(next)) {
      zones.push_back(std::make_unique<ZoneWork>());
      zones.back()->zone = std::move(*free);
      zones.back()->lots = false;
    }
    for (const auto& [k, c] : cells) dirty_cells.insert(k);
  }
  dirty = std::make_unique<ReadTrack>(grid);
  dirty_trees = std::make_unique<TileMap>(grid);
  TileMap moved(grid);
  Blocks carve(base), pads(base);
  resolve_ground(next, carve, moved);
  resolve_roads(next, carve, moved);
  const Json old_paint = src.json["terrain"]["paint"], old_foliage = src.json["terrain"]["foliage"];
  // 배열의 자리(heap)는 옮겨도 그대로라 RoadGeo::src 가 계속 맞는다
  src = std::move(next);
  resolve_junctions(carve);
  if (!have) {
    carved = debug.terrainPre;
    debug.terrainFinal = carved;
    std::fill(carve.on.begin(), carve.on.end(), std::uint8_t(1));
    std::fill(pads.on.begin(), pads.on.end(), std::uint8_t(1));
    Box all;
    all.add(base.x0, base.z0), all.add(base.x0 + (base.cols - 1) * base.cell, base.z0 + (base.rows - 1) * base.cell);
    mark_cells(all);
  }
  carve_ground(carve, pads);
  rebuild_context();
  if (!have) rules = rules_by_prio(rules_of(*ctx));
  place();
  level_pads(pads);
  assemble();
  if (poison) return false;
  update_pieces();

  const Json& paint = src.json["terrain"]["paint"];
  if (!have || !(paint == old_paint)) {
    auto now = paint.is_arr() ? layer_weights(debug.terrainFinal, paint) : std::vector<std::array<float, 3>>{};
    const std::size_t n = std::max(now.size(), layers.size());
    const std::array<float, 3> none{0, 0, 0};
    for (std::size_t k = 0; k < n && have; ++k) {
      if ((k < now.size() ? now[k] : none) == (k < layers.size() ? layers[k] : none)) continue;
      Box v;
      v.add(base.x0 + double(k % std::size_t(base.cols)) * base.cell, base.z0 + double(k / std::size_t(base.cols)) * base.cell, base.cell * 1.01);
      mark_cells(v);
    }
    layers = std::move(now);
  }
  const Json& fol = src.json["terrain"]["foliage"];
  if (!have || !(fol == old_foliage) || (!items(fol).empty() && (blocks_changed || ground_changed))) {
    Foliage now;
    if (fol.is_arr()) now = scatter_foliage(debug.terrainFinal, fol, out.base.compiled["colliders"]);
    // 한쪽에만 있는 것의 칸
    std::unordered_map<std::uint64_t, int> seen;
    auto key = [](const FoliageItem& f) { return Hash().d(f.x).d(f.y).d(f.z).d(f.scale).d(f.yaw).u(f.tree).h; };
    for (const auto& f : foliage.items) ++seen[key(f)];
    auto mark = [&](const FoliageItem& f) { Box b; b.add(f.x, f.z, 4); mark_cells(b); };
    for (const auto& f : now.items) if (const auto it = seen.find(key(f)); it != seen.end() && it->second > 0) --it->second; else mark(f);
    for (const auto& f : foliage.items) if (auto& c = seen[key(f)]; c > 0) --c, mark(f);
    foliage = std::move(now);
  }
  rebuild_cells(diff);
  if (poison) return false;
  have = true;
  return true;
}

const std::vector<Rej>& PartialBuild::Impl::rejects() {
  if (graph || !have) return out.rejected;
  std::vector<DoorRef> refs;
  std::vector<Rej> all = out.base.rejected;
  auto add = [&](const std::vector<Rej>& v) { all.insert(all.end(), v.begin(), v.end()); };
  for (const auto& d : expl.doors) refs.push_back(d.ref);
  for (const auto& z : zones) {
    for (int k = 0; k < 3; ++k) add(z->a[k].rej), add(z->b[k].rej);
    for (const auto& b : z->b) for (const auto& d : b.doors) refs.push_back(d.ref);
  }
  add(expl.rej);
  add(expl.doorRej);
  for (const auto& z : zones) for (const auto& b : z->b) add(b.doorRej);
  for (const auto& w : expl.warns) all.push_back(warn_rej(w));
  for (const auto& j : junctions) add(j.props->rej);
  for (const auto& r : roads) if (r.ri >= 0) add(r.props->rej);
  ctx->unit = &edge.u;  // 모든 일감의 장애물이 보인다
  graph = std::make_unique<GraphOut>(build_graph(*ctx, refs));
  add(graph->rej);
  for (const auto& z : zones) if (z->green.report) if (auto w = green_rej(*z->green.report)) all.push_back(std::move(*w));
  out.rejected = std::move(all);
  out.place.graph = graph->stats;
  return out.rejected;
}

void PartialBuild::Impl::complete() {
  if (completed || !have) return;
  completed = true;
  Json& c = out.base.compiled;
  c.set("header", compiled_header(src, kCell));
  c.set("terrain", encode_terrain_compiled(out.base.debug.terrainFinal, true));
  Json rs = Json::array(), js = Json::array();
  for (const auto& g : geos()) rs.push(to_compiled_road(g, kDefaultThin));
  for (const auto& j : juncs()) js.push(junction_json(j));
  c.set("roads", std::move(rs));
  c.set("junctions", std::move(js));
  c.set("rejected", rej_json(rejects()));
  c.set("graph", graph_json(*graph));
}

// ───────── 바깥 ─────────
PartialBuild::PartialBuild(CitySource& source, CityBuildResult& out, PreviewMesh& mesh, std::map<CellKey, PreviewCell>& cells)
    : p_(std::make_unique<Impl>(source, out, mesh, cells)) {}
PartialBuild::~PartialBuild() = default;
bool PartialBuild::supports(const Json& city) { return !city["facilities"]["port"].is_obj(); }
bool PartialBuild::can_continue(const Json& city) const {
  if (!p_->have) return false;
  const Json& was = p_->src.json;
  if (!same_except(was, city, {"roads", "terrain", "cityRevision"}) || !same_except(was["terrain"], city["terrain"], {"edits", "paint", "foliage"})) return false;
  // 남은 도로의 차례
  std::unordered_map<std::string, std::size_t> at;
  for (const auto& r : items(was["roads"])) at.emplace(r.str("id"), at.size());
  std::size_t last = 0;
  for (const auto& r : items(city["roads"])) {
    const auto it = at.find(r.str("id"));
    if (it == at.end()) continue;
    if (it->second < last) return false;
    last = it->second;
  }
  return true;
}
bool PartialBuild::update(const Json& city, CellDiff& diff) { return p_->update(city, diff); }
const std::vector<Rej>& PartialBuild::rejects() { return p_->rejects(); }
void PartialBuild::complete() { p_->complete(); }
PartialBuild::Work PartialBuild::last_work() const { return p_->work; }

}  // namespace prism::city
