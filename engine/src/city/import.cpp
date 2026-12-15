#include "prism/city/import.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <numeric>
#include <set>
#include <unordered_map>

#include "prism/city/place_cfg.hpp"
#include "prism/city/terrain.hpp"

namespace prism::city {
namespace {

using P = std::array<double, 2>;
constexpr double kPi = 3.14159265358979323846;

// ───────── 작은 XML 읽기 (OSM: node·way·nd·tag만) ─────────
std::string xml_unescape(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for (std::size_t i = 0; i < s.size(); ++i) {
    if (s[i] != '&') {
      out += s[i];
      continue;
    }
    const std::size_t semi = s.find(';', i);
    if (semi == std::string_view::npos) {
      out += s[i];
      continue;
    }
    const std::string_view ent = s.substr(i + 1, semi - i - 1);
    if (ent == "amp") out += '&';
    else if (ent == "lt") out += '<';
    else if (ent == "gt") out += '>';
    else if (ent == "quot") out += '"';
    else if (ent == "apos") out += '\'';
    else if (!ent.empty() && ent[0] == '#') {
      const unsigned long cp = ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X')
                                   ? std::strtoul(std::string(ent.substr(2)).c_str(), nullptr, 16)
                                   : std::strtoul(std::string(ent.substr(1)).c_str(), nullptr, 10);
      if (cp < 0x80) out += char(cp);
      else if (cp < 0x800) {
        out += char(0xC0 | (cp >> 6));
        out += char(0x80 | (cp & 0x3F));
      } else if (cp < 0x10000) {
        out += char(0xE0 | (cp >> 12));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
      } else {
        out += char(0xF0 | (cp >> 18));
        out += char(0x80 | ((cp >> 12) & 0x3F));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
      }
    } else {
      out += std::string(s.substr(i, semi - i + 1));
    }
    i = semi;
  }
  return out;
}

struct Tag {
  std::string_view name;
  std::map<std::string, std::string> attrs;
  bool closing = false, self_closing = false;
};

// pos의 '<'에서 시작하는 태그 하나를 읽는다. 끝나면 pos는 '>' 다음.
bool next_tag(std::string_view x, std::size_t& pos, Tag* t) {
  pos = x.find('<', pos);
  if (pos == std::string_view::npos) return false;
  if (x.compare(pos, 4, "<!--") == 0) {
    const std::size_t e = x.find("-->", pos);
    pos = e == std::string_view::npos ? x.size() : e + 3;
    t->name = {};
    return true;
  }
  const std::size_t end = x.find('>', pos);
  if (end == std::string_view::npos) return false;
  std::string_view body = x.substr(pos + 1, end - pos - 1);
  pos = end + 1;
  t->attrs.clear();
  t->closing = !body.empty() && body[0] == '/';
  t->self_closing = !body.empty() && body.back() == '/';
  if (t->closing) body.remove_prefix(1);
  if (t->self_closing) body.remove_suffix(1);
  if (!body.empty() && (body[0] == '?' || body[0] == '!')) {
    t->name = {};
    return true;
  }
  std::size_t i = 0;
  while (i < body.size() && !std::isspace(static_cast<unsigned char>(body[i]))) ++i;
  t->name = body.substr(0, i);
  while (i < body.size()) {
    while (i < body.size() && std::isspace(static_cast<unsigned char>(body[i]))) ++i;
    const std::size_t k0 = i;
    while (i < body.size() && body[i] != '=' && !std::isspace(static_cast<unsigned char>(body[i]))) ++i;
    const std::string key(body.substr(k0, i - k0));
    while (i < body.size() && body[i] != '=') ++i;
    if (i >= body.size()) break;
    ++i;
    while (i < body.size() && std::isspace(static_cast<unsigned char>(body[i]))) ++i;
    if (i >= body.size()) break;
    const char q = body[i];
    if (q != '"' && q != '\'') break;
    const std::size_t v0 = ++i;
    while (i < body.size() && body[i] != q) ++i;
    t->attrs[key] = xml_unescape(body.substr(v0, i - v0));
    ++i;
  }
  return true;
}

// ───────── 바이트 읽기 (Shapefile) ─────────
std::int32_t be32(const std::uint8_t* p) {
  return std::int32_t((std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) | (std::uint32_t(p[2]) << 8) | p[3]);
}
std::int32_t le32(const std::uint8_t* p) {
  return std::int32_t(std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) | (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24));
}
std::uint16_t le16(const std::uint8_t* p) { return std::uint16_t(p[0] | (p[1] << 8)); }
double led(const std::uint8_t* p) {
  std::uint64_t u = 0;
  for (int i = 7; i >= 0; --i) u = (u << 8) | p[i];
  double d;
  std::memcpy(&d, &u, sizeof d);
  return d;
}

std::string trim(std::string s) {
  static const std::string ws(" \t\r\n\0", 5);
  const auto b = s.find_first_not_of(ws);
  if (b == std::string::npos) return {};
  return s.substr(b, s.find_last_not_of(ws) - b + 1);
}
std::string lower(std::string s) {
  for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

// ───────── 평면 기하 ─────────
double cross3(const P& o, const P& a, const P& b) { return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0]); }

std::vector<P> convex_hull(std::vector<P> p) {
  std::sort(p.begin(), p.end());
  p.erase(std::unique(p.begin(), p.end()), p.end());
  if (p.size() < 3) return p;
  std::vector<P> h(2 * p.size());
  std::size_t k = 0;
  for (std::size_t i = 0; i < p.size(); ++i) {
    while (k >= 2 && cross3(h[k - 2], h[k - 1], p[i]) <= 0) --k;
    h[k++] = p[i];
  }
  for (std::size_t i = p.size() - 1, t = k + 1; i > 0; --i) {
    while (k >= t && cross3(h[k - 2], h[k - 1], p[i - 1]) <= 0) --k;
    h[k++] = p[i - 1];
  }
  h.resize(k - 1);
  return h;
}

struct Rect {
  double cx, cz, w, d, rot;  // rot: 도, 원본 건물과 같은 뜻 (corners()가 쓰는 회전)
};
// 볼록 껍질의 변마다 그 방향으로 감싼 사각형을 재서 넓이가 가장 작은 것
Rect min_rect(const std::vector<P>& pts) {
  const std::vector<P> h = convex_hull(pts);
  Rect best{0, 0, 0, 0, 0};
  double best_area = -1;
  if (h.size() < 3) {
    if (!h.empty()) best = {h[0][0], h[0][1], 3, 3, 0};
    return best;
  }
  for (std::size_t i = 0; i < h.size(); ++i) {
    const P& a = h[i];
    const P& b = h[(i + 1) % h.size()];
    const double len = std::hypot(b[0] - a[0], b[1] - a[1]);
    if (len < 1e-9) continue;
    const double ux = (b[0] - a[0]) / len, uz = (b[1] - a[1]) / len;
    double lo_u = 1e300, hi_u = -1e300, lo_v = 1e300, hi_v = -1e300;
    for (const P& q : h) {
      const double u = q[0] * ux + q[1] * uz, v = -q[0] * uz + q[1] * ux;
      lo_u = std::min(lo_u, u), hi_u = std::max(hi_u, u), lo_v = std::min(lo_v, v), hi_v = std::max(hi_v, v);
    }
    const double area = (hi_u - lo_u) * (hi_v - lo_v);
    if (best_area < 0 || area < best_area) {
      best_area = area;
      const double mu = (lo_u + hi_u) / 2, mv = (lo_v + hi_v) / 2;
      // 폭(w)은 u축(로컬 x), 깊이(d)는 v축(로컬 z). 로컬 x축이 (cos r, -sin r)로 돈다고 보고 r을 구한다.
      double rot = std::atan2(-uz, ux) * 180.0 / kPi;
      best = {mu * ux - mv * uz, mu * uz + mv * ux, hi_u - lo_u, hi_v - lo_v, rot};
    }
  }
  // 각도를 -45~45도로 모은다 (폭과 깊이를 바꿔서)
  while (best.rot > 45) best.rot -= 90, std::swap(best.w, best.d);
  while (best.rot < -45) best.rot += 90, std::swap(best.w, best.d);
  return best;
}

// 더글라스-포이커 줄이기
void dp(const std::vector<P>& p, std::size_t a, std::size_t b, double tol, std::vector<char>& keep) {
  if (b <= a + 1) return;
  const double dx = p[b][0] - p[a][0], dz = p[b][1] - p[a][1], l = std::hypot(dx, dz);
  double worst = -1;
  std::size_t wi = a;
  for (std::size_t i = a + 1; i < b; ++i) {
    const double d = l < 1e-12 ? std::hypot(p[i][0] - p[a][0], p[i][1] - p[a][1])
                               : std::fabs((p[i][0] - p[a][0]) * dz - (p[i][1] - p[a][1]) * dx) / l;
    if (d > worst) worst = d, wi = i;
  }
  if (worst > tol) {
    keep[wi] = 1;
    dp(p, a, wi, tol, keep);
    dp(p, wi, b, tol, keep);
  }
}
std::vector<P> simplify(const std::vector<P>& in, double tol, std::size_t max_pts) {
  std::vector<P> p;
  for (const P& q : in)
    if (p.empty() || std::hypot(q[0] - p.back()[0], q[1] - p.back()[1]) >= 0.1) p.push_back(q);
  if (p.size() < 3) return p;
  for (;;) {
    std::vector<char> keep(p.size(), 0);
    keep.front() = keep.back() = 1;
    dp(p, 0, p.size() - 1, tol, keep);
    std::vector<P> out;
    for (std::size_t i = 0; i < p.size(); ++i)
      if (keep[i]) out.push_back(p[i]);
    if (out.size() <= max_pts) return out;
    tol *= 2;
  }
}

double round2(double v) {
  const double r = std::round(v * 100.0) / 100.0;
  return r == 0 ? 0 : r;
}
Json pt_json(const P& p) {
  Json a = Json::array();
  a.push(round2(p[0]));
  a.push(round2(p[1]));
  return a;
}

std::string tag(const GeoFeature& f, const char* k) {
  auto it = f.tags.find(k);
  return it == f.tags.end() ? std::string() : it->second;
}

// highway·fclass 값 → 도로 등급. 차가 못 다니는 길은 빈 문자열
std::string road_class_of(const std::string& v) {
  static const std::map<std::string, std::string> m{
      {"motorway", "expressway"}, {"motorway_link", "expressway"}, {"trunk", "expressway"}, {"trunk_link", "arterial1"},
      {"primary", "arterial1"}, {"primary_link", "arterial2"}, {"secondary", "arterial2"}, {"secondary_link", "collector"},
      {"tertiary", "collector"}, {"tertiary_link", "local"}, {"residential", "local"}, {"unclassified", "local"},
      {"living_street", "local"}, {"service", "local"}, {"road", "local"}};
  auto it = m.find(v);
  return it == m.end() ? std::string() : it->second;
}

// 땅 쓰임 → 구역 용도
std::string zone_use_of(const GeoFeature& f) {
  static const std::map<std::string, std::string> m{
      {"residential", "residential"}, {"commercial", "commercial"}, {"retail", "commercial"}, {"office", "office"},
      {"industrial", "industrial"}, {"railway", "industrial"}, {"park", "park"}, {"recreation_ground", "park"},
      {"grass", "park"}, {"garden", "park"}, {"playground", "park"}, {"forest", "nature"}, {"wood", "nature"},
      {"scrub", "nature"}, {"meadow", "nature"}, {"heath", "nature"}, {"nature_reserve", "nature"},
      {"farmland", "farm"}, {"farmyard", "farm"}, {"orchard", "farm"}, {"vineyard", "farm"}, {"allotments", "farm"},
      {"water", "water"}, {"reservoir", "water"}, {"basin", "water"}, {"religious", "civic"}, {"education", "civic"},
      {"institutional", "civic"}, {"cemetery", "park"}};
  for (const char* k : {"landuse", "leisure", "natural", "fclass", "amenity"}) {
    auto it = m.find(tag(f, k));
    if (it != m.end()) return it->second;
  }
  return {};
}

bool is_building(const GeoFeature& f) {
  const std::string b = tag(f, "building");
  if (!b.empty() && b != "no") return true;
  if (tag(f, "fclass") == "building") return true;
  return false;
}

std::string building_style(const GeoFeature& f, double floors) {
  std::string b = tag(f, "building");
  if (b.empty() || b == "yes" || b == "building") b = tag(f, "type");
  if (b == "church" || b == "cathedral" || b == "chapel" || b == "mosque" || b == "temple" || b == "school" ||
      b == "university" || b == "hospital" || b == "public" || b == "civic" || b == "government" || b == "train_station")
    return "civic";
  if (b == "barn" || b == "farm_auxiliary" || b == "shed" || b == "greenhouse" || b == "warehouse" || b == "industrial")
    return "barn";
  if (b == "office") return floors >= 12 ? "highrise" : "office";
  if (b == "commercial" || b == "retail" || b == "supermarket" || b == "kiosk") return floors >= 12 ? "highrise" : "shop";
  if (floors >= 12) return "highrise";
  if (b == "apartments" || b == "dormitory" || floors >= 4) return "apartment";
  return "house";
}

double floors_of(const GeoFeature& f) {
  double n = std::atof(tag(f, "building:levels").c_str());
  if (n <= 0) {
    const double h = std::atof(tag(f, "height").c_str());
    if (h > 0) n = std::round(h / 3.2);
  }
  if (n <= 0) n = 2;
  return std::clamp(std::round(n), 1.0, 60.0);
}

std::string ext_of(const std::string& path) {
  return lower(std::filesystem::path(path).extension().string());
}

bool read_file(const std::filesystem::path& p, std::vector<std::uint8_t>* out) {
  std::ifstream f(p, std::ios::binary);
  if (!f) return false;
  out->assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  return true;
}

}  // namespace

// ───────── OSM XML ─────────
bool read_osm_xml(std::string_view xml, std::vector<GeoFeature>* out, std::string* error) {
  std::unordered_map<std::string, P> nodes;
  std::size_t pos = 0;
  Tag t;
  bool any = false, in_way = false;
  int relations = 0;
  GeoFeature way;
  std::vector<std::string> refs;
  while (next_tag(xml, pos, &t)) {
    if (t.name.empty()) continue;
    if (t.name == "osm") any = true;
    if (t.name == "node" && !t.closing) {
      auto id = t.attrs.find("id"), la = t.attrs.find("lat"), lo = t.attrs.find("lon");
      if (id != t.attrs.end() && la != t.attrs.end() && lo != t.attrs.end())
        nodes[id->second] = {std::atof(lo->second.c_str()), std::atof(la->second.c_str())};
    } else if (t.name == "way") {
      if (!t.closing) {
        in_way = true;
        way = {};
        refs.clear();
      }
      if (t.closing || t.self_closing) {
        in_way = false;
        for (const auto& r : refs) {
          auto it = nodes.find(r);
          if (it != nodes.end()) way.pts.push_back(it->second);
        }
        way.polygon = refs.size() >= 4 && refs.front() == refs.back();
        if (way.polygon) way.pts.pop_back();
        if (way.pts.size() >= 2) out->push_back(std::move(way));
      }
    } else if (t.name == "nd" && in_way) {
      auto r = t.attrs.find("ref");
      if (r != t.attrs.end()) refs.push_back(r->second);
    } else if (t.name == "tag" && in_way) {
      auto k = t.attrs.find("k"), v = t.attrs.find("v");
      if (k != t.attrs.end() && v != t.attrs.end()) way.tags[k->second] = v->second;
    } else if (t.name == "relation" && !t.closing) {
      ++relations;
    }
  }
  if (!any) {
    if (error) *error = "OpenStreetMap XML이 아님 (<osm> 없음)";
    return false;
  }
  if (relations && !out->empty()) out->back().tags["_relations_skipped"] = std::to_string(relations);
  return true;
}

// ───────── GeoJSON ─────────
bool read_geojson(const Json& gj, std::vector<GeoFeature>* out, std::string* error) {
  auto ring = [](const Json& a) {
    std::vector<P> p;
    if (!a.is_arr()) return p;
    for (const auto& c : a.arr())
      if (c.is_arr() && c.size() >= 2 && c[0].is_num() && c[1].is_num()) p.push_back({c[0].as_num(), c[1].as_num()});
    return p;
  };
  std::function<void(const Json&, const std::map<std::string, std::string>&)> geom = [&](const Json& g, const auto& tags) {
    if (!g.is_obj()) return;
    const std::string type = g.str("type");
    const Json& c = g["coordinates"];
    auto add = [&](std::vector<P> pts, bool poly) {
      if (poly && pts.size() >= 2 && pts.front() == pts.back()) pts.pop_back();
      if (pts.size() < (poly ? 3u : 2u)) return;
      out->push_back(GeoFeature{poly, std::move(pts), tags});
    };
    if (type == "LineString") add(ring(c), false);
    else if (type == "MultiLineString" && c.is_arr()) {
      for (const auto& l : c.arr()) add(ring(l), false);
    }
    else if (type == "Polygon" && c.is_arr() && c.size()) add(ring(c[0]), true);
    else if (type == "MultiPolygon" && c.is_arr()) {
      for (const auto& p : c.arr())
        if (p.is_arr() && p.size()) add(ring(p[0]), true);
    } else if (type == "GeometryCollection" && g["geometries"].is_arr())
      for (const auto& x : g["geometries"].arr()) geom(x, tags);
  };
  auto feature = [&](const Json& f) {
    std::map<std::string, std::string> tags;
    if (const Json& pr = f["properties"]; pr.is_obj())
      for (const auto& [k, v] : pr.obj()) {
        if (v.is_str()) tags[k] = v.as_str();
        else if (v.is_num()) tags[k] = v.stringify();
        else if (v.is_bool()) tags[k] = v.as_bool() ? "yes" : "no";
      }
    geom(f["geometry"], tags);
  };
  if (!gj.is_obj()) {
    if (error) *error = "GeoJSON은 객체여야 함";
    return false;
  }
  const std::string type = gj.str("type");
  if (type == "FeatureCollection" && gj["features"].is_arr()) {
    for (const auto& f : gj["features"].arr()) feature(f);
  } else if (type == "Feature") feature(gj);
  else if (!type.empty()) geom(gj, {});
  else {
    if (error) *error = "GeoJSON이 아님 (type 없음)";
    return false;
  }
  return true;
}

// ───────── Shapefile ─────────
bool read_shapefile(std::span<const std::uint8_t> shp, std::span<const std::uint8_t> dbf, std::vector<GeoFeature>* out,
                    std::string* error) {
  if (shp.size() < 100 || be32(shp.data()) != 9994) {
    if (error) *error = "Shapefile(.shp)이 아님";
    return false;
  }
  // .dbf 속성: 필드 이름과 폭, 레코드마다 글
  std::vector<std::pair<std::string, std::size_t>> fields;
  std::size_t dbf_records = 0, dbf_header = 0, dbf_reclen = 0;
  if (dbf.size() >= 32) {
    dbf_records = std::size_t(le32(dbf.data() + 4));
    dbf_header = le16(dbf.data() + 8);
    dbf_reclen = le16(dbf.data() + 10);
    for (std::size_t o = 32; o + 32 <= dbf.size() && dbf[o] != 0x0D; o += 32) {
      std::string name(reinterpret_cast<const char*>(dbf.data() + o), 11);
      name = lower(trim(name.substr(0, name.find('\0'))));
      fields.push_back({name, dbf[o + 16]});
    }
  }
  auto attrs = [&](std::size_t rec) {
    std::map<std::string, std::string> m;
    if (rec >= dbf_records || !dbf_reclen) return m;
    std::size_t o = dbf_header + rec * dbf_reclen + 1;
    for (const auto& [name, w] : fields) {
      if (o + w > dbf.size()) break;
      m[name] = trim(std::string(reinterpret_cast<const char*>(dbf.data() + o), w));
      o += w;
    }
    return m;
  };
  std::size_t pos = 100, rec = 0;
  while (pos + 8 <= shp.size()) {
    const std::size_t len = std::size_t(be32(shp.data() + pos + 4)) * 2;
    const std::size_t c = pos + 8;
    pos = c + len;
    if (pos > shp.size() || len < 4) break;
    const std::int32_t type = le32(shp.data() + c);
    const bool line = type == 3 || type == 13 || type == 23, poly = type == 5 || type == 15 || type == 25;
    const auto tags = attrs(rec++);
    if (!line && !poly) continue;
    if (len < 44) continue;
    const std::int32_t nparts = le32(shp.data() + c + 36), npts = le32(shp.data() + c + 40);
    if (nparts <= 0 || npts <= 0 || 44 + std::size_t(nparts) * 4 + std::size_t(npts) * 16 > len) continue;
    std::vector<std::int32_t> parts(std::size_t(nparts) + 1, npts);
    for (std::int32_t i = 0; i < nparts; ++i) parts[std::size_t(i)] = le32(shp.data() + c + 44 + std::size_t(i) * 4);
    const std::size_t p0 = c + 44 + std::size_t(nparts) * 4;
    for (std::int32_t i = 0; i < nparts; ++i) {
      // 다각형은 바깥 고리(첫 고리)만 쓴다
      if (poly && i > 0) break;
      GeoFeature f;
      f.polygon = poly;
      f.tags = tags;
      for (std::int32_t k = parts[std::size_t(i)]; k < parts[std::size_t(i) + 1] && k < npts; ++k)
        f.pts.push_back({led(shp.data() + p0 + std::size_t(k) * 16), led(shp.data() + p0 + std::size_t(k) * 16 + 8)});
      if (poly && f.pts.size() >= 2 && f.pts.front() == f.pts.back()) f.pts.pop_back();
      if (f.pts.size() >= (poly ? 3u : 2u)) out->push_back(std::move(f));
    }
  }
  return true;
}

// ───────── 도시 원본으로 ─────────
GeoImport features_to_city(const std::vector<GeoFeature>& features, const GeoImportOptions& opts) {
  GeoImport g;
  double lo0 = 1e300, la0 = 1e300, lo1 = -1e300, la1 = -1e300;
  bool geo = true;
  for (const auto& f : features)
    for (const P& p : f.pts) {
      lo0 = std::min(lo0, p[0]), lo1 = std::max(lo1, p[0]), la0 = std::min(la0, p[1]), la1 = std::max(la1, p[1]);
      if (std::fabs(p[0]) > 180 || std::fabs(p[1]) > 90) geo = false;
    }
  if (features.empty()) {
    g.warnings.push_back("가져올 지물이 없음");
    return g;
  }
  g.geographic = geo;
  const double cx = opts.lon0 ? *opts.lon0 : (lo0 + lo1) / 2, cy = opts.lat0 ? *opts.lat0 : (la0 + la1) / 2;
  g.lat0 = geo ? cy : 0;
  g.lon0 = geo ? cx : 0;
  // 경위도 → 미터 (등장방형, 좁은 곳이면 오차가 작다). 북쪽이 -z
  const double kx = geo ? 111320.0 * std::cos(cy * kPi / 180.0) : 1.0, kz = geo ? 110540.0 : 1.0;
  auto to_m = [&](const P& p) { return P{(p[0] - cx) * kx, -(p[1] - cy) * kz}; };
  const double half = opts.max_extent / 2;
  auto inside = [&](const P& p) { return std::fabs(p[0]) <= half && std::fabs(p[1]) <= half; };

  struct RoadC {
    double len;
    int rank;
    Json j;
  };
  std::vector<RoadC> roads;
  struct Bld {
    double area;
    Json j;
  };
  std::vector<Bld> blds;
  struct ZoneC {
    double area;
    Json j;
  };
  std::vector<ZoneC> zones;
  int cropped = 0, footways = 0, relations = 0, other = 0;
  static const std::map<std::string, int> kRank{{"expressway", 0}, {"arterial1", 1}, {"arterial2", 2}, {"collector", 3}, {"local", 4}};
  for (const auto& f : features) {
    if (auto it = f.tags.find("_relations_skipped"); it != f.tags.end()) relations += std::atoi(it->second.c_str());
    std::vector<P> pts;
    for (const P& p : f.pts) pts.push_back(to_m(p));
    bool all_in = true;
    for (const P& p : pts) all_in = all_in && inside(p);
    if (!all_in) {
      ++cropped;
      continue;
    }
    if (!f.polygon) {
      std::string hw = tag(f, "highway");
      if (hw.empty()) hw = tag(f, "fclass");
      const std::string cls = road_class_of(hw);
      if (cls.empty()) {
        if (!hw.empty()) ++footways;
        else ++other;
        continue;
      }
      if (!opts.roads) continue;
      std::vector<P> s = simplify(pts, 0.5, 400);
      if (s.size() < 2) continue;
      double len = 0;
      for (std::size_t i = 1; i < s.size(); ++i) len += std::hypot(s[i][0] - s[i - 1][0], s[i][1] - s[i - 1][1]);
      if (len < 2) continue;
      Json r = Json::object();
      r.set("cls", cls);
      r.set("curve", "line");
      Json a = Json::array();
      for (const P& p : s) a.push(pt_json(p));
      r.set("pts", std::move(a));
      const std::string ow = lower(tag(f, "oneway"));
      if (ow == "yes" || ow == "true" || ow == "1" || ow == "f" || ow == "t") r.set("oneWay", true);
      if (hw == "service" && tag(f, "service") == "alley") road_profile_preset("alley", &r);
      if (const std::string nm = tag(f, "name"); !nm.empty()) r.set("name", nm);
      roads.push_back({len, kRank.at(cls), std::move(r)});
      continue;
    }
    if (is_building(f)) {
      if (!opts.buildings) continue;
      const Rect rc = min_rect(pts);
      if (rc.w < 2 || rc.d < 2) {
        ++other;
        continue;
      }
      const double floors = floors_of(f);
      const std::string style = building_style(f, floors);
      const double w = std::clamp(rc.w, 3.0, 150.0), d = std::clamp(rc.d, 3.0, 150.0);
      Json b = Json::object();
      b.set("x", round2(rc.cx));
      b.set("z", round2(rc.cz));
      b.set("w", round2(w));
      b.set("d", round2(d));
      b.set("rot", round2(rc.rot));
      b.set("floors", floors);
      b.set("style", style);
      Json door = Json::object();
      door.set("x", 0);
      door.set("z", round2(d / 2));
      door.set("w", std::min(2.0, w / 2));
      door.set("h", 2.4);
      door.set("facing", "s");
      Json in = Json::object();
      in.set("mode", "virtual");
      in.set("door", std::move(door));
      in.set("floors", floors);
      in.set("floorH", std::clamp(style_cfg(style).floorH, 2.4, 8.0));
      b.set("interior", std::move(in));
      if (const std::string nm = tag(f, "name"); !nm.empty()) b.set("name", nm);
      blds.push_back({rc.w * rc.d, std::move(b)});
      continue;
    }
    const std::string use = zone_use_of(f);
    if (use.empty()) {
      ++other;
      continue;
    }
    if (!opts.zones) continue;
    std::vector<P> s = simplify(pts, 1.0, 200);
    if (s.size() < 3) continue;
    double area = 0;
    for (std::size_t i = 0; i < s.size(); ++i) area += cross3({0, 0}, s[i], s[(i + 1) % s.size()]) / 2;
    if (std::fabs(area) < 50) continue;
    Json z = Json::object();
    z.set("use", use);
    Json a = Json::array();
    for (const P& p : s) a.push(pt_json(p));
    z.set("poly", std::move(a));
    if (std::string nm = tag(f, "name"); !nm.empty()) {
      // 구역 이름 한도 24자 (UTF-16) 안으로: 바이트로 넉넉히 자른다
      while (nm.size() > 24) {
        nm.pop_back();
        while (!nm.empty() && (static_cast<unsigned char>(nm.back()) & 0xC0) == 0x80) nm.pop_back();
        if (!nm.empty() && (static_cast<unsigned char>(nm.back()) & 0x80)) nm.pop_back();
      }
      if (!nm.empty()) z.set("name", nm);
    }
    zones.push_back({std::fabs(area), std::move(z)});
  }
  // 한도: 큰 길·큰 건물·큰 구역부터 남긴다
  std::stable_sort(roads.begin(), roads.end(), [](const RoadC& a, const RoadC& b) { return a.rank != b.rank ? a.rank < b.rank : a.len > b.len; });
  std::stable_sort(blds.begin(), blds.end(), [](const Bld& a, const Bld& b) { return a.area > b.area; });
  std::stable_sort(zones.begin(), zones.end(), [](const ZoneC& a, const ZoneC& b) { return a.area > b.area; });
  auto cap = [&](auto& v, std::size_t n, const char* what) {
    if (v.size() > n) {
      g.warnings.push_back(std::string(what) + " " + std::to_string(v.size()) + "개 중 큰 것 " + std::to_string(n) + "개만 남김");
      g.skipped += int(v.size() - n);
      v.resize(n);
    }
  };
  cap(roads, 600, "도로");
  cap(blds, 6000, "건물");
  cap(zones, 400, "구역");
  g.min_x = g.min_z = 1e300;
  g.max_x = g.max_z = -1e300;
  auto grow = [&](double x, double z, double r) {
    g.min_x = std::min(g.min_x, x - r), g.max_x = std::max(g.max_x, x + r);
    g.min_z = std::min(g.min_z, z - r), g.max_z = std::max(g.max_z, z + r);
  };
  int n = 0;
  for (auto& r : roads) {
    r.j.set("id", opts.prefix + "-r" + std::to_string(++n));
    for (const auto& p : r.j["pts"].arr()) grow(p[0].as_num(), p[1].as_num(), 0);
    g.roads.push_back(std::move(r.j));
  }
  n = 0;
  for (auto& b : blds) {
    b.j.set("id", opts.prefix + "-b" + std::to_string(++n));
    grow(b.j.num("x", 0), b.j.num("z", 0), std::max(b.j.num("w", 0), b.j.num("d", 0)));
    g.buildings.push_back(std::move(b.j));
  }
  n = 0;
  for (auto& z : zones) {
    z.j.set("id", opts.prefix + "-z" + std::to_string(++n));
    for (const auto& p : z.j["poly"].arr()) grow(p[0].as_num(), p[1].as_num(), 0);
    g.zones.push_back(std::move(z.j));
  }
  if (g.min_x > g.max_x) g.min_x = g.min_z = g.max_x = g.max_z = 0;
  if (cropped) {
    g.warnings.push_back(std::to_string(cropped) + "개는 가져올 수 있는 넓이(" + std::to_string(int(opts.max_extent)) + "m) 밖이라 뺌");
    g.skipped += cropped;
  }
  if (footways) g.warnings.push_back("차가 못 다니는 길 " + std::to_string(footways) + "개는 뺌 (보도·자전거길 등)");
  if (relations) g.warnings.push_back("관계(멀티폴리곤 등) " + std::to_string(relations) + "개는 아직 읽지 않음");
  g.skipped += footways + relations + other;
  return g;
}

bool import_geo_file(const std::string& path, const GeoImportOptions& opts, GeoImport* out, std::string* error) {
  namespace fs = std::filesystem;
  const std::string ext = ext_of(path);
  std::vector<std::uint8_t> bytes;
  if (!read_file(path, &bytes)) {
    if (error) *error = "파일을 읽을 수 없음: " + path;
    return false;
  }
  std::vector<GeoFeature> feats;
  if (ext == ".osm" || ext == ".xml") {
    if (!read_osm_xml(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), &feats, error)) return false;
  } else if (ext == ".geojson" || ext == ".json") {
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    if (!Json::valid(text)) {
      if (error) *error = "JSON이 아님: " + path;
      return false;
    }
    if (!read_geojson(Json::parse(text), &feats, error)) return false;
  } else if (ext == ".shp") {
    std::vector<std::uint8_t> dbf;
    fs::path d = fs::path(path).replace_extension(".dbf");
    if (!read_file(d, &dbf)) read_file(fs::path(path).replace_extension(".DBF"), &dbf);
    if (!read_shapefile(bytes, dbf, &feats, error)) return false;
    if (dbf.empty()) feats.empty() ? void() : void(feats.front().tags["_no_dbf"] = "1");
  } else {
    if (error) *error = "모르는 형식: " + ext + " (.osm .geojson .json .shp)";
    return false;
  }
  *out = features_to_city(feats, opts);
  if (ext == ".shp" && !feats.empty() && feats.front().tags.count("_no_dbf"))
    out->warnings.push_back(".dbf가 없어 속성 없이 읽음 (선은 동네 길, 다각형은 건물로)");
  return true;
}

bool road_profile_preset(std::string_view name, Json* road) {
  auto clear = [&] {
    road->set("lanes", nullptr);
    road->set("oneWay", nullptr);
    // null 칸은 지운다
    auto& o = road->obj();
    o.erase(std::remove_if(o.begin(), o.end(), [](const auto& kv) { return kv.second.is_null(); }), o.end());
  };
  if (name == "2lane") {
    road->set("cls", "local");
    clear();
  } else if (name == "4lane") {
    road->set("cls", "arterial2");
    clear();
  } else if (name == "oneway") {
    road->set("cls", "local");
    clear();
    road->set("oneWay", true);
  } else if (name == "alley") {
    road->set("cls", "local");
    clear();
    Json l = Json::object();
    l.set("lanes", 1);
    l.set("laneW", 2.5);
    l.set("parkR", 0);
    l.set("walk", 0);
    l.set("plant", 0);
    road->set("lanes", std::move(l));
  } else if (name == "expressway" || name == "arterial1" || name == "arterial2" || name == "collector" || name == "local") {
    road->set("cls", std::string(name));
    clear();
  } else {
    return false;
  }
  return true;
}

std::string road_profile_name(const Json& road) {
  const std::string cls = road.str("cls", "local");
  const Json& l = road["lanes"];
  if (road.flag("oneWay", false)) return "oneway";
  if (l.is_obj() && l["walk"].is_num() && l["walk"].as_num() == 0 && l.num("laneW", 9) <= 2.5) return "alley";
  if (!l.is_obj() || l.size() == 0) {
    if (cls == "local") return "2lane";
    if (cls == "arterial2") return "4lane";
  }
  return cls;
}

Json flat_terrain(double min_x, double min_z, double max_x, double max_z, double height) {
  constexpr double cell = 5;
  const double x0 = std::floor(min_x / cell) * cell, z0 = std::floor(min_z / cell) * cell;
  const int cols = int(std::ceil((max_x - x0) / cell)) + 1, rows = int(std::ceil((max_z - z0) / cell)) + 1;
  std::vector<double> cm(std::size_t(std::max(cols, 1)) * std::size_t(std::max(rows, 1)), std::round(height * 100));
  Json g = Json::object();
  g.set("cell", cell);
  g.set("x0", x0);
  g.set("z0", z0);
  g.set("cols", std::max(cols, 1));
  g.set("rows", std::max(rows, 1));
  g.set("encoding", "delta-cm-b64");
  g.set("data", encode_heights(cm));
  Json t = Json::object();
  t.set("grid", std::move(g));
  t.set("edits", Json::array());
  return t;
}

}  // namespace prism::city
