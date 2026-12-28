#include "prism/editor/water.hpp"

#include <algorithm>
#include <cmath>

#include "prism/editor/geometry.hpp"
#include "prism/editor/state.hpp"
#include "prism/gfx/ocean_fft.hpp"

namespace prism::editor {

const char* water_schema() {
  return R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "enabled":{"type":"boolean","default":true,"title":"그리기"},
      "preset":{"type":"string","maxLength":32,"default":"lake","title":"미리 설정 이름 (참고용)"},
      "kind":{"type":"string","enum":["ocean","lake","river","waterfall"],"default":"lake","title":"종류 (바다, 호수, 강, 폭포)","description":"바다는 끝없는 수면, 나머지는 노드 판"},
      "color":{"type":"array","items":{"type":"number","minimum":0,"maximum":1},"minItems":3,"maxItems":3,"default":[0.04,0.16,0.14],"title":"깊은 물 색","x-widget":"color"},
      "clarity":{"type":"number","minimum":0.2,"maximum":60,"default":6,"title":"보이는 깊이 (m, 빛이 5%로 주는 깊이)"},
      "waves":{"type":"number","minimum":0,"maximum":3,"default":1,"title":"파도 높이 배율 (바람이 정한 높이에 곱한다)"},
      "choppiness":{"type":"number","minimum":0,"maximum":1,"default":0.4,"title":"파도 꼭대기 뾰족함"},
      "foam":{"type":"number","minimum":0,"maximum":1,"default":0.25,"title":"거품 (꼭대기·얕은 곳·흐름)"},
      "flow_speed":{"type":"number","minimum":0,"maximum":12,"default":0,"title":"흐름 빠르기 (m/s, 판은 노드 -Z 쪽, 곡선은 끝 점 쪽)"},
      "width":{"type":"number","minimum":0.2,"maximum":2000,"default":8,"title":"곡선 강 폭 (m)","description":"노드에 곡선이 있을 때만 쓴다","x-unit":"length"},
      "roughness":{"type":"number","minimum":0.01,"maximum":0.3,"default":0.04,"title":"수면 거칠기"}
    }})J";
}

gfx::WaterParams water_params(const Json& c) {
  gfx::WaterParams p;
  const std::string kind = c.str("kind", "lake");
  for (size_t i = 0; i < gfx::kWaterKindNames.size(); ++i)
    if (gfx::kWaterKindNames[i] == kind) p.kind = gfx::WaterKind(int(i));
  if (const Json& col = c["color"]; col.is_arr() && col.size() == 3)
    for (size_t i = 0; i < 3; ++i)
      if (col[i].is_num()) p.color[i] = std::clamp(col[i].as_num(), 0.0, 1.0);
  p.clarity = std::clamp(c.num("clarity", p.clarity), 0.2, 60.0);
  p.waves = std::clamp(c.num("waves", p.waves), 0.0, 3.0);
  p.choppiness = std::clamp(c.num("choppiness", 0.4), 0.0, 1.0);
  p.foam = std::clamp(c.num("foam", 0.25), 0.0, 1.0);
  p.flow_speed = std::clamp(c.num("flow_speed", p.flow_speed), 0.0, 12.0);
  p.roughness = std::clamp(c.num("roughness", p.roughness), 0.01, 0.3);
  return p;
}

Json water_json(const gfx::WaterParams& p, bool enabled, const std::string& preset) {
  Json c = Json::object();
  c.set("enabled", enabled);
  c.set("preset", preset);
  c.set("kind", std::string(gfx::kWaterKindNames[size_t(p.kind)]));
  c.set("color", Json::numbers(p.color.begin(), p.color.end()));
  c.set("clarity", p.clarity);
  c.set("waves", p.waves);
  c.set("choppiness", p.choppiness);
  c.set("foam", p.foam);
  c.set("flow_speed", p.flow_speed);
  c.set("roughness", p.roughness);
  return c;
}

std::shared_ptr<const gfx::WaterStrip> water_node_strip(const Node& node, const xf::Affine& world) {
  const Json& w = node.components["water"];
  if (!w.is_obj() || w.str("kind", "lake") == "ocean" || !node.components["curve"].is_obj()) return nullptr;
  std::vector<std::array<double, 3>> pts;
  for (const DVec3& lp : curve_points(node)) {
    const DVec3 p = world.point(lp);
    pts.push_back({p.x, p.y, p.z});
  }
  return gfx::water_strip(pts, std::clamp(w.num("width", 8), 0.2, 2000.0), node.components["curve"].flag("closed", false));
}

std::vector<WaterBody> water_bodies(const Scene& scene) {
  std::vector<WaterBody> out;
  bool ocean = false;
  for (const NodeId id : scene.with("water")) {
    const Node& node = *scene.get(id);
    const Json& c = node.components["water"];
    if (!c.is_obj() || !c.flag("enabled", true)) continue;
    if (effective_flags(scene, id).hidden) continue;
    WaterBody b;
    b.id = id;
    b.world = node_world(scene, id);
    b.params = water_params(c);
    if (b.params.kind == gfx::WaterKind::Ocean) {
      if (ocean) continue;
      ocean = true;
    }
    b.strip = water_node_strip(node, b.world);
    out.push_back(std::move(b));
  }
  return out;
}

std::optional<WaterHit> water_at(const std::vector<WaterBody>& bodies, double x, double z, double t, double wind_speed,
                                 double wind_direction, uint32_t seed, bool fft) {
  std::optional<WaterHit> best;
  for (const WaterBody& b : bodies) {
    const gfx::WaterWaves waves = gfx::water_waves(b.params, wind_speed, wind_direction, seed);
    double h = 0;
    double level = b.world.t.y;
    if (b.params.kind == gfx::WaterKind::Ocean) {
      h = level + (fft ? gfx::ocean_height(gfx::ocean_sea(b.params, wind_speed, wind_direction, seed), x, z, t)
                       : gfx::water_height(waves, x, z, t));
    } else if (b.strip) {
      const auto at = gfx::water_strip_at(*b.strip, x, z);
      if (!at) continue;
      level = *at;
      h = level + gfx::water_height(waves, x, z, t);
    } else {
      // 노드 판 안인지: 월드 점을 노드 로컬로 (판은 로컬 y = 0, x·z −0.5..0.5)
      const xf::Affine inv = xf::inverse(b.world);
      const DVec3 lp = inv.point({x, level, z});
      if (std::abs(lp.x) > 0.5 || std::abs(lp.z) > 0.5) continue;
      // 판이 기울었으면 그 자리의 판 높이 (로컬 y = 0인 점을 수직선 위에서 찾는다)
      const DVec3 up = inv.vector({0, 1, 0});
      if (std::abs(up.y) > 1e-9) {
        const double s = -lp.y / up.y;
        level += s;
      }
      h = level + gfx::water_height(waves, x, z, t);
    }
    if (!best || h > best->height) best = WaterHit{b.id, h, level};
  }
  return best;
}

}  // namespace prism::editor
