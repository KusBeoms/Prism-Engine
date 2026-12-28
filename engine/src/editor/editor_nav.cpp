// 길 찾기·차로·군중 명령 (C5-1 300–303, 플러그인 prism.nav).
//  - 설정과 손질(끈 차로·더한 차로)은 "길 찾기" 노드의 navigation 컴포넌트에 둔다. 그래서 저장되고 실행 취소된다.
//  - 칸(걸을 수 있음·차도·가파름·막힘)은 에디터가 들고 있고, 씬·도시가 바뀌면 고친 타일만 다시 잰다 (nav_refresh).
//  - nav.sim.*: 에디터 안에서 사람과 차를 돌려 보고 멈춘다 (기록에 남지 않는다).
#include <algorithm>
#include <bit>
#include <cmath>
#include <set>
#include <string>
#include <vector>

#include "editor_impl.hpp"
#include "prism/city/city_model.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/colliders.hpp"
#include "prism/editor/nav.hpp"
#include "prism/editor/physics.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

constexpr const char* kPlugin = "prism.nav";
constexpr const char* kComp = "navigation";

std::string schema(const char* title, const char* props, const char* extra = "") {
  return std::string(R"J({"type":"object","title":")J") + title + R"J(","x-group":"nav","additionalProperties":false,)J" + extra +
         R"J("properties":{)J" + props + "}}";
}

double r3(double v) { return std::round(v * 1000.0) / 1000.0; }
Json vec(DVec3 p) {
  Json j = Json::array();
  j.push(r3(p.x));
  j.push(r3(p.y));
  j.push(r3(p.z));
  return j;
}
std::optional<DVec3> vec_of(const Json& v) {
  if (!v.is_arr() || v.size() < 2) return std::nullopt;
  for (size_t i = 0; i < v.size(); ++i)
    if (!v[i].is_num()) return std::nullopt;
  if (v.size() == 2) return DVec3{v[0].as_num(), 0, v[1].as_num()};
  return DVec3{v[0].as_num(), v[1].as_num(), v[2].as_num()};
}

uint64_t mix(uint64_t h, uint64_t v) {
  h ^= v + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
  return h * 0xff51afd7ed558ccdULL;
}
uint64_t text_hash(const std::string& s) {
  uint64_t h = 1469598103934665603ULL;
  for (unsigned char c : s) h = (h ^ c) * 1099511628211ULL;
  return h;
}

Json stats_json(const nav::BuildStats& s) {
  Json j = Json::object();
  j.set("tiles", s.tiles);
  j.set("rebuilt", s.rebuilt);
  j.set("kept", s.kept);
  j.set("removed", s.removed);
  j.set("ms", r3(s.ms));
  j.set("walk_m2", r3(s.walk_m2));
  j.set("road_m2", r3(s.road_m2));
  j.set("steep_m2", r3(s.steep_m2));
  j.set("blocked_m2", r3(s.blocked_m2));
  return j;
}

}  // namespace

NodeId Editor::nav_node() {
  const Scene& sc = scene();
  for (const NodeId id : sc.with(kComp))
    if (sc.get(id)->components[kComp].is_obj()) return id;
  return 0;
}

void Editor::nav_inputs(const nav::Settings& s, nav::Inputs* out, phys::World* solids, bool city_same) {
  nav::Inputs& in = *out;
  std::vector<nav::Obstacle> city_obstacles = std::move(in.obstacles);
  in = {};
  if (city_same) in.obstacles = std::move(city_obstacles);  // 플레이 중에는 도시의 것만 들어 있다
  const bool game = play_data_ != nullptr && play_info_.mode == "game";
  const Scene& sc = game ? *scene(play_info_.scene) : scene();
  city::CityModel* city = s.use_city ? &city_model() : nullptr;
  // 도시가 바뀐 칸만 다시 (한 번에 한 판씩 늘었을 때만 바뀐 칸을 안다)
  double x0 = s.center_x - s.size / 2, x1 = s.center_x + s.size / 2, z0 = s.center_z - s.size / 2, z1 = s.center_z + s.size / 2;
  if (city && city->ok()) {
    in.ground = [city](double x, double z) { return city->ground(x, z); };
    const city::Terrain& t = city->result()->base.debug.terrainFinal;
    if (t.cols > 0 && t.rows > 0 && t.road.size() == size_t(t.cols) * size_t(t.rows)) {
      in.road = [&t](double x, double z) {
        const int gi = int(std::lround((x - t.x0) / t.cell)), gj = int(std::lround((z - t.z0) / t.cell));
        if (gi < 0 || gj < 0 || gi >= t.cols || gj >= t.rows) return false;
        return (t.road[size_t(gj) * size_t(t.cols) + size_t(gi)] & 1) != 0;
      };
    }
    // 타일에 걸친 땅 격자 점의 높이(cm)·도로 표시 (도시를 고친 곳의 타일만 지문이 바뀐다)
    if (t.cols > 0 && t.rows > 0 && t.h.size() == size_t(t.cols) * size_t(t.rows)) {
      in.fingerprint = [&t](double ax, double az, double bx, double bz) {
        const int i0 = std::max(0, int(std::floor((ax - t.x0) / t.cell)) - 2), i1 = std::min(t.cols - 1, int(std::ceil((bx - t.x0) / t.cell)) + 2);
        const int j0 = std::max(0, int(std::floor((az - t.z0) / t.cell)) - 2), j1 = std::min(t.rows - 1, int(std::ceil((bz - t.z0) / t.cell)) + 2);
        uint64_t h = 0x7e11ULL;
        for (int j = j0; j <= j1; ++j)
          for (int i = i0; i <= i1; ++i) {
            const size_t k = size_t(j) * size_t(t.cols) + size_t(i);
            h = mix(h, uint64_t(std::llround(t.h[k] * 100.0)));
            if (k < t.road.size()) h = mix(h, t.road[k]);
          }
        return h;
      };
    }
    const auto& m = city->mesh();
    if (m.max_x > m.min_x && m.max_z > m.min_z) {
      // 도시 밖에는 땅이 없다. 플레이 중에는 도시 밖의 물체 위도 걸으므로 줄이지 않는다
      if (!game) x0 = std::max(x0, m.min_x), x1 = std::min(x1, m.max_x), z0 = std::max(z0, m.min_z), z1 = std::min(z1, m.max_z);
    }
    const Json& cols = city->result()->base.compiled["colliders"];
    if (cols.is_arr() && !city_same) {
      for (const Json& c : cols.arr()) {
        const Json& sh = c["shape"];
        nav::Obstacle o;
        const std::string t2 = sh.str("t");
        if (t2 == "obb") {
          o.kind = 1, o.cx = sh.num("cx", 0), o.cz = sh.num("cz", 0), o.hw = sh.num("hw", 0), o.hd = sh.num("hd", 0);
          o.rot_deg = sh.num("rotDeg", 0);
        } else if (t2 == "circle") {
          o.kind = 2, o.cx = sh.num("cx", 0), o.cz = sh.num("cz", 0), o.r = sh.num("r", 0);
        } else if (t2 == "aabb") {
          const double ax = sh.num("x0", 0), az = sh.num("z0", 0), bx = sh.num("x1", 0), bz = sh.num("z1", 0);
          o.kind = 0, o.cx = (ax + bx) / 2, o.cz = (az + bz) / 2, o.hw = std::abs(bx - ax) / 2, o.hd = std::abs(bz - az) / 2;
        } else {
          continue;
        }
        o.y0 = c.num("y0", 0), o.y1 = c.num("y1", 0);
        o.key = mix(0x5c17ULL, text_hash(c.str("owner")));  // 모양·높이도 해시에 들어간다
        o.finish();
        in.obstacles.push_back(o);
      }
    }
  } else {
    in.ground = [](double, double) { return std::optional<double>(0.0); };
  }
  if (x1 <= x0 || z1 <= z0) x0 = s.center_x - 1, x1 = s.center_x + 1, z0 = s.center_z - 1, z1 = s.center_z + 1;
  in.x0 = x0, in.x1 = x1, in.z0 = z0, in.z1 = z1;
  // 씬의 충돌체는 물리 모양 그대로 (편집할 때는 땅으로 쓸 도시 범위 밖의 물체 위는 보지 않는다)
  solids->bodies.clear();
  std::set<NodeId> shaped;
  for (NodeBody& nb : scene_bodies(sc)) {
    shaped.insert(nb.id);
    if (nb.spec.trigger || nb.body.dynamic || nb.body.off || nb.body.kinematic) continue;
    bool walks = false;  // 캐릭터의 몸
    for (const Node* n = sc.get(nb.id); n && !walks; n = n->parent ? sc.get(n->parent) : nullptr)
      walks = n->components["agent"].is_obj() || (game && play_data_->characters.count(n->id));
    if (walks) continue;
    const xf::Box b = phys::world_bounds(nb.body);
    if (b.empty()) continue;
    nav::Inputs::Solid o;
    o.x0 = b.lo.x, o.x1 = b.hi.x, o.z0 = b.lo.z, o.z1 = b.hi.z;
    uint64_t h = mix(0x501DULL, nb.id);
    const auto add = [&h](DVec3 v) {
      for (double k : {v.x, v.y, v.z}) h = mix(h, std::bit_cast<uint64_t>(std::round(k * 1000.0) / 1000.0 + 0.0));
    };
    add(b.lo), add(b.hi), add(nb.body.rot.col(0)), add(nb.body.rot.col(1));
    h = mix(h, uint64_t(nb.body.col.shape));
    if (nb.body.col.hull) for (const DVec3& p : nb.body.col.hull->points) add(p);
    if (nb.body.col.mesh) for (const DVec3& p : nb.body.col.mesh->v) add(p);
    o.key = h;
    in.solids.push_back(o);
    solids->bodies.push_back(std::move(nb.body));
  }
  solids->prepare();
  in.tops = [solids](double x, double z, std::vector<nav::Inputs::Top>& found) {
    static thread_local std::vector<uint32_t> near;
    near.clear();
    solids->tree.query({x, 1e5, z}, {0, -1, 0}, 2e5, near);
    for (const uint32_t i : near) {
      const xf::Box& b = solids->boxes[i];
      if (x < b.lo.x || x > b.hi.x || z < b.lo.z || z > b.hi.z) continue;
      double y = b.hi.y + 0.1;
      for (int k = 0; k < 16; ++k) {  // 메시 하나에 여러 층이 있을 수 있다
        phys::RayHit hit;
        if (!phys::raycast(solids->bodies[i], {x, y, z}, {0, -1, 0}, y - b.lo.y + 0.1, &hit)) break;
        found.push_back({hit.point.y, hit.normal.y});
        if (solids->bodies[i].col.shape != phys::Shape::Mesh) break;
        y = hit.point.y - 0.02;
      }
    }
  };
  in.stands = [solids, r = std::max(0.05, s.agent_radius), h = s.agent_height, step = s.max_step](double x, double y, double z) {
    static thread_local std::vector<uint32_t> near;
    const double low = y + step + r, high = std::max(low, y + h - r);
    const phys::Probe p = phys::Probe::capsule({x, low, z}, {x, high, z}, r);
    near.clear();
    solids->tree.query({{x - r, low - r, z - r}, {x + r, high + r, z + r}}, near);
    for (const uint32_t i : near)
      if (phys::overlaps(p, solids->bodies[i])) return false;
    return true;
  };
  if (game) return;
  // 충돌체가 없는 메시는 월드 상자로 막는다 (편집 중에만: 플레이에서는 지나갈 수 있다)
  for (const auto& [id, n] : sc.nodes()) {
    if (!n.components["mesh"].is_obj() || shaped.count(id) || n.components["agent"].is_obj()) continue;
    const xf::Box b = node_world_bounds(sc, id);
    if (b.empty()) continue;
    nav::Obstacle o;
    o.kind = 0;
    o.cx = (b.lo.x + b.hi.x) / 2, o.cz = (b.lo.z + b.hi.z) / 2;
    o.hw = (b.hi.x - b.lo.x) / 2, o.hd = (b.hi.z - b.lo.z) / 2;
    o.y0 = b.lo.y, o.y1 = b.hi.y;
    o.key = mix(0xA11CEULL, id);
    o.finish();
    in.obstacles.push_back(o);
  }
}

const nav::BuildStats& Editor::nav_refresh(bool force) {
  nav::Runtime& rt = *nav_;
  const Scene& sc = scene();
  if (rt.scene != active_) {
    rt.mesh.clear();
    rt.crowd.stop();
    rt.lanes = {};
    rt.ped = {};
    rt.built = false;
    rt.scene = active_;
    rt.city_rev = ~0ULL;
  }
  const NodeId nn = nav_node();
  static const Json kNone = Json::object();
  const Json& comp = nn ? scene().get(nn)->components[kComp] : kNone;
  nav::Settings s = nav::settings_of(comp);
  if (!nn) s.center_x = cursor.x, s.center_z = cursor.z;
  city::CityModel* city = s.use_city ? &city_model() : nullptr;
  const uint64_t city_rev = city ? city->revision() : 0;
  uint64_t key = mix(mix(sc.revision(), city_rev), nav::settings_hash(s));
  key = mix(mix(key, std::bit_cast<uint64_t>(s.center_x)), std::bit_cast<uint64_t>(s.center_z));
  key = mix(key, s.use_city ? 1 : 2);
  if (!force && rt.built && key == rt.input_key) return rt.mesh.unchanged();

  nav::Inputs in;
  phys::World solids;
  nav_inputs(s, &in, &solids);
  const double x0 = in.x0, x1 = in.x1, z0 = in.z0, z1 = in.z1;
  const nav::BuildStats& st0 = rt.mesh.build(in, s, force);
  if (st0.rebuilt || st0.removed) ++rt.serial;
  rt.x0 = x0, rt.x1 = x1, rt.z0 = z0, rt.z1 = z1;
  rt.built = true;
  rt.input_key = key;
  rt.city_rev = city_rev;
  rt.scene_rev = sc.revision();

  // 차로·보도 그래프 (도시가 바뀌었거나 손질이 바뀌었을 때만)
  uint64_t gk = mix(mix(city_rev, s.use_city ? 7 : 9), text_hash(std::to_string(x0) + "," + std::to_string(z0) + "," + std::to_string(x1) + "," + std::to_string(z1)));
  gk = mix(gk, text_hash(comp["lanes_off"].canonical() + comp["lanes_add"].canonical()));
  if (gk != rt.graph_key) {
    static const Json kNull;
    const Json& g = city && city->ok() ? city->full_result()->base.compiled["graph"] : kNull;
    rt.lanes = nav::read_graph(g, "car", comp);
    rt.ped = nav::read_graph(g, "ped", kNone);
    nav::clip(rt.lanes, x0, z0, x1, z1);
    nav::clip(rt.ped, x0, z0, x1, z1);
    rt.graph_key = gk;
  }
  return rt.mesh.last();
}

void Editor::nav_tick(double dt) {
  nav::Runtime& rt = *nav_;
  const bool shown = settings_.flag("show_nav", false) || settings_.flag("show_lanes", false) ||
                     settings_.flag("nav_lane_edit", false);
  if (shown || rt.crowd.running()) nav_refresh(false);
  if (rt.crowd.running()) rt.crowd.step(dt, rt.lanes, rt.ped, rt.mesh);
}

void Editor::Impl::register_nav_commands() {
  Editor& E = ed;

  // 길 찾기 노드 (없으면 만든다: 범위 가운데는 3D 커서)
  auto ensure_node = [&E]() -> NodeId {
    if (NodeId id = E.nav_node()) return id;
    Json c = Json::object();
    Json center = Json::array();
    center.push(r3(E.cursor.x));
    center.push(r3(E.cursor.z));
    c.set("center", std::move(center));
    Json comps = Json::object();
    comps.set(kComp, std::move(c));
    return E.scene().create("길 찾기", 0, std::move(comps));
  };
  auto comp_of = [&E](NodeId id) -> Json {
    const Json& c = E.scene().get(id)->components[kComp];
    return c.is_obj() ? c : Json::object();
  };

  def("nav.set",
      "길 찾기 설정을 바꾼다 (300). 처음이면 '길 찾기' 노드를 만든다 (범위 가운데는 3D 커서). 준 칸만 바꾸고, "
      "바꾼 뒤 칸을 다시 잰다 (바뀐 타일만). center는 [x, z], size는 범위 한 변(m)",
      schema("길 찾기 설정",
             R"J("use_city":{"type":"boolean","title":"도시 땅·도로·건물 쓰기"},
                "center":{"type":"array","items":{"type":"number"},"minItems":2,"maxItems":2,"title":"범위 가운데 (x, z)"},
                "size":{"type":"number","minimum":8,"maximum":2048,"title":"범위 한 변(m)"},
                "cell":{"type":"number","minimum":0.1,"maximum":4,"title":"칸 크기(m)"},
                "agent_radius":{"type":"number","minimum":0,"maximum":5,"title":"사람 반지름(m)"},
                "agent_height":{"type":"number","minimum":0.2,"maximum":10,"title":"사람 키(m)"},
                "max_slope":{"type":"number","minimum":0,"maximum":10,"title":"오를 수 있는 기울기"},
                "max_step":{"type":"number","minimum":0,"maximum":5,"title":"넘는 턱 높이(m)"})J")
          .c_str(),
      [&E, ensure_node, comp_of](const Json& a) -> Out {
        const NodeId id = ensure_node();
        if (!id) return err("길 찾기 노드를 만들지 못함");
        Json c = comp_of(id);
        for (const char* k : {"use_city", "center", "size", "cell", "agent_radius", "agent_height", "max_slope", "max_step"})
          if (a.has(k)) c.set(k, a[k]);
        E.scene().set_component(id, kComp, std::move(c));
        Json r = Json::object();
        r.set("node", double(id));
        r.set("stats", stats_json(E.nav_refresh(false)));
        return ok(std::move(r));
      },
      kPlugin);

  def("nav.build",
      "걸을 수 있는 곳을 지금 씬·도시에 맞춘다 (300·301). 보통은 바뀐 타일만 다시 재고, all이면 모두. "
      "rebuilt·kept로 몇 타일을 다시 쟀는지 알려 준다",
      schema("길 찾기 다시 만들기", R"J("all":{"type":"boolean","default":false,"title":"모두 다시"})J", R"J("x-history":false,)J")
          .c_str(),
      [&E](const Json& a) -> Out {
        Json r = Json::object();
        r.set("stats", stats_json(E.nav_refresh(a.flag("all", false))));
        return ok(std::move(r));
      },
      kPlugin);

  def("nav.info", "길 찾기 상태: 설정, 범위, 칸 통계, 차로 수, 돌려 보는 중이면 사람·차 수",
      schema("길 찾기 상태", "", R"J("x-readonly":true,)J").c_str(),
      [&E](const Json&) -> Out {
        E.nav_refresh(false);
        const nav::Runtime& rt = E.nav();
        const nav::Settings& s = rt.mesh.settings();
        Json r = Json::object();
        r.set("node", double(E.nav_node()));
        Json st = Json::object();
        st.set("use_city", s.use_city);
        st.set("cell", s.cell);
        st.set("agent_radius", s.agent_radius);
        st.set("agent_height", s.agent_height);
        st.set("max_slope", s.max_slope);
        st.set("max_step", s.max_step);
        st.set("size", s.size);
        r.set("settings", std::move(st));
        Json range = Json::array();
        for (double v : {rt.x0, rt.z0, rt.x1, rt.z1}) range.push(r3(v));
        r.set("range", std::move(range));
        r.set("stats", stats_json(rt.mesh.last()));
        Json lanes = Json::object();
        lanes.set("edges", double(rt.lanes.edges.size()));
        lanes.set("automatic", rt.lanes.automatic);
        lanes.set("off", rt.lanes.off);
        lanes.set("added", rt.lanes.added);
        r.set("lanes", std::move(lanes));
        r.set("walk_edges", double(rt.ped.edges.size()));
        const nav::CrowdStats cs = rt.crowd.stats();
        Json sim = Json::object();
        sim.set("running", rt.crowd.running());
        sim.set("people", cs.people);
        sim.set("cars", cs.cars);
        sim.set("stopped_cars", cs.stuck);
        sim.set("time", r3(cs.time));
        sim.set("mean_car_speed", r3(cs.mean_car_speed));
        r.set("sim", std::move(sim));
        return ok(std::move(r));
      },
      kPlugin);

  def("nav.area", "한 점의 칸: walk(걸을 수 있음)·road(차도)·steep(너무 가파름)·blocked(막힘 또는 범위 밖)와 땅 높이",
      schema("칸 보기", R"J("x":{"type":"number","title":"x"},"z":{"type":"number","title":"z"})J", R"J("x-readonly":true,"required":["x","z"],)J")
          .c_str(),
      [&E](const Json& a) -> Out {
        E.nav_refresh(false);
        const nav::NavMesh& m = E.nav().mesh;
        const double x = a.num("x", 0), z = a.num("z", 0);
        Json r = Json::object();
        r.set("area", nav::area_name(m.area_at(x, z)));
        if (auto y = m.height_at(x, z)) r.set("y", r3(*y));
        return ok(std::move(r));
      },
      kPlugin);

  def("nav.path",
      "두 점 사이 걷는 길을 찾는다 (300). 막힌 칸은 피하고 차도는 되도록 피한다 (avoid_road 거짓이면 그냥 지난다). "
      "점은 [x, y, z] 또는 [x, z]. 찾은 길은 꺾이는 점 목록과 길이",
      schema("길 찾기",
             R"J("from":{"type":"array","items":{"type":"number"},"minItems":2,"maxItems":3,"title":"출발"},
                "to":{"type":"array","items":{"type":"number"},"minItems":2,"maxItems":3,"title":"도착"},
                "avoid_road":{"type":"boolean","default":true,"title":"차도 피하기"})J",
             R"J("x-readonly":true,"required":["from","to"],)J")
          .c_str(),
      [&E](const Json& a) -> Out {
        const auto from = vec_of(a["from"]), to = vec_of(a["to"]);
        if (!from || !to) return err("from·to는 [x, y, z] 또는 [x, z]");
        E.nav_refresh(false);
        std::string why;
        const std::vector<DVec3> pts = E.nav().mesh.path(*from, *to, &why, a.flag("avoid_road", true));
        if (pts.empty()) return err(why);
        Json r = Json::object();
        Json list = Json::array();
        double len = 0;
        for (size_t i = 0; i < pts.size(); ++i) {
          list.push(vec(pts[i]));
          if (i) len += std::hypot(pts[i].x - pts[i - 1].x, pts[i].z - pts[i - 1].z);
        }
        r.set("points", std::move(list));
        r.set("length", r3(len));
        return ok(std::move(r));
      },
      kPlugin);

  // --- 차로 (302) ---
  def("nav.agents", "게임(플레이)에서 길을 따라 걷는 에이전트: 상태(idle·searching·moving·arrived·failed), 자리, 목표, 남은 길",
      schema("에이전트 보기", "", R"J("x-readonly":true,)J").c_str(),
      [&E](const Json&) -> Out {
        Json list = Json::array();
        for (const AgentInfo& a : E.nav_agents()) {
          Json j = Json::object();
          j.set("id", double(a.id));
          j.set("state", a.state);
          j.set("feet", vec(a.feet));
          j.set("goal", vec(a.goal));
          if (a.target) j.set("target", double(a.target));
          j.set("speed", r3(a.speed));
          Json path = Json::array();
          for (const DVec3& p : a.path) path.push(vec(p));
          j.set("path", std::move(path));
          list.push(std::move(j));
        }
        Json r = Json::object();
        r.set("agents", std::move(list));
        return ok(std::move(r));
      },
      kPlugin);

  def("nav.lanes",
      "차로 연결 목록 (302): 도시 도로에서 저절로 만든 방향 차로와 손으로 더한 것. key로 끄고 켜고 지운다. "
      "near {x, z, radius}로 가까운 것만, limit개까지",
      schema("차로 보기",
             R"J("near":{"type":"object","properties":{"x":{"type":"number"},"z":{"type":"number"},"radius":{"type":"number","minimum":0}},"title":"가까운 것만"},
                "limit":{"type":"integer","minimum":1,"maximum":20000,"default":500,"title":"최대 개수"})J",
             R"J("x-readonly":true,)J")
          .c_str(),
      [&E](const Json& a) -> Out {
        E.nav_refresh(false);
        const nav::Graph& g = E.nav().lanes;
        const Json& nr = a["near"];
        const bool near = nr.is_obj();
        const double nx = nr.num("x", 0), nz = nr.num("z", 0), rad = nr.num("radius", 30);
        const size_t limit = size_t(a.num("limit", 500));
        Json list = Json::array();
        size_t n = 0;
        for (const nav::GEdge& e : g.edges) {
          const DVec3 pa = g.nodes[size_t(e.a)].p, pb = g.nodes[size_t(e.b)].p;
          if (near) {
            const double dx = pb.x - pa.x, dz = pb.z - pa.z, l2 = dx * dx + dz * dz;
            const double t = l2 > 1e-12 ? std::clamp(((nx - pa.x) * dx + (nz - pa.z) * dz) / l2, 0.0, 1.0) : 0.0;
            if (std::hypot(pa.x + dx * t - nx, pa.z + dz * t - nz) > rad) continue;
          }
          if (n++ >= limit) continue;
          Json j = Json::object();
          j.set("key", e.key);
          j.set("a", vec(pa));
          j.set("b", vec(pb));
          j.set("one_way", e.one_way);
          j.set("on", e.on);
          j.set("added", e.added);
          list.push(std::move(j));
        }
        Json r = Json::object();
        r.set("count", double(n));
        r.set("automatic", g.automatic);
        r.set("off", g.off);
        r.set("added", g.added);
        r.set("edges", std::move(list));
        return ok(std::move(r));
      },
      kPlugin);

  def("nav.lanes.set", "차로 연결을 끄거나 켠다 (302). keys는 nav.lanes의 key. 끈 차로로는 차가 들어가지 않는다",
      schema("차로 끄고 켜기",
             R"J("keys":{"type":"array","minItems":1,"items":{"type":"string","maxLength":64},"title":"차로"},
                "on":{"type":"boolean","title":"켬"})J",
             R"J("required":["keys","on"],)J")
          .c_str(),
      [&E, ensure_node, comp_of](const Json& a) -> Out {
        E.nav_refresh(false);
        const nav::Graph& g = E.nav().lanes;
        for (const Json& k : a["keys"].arr())
          if (!k.is_str() || g.find(k.as_str()) < 0) return err("없는 차로: " + (k.is_str() ? k.as_str() : std::string("?")));
        const NodeId id = ensure_node();
        Json c = comp_of(id);
        std::vector<std::string> off;
        if (c["lanes_off"].is_arr())
          for (const Json& k : c["lanes_off"].arr())
            if (k.is_str()) off.push_back(k.as_str());
        const bool on = a.flag("on", true);
        for (const Json& k : a["keys"].arr()) {
          auto it = std::find(off.begin(), off.end(), k.as_str());
          if (on && it != off.end()) off.erase(it);
          if (!on && it == off.end()) off.push_back(k.as_str());
        }
        Json arr = Json::array();
        for (const auto& k : off) arr.push(k);
        c.set("lanes_off", std::move(arr));
        E.scene().set_component(id, kComp, std::move(c));
        E.nav_refresh(false);
        Json r = Json::object();
        r.set("off", E.nav().lanes.off);
        return ok(std::move(r));
      },
      kPlugin);

  def("nav.lanes.add",
      "차로 연결을 손으로 더한다 (302): a에서 b로 (two_way면 양쪽). 끝점이 기존 노드 1.5 m 안이면 그 노드에 붙는다",
      schema("차로 더하기",
             R"J("a":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"시작"},
                "b":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"끝"},
                "two_way":{"type":"boolean","default":false,"title":"양쪽"})J",
             R"J("required":["a","b"],)J")
          .c_str(),
      [&E, ensure_node, comp_of](const Json& a) -> Out {
        const auto pa = vec_of(a["a"]), pb = vec_of(a["b"]);
        if (!pa || !pb) return err("a·b는 [x, y, z]");
        if (std::hypot(pa->x - pb->x, pa->z - pb->z) < 0.5) return err("두 끝이 너무 가깝다 (0.5 m 이상)");
        E.nav_refresh(false);
        // 기존 노드에 붙인다
        const nav::Graph& g = E.nav().lanes;
        DVec3 qa = *pa, qb = *pb;
        if (int k = g.nearest_node(qa, 1.5); k >= 0) qa = g.nodes[size_t(k)].p;
        if (int k = g.nearest_node(qb, 1.5); k >= 0) qb = g.nodes[size_t(k)].p;
        const NodeId id = ensure_node();
        Json c = comp_of(id);
        Json list = c["lanes_add"].is_arr() ? c["lanes_add"] : Json::array();
        Json e = Json::object();
        e.set("a", vec(qa));
        e.set("b", vec(qb));
        e.set("two_way", a.flag("two_way", false));
        list.push(std::move(e));
        c.set("lanes_add", std::move(list));
        E.scene().set_component(id, kComp, std::move(c));
        E.nav_refresh(false);
        Json r = Json::object();
        r.set("key", nav::edge_key(qa, qb));
        r.set("added", E.nav().lanes.added);
        return ok(std::move(r));
      },
      kPlugin);

  def("nav.lanes.remove", "손으로 더한 차로를 지운다 (302). 저절로 만든 차로는 nav.lanes.set으로 끈다",
      schema("더한 차로 지우기", R"J("keys":{"type":"array","minItems":1,"items":{"type":"string","maxLength":64},"title":"차로"})J",
             R"J("required":["keys"],)J")
          .c_str(),
      [&E, comp_of](const Json& a) -> Out {
        const NodeId id = E.nav_node();
        if (!id) return err("더한 차로가 없음");
        Json c = comp_of(id);
        Json kept = Json::array();
        int removed = 0;
        if (c["lanes_add"].is_arr())
          for (const Json& e : c["lanes_add"].arr()) {
            const auto pa = vec_of(e["a"]), pb = vec_of(e["b"]);
            bool hit = false;
            if (pa && pb)
              for (const Json& k : a["keys"].arr())
                if (k.is_str() && (k.as_str() == nav::edge_key(*pa, *pb))) hit = true;
            if (hit) ++removed;
            else kept.push(e);
          }
        if (!removed) return err("그 key의 더한 차로가 없음 (nav.lanes에서 added인 것)");
        c.set("lanes_add", std::move(kept));
        E.scene().set_component(id, kComp, std::move(c));
        E.nav_refresh(false);
        Json r = Json::object();
        r.set("removed", removed);
        return ok(std::move(r));
      },
      kPlugin);

  def("nav.lanes.reset", "차로 손질을 모두 되돌린다 (302): 끈 차로를 켜고 더한 차로를 지운다",
      schema("차로 손질 되돌리기", "").c_str(), [&E, comp_of](const Json&) -> Out {
        const NodeId id = E.nav_node();
        if (!id) return ok();
        Json c = comp_of(id);
        c.set("lanes_off", Json::array());
        c.set("lanes_add", Json::array());
        E.scene().set_component(id, kComp, std::move(c));
        E.nav_refresh(false);
        return ok();
      },
      kPlugin);

  // --- 군중·교통 미리보기 (303) ---
  def("nav.sim.start",
      "에디터 안에서 사람과 차를 돌려 본다 (303). 사람은 보도(없으면 걸을 수 있는 칸)를, 차는 켜진 차로를 따라 다닌다. "
      "기록에 남지 않고 씬을 바꾸지 않는다. 같은 seed면 같게 움직인다",
      schema("군중 돌려 보기",
             R"J("people":{"type":"integer","minimum":0,"maximum":5000,"default":100,"title":"사람"},
                "cars":{"type":"integer","minimum":0,"maximum":2000,"default":40,"title":"차"},
                "seed":{"type":"integer","minimum":0,"maximum":4294967295,"default":1,"title":"씨앗"})J",
             R"J("x-history":false,)J")
          .c_str(),
      [&E](const Json& a) -> Out {
        E.nav_refresh(false);
        nav::Runtime& rt = E.nav();
        if (rt.mesh.empty() && rt.lanes.edges.empty() && rt.ped.edges.empty()) return err("걸을 곳도 차로도 없음 (nav.set으로 범위를 잡는다)");
        rt.crowd.start(uint32_t(a.num("seed", 1)), int(a.num("people", 100)), int(a.num("cars", 40)), rt.lanes, rt.ped, rt.mesh);
        const nav::CrowdStats cs = rt.crowd.stats();
        Json r = Json::object();
        r.set("people", cs.people);
        r.set("cars", cs.cars);
        if (cs.cars < int(a.num("cars", 40))) r.set("note", "켜진 차로가 모자라 차를 다 놓지 못함");
        return ok(std::move(r));
      },
      kPlugin);

  def("nav.sim.stop", "군중 돌려 보기를 멈추고 사람·차를 치운다 (303)", schema("군중 멈추기", "", R"J("x-history":false,)J").c_str(),
      [&E](const Json&) -> Out {
        E.nav().crowd.stop();
        return ok();
      },
      kPlugin);

  def("nav.sim.step", "돌려 보는 군중을 seconds초 앞으로 (0.05초씩). 에이전트 MCP나 테스트가 프레임 없이 돌릴 때",
      schema("군중 앞으로", R"J("seconds":{"type":"number","minimum":0,"maximum":600,"default":1,"title":"초"})J", R"J("x-history":false,)J")
          .c_str(),
      [&E](const Json& a) -> Out {
        nav::Runtime& rt = E.nav();
        if (!rt.crowd.running()) return err("돌려 보는 중이 아님 (nav.sim.start)");
        double left = a.num("seconds", 1);
        while (left > 1e-9) {
          const double dt = std::min(0.05, left);
          rt.crowd.step(dt, rt.lanes, rt.ped, rt.mesh);
          left -= dt;
        }
        Json r = Json::object();
        r.set("time", r3(rt.crowd.time()));
        return ok(std::move(r));
      },
      kPlugin);

  def("nav.sim.info", "돌려 보는 군중: 사람·차 수, 멈춘 차, 평균 차 속도. agents면 각자 자리(최대 limit)",
      schema("군중 상태",
             R"J("agents":{"type":"boolean","default":false,"title":"각자 자리"},
                "limit":{"type":"integer","minimum":1,"maximum":5000,"default":200,"title":"최대"})J",
             R"J("x-readonly":true,)J")
          .c_str(),
      [&E](const Json& a) -> Out {
        const nav::Runtime& rt = E.nav();
        const nav::CrowdStats cs = rt.crowd.stats();
        Json r = Json::object();
        r.set("running", rt.crowd.running());
        r.set("time", r3(cs.time));
        r.set("people", cs.people);
        r.set("cars", cs.cars);
        r.set("stopped_cars", cs.stuck);
        r.set("mean_car_speed", r3(cs.mean_car_speed));
        if (a.flag("agents", false)) {
          Json list = Json::array();
          const size_t lim = size_t(a.num("limit", 200));
          for (const nav::Agent& ag : rt.crowd.agents()) {
            if (list.size() >= lim) break;
            Json j = Json::object();
            j.set("kind", ag.kind == 1 ? "car" : "person");
            j.set("pos", vec(ag.pos));
            j.set("speed", r3(ag.speed));
            list.push(std::move(j));
          }
          r.set("agents", std::move(list));
        }
        return ok(std::move(r));
      },
      kPlugin);
}

}  // namespace prism::editor
