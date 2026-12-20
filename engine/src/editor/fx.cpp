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
      "wind_factor":{"type":"number","minimum":0,"maximum":3,"default":1,"title":"바람이 미는 정도"}
    }})J";
}

std::vector<FireArea> fire_areas(const Scene& scene) {
  std::vector<FireArea> out;
  for (const auto& [id, node] : scene.nodes()) {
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
