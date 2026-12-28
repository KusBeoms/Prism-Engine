#include "prism/editor/weather_zones.hpp"

#include <algorithm>
#include <cmath>

#include "prism/editor/geometry.hpp"
#include "prism/editor/state.hpp"

namespace prism::editor {

const char* weather_zone_schema() {
  return R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "enabled":{"type":"boolean","default":true,"title":"켜기"},
      "preset":{"type":"string","enum":["clear","partly_cloudy","overcast","fog","drizzle","rain","shower","thunderstorm","snow","blizzard","sandstorm"],"default":"rain","title":"이 구역의 날씨"},
      "size":{"type":"array","items":{"type":"number","exclusiveMinimum":0,"maximum":1000000},"minItems":3,"maxItems":3,"default":[100,100,100],"title":"상자 크기(m)","x-unit":"length"},
      "blend":{"type":"number","minimum":0,"maximum":100000,"default":20,"title":"밖으로 섞이는 거리(m)","x-unit":"length"},
      "priority":{"type":"number","minimum":-1000,"maximum":1000,"default":0,"title":"우선순위 (높을수록 나중에 덮음)"},
      "weight":{"type":"number","minimum":0,"maximum":1,"default":1,"title":"세기"}
    }})J";
}

std::vector<WeatherZone> weather_zones(const Scene& scene) {
  std::vector<WeatherZone> out;
  for (const NodeId id : scene.with("weather_zone")) {
    const Node& node = *scene.get(id);
    const Json& c = node.components["weather_zone"];
    if (!c.is_obj() || !c.flag("enabled", true)) continue;
    if (effective_flags(scene, id).hidden) continue;
    WeatherZone z;
    z.id = id;
    z.preset = c.str("preset", z.preset);
    gfx::WeatherState probe;
    if (!gfx::weather_preset(z.preset, probe)) continue;
    z.world = node_world(scene, id);
    if (const Json& s = c["size"]; s.is_arr() && s.size() == 3)
      z.half = {std::max(1e-3, s[0].as_num()) / 2, std::max(1e-3, s[1].as_num()) / 2, std::max(1e-3, s[2].as_num()) / 2};
    z.blend = std::max(0.0, c.num("blend", z.blend));
    z.priority = c.num("priority", 0);
    z.weight = std::clamp(c.num("weight", 1), 0.0, 1.0);
    out.push_back(std::move(z));
  }
  std::stable_sort(out.begin(), out.end(), [](const WeatherZone& a, const WeatherZone& b) {
    return a.priority != b.priority ? a.priority < b.priority : a.id < b.id;
  });
  return out;
}

double weather_zone_weight(const WeatherZone& z, DVec3 p) {
  const DVec3 q = xf::inverse(z.world).point(p);
  const DVec3 out{std::max(0.0, std::abs(q.x) - z.half.x), std::max(0.0, std::abs(q.y) - z.half.y),
                  std::max(0.0, std::abs(q.z) - z.half.z)};
  const double d = xf::length(z.world.vector(out));
  if (d <= 0) return z.weight;
  if (z.blend <= 0) return 0;
  return z.weight * std::clamp(1.0 - d / z.blend, 0.0, 1.0);
}

gfx::WeatherState blend_weather_zones(const gfx::WeatherState& base, const std::vector<WeatherZone>& zones, DVec3 p) {
  gfx::WeatherState r = base;
  for (const WeatherZone& z : zones) {
    const double w = weather_zone_weight(z, p);
    if (w <= 0) continue;
    gfx::WeatherState target;
    gfx::weather_preset(z.preset, target);
    target.wind_direction = base.wind_direction;  // 바람 방향은 전체를 따른다
    const gfx::WeatherState keep = r;
    r = gfx::mix(r, target, w);
    r.wetness = keep.wetness;
    r.puddles = keep.puddles;
    r.snow_cover = keep.snow_cover;
  }
  return r;
}

}  // namespace prism::editor
