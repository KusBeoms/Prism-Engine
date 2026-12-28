#include "prism/editor/fx.hpp"

#include <algorithm>
#include <cmath>

#include "prism/editor/geometry.hpp"
#include "prism/editor/state.hpp"

namespace prism::editor {

const char* fire_schema() {
  return R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "enabled":{"type":"boolean","default":true,"title":"번지기 (끄면 멈춘다)"},
      "cell_size":{"type":"number","minimum":0.5,"maximum":20,"default":2,"title":"칸 크기 (m)"},
      "burn_time":{"type":"number","minimum":2,"maximum":600,"default":40,"title":"칸 하나가 타는 시간 (초)"},
      "spread":{"type":"number","minimum":0,"maximum":2,"default":0.3,"title":"번지는 빠르기 (1초에 이웃으로 옮을 확률)"},
      "wind_factor":{"type":"number","minimum":0,"maximum":3,"default":1,"title":"바람이 미는 정도"},
      "buildings":{"type":"boolean","default":true,"title":"도시 건물에도 옮기"}
    }})J";
}

const char* tracks_schema() {
  return R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "enabled":{"type":"boolean","default":true,"title":"눈에 자국을 남긴다"},
      "kind":{"type":"string","enum":["feet","wheels","body"],"default":"feet","title":"자국 종류 (발, 바퀴 둘, 끌린 몸)"},
      "width":{"type":"number","minimum":0,"maximum":20,"default":0.24,"title":"두 발·두 바퀴 사이 (끌린 몸은 폭, m)","x-unit":"length"},
      "stride":{"type":"number","minimum":0.1,"maximum":5,"default":0.7,"title":"걸음 너비 (발, m)","x-unit":"length"},
      "size":{"type":"number","minimum":0.05,"maximum":5,"default":0.3,"title":"발 길이·바퀴 폭 (m)","x-unit":"length"}
    }})J";
}

std::vector<Tracker> trackers(const Scene& scene) {
  std::vector<Tracker> out;
  for (const NodeId id : scene.with("tracks")) {
    const Node& node = *scene.get(id);
    const Json& c = node.components["tracks"];
    if (!c.is_obj() || !c.flag("enabled", true) || effective_flags(scene, id).hidden) continue;
    Tracker t;
    t.id = id;
    for (size_t i = 0; i < gfx::kTrackKindNames.size(); ++i)
      if (gfx::kTrackKindNames[i] == c.str("kind", "feet")) t.params.kind = gfx::TrackKind(int(i));
    t.params.width = std::clamp(c.num("width", 0.24), 0.0, 20.0);
    t.params.stride = std::clamp(c.num("stride", 0.7), 0.1, 5.0);
    t.params.size = std::clamp(c.num("size", 0.3), 0.05, 5.0);
    out.push_back(t);
  }
  return out;
}

const char* wake_schema() {
  return R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "enabled":{"type":"boolean","default":true,"title":"물결을 일으킨다"},
      "strength":{"type":"number","minimum":0,"maximum":4,"default":1,"title":"물결 세기 (잠긴 깊이에 곱한다)"},
      "foam":{"type":"number","minimum":0,"maximum":1,"default":1,"title":"지나간 자리의 거품"}
    }})J";
}

std::vector<WakeNode> wake_nodes(const Scene& scene) {
  std::vector<WakeNode> out;
  for (const NodeId id : scene.with("wake")) {
    const Node& node = *scene.get(id);
    const Json& c = node.components["wake"];
    if (!c.is_obj() || !c.flag("enabled", true) || effective_flags(scene, id).hidden) continue;
    out.push_back({id, std::clamp(c.num("strength", 1), 0.0, 4.0), std::clamp(c.num("foam", 1), 0.0, 1.0)});
  }
  return out;
}

gfx::RippleBody wake_body(const Scene& scene, const WakeNode& w) {
  gfx::RippleBody b;
  b.strength = w.strength;
  b.foam = w.foam;
  const Node* n = scene.get(w.id);
  if (!n) return b;
  const xf::Box local = node_local_bounds(*n);
  const xf::Affine world = node_world(scene, w.id);
  const xf::Box box = xf::transform_box(world, local);
  b.center = {(box.lo.x + box.hi.x) / 2, (box.lo.y + box.hi.y) / 2, (box.lo.z + box.hi.z) / 2};
  b.half_height = std::max(0.01, (box.hi.y - box.lo.y) / 2);
  // 앞뒤 축은 노드의 z축을 수평으로 눕힌 쪽
  const DVec3 z = world.vector({0, 0, local.hi.z - local.lo.z}), x = world.vector({local.hi.x - local.lo.x, 0, 0});
  const double lz = std::hypot(z.x, z.z), lx = std::hypot(x.x, x.z);
  if (lz > 1e-6) {
    b.dir_x = float(z.x / lz);
    b.dir_z = float(z.z / lz);
  }
  b.half_length = float(std::max(0.05, lz / 2));
  b.half_width = float(std::max(0.05, lx / 2));
  return b;
}

const char* flammable_schema() {
  return R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "enabled":{"type":"boolean","default":true,"title":"불에 탄다"},
      "burn_time":{"type":"number","minimum":2,"maximum":3600,"default":60,"title":"한 자리가 타는 시간 (초)"},
      "spread":{"type":"number","minimum":0,"maximum":2,"default":0.3,"title":"번지는 빠르기 (1초에 이웃으로 옮을 확률)"},
      "wind_factor":{"type":"number","minimum":0,"maximum":3,"default":1,"title":"바람이 미는 정도"},
      "spacing":{"type":"number","minimum":0.05,"maximum":10,"default":0.5,"title":"불 자리 간격 (m, 큰 메시는 저절로 넓어진다)","x-unit":"length"}
    }})J";
}

std::vector<Flammable> flammables(const Scene& scene) {
  std::vector<Flammable> out;
  for (const NodeId id : scene.with("flammable")) {
    const Node& node = *scene.get(id);
    const Json& c = node.components["flammable"];
    if (!c.is_obj() || !c.flag("enabled", true) || !node.components["mesh"].is_obj()) continue;
    if (effective_flags(scene, id).hidden) continue;
    Flammable f;
    f.id = id;
    f.world = node_world(scene, id);
    f.params.burn_time = std::clamp(c.num("burn_time", 60), 2.0, 3600.0);
    f.params.spread = std::clamp(c.num("spread", 0.3), 0.0, 2.0);
    f.params.wind_factor = std::clamp(c.num("wind_factor", 1), 0.0, 3.0);
    f.spacing = std::clamp(c.num("spacing", 0.5), 0.05, 10.0);
    out.push_back(f);
  }
  return out;
}

DVec3 fire_point_now(const FxRuntime::Surface& s, size_t i, DVec3* normal) {
  const gfx::FirePoint& p = s.fire.point(i);
  if (normal) *normal = xf::normalize(s.moved.vector({p.n[0], p.n[1], p.n[2]}));
  return s.moved.point({p.p[0], p.p[1], p.p[2]});
}

std::vector<FireArea> fire_areas(const Scene& scene) {
  std::vector<FireArea> out;
  for (const NodeId id : scene.with("fire")) {
    const Node& node = *scene.get(id);
    const Json& c = node.components["fire"];
    if (!c.is_obj()) continue;
    if (effective_flags(scene, id).hidden) continue;
    FireArea a;
    a.id = id;
    a.world = node_world(scene, id);
    a.cell_size = std::clamp(c.num("cell_size", 2), 0.5, 20.0);
    a.params.burn_time = std::clamp(c.num("burn_time", 40), 2.0, 600.0);
    a.params.spread = c.flag("enabled", true) ? std::clamp(c.num("spread", 0.3), 0.0, 2.0) : 0.0;
    a.params.wind_factor = std::clamp(c.num("wind_factor", 1), 0.0, 3.0);
    a.buildings = c.flag("buildings", true);
    out.push_back(a);
  }
  return out;
}

std::pair<int, int> fire_grid_size(const FireArea& a) {
  const double sx = xf::length(a.world.vector({1, 0, 0})), sz = xf::length(a.world.vector({0, 0, 1}));
  return {std::clamp(int(std::ceil(sx / a.cell_size)), 1, 256), std::clamp(int(std::ceil(sz / a.cell_size)), 1, 256)};
}

DVec3 fire_cell_center(const FireArea& a, int x, int z) {
  const auto [nx, nz] = fire_grid_size(a);
  return a.world.point({(x + 0.5) / nx - 0.5, 0, (z + 0.5) / nz - 0.5});
}

std::optional<std::pair<int, int>> fire_cell_at(const FireArea& a, DVec3 p) {
  const DVec3 l = xf::inverse(a.world).point(p);
  if (std::abs(l.x) > 0.5 || std::abs(l.z) > 0.5) return std::nullopt;
  const auto [nx, nz] = fire_grid_size(a);
  return std::pair<int, int>{std::clamp(int((l.x + 0.5) * nx), 0, nx - 1), std::clamp(int((l.z + 0.5) * nz), 0, nz - 1)};
}

}  // namespace prism::editor
