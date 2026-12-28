#include "prism/editor/probe_volumes.hpp"

#include <algorithm>
#include <cmath>

#include "prism/editor/geometry.hpp"
#include "prism/editor/state.hpp"

namespace prism::editor {

const char* probe_volume_schema() {
  return R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "enabled":{"type":"boolean","default":true,"title":"켜기"},
      "size":{"type":"array","items":{"type":"number","exclusiveMinimum":0,"maximum":100000},"minItems":3,"maxItems":3,"default":[20,6,20],"title":"상자 크기(m)","x-unit":"length"},
      "counts":{"type":"array","items":{"type":"integer","minimum":2,"maximum":32},"minItems":3,"maxItems":3,"default":[8,3,8],"title":"축마다 프로브 수 (전체 4096개까지)"},
      "intensity":{"type":"number","minimum":0,"maximum":10,"default":1,"title":"세기"},
      "normal_bias":{"type":"number","minimum":0,"maximum":5,"default":0.5,"title":"법선 쪽으로 밀어 읽기(m)","x-unit":"length"},
      "per_frame":{"type":"integer","minimum":1,"maximum":8,"default":4,"title":"한 프레임에 굽는 프로브 수"}
    }})J";
}

std::vector<ProbeVolume> probe_volumes(const Scene& scene) {
  std::vector<ProbeVolume> out;
  for (const NodeId id : scene.with("probe_volume")) {
    const Node& node = *scene.get(id);
    const Json& c = node.components["probe_volume"];
    if (!c.is_obj() || !c.flag("enabled", true)) continue;
    if (effective_flags(scene, id).hidden) continue;
    ProbeVolume v;
    v.id = id;
    const xf::Affine w = node_world(scene, id);
    v.center = w.point({0, 0, 0});
    const double sc[3] = {xf::length(w.vector({1, 0, 0})), xf::length(w.vector({0, 1, 0})), xf::length(w.vector({0, 0, 1}))};
    if (const Json& s = c["size"]; s.is_arr() && s.size() == 3)
      v.size = {std::max(0.01, s[0].as_num() * sc[0]), std::max(0.01, s[1].as_num() * sc[1]),
                std::max(0.01, s[2].as_num() * sc[2])};
    if (const Json& n = c["counts"]; n.is_arr() && n.size() == 3)
      for (size_t i = 0; i < 3; ++i) v.counts[i] = int(std::lround(n[i].as_num()));
    v.counts = gfx::clamp_probe_counts(v.counts);
    v.intensity = std::max(0.0, c.num("intensity", 1));
    v.normal_bias = std::max(0.0, c.num("normal_bias", 0.5));
    v.per_frame = std::clamp(int(std::lround(c.num("per_frame", 4))), 1, 8);
    out.push_back(v);
  }
  std::sort(out.begin(), out.end(), [](const ProbeVolume& a, const ProbeVolume& b) { return a.id < b.id; });
  return out;
}

std::optional<ProbeVolume> active_probe_volume(const Scene& scene) {
  std::vector<ProbeVolume> all = probe_volumes(scene);
  if (all.empty()) return std::nullopt;
  return all.front();
}

gfx::ProbeGrid probe_grid(const ProbeVolume& v) {
  return gfx::grid_in_box({v.center.x, v.center.y, v.center.z}, {v.size.x, v.size.y, v.size.z}, v.counts);
}

}  // namespace prism::editor
