#include "prism/gfx/render_settings.hpp"

#include <algorithm>

namespace prism::gfx {

QualityProfile quality_profile(std::string_view name) {
  QualityProfile q;
  if (name == "low") {
    q = {"low", 0.67, 0, false, true, false, false};
  } else if (name == "medium") {
    q = {"medium", 0.85, 4, false, true, true, true};
    q.shadow_max = 1024;
  } else if (name == "web") {
    // 브라우저: 해상도를 조금 낮추고 블룸 단계를 줄인다. TAA는 쓸 수 있다.
    q = {"web", 0.75, 5, true, true, true, true};
    q.shadow_max = 1024;
  }
  return q;
}

bool is_quality_name(std::string_view name) {
  for (auto n : kQualityNames)
    if (n == name) return true;
  return false;
}

RenderSettings effective(const RenderSettings& look, const QualityProfile& quality) {
  RenderSettings s = look;
  if (!quality.taa) s.taa = false;
  if (!quality.fxaa) s.fxaa = false;
  if (!quality.auto_exposure) s.auto_exposure = false;
  if (!quality.pbr) s.path = RenderPath::Classic;
  if (quality.bloom_levels <= 0) s.bloom = 0;
  s.shadow_resolution = std::min(s.shadow_resolution, quality.shadow_max);
  return s;
}

}  // namespace prism::gfx
