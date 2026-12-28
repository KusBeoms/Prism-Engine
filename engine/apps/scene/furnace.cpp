#include "furnace.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>
#include <cstdio>
#include <vector>

#include "city_renderer.hpp"
#include "frame.hpp"
#include "image.hpp"
#include "prism/gfx/tonemap.hpp"

namespace prism::scene {
namespace {

constexpr double kFurnaceEv = -1.0;  // 배경 0.5 (sRGB 188): 1을 넘는 값도 잘리지 않고 보이게

std::vector<CityVertex> make_sphere(int slices, int stacks) {
  std::vector<CityVertex> out;
  auto at = [&](int i, int j) {
    const double th = std::numbers::pi * double(j) / stacks, ph = 2.0 * std::numbers::pi * double(i) / slices;
    const float x = float(std::sin(th) * std::cos(ph)), y = float(std::cos(th)), z = float(-std::sin(th) * std::sin(ph));
    CityVertex v{};
    v.px = x;
    v.py = y;
    v.pz = z;
    v.nx = x;
    v.ny = y;
    v.nz = z;
    v.r = v.g = v.b = 1.0f;
    return v;
  };
  for (int j = 0; j < stacks; ++j)
    for (int i = 0; i < slices; ++i) {
      const CityVertex a = at(i, j), b = at(i, j + 1), c = at(i + 1, j + 1), d = at(i + 1, j);
      // 바깥에서 볼 때 반시계
      out.insert(out.end(), {a, b, c, a, c, d});
    }
  return out;
}

Camera furnace_camera() {
  Camera c;
  c.eye = {0, 0, 7.5};
  c.target = {0, 0, 0};
  c.fov_y = 40.0f * float(std::numbers::pi) / 180.0f;
  return c;
}

gfx::RenderSettings flat_look(int tonemap, double ev) {
  gfx::RenderSettings s;
  s.path = gfx::RenderPath::Pbr;
  s.tonemap = gfx::ToneMap(tonemap);
  s.exposure_ev = ev;
  s.auto_exposure = false;
  s.bloom = 0;
  s.fxaa = false;
  s.taa = false;
  s.sun_intensity = 0;
  s.env_intensity = 1;
  return s;
}

double srgb8(double linear) { return gfx::linear_to_srgb(std::clamp(linear, 0.0, 1.0)) * 255.0; }

}  // namespace

FurnaceTargets draw_furnace(gpu::Device& device, CityRenderer& none) {
  FurnaceTargets out;
  FrameRenderer frame;
  std::string error;
  if (!frame.init(device, &error)) {
    std::fprintf(stderr, "그리기 경로 준비 실패: %s\n", error.c_str());
    return out;
  }
  const std::vector<CityVertex> sphere = make_sphere(48, 24);
  const gpu::BufferHandle vb = device.create_buffer({sphere.size() * sizeof(CityVertex), gpu::BufferUsage::Vertex},
                                                    gpu::as_bytes(std::span<const CityVertex>(sphere)));
  const gpu::BufferHandle ub =
      device.create_buffer({kFurnaceRoughness.size() * gpu::kUniformAlign, gpu::BufferUsage::Uniform});
  const gpu::PipelineHandle pbr = device.create_pipeline(mesh_pipeline_desc(nullptr, DrawTarget::HdrPbr));
  if (!vb.id || !ub.id || !pbr.id) return out;

  FrameInput in;
  in.camera = furnace_camera();
  in.city = false;
  in.uniform_sky = 1.0;
  in.quality = gfx::quality_profile("high");
  in.quality.bloom_levels = 0;
  in.look = flat_look(int(gfx::ToneMap::None), kFurnaceEv);
  in.extra = [&](const Camera& cam, float aspect, DrawTarget target, const SceneLighting& light) {
    std::vector<gpu::Draw> draws;
    if (target != DrawTarget::HdrPbr) return draws;
    std::vector<uint8_t> bytes(kFurnaceRoughness.size() * gpu::kUniformAlign, 0);
    for (size_t i = 0; i < kFurnaceRoughness.size(); ++i) {
      MeshUniforms u;
      u.view_proj = cam.view_proj(aspect);
      u.model = cam.model_relative({(double(i) - 1.0) * 2.4, 0, 0});
      u.sun_dir = light.sun_dir;
      u.tint = {1, 1, 1, 1};
      u.params = {0, 1, 0, 0};
      u.sun_color = light.sun_color;
      u.material = {float(kFurnaceRoughness[i]), 1.0f, 0.5f, 0};
      u.emissive = {0, 0, 0, 0};
      std::memcpy(bytes.data() + i * gpu::kUniformAlign, &u, sizeof u);
      gpu::Draw d;
      d.pipeline = pbr;
      d.vertices = vb;
      d.count = uint32_t(sphere.size());
      d.uniforms = ub;
      d.uniform_offset = uint32_t(i * gpu::kUniformAlign);
      d.texture = light.env;
      d.more[0] = light.dfg;
      d.more[1] = light.shadow;
      d.more[2] = light.probes;
      // 화면·평면 반사, 구름 그림자, 비 가림, 광선 그림 아틀라스는 이 검사에서 끔. 빈 칸이 하나라도 있으면 장치가 패스를 통째로 버린다
      d.more[3] = d.more[4] = d.more[5] = d.more[6] = d.more[7] = light.probes;
      light.bind(d);
      draws.push_back(d);
    }
    device.write_buffer(ub, 0, bytes);
    return draws;
  };

  out.furnace = device.create_texture({kFurnaceWidth, kFurnaceHeight, gpu::Format::RGBA8Unorm});
  if (!out.furnace.id) return out;
  in.output = out.furnace;
  in.output_width = kFurnaceWidth;
  in.output_height = kFurnaceHeight;
  in.view = {0, 0, kFurnaceWidth, kFurnaceHeight};
  frame.render(device, none, in);

  // 톤매핑: 공 없이 고른 하늘만
  in.extra = nullptr;
  for (size_t k = 0; k < kTonemapCases.size(); ++k) {
    const TonemapCase& c = kTonemapCases[k];
    out.tonemap[k] = device.create_texture({16, 16, gpu::Format::RGBA8Unorm});
    if (!out.tonemap[k].id) return out;
    in.uniform_sky = c.radiance;
    in.look = flat_look(c.tonemap, c.ev);
    in.output = out.tonemap[k];
    in.output_width = in.output_height = 16;
    in.view = {0, 0, 16, 16};
    frame.render(device, none, in);
  }
  frame.shutdown(device);
  return out;
}

std::string check_furnace(std::span<const uint8_t> rgba) {
  if (rgba.size() != size_t(kFurnaceWidth) * kFurnaceHeight * 4) return "픽셀 수가 맞지 않음";
  const double bg = srgb8(std::exp2(kFurnaceEv));
  const auto corner = image::at(rgba, kFurnaceWidth, 2, 2);
  if (std::abs(double(corner[0]) - bg) > 2.0) return image::describe("흰 노 배경이 0.5(sRGB 188)가 아님", corner);
  // 공마다 가운데와 가장자리 근처 몇 점: 배경과 3% 안 (sRGB에서 약 ±4)
  const double lo = srgb8(std::exp2(kFurnaceEv) * 0.97), hi = srgb8(std::exp2(kFurnaceEv) * 1.03);
  const Camera cam = furnace_camera();
  const Mat4 vp = cam.view_proj(float(kFurnaceWidth) / float(kFurnaceHeight));
  for (size_t i = 0; i < kFurnaceRoughness.size(); ++i) {
    for (Vec3 off : {Vec3{0, 0, 1}, Vec3{0.6f, 0.3f, 0.74f}, Vec3{-0.5f, -0.6f, 0.62f}, Vec3{0.85f, 0, 0.5f}}) {
      const Vec3 rel = to_float(DVec3{(double(i) - 1.0) * 2.4 + off.x, off.y, off.z} - cam.eye);
      const Vec4 clip = vp * Vec4{rel.x, rel.y, rel.z, 1};
      const auto [x, y] = image::to_pixel(clip.x / clip.w, clip.y / clip.w, kFurnaceWidth, kFurnaceHeight);
      const auto c = image::at(rgba, kFurnaceWidth, x, y);
      for (int ch = 0; ch < 3; ++ch)
        if (double(c[size_t(ch)]) < lo - 0.5 || double(c[size_t(ch)]) > hi + 0.5) {
          char what[128];
          std::snprintf(what, sizeof what, "흰 노: 거칠기 %.2f 금속 공이 배경과 다름 (%.0f~%.0f 밖)", kFurnaceRoughness[i], lo, hi);
          return image::describe(what, c);
        }
    }
  }
  return {};
}

std::string check_tonemap(size_t index, std::span<const uint8_t> rgba) {
  if (index >= kTonemapCases.size() || rgba.size() != 16u * 16u * 4u) return "픽셀 수가 맞지 않음";
  const TonemapCase& t = kTonemapCases[index];
  const double x = t.radiance * std::exp2(t.ev);
  const gfx::RGB m = gfx::tone_map(gfx::ToneMap(t.tonemap), {x, x, x});
  const auto c = image::at(rgba, 16, 8, 8);
  for (size_t ch = 0; ch < 3; ++ch) {
    const double want = srgb8(m[ch]);
    if (std::abs(double(c[ch]) - want) > 2.0) {
      char what[128];
      std::snprintf(what, sizeof what, "톤매핑 %s: GPU와 CPU가 다름 (CPU %.1f)",
                    std::string(gfx::kToneMapNames[size_t(t.tonemap)]).c_str(), want);
      return image::describe(what, c);
    }
  }
  return {};
}

}  // namespace prism::scene
