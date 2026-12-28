#include "prism/editor/post_volumes.hpp"

#include <algorithm>
#include <cmath>

#include "prism/editor/geometry.hpp"
#include "prism/editor/state.hpp"

namespace prism::editor {

const char* post_volume_schema() {
  return R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "enabled":{"type":"boolean","default":true,"title":"켜기"},
      "size":{"type":"array","items":{"type":"number","exclusiveMinimum":0,"maximum":100000},"minItems":3,"maxItems":3,"default":[10,10,10],"title":"상자 크기(m)","x-unit":"length"},
      "blend":{"type":"number","minimum":0,"maximum":10000,"default":2,"title":"밖으로 섞이는 거리(m)","x-unit":"length"},
      "priority":{"type":"number","minimum":-1000,"maximum":1000,"default":0,"title":"우선순위 (높을수록 나중에 덮음)"},
      "weight":{"type":"number","minimum":0,"maximum":1,"default":1,"title":"세기"},
      "unbound":{"type":"boolean","default":false,"title":"어디서나 (상자 무시)"},
      "set_bloom":{"type":"boolean","default":false,"title":"블룸 바꾸기"},
      "bloom":{"type":"number","minimum":0,"maximum":1,"default":0.04,"title":"블룸 세기"},
      "set_exposure":{"type":"boolean","default":false,"title":"노출 바꾸기"},
      "exposure_ev":{"type":"number","minimum":-10,"maximum":10,"default":0,"title":"노출 보정(EV)"},
      "set_saturation":{"type":"boolean","default":false,"title":"채도 바꾸기"},
      "saturation":{"type":"number","minimum":0,"maximum":2,"default":1,"title":"채도"},
      "set_contrast":{"type":"boolean","default":false,"title":"대비 바꾸기"},
      "contrast":{"type":"number","minimum":0.5,"maximum":2,"default":1,"title":"대비"},
      "set_temperature":{"type":"boolean","default":false,"title":"색온도 바꾸기"},
      "temperature":{"type":"number","minimum":-1,"maximum":1,"default":0,"title":"색온도 (-1 차갑게, 1 따뜻하게)"},
      "set_tint":{"type":"boolean","default":false,"title":"색 곱하기 바꾸기"},
      "tint":{"type":"array","items":{"type":"number","minimum":0,"maximum":2},"minItems":3,"maxItems":3,"default":[1,1,1],"x-widget":"color","title":"색 곱하기"},
      "set_vignette":{"type":"boolean","default":false,"title":"비네트 바꾸기"},
      "vignette":{"type":"number","minimum":0,"maximum":1,"default":0.4,"title":"비네트"}
    }})J";
}

std::vector<PostVolume> post_volumes(const Scene& scene) {
  std::vector<PostVolume> out;
  for (const NodeId id : scene.with("post_volume")) {
    const Node& node = *scene.get(id);
    const Json& c = node.components["post_volume"];
    if (!c.is_obj() || !c.flag("enabled", true)) continue;
    if (effective_flags(scene, id).hidden) continue;
    PostVolume v;
    v.id = id;
    v.world = node_world(scene, id);
    if (const Json& s = c["size"]; s.is_arr() && s.size() == 3)
      v.half = {std::max(1e-3, s[0].as_num()) / 2, std::max(1e-3, s[1].as_num()) / 2, std::max(1e-3, s[2].as_num()) / 2};
    v.blend = std::max(0.0, c.num("blend", v.blend));
    v.priority = c.num("priority", 0);
    v.weight = std::clamp(c.num("weight", 1), 0.0, 1.0);
    v.unbound = c.flag("unbound", false);
    v.values = c;
    out.push_back(std::move(v));
  }
  std::stable_sort(out.begin(), out.end(), [](const PostVolume& a, const PostVolume& b) {
    return a.priority != b.priority ? a.priority < b.priority : a.id < b.id;
  });
  return out;
}

double post_volume_weight(const PostVolume& v, DVec3 p) {
  if (v.unbound) return v.weight;
  const DVec3 q = xf::inverse(v.world).point(p);
  // 상자 밖으로 나간 만큼 (노드 안) → 월드 길이
  const DVec3 out{std::max(0.0, std::abs(q.x) - v.half.x), std::max(0.0, std::abs(q.y) - v.half.y),
                  std::max(0.0, std::abs(q.z) - v.half.z)};
  const double d = xf::length(v.world.vector(out));
  if (d <= 0) return v.weight;
  if (v.blend <= 0) return 0;
  return v.weight * std::clamp(1.0 - d / v.blend, 0.0, 1.0);
}

PostBlend blend_post_volumes(const gfx::RenderSettings& base, const std::vector<PostVolume>& volumes, DVec3 p) {
  PostBlend r;
  r.settings = base;
  gfx::RenderSettings& s = r.settings;
  for (const PostVolume& v : volumes) {
    const double w = post_volume_weight(v, p);
    if (w <= 0) continue;
    r.active.emplace_back(v.id, w);
    const Json& c = v.values;
    auto mix = [&](const char* flag, const char* key, double& dst, double lo, double hi) {
      if (!c.flag(flag, false)) return;
      const double t = std::clamp(c.num(key, dst), lo, hi);
      dst = dst + (t - dst) * w;
    };
    mix("set_bloom", "bloom", s.bloom, 0, 1);
    mix("set_exposure", "exposure_ev", s.exposure_ev, -10, 10);
    mix("set_saturation", "saturation", s.grade_saturation, 0, 2);
    mix("set_contrast", "contrast", s.grade_contrast, 0.5, 2);
    mix("set_temperature", "temperature", s.grade_temperature, -1, 1);
    mix("set_vignette", "vignette", s.vignette, 0, 1);
    if (c.flag("set_tint", false))
      if (const Json& t = c["tint"]; t.is_arr() && t.size() == 3)
        for (size_t i = 0; i < 3; ++i) s.grade_tint[i] += (std::clamp(t[i].as_num(), 0.0, 2.0) - s.grade_tint[i]) * w;
  }
  return r;
}

PostBlend blend_post_volumes(const gfx::RenderSettings& base, const Scene& scene, DVec3 p) {
  return blend_post_volumes(base, post_volumes(scene), p);
}

}  // namespace prism::editor
