// city/gen/props-profiles.ts + props.ts 이식: 교차로 신호기·표지 → 등급별 프로필(가로등·가로수·벤치·휴지통·볼라드).
#include <algorithm>
#include <iterator>

#include "prism/city/placement.hpp"
#include "prism/city/rng.hpp"

namespace prism::city {
namespace {
constexpr double kRad = js::kPi / 180;
PropRule mk(const char* id, const char* kind, const char* cls, const char* side, double mn, double tg, double mx, const char* band, double clr, double off = 0,
            std::vector<std::string> sp = {}) {
  PropRule r;
  r.id = id; r.kind = kind; r.roadClass = cls; r.side = side; r.spacing = {mn, tg, mx}; r.offset = off; r.clearance = clr; r.band = band; r.species = std::move(sp);
  return r;
}
double rank_of(const std::string& c) {
  if (c == "expressway") return 4;
  if (c == "arterial1") return 3;
  if (c == "arterial2") return 2;
  if (c == "collector") return 1;
  return 0;
}
struct FootR { double r, h, hw, hd; bool rect; std::string asset; };
struct FootOut { FootR foot; std::string asset; double scale; };
FootOut foot_for(const std::string& kind, const PropRule& rule, Rng& rng) {
  if (kind == "tree") {
    static const std::vector<std::string> kRound{"round"};
    const auto& list = rule.species.empty() ? kRound : rule.species;
    const std::string name = rng.pick(std::span<const std::string>(list));
    const Species* sp = species(name);
    if (!sp) { std::string n2 = name; const auto p = n2.find("tree."); if (p != std::string::npos) n2.erase(p, 5); sp = species(n2); }
    if (!sp) sp = species("round");
    const double scale = rng.range(0.85, 1.25);
    FootR f{sp->trunk * scale, sp->h * scale, 0, 0, false, std::string(sp->asset)};
    return {f, name.find('.') != std::string::npos ? name : std::string(sp->asset), r2(scale)};
  }
  const Foot* f = foot(kind);
  if (!f) f = foot("bin");
  FootR fr{f->r, f->h, f->hw, f->hd, f->rect, std::string(f->asset)};
  return {fr, rule.asset ? *rule.asset : fr.asset, 1};
}

class Placer {
 public:
  Placer(PlaceCtx& c, const std::vector<SightAxis>& a) : ctx(c), axes(a) {}
  PlaceCtx& ctx;
  const std::vector<SightAxis>& axes;
  std::vector<PropRec> props;
  std::vector<PropRej> rej;
  /** 통과하면 props 의 색인, 아니면 사유 */
  std::variant<std::size_t, std::string> attempt(const std::string& id, const std::string& owner, const std::string& profile, const std::string& kind, int ri,
                                                 const std::string& side, double s, double lat, const std::string& asset, const FootR& foot, double scale, Rng& rng) {
    const auto& r = ctx.roads[static_cast<std::size_t>(ri)];
    const auto p = point_at(r, s);
    const bool right = side != "left";
    const double ls = right ? lat : -lat;
    const double x = p.x - p.tz * ls, z = p.z + p.tx * ls;
    const Edges e = side_edges(p.sec, right);
    const double y = p.y + (side == "median" ? 0.15 : lat > e.e4 ? 0.05 : 0.15);
    if (!ctx.in_bounds(x, z)) return std::string("outside-bounds");
    if (side == "median") {
      for (const auto& h : ctx.hits(x, z, foot.r))
        if (h.ri != ri && h.layer == 0 && h.dist - foot.r < h.e3 + kCurbClear) return std::string("on-carriageway");
    } else if (ctx.on_pavement(x, z, foot.r, 0)) {
      return std::string("on-carriageway");
    }
    if (kind == "signal" || kind == "sign") {
      for (int jk : ctx.junctions_near(x, z, foot.r + 1)) {
        const auto& poly = ctx.juncs[static_cast<std::size_t>(jk)].polygon;
        if (poly.size() >= 3) {
          auto closed = poly;
          closed.push_back(poly[0]);
          if (point_in_polygon(x, z, poly) || dist_to_polyline(x, z, closed) < foot.r + 0.1) return std::string("junction-corner");
        }
      }
    } else if (ctx.in_junction(x, z) >= 0) {
      return std::string("junction-corner");
    }
    if (ctx.under_deck(x, z, y, foot.h)) return std::string("under-structure");
    const auto ob = ctx.obstacles(x, z, foot.r + 0.3, y - 0.2, y + foot.h, {"building", "parking", "prop"});
    if (!ob.empty()) return "blocked-by-" + ob[0]->kind;
    if (kind == "tree" && tree_blocks(ctx, axes, x, z, y + foot.h)) return std::string("sight-axis");
    const double dx = right ? p.tz : -p.tz, dz = right ? -p.tx : p.tx;
    const double rot = kind == "lamp" ? jsmath::atan2(-dz, dx) / kRad : kind == "bench" ? jsmath::atan2(dx, dz) / kRad : rng.range(0, 360);
    PropRec rec;
    rec.id = id; rec.owner = owner; rec.profile = profile; rec.kind = kind; rec.road = r.id; rec.ri = ri; rec.side = side;
    rec.s = r2(s); rec.lat = r2(lat); rec.x = r2(x); rec.y = r2(y); rec.z = r2(z); rec.rot = r2(rot); rec.asset = asset; rec.r = r2(foot.r); rec.h = foot.h; rec.scale = scale;
    if (kind == "bench") rec.obb = Obb{rec.x, rec.z, foot.hw, foot.hd, rec.rot};
    props.push_back(rec);
    Obstacle o;
    o.owner = id; o.kind = "prop"; o.cx = rec.x; o.cz = rec.z; o.r = foot.r; o.y0 = y; o.y1 = y + foot.h;
    ctx.add_obstacle(std::move(o));
    return props.size() - 1;
  }
};
using Iv2 = std::array<double, 2>;
std::vector<Iv2> merge_iv(std::vector<Iv2> a) {
  std::stable_sort(a.begin(), a.end(), [](const Iv2& p, const Iv2& q) { return p[0] - q[0] < 0; });
  std::vector<Iv2> out;
  for (const auto& v : a) {
    if (!out.empty() && v[0] <= out.back()[1]) out.back()[1] = js::max(out.back()[1], v[1]);
    else out.push_back(v);
  }
  return out;
}
}  // namespace

const std::vector<PropRule>& default_props() {
  static const std::vector<PropRule> v = [] {
    const std::vector<std::string> sp{"round", "round", "pine"};
    return std::vector<PropRule>{
        mk("lamp.expressway", "lamp", "expressway", "median", 30, 40, 50, "median", 4),
        mk("lamp.arterial1", "lamp", "arterial1", "median", 28, 35, 42, "median", 3),
        mk("lamp.arterial2", "lamp", "arterial2", "stagger", 22, 30, 36, "plant", 3),
        mk("lamp.collector", "lamp", "collector", "stagger", 20, 26, 32, "plant", 3),
        mk("lamp.local", "lamp", "local", "stagger", 20, 28, 36, "plant", 3),
        mk("tree.arterial1", "tree", "arterial1", "both", 9, 12, 16, "plant", 4, 0, sp),
        mk("tree.arterial2", "tree", "arterial2", "both", 8, 10, 14, "plant", 4, 0, sp),
        mk("tree.collector", "tree", "collector", "both", 7, 9, 12, "plant", 3.5, 0, sp),
        mk("tree.local", "tree", "local", "both", 6, 8, 11, "plant", 3, 0, sp),
        mk("bench.arterial1", "bench", "arterial1", "both", 40, 60, 90, "plant", 4),
        mk("bench.arterial2", "bench", "arterial2", "both", 40, 55, 80, "plant", 4),
        mk("bench.collector", "bench", "collector", "stagger", 50, 70, 100, "plant", 4),
        mk("bin.arterial1", "bin", "arterial1", "both", 50, 70, 100, "plant", 3),
        mk("bin.arterial2", "bin", "arterial2", "both", 50, 70, 100, "plant", 3),
        mk("bollard.arterial1", "bollard", "arterial1", "both", 6, 8, 12, "curb", 2, 0.55),
        mk("bollard.arterial2", "bollard", "arterial2", "both", 6, 8, 12, "curb", 2, 0.55),
    };
  }();
  return v;
}
double prop_prio(const std::string& k) {
  if (k == "signal" || k == "sign") return 0;
  if (k == "lamp") return 1;
  if (k == "tree") return 2;
  if (k == "bench") return 3;
  if (k == "bin") return 4;
  if (k == "bollard") return 5;
  return 9;
}

std::optional<double> lat_for(const PropRule& rule, const double* sec, bool right, double rad) {
  if (rule.band == "median")
    return sec[sec::kOneWay] < 0.5 && sec[sec::kMed] >= 1.0 && sec[sec::kMed] / 2 >= rad + 0.15 ? std::optional<double>(0) : std::nullopt;
  const Edges e = side_edges(sec, right);
  if (rule.band == "plant") { const double w = e.e5 - e.e4; return w >= 2 * rad + 0.2 ? std::optional<double>(e.e4 + w / 2) : std::nullopt; }
  if (rule.band == "walk") { const double w = e.e4 - e.e3; return w >= 2 * rad + 1.2 ? std::optional<double>(e.e3 + w / 2) : std::nullopt; }
  if (rule.band == "curb") { const double w = e.e4 - e.e3; return w >= rule.offset + rad + 1.4 ? std::optional<double>(e.e3 + js::max(rule.offset, 0.5)) : std::nullopt; }
  const double l = e.e3 + rule.offset;
  return l + rad <= e.e5 && e.e5 > e.e3 ? std::optional<double>(l) : std::nullopt;
}

std::optional<Layout> layout(double l, double mn, double target, double mx) {
  double n = js::max(1, js::round(l / target)), g = l / n;
  for (int k = 0; k < 64 && n > 1 && g < mn; ++k) { n--; g = l / n; }
  for (int k = 0; k < 64 && g > mx; ++k) { n++; g = l / n; }
  if (n == 1 && l < mn * 0.6) return std::nullopt;
  return Layout{static_cast<int>(n), g};
}

PropsResult junction_props(PlaceCtx& ctx, const JunctionGeom& j, const std::vector<SightAxis>& axes) {
  Placer pl(ctx, axes);
  const double seed = ctx.src.seed;
  auto rank_ri = [&](const std::string& rid) { return rank_of(ctx.roads[static_cast<std::size_t>(ctx.byId.at(rid))].cls); };
  const bool stop = j.arms.size() >= 3 || j.kind == "roundabout";
  double maxRank = -js::kInf;
  for (const auto& a : j.arms) maxRank = js::max(maxRank, rank_ri(a.roadId));
  for (std::size_t ai = 0; ai < j.arms.size(); ++ai) {
    const auto& a = j.arms[ai];
    const auto rio = ctx.road_index(a.roadId);
    if (!rio) continue;
    const int ri = *rio;
    const auto& r = ctx.roads[static_cast<std::size_t>(ri)];
    const bool signal = !j.crosswalks.empty();
    bool lower = false;
    for (const auto& b : j.arms) if (rank_ri(b.roadId) < maxRank) lower = true;
    if (r.cls == "expressway" || (!signal && !stop) || (!signal && rank_of(r.cls) == maxRank && lower)) continue;
    const std::string side = a.dir == 1 ? "left" : "right";
    const double s = a.sNode + a.dir * (a.trim + (signal ? 4.4 : 2.0));
    if (s < 1 || s > r.length - 1) continue;
    const auto p = point_at(r, s);
    const Edges e = side_edges(p.sec, side == "right");
    const std::string kind = signal ? "signal" : "sign";
    const std::string id = kind + "." + j.id + "." + js::num(static_cast<double>(ai));
    if (e.e4 - e.e3 < 1.2) {
      pl.rej.push_back({"junction." + kind, kind, r.id, side, s, "no-sidewalk", "보도가 좁아 놓을 수 없다"});
      continue;
    }
    Rng rng = rng_for(seed, {"prop", id});
    const auto f = foot_for(kind, PropRule{}, rng);
    const auto res = pl.attempt(id, "road:" + r.id, "junction." + kind, kind, ri, side, s, e.e3 + (signal ? 0.7 : 0.6), f.asset, f.foot, 1, rng);
    if (const auto* code = std::get_if<std::string>(&res)) {
      pl.rej.push_back({"junction." + kind, kind, r.id, side, s, *code, j.id + " 접근로 " + r.id + " 의 " + kind + " 를 놓지 못했다"});
    } else {
      const auto t = point_at(r, a.sNode + a.dir * 8);
      const auto p0 = point_at(r, a.sNode);
      const double ux = t.x - p0.x, uz = t.z - p0.z;
      pl.props[std::get<std::size_t>(res)].rot = r2(jsmath::atan2(ux, uz) / kRad);
    }
  }
  return {std::move(pl.props), std::move(pl.rej)};
}
std::vector<PropRule> rules_by_prio(std::vector<PropRule> rules) {
  std::stable_sort(rules.begin(), rules.end(), [](const PropRule& a, const PropRule& b) {
    return (a.prio ? *a.prio : prop_prio(a.kind)) - (b.prio ? *b.prio : prop_prio(b.kind)) < 0;
  });
  return rules;
}
PropsResult road_props(PlaceCtx& ctx, int ri, const std::vector<PropRule>& rules, const std::vector<const DoorIv*>& doors, const std::vector<Interval>& drives,
                       const std::vector<SightAxis>& axes) {
  Placer pl(ctx, axes);
  const double seed = ctx.src.seed;
  struct Raw { double s0, s1; bool clr; };
  const auto& r = ctx.roads[static_cast<std::size_t>(ri)];
  static const std::vector<ArmIv> kNone;
  const auto ait = ctx.arms.find(ri);
  const auto& arms = ait == ctx.arms.end() ? kNone : ait->second;
  auto raw_for = [&](const std::string& side) {
    std::vector<Raw> out;
    for (const auto* d : doors) if (d->side == side) out.push_back({d->s - d->half, d->s + d->half, true});
    for (const auto& d : drives) if (d.side == side || d.side == "both") out.push_back({d.s0, d.s1, false});
    for (const auto& rs : ctx.opts.reserve)
      if (rs.road == r.id && (rs.side.empty() || rs.side == "both" || rs.side == side)) out.push_back({rs.s0, rs.s1, false});
    return out;
  };
  const std::vector<Raw> rawL = raw_for("left"), rawR = raw_for("right");
  for (const auto& rule : rules) {
    if (rule.roadClass != r.cls) continue;
    const std::string& kind = rule.kind;
    std::vector<std::string> sides;
    if (rule.side == "median") sides = {"median"};
    else if (rule.side == "left") sides = {"left"};
    else if (rule.side == "right") sides = {"right"};
    else sides = {"left", "right"};
    const bool stagger = rule.side == "stagger";
    const auto& sp = rule.spacing;
    const double mult = stagger ? 2 : 1;
    for (const auto& side : sides) {
      const bool right = side != "left";
      Rng probe = rng_for(seed, {"probe", rule.id});
      const auto fp = foot_for(kind, rule, probe);
      const double rad = kind == "tree" ? 0.35 : (fp.foot.rect ? fp.foot.hd : fp.foot.r);
      std::vector<Iv2> forb;
      for (const auto& a : arms) forb.push_back({a.s0 - rule.clearance, a.s1 + rule.clearance});
      if (side != "median") {
        for (const auto& f : side == "left" ? rawL : rawR) forb.push_back({f.s0 - (f.clr ? rule.clearance : 0), f.s1 + (f.clr ? rule.clearance : 0)});
      } else {
        for (const auto& f : rawL) if (!f.clr) forb.push_back({f.s0, f.s1});
        for (const auto& f : rawR) if (!f.clr) forb.push_back({f.s0, f.s1});
      }
      const auto fm = merge_iv(std::move(forb));
      std::vector<Iv2> runs;
      double a = -1;
      std::size_t k = 0;
      for (int i = 0; i < r.n; ++i) {
        const std::size_t iu = static_cast<std::size_t>(i);
        const double s = r.s[iu];
        while (k < fm.size() && fm[k][1] < s) k++;
        const auto& seg = r.segs[r.segIdx[iu]];
        const bool ok = seg.kind == "ground" && seg.layer == 0 && !(k < fm.size() && s >= fm[k][0]) && lat_for(rule, r.sec.data() + iu * 9, right, rad).has_value();
        if (ok) { if (a < 0) a = s; }
        else if (a >= 0) { runs.push_back({a, r.s[iu - 1]}); a = -1; }
      }
      if (a >= 0) runs.push_back({a, r.s[static_cast<std::size_t>(r.n - 1)]});
      int seq = 0;
      const std::string sideKey = side == "median" ? "m" : side.substr(0, 1);
      for (const auto& run : runs) {
        const double sa = run[0], sb = run[1];
        const auto lay = layout(sb - sa, sp.min * mult, sp.target * mult, sp.max * mult);
        if (!lay) continue;
        std::vector<double> pos;
        if (stagger && side == "right") { for (int q = 0; q < lay->n - 1; ++q) pos.push_back(sa + lay->g * (q + 1)); }
        else for (int q = 0; q < lay->n; ++q) pos.push_back(sa + lay->g * (q + 0.5));
        const double slack = js::min(3, js::max(0, js::min(lay->g - sp.min * mult, sp.max * mult - lay->g) / 2));
        for (const double s0 : pos) {
          const std::string id = rule.id + "." + r.id + "." + sideKey + "." + js::num(seq++);
          Rng rng = rng_for(seed, {"prop", id});
          const auto f = foot_for(kind, rule, rng);
          std::string res = "none", first;
          bool placed = false;
          std::vector<double> shifts{0};
          for (double d = 0.5; d <= slack + 1e-9 && shifts.size() < 9; d += 0.5) { shifts.push_back(d); shifts.push_back(-d); }
          for (const double d : shifts) {
            const double s = s0 + d;
            if (s < sa + 0.3 || s > sb - 0.3) continue;
            const auto lat = lat_for(rule, point_at(r, s).sec.data(), right, rad);
            if (!lat) { res = "no-room"; continue; }
            const auto rr = pl.attempt(id, "road:" + r.id, rule.id, kind, ri, side, s, *lat, f.asset, f.foot, f.scale, rng);
            if (std::holds_alternative<std::size_t>(rr)) { placed = true; break; }
            res = std::get<std::string>(rr);
            if (first.empty()) first = res;
          }
          if (!placed) {
            const std::string code = first.empty() ? res : first;
            pl.rej.push_back({rule.id, kind, r.id, side, r2(s0), code, rule.id + " @" + r.id + ":" + js::num(r2(s0)) + " " + side + ": " + code});
          }
        }
      }
    }
  }
  return {std::move(pl.props), std::move(pl.rej)};
}
PropsResult place_props(PlaceCtx& ctx, const PropsIn& inp) {
  PropsResult out;
  auto add = [&](PropsResult r) {
    out.props.insert(out.props.end(), std::make_move_iterator(r.props.begin()), std::make_move_iterator(r.props.end()));
    out.rej.insert(out.rej.end(), std::make_move_iterator(r.rej.begin()), std::make_move_iterator(r.rej.end()));
  };
  for (const auto& j : ctx.juncs) add(junction_props(ctx, j, *inp.axes));
  const auto rules = rules_by_prio(*inp.rules);
  std::vector<std::vector<const DoorIv*>> doors(ctx.roads.size());
  for (const auto& d : *inp.doors) doors[static_cast<std::size_t>(d.ri)].push_back(&d);
  static const std::vector<Interval> kNone;
  for (std::size_t ri = 0; ri < ctx.roads.size(); ++ri) {
    const auto dit = inp.drives->find(static_cast<int>(ri));
    add(road_props(ctx, static_cast<int>(ri), rules, doors[ri], dit == inp.drives->end() ? kNone : dit->second, *inp.axes));
  }
  return out;
}
}  // namespace prism::city
