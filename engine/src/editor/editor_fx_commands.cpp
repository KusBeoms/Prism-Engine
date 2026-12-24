// 불·폭발·자국 명령 (자연현상 9단계): 사람(에디터 불·폭발 묶음·오른쪽 클릭)과 AI(MCP)가 같은 명령을 부른다.
//   fx.explode       자리에서 폭발 (입자·빛·그을음·흔들림·열 아지랑이, 둘레 불 영역에 불)
//   fx.decal         GPU 자국 하나 (그을음·검댕·젖은 자국·금·낙엽·물감)
//   fx.clear         폭발·자국을 지우고 불 영역을 처음으로
//   fx.info          지금 폭발·자국·불 영역
//   fire.ignite      불 영역에 불 붙이기 (자리를 주면 그 칸, 아니면 가운데)
//   fire.extinguish  불 영역의 타는 칸을 모두 끈다
// 모두 프레임 일이라 씬에 남지 않고 되돌리기 기록에도 남지 않는다. 불 영역 값(fire 컴포넌트)은 scene.set으로 바꾼다.
#include <algorithm>
#include <cmath>
#include <limits>
#include <string>

#include "editor_impl.hpp"
#include "prism/city/city_model.hpp"
#include "prism/editor/fx.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/water.hpp"
#include "prism/gfx/particles.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

DVec3 vec_of(const Json& j, DVec3 d) {
  if (!j.is_arr() || j.size() != 3) return d;
  return {j[0].is_num() ? j[0].as_num() : d.x, j[1].is_num() ? j[1].as_num() : d.y, j[2].is_num() ? j[2].as_num() : d.z};
}

Json vec_json(DVec3 v) {
  const double a[3] = {v.x, v.y, v.z};
  return Json::numbers(a, a + 3);
}

void push_decal(FxRuntime& fx, const FxDecal& d) {
  fx.decals.push_back(d);
  while (fx.decals.size() > kMaxFxDecals) fx.decals.pop_front();
}

FxRuntime::Fire& fire_runtime(FxRuntime& fx, const FireArea& a) {
  FxRuntime::Fire& f = fx.fires[a.id];
  const auto [nx, nz] = fire_grid_size(a);
  if (f.grid.nx() != nx || f.grid.nz() != nz || f.cell != a.cell_size) {
    f.grid.reset(nx, nz);
    f.cell = a.cell_size;
  }
  return f;
}

std::array<double, 3> arr3(DVec3 v) { return {v.x, v.y, v.z}; }

using Triangles = std::vector<std::array<double, 3>>;

// 건물 충돌 상자의 옆면 넷과 지붕 (에디터 좌표)
Triangles building_triangles(const city::BuildingBox& b) {
  const double r = b.rot_deg * xf::kDeg, c = std::cos(r), s = std::sin(r);
  auto at = [&](double lx, double lz, double y) { return std::array<double, 3>{b.cx + lx * c + lz * s, y, b.cz - lx * s + lz * c}; };
  const double q[4][2] = {{-b.hw, -b.hd}, {-b.hw, b.hd}, {b.hw, b.hd}, {b.hw, -b.hd}};
  Triangles t;
  for (int i = 0; i < 4; ++i) {
    const double *u = q[i], *v = q[(i + 1) % 4];
    const auto a = at(u[0], u[1], b.y0), d = at(v[0], v[1], b.y0), e = at(v[0], v[1], b.y1), f = at(u[0], u[1], b.y1);
    for (const auto& p : {a, d, e, a, e, f}) t.push_back(p);
  }
  const auto a = at(q[0][0], q[0][1], b.y1), d = at(q[1][0], q[1][1], b.y1), e = at(q[2][0], q[2][1], b.y1), f = at(q[3][0], q[3][1], b.y1);
  for (const auto& p : {a, d, e, a, e, f}) t.push_back(p);
  return t;
}

// 점에서 건물 상자까지 (m)
double building_distance(const city::BuildingBox& b, DVec3 p) {
  const double r = b.rot_deg * xf::kDeg, c = std::cos(r), s = std::sin(r), dx = p.x - b.cx, dz = p.z - b.cz;
  const double lx = dx * c - dz * s, lz = dx * s + dz * c;
  return std::hypot(std::max(0.0, std::abs(lx) - b.hw), std::max(0.0, std::abs(lz) - b.hd), std::max({0.0, b.y0 - p.y, p.y - b.y1}));
}

double box_distance(const xf::Box& b, DVec3 p) {
  return std::hypot(std::max({0.0, b.lo.x - p.x, p.x - b.hi.x}), std::max({0.0, b.lo.y - p.y, p.y - b.hi.y}),
                    std::max({0.0, b.lo.z - p.z, p.z - b.hi.z}));
}

FxRuntime::Surface* add_surface(FxRuntime& fx, uint64_t key, Triangles tri, double spacing, const gfx::FireParams& params) {
  if (fx.surfaces.size() >= kMaxFireSurfaces) {
    // 다 타서 더 번지지 않는 것부터 버린다 (검댕 자국은 남는다). 모두 타는 중이면 새로 붙지 않는다
    const auto idle = std::find_if(fx.surfaces.begin(), fx.surfaces.end(), [](const auto& kv) {
      return kv.second.fire.count(gfx::FireGrid::kBurning) == 0 && kv.second.fire.count(gfx::FireGrid::kFuel) == 0;
    });
    if (idle == fx.surfaces.end()) return nullptr;
    fx.surfaces.erase(idle);
  }
  std::vector<gfx::FirePoint> pts = gfx::fire_surface_points(tri, spacing, kFireSurfacePoints);
  if (pts.empty()) return nullptr;
  FxRuntime::Surface& s = fx.surfaces[key];
  s.fire.reset(std::move(pts), spacing);
  s.params = params;
  s.serial = fx.next_surface++;
  return &s;
}

// 메시 노드의 겉면 (없으면 만든다)
FxRuntime::Surface* node_surface(FxRuntime& fx, const Scene& scene, const Flammable& f) {
  if (auto it = fx.surfaces.find(f.id); it != fx.surfaces.end()) return &it->second;
  const Node* n = scene.get(f.id);
  MeshData m;
  if (!n || !node_edit_mesh(*n, &m)) return nullptr;
  Triangles tri;
  tri.reserve(m.indices.size());
  for (const uint32_t i : m.indices) tri.push_back(arr3(f.world.point({m.positions[i][0], m.positions[i][1], m.positions[i][2]})));
  FxRuntime::Surface* s = add_surface(fx, f.id, std::move(tri), f.spacing, f.params);
  if (s) {
    s->base = f.world;
    s->shape = n->components["mesh"].stringify();
  }
  return s;
}

FxRuntime::Surface* building_surface(FxRuntime& fx, size_t index, const city::BuildingBox& b, const gfx::FireParams& from) {
  const uint64_t key = kFireBuilding | uint64_t(index);
  if (auto it = fx.surfaces.find(key); it != fx.surfaces.end()) return &it->second;
  gfx::FireParams p = from;
  p.burn_time = std::max(120.0, from.burn_time);  // 건물은 오래 탄다
  return add_surface(fx, key, building_triangles(b), 2.0, p);
}

// 자리에서 가장 가까운 점에 불을 붙인다 (radius 안의 것 모두, 없으면 가장 가까운 하나). 붙인 수
int ignite_surface(FxRuntime::Surface& s, DVec3 at, double radius) {
  int n = 0;
  size_t best = 0;
  double best_d = 1e300;
  for (size_t i = 0; i < s.fire.size(); ++i) {
    const double d = xf::length(fire_point_now(s, i) - at);
    if (d <= radius) n += s.fire.ignite(i) ? 1 : 0;
    if (d < best_d) best_d = d, best = i;
  }
  if (n == 0 && s.fire.size() && radius <= 0) n = s.fire.ignite(best) ? 1 : 0;
  return n;
}

// 이 씬이 가진 도시의 건물 상자 (예시 도시는 타지 않는다)
std::vector<city::BuildingBox> burnable_buildings(Editor& E, FxRuntime& fx) {
  if (!E.scene().city().is_obj()) return {};
  const city::CityModel& m = E.city_model();
  if (fx.building_rev != m.revision()) {  // 도시가 바뀌면 상자 번호가 달라진다
    std::erase_if(fx.surfaces, [](const auto& kv) { return kv.first >= kFireBuilding; });
    fx.building_rev = m.revision();
  }
  return m.ok() ? m.building_boxes() : std::vector<city::BuildingBox>{};
}

FxDecal soot_at(DVec3 p, DVec3 n, double size, double t, int angle) {
  FxDecal d;
  d.position = p;
  d.normal = n;
  d.size = size;
  d.kind = FxDecalKind::Soot;
  d.start = t;
  d.lifetime = 0;
  d.angle = double(angle % 360);
  return d;
}

}  // namespace

void Editor::snow_tick(double dt) {
  if (!fx.snow.tracks().empty() || !fx.walkers.empty() || scene().nodes().size()) {
    const gfx::RenderSettings look = look_settings();
    const double cover = look.snow_cover;
    if (cover <= 0.05) {  // 눈이 녹으면 자국도 없다
      fx.snow.clear();
      fx.walkers.clear();
      return;
    }
    // 새 눈이 자국을 메운다 (내리는 것 가운데 눈의 몫만큼)
    if (const double snow = look.rain * gfx::snow_share(look); snow > 0) fx.snow.fill(snow, dt);
    ++fx.walk_tick;
    for (const Tracker& t : trackers(scene())) {
      const xf::Box b = node_world_bounds(scene(), t.id);
      if (b.empty()) continue;
      DVec3 foot{(b.lo.x + b.hi.x) / 2, b.lo.y, (b.lo.z + b.hi.z) / 2};
      const double g = ground_height ? ground_height(foot.x, foot.z, foot.y + 0.5) : 0;
      gfx::TrackWalker& w = fx.walkers[t.id];
      w.seen = fx.walk_tick;
      if (!std::isnan(g) && foot.y - g > 0.35 + look.snow_depth) {  // 떠 있으면 자국이 끊긴다
        w.on = false;
        continue;
      }
      fx.snow.walk(w, t.params, foot);
    }
    std::erase_if(fx.walkers, [&](const auto& kv) { return kv.second.seen != fx.walk_tick; });
  }
}

void Editor::ripple_tick(double dt) {
  const double t = env_.seconds;
  fx.ripples.forget(t);
  const std::vector<WakeNode> nodes = wake_nodes(scene());
  if (nodes.empty()) {
    fx.wakes.clear();
    return;
  }
  ++fx.walk_tick;
  const std::vector<WaterBody> waters = water_bodies(scene());
  const gfx::WeatherState& w = env_.weather.current;
  const uint32_t seed = environment_settings().seed;
  const bool fft = ocean_fft();
  for (const WakeNode& n : nodes) {
    gfx::RippleWalker& walker = fx.wakes[n.id];
    walker.seen = fx.walk_tick;
    const gfx::RippleBody body = wake_body(scene(), n);
    double level = std::numeric_limits<double>::quiet_NaN();
    if (const auto hit = water_at(waters, body.center.x, body.center.z, t, w.wind_speed, w.wind_direction, seed, fft)) level = hit->height;
    if (const gfx::RippleEntry e = fx.ripples.move(walker, body, level, t, dt); e.fell)
      splash_sound({body.center.x, level, body.center.z}, std::cbrt(double(body.half_length) * body.half_width * body.half_height), e.speed);
  }
  std::erase_if(fx.wakes, [&](const auto& kv) { return kv.second.seen != fx.walk_tick; });
}

void Editor::fx_surface_tick(double dt, const std::vector<FireArea>& areas) {
  const bool fire_on = std::any_of(fx.fires.begin(), fx.fires.end(),
                                   [](const auto& kv) { return kv.second.grid.count(gfx::FireGrid::kBurning) > 0; });
  if (!fire_on && fx.surfaces.empty()) return;  // 타는 것이 없으면 아무 일도 하지 않는다
  const double t = env_.seconds, weather_on = environment_settings().weather ? 1.0 : 0.0;
  const uint32_t seed = environment_settings().seed;
  const std::vector<Flammable> nodes = flammables(scene());
  // 지워졌거나 메시·크기가 바뀐 노드의 불은 버리고, 움직인 노드는 따라간다
  std::erase_if(fx.surfaces, [&](auto& kv) {
    if (kv.first >= kFireBuilding) return !scene().city().is_obj();
    const auto it = std::find_if(nodes.begin(), nodes.end(), [&](const Flammable& f) { return f.id == kv.first; });
    const Node* n = scene().get(NodeId(kv.first));
    if (it == nodes.end() || !n || n->components["mesh"].stringify() != kv.second.shape) return true;
    kv.second.moved = it->world * xf::inverse(kv.second.base);
    kv.second.params = it->params;
    return false;
  });
  struct Source {
    DVec3 at;
    double reach, weight;
    gfx::FireParams params;
    uint64_t owner;
    bool buildings;
  };
  std::vector<Source> sources;
  auto wind_of = [&](const gfx::WeatherState& w) {
    const double az = w.wind_direction * xf::kDeg;
    return DVec3{std::sin(az) * w.wind_speed, 0, std::cos(az) * w.wind_speed};
  };
  for (auto& [key, s] : fx.surfaces) {
    if (s.fire.count(gfx::FireGrid::kBurning) == 0) continue;
    const gfx::WeatherState w = weather_at(fire_point_now(s, 0));
    const xf::Affine back = xf::inverse(s.moved);
    const DVec3 wind = wind_of(w), up = xf::normalize(back.vector({0, 1, 0}));
    const gfx::FireStep st = s.fire.step(dt, s.params, arr3(back.vector(wind)), arr3(up), w.wetness * weather_on,
                                         w.precipitation * weather_on, seed + uint32_t(key) * 31u + 5u);
    for (const int c : st.newly_burnt) {
      DVec3 n;
      const DVec3 p = fire_point_now(s, size_t(c), &n);
      push_decal(fx, soot_at(p, n, s.fire.spacing() * 1.9, t, c * 37));
    }
  }
  fx.catch_wait += dt;
  if (fx.catch_wait < kFireCatchStep) return;
  const double step = std::min(fx.catch_wait, 2.0);
  fx.catch_wait = 0;
  // 타는 자리 모으기 (물체마다 48곳까지 고르게, 건너뛴 만큼 무겁게)
  auto add = [&](const std::vector<DVec3>& at, double reach, const gfx::FireParams& p, uint64_t owner, bool buildings) {
    const size_t stride = (at.size() + 47) / 48;
    for (size_t i = 0; i < at.size(); i += stride) sources.push_back({at[i], reach, double(stride), p, owner, buildings});
  };
  for (const FireArea& a : areas) {
    const auto it = fx.fires.find(a.id);
    if (it == fx.fires.end() || a.params.spread <= 0) continue;
    const gfx::FireGrid& g = it->second.grid;
    std::vector<DVec3> at;
    for (int z = 0; z < g.nz(); ++z)
      for (int x = 0; x < g.nx(); ++x)
        if (g.state(x, z) == gfx::FireGrid::kBurning) at.push_back(fire_cell_center(a, x, z) + DVec3{0, 0.3, 0});
    if (!at.empty()) add(at, std::max(1.5, a.cell_size * 1.3), a.params, ~uint64_t(a.id), a.buildings);
  }
  for (const auto& [key, s] : fx.surfaces) {
    std::vector<DVec3> at;
    for (size_t i = 0; i < s.fire.size(); ++i)
      if (s.fire.state(i) == gfx::FireGrid::kBurning) at.push_back(fire_point_now(s, i));
    if (!at.empty()) add(at, std::max(1.2, s.fire.spacing() * 1.8), s.params, key, true);
  }
  if (sources.empty()) return;
  auto spread_to = [&](FxRuntime::Surface& s, const Source& src) {
    const gfx::WeatherState w = weather_at(src.at);
    const xf::Affine back = xf::inverse(s.moved);
    s.fire.catch_from(arr3(back.point(src.at)), src.reach, step * src.weight, src.params, arr3(back.vector(wind_of(w))),
                      arr3(xf::normalize(back.vector({0, 1, 0}))), w.wetness * weather_on, seed + s.serial * 131u);
  };
  for (const Flammable& f : nodes) {
    const xf::Box b = node_world_bounds(scene(), f.id);
    for (const Source& src : sources)
      if (src.owner != f.id && box_distance(b, src.at) <= src.reach)
        if (FxRuntime::Surface* s = node_surface(fx, scene(), f)) spread_to(*s, src);
  }
  if (std::any_of(sources.begin(), sources.end(), [](const Source& s) { return s.buildings; })) {
    const std::vector<city::BuildingBox> boxes = burnable_buildings(*this, fx);
    for (size_t i = 0; i < boxes.size(); ++i)
      for (const Source& src : sources)
        if (src.buildings && src.owner != (kFireBuilding | i) && building_distance(boxes[i], src.at) <= src.reach)
          if (FxRuntime::Surface* s = building_surface(fx, i, boxes[i], src.params)) spread_to(*s, src);
  }
  // 겉면 불에서 풀밭(불 영역)으로
  for (const FireArea& a : areas) {
    if (a.params.spread <= 0) continue;
    for (size_t k = 0; k < sources.size(); ++k) {
      const Source& src = sources[k];
      if (src.owner == ~uint64_t(a.id)) continue;
      const auto cell = fire_cell_at(a, src.at);
      if (!cell || std::abs(fire_cell_center(a, cell->first, cell->second).y - src.at.y) > src.reach) continue;
      FxRuntime::Fire& f = fire_runtime(fx, a);
      const uint32_t h = gfx::particle_hash(uint32_t(k) * 7919u ^ gfx::particle_hash(uint32_t(f.grid.steps()) ^ seed ^ uint32_t(a.id) << 12));
      if (double(h) / 4294967296.0 < 1 - std::exp(-a.params.spread * step * src.weight)) f.grid.ignite(cell->first, cell->second);
    }
  }
}

void Editor::fx_tick(double dt) {
  const double t = env_.seconds;
  std::erase_if(fx.explosions, [t](const FxExplosion& e) { return t - e.start > kExplosionLife; });
  std::erase_if(fx.decals, [t](const FxDecal& d) { return d.lifetime > 0 && t - d.start > d.lifetime; });
  snow_tick(dt);
  ripple_tick(dt);
  const std::vector<FireArea> areas = fire_areas(scene());
  std::erase_if(fx.fires, [&areas](const auto& kv) {
    return std::none_of(areas.begin(), areas.end(), [&](const FireArea& a) { return a.id == kv.first; });
  });
  if (dt <= 0) return;
  for (const FireArea& a : areas) {
    FxRuntime::Fire& f = fire_runtime(fx, a);
    if (f.grid.count(gfx::FireGrid::kBurning) == 0) continue;
    // 그 자리 날씨: 바람을 격자 축으로, 젖음, 비 (눈도 끈다)
    const gfx::WeatherState w = weather_at(a.world.t);
    const double az = w.wind_direction * 3.14159265358979 / 180;
    const DVec3 wind{std::sin(az) * w.wind_speed, 0, std::cos(az) * w.wind_speed};
    DVec3 ax = a.world.vector({1, 0, 0}), azv = a.world.vector({0, 0, 1});
    ax = ax * (1.0 / std::max(1e-9, xf::length(ax)));
    azv = azv * (1.0 / std::max(1e-9, xf::length(azv)));
    const double wx = wind.x * ax.x + wind.z * ax.z, wz = wind.x * azv.x + wind.z * azv.z;
    const double weather_on = environment_settings().weather ? 1.0 : 0.0;
    const gfx::FireStep st = f.grid.step(dt, a.params, wx, wz, w.wetness * weather_on, w.precipitation * weather_on,
                                         environment_settings().seed + uint32_t(a.id));
    for (int c : st.newly_burnt) {
      push_decal(fx, soot_at(fire_cell_center(a, c % f.grid.nx(), c / f.grid.nx()), {0, 1, 0}, a.cell_size * 1.3, t, c * 37));
    }
  }
  fx_surface_tick(dt, areas);
}

void Editor::Impl::register_fx_commands() {
  Editor& E = ed;

  def("fx.explode",
      "자리(position, 에디터 좌표)에서 폭발한다: 불덩이·연기·불꽃 입자, 번쩍이는 빛, 그을음 자국(scorch), 화면 흔들림, 열 아지랑이. "
      "ignite가 참이면 둘레(크기 × 1.5) 불 영역 칸과 flammable 메시·도시 건물에 불이 붙는다. size는 불덩이 반지름 어림(m). 씬에 남지 않고 되돌리기 기록에도 남지 않는다",
      R"J({"type":"object","title":"폭발","x-group":"fx","x-history":false,"additionalProperties":false,"required":["position"],
          "properties":{"position":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"자리"},
            "size":{"type":"number","minimum":0.5,"maximum":50,"default":4,"title":"크기 (m)"},
            "scorch":{"type":"boolean","default":true,"title":"그을음 자국"},
            "ignite":{"type":"boolean","default":true,"title":"둘레 불 영역·타는 메시·건물에 불 붙이기"}},
          "x-result":{"type":"object","properties":{"serial":{"type":"integer"},"ignited":{"type":"integer","description":"불이 붙은 칸·겉면 자리 수"}}}})J",
      [&E](const Json& a) {
        FxExplosion x;
        x.serial = E.fx.next_serial++;
        x.position = vec_of(a["position"], {});
        x.size = std::clamp(a.num("size", 4), 0.5, 50.0);
        x.start = E.environment().seconds;
        E.fx.explosions.push_back(x);
        E.sound_explosion(x.position, x.size);
        if (a.flag("scorch", true)) {
          FxDecal d;
          d.position = x.position;
          d.size = x.size * 2.2;
          d.kind = FxDecalKind::Scorch;
          d.start = x.start;
          d.lifetime = 300;
          d.angle = double(x.serial * 53 % 360);
          push_decal(E.fx, d);
        }
        int ignited = 0;
        if (a.flag("ignite", true)) {
          for (const FireArea& area : fire_areas(E.scene())) {
            FxRuntime::Fire& f = fire_runtime(E.fx, area);
            const double r = x.size * 1.5;
            for (int z = 0; z < f.grid.nz(); ++z)
              for (int xx = 0; xx < f.grid.nx(); ++xx)
                if (xf::length(fire_cell_center(area, xx, z) - x.position) <= r && f.grid.ignite(xx, z)) ++ignited;
          }
          const double r = x.size * 1.5;
          for (const Flammable& f : flammables(E.scene()))
            if (box_distance(node_world_bounds(E.scene(), f.id), x.position) <= r)
              if (FxRuntime::Surface* s = node_surface(E.fx, E.scene(), f)) ignited += ignite_surface(*s, x.position, r);
          const std::vector<city::BuildingBox> boxes = burnable_buildings(E, E.fx);
          for (size_t i = 0; i < boxes.size(); ++i)
            if (building_distance(boxes[i], x.position) <= r)
              if (FxRuntime::Surface* s = building_surface(E.fx, i, boxes[i], {})) ignited += ignite_surface(*s, x.position, r);
        }
        Json r = Json::object();
        r.set("serial", double(x.serial));
        r.set("ignited", ignited);
        return ok(std::move(r));
      }, "prism.fx");

  def("fx.decal",
      "자리(position)에 GPU 자국 하나를 찍는다. normal 쪽 면에 붙는다 (자국 상자 안 장면 면에 칠해진다). kind는 scorch 그을음, soot 검댕, "
      "wet 젖은 자국, crack 금, leaves 낙엽, paint 물감. lifetime초 뒤 사라지고(0이면 fx.clear까지), 2048개가 넘으면 오래된 것부터 버린다",
      R"J({"type":"object","title":"자국 찍기","x-group":"fx","x-history":false,"additionalProperties":false,"required":["position"],
          "properties":{"position":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"자리"},
            "normal":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"default":[0,1,0],"title":"붙는 면의 법선"},
            "size":{"type":"number","minimum":0.05,"maximum":50,"default":1,"title":"크기 (m)"},
            "kind":{"type":"string","enum":["scorch","soot","wet","crack","leaves","paint"],"default":"scorch","title":"종류 (그을음, 검댕, 젖은 자국, 금, 낙엽, 물감)"},
            "lifetime":{"type":"number","minimum":0,"maximum":86400,"default":120,"title":"수명 (초, 0이면 지울 때까지)"},
            "angle":{"type":"number","minimum":-360,"maximum":360,"default":0,"title":"돌림 (도)"}},
          "x-result":{"type":"object","properties":{"count":{"type":"integer","description":"지금 자국 수"}}}})J",
      [&E](const Json& a) {
        FxDecal d;
        d.position = vec_of(a["position"], {});
        d.normal = vec_of(a["normal"], {0, 1, 0});
        if (xf::length(d.normal) < 1e-6) return err("normal이 0");
        d.normal = d.normal * (1.0 / xf::length(d.normal));
        d.size = std::clamp(a.num("size", 1), 0.05, 50.0);
        for (size_t i = 0; i < kFxDecalKindNames.size(); ++i)
          if (kFxDecalKindNames[i] == a.str("kind", "scorch")) d.kind = FxDecalKind(int(i));
        d.lifetime = std::clamp(a.num("lifetime", 120), 0.0, 86400.0);
        d.angle = a.num("angle", 0);
        d.start = E.environment().seconds;
        push_decal(E.fx, d);
        Json r = Json::object();
        r.set("count", double(E.fx.decals.size()));
        return ok(std::move(r));
      }, "prism.fx");

  def("snow.track",
      "눈 위에 자국 하나를 찍는다 (눈이 쌓였을 때만 보이고 남는다). direction은 나아가는 쪽, kind는 feet 발자국, wheels 바퀴 한 토막, body 끌린 자국. "
      "저절로 남기려면 노드에 tracks 컴포넌트를 붙인다. 씬에 남지 않는다",
      R"J({"type":"object","title":"눈에 자국 찍기","x-group":"fx","x-history":false,"additionalProperties":false,"required":["position"],
          "properties":{"position":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"자리"},
            "direction":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"default":[0,0,1],"title":"나아가는 쪽"},
            "kind":{"type":"string","enum":["feet","wheels","body"],"default":"feet","title":"자국 종류 (발, 바퀴, 끌린 몸)"},
            "length":{"type":"number","minimum":0.05,"maximum":20,"default":0.3,"title":"길이 (m)"},
            "width":{"type":"number","minimum":0.02,"maximum":20,"default":0.11,"title":"폭 (m)"},
            "press":{"type":"number","minimum":0,"maximum":1,"default":1,"title":"눌린 정도"}},
          "x-result":{"type":"object","properties":{"count":{"type":"integer","title":"자국 수","description":"지금 자국 수"}}}})J",
      [&E](const Json& a) {
        const DVec3 d = vec_of(a["direction"], {0, 0, 1});
        const double l = std::hypot(d.x, d.z);
        if (l < 1e-6) return err("direction이 수평으로 0");
        gfx::SnowTrack t;
        t.at = vec_of(a["position"], {});
        t.dir_x = float(d.x / l);
        t.dir_z = float(d.z / l);
        t.half_length = float(std::clamp(a.num("length", 0.3), 0.05, 20.0) / 2);
        t.half_width = float(std::clamp(a.num("width", 0.11), 0.02, 20.0) / 2);
        t.press = float(std::clamp(a.num("press", 1), 0.0, 1.0));
        for (size_t i = 0; i < gfx::kTrackKindNames.size(); ++i)
          if (gfx::kTrackKindNames[i] == a.str("kind", "feet")) t.kind = gfx::TrackKind(int(i));
        E.fx.snow.add(t);
        Json r = Json::object();
        r.set("count", double(E.fx.snow.tracks().size()));
        return ok(std::move(r));
      }, "prism.fx");

  def("fx.clear",
      "폭발과 자국(눈 위 자국까지)을 모두 지우고 불 영역을 처음(타지 않은 상태)으로 돌린다. ids를 주면 그 불 영역·타는 메시와 거기 남은 검댕만 처음으로 돌린다",
      R"J({"type":"object","title":"불·폭발·자국 지우기","x-group":"fx","x-history":false,"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}}}})J",
      [&E](const Json& a) {
        if (const Json& want = a["ids"]; want.is_arr()) {
          std::vector<FireArea> areas;
          for (const FireArea& area : fire_areas(E.scene()))
            if (std::any_of(want.arr().begin(), want.arr().end(), [&](const Json& v) { return v.is_num() && NodeId(v.as_num()) == area.id; }))
              areas.push_back(area);
          std::vector<xf::Box> meshes;
          for (const Flammable& f : flammables(E.scene()))
            if (std::any_of(want.arr().begin(), want.arr().end(), [&](const Json& v) { return v.is_num() && NodeId(v.as_num()) == f.id; })) {
              meshes.push_back(node_world_bounds(E.scene(), f.id));
              E.fx.surfaces.erase(f.id);
            }
          if (areas.empty() && meshes.empty()) return err("불 영역이나 타는 메시가 없음 (fire·flammable 컴포넌트가 있는 노드를 ids로 준다)");
          for (const FireArea& area : areas) E.fx.fires.erase(area.id);
          std::erase_if(E.fx.decals, [&areas](const FxDecal& d) {
            return d.kind == FxDecalKind::Soot &&
                   std::any_of(areas.begin(), areas.end(), [&d](const FireArea& area) { return fire_cell_at(area, d.position).has_value(); });
          });
          std::erase_if(E.fx.decals, [&meshes](const FxDecal& d) {
            return d.kind == FxDecalKind::Soot &&
                   std::any_of(meshes.begin(), meshes.end(), [&d](const xf::Box& b) { return box_distance(b, d.position) < 0.01; });
          });
          return ok();
        }
        E.fx.explosions.clear();
        E.fx.decals.clear();
        E.fx.fires.clear();
        E.fx.surfaces.clear();
        E.fx.snow.clear();
        return ok();
      }, "prism.fx");

  def("fx.info", "지금 폭발(자리·크기·지난 시간), 자국 수(종류별), 불 영역(칸 수, 타는 칸, 다 탄 칸), 불이 붙은 메시·건물 겉면(자리 수)",
      R"J({"type":"object","title":"불·폭발·자국 정보","x-readonly":true,"x-group":"fx","additionalProperties":false,"properties":{},
          "x-result":{"type":"object","required":["explosions","decals","fires"],"properties":{
            "explosions":{"type":"array","items":{"type":"object","properties":{"serial":{"type":"integer"},
              "position":{"type":"array","items":{"type":"number"}},"size":{"type":"number"},"age":{"type":"number"}}}},
            "decals":{"type":"object","properties":{"count":{"type":"integer"},"by_kind":{"type":"object"}}},
            "drawn":{"type":"object","description":"지난 3D 뷰 프레임에 그린 것","properties":{"decals":{"type":"integer"},"heat_haze":{"type":"boolean"}}},
            "fires":{"type":"array","items":{"type":"object","properties":{"id":{"type":"integer"},"name":{"type":"string"},
              "position":{"type":"array","items":{"type":"number"}},"cells":{"type":"integer"},"burning":{"type":"integer"},"burnt":{"type":"integer"},
              "grid":{"type":"array","items":{"type":"integer"}}}}},
            "snow_tracks":{"type":"integer","title":"눈 위 자국 수"},
            "flammables":{"type":"array","title":"타는 메시","description":"flammable 컴포넌트가 있는 메시","items":{"type":"object","properties":{"id":{"type":"integer"},"name":{"type":"string"},
              "position":{"type":"array","items":{"type":"number"}},"points":{"type":"integer","title":"불 자리 수","description":"불이 붙기 전에는 0"},"burning":{"type":"integer"},"burnt":{"type":"integer"}}}},
            "buildings":{"type":"object","title":"타는 건물","properties":{"count":{"type":"integer"},"burning":{"type":"integer"},"burnt":{"type":"integer"}}}}}})J",
      [&E](const Json&) {
        const double t = E.environment().seconds;
        Json ex = Json::array();
        for (const FxExplosion& x : E.fx.explosions) {
          Json j = Json::object();
          j.set("serial", double(x.serial));
          j.set("position", vec_json(x.position));
          j.set("size", x.size);
          j.set("age", t - x.start);
          ex.push(std::move(j));
        }
        Json kinds = Json::object();
        for (size_t i = 0; i < kFxDecalKindNames.size(); ++i) {
          const auto n = std::count_if(E.fx.decals.begin(), E.fx.decals.end(), [i](const FxDecal& d) { return int(d.kind) == int(i); });
          kinds.set(std::string(kFxDecalKindNames[i]), double(n));
        }
        Json dec = Json::object();
        dec.set("count", double(E.fx.decals.size()));
        dec.set("by_kind", std::move(kinds));
        Json fires = Json::array();
        for (const FireArea& a : fire_areas(E.scene())) {
          const auto [nx, nz] = fire_grid_size(a);
          const Node* n = E.scene().get(a.id);
          Json j = Json::object();
          j.set("id", double(a.id));
          j.set("name", n ? n->name : std::string());
          j.set("position", vec_json(a.world.t));
          j.set("cells", double(nx * nz));
          const auto it = E.fx.fires.find(a.id);
          const bool live = it != E.fx.fires.end() && it->second.grid.nx() == nx && it->second.grid.nz() == nz;
          j.set("burning", live ? double(it->second.grid.count(gfx::FireGrid::kBurning)) : 0.0);
          j.set("burnt", live ? double(it->second.grid.count(gfx::FireGrid::kBurnt)) : 0.0);
          const double g[2] = {double(nx), double(nz)};
          j.set("grid", Json::numbers(g, g + 2));
          fires.push(std::move(j));
        }
        Json r = Json::object();
        r.set("explosions", std::move(ex));
        r.set("decals", std::move(dec));
        r.set("fires", std::move(fires));
        r.set("snow_tracks", double(E.fx.snow.tracks().size()));
        auto counts = [](Json& j, double burning, double burnt) {
          j.set("burning", burning);
          j.set("burnt", burnt);
        };
        Json meshes = Json::array();
        for (const Flammable& f : flammables(E.scene())) {
          const Node* n = E.scene().get(f.id);
          const auto it = E.fx.surfaces.find(f.id);
          const bool live = it != E.fx.surfaces.end();
          Json j = Json::object();
          j.set("id", double(f.id));
          j.set("name", n ? n->name : std::string());
          j.set("position", vec_json(f.world.t));
          j.set("points", live ? double(it->second.fire.size()) : 0.0);
          counts(j, live ? it->second.fire.count(gfx::FireGrid::kBurning) : 0, live ? it->second.fire.count(gfx::FireGrid::kBurnt) : 0);
          meshes.push(std::move(j));
        }
        r.set("flammables", std::move(meshes));
        double houses = 0, burning = 0, burnt = 0;
        for (const auto& [key, s] : E.fx.surfaces)
          if (key >= kFireBuilding) {
            ++houses;
            burning += s.fire.count(gfx::FireGrid::kBurning);
            burnt += s.fire.count(gfx::FireGrid::kBurnt);
          }
        Json bj = Json::object();
        bj.set("count", houses);
        counts(bj, burning, burnt);
        r.set("buildings", std::move(bj));
        Json drawn = Json::object();
        drawn.set("decals", E.view().fx_decals);
        drawn.set("heat_haze", E.view().heat_haze);
        r.set("drawn", std::move(drawn));
        return ok(std::move(r));
      }, "prism.fx");

  def("fire.ignite",
      "불 영역이나 flammable 메시(ids, 없으면 고른 것)에 불을 붙인다. position(에디터 좌표)을 주면 그 칸(메시는 가장 가까운 자리), 아니면 가운데 칸(메시는 맨 아래). "
      "position만 주고 고른 불 영역·메시가 없으면 3 m 안의 도시 건물에 붙인다. 씬에 남지 않는다",
      R"J({"type":"object","title":"불 붙이기","x-group":"fire","x-history":false,"x-context":["node"],"x-when":{"has":["fire","flammable"]},"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
            "position":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"자리"}},
          "x-result":{"type":"object","properties":{"ignited":{"type":"integer"}}}})J",
      [this, &E](const Json& a) {
        const std::vector<NodeId> ids = ids_or_selection(a);
        int ignited = 0, areas = 0;
        for (const FireArea& area : fire_areas(E.scene())) {
          if (std::find(ids.begin(), ids.end(), area.id) == ids.end()) continue;
          ++areas;
          FxRuntime::Fire& f = fire_runtime(E.fx, area);
          std::pair<int, int> c{f.grid.nx() / 2, f.grid.nz() / 2};
          if (a["position"].is_arr()) {
            const auto at = fire_cell_at(area, vec_of(a["position"], {}));
            if (!at) continue;
            c = *at;
          }
          if (f.grid.ignite(c.first, c.second)) ++ignited;
        }
        for (const Flammable& f : flammables(E.scene())) {
          if (std::find(ids.begin(), ids.end(), f.id) == ids.end()) continue;
          ++areas;
          const xf::Box b = node_world_bounds(E.scene(), f.id);
          const DVec3 low{(b.lo.x + b.hi.x) / 2, b.lo.y, (b.lo.z + b.hi.z) / 2};
          if (FxRuntime::Surface* s = node_surface(E.fx, E.scene(), f)) ignited += ignite_surface(*s, vec_of(a["position"], low), 0);
        }
        if (areas == 0 && a["position"].is_arr()) {
          const DVec3 p = vec_of(a["position"], {});
          const std::vector<city::BuildingBox> boxes = burnable_buildings(E, E.fx);
          size_t best = boxes.size();
          double near = 3;
          for (size_t i = 0; i < boxes.size(); ++i)
            if (const double d = building_distance(boxes[i], p); d <= near) near = d, best = i;
          if (best < boxes.size()) {
            ++areas;
            if (FxRuntime::Surface* s = building_surface(E.fx, best, boxes[best], {})) ignited += ignite_surface(*s, p, 0);
          }
        }
        if (areas == 0) return err("불 영역·타는 메시가 없음 (fire·flammable 컴포넌트가 있는 노드를 고르거나 ids로 준다)");
        Json r = Json::object();
        r.set("ignited", ignited);
        return ok(std::move(r));
      }, "prism.fx");

  def("fire.extinguish", "불 영역·타는 메시(ids, 없으면 건물까지 씬의 모두)의 불을 끈다 (다 탄 자리는 그대로)",
      R"J({"type":"object","title":"불 끄기","x-group":"fire","x-history":false,"x-context":["node"],"x-when":{"has":["fire","flammable"]},"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}}},
          "x-result":{"type":"object","properties":{"extinguished":{"type":"integer"}}}})J",
      [&E](const Json& a) {
        std::vector<NodeId> ids;
        if (const Json& want = a["ids"]; want.is_arr())
          for (const Json& v : want.arr())
            if (v.is_num()) ids.push_back(NodeId(v.as_num()));
        int n = 0;
        for (auto& [id, f] : E.fx.fires) {
          if (!ids.empty() && std::find(ids.begin(), ids.end(), id) == ids.end()) continue;
          n += f.grid.count(gfx::FireGrid::kBurning);
          f.grid.extinguish();
        }
        for (auto& [key, s] : E.fx.surfaces) {
          if (!ids.empty() && std::find(ids.begin(), ids.end(), NodeId(key)) == ids.end()) continue;
          n += s.fire.count(gfx::FireGrid::kBurning);
          s.fire.extinguish();
        }
        Json r = Json::object();
        r.set("extinguished", n);
        return ok(std::move(r));
      }, "prism.fx");
}

}  // namespace prism::editor
