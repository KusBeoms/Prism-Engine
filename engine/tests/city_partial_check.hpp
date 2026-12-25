#pragma once
// 부분 생성(PartialBuild)과 통째 생성을 견주고, 무작위 편집을 만드는 시험 도구
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "prism/city/city_build.hpp"
#include "prism/city/partial_build.hpp"
#include "prism/city/preview_mesh.hpp"
#include "prism/city/validate.hpp"

namespace city_check {
using namespace prism::city;

struct Full {  // 통째로 만든 기준
  CitySource src;
  CityBuildResult out;
  PreviewMesh mesh;
  std::map<CellKey, PreviewCell> cells;
};
inline std::unique_ptr<Full> build_full(const Json& city) {
  auto f = std::make_unique<Full>();
  f->src = read_source(city, false);
  f->out = build_city(f->src);
  f->mesh = preview_mesh(f->out, &city["terrain"]);
  f->cells = split_cells(f->mesh, PartialBuild::kCell);
  f->out.base.compiled.erase("ribbons");
  return f;
}
struct Partial {
  CitySource src;
  CityBuildResult out;
  PreviewMesh mesh;
  std::map<CellKey, PreviewCell> cells;
  CellDiff diff;
  std::unique_ptr<PartialBuild> build = std::make_unique<PartialBuild>(src, out, mesh, cells);
};

inline bool same_bits(const std::vector<double>& a, const std::vector<double>& b) { return a.size() == b.size() && (a.empty() || !std::memcmp(a.data(), b.data(), a.size() * 8)); }
inline std::string first_diff(const Json& a, const Json& b, const std::string& at, int depth = 0) {
  if (a.stringify() == b.stringify()) return {};
  if (depth < 6 && a.is_obj() && b.is_obj()) {
    if (a.obj().size() != b.obj().size()) return at + " 열쇠 수 " + std::to_string(a.obj().size()) + " / " + std::to_string(b.obj().size());
    for (std::size_t i = 0; i < a.obj().size(); ++i) {
      if (a.obj()[i].first != b.obj()[i].first) return at + " 열쇠 " + a.obj()[i].first + " / " + b.obj()[i].first;
      if (auto d = first_diff(a.obj()[i].second, b.obj()[i].second, at + "." + a.obj()[i].first, depth + 1); !d.empty()) return d;
    }
  }
  if (depth < 6 && a.is_arr() && b.is_arr()) {
    const std::size_t n = std::min(a.arr().size(), b.arr().size());
    for (std::size_t i = 0; i < n; ++i)
      if (auto d = first_diff(a.arr()[i], b.arr()[i], at + "[" + std::to_string(i) + "]", depth + 1); !d.empty())
        return d + " (줄 수 " + std::to_string(a.arr().size()) + " / " + std::to_string(b.arr().size()) + ")";
    return at + " 줄 수 " + std::to_string(a.arr().size()) + " / " + std::to_string(b.arr().size());
  }
  return at + ": " + a.stringify().substr(0, 300) + " / " + b.stringify().substr(0, 300);
}
/** 다른 곳을 글로. 모두 같으면 빈 글. a 부분 생성, b 통째 생성 */
inline std::string compare(Partial& a, const Full& b) {
  a.build->complete();
  const auto &x = a.out, &y = b.out;
  if (auto d = first_diff(x.base.compiled, y.base.compiled, "compiled"); !d.empty()) return d;
  const auto &p = x.base.debug, &q = y.base.debug;
  if (!same_bits(p.terrainPre.h, q.terrainPre.h) || p.terrainPre.road != q.terrainPre.road) return "terrainPre";
  if (!same_bits(p.terrainFinal.h, q.terrainFinal.h) || p.terrainFinal.road != q.terrainFinal.road) return "terrainFinal";
  if (p.base_lo != q.base_lo || p.base_hi != q.base_hi) return "base_lo/hi";
  if (p.roads.size() != q.roads.size() || p.junctions.size() != q.junctions.size()) return "debug roads/junctions 수";
  auto rej = [](const std::vector<Rej>& r, const std::vector<Rej>& s, const char* name) -> std::string {
    for (std::size_t i = 0; i < std::max(r.size(), s.size()); ++i) {
      const auto t = [&](const std::vector<Rej>& v) { return i < v.size() ? v[i].owner + "|" + v[i].code + "|" + v[i].msg : std::string("없음"); };
      if (t(r) != t(s)) return std::string(name) + "[" + std::to_string(i) + "] " + t(r) + " / " + t(s);
    }
    return {};
  };
  if (auto d = rej(x.rejected, y.rejected, "rejected"); !d.empty()) return d;
  if (auto d = rej(x.base.rejected, y.base.rejected, "base.rejected"); !d.empty()) return d;
  if (auto d = rej(x.base.warnings, y.base.warnings, "warnings"); !d.empty()) return d;
  if (p.pads.size() != q.pads.size()) return "pads 수";
  for (std::size_t i = 0; i < p.pads.size(); ++i) {
    const auto &r = p.pads[i], &s = q.pads[i];
    if (r.id != s.id || r.cx != s.cx || r.cz != s.cz || r.hw != s.hw || r.hd != s.hd || r.rot != s.rot || r.y != s.y) return "pads " + r.id + " / " + s.id;
  }
  auto num = [](const char* n, double r, double s) { return r == s ? std::string() : std::string(n) + " " + std::to_string(r) + " / " + std::to_string(s); };
#define PRISM_SAME(f) \
  if (auto d = num(#f, double(x.f), double(y.f)); !d.empty()) return d
  PRISM_SAME(base.stats.roadsIn); PRISM_SAME(base.stats.roadsOut); PRISM_SAME(base.stats.roadsRejected); PRISM_SAME(base.stats.roadLengthM);
  PRISM_SAME(base.stats.junctions); PRISM_SAME(base.stats.ribbonChunks); PRISM_SAME(base.stats.ribbonVertices); PRISM_SAME(base.stats.ribbonTriangles);
  PRISM_SAME(base.stats.overflow);
  PRISM_SAME(place.lotsTried); PRISM_SAME(place.lotsAccepted); PRISM_SAME(place.lotsBuilt); PRISM_SAME(place.buildings); PRISM_SAME(place.props);
  PRISM_SAME(place.propRejected); PRISM_SAME(place.treesStreet); PRISM_SAME(place.treesZone); PRISM_SAME(place.treesEdge); PRISM_SAME(place.parking);
  PRISM_SAME(place.colliders); PRISM_SAME(place.padDevMax); PRISM_SAME(place.graph.nodes); PRISM_SAME(place.graph.edges);
  PRISM_SAME(place.graph.stitchedPed); PRISM_SAME(place.graph.stitchedCar); PRISM_SAME(place.graph.doorUnreachable);
#undef PRISM_SAME
  if (x.base.stats.verticesBySurface != y.base.stats.verticesBySurface) return "verticesBySurface";
  const auto &m = a.mesh, &n = b.mesh;
  if (m.min_x != n.min_x || m.min_z != n.min_z || m.max_x != n.max_x || m.max_z != n.max_z) return "mesh 범위";
  const std::array<int, 7> mc{m.buildings, m.props, m.trees, m.ribbon_triangles, m.grass, m.painted_trees, m.foliage_capped}, nc{n.buildings, n.props, n.trees, n.ribbon_triangles, n.grass, n.painted_trees, n.foliage_capped};
  for (std::size_t i = 0; i < mc.size(); ++i) if (mc[i] != nc[i]) return "mesh 수 " + std::to_string(i) + ": " + std::to_string(mc[i]) + " / " + std::to_string(nc[i]);
  for (const auto& [k, c] : b.cells) {
    const std::string at = "칸 " + std::to_string(k.first) + "," + std::to_string(k.second);
    const auto it = a.cells.find(k);
    if (it == a.cells.end()) return at + " 없음";
    const auto &u = it->second.triangles, &v = c.triangles;
    if (u.size() != v.size() || std::memcmp(u.data(), v.data(), u.size() * sizeof(PreviewVertex))) {
      std::size_t i = 0;
      while (i < std::min(u.size(), v.size()) && !std::memcmp(&u[i], &v[i], sizeof(PreviewVertex))) ++i;
      return at + " 삼각형 " + std::to_string(u.size()) + " / " + std::to_string(v.size()) + ", 처음 다른 점 " + std::to_string(i);
    }
    if (it->second.hash != c.hash) return at + " 해시";
  }
  if (a.cells.size() != b.cells.size()) return "남은 칸 " + std::to_string(a.cells.size()) + " / " + std::to_string(b.cells.size());
  return {};
}
inline std::string compare_diff(const CellDiff& a, const std::map<CellKey, PreviewCell>& before, const std::map<CellKey, PreviewCell>& after) {
  const CellDiff b = diff_cells(before, after);
  if (a.changed != b.changed) return "diff.changed " + std::to_string(a.changed.size()) + " / " + std::to_string(b.changed.size());
  if (a.removed != b.removed) return "diff.removed " + std::to_string(a.removed.size()) + " / " + std::to_string(b.removed.size());
  if (a.total != b.total) return "diff.total";
  return {};
}

// ── 무작위 편집 ──
struct Editor {
  std::mt19937 rng;
  double x0 = -200, z0 = -200, x1 = 200, z1 = 200;
  int next = 0;
  std::string what;
  explicit Editor(unsigned seed, const Json& city) : rng(seed) {
    x0 = z0 = 1e9, x1 = z1 = -1e9;
    for (const auto& p : city["bounds"].arr()) x0 = std::min(x0, p[0].as_num()), x1 = std::max(x1, p[0].as_num()), z0 = std::min(z0, p[1].as_num()), z1 = std::max(z1, p[1].as_num());
  }
  // 분포는 라이브러리마다 다르니 직접 셈한다
  double real(double a, double b) { return a + (b - a) * (double(rng()) / 4294967296.0); }
  int pick(int n) { return int(rng() % unsigned(n)); }
  double cm(double v) { return std::round(v * 100) / 100; }
  Json pt(double x, double z) {
    Json p = Json::array();
    p.push(cm(x)), p.push(cm(z));
    return p;
  }
  static Json& at(Json& o, const char* k) {
    for (auto& [n, v] : o.obj()) if (n == k) return v;
    return o.set(k, Json::array());
  }
  Json stroke(int n, double step) {
    Json pts = Json::array();
    double x = real(x0 + 5, x1 - 5), z = real(z0 + 5, z1 - 5);
    for (int i = 0; i < n; ++i) pts.push(pt(x, z)), x = std::clamp(x + real(-step, step), x0 + 1, x1 - 1), z = std::clamp(z + real(-step, step), z0 + 1, z1 - 1);
    return pts;
  }
  /** 편집 하나를 한 판. 검증에 걸리면 다시 고른다 */
  Json edit(const Json& city) {
    for (int k = 0; k < 40; ++k) {
      Json c = city;
      if (try_edit(c) && validate_city_source(c).ok) return c;
    }
    what = "없음";
    return city;
  }
  bool try_edit(Json& c) {
    Json* terrain = nullptr;
    Json* roads = nullptr;
    for (auto& [n, v] : c.obj()) {
      if (n == "terrain") terrain = &v;
      if (n == "roads") roads = &v;
    }
    auto& edits = at(*terrain, "edits").arr();
    const std::string id = "t" + std::to_string(++next);
    Json e = Json::object();
    static const char* const classes[] = {"local", "local", "collector", "arterial2", "arterial1"};
    switch (pick(17)) {
      case 0: case 1: case 2: {
        static const char* const modes[] = {"raise", "lower", "flatten", "smooth"};
        what = "붓";
        e.set("kind", "brush"), e.set("id", id), e.set("mode", modes[pick(4)]), e.set("r", cm(real(3, 30))), e.set("strength", cm(real(0.2, 1)));
        if (pick(2)) e.set("amount", cm(real(0.2, 4)));
        e.set("pts", stroke(1 + pick(6), 15));
        edits.push_back(std::move(e));
        return true;
      }
      case 3:
        what = "평평한 자리";
        e.set("kind", "pad"), e.set("id", id), e.set("x", cm(real(x0, x1))), e.set("z", cm(real(z0, z1))), e.set("r", cm(real(5, 30))), e.set("falloff", cm(real(0, 20)));
        edits.push_back(std::move(e));
        return true;
      case 4:
        what = "길 내기";
        e.set("kind", "path"), e.set("id", id), e.set("pts", stroke(2 + pick(3), 60)), e.set("width", cm(real(2, 10))), e.set("cut", 2), e.set("fill", 2);
        edits.push_back(std::move(e));
        return true;
      case 5: {
        if (roads->arr().empty()) return false;
        what = "회랑";
        e.set("kind", "corridor"), e.set("id", id), e.set("roadId", (*roads)[std::size_t(pick(int(roads->size())))].str("id")), e.set("cut", cm(real(0, 5))), e.set("fill", cm(real(0, 5))), e.set("shoulder", cm(real(0, 4)));
        edits.push_back(std::move(e));
        return true;
      }
      case 6:
        what = "편집 지우기";
        if (edits.empty()) return false;
        edits.erase(edits.begin() + pick(int(edits.size())));
        return true;
      case 7: {
        what = "칠하기";
        static const char* const layers[] = {"dirt", "grass", "rock", "clear"};
        e.set("id", id), e.set("layer", layers[pick(4)]), e.set("pts", stroke(1 + pick(4), 20)), e.set("r", cm(real(3, 20))), e.set("strength", cm(real(0.3, 1)));
        at(*terrain, "paint").push(std::move(e));
        return true;
      }
      case 8: {
        what = "풀·나무";
        e.set("id", id), e.set("kind", pick(2) ? "grass" : "tree"), e.set("pts", stroke(1 + pick(4), 20)), e.set("r", cm(real(3, 15))), e.set("density", cm(real(0.2, 1)));
        at(*terrain, "foliage").push(std::move(e));
        return true;
      }
      case 9: case 10: {  // 도로 점 옮기기
        what = "도로 점 옮기기";
        if (roads->arr().empty()) return false;
        Json& r = roads->arr()[std::size_t(pick(int(roads->size())))];
        auto& pts = at(r, "pts").arr();
        Json& p = pts[std::size_t(pick(int(pts.size())))];
        const double far = pick(3) ? 6 : 40;
        p = pt(std::clamp(p[0].as_num() + real(-far, far), x0 + 1, x1 - 1), std::clamp(p[1].as_num() + real(-far, far), z0 + 1, z1 - 1));
        what += " " + r.str("id");
        return true;
      }
      case 11: case 12: {
        what = "도로 놓기";
        e.set("id", "r" + id), e.set("cls", classes[pick(5)]), e.set("curve", pick(2) ? "line" : "catmull");
        Json pts = Json::array();
        const int n = 2 + pick(3);
        double x = real(x0 + 10, x1 - 10), z = real(z0 + 10, z1 - 10), a = real(0, 6.28);
        for (int i = 0; i < n; ++i) {
          pts.push(pt(std::clamp(x, x0 + 1, x1 - 1), std::clamp(z, z0 + 1, z1 - 1)));
          const double d = real(30, 130);
          a += real(-0.5, 0.5), x += std::cos(a) * d, z += std::sin(a) * d;
        }
        e.set("pts", std::move(pts));
        if (pick(4) == 0) e.set("oneWay", true);
        auto& list = roads->arr();
        list.insert(list.begin() + pick(int(list.size()) + 1), std::move(e));
        return true;
      }
      case 13:
        what = "도로 지우기";
        if (roads->arr().size() < 3) return false;
        roads->arr().erase(roads->arr().begin() + pick(int(roads->size())));
        return true;
      case 14: {
        what = "도로 등급";
        if (roads->arr().empty()) return false;
        roads->arr()[std::size_t(pick(int(roads->size())))].set("cls", classes[pick(5)]);
        return true;
      }
      case 15: {
        what = "단면";
        if (roads->arr().empty()) return false;
        e.set("walk", cm(real(1.5, 5))), e.set("lanes", 1 + pick(4)), e.set("parkR", pick(2) ? 2.5 : 0);
        roads->arr()[std::size_t(pick(int(roads->size())))].set("lanes", std::move(e));
        return true;
      }
      default: {
        what = "편집 고치기";
        if (edits.empty()) return false;
        Json& x = edits[std::size_t(pick(int(edits.size())))];
        if (x.has("r")) x.set("r", cm(real(3, 30)));
        else if (x.has("cut")) x.set("cut", cm(real(0, 5)));
        return true;
      }
    }
  }
};
}  // namespace city_check
