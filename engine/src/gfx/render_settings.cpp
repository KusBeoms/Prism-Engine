#include "prism/gfx/render_settings.hpp"

#include <algorithm>

namespace prism::gfx {

QualityProfile quality_profile(std::string_view name) {
  QualityProfile q;
  if (name == "low") {
    q = {"low", 0.67, 0, false, true, false, false};
    q.raytracing = false;
    q.cloud_steps_max = 0;
    q.fog_steps_max = 0;
    q.precip_max = 3000;
    q.bolt_detail = 4;
    q.particle_collision = false;
    q.smoke_shadows = false;
    q.snow_relief = false;
    q.water_rings = 64;
    q.water_fft_size = 0;
    q.water_ripple_size = 0;
    q.ssr_steps_max = 0;
    q.planar = false;
    q.local_shadow_max = 0;
  } else if (name == "medium") {
    q = {"medium", 0.85, 4, false, true, true, true};
    q.shadow_max = 1024;
    q.cloud_steps_max = 48;
    q.fog_steps_max = 24;
    q.precip_max = 9000;
    q.water_rings = 128;
    q.water_fft_size = 64;
    q.water_ripple_size = 128;
    q.ssr_steps_max = 24;
    q.local_shadow_max = 4;
  } else if (name == "web") {
    // 브라우저: 해상도를 조금 낮추고 블룸 단계를 줄인다. TAA는 쓸 수 있다.
    q = {"web", 0.75, 5, true, true, true, true};
    q.shadow_max = 1024;
    q.raytracing = false;  // 브라우저 GPU 예산: 레이트레이싱은 high로 올려야 켠다
    q.cloud_steps_max = 32;
    q.fog_steps_max = 12;
    q.precip_max = 5000;
    q.bolt_detail = 6;
    q.water_rings = 96;
    q.water_fft_size = 64;
    q.water_ripple_size = 128;
    q.ssr_steps_max = 16;
    q.local_shadow_max = 4;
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
  s.local_shadows = std::clamp(std::min(s.local_shadows, quality.local_shadow_max), 0, 8);
  if (!quality.raytracing) s.mode = RenderMode::Raster;
  s.cloud_steps = std::clamp(std::min(s.cloud_steps, quality.cloud_steps_max), 0, 128);
  if (s.cloud_steps <= 0) s.cloud_volumetric = false;
  s.fog_steps = std::clamp(std::min(s.fog_steps, quality.fog_steps_max), 0, 64);
  if (s.fog_steps <= 0) s.fog_volumetric = false;
  s.ssr_steps = std::clamp(std::min(s.ssr_steps, quality.ssr_steps_max), 0, 64);
  if (s.ssr_steps <= 0) s.ssr = false;
  if (quality.water_fft_size <= 0) s.water_fft = false;
  if (quality.water_ripple_size <= 0) s.water_ripples = false;
  if (!quality.snow_relief) s.snow_depth = 0;
  if (!quality.smoke_shadows) s.smoke_shadows = false;
  if (!quality.particle_collision) s.particle_collision = false;
  if (quality.bolt_detail <= 0) s.lightning_bolts = false;
  if (!quality.planar) s.planar_reflections = false;
  return s;
}

}  // namespace prism::gfx
