// city/city-validate.ts + city-validate-port.ts 이식. 입력은 JSON 파싱 결과 그대로(형이 어긋나도 된다).
// JS 의 undefined(키 없음)는 nullptr, null 은 Json Null 로 구분한다.
#include "prism/city/validate.hpp"
#include "prism/city/schema.hpp"

#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <functional>
#include <initializer_list>
#include <limits>
#include <map>
#include <optional>
#include <string_view>
#include <utility>

#include "prism/city/js.hpp"

namespace prism::city {
namespace {
using V = const Json*;
using P2v = std::array<double, 2>;
using List = std::initializer_list<std::string_view>;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double C = 20000, kHeight = 400, kRoadWidth = 80, kRot = 360, kMinSeg = 0.05, kCell = 5;
constexpr std::size_t kMaxErrors = 200;

constexpr List kRoadClasses = {"expressway", "arterial1", "arterial2", "collector", "local"};
constexpr List kSegKinds = {"ground", "bridge", "tunnel", "ramp"};
constexpr List kCurveKinds = {"line", "catmull"};
constexpr List kNodeKinds = {"junction", "signal", "roundabout", "endpoint", "bridgeEnd", "rampEnd"};
constexpr List kZoneUses = {"residential", "commercial", "office", "industrial", "civic", "park", "nature", "farm", "water"};
constexpr List kBuildingStyles = {"house", "shop", "apartment", "office", "highrise", "civic", "barn", "lodge", "landmark"};
constexpr List kAnchorKinds = {"spawn", "base", "portal", "bridgeEnd", "mountainRoadStart", "landmark", "stadium", "sign"};
constexpr List kParkingKinds = {"perpendicular", "parallel", "angled"};
constexpr List kPropKinds = {"lamp", "tree", "bench", "sign", "signal", "bin", "bollard"};
constexpr List kPropSides = {"both", "left", "right", "stagger", "median"};
constexpr List kGreenKinds = {"streetTree", "lawn", "forest", "shrub", "planter"};
constexpr List kShipKinds = {"container", "feeder"};
constexpr List kPortRectKinds = {"apron", "pier"};
constexpr List kPortBuildingKinds = {"warehouse", "office", "gatehouse"};
constexpr List kPortGuardPosts = {"gate", "pier", "gangway"};

V at(V o, std::string_view k) {
  if (!o || !o->is_obj()) return nullptr;
  for (const auto& kv : o->obj())
    if (kv.first == k) return &kv.second;
  return nullptr;
}
V idx(V a, std::size_t i) { return (a && a->is_arr() && i < a->arr().size()) ? &a->arr()[i] : nullptr; }
bool is_obj(V v) { return v && v->is_obj(); }
bool is_arr(V v) { return v && v->is_arr(); }
bool is_num(V v) { return v && v->is_num(); }
bool is_str(V v) { return v && v->is_str(); }
/** 산술용 값: JS 의 null→0, true/false→1/0, 수가 아닌 것→NaN */
double nv(V v) {
  if (!v) return kNaN;
  switch (v->type()) {
    case Json::Type::Number: return v->as_num();
    case Json::Type::Null: return 0;
    case Json::Type::Bool: return v->as_bool() ? 1 : 0;
    default: return kNaN;
  }
}
bool truthy(V v) {
  if (!v) return false;
  switch (v->type()) {
    case Json::Type::Null: return false;
    case Json::Type::Bool: return v->as_bool();
    case Json::Type::Number: return v->as_num() != 0 && !std::isnan(v->as_num());
    case Json::Type::String: return !v->as_str().empty();
    default: return true;
  }
}
std::string type_of(V v) {
  if (!v) return "undefined";
  switch (v->type()) {
    case Json::Type::Bool: return "boolean";
    case Json::Type::Number: return "number";
    case Json::Type::String: return "string";
    default: return "object";
  }
}
/** String(v) */
std::string js_string(V v) {
  if (!v) return "undefined";
  switch (v->type()) {
    case Json::Type::Null: return "null";
    case Json::Type::Bool: return v->as_bool() ? "true" : "false";
    case Json::Type::Number: return js::num(v->as_num());
    case Json::Type::String: return v->as_str();
    case Json::Type::Array: {
      std::string s;
      bool first = true;
      for (const auto& e : v->arr()) {
        if (!first) s += ',';
        first = false;
        if (!e.is_null()) s += js_string(&e);
      }
      return s;
    }
    default: return "[object Object]";
  }
}
std::string join(List l, std::string_view sep) {
  std::string s;
  bool first = true;
  for (auto x : l) {
    if (!first) s += sep;
    first = false;
    s += x;
  }
  return s;
}
bool in_list(V v, List l) {
  if (!is_str(v)) return false;
  for (auto x : l)
    if (x == v->as_str()) return true;
  return false;
}
bool is_integer(double x) { return std::isfinite(x) && std::floor(x) == x; }
std::string n2s(double x) { return js::num(x); }
std::string z2s(std::size_t x) { return js::num(static_cast<double>(x)); }

/** id → 항목 (삽입 순서 유지) */
struct Coll {
  std::vector<std::pair<std::string, V>> items;
  V get(const std::string& id) const {
    for (const auto& [k, o] : items)
      if (k == id) return o;
    return nullptr;
  }
  bool has(const std::string& id) const { return get(id) != nullptr; }
};

struct Ctx {
  std::vector<ValidationError> errors;
  void err(std::string path, std::string code, std::string msg) {
    if (errors.size() < kMaxErrors) errors.push_back({std::move(path), std::move(code), std::move(msg)});
  }
  std::optional<double> num(const std::string& path, V v, double lo = -kInf, double hi = kInf, bool required = true) {
    if (!v && !required) return std::nullopt;
    if (!is_num(v)) {
      err(path, v ? "type" : "missing", "숫자여야 합니다 (받은 값: " + (v ? type_of(v) : std::string("없음")) + ")");
      return std::nullopt;
    }
    const double x = v->as_num();
    if (!std::isfinite(x)) { err(path, "non-finite", "유한한 숫자가 아닙니다 (NaN/Infinity)"); return std::nullopt; }
    if (x < lo || x > hi) { err(path, "range", "범위 " + n2s(lo) + "~" + n2s(hi) + " 를 벗어났습니다 (" + n2s(x) + ")"); return std::nullopt; }
    return x;
  }
  std::optional<double> integer(const std::string& path, V v, double lo, double hi, bool required = true) {
    auto n = num(path, v, lo, hi, required);
    if (n && !is_integer(*n)) { err(path, "type", "정수여야 합니다 (" + n2s(*n) + ")"); return std::nullopt; }
    return n;
  }
  std::optional<std::string> id(const std::string& path, V v) {
    if (!is_str(v) || v->as_str().empty() || utf16_length(v->as_str()) > 64) {
      err(path, v ? "bad-id" : "missing", "ID 는 1~64자 문자열이어야 합니다");
      return std::nullopt;
    }
    return v->as_str();
  }
  std::optional<std::string> one_of(const std::string& path, V v, List list, bool required = true) {
    if (!v && !required) return std::nullopt;
    if (!in_list(v, list)) { err(path, "bad-enum", "허용값: " + join(list, ", ")); return std::nullopt; }
    return v->as_str();
  }
  V arr(const std::string& path, V v, std::size_t max) {
    if (!is_arr(v)) { err(path, v ? "type" : "missing", "배열이어야 합니다"); return nullptr; }
    if (v->arr().size() > max) { err(path, "too-many", "항목 수 상한 " + z2s(max) + " 초과 (" + z2s(v->arr().size()) + ")"); return nullptr; }
    return v;
  }
  std::optional<P2v> pt2(const std::string& path, V a, V b) {
    auto x = num(path + "[0]", a, -C, C), z = num(path + "[1]", b, -C, C);
    if (!x || !z) return std::nullopt;
    return P2v{*x, *z};
  }
  std::optional<P2v> pt(const std::string& path, V v) {
    if (!is_arr(v) || v->arr().size() != 2) { err(path, "type", "[x, z] 두 수여야 합니다"); return std::nullopt; }
    return pt2(path, idx(v, 0), idx(v, 1));
  }
  std::optional<std::vector<P2v>> pts(const std::string& path, V v, std::size_t max, std::size_t min) {
    V a = arr(path, v, max);
    if (!a) return std::nullopt;
    const std::size_t n = a->arr().size();
    if (n < min) { err(path, "degenerate-poly", "점이 최소 " + z2s(min) + "개 필요합니다 (" + z2s(n) + ")"); return std::nullopt; }
    std::vector<P2v> out;
    for (std::size_t i = 0; i < n; ++i)
      if (auto q = pt(path + "[" + z2s(i) + "]", idx(a, i))) out.push_back(*q);
    if (out.size() != n) return std::nullopt;
    return out;
  }
  Coll coll(const std::string& path, V v, std::size_t max, const std::function<void(V, const std::string&, std::size_t)>& each) {
    Coll ids;
    V a = arr(path, v, max);
    if (!a) return ids;
    for (std::size_t i = 0; i < a->arr().size(); ++i) {
      V o = idx(a, i);
      const std::string p = path + "[" + z2s(i) + "]";
      if (!is_obj(o)) { err(p, "not-object", "객체여야 합니다"); continue; }
      if (auto idv = id(p + ".id", at(o, "id"))) {
        if (ids.has(*idv)) err(p + ".id", "duplicate-id", "중복된 ID \"" + *idv + "\"");
        else ids.items.emplace_back(*idv, o);
      }
      each(o, p, i);
    }
    return ids;
  }
  void ref(const std::string& path, V v, const Coll& set, const std::string& what, bool required = true) {
    if (!v && !required) return;
    if (!is_str(v) || !set.has(v->as_str())) err(path, "bad-ref", "존재하지 않는 " + what + " 참조: " + js_string(v));
  }
};

// ───────── 기하 ─────────
double poly_len(const std::vector<P2v>& p) {
  double s = 0;
  for (std::size_t i = 1; i < p.size(); ++i) s += js::hypot(p[i][0] - p[i - 1][0], p[i][1] - p[i - 1][1]);
  return s;
}
double cross(double ax, double az, double bx, double bz) { return ax * bz - az * bx; }
bool seg_cross(const P2v& a, const P2v& b, const P2v& c, const P2v& d) {
  const double d1 = cross(b[0] - a[0], b[1] - a[1], c[0] - a[0], c[1] - a[1]), d2 = cross(b[0] - a[0], b[1] - a[1], d[0] - a[0], d[1] - a[1]);
  const double d3 = cross(d[0] - c[0], d[1] - c[1], a[0] - c[0], a[1] - c[1]), d4 = cross(d[0] - c[0], d[1] - c[1], b[0] - c[0], b[1] - c[1]);
  return d1 * d2 < 0 && d3 * d4 < 0;
}
double poly_area(const std::vector<P2v>& p) {
  double s = 0;
  for (std::size_t i = 0; i < p.size(); ++i) {
    const auto& q = p[(i + 1) % p.size()];
    s += p[i][0] * q[1] - q[0] * p[i][1];
  }
  return s / 2;
}
void check_poly(Ctx& c, const std::string& path, const std::vector<P2v>& p) {
  const std::size_t n = p.size();
  for (std::size_t i = 0; i < n; ++i)
    if (js::hypot(p[(i + 1) % n][0] - p[i][0], p[(i + 1) % n][1] - p[i][1]) < kMinSeg) {
      c.err(path + "[" + z2s(i) + "]", "zero-length", "이웃한 점이 같습니다");
      return;
    }
  for (std::size_t i = 0; i < n; ++i)
    for (std::size_t j = i + 2; j < n; ++j) {
      if (i == 0 && j == n - 1) continue;
      if (seg_cross(p[i], p[(i + 1) % n], p[j], p[(j + 1) % n])) {
        c.err(path, "self-intersect", "변 " + z2s(i) + " 와 변 " + z2s(j) + " 가 교차합니다");
        return;
      }
    }
  if (std::fabs(poly_area(p)) < 1e-6) c.err(path, "degenerate-poly", "면적이 0 인 다각형입니다");
}

// ───────── 항목별 ─────────
void check_lanes(Ctx& c, const std::string& path, V v) {
  if (!v) return;
  if (!is_obj(v)) { c.err(path, "not-object", "객체여야 합니다"); return; }
  for (const char* k : {"lanes", "laneW", "median", "parkL", "parkR", "walk", "plant", "shoulder"}) {
    V x = at(v, k);
    if (!x) continue;
    auto n = c.num(path + "." + k, x, 0, kRoadWidth);
    if (!n) continue;
    const std::string_view key = k;
    if (key == "lanes" && (!is_integer(*n) || *n < 1 || *n > 8)) c.err(path + ".lanes", "range", "차로 수는 1~8 정수");
    if (key == "laneW" && *n <= 0) c.err(path + ".laneW", "bad-width", "차로 폭은 0 보다 커야 합니다");
  }
}
void check_segments(Ctx& c, const std::string& path, V v, std::size_t npts) {
  const double hiIdx = js::max(0, static_cast<double>(npts) - 1);
  c.coll(path, v, 40, [&](V s, const std::string& p, std::size_t) {
    auto from = c.integer(p + ".from", at(s, "from"), 0, hiIdx), to = c.integer(p + ".to", at(s, "to"), 0, hiIdx);
    if (from && to && *from >= *to) c.err(p, "zero-length", "구간 from(" + n2s(*from) + ") 은 to(" + n2s(*to) + ") 보다 작아야 합니다");
    c.integer(p + ".layer", at(s, "layer"), -4, 6);
    auto kind = c.one_of(p + ".kind", at(s, "kind"), kSegKinds);
    check_lanes(c, p + ".lanes", at(s, "lanes"));
    if (V hs = at(s, "heights")) {
      V h = c.arr(p + ".heights", hs, 64);
      double prev = -kInf;
      if (h)
        for (std::size_t i = 0; i < h->arr().size(); ++i) {
          V k = idx(h, i);
          const std::string hp = p + ".heights[" + z2s(i) + "]";
          if (!is_obj(k)) { c.err(hp, "not-object", "{s,y} 객체여야 합니다"); continue; }
          auto ks = c.num(hp + ".s", at(k, "s"), 0, C);
          c.num(hp + ".y", at(k, "y"), -kHeight, kHeight);
          if (ks) {
            if (*ks <= prev) c.err(hp + ".s", "order", "s 는 증가해야 합니다");
            prev = *ks;
          }
        }
    } else if (kind && (*kind == "bridge" || *kind == "ramp")) {
      c.err(p + ".heights", "missing", *kind + " 구간은 높이 프로파일이 필요합니다");
    }
  });
}
Coll check_roads(Ctx& c, V src, std::map<std::string, double>& lens) {
  return c.coll("roads", at(src, "roads"), 600, [&](V r, const std::string& p, std::size_t) {
    c.one_of(p + ".cls", at(r, "cls"), kRoadClasses);
    c.one_of(p + ".curve", at(r, "curve"), kCurveKinds);
    auto pts = c.pts(p + ".pts", at(r, "pts"), 400, 2);
    if (pts) {
      const auto& q = *pts;
      for (std::size_t i = 1; i < q.size(); ++i)
        if (js::hypot(q[i][0] - q[i - 1][0], q[i][1] - q[i - 1][1]) < kMinSeg)
          c.err(p + ".pts[" + z2s(i) + "]", "zero-length", "길이 0 인 선분 (점 " + z2s(i - 1) + "→" + z2s(i) + ")");
      if (V id = at(r, "id"); is_str(id)) lens[id->as_str()] = poly_len(q);
    }
    check_lanes(c, p + ".lanes", at(r, "lanes"));
    if (V sg = at(r, "segments")) check_segments(c, p + ".segments", sg, pts ? pts->size() : 0);
  });
}
Coll check_nodes(Ctx& c, V src, const Coll& roads) {
  return c.coll("nodes", at(src, "nodes"), 2000, [&](V n, const std::string& p, std::size_t) {
    c.one_of(p + ".kind", at(n, "kind"), kNodeKinds);
    c.pt(p + ".at", at(n, "at"));
    c.integer(p + ".layer", at(n, "layer"), -4, 6);
    c.num(p + ".y", at(n, "y"), -kHeight, kHeight, false);
    if (V a = c.arr(p + ".roads", at(n, "roads"), 32))
      for (std::size_t i = 0; i < a->arr().size(); ++i) c.ref(p + ".roads[" + z2s(i) + "]", idx(a, i), roads, "도로");
  });
}
Coll check_zones(Ctx& c, V src) {
  return c.coll("zones", at(src, "zones"), 400, [&](V z, const std::string& p, std::size_t) {
    c.one_of(p + ".use", at(z, "use"), kZoneUses);
    if (V nm = at(z, "name"); nm && (!is_str(nm) || utf16_length(nm->as_str()) > 24)) c.err(p + ".name", "type", "구역 이름은 24자 이하 문자열이어야 합니다");
    c.one_of(p + ".style", at(z, "style"), kBuildingStyles, false);
    c.num(p + ".density", at(z, "density"), 0, 1, false);
    if (V f = at(z, "floors")) {  // 층수 규칙 [최소, 최대] (C++ 판에서 더함)
      if (!is_arr(f) || f->arr().size() != 2) c.err(p + ".floors", "type", "층수 규칙은 [최소, 최대] 두 수여야 합니다");
      else {
        auto lo = c.integer(p + ".floors[0]", idx(f, 0), 1, 60), hi = c.integer(p + ".floors[1]", idx(f, 1), 1, 60);
        if (lo && hi && *lo > *hi) c.err(p + ".floors", "order", "최소 층수가 최대보다 큽니다");
      }
    }
    if (auto poly = c.pts(p + ".poly", at(z, "poly"), 200, 3)) check_poly(c, p + ".poly", *poly);
  });
}
Coll check_buildings(Ctx& c, V src, const Coll& parcels) {
  return c.coll("buildings", at(src, "buildings"), 6000, [&](V b, const std::string& p, std::size_t) {
    c.ref(p + ".parcel", at(b, "parcel"), parcels, "필지", false);
    c.num(p + ".x", at(b, "x"), -C, C);
    c.num(p + ".z", at(b, "z"), -C, C);
    auto w = c.num(p + ".w", at(b, "w"), 3, 150), d = c.num(p + ".d", at(b, "d"), 3, 150);
    c.num(p + ".rot", at(b, "rot"), -kRot, kRot);
    c.integer(p + ".floors", at(b, "floors"), 1, 60);
    c.one_of(p + ".style", at(b, "style"), kBuildingStyles);
    V it = at(b, "interior");
    if (!is_obj(it)) { c.err(p + ".interior", it ? "not-object" : "missing", "실내 정의가 필요합니다"); return; }
    c.one_of(p + ".interior.mode", at(it, "mode"), {"onsite", "virtual"});
    c.integer(p + ".interior.floors", at(it, "floors"), 1, 60);
    c.num(p + ".interior.floorH", at(it, "floorH"), 2.4, 8);
    c.num(p + ".interior.floorY", at(it, "floorY"), -kHeight, kHeight, false);
    V dr = at(it, "door");
    if (!is_obj(dr)) { c.err(p + ".interior.door", dr ? "not-object" : "missing", "문 정의가 필요합니다"); return; }
    const std::string q = p + ".interior.door";
    auto dx = c.num(q + ".x", at(dr, "x"), -150, 150), dz = c.num(q + ".z", at(dr, "z"), -150, 150);
    auto dw = c.num(q + ".w", at(dr, "w"), 0, 10), dh = c.num(q + ".h", at(dr, "h"), 0, 10);
    if (dw && *dw <= 0) c.err(q + ".w", "bad-width", "문 폭은 0 보다 커야 합니다");
    if (dh && *dh <= 0) c.err(q + ".h", "bad-width", "문 높이는 0 보다 커야 합니다");
    c.one_of(q + ".facing", at(dr, "facing"), {"s", "n", "e", "w"});
    if (w && d && dx && dz && (std::fabs(*dx) > *w / 2 + 1e-6 || std::fabs(*dz) > *d / 2 + 1e-6)) c.err(q, "range", "문 위치가 발자국 밖입니다");
  });
}
Coll check_parcels(Ctx& c, V src, const Coll& roads, const std::map<std::string, double>& lens, const Coll& zones) {
  return c.coll("parcels", at(src, "parcels"), 20000, [&](V q, const std::string& p, std::size_t) {
    c.ref(p + ".road", at(q, "road"), roads, "도로");
    c.one_of(p + ".side", at(q, "side"), {"left", "right"});
    auto t0 = c.num(p + ".t0", at(q, "t0"), 0, C), t1 = c.num(p + ".t1", at(q, "t1"), 0, C);
    if (t0 && t1) {
      if (*t1 - *t0 < kMinSeg) c.err(p, "zero-length", "t1(" + n2s(*t1) + ") 은 t0(" + n2s(*t0) + ") 보다 커야 합니다");
      if (V rd = at(q, "road"); is_str(rd)) {
        auto it = lens.find(rd->as_str());
        if (it != lens.end() && *t1 > it->second + 0.5) c.err(p + ".t1", "range", "도로 길이(" + js::to_fixed(it->second, 1) + "m) 를 넘었습니다");
      }
    }
    auto dep = c.num(p + ".depth", at(q, "depth"), -kRoadWidth * 10, kRoadWidth * 10);
    if (dep && *dep <= 0) c.err(p + ".depth", "bad-width", "필지 깊이는 0 보다 커야 합니다");
    c.ref(p + ".zone", at(q, "zone"), zones, "구역", false);
  });
}
void check_rest(Ctx& c, V src, const Coll& roads, const Coll& zones, const Coll& buildings, const Coll& nodes) {
  c.coll("ramps", at(src, "ramps"), 200, [&](V r, const std::string& p, std::size_t) {
    c.ref(p + ".road", at(r, "road"), roads, "도로");
    c.ref(p + ".fromNode", at(r, "fromNode"), nodes, "노드");
    c.ref(p + ".toNode", at(r, "toNode"), nodes, "노드");
    V f = at(r, "fromNode"), t = at(r, "toNode");
    if (f && t && f->type() == t->type() && f->stringify() == t->stringify() && !f->is_arr() && !f->is_obj())
      c.err(p, "zero-length", "램프 시작/끝 노드가 같습니다");
  });
  c.coll("anchors", at(src, "anchors"), 400, [&](V a, const std::string& p, std::size_t) {
    c.one_of(p + ".kind", at(a, "kind"), kAnchorKinds);
    c.num(p + ".x", at(a, "x"), -C, C);
    c.num(p + ".z", at(a, "z"), -C, C);
    c.num(p + ".y", at(a, "y"), -kHeight, kHeight, false);
    V f = at(a, "fixed");
    if (!(f && f->type() == Json::Type::Bool)) c.err(p + ".fixed", f ? "type" : "missing", "true/false 여야 합니다");
    c.num(p + ".flattenRadius", at(a, "flattenRadius"), 0, 200);
  });
  c.coll("parking", at(src, "parking"), 20000, [&](V s, const std::string& p, std::size_t) {
    c.one_of(p + ".kind", at(s, "kind"), kParkingKinds);
    c.num(p + ".x", at(s, "x"), -C, C);
    c.num(p + ".z", at(s, "z"), -C, C);
    c.num(p + ".rot", at(s, "rot"), -kRot, kRot);
    c.integer(p + ".layer", at(s, "layer"), -4, 6);
    c.ref(p + ".road", at(s, "road"), roads, "도로", false);
  });
  auto spacing = [&](const std::string& p, V v) {
    if (!is_obj(v)) { c.err(p, v ? "not-object" : "missing", "{min,target,max} 가 필요합니다"); return; }
    auto mn = c.num(p + ".min", at(v, "min"), 1, 200), tg = c.num(p + ".target", at(v, "target"), 1, 200), mx = c.num(p + ".max", at(v, "max"), 1, 200);
    if (mn && tg && mx && !(*mn <= *tg && *tg <= *mx)) c.err(p, "order", "min <= target <= max 여야 합니다");
  };
  c.coll("greenery", at(src, "greenery"), 200, [&](V g, const std::string& p, std::size_t) {
    c.one_of(p + ".kind", at(g, "kind"), kGreenKinds);
    c.one_of(p + ".roadClass", at(g, "roadClass"), kRoadClasses, false);
    c.one_of(p + ".zoneUse", at(g, "zoneUse"), kZoneUses, false);
    c.ref(p + ".zone", at(g, "zone"), zones, "구역", false);
    c.arr(p + ".species", at(g, "species"), 64);
    spacing(p + ".spacing", at(g, "spacing"));
    c.num(p + ".clearance", at(g, "clearance"), 0, 50);
    c.num(p + ".coverage", at(g, "coverage"), 0, 1, false);
  });
  c.coll("props", at(src, "props"), 200, [&](V g, const std::string& p, std::size_t) {
    c.one_of(p + ".kind", at(g, "kind"), kPropKinds);
    c.one_of(p + ".roadClass", at(g, "roadClass"), kRoadClasses);
    c.one_of(p + ".side", at(g, "side"), kPropSides);
    spacing(p + ".spacing", at(g, "spacing"));
    c.num(p + ".offset", at(g, "offset"), 0, 50);
    c.num(p + ".clearance", at(g, "clearance"), 0, 50);
  });
  c.coll("exceptions", at(src, "exceptions"), 4000, [&](V e, const std::string& p, std::size_t) {
    auto k = c.one_of(p + ".kind", at(e, "kind"), {"noBuild", "fixed", "style"});
    if (k == "noBuild") {
      if (auto poly = c.pts(p + ".poly", at(e, "poly"), 200, 3)) check_poly(c, p + ".poly", *poly);
    }
    // 자동 생성 건물(b-p-…)은 생성해 봐야 알 수 있으므로 이름 꼴만 본다 (C++ 판에서 더함: 손으로 고친 것 지키기)
    auto target = [&] {
      V t = at(e, "target");
      if (is_str(t) && t->as_str().rfind("b-p-", 0) == 0) return;
      c.ref(p + ".target", t, buildings, "건물");
    };
    if (k == "fixed") {
      target();
      c.num(p + ".x", at(e, "x"), -C, C);
      c.num(p + ".z", at(e, "z"), -C, C);
    }
    if (k == "style") {
      target();
      c.one_of(p + ".style", at(e, "style"), kBuildingStyles);
    }
  });
}
void check_terrain(Ctx& c, V v, const Coll& roads) {
  if (!is_obj(v)) { c.err("terrain", v ? "not-object" : "missing", "지형 정의가 필요합니다"); return; }
  V g = at(v, "grid");
  if (!is_obj(g)) { c.err("terrain.grid", "missing", "높이 격자 정의가 필요합니다"); return; }
  auto cell = c.num("terrain.grid.cell", at(g, "cell"), 0.5, 100);
  if (cell && *cell != kCell) c.err("terrain.grid.cell", "range", "현재 격자 간격은 5m 로 고정입니다");
  c.num("terrain.grid.x0", at(g, "x0"), -C, C);
  c.num("terrain.grid.z0", at(g, "z0"), -C, C);
  auto cols = c.integer("terrain.grid.cols", at(g, "cols"), 1, 4000), rows = c.integer("terrain.grid.rows", at(g, "rows"), 1, 4000);
  if (cols && rows && *cols * *rows > 2000000) c.err("terrain.grid", "too-many", "격자 칸 수가 200만을 넘었습니다");
  c.one_of("terrain.grid.encoding", at(g, "encoding"), {"delta-cm-b64"});
  if (!is_str(at(g, "data")) && !is_str(at(g, "ref"))) c.err("terrain.grid", "missing", "data(인라인) 또는 ref(파일) 중 하나가 필요합니다");
  c.coll("terrain.edits", at(v, "edits"), 2000, [&](V e, const std::string& p, std::size_t) {
    auto k = c.one_of(p + ".kind", at(e, "kind"), {"pad", "corridor", "brush", "path"});
    if ((k == "pad" || k == "brush") && at(e, "warp")) {
      V w = at(e, "warp");
      if (!truthy(w) || type_of(w) != "object") c.err(p + ".warp", "type", "warp 는 {amp, lambda, seed} 객체여야 합니다");
      else {
        c.num(p + ".warp.amp", at(w, "amp"), 0, 0.9);
        c.num(p + ".warp.lambda", at(w, "lambda"), 10, 1000);
        c.integer(p + ".warp.seed", at(w, "seed"), 0, 2147483647);
      }
    }
    if (k == "pad") {
      c.num(p + ".x", at(e, "x"), -C, C);
      c.num(p + ".z", at(e, "z"), -C, C);
      auto r = c.num(p + ".r", at(e, "r"), 0, 200);
      if (r && *r <= 0) c.err(p + ".r", "bad-width", "반경은 0 보다 커야 합니다");
      c.num(p + ".y", at(e, "y"), -kHeight, kHeight, false);
      c.num(p + ".falloff", at(e, "falloff"), 0, 200);
    } else if (k == "corridor") {
      c.ref(p + ".roadId", at(e, "roadId"), roads, "도로");
      c.num(p + ".cut", at(e, "cut"), 0, 50);
      c.num(p + ".fill", at(e, "fill"), 0, 50);
      c.num(p + ".shoulder", at(e, "shoulder"), 0, 100);
    } else if (k == "brush") {
      c.one_of(p + ".mode", at(e, "mode"), {"raise", "lower", "flatten", "smooth"});
      auto r = c.num(p + ".r", at(e, "r"), 0, 200);
      if (r && *r <= 0) c.err(p + ".r", "bad-width", "반경은 0 보다 커야 합니다");
      c.num(p + ".strength", at(e, "strength"), 0, 1);
      // 올리기·내리기의 높이 (C3b, 미터). 없으면 strength 를 미터로 쓴다 (TS 와 같다)
      c.num(p + ".amount", at(e, "amount"), 0, 50, false);
      auto q = c.pts(p + ".pts", at(e, "pts"), kMaxBrushPoints, 1);
      // 점마다 머문 시간 (에디터에서 누르고 있는 붓)
      if (V tm = at(e, "times")) {
        if (!tm->is_arr() || !q || tm->size() != q->size()) c.err(p + ".times", "type", "times 는 pts 와 길이가 같은 배열이어야 합니다");
        else
          for (std::size_t i = 0; i < tm->size(); ++i) c.num(p + ".times[" + z2s(i) + "]", &(*tm)[i], 0, 600);
      }
    } else if (k == "path") {
      c.pts(p + ".pts", at(e, "pts"), 500, 2);
      auto wd = c.num(p + ".width", at(e, "width"), 0, 200);
      if (wd && *wd < 0.5) c.err(p + ".width", "bad-width", "길 폭은 0.5m 이상이어야 합니다");
      c.num(p + ".cut", at(e, "cut"), 0, 50);
      c.num(p + ".fill", at(e, "fill"), 0, 50);
      c.num(p + ".shoulder", at(e, "shoulder"), 0, 100, false);
      c.num(p + ".y0", at(e, "y0"), -kHeight, kHeight, false);
      c.num(p + ".y1", at(e, "y1"), -kHeight, kHeight, false);
    }
  });
  // C3b 281·283: 붓으로 칠한 땅 층과 풀·나무 (C++ 에디터에서 생긴 선택 칸)
  if (at(v, "paint"))
    c.coll("terrain.paint", at(v, "paint"), 2000, [&](V e, const std::string& p, std::size_t) {
      c.one_of(p + ".layer", at(e, "layer"), {"dirt", "grass", "rock", "clear"});
      c.pts(p + ".pts", at(e, "pts"), 500, 1);
      auto r = c.num(p + ".r", at(e, "r"), 0, 200);
      if (r && *r <= 0) c.err(p + ".r", "bad-width", "반경은 0 보다 커야 합니다");
      c.num(p + ".strength", at(e, "strength"), 0, 1);
    });
  if (at(v, "foliage"))
    c.coll("terrain.foliage", at(v, "foliage"), 2000, [&](V e, const std::string& p, std::size_t) {
      c.one_of(p + ".kind", at(e, "kind"), {"grass", "tree"});
      c.pts(p + ".pts", at(e, "pts"), 500, 1);
      auto r = c.num(p + ".r", at(e, "r"), 0, 200);
      if (r && *r <= 0) c.err(p + ".r", "bad-width", "반경은 0 보다 커야 합니다");
      c.num(p + ".density", at(e, "density"), 0, 100);
      if (V er = at(e, "erase"); er && !er->is_bool()) c.err(p + ".erase", "type", "erase 는 참/거짓이어야 합니다");
    });
}

// ───────── 항구 ─────────
using Rect = std::array<double, 4>;
std::optional<Rect> port_rect(Ctx& c, const std::string& p, V o) {
  auto x0 = c.num(p + ".x0", at(o, "x0"), -C, C), z0 = c.num(p + ".z0", at(o, "z0"), -C, C);
  auto x1 = c.num(p + ".x1", at(o, "x1"), -C, C), z1 = c.num(p + ".z1", at(o, "z1"), -C, C);
  if (!x0 || !z0 || !x1 || !z1) return std::nullopt;
  if (*x1 - *x0 < 1 || *z1 - *z0 < 1) { c.err(p, "bad-width", "사각형은 x0<x1, z0<z1 이고 한 변이 1m 이상이어야 합니다"); return std::nullopt; }
  return Rect{*x0, *z0, *x1, *z1};
}
void validate_port(Ctx& c, V raw) {
  if (!raw) return;
  const std::string P = "facilities.port";
  if (!is_obj(raw)) { c.err(P, "not-object", "항구 정의는 객체여야 합니다"); return; }
  c.num(P + ".deckY", at(raw, "deckY"), -100, 100);
  c.num(P + ".baseY", at(raw, "baseY"), -200, 100);
  c.num(P + ".waterY", at(raw, "waterY"), -100, 100);
  std::vector<std::pair<std::string, Rect>> rects;
  Coll plat = c.coll(P + ".platforms", at(raw, "platforms"), 32, [&](V o, const std::string& p, std::size_t) {
    c.one_of(p + ".kind", at(o, "kind"), kPortRectKinds);
    auto r = port_rect(c, p, o);
    if (V id = at(o, "id"); r && is_str(id)) {
      bool found = false;
      for (auto& [k, rr] : rects)
        if (k == id->as_str()) { rr = *r; found = true; }
      if (!found) rects.emplace_back(id->as_str(), *r);
    }
  });
  auto inside = [&](double x, double z) {
    for (const auto& [k, r] : rects)
      if (x >= r[0] && x <= r[2] && z >= r[1] && z <= r[3]) return true;
    return false;
  };
  V yard = at(raw, "yard");
  if (!is_obj(yard)) c.err(P + ".yard", "missing", "야적장 정의가 필요합니다");
  else
    c.coll(P + ".yard.blocks", at(yard, "blocks"), 64, [&](V o, const std::string& p, std::size_t) {
      auto x0 = c.num(p + ".x0", at(o, "x0"), -C, C), z0 = c.num(p + ".z0", at(o, "z0"), -C, C);
      auto cols = c.integer(p + ".cols", at(o, "cols"), 1, 40), rows = c.integer(p + ".rows", at(o, "rows"), 1, 40);
      c.integer(p + ".maxTiers", at(o, "maxTiers"), 1, 6);
      c.num(p + ".fill", at(o, "fill"), 0, 1);
      if (x0 && z0 && cols && *cols != 0 && rows && *rows != 0 && !(inside(*x0, *z0) && inside(*x0 + *cols * 12, *z0 + *rows * 2.4)))
        c.err(p, "range", "적재 칸 격자가 부두 상판 밖으로 나갑니다");
    });
  c.coll(P + ".buildings", at(raw, "buildings"), 32, [&](V o, const std::string& p, std::size_t) {
    c.one_of(p + ".kind", at(o, "kind"), kPortBuildingKinds);
    port_rect(c, p, o);
    c.num(p + ".h", at(o, "h"), 2, 60);
  });
  V gate = at(raw, "gate");
  if (!is_obj(gate)) c.err(P + ".gate", "missing", "정문 정의가 필요합니다");
  else {
    c.num(P + ".gate.x", at(gate, "x"), -C, C);
    c.num(P + ".gate.z", at(gate, "z"), -C, C);
    c.num(P + ".gate.outward", at(gate, "outward"), -360, 360);
    c.num(P + ".gate.width", at(gate, "width"), 3, 30);
  }
  V acc = at(raw, "access");
  if (!is_obj(acc)) c.err(P + ".access", "missing", "진입 도로 정의가 필요합니다");
  else {
    c.pts(P + ".access.pts", at(acc, "pts"), 32, 2);
    c.num(P + ".access.width", at(acc, "width"), 3, 40);
  }
  Coll routes = c.coll(P + ".routes", at(raw, "routes"), 16, [&](V o, const std::string& p, std::size_t) {
    c.pts(p + ".pts", at(o, "pts"), 64, 2);
    c.num(p + ".hold", at(o, "hold"), 0, 400, false);
  });
  Coll berths = c.coll(P + ".berths", at(raw, "berths"), 16, [&](V o, const std::string& p, std::size_t) {
    c.pt2(p + ".center", at(o, "x"), at(o, "z"));
    c.num(p + ".heading", at(o, "heading"), -360, 360);
    c.num(p + ".length", at(o, "length"), 20, 600);
    c.num(p + ".beam", at(o, "beam"), 5, 100);
    V kinds = at(o, "kinds");
    bool bad = !is_arr(kinds);
    if (!bad)
      for (const auto& k : kinds->arr())
        if (!in_list(&k, kShipKinds)) bad = true;
    if (bad) c.err(p + ".kinds", "bad-enum", "허용값: " + join(kShipKinds, ", "));
    c.ref(p + ".platform", at(o, "platform"), plat, "부두 상판");
  });
  Coll ships = c.coll(P + ".ships", at(raw, "ships"), 16, [&](V o, const std::string& p, std::size_t) {
    c.one_of(p + ".kind", at(o, "kind"), kShipKinds);
    c.ref(p + ".berth", at(o, "berth"), berths, "선석");
    c.ref(p + ".route", at(o, "route"), routes, "항로");
    auto len = c.num(p + ".length", at(o, "length"), 20, 400), beam = c.num(p + ".beam", at(o, "beam"), 4, 60);
    c.num(p + ".draft", at(o, "draft"), 1, 30);
    c.integer(p + ".bays", at(o, "bays"), 1, 30);
    c.integer(p + ".rows", at(o, "rows"), 1, 12);
    c.integer(p + ".tiers", at(o, "tiers"), 1, 8);
    V hull = at(o, "hull");
    bool hullOk = is_str(hull) && hull->as_str().size() == 7 && hull->as_str()[0] == '#';
    if (hullOk)
      for (std::size_t i = 1; i < 7; ++i)
        if (!std::isxdigit(static_cast<unsigned char>(hull->as_str()[i]))) hullOk = false;
    if (!hullOk) c.err(p + ".hull", "type", "#rrggbb 색이어야 합니다");
    c.num(p + ".arriveAt", at(o, "arriveAt"), 0, 100000);
    c.num(p + ".dwell", at(o, "dwell"), 10, 100000);
    V bo = at(o, "berth"), ro = at(o, "route");
    V b = is_str(bo) ? berths.get(bo->as_str()) : nullptr;
    if (b && len && is_num(at(b, "length")) && *len > at(b, "length")->as_num())
      c.err(p + ".length", "range", "선박 길이 " + n2s(*len) + " 가 선석 길이 " + n2s(at(b, "length")->as_num()) + " 보다 깁니다");
    if (b && beam && is_num(at(b, "beam")) && *beam > at(b, "beam")->as_num())
      c.err(p + ".beam", "range", "선박 폭 " + n2s(*beam) + " 가 선석 허용 폭 " + n2s(at(b, "beam")->as_num()) + " 보다 넓습니다");
    V r = is_str(ro) ? routes.get(ro->as_str()) : nullptr;
    V rp = at(r, "pts");
    if (b && r && is_arr(rp) && !rp->arr().empty()) {
      V e = &rp->arr().back();
      if (js::hypot(nv(idx(e, 0)) - nv(at(b, "x")), nv(idx(e, 1)) - nv(at(b, "z"))) > 1) c.err(p + ".route", "range", "항로의 마지막 점이 선석 중심과 달라요");
    }
  });
  c.coll(P + ".cranes", at(raw, "cranes"), 16, [&](V o, const std::string& p, std::size_t) {
    c.ref(p + ".berth", at(o, "berth"), berths, "선석");
    c.num(p + ".x", at(o, "x"), -C, C);
    c.num(p + ".z", at(o, "z"), -C, C);
    c.num(p + ".boom", at(o, "boom"), -360, 360);
    c.num(p + ".gauge", at(o, "gauge"), 3, 40);
    c.num(p + ".outreach", at(o, "outreach"), 5, 80);
    c.num(p + ".backreach", at(o, "backreach"), 0, 60);
    c.num(p + ".height", at(o, "height"), 8, 80);
    auto ap = c.pts(p + ".approach", at(o, "approach"), 16, 2);
    V ss = at(o, "swapSide");
    if (!(is_num(ss) && (ss->as_num() == 1 || ss->as_num() == -1))) c.err(p + ".swapSide", "bad-enum", "1 또는 -1");
    if (ap) {
      bool all = true;
      for (const auto& q : *ap)
        if (!inside(q[0], q[1])) { all = false; break; }
      if (!all) c.err(p + ".approach", "range", "트럭 경로가 부두 상판 밖으로 나갑니다");
    }
    V sl = at(o, "slots");
    bool ok = is_arr(sl) && sl->arr().size() == 2;
    if (ok)
      for (const auto& n : sl->arr())
        if (!(n.is_num() && is_integer(n.as_num()) && n.as_num() >= 0)) ok = false;
    if (ok && sl->arr()[0].as_num() > sl->arr()[1].as_num()) ok = false;
    if (!ok) { c.err(p + ".slots", "type", "[from, to] 정수 두 개(from ≤ to)여야 합니다"); return; }
    V bo = at(o, "berth");
    V b = is_str(bo) ? berths.get(bo->as_str()) : nullptr;
    V ship = nullptr;
    for (const auto& [k, s] : ships.items) {
      V sb = at(s, "berth");
      const bool match = b ? (is_str(sb) && sb->as_str() == bo->as_str()) : sb == nullptr;
      if (match) { ship = s; break; }
    }
    if (ship && is_num(at(ship, "bays")) && is_num(at(ship, "rows"))) {
      const double cnt = at(ship, "bays")->as_num() * at(ship, "rows")->as_num();
      if (sl->arr()[1].as_num() >= cnt) c.err(p + ".slots", "range", "선박 칸 수 " + n2s(cnt) + " 를 넘습니다");
    }
  });
  c.coll(P + ".guards", at(raw, "guards"), 32, [&](V o, const std::string& p, std::size_t) {
    c.one_of(p + ".post", at(o, "post"), kPortGuardPosts);
    c.num(p + ".x", at(o, "x"), -C, C);
    c.num(p + ".z", at(o, "z"), -C, C);
    c.num(p + ".rot", at(o, "rot"), -360, 360);
  });
  V s = at(raw, "schedule");
  if (!is_obj(s)) { c.err(P + ".schedule", "missing", "시간표가 필요합니다"); return; }
  c.integer(P + ".schedule.seed", at(s, "seed"), 0, 2147483647);
  c.num(P + ".schedule.periodSec", at(s, "periodSec"), 60, 100000);
  c.num(P + ".schedule.sailSec", at(s, "sailSec"), 5, 3600);
  c.num(P + ".schedule.settleSec", at(s, "settleSec"), 1, 600);
  c.num(P + ".schedule.craneCycleSec", at(s, "craneCycleSec"), 20, 600);
  if (V per = at(s, "periodSec"); is_num(per))
    for (const auto& [k, sh] : ships.items) {
      const double need = 2 * nv(at(s, "sailSec")) + 2 * nv(at(s, "settleSec")) + nv(at(sh, "dwell"));
      if (std::isfinite(need) && need > per->as_num())
        c.err(P + ".ships", "range", "선박 " + js_string(at(sh, "id")) + " 한 번 입출항(" + n2s(need) + "s)이 하루 주기(" + n2s(per->as_num()) + "s)보다 길어요");
    }
}
}  // namespace

ValidationResult validate_city_source(const Json& rawJ) {
  Ctx c;
  V raw = &rawJ;
  ValidationResult res;
  if (!is_obj(raw)) {
    c.err("", "not-object", "최상위가 객체가 아닙니다");
    return {false, c.errors};
  }
  V ver = at(raw, "schemaVersion");
  if (!is_num(ver) || ver->as_num() != 1) {
    c.err("schemaVersion", "unsupported-version", "지원하지 않는 스키마 버전: " + js_string(ver) + " (지원: 1)");
    return {false, c.errors};
  }
  if (V nm = at(raw, "name"); nm && (!is_str(nm) || utf16_length(nm->as_str()) > 40)) c.err("name", "type", "도시 이름은 40자 이하 문자열이어야 합니다");
  c.integer("cityRevision", at(raw, "cityRevision"), 0, 1e9);
  c.integer("generatorVersion", at(raw, "generatorVersion"), 0, 1e9);
  c.integer("seed", at(raw, "seed"), 0, 2147483647);
  if (auto bounds = c.pts("bounds", at(raw, "bounds"), 400, 3)) check_poly(c, "bounds", *bounds);
  std::map<std::string, double> lens;
  Coll roads = check_roads(c, raw, lens);
  check_terrain(c, at(raw, "terrain"), roads);
  Coll nodes = check_nodes(c, raw, roads);
  Coll zones = check_zones(c, raw);
  Coll parcels = check_parcels(c, raw, roads, lens, zones);
  Coll buildings = check_buildings(c, raw, parcels);
  check_rest(c, raw, roads, zones, buildings, nodes);
  V fac = at(raw, "facilities");
  if (is_obj(fac)) validate_port(c, at(fac, "port"));
  else if (fac) c.err("facilities", "not-object", "시설 정의는 객체여야 합니다");
  res.ok = c.errors.empty();
  res.errors = std::move(c.errors);
  return res;
}
namespace {
std::string build_error_msg(const std::vector<ValidationError>& e) {
  std::string m = "원본 검증 실패: ";
  for (std::size_t i = 0; i < e.size() && i < 3; ++i) m += (i ? "; " : "") + e[i].path + " " + e[i].code;
  return m;
}
}  // namespace
BuildError::BuildError(std::vector<ValidationError> e) : std::runtime_error(build_error_msg(e)), errors(std::move(e)) {}
}  // namespace prism::city
