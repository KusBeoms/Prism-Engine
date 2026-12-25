#include "prism/city/junctions.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <unordered_map>
#include <unordered_set>

namespace prism::city {
namespace {
struct Cand { int layer; double x, z; std::vector<Member> members; int nodeIdx; };
int layer_at(const RoadGeo& r, std::size_t i) { return r.segs[r.segIdx[i]].layer; }
bool is_ramp(const RoadGeo& r, std::size_t i) { return kind_code(r.segs[r.segIdx[i]].kind) == 3; }

std::vector<Cluster> merge_cands(const std::vector<Cand>& cands, const std::vector<RoadGeo>& roads, const std::vector<NodeSource>& nodes) {
  const std::size_t n = cands.size();
  std::vector<std::size_t> par(n);
  for (std::size_t i = 0; i < n; ++i) par[i] = i;
  auto find = [&](std::size_t i) { while (par[i] != i) { par[i] = par[par[i]]; i = par[i]; } return i; };
  std::vector<std::size_t> sorted(n);
  for (std::size_t i = 0; i < n; ++i) sorted[i] = i;
  std::stable_sort(sorted.begin(), sorted.end(), [&](std::size_t a, std::size_t b) {
    const auto& A = cands[a];
    const auto& B = cands[b];
    if (A.layer != B.layer) return A.layer < B.layer;
    if (A.x != B.x) return A.x < B.x;
    return A.z < B.z;
  });
  for (std::size_t a = 0; a < n; ++a)
    for (std::size_t b = a + 1; b < n; ++b) {
      const auto& ca = cands[sorted[a]];
      const auto& cb = cands[sorted[b]];
      if (cb.layer != ca.layer) break;
      if (cb.x - ca.x > kNodeMergeR) break;
      const double d = js::hypot(ca.x - cb.x, ca.z - cb.z);
      const double lim = ca.nodeIdx >= 0 || cb.nodeIdx >= 0 ? kNodeMergeR : kClusterR;
      if (d <= lim && !(ca.nodeIdx >= 0 && cb.nodeIdx >= 0 && ca.nodeIdx != cb.nodeIdx)) par[find(sorted[a])] = find(sorted[b]);
    }
  std::vector<std::size_t> order;
  std::unordered_map<std::size_t, std::vector<const Cand*>> groups;
  for (std::size_t i = 0; i < n; ++i) {
    const std::size_t g = find(i);
    auto it = groups.find(g);
    if (it == groups.end()) { order.push_back(g); groups[g] = {&cands[i]}; }
    else it->second.push_back(&cands[i]);
  }
  std::vector<Cluster> out;
  for (std::size_t gk : order) {
    const auto& g = groups[gk];
    const Cand* node = nullptr;
    for (const Cand* c : g) if (c->nodeIdx >= 0) { node = c; break; }
    const NodeSource* nd = node ? &nodes[static_cast<std::size_t>(node->nodeIdx)] : nullptr;
    double cx, cz;
    if (nd) { cx = nd->at[0]; cz = nd->at[1]; }
    else {
      double sx = 0, sz = 0;
      for (const Cand* c : g) { sx += c->x; sz += c->z; }
      cx = sx / static_cast<double>(g.size()); cz = sz / static_cast<double>(g.size());
    }
    std::map<int, std::pair<double, double>> best;  // ri → (s, d), 정렬된 키
    for (const Cand* c : g)
      for (const auto& m : c->members) {
        const auto p = point_at(roads[static_cast<std::size_t>(m.ri)], m.s);
        const double d = js::hypot(p.x - cx, p.z - cz);
        auto it = best.find(m.ri);
        if (it == best.end() || d < it->second.second) best[m.ri] = {m.s, d};
      }
    std::vector<Member> members;
    for (const auto& [ri, v] : best) members.push_back({ri, v.first});
    if (members.empty() || (members.size() == 1 && !nd)) continue;
    Cluster cl;
    cl.id = nd ? nd->id : ""; cl.kind = nd ? nd->kind : "cross"; cl.layer = g[0]->layer; cl.x = cx; cl.z = cz;
    cl.y = nd && nd->y ? *nd->y : 0;
    if (nd) cl.nodeId = nd->id;
    cl.members = std::move(members);
    out.push_back(std::move(cl));
  }
  std::stable_sort(out.begin(), out.end(), [](const Cluster& a, const Cluster& b) {
    if (a.layer != b.layer) return a.layer < b.layer;
    if (a.x != b.x) return a.x < b.x;
    return a.z < b.z;
  });
  int autoN = 0;
  for (auto& c : out) if (c.id.empty()) c.id = "auto" + std::to_string(autoN++) + "@" + js::num(c.layer);
  return out;
}
}  // namespace

std::vector<Cluster> detect_clusters(const std::vector<RoadGeo>& roads, const std::vector<NodeSource>& nodes,
                                     const std::vector<RampSource>& ramps, std::vector<Rej>& warn, const std::array<double, 4>* window) {
  auto outside = [&](const RoadGeo& r, std::size_t i) {
    if (!window) return false;
    const auto& w = *window;
    return js::max(r.x[i], r.x[i + 1]) < w[0] || js::min(r.x[i], r.x[i + 1]) > w[2] || js::max(r.z[i], r.z[i + 1]) < w[1] || js::min(r.z[i], r.z[i + 1]) > w[3];
  };
  std::vector<Cand> cands;
  std::unordered_map<std::string, int> byId;
  for (std::size_t i = 0; i < roads.size(); ++i) byId[roads[i].id] = static_cast<int>(i);
  SpatialHash<int> hash(32);
  std::vector<std::pair<int, int>> segRef;
  for (std::size_t ri = 0; ri < roads.size(); ++ri) {
    const auto& r = roads[ri];
    for (std::size_t i = 0; i + 1 < static_cast<std::size_t>(r.n); ++i) {
      if (outside(r, i)) continue;
      segRef.emplace_back(static_cast<int>(ri), static_cast<int>(i));
      hash.insert(r.x[i], r.z[i], r.x[i + 1], r.z[i + 1], static_cast<int>(segRef.size() - 1));
    }
  }
  std::unordered_set<std::string> seen;
  for (std::size_t ai = 0; ai < roads.size(); ++ai) {
    const auto& a = roads[ai];
    for (std::size_t i = 0; i + 1 < static_cast<std::size_t>(a.n); ++i) {
      if (outside(a, i)) continue;
      const int la = layer_at(a, i);
      if (is_ramp(a, i)) continue;
      const P2 pa{a.x[i], a.z[i]}, pb{a.x[i + 1], a.z[i + 1]};
      for (int k : uniq(hash.query(js::min(pa[0], pb[0]) - 0.1, js::min(pa[1], pb[1]) - 0.1, js::max(pa[0], pb[0]) + 0.1, js::max(pa[1], pb[1]) + 0.1))) {
        const auto [bi, jj] = segRef[static_cast<std::size_t>(k)];
        if (bi <= static_cast<int>(ai)) continue;
        const auto& b = roads[static_cast<std::size_t>(bi)];
        const auto j = static_cast<std::size_t>(jj);
        if (layer_at(b, j) != la || is_ramp(b, j)) continue;
        const std::string key = std::to_string(ai) + "," + std::to_string(i) + "," + std::to_string(bi) + "," + std::to_string(j);
        if (!seen.insert(key).second) continue;
        const auto h = seg_intersect(pa, pb, {b.x[j], b.z[j]}, {b.x[j + 1], b.z[j + 1]}, 1e-6);
        if (!h) continue;
        cands.push_back({la, h->x, h->z, {{static_cast<int>(ai), a.s[i] + h->t * (a.s[i + 1] - a.s[i])}, {bi, b.s[j] + h->u * (b.s[j + 1] - b.s[j])}}, -1});
      }
    }
    for (int endI : {0, a.n - 1}) {
      const auto end = static_cast<std::size_t>(endI);
      const std::size_t ea = endI == 0 ? 0 : static_cast<std::size_t>(a.n - 2);
      if (is_ramp(a, ea)) continue;
      const int la = layer_at(a, ea);
      struct B { double d, s, x, z; };
      std::map<int, B> best;
      for (int k : uniq(hash.query(a.x[end] - kEndSnap, a.z[end] - kEndSnap, a.x[end] + kEndSnap, a.z[end] + kEndSnap))) {
        const auto [bi, jj] = segRef[static_cast<std::size_t>(k)];
        if (bi == static_cast<int>(ai)) continue;
        const auto& b = roads[static_cast<std::size_t>(bi)];
        const auto j = static_cast<std::size_t>(jj);
        if (layer_at(b, j) != la || is_ramp(b, j)) continue;
        const double dx = b.x[j + 1] - b.x[j], dz = b.z[j + 1] - b.z[j], l2 = dx * dx + dz * dz;
        const double f = l2 > 1e-12 ? js::min(1, js::max(0, ((a.x[end] - b.x[j]) * dx + (a.z[end] - b.z[j]) * dz) / l2)) : 0;
        const double fx = b.x[j] + dx * f, fz = b.z[j] + dz * f, d = js::hypot(a.x[end] - fx, a.z[end] - fz);
        auto it = best.find(bi);
        if (d <= kEndSnap && (it == best.end() || d < it->second.d)) best[bi] = {d, b.s[j] + f * (b.s[j + 1] - b.s[j]), fx, fz};
      }
      for (const auto& [bi, v] : best) cands.push_back({la, v.x, v.z, {{static_cast<int>(ai), a.s[end]}, {bi, v.s}}, -1});
    }
  }
  std::unordered_map<std::string, std::vector<std::string>> rampRoads;
  for (const auto& rp : ramps)
    for (const auto* nid : {&rp.fromNode, &rp.toNode}) rampRoads[*nid].push_back(rp.road);
  for (std::size_t ni = 0; ni < nodes.size(); ++ni) {
    const auto& nd = nodes[ni];
    std::vector<std::string> all = nd.roads;
    if (auto it = rampRoads.find(nd.id); it != rampRoads.end()) all.insert(all.end(), it->second.begin(), it->second.end());
    std::vector<Member> members;
    for (const auto& rid : uniq(all)) {
      auto it = byId.find(rid);
      if (it == byId.end()) { warn.push_back({nd.id, "node-road-missing", "노드가 가리키는 도로 " + rid + " 가 없거나 거부되었다"}); continue; }
      const int ri = it->second;
      const auto& r = roads[static_cast<std::size_t>(ri)];
      const auto nr = nearest_on_road(r, nd.at[0], nd.at[1]);
      if (nr.dist > kNodeRoadR) { warn.push_back({nd.id, "node-road-far", "도로 " + rid + " 가 노드에서 " + js::to_fixed(nr.dist, 1) + "m 떨어져 있어 제외했다"}); continue; }
      const auto p = point_at(r, nr.s);
      const auto& sg = r.segs[static_cast<std::size_t>(p.seg)];
      const bool ramp = kind_code(sg.kind) == 3;
      if (!ramp && sg.layer != nd.layer) {
        warn.push_back({nd.id, "node-layer-mismatch", "도로 " + rid + " 는 이 위치에서 층 " + js::num(sg.layer) + " 인데 노드는 층 " + js::num(nd.layer) + " — 합치지 않는다"});
        continue;
      }
      members.push_back({ri, nr.s});
    }
    if (!members.empty()) cands.push_back({nd.layer, nd.at[0], nd.at[1], std::move(members), static_cast<int>(ni)});
  }
  return merge_cands(cands, roads, nodes);
}

void build_arms(Cluster& c, const std::vector<RoadGeo>& roads) {
  c.arms.clear();
  double sy = 0;
  for (const auto& m : c.members) {
    const auto& r = roads[static_cast<std::size_t>(m.ri)];
    const auto p0 = point_at(r, m.s);
    sy += p0.y;
    for (int dir : {1, -1}) {
      if (dir == 1 && m.s > r.length - 0.5) continue;
      if (dir == -1 && m.s < 0.5) continue;
      const auto q = point_at(r, m.s + dir * js::min(8, dir == 1 ? r.length - m.s : m.s));
      double ux = q.x - p0.x, uz = q.z - p0.z;
      const double l = js::orv(js::hypot(ux, uz), 1);
      ux /= l; uz /= l;
      const bool rightIsP = dir == 1;
      const Edges eP = side_edges(p0.sec.data(), rightIsP), eM = side_edges(p0.sec.data(), !rightIsP);
      Arm a;
      a.ri = m.ri; a.roadId = r.id; a.dir = dir; a.sNode = m.s; a.ox = p0.x; a.oy = p0.y; a.oz = p0.z; a.ux = ux; a.uz = uz;
      a.angle = jsmath::atan2(uz, ux); a.wP = eP.e3; a.wM = eM.e3; a.walkP = p0.sec[sec::kWalk]; a.walkM = p0.sec[sec::kWalk];
      a.lM0 = eM.e0; a.lM1 = eM.e1; a.oneWay = p0.sec[sec::kOneWay] > 0.5; a.cls = r.cls;
      a.layer = r.segs[static_cast<std::size_t>(p0.seg)].layer; a.trim = 0;
      c.arms.push_back(std::move(a));
    }
  }
  if (!c.members.empty()) c.y = sy / static_cast<double>(c.members.size());
  std::stable_sort(c.arms.begin(), c.arms.end(), [](const Arm& a, const Arm& b) {
    if (a.angle != b.angle) return a.angle < b.angle;
    return a.ri < b.ri;
  });
}
}  // namespace prism::city
