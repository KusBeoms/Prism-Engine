// city/gen/graph.ts + graph-stitch.ts 이식: 보도·횡단·교차로 띠·문 노드(보행) + 방향 차로·회전·회전교차로(차량) + 끊긴 성분 잇기.
#include <algorithm>
#include <climits>
#include <cstdint>
#include <set>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

#include "prism/city/placement.hpp"

namespace prism::city {
namespace {
constexpr double kSnap = 0.35, kStepPed = 10, kStepCar = 12, kCrossOff = 2.0, kWalkMin = 1.0;

struct G {
  std::vector<GNode> nodes;
  std::vector<GEdge> edges;
  // 0.5 m 칸 → 그 칸의 마지막 노드. 같은 칸의 앞 노드는 before 로 잇는다
  struct Mix { std::size_t operator()(std::uint64_t h) const { h *= 0x9E3779B97F4A7C15ull; return static_cast<std::size_t>(h ^ (h >> 32)); } };
  std::unordered_map<std::uint64_t, int, Mix> cell;
  std::vector<int> before;
  static std::uint64_t place(long long x, long long z, int layer) {
    return (static_cast<std::uint64_t>(x) & 0xFFFFFFF) << 36 | (static_cast<std::uint64_t>(z) & 0xFFFFFFF) << 8 | (static_cast<std::uint64_t>(layer) & 0xFF);
  }
  int node(double x, double y, double z, int layer, const std::string& door = "") {
    const auto cx = static_cast<long long>(std::floor(x / 0.5)), cz = static_cast<long long>(std::floor(z / 0.5));
    // 옆 칸은 kSnap 안에 들 수 있을 때만 본다 (적어 둔 자리는 반올림으로 5 mm 까지 어긋난다)
    const double fx = x - static_cast<double>(cx) * 0.5, fz = z - static_cast<double>(cz) * 0.5, reach = kSnap + 0.01;
    for (long long i = fx < reach ? -1 : 0; i <= (0.5 - fx < reach ? 1 : 0); ++i)
      for (long long j = fz < reach ? -1 : 0; j <= (0.5 - fz < reach ? 1 : 0); ++j) {
        const auto it = cell.find(place(cx + i, cz + j, layer));
        int found = -1;  // 먼저 놓인 노드가 이긴다
        for (int id = it == cell.end() ? -1 : it->second; id >= 0; id = before[static_cast<std::size_t>(id)]) {
          const auto& n = nodes[static_cast<std::size_t>(id)];
          if (std::fabs(n.x - x) < kSnap && std::fabs(n.z - z) < kSnap && n.door == door) found = id;
        }
        if (found >= 0) return found;
      }
    const int id = static_cast<int>(nodes.size());
    nodes.push_back({id, js::round(x * 100) / 100, js::round(y * 100) / 100, js::round(z * 100) / 100, layer, door});
    const auto [it, fresh] = cell.try_emplace(place(cx, cz, layer), id);
    before.push_back(fresh ? -1 : it->second);
    it->second = id;
    return id;
  }
  void link(int a, int b, const std::string& mode, bool directed, const std::string& tag = "") {
    if (a == b) return;
    const auto& A = nodes[static_cast<std::size_t>(a)];
    const auto& B = nodes[static_cast<std::size_t>(b)];
    const double len = js::round(js::hypot({A.x - B.x, A.y - B.y, A.z - B.z}) * 100) / 100;
    const std::string t = !tag.empty() ? tag : (A.layer != B.layer ? "ramp" : "");
    edges.push_back({a, b, mode, len, directed, t});
  }
};
struct Cut { double t0, t1; };
std::vector<Cut> cuts_of(const PlaceCtx& ctx, int ri) {
  std::vector<Cut> iv;
  if (auto it = ctx.arms.find(ri); it != ctx.arms.end())
    for (const auto& a : it->second) iv.push_back({a.dir == 1 ? a.sNode : a.sNode - a.trim, a.dir == 1 ? a.sNode + a.trim : a.sNode});
  std::stable_sort(iv.begin(), iv.end(), [](const Cut& a, const Cut& b) { return a.t0 - b.t0 < 0; });
  std::vector<Cut> out;
  for (const auto& v : iv) {
    if (!out.empty() && v.t0 <= out.back().t1 + 1e-6) out.back().t1 = js::max(out.back().t1, v.t1);
    else out.push_back(v);
  }
  return out;
}
std::vector<std::array<double, 2>> pieces(const PlaceCtx& ctx, int ri) {
  const double L = ctx.roads[static_cast<std::size_t>(ri)].length;
  std::vector<std::array<double, 2>> out;
  double cur = 0;
  for (const auto& c : cuts_of(ctx, ri)) { if (c.t0 - cur > 0.5) out.push_back({cur, c.t0}); cur = js::max(cur, c.t1); }
  if (L - cur > 0.5) out.push_back({cur, L});
  return out;
}
std::vector<double> s_list(double a, double b, double step, const std::vector<double>& extras) {
  std::vector<double> must{a, b};
  for (double s : extras) if (s > a + 0.3 && s < b - 0.3) must.push_back(s);
  std::stable_sort(must.begin(), must.end(), [](double p, double q) { return p - q < 0; });
  std::vector<double> out = must;
  const double n = js::max(1, js::round((b - a) / step));
  for (int i = 1; i < n; ++i) {
    const double s = a + ((b - a) * i) / n;
    bool far = true;
    for (double m : must) if (!(std::fabs(m - s) > 2.5)) { far = false; break; }
    if (far) out.push_back(s);
  }
  std::stable_sort(out.begin(), out.end(), [](double p, double q) { return p - q < 0; });
  return out;
}
struct UF {
  std::vector<int> p;
  explicit UF(std::size_t n) : p(n) { for (std::size_t i = 0; i < n; ++i) p[i] = static_cast<int>(i); }
  int f(int i) { while (p[static_cast<std::size_t>(i)] != i) { p[static_cast<std::size_t>(i)] = p[static_cast<std::size_t>(p[static_cast<std::size_t>(i)])]; i = p[static_cast<std::size_t>(i)]; } return i; }
  void u(int a, int b) { p[static_cast<std::size_t>(f(a))] = f(b); }
};
/** 노드 격자. 칸마다 노드의 무리(group)가 모두 같은지 적어 두어, 같은 무리뿐인 칸은 통째로 건너뛴다 */
struct SGrid {
  struct Cell { std::vector<int> ids; int group = 0; bool mixed = false; };
  const std::vector<GNode>& nodes;
  double cellSz;
  std::unordered_map<std::int64_t, Cell> m;
  static std::int64_t key(std::int64_t i, std::int64_t j) { return i * (std::int64_t{1} << 32) + j; }
  void add(int id, int group) {
    const auto& n = nodes[static_cast<std::size_t>(id)];
    auto& c = m[key(static_cast<std::int64_t>(std::floor(n.x / cellSz)), static_cast<std::int64_t>(std::floor(n.z / cellSz)))];
    if (c.ids.empty()) c.group = group;
    else if (c.group != group) c.mixed = true;
    c.ids.push_back(id);
  }
  /** 정해진 칸 차례로 fn(노드). bd 는 fn 이 줄여 가는 지금까지의 최단 거리이고, 그보다 먼 칸은 보지 않는다 */
  template <class F>
  void near(double x, double z, double r, int skipGroup, const double& bd, F&& fn) const {
    const auto n = static_cast<std::int64_t>(std::ceil(r / cellSz));
    const auto cx = static_cast<std::int64_t>(std::floor(x / cellSz)), cz = static_cast<std::int64_t>(std::floor(z / cellSz));
    const auto gap = [&](std::int64_t c, double v) {
      const double lo = static_cast<double>(c) * cellSz;
      return std::max({lo - v, v - (lo + cellSz), 0.0});
    };
    for (std::int64_t i = cx - n; i <= cx + n; ++i)
      for (std::int64_t j = cz - n; j <= cz + n; ++j) {
        const double gx = gap(i, x), gz = gap(j, z), lim = bd + 1e-6;
        if (gx * gx + gz * gz > lim * lim) continue;
        const auto it = m.find(key(i, j));
        if (it == m.end() || (!it->second.mixed && it->second.group == skipGroup)) continue;
        for (const int id : it->second.ids) fn(id);
      }
  }
};
double gdist(const GNode& a, const GNode& b) { return js::hypot({a.x - b.x, a.z - b.z, (a.y - b.y) * 0.5}); }

int stitch_ped(G& g, double maxD = 60) {
  const auto n = g.nodes.size();
  UF u(n);
  std::vector<std::uint8_t> inG(n);
  for (const auto& e : g.edges) if (e.mode == "ped") { u.u(e.a, e.b); inG[static_cast<std::size_t>(e.a)] = inG[static_cast<std::size_t>(e.b)] = 1; }
  SGrid grid{g.nodes, 10, {}};
  std::vector<int> ids;
  for (std::size_t i = 0; i < n; ++i) if (inG[i] && g.nodes[i].door.empty()) { grid.add(static_cast<int>(i), u.f(static_cast<int>(i))); ids.push_back(static_cast<int>(i)); }
  // 거의 모든 노드는 가장 큰 무리에 든다. 둘레 maxD 안에 다른 무리가 없으면 찾아볼 것도 없다
  std::unordered_map<int, int> sizes;
  for (int a : ids) ++sizes[u.f(a)];
  int most = -1, mostN = 0;
  for (const auto& [group, count] : sizes) if (count > mostN) most = group, mostN = count;
  std::unordered_set<std::int64_t> others;
  const auto block = [&](const GNode& q, int i, int j) { return SGrid::key(static_cast<std::int64_t>(std::floor(q.x / maxD)) + i, static_cast<std::int64_t>(std::floor(q.z / maxD)) + j); };
  for (int a : ids) if (u.f(a) != most) others.insert(block(g.nodes[static_cast<std::size_t>(a)], 0, 0));
  const auto alone = [&](const GNode& q) {
    for (int i = -1; i <= 1; ++i) for (int j = -1; j <= 1; ++j) if (others.count(block(q, i, j))) return false;
    return true;
  };
  struct C { double d; int a, b; };
  std::vector<C> cand;
  for (int a : ids) {
    const auto& A = g.nodes[static_cast<std::size_t>(a)];
    if (u.f(a) == most && (others.empty() || alone(A))) continue;
    int best = -1;
    double bd = maxD;
    const int ga = u.f(a);
    grid.near(A.x, A.z, maxD, ga, bd, [&](int b) {
      const auto& B = g.nodes[static_cast<std::size_t>(b)];
      if (B.layer != A.layer || ga == u.f(b)) return;
      const double d = gdist(A, B);
      if (d < bd) { bd = d; best = b; }
    });
    if (best >= 0) cand.push_back({bd, a, best});
  }
  std::stable_sort(cand.begin(), cand.end(), [](const C& p, const C& q) { const double d = p.d - q.d; return (d != 0 ? d : static_cast<double>(p.a - q.a)) < 0; });
  int made = 0;
  for (const auto& c : cand) {
    if (u.f(c.a) == u.f(c.b)) continue;
    g.link(c.a, c.b, "ped", false, c.d > 3 && c.d <= 16 ? "crosswalk" : "");
    u.u(c.a, c.b);
    made++;
  }
  return made;
}
int stitch_car(G& g, double maxD = 30) {
  const auto n = g.nodes.size();
  UF u(n);
  std::vector<std::uint8_t> inG(n);
  std::vector<int> outd(n), ind(n);
  for (const auto& e : g.edges)
    if (e.mode == "car") {
      const auto a = static_cast<std::size_t>(e.a), b = static_cast<std::size_t>(e.b);
      u.u(e.a, e.b); inG[a] = inG[b] = 1; outd[a]++; ind[b]++;
      if (!e.oneWay) { outd[b]++; ind[a]++; }
    }
  SGrid grid{g.nodes, 10, {}};
  std::vector<int> sinks;
  for (std::size_t i = 0; i < n; ++i) {
    if (!inG[i]) continue;
    if (ind[i] == 0) grid.add(static_cast<int>(i), static_cast<int>(i));
    if (outd[i] == 0) sinks.push_back(static_cast<int>(i));
  }
  int made = 0;
  for (int s : sinks) {
    const auto A = g.nodes[static_cast<std::size_t>(s)];
    int best = -1;
    double bd = maxD;
    // 여기서는 잇는 대로 무리가 합쳐지므로 칸을 무리로 건너뛰지 않는다 (-1)
    grid.near(A.x, A.z, maxD, -1, bd, [&](int t) {
      const auto& B = g.nodes[static_cast<std::size_t>(t)];
      if ((B.layer != A.layer && std::fabs(A.y - B.y) > 4) || u.f(s) == u.f(t)) return;
      const double d = gdist(A, B);
      if (d < bd) { bd = d; best = t; }
    });
    if (best >= 0) { g.link(s, best, "car", true); u.u(s, best); made++; }
  }
  return made;
}
struct SId { double s; int id; };
/** TS 판의 글자 열쇠 `ri|c|s.toFixed(3)` 과 같은 것끼리 같은 수 열쇠. toFixed 처럼 참값에 가장 가까운 천분의 일을 고르고 반은 올린다 */
struct SKey {
  std::int64_t at;  // 길·쪽
  std::int64_t milli;
  bool operator==(const SKey&) const = default;
};
struct SKeyHash {
  std::size_t operator()(const SKey& k) const {
    std::uint64_t h = (static_cast<std::uint64_t>(k.at) * 0x9E3779B97F4A7C15ull) ^ static_cast<std::uint64_t>(k.milli);
    h *= 0xBF58476D1CE4E5B9ull;
    return static_cast<std::size_t>(h ^ (h >> 31));
  }
};
std::int64_t milli_of(double s) {
  const double a = std::fabs(s), p = a * 1000, err = std::fma(a, 1000, -p), n = std::floor(p), d = p - n;
  const auto k = static_cast<std::int64_t>(n) + (d > 0.5 || (d == 0.5 && err >= 0) ? 1 : 0);
  return s < 0 ? ~k : k;  // "-0.000" 은 "0.000" 과 다르다
}
}  // namespace

GraphOut build_graph(const PlaceCtx& ctx, const std::vector<DoorRef>& doors) {
  G g;
  g.cell.reserve(ctx.roads.size() * 512);
  std::vector<Rej> rej;
  using ByS = std::unordered_map<SKey, int, SKeyHash>;
  using ByRoad = std::unordered_map<std::int64_t, std::vector<SId>>;
  ByS ped, lane;
  std::unordered_map<std::int64_t, std::vector<int>> pedSide;
  ByRoad pl, ll;
  // c: L R (보도), f b (차로)
  auto RK = [](int ri, std::string_view c) { return static_cast<std::int64_t>(ri) * 2 + (c == "R" || c == "b"); };
  auto SK = [](int ri, std::string_view side) { return static_cast<std::int64_t>(ri) * 2 + (side == "right"); };
  auto K = [&](int ri, std::string_view c, double s) { return SKey{RK(ri, c), milli_of(s)}; };
  auto nearest = [](const std::vector<SId>* l, double s, double tol) -> std::optional<int> {
    std::optional<int> b;
    double bd = tol;
    if (l) for (const auto& q : *l) { const double d = std::fabs(q.s - s); if (d <= bd) { bd = d; b = q.id; } }
    return b;
  };
  auto find = [](const ByS& m, const SKey& k) -> std::optional<int> { auto it = m.find(k); if (it == m.end()) return std::nullopt; return it->second; };
  auto listp = [](const ByRoad& m, std::int64_t k) -> const std::vector<SId>* { auto it = m.find(k); return it == m.end() ? nullptr : &it->second; };
  auto pedAt = [&](int ri, const std::string& c, double s, double tol = 12) { auto v = find(ped, K(ri, c, s)); return v ? v : nearest(listp(pl, RK(ri, c)), s, tol); };
  auto laneAt = [&](int ri, const std::string& d, double s, double tol = 12) { auto v = find(lane, K(ri, d, s)); return v ? v : nearest(listp(ll, RK(ri, d)), s, tol); };
  std::unordered_map<std::int64_t, std::vector<double>> doorS;
  for (const auto& d : doors) doorS[SK(d.ri, d.side)].push_back(d.s);
  static const std::vector<ArmIv> kNone;
  auto armsOf = [&](int ri) -> const std::vector<ArmIv>& { auto it = ctx.arms.find(ri); return it == ctx.arms.end() ? kNone : it->second; };
  const int nr = static_cast<int>(ctx.roads.size());
  const std::array<std::string, 2> kSides{"left", "right"};

  // ── 보행: 보도 ──
  for (int ri = 0; ri < nr; ++ri) {
    const auto& r = ctx.roads[static_cast<std::size_t>(ri)];
    if (r.cls == "expressway") continue;
    const auto pcs = pieces(ctx, ri);
    std::vector<double> xs;
    for (const auto& a : armsOf(ri)) if (a.crosswalk) xs.push_back(a.sNode + a.dir * (a.trim + kCrossOff));
    for (const auto& side : kSides) {
      const bool right = side == "right";
      const std::string c = right ? "R" : "L";
      std::vector<double> extras = xs;
      if (auto it = doorS.find(SK(ri, side)); it != doorS.end()) extras.insert(extras.end(), it->second.begin(), it->second.end());
      for (const auto& pc : pcs) {
        int prev = -1;
        for (const double s : s_list(pc[0], pc[1], kStepPed, extras)) {
          const auto p = point_at(r, s);
          const Edges e = side_edges(p.sec, right);
          const auto& seg = r.segs[static_cast<std::size_t>(p.seg)];
          if (e.e4 - e.e3 < kWalkMin) { prev = -1; continue; }
          const double lat = (e.e3 + e.e4) / 2, ls = right ? lat : -lat;
          const int id = g.node(p.x - p.tz * ls, p.y + 0.15, p.z + p.tx * ls, seg.layer);
          ped[K(ri, c, s)] = id;
          pl[RK(ri, c)].push_back({s, id});
          pedSide[SK(ri, side)].push_back(id);
          if (prev >= 0) g.link(prev, id, "ped", false);
          prev = id;
        }
      }
    }
    const auto L0 = cuts_of(ctx, ri);
    for (const double s : {0.0, r.length}) {
      bool cut = false;
      for (const auto& c : L0) if (s >= c.t0 - 1e-6 && s <= c.t1 + 1e-6) { cut = true; break; }
      if (cut) continue;
      const auto a = find(ped, K(ri, "L", s)), b = find(ped, K(ri, "R", s));
      if (a && b) g.link(*a, *b, "ped", false);
    }
  }
  // ── 보행: 팔 입구 + 틈 + 횡단 ──
  auto pedNode = [&](int ri, const std::string& side, double s) -> std::optional<int> {
    const auto& r = ctx.roads[static_cast<std::size_t>(ri)];
    const bool right = side == "right";
    const std::string c = right ? "R" : "L";
    if (auto ex = find(ped, K(ri, c, s))) return ex;
    const auto p = point_at(r, s);
    const Edges e = side_edges(p.sec, right);
    if (e.e4 - e.e3 < kWalkMin) return std::nullopt;
    const double lat = (e.e3 + e.e4) / 2, ls = right ? lat : -lat;
    const int id = g.node(p.x - p.tz * ls, p.y + 0.15, p.z + p.tx * ls, r.segs[static_cast<std::size_t>(p.seg)].layer);
    ped[K(ri, c, s)] = id;
    pl[RK(ri, c)].push_back({s, id});
    pedSide[SK(ri, side)].push_back(id);
    return id;
  };
  auto clampS = [&](int ri, double s) { return js::min(ctx.roads[static_cast<std::size_t>(ri)].length, js::max(0, s)); };
  struct Port0 { const ArmIv* a; double s; };
  auto portsOf = [&](int ri) {
    std::vector<Port0> ports;
    for (const auto& a : armsOf(ri)) ports.push_back({&a, clampS(ri, a.sNode + a.dir * a.trim)});
    std::stable_sort(ports.begin(), ports.end(), [](const Port0& x, const Port0& y) { return x.s - y.s < 0; });
    return ports;
  };
  for (int ri = 0; ri < nr; ++ri) {
    const auto& r = ctx.roads[static_cast<std::size_t>(ri)];
    if (r.cls == "expressway") continue;
    const auto ports = portsOf(ri);
    for (const auto& side : kSides) {
      for (const auto& q : ports) pedNode(ri, side, q.s);
      for (std::size_t i = 0; i + 1 < ports.size(); ++i) {
        const auto& x = ports[i];
        const auto& y = ports[i + 1];
        if (x.a->dir != 1 || y.a->dir != -1 || x.a->j == y.a->j) continue;
        const auto* lst = listp(pl, RK(ri, side == "right" ? "R" : "L"));
        bool any = false;
        if (lst) for (const auto& nn : *lst) if (nn.s > x.s + 0.05 && nn.s < y.s - 0.05) { any = true; break; }
        if (any) continue;
        const auto nx = pedNode(ri, side, x.s), ny = pedNode(ri, side, y.s);
        if (nx && ny) g.link(*nx, *ny, "ped", false);
      }
    }
    for (const auto& a : armsOf(ri)) {
      const double s = clampS(ri, a.crosswalk ? a.sNode + a.dir * (a.trim + kCrossOff) : a.sNode + a.dir * a.trim);
      const auto l = pedNode(ri, "left", s), rr = pedNode(ri, "right", s);
      if (l && rr) g.link(*l, *rr, "ped", false, "crosswalk");
    }
  }
  // ── 보행: 교차로 모서리 + 통과 교차로 ──
  for (const auto& j : ctx.juncs) {
    std::vector<int> ends;
    for (const auto& a : j.arms) {
      const auto ri = ctx.road_index(a.roadId);
      if (!ri) continue;
      const double s = a.sNode + a.dir * a.trim;
      for (const char* c : {"L", "R"}) if (auto id = pedAt(*ri, c, s)) ends.push_back(*id);
    }
    if (j.passThrough) {
      std::vector<std::pair<std::string, std::vector<double>>> byRoad;
      for (const auto& a : j.arms) {
        auto it = std::find_if(byRoad.begin(), byRoad.end(), [&](const auto& e) { return e.first == a.roadId; });
        if (it == byRoad.end()) { byRoad.push_back({a.roadId, {}}); it = byRoad.end() - 1; }
        it->second.push_back(a.sNode + a.dir * a.trim);
      }
      for (const auto& [rid, ss] : byRoad) {
        const int ri = ctx.byId.at(rid);
        if (ss.size() == 2)
          for (const char* c : {"L", "R"}) {
            const auto p = find(ped, K(ri, c, ss[0])), q = find(ped, K(ri, c, ss[1]));
            if (p && q) g.link(*p, *q, "ped", false);
          }
      }
    }
    for (const auto& b : j.bands) {
      std::vector<V3> mid;
      for (std::size_t i = 0; i < b.inner.size(); ++i) mid.push_back({(b.inner[i][0] + b.outer[i][0]) / 2, b.inner[i][1] + 0.15, (b.inner[i][2] + b.outer[i][2]) / 2});
      if (mid.size() < 2) continue;
      int prev = -1;
      for (std::size_t i = 0; i < mid.size(); ++i) {
        const auto& m = mid[i];
        const int id = g.node(m[0], m[1], m[2], j.layer);
        if (prev >= 0) g.link(prev, id, "ped", false);
        prev = id;
        if (i == 0 || i == mid.size() - 1) {
          int best = -1;
          double bd = 4.5;
          for (int e : ends) {
            const auto& nn = g.nodes[static_cast<std::size_t>(e)];
            const double d = js::hypot(nn.x - m[0], nn.z - m[2]);
            if (d < bd) { bd = d; best = e; }
          }
          if (best >= 0) g.link(id, best, "ped", false);
        }
      }
    }
  }

  // ── 차량: 차로 축 ──
  auto laneLat = [](const PointAt& p, bool right) { const Edges e = side_edges(p.sec, right); return p.sec[8] > 0.5 ? 0 : (e.e0 + e.e1) / 2; };
  auto oneWayRoad = [](const RoadGeo& r) { for (const auto& s : r.segs) if (s.oneWay) return true; return false; };
  for (int ri = 0; ri < nr; ++ri) {
    const auto& r = ctx.roads[static_cast<std::size_t>(ri)];
    const bool one = oneWayRoad(r);
    const auto pcs = pieces(ctx, ri);
    const std::vector<std::string> dirs = one ? std::vector<std::string>{"f"} : std::vector<std::string>{"f", "b"};
    for (const auto& pc : pcs) {
      for (const auto& dir : dirs) {
        auto order = s_list(pc[0], pc[1], kStepCar, {});
        if (dir != "f") std::reverse(order.begin(), order.end());
        int prev = -1;
        for (const double s : order) {
          const auto p = point_at(r, s);
          const bool oneP = p.sec[8] > 0.5, right = dir == "f";
          const double lat = oneP ? 0 : laneLat(p, right), ls = right ? lat : -lat;
          const int id = g.node(p.x - p.tz * ls, p.y, p.z + p.tx * ls, r.segs[static_cast<std::size_t>(p.seg)].layer);
          lane[K(ri, dir, s)] = id;
          ll[RK(ri, dir)].push_back({s, id});
          if (prev >= 0) g.link(prev, id, "car", true);
          prev = id;
        }
      }
    }
    if (!one)
      for (const double s : {0.0, r.length}) {
        bool cut = false;
        for (const auto& c : cuts_of(ctx, ri)) if (s >= c.t0 - 1e-6 && s <= c.t1 + 1e-6) { cut = true; break; }
        if (cut) continue;
        const auto f = find(lane, K(ri, "f", s)), b = find(lane, K(ri, "b", s));
        if (f && b) { if (s == 0) g.link(*b, *f, "car", true); else g.link(*f, *b, "car", true); }
      }
  }
  auto laneNode = [&](int ri, const std::string& dir, double s) -> int {
    const auto& r = ctx.roads[static_cast<std::size_t>(ri)];
    if (auto ex = find(lane, K(ri, dir, s))) return *ex;
    const auto p = point_at(r, s);
    const bool oneP = p.sec[8] > 0.5, right = dir == "f";
    const double lat = oneP ? 0 : laneLat(p, right), ls = right ? lat : -lat;
    const int id = g.node(p.x - p.tz * ls, p.y, p.z + p.tx * ls, r.segs[static_cast<std::size_t>(p.seg)].layer);
    lane[K(ri, dir, s)] = id;
    ll[RK(ri, dir)].push_back({s, id});
    return id;
  };
  for (int ri = 0; ri < nr; ++ri) {
    const auto& r = ctx.roads[static_cast<std::size_t>(ri)];
    const bool one = oneWayRoad(r);
    const std::vector<std::string> dirs = one ? std::vector<std::string>{"f"} : std::vector<std::string>{"f", "b"};
    const auto ports = portsOf(ri);
    for (const auto& q : ports) for (const auto& d : dirs) laneNode(ri, d, q.s);
    for (std::size_t i = 0; i + 1 < ports.size(); ++i) {
      const auto& x = ports[i];
      const auto& y = ports[i + 1];
      if (x.a->dir != 1 || y.a->dir != -1 || x.a->j == y.a->j) continue;
      for (const auto& d : dirs) {
        const auto* lst = listp(ll, RK(ri, d));
        bool any = false;
        if (lst) for (const auto& nn : *lst) if (nn.s > x.s + 0.05 && nn.s < y.s - 0.05) { any = true; break; }
        if (any) continue;
        const int nx = laneNode(ri, d, x.s), ny = laneNode(ri, d, y.s);
        if (d == "f") g.link(nx, ny, "car", true); else g.link(ny, nx, "car", true);
      }
    }
  }
  for (const auto& j : ctx.juncs) {
    struct Port { std::optional<int> inn, out; double ux, uz; int ri; double ang; };
    std::vector<Port> ports;
    for (const auto& a : j.arms) {
      const auto rio = ctx.road_index(a.roadId);
      if (!rio) continue;
      const int ri = *rio;
      const auto& r = ctx.roads[static_cast<std::size_t>(ri)];
      const double s = a.sNode + a.dir * a.trim;
      const bool one = oneWayRoad(r);
      const auto q = point_at(r, js::min(r.length, js::max(0, a.sNode + a.dir * 8)));
      const auto p0 = point_at(r, a.sNode);
      double ux = q.x - p0.x, uz = q.z - p0.z;
      const double l = js::orv(js::hypot(ux, uz), 1);
      ux /= l; uz /= l;
      const auto fwd = laneAt(ri, "f", s), bwd = laneAt(ri, "b", s);
      const double ang = jsmath::atan2(-uz, ux);
      Port port = a.dir == 1 ? Port{bwd, fwd, ux, uz, ri, ang} : Port{fwd, bwd, ux, uz, ri, ang};
      if (one && a.dir == 1) port.inn.reset();
      if (one && a.dir == -1) port.out.reset();
      ports.push_back(port);
    }
    if (j.kind == "roundabout" && j.island && ports.size() >= 2) {
      const double R = j.island->r + 3.75;
      std::vector<std::size_t> order(ports.size());
      for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
      std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return ports[a].ang - ports[b].ang < 0; });
      std::vector<std::pair<const Port*, int>> ring;
      for (std::size_t k : order) {
        const auto& p = ports[k];
        ring.push_back({&p, g.node(j.x + jsmath::cos(p.ang) * R, j.y, j.z - jsmath::sin(p.ang) * R, j.layer)});
      }
      for (std::size_t k = 0; k < ring.size(); ++k) {
        const auto& c = ring[k];
        g.link(c.second, ring[(k + 1) % ring.size()].second, "car", true);
        if (c.first->inn) g.link(*c.first->inn, c.second, "car", true);
        if (c.first->out) g.link(c.second, *c.first->out, "car", true);
      }
      continue;
    }
    if (ports.size() == 1 && ports[0].inn && ports[0].out) g.link(*ports[0].inn, *ports[0].out, "car", true);
    for (std::size_t ii = 0; ii < ports.size(); ++ii)
      for (std::size_t oi = 0; oi < ports.size(); ++oi) {
        const auto& i = ports[ii];
        const auto& o = ports[oi];
        if (ii == oi || !i.inn || !o.out) continue;
        const double cs = -(i.ux * o.ux + i.uz * o.uz);
        const auto& road = ctx.roads[static_cast<std::size_t>(i.ri)];
        bool noTurn = false;
        if (road.src)
          for (const auto& sg : road.src->segments)
            if (std::find(sg.noTurn.begin(), sg.noTurn.end(), j.id) != sg.noTurn.end()) { noTurn = true; break; }
        if (noTurn && cs < 0.82) continue;
        g.link(*i.inn, *o.out, "car", true);
      }
  }

  // ── 끊긴 성분 잇기 ──
  const int stitchedPed = stitch_ped(g), stitchedCar = stitch_car(g);

  // ── 문 노드 ──
  int doorNodes = 0, unreach = 0;
  for (const auto& d : doors) {
    int sw = -1;
    if (auto v = find(ped, K(d.ri, d.side == "right" ? "R" : "L", d.s))) sw = *v;
    if (sw < 0) {
      double bd = js::kInf;
      if (auto it = pedSide.find(SK(d.ri, d.side)); it != pedSide.end())
        for (int id : it->second) {
          const auto& q = g.nodes[static_cast<std::size_t>(id)];
          const double dd = js::hypot(q.x - d.x, q.z - d.z);
          if (dd < bd) { bd = dd; sw = id; }
        }
    }
    if (sw < 0) { rej.push_back({d.id, "door-unreachable", "문 앞 보도 노드가 없다(보도 없는 도로)"}); unreach++; continue; }
    const auto t = g.nodes[static_cast<std::size_t>(sw)];
    const auto rt = route_around(ctx, {d.x, d.z}, {t.x, t.z}, d.own);
    if (!rt) { rej.push_back({d.id, "door-unreachable", "문에서 보도까지 건물에 막혀 돌아갈 길이 없다"}); unreach++; continue; }
    const int dn = g.node(d.x, ctx.ground_y(d.x, d.z), d.z, 0, d.id);
    int prev = dn;
    for (const auto& w : *rt) { const int id = g.node(w[0], ctx.ground_y(w[0], w[1]), w[1], 0); g.link(prev, id, "ped", false); prev = id; }
    g.link(prev, sw, "ped", false);
    doorNodes++;
  }

  // ── 통계 ──
  const auto n = g.nodes.size();
  UF pu(n), cu(n);
  std::vector<int> deg(n);
  std::vector<std::uint8_t> inPed(n), inCar(n);
  for (const auto& e : g.edges) {
    const auto a = static_cast<std::size_t>(e.a), b = static_cast<std::size_t>(e.b);
    if (e.mode == "ped") { pu.u(e.a, e.b); deg[a]++; deg[b]++; inPed[a] = inPed[b] = 1; }
    else { cu.u(e.a, e.b); inCar[a] = inCar[b] = 1; }
  }
  auto comp = [&](const std::vector<std::uint8_t>& mark, UF& u) { std::set<int> s; for (std::size_t i = 0; i < n; ++i) if (mark[i]) s.insert(u.f(static_cast<int>(i))); return static_cast<int>(s.size()); };
  int minDeg = INT32_MAX, low = 0;
  for (std::size_t i = 0; i < n; ++i)
    if (inPed[i] && g.nodes[i].door.empty()) { minDeg = std::min(minDeg, deg[i]); if (deg[i] < 2) low++; }
  GraphOut out;
  out.stats = {stitchedPed, stitchedCar, comp(inPed, pu), comp(inCar, cu), minDeg == INT32_MAX ? 0 : minDeg, low, doorNodes, unreach,
               static_cast<int>(n), static_cast<int>(g.edges.size())};
  out.nodes = std::move(g.nodes);
  out.edges = std::move(g.edges);
  out.rej = std::move(rej);
  return out;
}

Json graph_json(const GraphOut& g) {
  Json nodes = Json::array(), edges = Json::array();
  for (const auto& n : g.nodes) {
    Json o = Json::object();
    o.set("id", n.id); o.set("x", n.x); o.set("y", n.y); o.set("z", n.z); o.set("layer", n.layer);
    if (!n.door.empty()) o.set("door", n.door);
    nodes.push(std::move(o));
  }
  for (const auto& e : g.edges) {
    Json o = Json::object();
    o.set("a", e.a); o.set("b", e.b); o.set("mode", e.mode); o.set("len", e.len);
    if (e.oneWay) o.set("oneWay", true);
    if (!e.tag.empty()) o.set("tag", e.tag);
    edges.push(std::move(o));
  }
  Json o = Json::object();
  o.set("nodes", std::move(nodes));
  o.set("edges", std::move(edges));
  return o;
}
}  // namespace prism::city
