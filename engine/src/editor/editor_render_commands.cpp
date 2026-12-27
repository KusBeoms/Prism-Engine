// 그리기 명령 (C2 PBR 코어):
// render.get/put   씬의 그리기 설정 원본 (되돌리기용 날것)
// render.settings  톤매핑·노출·자동 노출 범위·블룸·TAA·FXAA·해·환경광을 바꾼다 (준 칸만, 되돌릴 수 있다)
// render.quality   품질 단계 low·medium·high·web 바꾸기 (에디터 설정 render_profile)
// perf.gpu         패스 이름마다 GPU 시간(ms)
// perf.plugins     플러그인마다 CPU 시간(명령·메시지)과 GPU 시간(패스 이름의 '/' 앞)
#include <algorithm>
#include <array>
#include <cmath>
#include <map>

#include "editor_impl.hpp"
#include "prism/editor/mirrors.hpp"
#include "prism/editor/post_volumes.hpp"
#include "prism/editor/probe_volumes.hpp"
#include "prism/gfx/atmosphere.hpp"
#include "prism/gfx/environment.hpp"
#include "prism/gfx/sky.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

double r3(double v) { return std::round(v * 1000.0) / 1000.0; }

template <size_t N>
int name_index(const std::array<std::string_view, N>& names, const std::string& s, int d) {
  for (size_t i = 0; i < N; ++i)
    if (names[i] == s) return int(i);
  return d;
}

// 설정 → JSON (모든 칸)
Json settings_json(const gfx::RenderSettings& s) {
  Json j = Json::object();
  j.set("path", std::string(gfx::kRenderPathNames[size_t(s.path)]));
  j.set("tonemap", std::string(gfx::kToneMapNames[size_t(s.tonemap)]));
  j.set("exposure_ev", s.exposure_ev);
  j.set("auto_exposure", s.auto_exposure);
  j.set("auto_key", s.auto_key);
  j.set("auto_min_ev", s.auto_min_ev);
  j.set("auto_max_ev", s.auto_max_ev);
  j.set("adapt_up", s.adapt_up);
  j.set("adapt_down", s.adapt_down);
  j.set("bloom", s.bloom);
  j.set("bloom_radius", s.bloom_radius);
  j.set("fxaa", s.fxaa);
  j.set("taa", s.taa);
  j.set("taa_feedback", s.taa_feedback);
  j.set("view", std::string(gfx::kPostViewNames[size_t(std::clamp(s.view, 0, 3))]));
  j.set("sun_elevation", s.sun_elevation);
  j.set("sun_azimuth", s.sun_azimuth);
  j.set("sun_intensity", s.sun_intensity);
  j.set("env_intensity", s.env_intensity);
  j.set("street_lights", s.street_lights);
  j.set("street_light_lm", s.street_light_lm);
  j.set("street_light_kelvin", s.street_light_kelvin);
  j.set("sun_shadows", s.sun_shadows);
  j.set("shadow_resolution", double(s.shadow_resolution));
  j.set("shadow_distance", s.shadow_distance);
  j.set("shadow_cascades", double(s.shadow_cascades));
  j.set("shadow_split", s.shadow_split);
  j.set("shadow_strength", s.shadow_strength);
  j.set("local_shadows", double(s.local_shadows));
  j.set("auto_batch", s.auto_batch);
  j.set("sky_mode", std::string(gfx::kSkyModeNames[size_t(std::clamp(s.sky_mode, 0, 2))]));
  j.set("atmo_rayleigh", s.atmo_rayleigh);
  j.set("atmo_mie", s.atmo_mie);
  j.set("atmo_aerial", s.atmo_aerial);
  j.set("sky_image", s.sky_image);
  j.set("sky_image_rotation", s.sky_image_rotation);
  j.set("sky_image_intensity", s.sky_image_intensity);
  j.set("clouds", s.clouds);
  j.set("cloud_cover", s.cloud_cover);
  j.set("cloud_height", s.cloud_height);
  j.set("cloud_density", s.cloud_density);
  j.set("cloud_scale", s.cloud_scale);
  j.set("cloud_speed", s.cloud_speed);
  j.set("cloud_wind", s.cloud_wind);
  j.set("cloud_volumetric", s.cloud_volumetric);
  j.set("cloud_thickness", s.cloud_thickness);
  j.set("cloud_type", std::string(gfx::kCloudTypeNames[size_t(std::clamp(s.cloud_type, 0, 5))]));
  j.set("cloud_detail", s.cloud_detail);
  j.set("cloud_shadow", s.cloud_shadow);
  j.set("cloud_steps", double(s.cloud_steps));
  j.set("ssr", s.ssr);
  j.set("ssr_steps", double(s.ssr_steps));
  j.set("ssr_roughness", s.ssr_roughness);
  j.set("planar_reflections", s.planar_reflections);
  j.set("planar_resolution", s.planar_resolution);
  j.set("rt_reflection_bounces", double(s.rt_reflection_bounces));
  j.set("path_mirror_bounces", double(s.path_mirror_bounces));
  j.set("fog", s.fog);
  j.set("fog_distance_density", s.fog_distance_density);
  j.set("fog_start", s.fog_start);
  j.set("fog_height_density", s.fog_height_density);
  j.set("fog_height", s.fog_height);
  j.set("fog_height_falloff", s.fog_height_falloff);
  j.set("fog_color", Json::numbers(s.fog_color.begin(), s.fog_color.end()));
  j.set("fog_sun_scatter", s.fog_sun_scatter);
  j.set("fog_max", s.fog_max);
  j.set("fog_volumetric", s.fog_volumetric);
  j.set("fog_steps", double(s.fog_steps));
  j.set("fog_vol_distance", s.fog_vol_distance);
  j.set("fog_noise", s.fog_noise);
  j.set("fog_noise_size", s.fog_noise_size);
  j.set("fog_lights", s.fog_lights);
  j.set("fog_light_scatter", s.fog_light_scatter);
  j.set("surface_wetness", s.surface_wetness);
  j.set("puddles", s.puddles);
  j.set("puddle_size", s.puddle_size);
  j.set("rain", s.rain);
  j.set("precip_kind", std::string(gfx::kPrecipKindNames[size_t(std::clamp(s.precip_kind, 0, 3))]));
  j.set("rain_streaks", s.rain_streaks);
  j.set("rain_cover", s.rain_cover);
  j.set("rain_splashes", s.rain_splashes);
  j.set("lightning_bolts", s.lightning_bolts);
  j.set("snow_cover", s.snow_cover);
  j.set("snow_depth", s.snow_depth);
  j.set("vegetation_wind", s.vegetation_wind);
  j.set("night_key", s.night_key);
  j.set("sun_size", s.sun_size);
  j.set("moon_size", s.moon_size);
  j.set("stars", s.stars);
  j.set("planets", s.planets);
  j.set("star_brightness", s.star_brightness);
  j.set("light_pollution", s.light_pollution);
  j.set("milky_way", s.milky_way);
  j.set("rainbow", s.rainbow);
  j.set("aurora", s.aurora);
  j.set("lens_flare", s.lens_flare);
  j.set("lens_starburst", s.lens_starburst);
  j.set("lens_blades", double(s.lens_blades));
  j.set("lens_dirt", s.lens_dirt);
  j.set("chromatic_aberration", s.chromatic_aberration);
  j.set("lens_rain", s.lens_rain);
  j.set("heat_haze", s.heat_haze);
  j.set("camera_shake", s.camera_shake);
  j.set("particle_collision", s.particle_collision);
  j.set("smoke_shadows", s.smoke_shadows);
  j.set("water", s.water);
  j.set("water_fft", s.water_fft);
  j.set("water_ripples", s.water_ripples);
  j.set("water_caustics", s.water_caustics);
  j.set("underwater", s.underwater);
  j.set("grade_saturation", s.grade_saturation);
  j.set("grade_contrast", s.grade_contrast);
  j.set("grade_temperature", s.grade_temperature);
  j.set("grade_tint", Json::numbers(s.grade_tint.begin(), s.grade_tint.end()));
  j.set("vignette", s.vignette);
  j.set("mode", std::string(gfx::render_mode_name(s.mode)));
  j.set("rt_sun_angle", s.rt_sun_angle);
  j.set("rt_reflections", s.rt_reflections);
  j.set("rt_reflection_roughness", s.rt_reflection_roughness);
  j.set("rt_reflection_distance", s.rt_reflection_distance);
  j.set("rt_hardware", s.rt_hardware);
  j.set("rt_ao", s.rt_ao);
  j.set("rt_ao_radius", s.rt_ao_radius);
  j.set("rt_ao_rays", double(s.rt_ao_rays));
  j.set("rt_gi", s.rt_gi);
  j.set("rt_gi_resolution", s.rt_gi_resolution);
  j.set("rt_gi_history", double(s.rt_gi_history));
  j.set("path_bounces", double(s.path_bounces));
  j.set("path_denoise", s.path_denoise);
  return j;
}

// JSON 위에 덮어 쓴다 (없는 칸은 그대로)
void apply_json(gfx::RenderSettings& s, const Json& j) {
  if (!j.is_obj()) return;
  if (j["path"].is_str()) s.path = gfx::RenderPath(name_index(gfx::kRenderPathNames, j.str("path"), int(s.path)));
  if (j["tonemap"].is_str()) s.tonemap = gfx::ToneMap(name_index(gfx::kToneMapNames, j.str("tonemap"), int(s.tonemap)));
  s.exposure_ev = j.num("exposure_ev", s.exposure_ev);
  s.auto_exposure = j.flag("auto_exposure", s.auto_exposure);
  s.auto_key = j.num("auto_key", s.auto_key);
  s.auto_min_ev = j.num("auto_min_ev", s.auto_min_ev);
  s.auto_max_ev = j.num("auto_max_ev", s.auto_max_ev);
  s.adapt_up = j.num("adapt_up", s.adapt_up);
  s.adapt_down = j.num("adapt_down", s.adapt_down);
  s.bloom = j.num("bloom", s.bloom);
  s.bloom_radius = j.num("bloom_radius", s.bloom_radius);
  s.fxaa = j.flag("fxaa", s.fxaa);
  s.taa = j.flag("taa", s.taa);
  s.taa_feedback = j.num("taa_feedback", s.taa_feedback);
  if (j["view"].is_str()) s.view = name_index(gfx::kPostViewNames, j.str("view"), s.view);
  s.sun_elevation = std::clamp(j.num("sun_elevation", s.sun_elevation), -90.0, 90.0);
  s.sun_azimuth = j.num("sun_azimuth", s.sun_azimuth);
  s.sun_intensity = j.num("sun_intensity", s.sun_intensity);
  s.env_intensity = j.num("env_intensity", s.env_intensity);
  s.street_lights = j.flag("street_lights", s.street_lights);
  s.street_light_lm = std::max(0.0, j.num("street_light_lm", s.street_light_lm));
  s.street_light_kelvin = std::clamp(j.num("street_light_kelvin", s.street_light_kelvin), 1000.0, 20000.0);
  s.sun_shadows = j.flag("sun_shadows", s.sun_shadows);
  s.shadow_resolution = std::clamp(int(j.num("shadow_resolution", s.shadow_resolution)), 256, 4096);
  s.shadow_distance = std::clamp(j.num("shadow_distance", s.shadow_distance), 5.0, 5000.0);
  s.shadow_cascades = std::clamp(int(j.num("shadow_cascades", s.shadow_cascades)), 1, 4);
  s.shadow_split = std::clamp(j.num("shadow_split", s.shadow_split), 0.0, 1.0);
  s.shadow_strength = std::clamp(j.num("shadow_strength", s.shadow_strength), 0.0, 1.0);
  s.local_shadows = std::clamp(int(j.num("local_shadows", s.local_shadows)), 0, 8);
  s.auto_batch = j.flag("auto_batch", s.auto_batch);
  if (j["sky_mode"].is_str()) s.sky_mode = name_index(gfx::kSkyModeNames, j.str("sky_mode"), s.sky_mode);
  s.atmo_rayleigh = std::clamp(j.num("atmo_rayleigh", s.atmo_rayleigh), 0.0, 10.0);
  s.atmo_mie = std::clamp(j.num("atmo_mie", s.atmo_mie), 0.0, 50.0);
  s.atmo_aerial = std::clamp(j.num("atmo_aerial", s.atmo_aerial), 0.0, 1000.0);
  if (j["sky_image"].is_str()) s.sky_image = j.str("sky_image");
  s.sky_image_rotation = j.num("sky_image_rotation", s.sky_image_rotation);
  s.sky_image_intensity = std::clamp(j.num("sky_image_intensity", s.sky_image_intensity), 0.0, 1000.0);
  s.clouds = j.flag("clouds", s.clouds);
  s.cloud_cover = std::clamp(j.num("cloud_cover", s.cloud_cover), 0.0, 1.0);
  s.cloud_height = std::clamp(j.num("cloud_height", s.cloud_height), 100.0, 20000.0);
  s.cloud_density = std::clamp(j.num("cloud_density", s.cloud_density), 0.0, 1.0);
  s.cloud_scale = std::clamp(j.num("cloud_scale", s.cloud_scale), 0.1, 50.0);
  s.cloud_speed = std::clamp(j.num("cloud_speed", s.cloud_speed), 0.0, 200.0);
  s.cloud_wind = j.num("cloud_wind", s.cloud_wind);
  s.cloud_volumetric = j.flag("cloud_volumetric", s.cloud_volumetric);
  s.cloud_thickness = std::clamp(j.num("cloud_thickness", s.cloud_thickness), 50.0, 15000.0);
  if (j["cloud_type"].is_str())
    for (size_t i = 0; i < gfx::kCloudTypeNames.size(); ++i)
      if (gfx::kCloudTypeNames[i] == j.str("cloud_type")) s.cloud_type = int(i);
  s.cloud_detail = std::clamp(j.num("cloud_detail", s.cloud_detail), 0.0, 1.0);
  s.cloud_shadow = std::clamp(j.num("cloud_shadow", s.cloud_shadow), 0.0, 1.0);
  s.cloud_steps = int(std::clamp(j.num("cloud_steps", s.cloud_steps), 16.0, 128.0));
  s.ssr = j.flag("ssr", s.ssr);
  s.ssr_steps = int(std::clamp(j.num("ssr_steps", s.ssr_steps), 8.0, 64.0));
  s.ssr_roughness = std::clamp(j.num("ssr_roughness", s.ssr_roughness), 0.0, 1.0);
  s.planar_reflections = j.flag("planar_reflections", s.planar_reflections);
  s.planar_resolution = std::clamp(j.num("planar_resolution", s.planar_resolution), 0.25, 1.0);
  s.rt_reflection_bounces = int(std::clamp(j.num("rt_reflection_bounces", s.rt_reflection_bounces), 1.0, 16.0));
  s.path_mirror_bounces = int(std::clamp(j.num("path_mirror_bounces", s.path_mirror_bounces), 0.0, 32.0));
  s.fog = j.flag("fog", s.fog);
  s.fog_distance_density = std::clamp(j.num("fog_distance_density", s.fog_distance_density), 0.0, 1000.0);
  s.fog_start = std::clamp(j.num("fog_start", s.fog_start), 0.0, 100000.0);
  s.fog_height_density = std::clamp(j.num("fog_height_density", s.fog_height_density), 0.0, 1000.0);
  s.fog_height = std::clamp(j.num("fog_height", s.fog_height), -10000.0, 10000.0);
  s.fog_height_falloff = std::clamp(j.num("fog_height_falloff", s.fog_height_falloff), 0.5, 10000.0);
  if (const Json& c = j["fog_color"]; c.is_arr() && c.size() == 3)
    for (size_t i = 0; i < 3; ++i) s.fog_color[i] = std::clamp(c[i].as_num(), 0.0, 1.0);
  s.fog_sun_scatter = std::clamp(j.num("fog_sun_scatter", s.fog_sun_scatter), 0.0, 0.95);
  s.fog_max = std::clamp(j.num("fog_max", s.fog_max), 0.0, 1.0);
  s.fog_volumetric = j.flag("fog_volumetric", s.fog_volumetric);
  s.fog_steps = int(std::clamp(j.num("fog_steps", s.fog_steps), 8.0, 64.0));
  s.fog_vol_distance = std::clamp(j.num("fog_vol_distance", s.fog_vol_distance), 10.0, 5000.0);
  s.fog_noise = std::clamp(j.num("fog_noise", s.fog_noise), 0.0, 1.0);
  s.fog_noise_size = std::clamp(j.num("fog_noise_size", s.fog_noise_size), 1.0, 1000.0);
  s.fog_lights = j.flag("fog_lights", s.fog_lights);
  s.fog_light_scatter = std::clamp(j.num("fog_light_scatter", s.fog_light_scatter), 0.0, 10.0);
  s.surface_wetness = std::clamp(j.num("surface_wetness", s.surface_wetness), 0.0, 1.0);
  s.puddles = std::clamp(j.num("puddles", s.puddles), 0.0, 1.0);
  s.puddle_size = std::clamp(j.num("puddle_size", s.puddle_size), 0.2, 50.0);
  s.rain = std::clamp(j.num("rain", s.rain), 0.0, 1.0);
  if (j["precip_kind"].is_str())
    for (size_t i = 0; i < gfx::kPrecipKindNames.size(); ++i)
      if (gfx::kPrecipKindNames[i] == j.str("precip_kind")) s.precip_kind = int(i);
  s.rain_streaks = j.flag("rain_streaks", s.rain_streaks);
  s.rain_cover = j.flag("rain_cover", s.rain_cover);
  s.rain_splashes = j.flag("rain_splashes", s.rain_splashes);
  s.lightning_bolts = j.flag("lightning_bolts", s.lightning_bolts);
  s.snow_cover = std::clamp(j.num("snow_cover", s.snow_cover), 0.0, 1.0);
  s.snow_depth = std::clamp(j.num("snow_depth", s.snow_depth), 0.0, 1.0);
  s.vegetation_wind = j.flag("vegetation_wind", s.vegetation_wind);
  s.night_key = std::clamp(j.num("night_key", s.night_key), 0.05, 1.0);
  s.sun_size = std::clamp(j.num("sun_size", s.sun_size), 0.5, 10.0);
  s.moon_size = std::clamp(j.num("moon_size", s.moon_size), 0.5, 10.0);
  s.stars = j.flag("stars", s.stars);
  s.planets = j.flag("planets", s.planets);
  s.star_brightness = std::clamp(j.num("star_brightness", s.star_brightness), 0.0, 4.0);
  s.light_pollution = std::clamp(j.num("light_pollution", s.light_pollution), 0.0, 1.0);
  s.milky_way = std::clamp(j.num("milky_way", s.milky_way), 0.0, 2.0);
  s.rainbow = std::clamp(j.num("rainbow", s.rainbow), 0.0, 1.0);
  s.aurora = std::clamp(j.num("aurora", s.aurora), 0.0, 1.0);
  s.lens_flare = std::clamp(j.num("lens_flare", s.lens_flare), 0.0, 2.0);
  s.lens_starburst = std::clamp(j.num("lens_starburst", s.lens_starburst), 0.0, 2.0);
  s.lens_blades = std::clamp(int(j.num("lens_blades", s.lens_blades)), 5, 9);
  s.lens_dirt = std::clamp(j.num("lens_dirt", s.lens_dirt), 0.0, 2.0);
  s.chromatic_aberration = std::clamp(j.num("chromatic_aberration", s.chromatic_aberration), 0.0, 1.0);
  s.lens_rain = j.flag("lens_rain", s.lens_rain);
  s.heat_haze = std::clamp(j.num("heat_haze", s.heat_haze), 0.0, 1.0);
  s.camera_shake = j.flag("camera_shake", s.camera_shake);
  s.particle_collision = j.flag("particle_collision", s.particle_collision);
  s.smoke_shadows = j.flag("smoke_shadows", s.smoke_shadows);
  s.water = j.flag("water", s.water);
  s.water_fft = j.flag("water_fft", s.water_fft);
  s.water_ripples = j.flag("water_ripples", s.water_ripples);
  s.water_caustics = j.flag("water_caustics", s.water_caustics);
  s.underwater = j.flag("underwater", s.underwater);
  s.grade_saturation = std::clamp(j.num("grade_saturation", s.grade_saturation), 0.0, 2.0);
  s.grade_contrast = std::clamp(j.num("grade_contrast", s.grade_contrast), 0.5, 2.0);
  s.grade_temperature = std::clamp(j.num("grade_temperature", s.grade_temperature), -1.0, 1.0);
  if (const Json& c = j["grade_tint"]; c.is_arr() && c.size() == 3)
    for (size_t i = 0; i < 3; ++i) s.grade_tint[i] = std::clamp(c[i].as_num(), 0.0, 2.0);
  s.vignette = std::clamp(j.num("vignette", s.vignette), 0.0, 1.0);
  if (j["mode"].is_str()) {
    gfx::parse_render_mode(j.str("mode"), s.mode);
  } else if (j["raytracing"].is_bool() || j["path_trace"].is_bool()) {
    // 형식 이전 씬 파일 (raytracing·path_trace 두 켬끔): 같은 방식으로 읽는다
    const bool rays = j.flag("raytracing", s.mode != gfx::RenderMode::Raster);
    s.mode = !rays ? gfx::RenderMode::Raster
                   : (j.flag("path_trace", s.mode == gfx::RenderMode::PathTraced) ? gfx::RenderMode::PathTraced
                                                                                 : gfx::RenderMode::RayTraced);
  }
  s.rt_sun_angle = std::clamp(j.num("rt_sun_angle", s.rt_sun_angle), 0.0, 10.0);
  s.rt_reflections = j.flag("rt_reflections", s.rt_reflections);
  s.rt_reflection_roughness = std::clamp(j.num("rt_reflection_roughness", s.rt_reflection_roughness), 0.0, 1.0);
  s.rt_reflection_distance = std::clamp(j.num("rt_reflection_distance", s.rt_reflection_distance), 1.0, 100000.0);
  s.rt_hardware = j.flag("rt_hardware", s.rt_hardware);
  s.rt_ao = j.flag("rt_ao", s.rt_ao);
  s.rt_ao_radius = std::clamp(j.num("rt_ao_radius", s.rt_ao_radius), 0.05, 100.0);
  s.rt_ao_rays = std::clamp(int(j.num("rt_ao_rays", s.rt_ao_rays)), 1, 16);
  s.rt_gi = j.flag("rt_gi", s.rt_gi);
  s.rt_gi_resolution = std::clamp(j.num("rt_gi_resolution", s.rt_gi_resolution), 0.25, 1.0);
  s.rt_gi_history = std::clamp(int(j.num("rt_gi_history", s.rt_gi_history)), 1, 128);
  s.path_bounces = std::clamp(int(j.num("path_bounces", s.path_bounces)), 1, 8);
  s.path_denoise = j.flag("path_denoise", s.path_denoise);
  if (s.auto_min_ev > s.auto_max_ev) std::swap(s.auto_min_ev, s.auto_max_ev);
}

Json quality_json(const gfx::QualityProfile& q) {
  Json j = Json::object();
  j.set("name", q.name);
  j.set("resolution_scale", q.resolution_scale);
  j.set("bloom_levels", double(q.bloom_levels));
  j.set("taa", q.taa);
  j.set("fxaa", q.fxaa);
  j.set("auto_exposure", q.auto_exposure);
  j.set("pbr", q.pbr);
  j.set("shadow_max", double(q.shadow_max));
  j.set("local_shadow_max", double(q.local_shadow_max));
  j.set("raytracing", q.raytracing);
  return j;
}

// GPU 패스 이름의 '/' 앞 = 플러그인
std::string pass_plugin(const std::string& name) {
  const size_t p = name.find('/');
  return p == std::string::npos ? name : name.substr(0, p);
}

constexpr const char* kSettingsProps = R"J(
  "path":{"type":"string","enum":["classic","pbr"],"title":"그리기 경로 (예전 모습, PBR)"},
  "tonemap":{"type":"string","enum":["aces","agx","neutral","reinhard","none"],"title":"톤매핑 방법 (ACES, AgX, 중립, Reinhard, 끔)"},
  "exposure_ev":{"type":"number","minimum":-10,"maximum":10,"title":"노출 보정(EV)"},
  "auto_exposure":{"type":"boolean","title":"자동 노출"},
  "auto_key":{"type":"number","minimum":0.01,"maximum":1,"title":"자동 노출이 맞출 중간 회색"},
  "auto_min_ev":{"type":"number","minimum":-16,"maximum":16,"title":"자동 노출 범위: 가장 어둡게(EV)"},
  "auto_max_ev":{"type":"number","minimum":-16,"maximum":16,"title":"자동 노출 범위: 가장 밝게(EV)"},
  "adapt_up":{"type":"number","minimum":0.01,"maximum":50,"title":"밝아질 때 적응 속도(초당)"},
  "adapt_down":{"type":"number","minimum":0.01,"maximum":50,"title":"어두워질 때 적응 속도(초당)"},
  "bloom":{"type":"number","minimum":0,"maximum":1,"title":"블룸 세기 (0이면 끔)"},
  "bloom_radius":{"type":"number","minimum":0,"maximum":2,"title":"블룸 퍼짐"},
  "fxaa":{"type":"boolean","title":"FXAA 계단 줄이기"},
  "taa":{"type":"boolean","title":"TAA 시간 계단 줄이기 (원근만)"},
  "taa_feedback":{"type":"number","minimum":0,"maximum":0.98,"title":"TAA 이전 프레임 비율"},
  "view":{"type":"string","enum":["final","hdr","bloom","luminance"],"title":"후처리 보기 (최종, HDR, 블룸만, 휘도)"},
  "sun_elevation":{"type":"number","minimum":-90,"maximum":90,"title":"해 높이(도, 0 아래는 밤: 달이 뜬다)"},
  "sun_azimuth":{"type":"number","minimum":-360,"maximum":360,"title":"해 방위(도)"},
  "sun_intensity":{"type":"number","minimum":0,"maximum":100,"title":"해 세기"},
  "env_intensity":{"type":"number","minimum":0,"maximum":10,"title":"하늘 환경광 세기"},
  "street_lights":{"type":"boolean","title":"도시 가로등 모두 켜기"},
  "street_light_lm":{"type":"number","minimum":0,"maximum":200000,"title":"가로등 하나 밝기(lm)"},
  "street_light_kelvin":{"type":"number","minimum":1000,"maximum":20000,"title":"가로등 색온도(K)"},
  "sun_shadows":{"type":"boolean","title":"해 그림자"},
  "shadow_resolution":{"type":"integer","enum":[512,1024,2048,4096],"title":"그림자 해상도(단계 한 칸, px)"},
  "shadow_distance":{"type":"number","minimum":5,"maximum":5000,"title":"그림자 거리(m)","x-unit":"length"},
  "shadow_cascades":{"type":"integer","minimum":1,"maximum":4,"title":"그림자 단계 수"},
  "shadow_split":{"type":"number","minimum":0,"maximum":1,"title":"단계 나누기 (0 고르게, 1 가까이 촘촘)"},
  "shadow_strength":{"type":"number","minimum":0,"maximum":1,"title":"그림자 진하기"},
  "local_shadows":{"type":"integer","minimum":0,"maximum":8,"title":"그림자를 드리우는 점·스포트·면광 최대 수 (가깝고 센 것부터, 0 끔)"},
  "auto_batch":{"type":"boolean","title":"자동 묶기 (조각이 많은 모델을 적은 명령으로 그리기, 멀면 모양 줄이기)"},
  "sky_mode":{"type":"string","enum":["simple","physical","image"],"title":"하늘 (간단, 물리 대기 산란, HDR 그림)"},
  "atmo_rayleigh":{"type":"number","minimum":0,"maximum":10,"title":"물리 하늘: 파란 정도 (레일리 배율)"},
  "atmo_mie":{"type":"number","minimum":0,"maximum":50,"title":"물리 하늘: 뿌연 정도 (미 배율)"},
  "atmo_aerial":{"type":"number","minimum":0,"maximum":1000,"title":"물리 하늘: 먼 곳이 하늘빛으로 바래는 정도 (실제 공기의 배수, 0 끔)"},
  "sky_image":{"type":"string","x-widget":"file","title":"HDR 하늘 그림 파일 (.hdr·.exr, 등장방형)"},
  "sky_image_rotation":{"type":"number","minimum":-360,"maximum":360,"title":"HDR 하늘 돌리기(도)"},
  "sky_image_intensity":{"type":"number","minimum":0,"maximum":1000,"title":"HDR 하늘 밝기 배율"},
  "clouds":{"type":"boolean","title":"구름"},
  "cloud_cover":{"type":"number","minimum":0,"maximum":1,"title":"구름 양 (0 맑음, 1 흐림)"},
  "cloud_height":{"type":"number","minimum":100,"maximum":20000,"title":"구름 높이(m)","x-unit":"length"},
  "cloud_density":{"type":"number","minimum":0,"maximum":1,"title":"구름 짙기"},
  "cloud_scale":{"type":"number","minimum":0.1,"maximum":50,"title":"구름 덩어리 크기(km)"},
  "cloud_speed":{"type":"number","minimum":0,"maximum":200,"title":"바람 빠르기(m/s)"},
  "cloud_wind":{"type":"number","minimum":-360,"maximum":360,"title":"바람 방향(도)"},
  "cloud_volumetric":{"type":"boolean","title":"볼륨 구름 (끄면 판 구름, 품질 low는 늘 판)"},
  "cloud_thickness":{"type":"number","minimum":50,"maximum":15000,"title":"구름 두께(m)","x-unit":"length"},
  "cloud_type":{"type":"string","enum":["cumulus","stratocumulus","stratus","cumulonimbus","altocumulus","cirrus"],"title":"구름 종류 (적운, 층적운, 층운, 적란운, 고적운, 권운)"},
  "cloud_detail":{"type":"number","minimum":0,"maximum":1,"title":"구름 가장자리 침식"},
  "cloud_shadow":{"type":"number","minimum":0,"maximum":1,"title":"구름 그림자 (땅·안개, 0이면 고르게 어둡게)"},
  "cloud_steps":{"type":"integer","minimum":16,"maximum":128,"title":"볼륨 구름 걸음 수 (품질 단계 최대까지)"},
  "ssr":{"type":"boolean","title":"화면 반사 (매끈한 면에 화면에 보이는 것이 비친다)"},
  "ssr_steps":{"type":"integer","minimum":8,"maximum":64,"title":"화면 반사 걸음 수 (품질 단계 최대까지)"},
  "ssr_roughness":{"type":"number","minimum":0,"maximum":1,"title":"화면 반사를 하는 거칠기 한계"},
  "planar_reflections":{"type":"boolean","title":"평면 반사 (거울 노드 하나를 장면을 다시 그려 비춘다)"},
  "planar_resolution":{"type":"number","minimum":0.25,"maximum":1,"title":"평면 반사 해상도 (장면 대비)"},
  "rt_reflection_bounces":{"type":"integer","minimum":1,"maximum":16,"title":"레이트레이싱: 반사 이어 가기 (마주 본 거울 겹 수)"},
  "path_mirror_bounces":{"type":"integer","minimum":0,"maximum":32,"title":"경로 추적: 거울 튕김 수 (보통 튕김과 따로)"},
  "fog":{"type":"boolean","title":"안개"},
  "fog_distance_density":{"type":"number","minimum":0,"maximum":1000,"title":"거리 안개 짙기 (1 km당 소광)"},
  "fog_start":{"type":"number","minimum":0,"maximum":100000,"title":"거리 안개 시작 거리(m)","x-unit":"length"},
  "fog_height_density":{"type":"number","minimum":0,"maximum":1000,"title":"높이 안개 짙기 (기준 높이에서 1 km당 소광)"},
  "fog_height":{"type":"number","minimum":-10000,"maximum":10000,"title":"높이 안개 기준 높이(m)","x-unit":"length"},
  "fog_height_falloff":{"type":"number","minimum":0.5,"maximum":10000,"title":"높이 안개가 옅어지는 높이(m)","x-unit":"length"},
  "fog_color":{"type":"array","items":{"type":"number","minimum":0,"maximum":1},"minItems":3,"maxItems":3,"x-widget":"color","title":"안개 색"},
  "fog_sun_scatter":{"type":"number","minimum":0,"maximum":0.95,"title":"안개 해 쪽 빛무리 (0 고르게)"},
  "fog_max":{"type":"number","minimum":0,"maximum":1,"title":"안개가 가장 짙어도 가리는 정도"},
  "fog_volumetric":{"type":"boolean","title":"볼륨 안개 (빛줄기·광원 빛 원뿔, 끄면 닫힌 식, 품질 low는 늘 닫힌 식)"},
  "fog_steps":{"type":"integer","minimum":8,"maximum":64,"title":"볼륨 안개 걸음 수 (품질 단계 최대까지)"},
  "fog_vol_distance":{"type":"number","minimum":10,"maximum":5000,"title":"볼륨 안개 거리(m, 그 뒤는 닫힌 식)","x-unit":"length"},
  "fog_noise":{"type":"number","minimum":0,"maximum":1,"title":"안개 덩어리 세기"},
  "fog_noise_size":{"type":"number","minimum":1,"maximum":1000,"title":"안개 덩어리 크기(m)","x-unit":"length"},
  "fog_lights":{"type":"boolean","title":"광원이 안개에 빛을 남김 (가로등·스포트 빛 원뿔)"},
  "fog_light_scatter":{"type":"number","minimum":0,"maximum":10,"title":"광원 안개 빛 세기"},
  "surface_wetness":{"type":"number","minimum":0,"maximum":1,"title":"젖음 (면이 어둡고 매끈해진다, 날씨가 더 크면 날씨 값)"},
  "puddles":{"type":"number","minimum":0,"maximum":1,"title":"웅덩이 물 높이 (평평한 위 면에 고인다)"},
  "puddle_size":{"type":"number","minimum":0.2,"maximum":50,"title":"웅덩이 크기(m)","x-unit":"length"},
  "rain":{"type":"number","minimum":0,"maximum":1,"title":"강수 세기 (무엇이 내릴지는 기온이 정한다)"},
  "precip_kind":{"type":"string","enum":["auto","rain","sleet","snow"],"title":"내리는 것 못 박기 (기온으로, 비, 진눈깨비, 눈)","description":"auto면 기온이 정한다. 나머지는 기온과 상관없이 내리게 하는 연출용"},
  "rain_streaks":{"type":"boolean","title":"빗줄기·눈송이 그리기"},
  "rain_cover":{"type":"boolean","title":"지붕 밑 비 가림"},
  "rain_splashes":{"type":"boolean","title":"땅에 튀는 물방울"},
  "lightning_bolts":{"type":"boolean","title":"번개 줄기"},
  "snow_cover":{"type":"number","minimum":0,"maximum":1,"title":"눈 덮임 (위를 보는 면부터 하얗게, 날씨가 더 크면 날씨 값)"},
  "snow_depth":{"type":"number","minimum":0,"maximum":1,"title":"눈 깊이 (덮임 1일 때, m)","x-unit":"length"},
  "vegetation_wind":{"type":"boolean","title":"바람에 흔들림 (메시의 wind_sway)"},
  "night_key":{"type":"number","minimum":0.05,"maximum":1,"title":"밤 노출 (어두울 때 맞출 회색 배율, 1이면 낮과 같다)"},
  "sun_size":{"type":"number","minimum":0.5,"maximum":10,"title":"해 크기 (1이 진짜 크기)"},
  "moon_size":{"type":"number","minimum":0.5,"maximum":10,"title":"달 크기 (1이 진짜 크기)"},
  "stars":{"type":"boolean","title":"밤하늘 (별·은하수·달 위상)"},
  "planets":{"type":"boolean","title":"행성 (시간대를 켰을 때)"},
  "star_brightness":{"type":"number","minimum":0,"maximum":4,"title":"별 밝기 배율"},
  "light_pollution":{"type":"number","minimum":0,"maximum":1,"title":"빛 공해 (도시 불빛에 흐린 별부터 사라진다)"},
  "milky_way":{"type":"number","minimum":0,"maximum":2,"title":"은하수 세기"},
  "rainbow":{"type":"number","minimum":0,"maximum":1,"title":"무지개 (날씨가 더 크면 날씨 값)"},
  "aurora":{"type":"number","minimum":0,"maximum":1,"title":"오로라"},
  "lens_flare":{"type":"number","minimum":0,"maximum":2,"title":"렌즈 플레어 (해)"},
  "lens_starburst":{"type":"number","minimum":0,"maximum":2,"title":"스타버스트 (해에서 뻗는 빛 갈래)"},
  "lens_blades":{"type":"integer","minimum":5,"maximum":9,"title":"조리개 날 수 (짝수면 갈래가 그만큼, 홀수면 두 배)"},
  "lens_dirt":{"type":"number","minimum":0,"maximum":2,"title":"렌즈 먼지 (밝은 빛에 뜬다)"},
  "chromatic_aberration":{"type":"number","minimum":0,"maximum":1,"title":"색수차 (가장자리 색 번짐)"},
  "lens_rain":{"type":"boolean","title":"렌즈에 빗방울 (비가 올 때)"},
  "heat_haze":{"type":"number","minimum":0,"maximum":1,"title":"먼 땅 위 열 아지랑이 (불·폭발 둘레는 저절로)"},
  "camera_shake":{"type":"boolean","title":"가까운 폭발에 화면 흔들림"},
  "particle_collision":{"type":"boolean","title":"입자가 건물·지형에 부딪히기"},
  "smoke_shadows":{"type":"boolean","title":"연기 그림자"},
  "water":{"type":"boolean","title":"물 그리기 (바다·호수·강·폭포)"},
  "water_ripples":{"type":"boolean","title":"배·사람이 만드는 물결","description":"wake 컴포넌트가 붙은 노드와 water.splash. 품질 낮음에서는 없다"},
  "water_fft":{"type":"boolean","title":"FFT 바다 파도 (끄면 파도 12개)","description":"바다만. 품질 낮음에서는 늘 파도 12개다"},
  "water_caustics":{"type":"boolean","title":"물빛 무늬 (바다 밑 면)"},
  "underwater":{"type":"boolean","title":"물 밑 안개 (카메라가 바다 밑일 때)"},
  "grade_saturation":{"type":"number","minimum":0,"maximum":2,"title":"채도 (0 흑백, 1 그대로)"},
  "grade_contrast":{"type":"number","minimum":0.5,"maximum":2,"title":"대비 (1 그대로)"},
  "grade_temperature":{"type":"number","minimum":-1,"maximum":1,"title":"색온도 (-1 차갑게, 1 따뜻하게)"},
  "grade_tint":{"type":"array","items":{"type":"number","minimum":0,"maximum":2},"minItems":3,"maxItems":3,"x-widget":"color","title":"색 곱하기"},
  "vignette":{"type":"number","minimum":0,"maximum":1,"title":"비네트 (가장자리 어둡게)"},
  "mode":{"type":"string","enum":["raster","raytracing","path_tracing"],"title":"그리기 방식 (래스터, 레이트레이싱, 경로 추적)"},
  "rt_sun_angle":{"type":"number","minimum":0,"maximum":10,"title":"해 원반 지름(도, 그림자 가장자리 흐림)"},
  "rt_reflections":{"type":"boolean","title":"레이트레이싱 반사"},
  "rt_reflection_roughness":{"type":"number","minimum":0,"maximum":1,"title":"반사하는 거칠기 한계"},
  "rt_reflection_distance":{"type":"number","minimum":1,"maximum":100000,"title":"반사 광선 거리(m)","x-unit":"length"},
  "rt_hardware":{"type":"boolean","title":"하드웨어 광선 추적 (장치가 받을 때만, 아니면 소프트웨어)"},
  "rt_ao":{"type":"boolean","title":"레이트레이싱 가림 (구석 어둡게)"},
  "rt_ao_radius":{"type":"number","minimum":0.05,"maximum":100,"title":"가림 반지름(m)","x-unit":"length"},
  "rt_ao_rays":{"type":"integer","minimum":1,"maximum":16,"title":"가림 광선 수 (화소마다)"},
  "rt_gi":{"type":"boolean","title":"프로브 GI를 광선으로 굽기 (여러 번 튕김)"},
  "rt_gi_resolution":{"type":"number","minimum":0.25,"maximum":1,"title":"픽셀 GI 해상도 (장면 대비)"},
  "rt_gi_history":{"type":"integer","minimum":1,"maximum":128,"title":"픽셀 GI 시간 쌓기 프레임 수"},
  "path_bounces":{"type":"integer","minimum":1,"maximum":8,"title":"경로 추적 튕김 수"},
  "path_denoise":{"type":"boolean","title":"경로 추적 잡티 거르기 (표본이 쌓일수록 저절로 약해진다)"})J";

}  // namespace

std::string render_settings_properties() { return std::string("{") + kSettingsProps + "}"; }

// 한 점에서 먹는 후처리 구역과 섞은 값
// 프로브 GI (186): 켜진 볼륨, 그리기가 굽는 상태
static Json probe_json(Editor& E) {
  const auto& v = E.view();
  Json r = Json::object();
  const std::vector<ProbeVolume> all = probe_volumes(E.scene());
  r.set("volumes", double(all.size()));
  if (all.empty()) {
    r.set("active", Json());
  } else {
    const ProbeVolume& pv = all.front();
    const gfx::ProbeGrid g = probe_grid(pv);
    Json a = Json::object();
    a.set("id", double(pv.id));
    const Node* pn = E.scene().get(pv.id);
    a.set("name", pn ? pn->name : std::string());
    a.set("counts", Json::numbers(g.counts.begin(), g.counts.end()));
    a.set("origin", Json::numbers(g.origin.begin(), g.origin.end()));
    a.set("spacing", Json::numbers(g.spacing.begin(), g.spacing.end()));
    a.set("probes", double(gfx::probe_total(g)));
    r.set("active", std::move(a));
  }
  r.set("total", double(v.probes_total));
  r.set("baked", double(v.probes_baked));
  r.set("ready", v.probes_active);
  r.set("bakes", double(v.probe_bakes));
  r.set("bake_ms", r3(v.probe_bake_ms));
  r.set("rays", v.probes_rt);  // 레이트레이싱으로 굽는가 (C6)
  r.set("request", double(E.probe_bake_request));
  return r;
}

static Json post_json(Editor& E, DVec3 p) {
  const auto vols = post_volumes(E.scene());
  const PostBlend b = blend_post_volumes(E.render_settings(), vols, p);
  Json active = Json::array();
  for (const auto& [id, w] : b.active) {
    Json j = Json::object();
    j.set("id", double(id));
    const Node* n = E.scene().get(id);
    j.set("name", n ? n->name : std::string());
    j.set("weight", std::round(w * 1000) / 1000);
    active.push(std::move(j));
  }
  const gfx::RenderSettings& s = b.settings;
  Json g = Json::object();
  g.set("bloom", s.bloom);
  g.set("exposure_ev", s.exposure_ev);
  g.set("saturation", s.grade_saturation);
  g.set("contrast", s.grade_contrast);
  g.set("temperature", s.grade_temperature);
  g.set("tint", Json::numbers(s.grade_tint.begin(), s.grade_tint.end()));
  g.set("vignette", s.vignette);
  Json r = Json::object();
  r.set("volumes", double(vols.size()));
  r.set("active", std::move(active));
  r.set("grade", std::move(g));
  return r;
}

gfx::RenderSettings Editor::render_settings() const {
  gfx::RenderSettings s;
  auto it = scenes_.find(active_);
  if (it != scenes_.end()) apply_json(s, it->second->render());
  return s;
}

bool Editor::ocean_fft() const { return gfx::effective(render_settings(), render_quality()).water_fft; }

gfx::QualityProfile Editor::render_quality() const {
  return gfx::quality_profile(settings_.str("render_profile", "high"));
}

void Editor::record_gpu(const std::vector<GpuPass>& passes, bool supported) {
  gpu_timing_ = supported;
  if (!supported) {
    gpu_passes_.clear();
    return;
  }
  // 같은 이름이 한 프레임에 여러 번이면 먼저 더하고, 그 합을 지난 값과 섞는다 (지수 평균). 이번에 없으면 뺀다
  std::vector<GpuPass> next;
  next.reserve(passes.size());
  const auto find = [](auto& list, const std::string& name) {
    return std::find_if(list.begin(), list.end(), [&](const GpuPass& p) { return p.name == name; });
  };
  for (const GpuPass& p : passes) {
    if (const auto n = find(next, p.name); n != next.end()) n->ms += p.ms;
    else next.push_back(p);
  }
  for (GpuPass& n : next)
    if (const auto old = find(gpu_passes_, n.name); old != gpu_passes_.end()) n.ms = old->ms + (n.ms - old->ms) * 0.1;
  gpu_passes_ = std::move(next);
}

void Editor::Impl::register_render_commands() {
  Editor& E = ed;

  def("render.get", "지금 씬의 그리기 설정 원본 (되돌리기용 날것). 없으면 render는 null",
      R"J({"type":"object","title":"그리기 설정 원본 읽기","x-readonly":true,"x-group":"render","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        Json r = Json::object();
        r.set("scene", E.active_scene());
        r.set("render", E.scene().render());
        return ok(std::move(r));
      });
  def("render.put", "씬의 그리기 설정 원본을 통째로 쓴다 (되돌리기용 날것, 기록 안 함). render가 null이면 기본값으로",
      R"J({"type":"object","title":"그리기 설정 원본 쓰기","x-ui":"none","x-ui-why":"되돌리기 기록이 쓰는 날것 명령","x-history":false,"x-group":"render","additionalProperties":false,
          "required":["scene","render"],"properties":{"scene":{"type":"string"},"render":{}}})J",
      [&E](const Json& a) {
        Scene* sc = E.scene(a.str("scene"));
        if (!sc) return err("없는 씬: " + a.str("scene"));
        sc->raw_set_render(a["render"].is_obj() ? a["render"] : Json());
        return ok();
      });

  static const std::string settings_schema =
      std::string(R"J({"type":"object","title":"그리기 설정","x-group":"render","x-merge":true,"x-undo":{"read":"render.get","write":"render.put"},
          "additionalProperties":false,"properties":{)J") +
      kSettingsProps + R"J(,"reset":{"type":"boolean","title":"모두 기본값으로"}}})J";
  def("render.settings",
      "씬의 그리기 설정을 바꾼다 (준 칸만): 경로, 톤매핑, 노출, 자동 노출 범위·속도, 블룸, TAA, FXAA, 후처리 보기, 해, 환경광, "
      "도시 가로등(한꺼번에 켜기·밝기·색온도), 하늘(간단·물리·HDR 그림), 구름, 안개(거리·높이·색), "
      "그리기 방식(mode: raster 래스터, raytracing 레이트레이싱, path_tracing 경로 추적 레퍼런스)과 레이트레이싱 세부(rt_*, path_bounces). "
      "아무 칸도 안 주면 지금 값과 품질 단계를 합친 실제 값을 돌려준다",
      settings_schema.c_str(), [&E](const Json& a) {
        gfx::RenderSettings s = E.render_settings();
        bool changed = false;
        if (a.flag("reset", false)) {
          s = {};
          changed = true;
        }
        for (auto& [k, v] : a.obj())
          if (k != "reset") changed = true;
        apply_json(s, a);
        if (changed) {
          const gfx::RenderSettings before = E.render_settings();
          if (!(before == s) || a.flag("reset", false)) {
            const gfx::RenderSettings defaults;
            E.scene().raw_set_render(s == defaults ? Json() : settings_json(s));
            E.set_label("그리기 설정");
          }
        }
        Json r = Json::object();
        r.set("settings", settings_json(E.render_settings()));
        r.set("quality", quality_json(E.render_quality()));
        r.set("effective", settings_json(gfx::effective(E.render_settings(), E.render_quality())));
        return ok(std::move(r));
      });

  def("render.mode",
      "그리기 방식을 고른다: raster(래스터, 가장 빠름), raytracing(레이트레이싱: 화소마다 간접광·광선 그림자·반사·가림), "
      "path_tracing(경로 추적 레퍼런스, 멈춰 있으면 표본이 쌓임). mode를 안 주면 읽기만 한다. "
      "돌려준 active는 품질 단계와 그리기 경로를 따진 실제 방식이다 (web·low 품질이나 classic 경로면 raster)",
      R"J({"type":"object","title":"그리기 방식","x-group":"render","x-undo":{"read":"render.get","write":"render.put"},
          "additionalProperties":false,"properties":{
          "mode":{"type":"string","enum":["raster","raytracing","path_tracing"],"title":"그리기 방식 (래스터, 레이트레이싱, 경로 추적)"}},
          "x-result":{"type":"object","additionalProperties":false,"required":["mode","active","quality"],"properties":{
            "mode":{"type":"string","enum":["raster","raytracing","path_tracing"],"description":"고른 방식 (씬에 저장)"},
            "active":{"type":"string","enum":["raster","raytracing","path_tracing"],"description":"실제로 그리는 방식"},
            "quality":{"type":"string","description":"지금 품질 단계"},
            "reason":{"type":"string","description":"active가 mode와 다를 때 그 이유"}}}})J",
      [&E](const Json& a) {
        if (a["mode"].is_str()) {
          gfx::RenderSettings s = E.render_settings();
          if (!gfx::parse_render_mode(a.str("mode"), s.mode)) return err("없는 그리기 방식: " + a.str("mode"));
          if (!(s == E.render_settings())) {
            const gfx::RenderSettings defaults;
            E.scene().raw_set_render(s == defaults ? Json() : settings_json(s));
            E.set_label("그리기 방식");
          }
        }
        const gfx::RenderSettings& s = E.render_settings();
        const gfx::QualityProfile& q = E.render_quality();
        const gfx::RenderSettings eff = gfx::effective(s, q);
        const bool pbr = eff.path == gfx::RenderPath::Pbr;
        const gfx::RenderMode active = pbr ? eff.mode : gfx::RenderMode::Raster;
        Json r = Json::object();
        r.set("mode", std::string(gfx::render_mode_name(s.mode)));
        r.set("active", std::string(gfx::render_mode_name(active)));
        r.set("quality", q.name);
        if (active != s.mode)
          r.set("reason", !q.raytracing ? "품질 단계 " + q.name + "에서는 레이트레이싱을 쓰지 않는다 (render.quality로 high·medium)"
                                         : std::string("classic 그리기 경로에서는 광선을 쓰지 않는다 (render.settings path: pbr)"));
        return ok(std::move(r));
      });

  def("render.quality", "그리기 품질 단계를 바꾼다: low(예전 모습, 반 해상도), medium, high, web. 에디터 설정 render_profile에 저장한다",
      R"J({"type":"object","title":"그리기 품질","x-history":false,"x-group":"render","additionalProperties":false,
          "properties":{"profile":{"type":"string","enum":["low","medium","high","web"],"title":"품질 단계"}}})J",
      [&E](const Json& a) {
        if (a["profile"].is_str()) {
          const std::string p = a.str("profile");
          if (!gfx::is_quality_name(p)) return err("없는 품질 단계: " + p);
          E.settings_.set("render_profile", p);
          std::string error;
          if (!E.save_settings(&error)) E.notify("warn", error, "render.quality");
        }
        Json r = Json::object();
        r.set("quality", quality_json(E.render_quality()));
        Json all = Json::array();
        for (auto n : gfx::kQualityNames) all.push(quality_json(gfx::quality_profile(n)));
        r.set("profiles", std::move(all));
        return ok(std::move(r));
      });

  def("render.info", "지난 프레임을 어떻게 그렸는지(내부 해상도, PBR·TAA 여부, 블룸 단계, 환경광 굽기, 셰이딩한 광원 수, 그림자 단계·그린 수·누가 드리웠는지, 해·달과 하늘 때)와 지금 그리기 설정·품질을 합친 실제 값",
      R"J({"type":"object","title":"그리기 정보","x-readonly":true,"x-group":"render","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        const auto& v = E.view();
        Json r = Json::object();
        r.set("width", double(v.render_width));
        r.set("height", double(v.render_height));
        r.set("pbr", v.pbr);
        r.set("taa", v.taa);
        r.set("bloom_levels", double(v.bloom_levels));
        r.set("env_bakes", double(v.env_bakes));
        r.set("env_bake_ms", r3(v.env_bake_ms));
        r.set("lights", double(v.lights));
        r.set("lights_total", double(v.lights_total));
        r.set("shadow_cascades", double(v.shadow_cascades));
        r.set("shadow_draws", double(v.shadow_draws));
        r.set("local_shadows", double(v.local_shadows));
        r.set("batched_nodes", double(v.batched_nodes));
        r.set("batch_draws", double(v.batch_draws));
        r.set("local_shadow_draws", double(v.local_shadow_draws));
        const gfx::RenderSettings& rs = E.render_settings();
        gfx::DirectLight dl = gfx::direct_light(rs.sun_elevation, rs.sun_azimuth);
        if (v.sky_mode == 1) {  // 물리 하늘은 해가 −4도 아래로 가야 달로 바뀐다
          const gfx::PhysicalLight pl = gfx::physical_light(rs.sun_elevation, rs.sun_azimuth, rs.sun_intensity);
          dl.moon = pl.moon;
          dl.dir = pl.dir;
        }
        r.set("shadow_from", v.shadow_cascades ? (v.shadow_from_light ? "light" : (dl.moon ? "moon" : "sun")) : "none");
        // 해·달 (184): 지금 직사광이 해인지 달인지, 하늘 때(day·dusk·night), 빛이 오는 쪽
        // 하늘·안개 (218·219): 실제로 그린 하늘 방식, 물리 하늘 LUT 만들기, 구름·안개·공기 원근, 직사광 색
        Json sky = Json::object();
        sky.set("phase", dl.phase);
        sky.set("direct", dl.moon ? "moon" : "sun");
        sky.set("direction", Json::numbers(dl.dir.begin(), dl.dir.end()));
        sky.set("mode", std::string(gfx::kSkyModeNames[size_t(std::clamp(v.sky_mode, 0, 2))]));
        sky.set("atmosphere_ms", r3(v.atmo_ms));
        sky.set("atmosphere_builds", double(v.atmo_builds));
        sky.set("clouds", v.clouds);
        sky.set("clouds_volumetric", v.clouds_volumetric);
        sky.set("cloud_shadow", v.cloud_shadow);
        sky.set("fog", v.fog);
        sky.set("fog_volumetric", v.fog_volumetric);
        sky.set("precip_drops", double(v.precip_drops));
        sky.set("rain_cover", v.rain_cover);
        sky.set("rain_splashes", double(v.rain_splashes));
        sky.set("lightning", r3(v.lightning));
        sky.set("bolt_segments", double(v.bolt_segments));
        sky.set("night_sky", v.night_sky);
        sky.set("star_limit", r3(v.star_limit));
        sky.set("stars_drawn", double(v.stars_drawn));
        sky.set("planets_drawn", double(v.planets_drawn));
        sky.set("rainbow", r3(v.rainbow));
        sky.set("aerial", v.aerial);
        std::array<double, 3> dc{};
        for (size_t i = 0; i < 3; ++i) dc[i] = r3(v.direct[i]);
        sky.set("direct_color", Json::numbers(dc.begin(), dc.end()));
        if (!v.sky_image_error.empty()) sky.set("image_error", v.sky_image_error);
        r.set("sky", std::move(sky));
        // 후처리 구역 (221): 지금 카메라 자리에서 먹는 구역과 섞인 색 보정 값
        r.set("post", post_json(E, E.view_eye));
        // 프로브 GI (186)
        r.set("probes", probe_json(E));
        // 반사 (자연현상 4R): 화면 반사를 했는지, 평면 반사로 그린 거울과 그 그림 크기
        {
          Json rf = Json::object();
          rf.set("ssr", v.reflect_ssr);
          rf.set("mirrors", double(editor::scene_mirrors(E.scene()).size()));
          if (v.planar_mirror >= 0) {
            rf.set("planar_mirror", double(v.planar_mirror));
            rf.set("planar_width", double(v.planar_width));
            rf.set("planar_height", double(v.planar_height));
          }
          r.set("reflections", std::move(rf));
        }
        // 레이트레이싱 (C6)
        {
          Json rt = Json::object();
          rt.set("active", v.rt_active);
          rt.set("hardware", v.rt_hardware);
          rt.set("hardware_supported", v.rt_hardware_supported);
          rt.set("path_trace", v.path_trace);
          rt.set("triangles", double(v.rt_triangles));
          rt.set("instances", double(v.rt_instances));
          rt.set("meshes", double(v.rt_meshes));
          rt.set("bytes", double(v.rt_bytes));
          rt.set("build_ms", r3(v.rt_build_ms));
          rt.set("path_samples", double(v.path_samples));
          rt.set("pixel_gi", v.pixel_gi);
          rt.set("gi_width", double(v.gi_width));
          rt.set("gi_height", double(v.gi_height));
          rt.set("method", v.rt_hardware ? "hardware rays (Metal, VK_KHR_ray_query)" : "software BVH (WGSL)");
          r.set("rt", std::move(rt));
        }
        r.set("quality", E.render_quality().name);
        r.set("settings", settings_json(E.render_settings()));
        r.set("effective", settings_json(gfx::effective(E.render_settings(), E.render_quality())));
        return ok(std::move(r));
      });

  def("post.at", "한 점(없으면 지금 카메라 눈)에서 어느 후처리 구역이 얼마나 먹는지와, 장면 설정에 차례로 섞은 블룸·노출·채도·대비·색온도·색 곱하기·비네트",
      R"J({"type":"object","title":"후처리 구역 보기","x-readonly":true,"x-group":"render","additionalProperties":false,
          "properties":{"point":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"점 (m)"}}})J",
      [&E](const Json& a) {
        DVec3 p = E.view_eye;
        if (const Json& q = a["point"]; q.is_arr() && q.size() == 3) p = {q[0].as_num(), q[1].as_num(), q[2].as_num()};
        Json r = post_json(E, p);
        const double pt[3] = {p.x, p.y, p.z};
        r.set("point", Json::numbers(std::begin(pt), std::end(pt)));
        return ok(std::move(r));
      });

  def("probe.bake", "프로브 볼륨을 다시 굽는다 (장면을 고친 뒤 튕긴 빛·가림을 맞출 때). 그리기가 프레임마다 몇 개씩 굽고, "
      "다 구우면 probe.info의 ready가 참, bakes가 하나 는다",
      R"J({"type":"object","title":"프로브 다시 굽기","x-group":"render","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        ++E.probe_bake_request;
        return ok(probe_json(E));
      });

  def("probe.info", "프로브 볼륨 상태: 켜진 볼륨 수, 쓰는 볼륨(격자 첫 점·수·간격), 굽는 프로브 수와 받은 수, 셰이더가 쓰는지(ready), 다 구운 횟수·시간",
      R"J({"type":"object","title":"프로브 상태","x-readonly":true,"x-group":"render","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) { return ok(probe_json(E)); });

  def("perf.gpu", "패스 이름마다 GPU 시간(ms, 부드럽게 한 값). 장치가 못 재면 supported가 거짓",
      R"J({"type":"object","title":"GPU 패스 시간","x-readonly":true,"x-group":"view","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        Json passes = Json::array();
        double total = 0;
        for (const auto& p : E.gpu_passes()) {
          Json j = Json::object();
          j.set("name", p.name);
          j.set("ms", r3(p.ms));
          passes.push(std::move(j));
          total += p.ms;
        }
        Json r = Json::object();
        r.set("supported", E.gpu_timing());
        r.set("passes", std::move(passes));
        r.set("total_ms", r3(total));
        return ok(std::move(r));
      });

  def("perf.plugins",
      "플러그인마다 시간: 명령 CPU 시간(ms·호출 수), 메시지 받기 CPU 시간(ms·메시지 수), GPU 패스 시간(ms). reset이면 CPU 누적을 0으로",
      R"J({"type":"object","title":"플러그인별 시간","x-readonly":true,"x-group":"view","additionalProperties":false,
          "properties":{"reset":{"type":"boolean","title":"누적을 0으로"}}})J",
      [&E](const Json& a) {
        Kernel& k = E.kernel();
        struct Row {
          double cmd_ms = 0, bus_ms = 0, gpu_ms = 0;
          double calls = 0, messages = 0;
        };
        std::map<std::string, Row> rows;
        for (const auto& [name, t] : k.commands().times()) {
          rows[name].cmd_ms += t.ms;
          rows[name].calls += double(t.calls);
        }
        for (const auto& [owner, t] : k.bus().times()) {
          std::string name = owner ? k.plugins().owner_name(owner) : std::string();
          if (name.empty()) name = "prism.kernel";
          rows[name].bus_ms += t.ms;
          rows[name].messages += double(t.messages);
        }
        for (const auto& p : E.gpu_passes()) rows[pass_plugin(p.name)].gpu_ms += p.ms;
        Json list = Json::array();
        for (const auto& [name, row] : rows) {
          Json j = Json::object();
          j.set("plugin", name);
          j.set("cpu_ms", r3(row.cmd_ms + row.bus_ms));
          j.set("command_ms", r3(row.cmd_ms));
          j.set("calls", row.calls);
          j.set("message_ms", r3(row.bus_ms));
          j.set("messages", row.messages);
          j.set("gpu_ms", r3(row.gpu_ms));
          list.push(std::move(j));
        }
        if (a.flag("reset", false)) {
          k.commands().reset_times();
          k.bus().reset_times();
        }
        Json r = Json::object();
        r.set("plugins", std::move(list));
        r.set("gpu_supported", E.gpu_timing());
        return ok(std::move(r));
      });
}

}  // namespace prism::editor
