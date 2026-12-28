#include "prism/editor/lights.hpp"

#include <algorithm>
#include <cmath>

#include "prism/city/city_model.hpp"
#include "prism/editor/decal.hpp"
#include "prism/editor/geometry.hpp"

namespace prism::editor {
namespace {

gfx::V3 v3(DVec3 v) { return {v.x, v.y, v.z}; }

DVec3 unit_or(DVec3 v, DVec3 fallback) {
  const double l = xf::length(v);
  return l > 1e-12 ? v * (1.0 / l) : fallback;
}

}  // namespace

LightSettings light_settings(const Json& j) {
  LightSettings s;
  if (!j.is_obj()) return s;
  if (j["type"].is_str()) s.type = gfx::light_type(j.str("type"));
  if (j["color"].is_arr() && j["color"].size() == 3)
    s.color = {j["color"][0].as_num(), j["color"][1].as_num(), j["color"][2].as_num()};
  s.use_temperature = j.flag("use_temperature", s.use_temperature);
  s.temperature = j.num("temperature", s.temperature);
  s.intensity = j.num("intensity", s.intensity);
  if (j["unit"].is_str()) s.unit = gfx::light_unit(j.str("unit"));
  s.range = j.num("range", s.range);
  s.cone_deg = j.num("cone_deg", s.cone_deg);
  s.inner_deg = j.num("inner_deg", s.inner_deg);
  s.width = j.num("width", s.width);
  s.height = j.num("height", s.height);
  s.cast_shadow = j.flag("cast_shadow", s.cast_shadow);
  s.shadow_resolution = int(j.num("shadow_resolution", s.shadow_resolution));
  s.shadow_distance = j.num("shadow_distance", s.shadow_distance);
  s.enabled = j.flag("enabled", s.enabled);
  return s;
}

DVec3 light_color(const LightSettings& s) {
  DVec3 c = s.color;
  if (s.use_temperature) {
    const gfx::V3 k = gfx::kelvin_to_rgb(s.temperature);
    c = {c.x * k[0], c.y * k[1], c.z * k[2]};
  }
  return c;
}

std::optional<gfx::Light> node_light(const Scene& scene, NodeId id, DVec3 origin) {
  const Node* n = scene.get(id);
  if (!n || !n->components["light"].is_obj()) return std::nullopt;
  const LightSettings s = light_settings(n->components["light"]);
  if (!s.enabled) return std::nullopt;
  const xf::Affine w = node_world(scene, id);
  gfx::Light l;
  l.type = s.type;
  const DVec3 p = w.t + origin;
  l.position = {p.x, p.y, p.z};
  l.forward = v3(unit_or(w.vector({0, -1, 0}), {0, -1, 0}));
  l.right = v3(unit_or(w.vector({1, 0, 0}), {1, 0, 0}));
  l.color = v3(light_color(s));
  l.candela = gfx::to_candela(s.type, s.intensity, s.unit);
  l.range = s.range;
  l.outer_deg = s.cone_deg;
  l.inner_deg = std::min(s.inner_deg, s.cone_deg);
  l.width = s.width;
  l.height = s.height;
  l.cast_shadow = s.cast_shadow;
  l.shadow_resolution = s.shadow_resolution;
  l.shadow_distance = s.shadow_distance;
  return l;
}

std::vector<gfx::Light> scene_lights(const Scene& scene, DVec3 origin, const std::function<bool(NodeId)>& visible) {
  std::vector<gfx::Light> out;
  for (const NodeId id : scene.with("light")) {
    const Node& node = *scene.get(id);
    if (!node.components["light"].is_obj()) continue;
    if (visible && !visible(id)) continue;
    if (auto l = node_light(scene, id, origin)) out.push_back(*l);
  }
  return out;
}

std::vector<DVec3> street_lamps(const city::CityModel& city) {
  std::vector<DVec3> out;
  const city::CityBuildResult* r = city.ok() ? city.result() : nullptr;
  if (!r) return out;
  const Json& list = r->base.compiled["placements"];
  if (!list.is_arr()) return out;
  for (const Json& p : list.arr())
    if (p["kind"].is_str() && p["kind"].as_str() == "lamp")
      out.push_back({p.num("x", 0), p.num("y", 0) + kStreetLampHeight, p.num("z", 0)});
  return out;
}

std::vector<gfx::Light> street_lights(const std::vector<DVec3>& lamps, const gfx::RenderSettings& s, DVec3 origin) {
  std::vector<gfx::Light> out;
  if (!s.street_lights) return out;
  out.reserve(lamps.size());
  const gfx::V3 k = gfx::kelvin_to_rgb(s.street_light_kelvin);
  const double cd = gfx::to_candela(gfx::LightType::Spot, s.street_light_lm, gfx::LightUnit::Lumen);
  for (const DVec3& p : lamps) {
    gfx::Light l;
    l.type = gfx::LightType::Spot;
    l.position = {p.x + origin.x, p.y + origin.y, p.z + origin.z};
    l.forward = {0, -1, 0};
    l.color = k;
    l.candela = cd;
    l.range = kStreetLampHeight * 3.5;
    l.outer_deg = 150;
    l.inner_deg = 100;
    l.street = true;
    out.push_back(l);
  }
  return out;
}

DVec3 light_aim_rotation(const Scene& scene, NodeId id, DVec3 dir) {
  const DVec3 d = unit_or(dir, {0, -1, 0});
  // 월드에서 +Y를 -d에 맞춘 회전 → 부모 회전을 빼서 노드 자리 값으로
  xf::M3 world = xf::euler_deg(decal_rotation(d * -1.0, {0, 0, -1}));
  const Node* n = scene.get(id);
  if (n && n->parent) {
    const xf::Affine pw = node_world(scene, n->parent);
    const xf::Trs pt = xf::decompose(pw);
    world = xf::euler_deg(pt.rotation).transposed() * world;
  }
  return xf::to_euler_deg(world);
}

}  // namespace prism::editor
