// 편집하는 도시 한 벌 (city_model.hpp)
#include "prism/city/city_model.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <numbers>

#include "live_city.hpp"
#include "prism/city/partial_build.hpp"
#include "prism/city/roads.hpp"
#include "prism/city/terrain.hpp"
#include "prism/city/validate.hpp"

namespace prism::city {

namespace {
// "roads[2].pts[1]" → ["roads", 2, "pts", 1]
struct Step {
  std::string key;
  long index = -1;
};
std::vector<Step> parse_path(std::string_view p) {
  std::vector<Step> out;
  std::size_t i = 0;
  while (i < p.size()) {
    if (p[i] == '.') {
      ++i;
      continue;
    }
    if (p[i] == '[') {
      std::size_t j = p.find(']', i);
      if (j == std::string_view::npos) break;
      Step s;
      s.index = 0;
      for (std::size_t k = i + 1; k < j; ++k)
        if (p[k] >= '0' && p[k] <= '9') s.index = s.index * 10 + (p[k] - '0');
      out.push_back(s);
      i = j + 1;
      continue;
    }
    std::size_t j = i;
    while (j < p.size() && p[j] != '.' && p[j] != '[') ++j;
    out.push_back({std::string(p.substr(i, j - i)), -1});
    i = j;
  }
  return out;
}

bool as_point(const Json& v, double* x, double* z) {
  if (v.is_arr() && v.size() >= 2 && v[0].is_num() && v[1].is_num()) {
    *x = v[0].as_num();
    *z = v[1].as_num();
    return true;
  }
  if (v.is_obj() && v["x"].is_num() && v["z"].is_num()) {
    *x = v["x"].as_num();
    *z = v["z"].as_num();
    return true;
  }
  return false;
}
// 점 목록이면 가운데
bool centroid(const Json& v, double* x, double* z) {
  if (!v.is_arr() || v.size() == 0) return false;
  double sx = 0, sz = 0;
  int n = 0;
  for (const auto& p : v.arr()) {
    double px, pz;
    if (as_point(p, &px, &pz)) {
      sx += px;
      sz += pz;
      ++n;
    }
  }
  if (!n) return false;
  *x = sx / n;
  *z = sz / n;
  return true;
}
bool position_of(const Json& v, double* x, double* z) {
  if (as_point(v, x, z)) return true;
  if (v.is_obj()) {
    if (centroid(v["pts"], x, z)) return true;
    if (centroid(v["poly"], x, z)) return true;
    if (as_point(v["at"], x, z)) return true;
  }
  return centroid(v, x, z);
}

double cross(const P2& o, const P2& a, const P2& b) { return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0]); }

// 돌린 사각형 안인가 (rot는 도, 축은 obb_axes와 같다: 로컬 x = (cos, -sin), 로컬 z = (sin, cos))
bool in_obb(double px, double pz, double cx, double cz, double hw, double hd, double rot_deg) {
  const double r = rot_deg * std::numbers::pi / 180;
  const double dx = px - cx, dz = pz - cz;
  const double lx = dx * std::cos(r) - dz * std::sin(r);
  const double lz = dx * std::sin(r) + dz * std::cos(r);
  return std::abs(lx) <= hw && std::abs(lz) <= hd;
}
}  // namespace

bool point_in_poly(const std::vector<P2>& poly, double x, double z) {
  bool in = false;
  for (std::size_t i = 0, j = poly.size() ? poly.size() - 1 : 0; i < poly.size(); j = i++) {
    const auto& a = poly[i];
    const auto& b = poly[j];
    if ((a[1] > z) != (b[1] > z) && x < (b[0] - a[0]) * (z - a[1]) / (b[1] - a[1]) + a[0]) in = !in;
  }
  return in;
}

std::vector<P2> hull_of(std::vector<P2> p) {
  std::sort(p.begin(), p.end());
  p.erase(std::unique(p.begin(), p.end()), p.end());
  if (p.size() < 3) return p;
  std::vector<P2> h(2 * p.size());
  std::size_t k = 0;
  for (std::size_t i = 0; i < p.size(); ++i) {
    while (k >= 2 && cross(h[k - 2], h[k - 1], p[i]) <= 0) --k;
    h[k++] = p[i];
  }
  for (std::size_t i = p.size() - 1, t = k + 1; i > 0; --i) {
    while (k >= t && cross(h[k - 2], h[k - 1], p[i - 1]) <= 0) --k;
    h[k++] = p[i - 1];
  }
  h.resize(k - 1);
  return h;
}

CityModel::CityModel() = default;
CityModel::~CityModel() = default;

// 검증된 원본으로 결과와 칸을 만든다. 이어 만들 수 있으면 바뀐 자리만
void CityModel::rebuild(const Json& city) {
  if (built_ && source_ && source_->json == city) return;  // 미리 보던 그대로 확정했다
  CellDiff ignore;
  if (partial_ && partial_->can_continue(city) && partial_->update(city, ignore)) return;
  // 처음부터. 옛 결과를 먼저 버려 옛것과 새것을 함께 들지 않는다
  auto drop = [&] {
    partial_.reset();
    built_.reset();
    source_.reset();
  };
  drop();
  if (cell_ == PartialBuild::kCell && PartialBuild::supports(city)) {
    source_ = std::make_unique<CitySource>();
    built_ = std::make_unique<CityBuildResult>();
    partial_ = std::make_unique<PartialBuild>(*source_, *built_, mesh_, cells_);
    if (partial_->update(city, ignore)) return;
    drop();
  }
  cells_.clear();
  source_ = std::make_unique<CitySource>(read_source(city, false));
  built_ = std::make_unique<CityBuildResult>(build_city(*source_));
  mesh_ = preview_mesh(*built_, &city["terrain"]);
  cells_ = split_cells(mesh_, cell_);
  // 나눈 뒤에는 칸(cells)만 쓴다. 온 도시 삼각형과, 메시로 만든 도로 띠 JSON을 들고 있지 않는다 (4 km에서 1 GB)
  std::vector<PreviewVertex>().swap(mesh_.triangles);
  built_->base.compiled.erase("ribbons");
}

void CityModel::drop_all() {
  partial_.reset();
  built_.reset();
  source_.reset();
  mesh_ = PreviewMesh{};
  cells_.clear();
}

bool CityModel::update(const Json& city, double cell) {
  if (have_ && cell == cell_ && city == source_json_) return false;
  if (live_) end_live();
  exact_live_ = false;  // 미리 보던 것에서 이어 간다
  exact_off_ = false;
  have_ = true;
  cell_ = cell;
  ++revision_;
  source_json_ = city;
  error_.clear();
  verrors_.clear();
  if (city.is_null()) {
    // 도시 없음
  } else if (!city.is_obj()) {
    error_ = "도시 원본이 없음";
  } else {
    // 웹 빌드는 예외를 잡지 못하므로 검증을 먼저 한다
    auto v = validate_city_source(city);
    if (!v.ok) {
      verrors_ = std::move(v.errors);
      error_ = "도시 원본 검증 오류 " + std::to_string(verrors_.size()) + "개";
    } else {
      const auto t0 = std::chrono::steady_clock::now();
      rebuild(city);
      build_ms_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    }
  }
  if (!error_.empty() || city.is_null()) drop_all();
  // 앞 판과 해시가 다른 칸
  diff_ = {};
  std::map<CellKey, uint64_t> now;
  for (const auto& [k, c] : cells_) {
    const auto it = committed_.find(k);
    if (it == committed_.end() || it->second != c.hash) diff_.changed.push_back(k);
    now.emplace_hint(now.end(), k, c.hash);
  }
  for (const auto& [k, h] : committed_) if (!now.count(k)) diff_.removed.push_back(k);
  diff_.total = cells_.size();
  committed_ = std::move(now);
  return true;
}

bool CityModel::live(const Json& next) {
  if (empty()) {  // 도시 없는 씬에 첫 도로·붓을 그어 보는 중: 그 판을 그대로 만들고, 끝나면 다시 비운다
    if (!validate_city_source(next).ok) return false;
    if (built_ && source_ && source_->json == next) return true;
    rebuild(next);
    exact_live_ = true;
    ++live_revision_;
    return true;
  }
  if (!built_ || !source_) return false;
  // 도로가 그대로면(붓·칠하기) 바로 다시 만든다: 보이는 것이 확정한 결과와 같다
  if (!live_ && !exact_off_ && partial_ && next["roads"] == source_json_["roads"] && partial_->can_continue(next)) {
    if (!validate_city_source(next).ok) return false;
    if (source_->json == next) {
      if (!exact_live_) ++live_revision_;
      exact_live_ = true;
      return true;
    }
    CellDiff d;
    exact_live_ = true;
    if (partial_->update(next, d)) {
      if (!d.changed.empty() || !d.removed.empty()) ++live_revision_;
      return true;
    }
    partial_.reset();
    built_.reset();   // 쓸 수 없는 결과다. 확정한 원본으로 되돌린다
    exact_off_ = true;
  }
  if (exact_live_) end_live();
  if (!live_) live_ = std::make_unique<LiveCity>(*built_, *source_, source_json_, cell_, cells_);
  if (live_->update(next)) ++live_revision_;
  return true;
}

void CityModel::end_live() {
  if (exact_live_) {
    exact_live_ = false;
    if (empty()) drop_all();
    else rebuild(source_json_);
    ++live_revision_;
  }
  if (!live_) return;
  live_->restore();
  live_.reset();
  ++live_revision_;
}

const CityBuildResult* CityModel::full_result() const {
  if (built_ && partial_) partial_->complete();
  return built_.get();
}
const std::vector<Rej>& CityModel::rejects() const {
  static const std::vector<Rej> none;
  if (!built_) return none;
  return partial_ ? partial_->rejects() : built_->rejected;
}

void CityModel::locate(CityIssue& is) const {
  double x = 0, z = 0;
  if (is.level == "error") {
    // 경로를 따라 내려가며 자리를 알 수 있는 가장 깊은 값을 쓴다
    const Json* v = &source_json_;
    bool found = false;
    for (const auto& s : parse_path(is.where)) {
      const Json* next = nullptr;
      if (s.index >= 0) {
        if (v->is_arr() && static_cast<std::size_t>(s.index) < v->size()) next = &(*v)[static_cast<std::size_t>(s.index)];
      } else if (v->is_obj() && v->has(s.key)) {
        next = &(*v)[s.key];
      }
      if (!next) break;
      v = next;
      double px, pz;
      if (position_of(*v, &px, &pz)) {
        x = px;
        z = pz;
        found = true;
      }
    }
    if (found) {
      is.has_pos = true;
      is.x = x;
      is.z = z;
    }
    return;
  }
  // 주인 id: 도로, 필지, 건물, 구역, 예외
  if (built_) {
    for (const auto& r : built_->base.debug.roads)
      if (r.id == is.where && r.n > 0) {
        const auto p = point_at(r, r.length / 2);
        is.has_pos = true;
        is.x = p.x;
        is.z = p.z;
        return;
      }
    const Json& c = built_->base.compiled;
    for (const char* key : {"parcels", "buildings"})
      for (const auto& o : c[key].arr())
        if (o.str("id") == is.where && as_point(o, &x, &z)) {
          is.has_pos = true;
          is.x = x;
          is.z = z;
          return;
        }
  }
  for (const char* key : {"roads", "zones", "parcels", "buildings", "exceptions", "nodes", "anchors"})
    for (const auto& o : source_json_[key].arr())
      if (o.str("id") == is.where && position_of(o, &x, &z)) {
        is.has_pos = true;
        is.x = x;
        is.z = z;
        return;
      }
}

std::vector<CityIssue> CityModel::issues() const {
  std::vector<CityIssue> out;
  for (const auto& e : verrors_) out.push_back({"error", e.path, e.code, e.msg});
  if (!error_.empty() && verrors_.empty()) out.push_back({"error", "", "source", error_});
  if (built_) {
    for (const auto& r : rejects()) out.push_back({"reject", r.owner, r.code, r.msg});
    for (const auto& r : built_->base.warnings) out.push_back({"warning", r.owner, r.code, r.msg});
  }
  for (auto& is : out) locate(is);
  return out;
}

std::optional<double> CityModel::ground(double x, double z) const {
  if (!built_) return std::nullopt;
  const Terrain& t = live_ ? live_->ground() : built_->base.debug.terrainFinal;
  if (!inside_grid(t, x, z)) return std::nullopt;
  return sample_bilinear(t, x, z);
}

std::optional<RoadHit> CityModel::road_at(double x, double z, double radius) const {
  if (!built_) return std::nullopt;
  std::optional<RoadHit> best;
  for (const auto& r : built_->base.debug.roads) {
    if (r.n < 2) continue;
    const Nearest nr = nearest_on_road(r, x, z);
    const auto p = point_at(r, nr.s);
    const auto [hl, hr] = half_widths(r, city::locate(r, nr.s).i);
    const double dx = x - p.x, dz = z - p.z;
    const bool right = dx * -p.tz + dz * p.tx > 0;
    // 도로 폭 밖에서 잰 거리로 고른다 (넓은 도로가 앞선다)
    const double edge = std::max(0.0, nr.dist - (right ? hr : hl));
    if (edge > radius) continue;
    if (!best || edge < best->dist) best = RoadHit{r.id, nr.s, edge, p.x, p.z, right};
  }
  return best;
}

SnapHit CityModel::snap(double x, double z, std::string_view mode, double radius) const {
  SnapHit hit;
  const auto rh = road_at(x, z, radius);
  if (!rh) return hit;
  const RoadGeo* road = nullptr;
  for (const auto& r : built_->base.debug.roads)
    if (r.id == rh->road) road = &r;
  if (!road) return hit;
  const auto p = point_at(*road, rh->s);
  const double nx = -p.tz, nz = p.tx;  // 오른쪽
  const double d = (x - p.x) * nx + (z - p.z) * nz;
  const bool right = d > 0;
  const Edges e = side_edges(p.sec.data(), right);
  const double sign = right ? 1 : -1;
  struct Cand {
    double off;
    const char* kind;
  };
  std::vector<Cand> cands;
  if (mode == "center" || mode == "any") cands.push_back({0, "center"});
  if (mode == "edge" || mode == "any") cands.push_back({sign * e.e1, "edge"});
  if (mode == "walk" || mode == "any")
    if (e.e4 > e.e3 + 0.05) cands.push_back({sign * (e.e3 + e.e4) / 2, "walk"});
  if (mode == "lane" || mode == "any") {
    const bool one = p.sec[sec::kOneWay] > 0.5;
    const int n = std::max(1, static_cast<int>(std::lround(p.sec[sec::kLanesN])));
    if (one) {
      const double w = 2 * e.e1 / n;
      for (int i = 0; i < n; ++i) cands.push_back({-e.e1 + (i + 0.5) * w, "lane"});
    } else {
      const double w = (e.e1 - e.e0) / n;
      for (int i = 0; i < n; ++i) cands.push_back({sign * (e.e0 + (i + 0.5) * w), "lane"});
    }
  }
  if (cands.empty()) return hit;
  const Cand* best = &cands[0];
  for (const auto& c : cands)
    if (std::abs(c.off - d) < std::abs(best->off - d)) best = &c;
  hit.ok = true;
  hit.road = road->id;
  hit.kind = best->kind;
  hit.s = rh->s;
  hit.offset = best->off;
  hit.x = p.x + nx * best->off;
  hit.z = p.z + nz * best->off;
  hit.y = p.y;
  if (hit.kind == "walk")
    if (auto g = ground(hit.x, hit.z)) hit.y = *g;
  return hit;
}

std::optional<BuildingHit> CityModel::building_at(double x, double z) const {
  if (!built_) return std::nullopt;
  for (const auto& c : built_->base.compiled["colliders"].arr()) {
    const Json& s = c["shape"];
    if (s.str("t") != "obb") continue;
    const double y0 = c.num("y0", 0), y1 = c.num("y1", 0);
    if (y1 - y0 <= 3.5) continue;
    if (!in_obb(x, z, s.num("cx", 0), s.num("cz", 0), s.num("hw", 0), s.num("hd", 0), s.num("rotDeg", 0))) continue;
    if (auto b = building(c.str("owner"))) return b;
  }
  return std::nullopt;
}

std::vector<BuildingBox> CityModel::building_boxes() const {
  std::vector<BuildingBox> out;
  if (!built_) return out;
  for (const auto& c : built_->base.compiled["colliders"].arr()) {
    const Json& s = c["shape"];
    if (s.str("t") != "obb") continue;
    const double y0 = c.num("y0", 0), y1 = c.num("y1", 0);
    if (y1 - y0 <= 3.5) continue;
    out.push_back({s.num("cx", 0), s.num("cz", 0), s.num("hw", 0), s.num("hd", 0), s.num("rotDeg", 0), y0, y1});
  }
  return out;
}

std::optional<BuildingHit> CityModel::building(std::string_view id) const {
  if (!built_) return std::nullopt;
  for (const auto& b : built_->base.compiled["buildings"].arr()) {
    if (b.str("id") != id) continue;
    BuildingHit h;
    h.id = b.str("id");
    h.x = b.num("x", 0);
    h.z = b.num("z", 0);
    h.w = b.num("w", 0);
    h.d = b.num("d", 0);
    h.rot = b.num("rot", 0);
    h.y0 = b.num("groundY", 0);
    h.style = b.str("style");
    h.floors = int(b.num("floors", 1));
    h.y1 = h.y0 + b.num("floors", 1) * b["interior"].num("floorH", 3);
    h.generated = b.has("parcel") && b.str("parcel").rfind("p-", 0) == 0;
    return h;
  }
  return std::nullopt;
}

std::vector<Frontage> CityModel::frontages(double x, double z, double max_dist) const {
  std::vector<Frontage> out;
  if (!built_) return out;
  constexpr int kBins = 64;
  struct Bin {
    double dist = 1e18;
    int road = -1;
    double s = 0;
  };
  std::array<Bin, kBins> bins{};
  const auto& roads = built_->base.debug.roads;
  for (std::size_t ri = 0; ri < roads.size(); ++ri) {
    const auto& r = roads[ri];
    for (int i = 0; i < r.n; ++i) {
      const std::size_t k = static_cast<std::size_t>(i);
      const double dx = r.x[k] - x, dz = r.z[k] - z;
      const double dist = std::hypot(dx, dz);
      if (dist > max_dist || dist < 1e-6) continue;
      double a = std::atan2(dz, dx) / (2 * std::numbers::pi);
      if (a < 0) a += 1;
      const auto b = static_cast<std::size_t>(std::min(kBins - 1, static_cast<int>(a * kBins)));
      if (dist < bins[b].dist) bins[b] = {dist, static_cast<int>(ri), r.s[k]};
    }
  }
  // 도로마다 보이는 s 범위
  std::map<int, std::pair<double, double>> range;
  std::map<int, double> nearest;
  for (const auto& b : bins) {
    if (b.road < 0) continue;
    auto [it, fresh] = range.try_emplace(b.road, b.s, b.s);
    if (!fresh) {
      it->second.first = std::min(it->second.first, b.s);
      it->second.second = std::max(it->second.second, b.s);
    }
    auto [nt, nf] = nearest.try_emplace(b.road, b.dist);
    if (!nf) nt->second = std::min(nt->second, b.dist);
  }
  for (const auto& [ri, sr] : range) {
    const auto& r = roads[static_cast<std::size_t>(ri)];
    Frontage f;
    f.road = r.id;
    f.s0 = sr.first;
    f.s1 = sr.second;
    f.dist = nearest[ri];
    const auto p = point_at(r, (f.s0 + f.s1) / 2);
    f.right = (x - p.x) * -p.tz + (z - p.z) * p.tx > 0;
    out.push_back(f);
  }
  std::sort(out.begin(), out.end(), [](const Frontage& a, const Frontage& b) { return a.dist < b.dist; });
  return out;
}

std::string CityModel::zone_at(double x, double z) const {
  if (!source_) return {};
  for (const auto& zs : source_->zones)
    if (point_in_poly(zs.poly, x, z)) return zs.id;
  return {};
}

}  // namespace prism::city
