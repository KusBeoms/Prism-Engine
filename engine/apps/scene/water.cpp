#include "water.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <span>

#include "prism/gfx/culling.hpp"
#include "prism/shaders/prism_shaders.hpp"

namespace prism::scene {
namespace {

struct BodyBlock {
  Mat4 model;
  Vec4 grid, ring, color, look, flow;
};
static_assert(sizeof(BodyBlock) <= gpu::kUniformAlign);

struct WaterFrameBlock {
  Mat4 view_proj;
  Vec4 sun_dir, sun_color, env, screen, eye;
  Vec4 waves[kMaxWaterBodies * gfx::kWaterWaves * 2];
  Vec4 shadow, splits, texel;
  Mat4 cascades[4];
  Vec4 cloud0, cloud1, rain0, rain1;
  Vec4 sea, sea_tile[gfx::kOceanCascades], sea_slope, ripple;
};
struct RippleBlock {
  Vec4 a, b;
};
constexpr int kRippleSteps = 4;  // 한 프레임에 푸는 걸음 (많아야)
double ripple_cell_size(int n) { return n >= 256 ? 0.25 : 0.4; }
struct SeaBlock {
  Vec4 a, size, stage;
};
constexpr uint32_t kSeaSlots = 16;  // 스펙트럼·지도 쓰기 하나, 역변환 단계 2·7
static_assert(sizeof(WaterFrameBlock) <= gpu::kMaxFrameUniform);

constexpr double kFold = 1024.0;
float fold(double v) { return float(v - kFold * std::floor(v / kFold)); }

double len3(const std::array<double, 3>& a) { return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }

// 곡선 강 정점 (셰이더 StripIn)
struct StripVertex {
  float pos[3];
  float coord[3];
  float back[3];
};
constexpr int kChunkRows = 64;

Vec4 vec4_of(const float (&f)[4]) { return {f[0], f[1], f[2], f[3]}; }

// 바다 고리: 첫 간격 r0, 고리마다 g배. r0·(g^N − 1)/(g − 1) = far가 되는 g를 반 나누기로
double ring_growth(double r0, int rings, double far) {
  double lo = 1.0001, hi = 2.0;
  for (int i = 0; i < 60; ++i) {
    const double g = 0.5 * (lo + hi);
    const double r = r0 * (std::pow(g, rings) - 1) / (g - 1);
    (r > far ? hi : lo) = g;
  }
  return 0.5 * (lo + hi);
}

}  // namespace

bool WaterRenderer::init(gpu::Device& device, std::string* error) {
  uniforms_ = device.create_buffer({gpu::kUniformAlign * kMaxWaterBodies, gpu::BufferUsage::Uniform});
  frame_ = device.create_buffer({sizeof(WaterFrameBlock), gpu::BufferUsage::Uniform});
  if (!uniforms_.id || !frame_.id) {
    if (error) *error = "물 유니폼: " + device.last_error();
    return false;
  }
  return set_shader(device, "ocean_fft", shaders::ocean_fft, error) && set_shader(device, "ripples", shaders::ripples, error) &&
         set_shader(device, "water", shaders::water, error);
}

void WaterRenderer::shutdown(gpu::Device& device) {
  if (uniforms_.id) device.destroy_buffer(uniforms_);
  if (frame_.id) device.destroy_buffer(frame_);
  uniforms_ = frame_ = {};
  for (gpu::BufferHandle* b : {&fft_uniforms_, &fft_h0_, &fft_work_})
    if (b->id) device.destroy_buffer(*b), *b = {};
  for (gpu::TextureHandle* t : {&fft_move_, &fft_slope_})
    if (t->id) device.destroy_texture(*t), *t = {};
  fft_n_ = 0;
  fft_ready_ = false;
  for (gpu::BufferHandle* b : {&ripple_uniforms_, &ripple_pushes_, &ripple_state_[0], &ripple_state_[1]})
    if (b->id) device.destroy_buffer(*b), *b = {};
  if (ripple_map_.id) device.destroy_texture(ripple_map_), ripple_map_ = {};
  ripple_n_ = 0;
  ripple_on_ = false;
  for (auto& [id, m] : strips_) {
    device.destroy_buffer(m.vertices);
    device.destroy_buffer(m.indices);
  }
  strips_.clear();
  rt_.clear();
}

bool WaterRenderer::set_shader(gpu::Device& device, const std::string& name, const gpu::ShaderBlob& shader, std::string* error) {
  if (name == "ocean_fft") {
    std::array<gpu::PipelineHandle, 3> made{};
    constexpr const char* kEntries[3] = {"cs_spectrum", "cs_butterfly", "cs_resolve"};
    for (size_t i = 0; i < made.size(); ++i) {
      gpu::ComputePipelineDesc cd;
      cd.shader = &shader;
      cd.entry = kEntries[i];
      cd.uniform_size = sizeof(SeaBlock);
      cd.buffers = 2;
      cd.images = 2;
      made[i] = device.create_compute_pipeline(cd);
      if (!made[i].id) {
        if (error) *error = "FFT 바다 파이프라인: " + device.last_error();
        return false;
      }
    }
    fft_ = made;
    return true;
  }
  if (name == "ripples") {
    std::array<gpu::PipelineHandle, 2> made{};
    for (size_t i = 0; i < made.size(); ++i) {
      gpu::ComputePipelineDesc cd;
      cd.shader = &shader;
      cd.entry = i ? "cs_resolve" : "cs_step";
      cd.uniform_size = sizeof(RippleBlock);
      cd.buffers = 3;
      cd.images = 1;
      made[i] = device.create_compute_pipeline(cd);
      if (!made[i].id) {
        if (error) *error = "물결 파이프라인: " + device.last_error();
        return false;
      }
    }
    ripple_ = made;
    return true;
  }
  gpu::PipelineDesc pd;
  pd.shader = &shader;
  pd.color_format = gpu::Format::RGBA16Float;
  pd.depth_format = gpu::Format::Depth32Float;
  pd.uniform_size = sizeof(BodyBlock);
  pd.textures = 8;
  pd.frame_uniform_size = sizeof(WaterFrameBlock);
  pd.cull = gpu::CullMode::None;
  const gpu::PipelineHandle surface = device.create_pipeline(pd);
  if (!surface.id) {
    if (error) *error = "물 파이프라인: " + device.last_error();
    return false;  // 앞의 것을 그대로 쓴다
  }
  gpu::PipelineDesc sd = pd;
  sd.vertex_entry = "vs_strip";
  sd.vertex.stride = sizeof(StripVertex);
  sd.vertex.attribute_count = 3;
  for (uint32_t i = 0; i < 3; ++i) sd.vertex.attributes[i] = {i, gpu::VertexFormat::Float32x3, i * 12};
  const gpu::PipelineHandle strip = device.create_pipeline(sd);
  if (!strip.id) {
    if (error) *error = "곡선 강 파이프라인: " + device.last_error();
    return false;
  }
  pd.vertex_entry = "vs_full";
  pd.fragment_entry = "fs_under";
  pd.depth_format = gpu::Format::Undefined;
  pd.depth_write = false;
  const gpu::PipelineHandle under = device.create_pipeline(pd);
  if (!under.id) {
    if (error) *error = "물 밑 파이프라인: " + device.last_error();
    return false;
  }
  surface_ = surface;
  strip_ = strip;
  under_ = under;
  return true;
}

bool WaterRenderer::ocean_maps(gpu::Device& device, const gfx::OceanSea& sea, int n, double time) {
  if (!fft_[0].id) return false;
  if (n != fft_n_) {
    for (gpu::BufferHandle* b : {&fft_h0_, &fft_work_})
      if (b->id) device.destroy_buffer(*b), *b = {};
    for (gpu::TextureHandle* t : {&fft_move_, &fft_slope_})
      if (t->id) device.destroy_texture(*t), *t = {};
    fft_n_ = 0;
    fft_ready_ = false;
    const uint64_t cells = uint64_t(gfx::kOceanCascades) * uint64_t(n) * uint64_t(n);
    const uint32_t tile = uint32_t(n) + 2;
    if (!fft_uniforms_.id) fft_uniforms_ = device.create_buffer({gpu::kUniformAlign * kSeaSlots, gpu::BufferUsage::Uniform});
    fft_h0_ = device.create_buffer({cells * 16, gpu::BufferUsage::Storage});
    fft_work_ = device.create_buffer({cells * 32, gpu::BufferUsage::Storage});
    const gpu::TextureDesc td{.width = tile * uint32_t(gfx::kOceanCascades), .height = tile, .format = gpu::Format::RGBA16Float, .storage = true};
    fft_move_ = device.create_texture(td);
    fft_slope_ = device.create_texture(td);
    if (!fft_uniforms_.id || !fft_h0_.id || !fft_work_.id || !fft_move_.id || !fft_slope_.id) return false;
    fft_n_ = n;
  }
  if (!fft_ready_ || !(sea == fft_sea_)) {
    gfx::ocean_spectrum(sea, n, fft_scratch_, &fft_variance_);
    device.write_buffer(fft_h0_, 0, gpu::as_bytes(std::span<const float>(fft_scratch_)));
    fft_sea_ = sea;
    fft_ready_ = true;
  }
  SeaBlock sb;
  const double turn = time / gfx::kOceanPeriod;
  sb.a = {float(n), float(std::countr_zero(uint32_t(n))), float(turn - std::floor(turn)), float(sea.chop)};
  sb.size = {float(gfx::kOceanSize[0]), float(gfx::kOceanSize[1]), float(gfx::kOceanSize[2]), 0};
  const uint32_t bits = uint32_t(std::countr_zero(uint32_t(n))), cells = uint32_t(gfx::kOceanCascades * n * n);
  std::array<gpu::Dispatch, kSeaSlots> ds{};
  std::array<uint8_t, gpu::kUniformAlign * kSeaSlots> staging{};
  uint32_t count = 0;
  auto add = [&](size_t pipe, uint32_t x, uint32_t y, float axis, float stage) {
    sb.stage = {axis, stage, 0, 0};
    std::memcpy(staging.data() + size_t(count) * gpu::kUniformAlign, &sb, sizeof sb);
    gpu::Dispatch& d = ds[count];
    d.pipeline = fft_[pipe];
    d.x = x;
    d.y = y;
    d.uniforms = fft_uniforms_;
    d.uniform_offset = count++ * gpu::kUniformAlign;
    d.buffers[0] = fft_h0_;
    d.buffers[1] = fft_work_;
    d.images[0] = fft_move_;
    d.images[1] = fft_slope_;
  };
  add(0, (cells + 63) / 64, 1, 0, 0);
  for (int axis = 0; axis < 2; ++axis)
    for (uint32_t s = 0; s < bits; ++s) add(1, (cells / 2 + 63) / 64, 1, float(axis), float(s));
  add(2, (uint32_t(gfx::kOceanCascades * (n + 2)) + 7) / 8, (uint32_t(n) + 2 + 7) / 8, 0, 0);
  device.write_buffer(fft_uniforms_, 0, staging);
  device.compute(std::span<const gpu::Dispatch>(ds.data(), count), "prism.render/ocean_fft");
  return true;
}

bool WaterRenderer::ripple_map(gpu::Device& device, const WaterFrameInput& in, const DVec3& eye, int n) {
  if (!ripple_[0].id || !in.ripples) return false;
  const double dt = in.time - ripple_time_;
  ripple_time_ = in.time;
  if (dt < 0 || dt > 2) ripple_on_ = false;  // 시각을 옮겼다
  const bool fresh = !in.ripples->empty() && in.ripples->back().serial > ripple_serial_;
  if (!ripple_on_ && !fresh) return false;
  if (n != ripple_n_) {
    for (gpu::BufferHandle& b : ripple_state_)
      if (b.id) device.destroy_buffer(b), b = {};
    if (ripple_map_.id) device.destroy_texture(ripple_map_), ripple_map_ = {};
    ripple_n_ = 0;
    ripple_on_ = false;
    for (gpu::BufferHandle& b : ripple_state_) b = device.create_buffer({uint64_t(n) * uint64_t(n) * 16, gpu::BufferUsage::Storage});
    ripple_map_ = device.create_texture({.width = uint32_t(n), .height = uint32_t(n), .format = gpu::Format::RGBA16Float, .storage = true});
    if (!ripple_uniforms_.id) ripple_uniforms_ = device.create_buffer({gpu::kUniformAlign * (kRippleSteps + 1), gpu::BufferUsage::Uniform});
    if (!ripple_pushes_.id) ripple_pushes_ = device.create_buffer({uint64_t(gfx::kMaxRipplePushes) * 3 * sizeof(Vec4), gpu::BufferUsage::Storage});
    if (!ripple_state_[0].id || !ripple_state_[1].id || !ripple_map_.id || !ripple_uniforms_.id || !ripple_pushes_.id) return false;
    ripple_n_ = n;
  }
  const bool start = !ripple_on_;
  if (start) ripple_wait_ = gfx::kRippleStep;
  else ripple_wait_ += dt;
  int steps = int(ripple_wait_ / gfx::kRippleStep + 1e-3);
  if (steps == 0) return true;  // 앞 지도를 그대로 쓴다
  ripple_wait_ = steps > kRippleSteps ? 0 : std::max(0.0, ripple_wait_ - steps * gfx::kRippleStep);
  steps = std::min(steps, kRippleSteps);
  const double cell = ripple_cell_size(n);
  const std::array<int64_t, 2> at{int64_t(std::floor(eye.x / cell)) - n / 2, int64_t(std::floor(eye.z / cell)) - n / 2};
  const double moved[2] = {double(at[0] - ripple_cell_[0]), double(at[1] - ripple_cell_[1])};
  const bool lost = start || std::abs(moved[0]) >= n || std::abs(moved[1]) >= n;
  ripple_cell_ = at;
  // 새로 밀린 물 (격자 첫 칸 기준 자리). 많으면 새것부터
  std::array<Vec4, size_t(gfx::kMaxRipplePushes) * 3> list{};
  int count = 0;
  const double ox = in.ripple_origin.x - double(at[0]) * cell, oz = in.ripple_origin.z - double(at[1]) * cell;
  const float least = float(cell * 1.2);  // 칸보다 작은 것은 칸에 맞춘다
  for (auto it = in.ripples->rbegin(); it != in.ripples->rend() && it->serial > ripple_serial_ && count < gfx::kMaxRipplePushes; ++it) {
    const double x = it->to.x + ox, z = it->to.z + oz, reach = 2.0 * std::max(it->half_length, it->half_width), side = n * cell;
    if (x < -reach || z < -reach || x > side + reach || z > side + reach) continue;
    Vec4* q = &list[size_t(count++) * 3];
    q[0] = {float(it->from.x + ox), float(it->from.z + oz), float(x), float(z)};
    q[1] = {it->dir_x, it->dir_z, std::max(it->half_length, least), std::max(it->half_width, least)};
    q[2] = {it->push_from, it->push_to, it->foam, 0};
  }
  if (!in.ripples->empty()) ripple_serial_ = std::max(ripple_serial_, in.ripples->back().serial);
  if (count) ripple_last_push_ = in.time;
  ripple_on_ = (count || !start) && in.time - ripple_last_push_ < gfx::kRippleRest;
  if (!ripple_on_) return false;
  if (count) device.write_buffer(ripple_pushes_, 0, gpu::as_bytes(std::span<const Vec4>(list.data(), size_t(count) * 3)));
  std::array<gpu::Dispatch, kRippleSteps + 1> ds{};
  std::array<uint8_t, gpu::kUniformAlign*(kRippleSteps + 1)> staging{};
  for (int i = 0; i <= steps; ++i) {
    const bool first = i == 0, last = i == steps;
    RippleBlock b;
    b.a = {float(n), float(cell), float(gfx::kRippleStep), first ? float(count) : 0.0f};
    b.b = {first && !lost ? float(moved[0]) : 0.0f, first && !lost ? float(moved[1]) : 0.0f, first && lost ? 1.0f : 0.0f, float(gfx::kRippleSpeed)};
    std::memcpy(staging.data() + size_t(i) * gpu::kUniformAlign, &b, sizeof b);
    gpu::Dispatch& d = ds[size_t(i)];
    d.pipeline = ripple_[last ? 1 : 0];
    d.x = d.y = uint32_t(n + 7) / 8;
    d.uniforms = ripple_uniforms_;
    d.uniform_offset = uint32_t(i) * gpu::kUniformAlign;
    d.buffers[0] = ripple_state_[size_t(ripple_at_)];
    d.buffers[1] = ripple_state_[size_t(1 - ripple_at_)];
    d.buffers[2] = ripple_pushes_;
    d.images[0] = ripple_map_;
    if (!last) ripple_at_ = 1 - ripple_at_;
  }
  device.write_buffer(ripple_uniforms_, 0, staging);
  device.compute(std::span<const gpu::Dispatch>(ds.data(), size_t(steps) + 1), "prism.render/ripples");
  return true;
}

bool WaterRenderer::underwater(const WaterFrameInput& in, const Camera& cam, bool fft) const {
  for (const WaterBodyInput& b : in.bodies) {
    if (b.params.kind != gfx::WaterKind::Ocean) continue;
    const gfx::WaterWaves waves = gfx::water_waves(b.params, in.wind_speed, in.wind_direction, in.seed);
    if (std::abs(cam.eye.y - b.position[1]) > waves.significant_height * 2 + 0.1) return cam.eye.y < b.position[1];  // 파도가 닿지 않는 높이
    return cam.eye.y < b.position[1] + (fft ? gfx::ocean_height(gfx::ocean_sea(b.params, in.wind_speed, in.wind_direction, in.seed), cam.eye.x, cam.eye.z, in.time)
                                            : gfx::water_height(waves, cam.eye.x, cam.eye.z, in.time));
  }
  return false;
}

WaterRenderer::StripMesh* WaterRenderer::strip_mesh(gpu::Device& device, const WaterBodyInput& b) {
  StripMesh& m = strips_[b.id];
  m.used = true;
  if (m.strip == b.strip && m.vertices.id) return &m;
  const gfx::WaterStrip& s = *b.strip;
  const auto& o = s.rows.front().p;  // 정점은 첫 줄 기준 (먼 곳에서도 float로 떨리지 않게)
  const int rows = int(s.rows.size()), nx = std::clamp(int(std::ceil(s.width / 0.75)), 2, std::max(8, 262144 / rows));
  std::vector<StripVertex> v;
  v.reserve(size_t(rows) * size_t(nx + 1));
  for (const gfx::WaterStripRow& r : s.rows) {
    const double end = s.closed ? 1e6 : std::min(r.along, s.length - r.along);
    for (int i = 0; i <= nx; ++i) {
      const double x = std::clamp((double(i) / nx - 0.5) * s.width, -r.left, r.reach);
      v.push_back({{float(r.p[0] - o[0] + r.right[0] * x), float(r.p[1] - o[1]), float(r.p[2] - o[2] + r.right[1] * x)},
                   {float(x), float(-r.along), float(std::min(end, s.width / 2 - std::abs(x)))},
                   {float(-r.flow[0]), float(-r.flow[1]), float(-r.flow[2])}});
    }
  }
  std::vector<uint32_t> idx;
  idx.reserve(size_t(rows - 1) * size_t(nx) * 8);
  m.chunks.clear();
  for (int r0 = 0; r0 + 1 < rows; r0 += kChunkRows) {
    const int r1 = std::min(r0 + kChunkRows, rows - 1);
    Chunk c;
    for (size_t k = 0; k < 3; ++k) c.center[k] = 0.5 * (s.rows[size_t(r0)].p[k] + s.rows[size_t(r1)].p[k]);
    for (int r = r0; r <= r1; ++r) {
      const auto& p = s.rows[size_t(r)].p;
      c.radius = std::max(c.radius, std::hypot(p[0] - c.center[0], p[1] - c.center[1], p[2] - c.center[2]));
    }
    c.radius += s.width / 2 + 2;  // 폭과 파도
    m.chunks.push_back(c);
  }
  // 같은 LOD의 토막끼리 이어 둔다 (이어진 토막은 한 번에 그린다)
  for (int l = 0; l < kStripLods; ++l)
    for (size_t k = 0; k < m.chunks.size(); ++k) {
      m.chunks[k].first[l] = uint32_t(idx.size());
      m.chunks[k].count[l] =
          uint32_t(gfx::water_strip_indices(int(k) * kChunkRows, std::min(int(k + 1) * kChunkRows, rows - 1), nx, 1 << l, idx));
    }
  if (m.vertices.id) device.destroy_buffer(m.vertices);
  if (m.indices.id) device.destroy_buffer(m.indices);
  m.vertices = device.create_buffer({v.size() * sizeof(StripVertex), gpu::BufferUsage::Vertex},
                                    gpu::as_bytes(std::span<const StripVertex>(v)));
  m.indices = device.create_buffer({idx.size() * sizeof(uint32_t), gpu::BufferUsage::Index},
                                   gpu::as_bytes(std::span<const uint32_t>(idx)));
  m.strip = b.strip;
  m.spacing = std::max(s.width / nx, s.length / (rows - 1));
  return m.vertices.id && m.indices.id ? &m : nullptr;
}

void WaterRenderer::rt_instances(const WaterFrameInput& in, const Camera& cam, std::vector<gfx::RtInstance>& out) {
  for (auto& [id, r] : rt_) r.used = false;
  int count = 0;
  for (const WaterBodyInput& b : in.bodies) {
    if (count++ >= kMaxWaterBodies) break;
    const gfx::WaterParams& p = b.params;
    const bool ocean = p.kind == gfx::WaterKind::Ocean;
    RtBody& r = rt_[b.id];
    r.used = true;
    // 물결 기울기는 16단계로 (바람이 조금 바뀔 때마다 BVH를 다시 짓지 않게)
    const double slope = gfx::water_slope(gfx::water_waves(p, in.wind_speed, in.wind_direction, in.seed));
    const std::array<float, 8> look{float(p.color[0]), float(p.color[1]), float(p.color[2]), float(p.clarity), float(p.roughness),
                                    float(std::min(1.0, std::ceil(slope * 16) / 16)), float(int(p.kind)), 0};
    if (!r.mesh || r.look != look || r.strip != b.strip) {
      gfx::RtTriangle t;
      t.albedo = gfx::rt_pack_color(look[0], look[1], look[2]);
      t.material = gfx::rt_pack_material(look[4], 0) | (uint32_t(std::lround(look[5] * 255)) << 16);
      t.water = look[3];
      std::vector<gfx::RtTriangle> tris;
      auto quad = [&](std::array<float, 3> a, std::array<float, 3> c, std::array<float, 3> d, std::array<float, 3> e) {
        t.v[0] = a, t.v[1] = c, t.v[2] = d;  // 위에서 보아 반시계 (a 왼쪽 뒤, c 왼쪽 앞, d 오른쪽 앞, e 오른쪽 뒤)
        tris.push_back(t);
        t.v[1] = d, t.v[2] = e;
        tris.push_back(t);
      };
      if (ocean) {
        // 카메라 둘레 네모 고리: 가까운 세모는 작게 (큰 세모의 float 오차를 줄인다)
        float inner = 0;
        for (float o : {32.0f, 256.0f, 2048.0f, 20000.0f}) {
          const float q[4] = {-o, -inner, inner, o};
          for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) {
              if (q[i] == q[i + 1] || q[j] == q[j + 1] || (inner > 0 && i == 1 && j == 1)) continue;
              quad({q[i], 0, q[j]}, {q[i], 0, q[j + 1]}, {q[i + 1], 0, q[j + 1]}, {q[i + 1], 0, q[j]});
            }
          inner = o;
        }
      } else if (b.strip) {
        const gfx::WaterStrip& s = *b.strip;
        const auto& o = s.rows.front().p;
        auto at = [&](size_t i, double side) {
          const gfx::WaterStripRow& w = s.rows[i];
          const double x = side < 0 ? -w.left : w.reach;
          return std::array<float, 3>{float(w.p[0] - o[0] + w.right[0] * x), float(w.p[1] - o[1]), float(w.p[2] - o[2] + w.right[1] * x)};
        };
        for (size_t i = 0; i + 1 < s.rows.size(); ++i) quad(at(i + 1, -1), at(i, -1), at(i, 1), at(i + 1, 1));
      } else {
        quad({-0.5f, 0, -0.5f}, {-0.5f, 0, 0.5f}, {0.5f, 0, 0.5f}, {0.5f, 0, -0.5f});
      }
      r.mesh = gfx::build_rt_mesh(tris);
      r.look = look;
      r.strip = b.strip;
    }
    gfx::RtInstance inst;
    inst.mesh = r.mesh;
    if (ocean) {
      inst.m[7] = float(b.position[1] - cam.eye.y);
    } else if (b.strip) {
      const auto& o = b.strip->rows.front().p;
      inst.m[3] = float(o[0] + b.strip_origin[0] - cam.eye.x);
      inst.m[7] = float(o[1] + b.strip_origin[1] - cam.eye.y);
      inst.m[11] = float(o[2] + b.strip_origin[2] - cam.eye.z);
    } else {
      const double eye[3] = {cam.eye.x, cam.eye.y, cam.eye.z};
      for (size_t k = 0; k < 3; ++k) {
        inst.m[k * 4] = float(b.axis_x[k]);
        inst.m[k * 4 + 1] = float(b.axis_y[k]);
        inst.m[k * 4 + 2] = float(b.axis_z[k]);
        inst.m[k * 4 + 3] = float(b.position[k] - eye[k]);
      }
    }
    out.push_back(std::move(inst));
  }
  std::erase_if(rt_, [](const auto& e) { return !e.second.used; });
}

WaterStats WaterRenderer::draw(gpu::Device& device, gpu::TextureHandle color, gpu::TextureHandle depth,
                               gpu::TextureHandle scene_copy, gpu::TextureHandle env, uint32_t w, uint32_t h,
                               const Camera& cam, const Mat4& view_proj, const WaterFrameInput& in, const WaterLook& look) {
  WaterStats st;
  for (auto& [id, m] : strips_) m.used = false;
  if (!surface_.id || in.bodies.empty()) return st;
  WaterFrameBlock fb{};
  fb.view_proj = view_proj;
  fb.sun_dir = {look.sun_dir.x, look.sun_dir.y, look.sun_dir.z, float(std::clamp(look.ssr_steps, 0, 48))};
  fb.sun_color = {look.sun_color.x, look.sun_color.y, look.sun_color.z, float(std::fmod(in.time, 3600.0))};
  fb.env = {look.env.x, look.env.y, look.env.z, float(std::clamp(look.rain, 0.0, 1.0))};
  fb.eye = {fold(cam.eye.x), fold(cam.eye.z), float(cam.eye.y), float(in.wind_speed)};
  if (look.light) {
    const FrameLightBlock& l = *look.light;
    fb.shadow = vec4_of(l.info);
    if (l.sky[3] < 0.5f) fb.shadow.y = 0;  // 그림자 단계를 가로등 같은 방향 광원이 쓰고 있다
    fb.splits = vec4_of(l.splits);
    fb.texel = vec4_of(l.texel);
    std::copy(std::begin(l.cascades), std::end(l.cascades), std::begin(fb.cascades));
    fb.cloud0 = vec4_of(l.cloud0);
    fb.cloud1 = vec4_of(l.cloud1);
    fb.rain0 = vec4_of(l.rain0);
    fb.rain1 = vec4_of(l.rain1);
  }
  // FFT 바다: 옮김·기울기 지도를 이번 시각으로 (못 만들면 Gerstner 파도 그대로)
  bool fft = false;
  if (look.fft > 0)
    for (const WaterBodyInput& b : in.bodies)
      if (b.params.kind == gfx::WaterKind::Ocean) {
        const int n = look.fft >= 128 ? 128 : 64;
        fft = ocean_maps(device, gfx::ocean_sea(b.params, in.wind_speed, in.wind_direction, in.seed), n, in.time);
        if (!fft) break;
        const gfx::OceanSea sea = gfx::ocean_sea(b.params, in.wind_speed, in.wind_direction, in.seed);
        const double fold = sea.chop * std::sqrt(fft_variance_[0] + fft_variance_[1] + fft_variance_[2]);
        fb.sea = {float(n), float(fold), float(gfx::whitecap_level(in.wind_speed)), 0};
        // 조각마다 눈 자리(되풀이 길이로 접음), 1/한 변, 격자·화소가 이보다 성기면 빼는 파장 (m)
        constexpr double kFade[gfx::kOceanCascades] = {40, 7, 1.2};
        for (size_t c = 0; c < size_t(gfx::kOceanCascades); ++c) {
          const double l = gfx::kOceanSize[c];
          fb.sea_tile[c] = {float(cam.eye.x - l * std::floor(cam.eye.x / l)), float(cam.eye.z - l * std::floor(cam.eye.z / l)), float(1 / l), float(kFade[c])};
        }
        fb.sea_slope = {float(fft_variance_[0]), float(fft_variance_[1]), float(fft_variance_[2]), 0};
        break;
      }
  if (look.ripples > 0) st.ripples = ripple_map(device, in, cam.eye, look.ripples >= 256 ? 256 : 128);
  if (st.ripples) {
    const double cell = ripple_cell_size(ripple_n_);
    fb.ripple = {float(double(ripple_cell_[0]) * cell - cam.eye.x), float(double(ripple_cell_[1]) * cell - cam.eye.z), float(1 / (cell * ripple_n_)), float(ripple_n_)};
  }
  gfx::Culler culler;
  culler.begin(cam, h ? float(w) / float(h) : 1.0f, false);
  const int rings = std::clamp(look.rings, 16, 512);
  std::vector<gpu::Draw> draws;
  const WaterBodyInput* ocean = nullptr;
  int ocean_slot = -1;
  int slots = 0;
  for (const WaterBodyInput& b : in.bodies) {
    if (slots >= kMaxWaterBodies) break;
    const int slot = slots;
    const gfx::WaterWaves waves = gfx::water_waves(b.params, in.wind_speed, in.wind_direction, in.seed);
    for (int i = 0; i < gfx::kWaterWaves; ++i) {
      const gfx::WaterWave& wv = waves.w[size_t(i)];
      const size_t k = size_t(slot * gfx::kWaterWaves + i) * 2;
      fb.waves[k] = {float(wv.dir_x), float(wv.dir_z), float(wv.k), float(wv.amp)};
      fb.waves[k + 1] = {float(wv.q), float(gfx::water_phase(wv, cam.eye.x, cam.eye.z, in.time)), 0, 0};
    }
    BodyBlock bb{};
    const gfx::WaterParams& p = b.params;
    bb.color = {float(p.color[0]), float(p.color[1]), float(p.color[2]), float(p.clarity)};
    bb.look = {float(p.roughness), float(p.foam), float(p.flow_speed), 2.0f};
    gpu::Draw d;
    d.pipeline = surface_;
    d.uniforms = uniforms_;
    d.uniform_offset = uint32_t(slot) * gpu::kUniformAlign;
    d.texture = scene_copy;
    d.more[0] = env;
    d.more[1] = look.shadow;
    d.more[2] = look.clouds;
    d.more[3] = look.rain_cover;
    d.more[4] = fft ? fft_move_ : env;  // 바다만 읽는다
    d.more[5] = fft ? fft_slope_ : env;
    d.more[6] = st.ripples ? ripple_map_ : env;
    d.frame_uniforms = frame_;
    const double wa = in.wind_direction * 3.14159265358979 / 180.0;
    if (p.kind == gfx::WaterKind::Ocean) {
      ocean = &b;
      ocean_slot = int(draws.size());
      const double above = std::max(0.0, std::abs(cam.eye.y - b.position[1]));
      const double r0 = std::max(0.2, above * 0.012);
      const int segs = rings + rings / 2;
      const double far = std::max(20000.0, above * 40.0);
      bb.grid = {0, float(rings), float(segs), float(slot)};
      bb.ring = {float(r0), float(ring_growth(r0, rings, far)), float(far), float(b.position[1] - cam.eye.y)};
      // 잔물결은 바람을 따라 흐른다
      const double drift = 0.2 + 0.05 * in.wind_speed;
      bb.flow = {0, 0, fold(cam.eye.x - std::sin(wa) * drift * in.time), fold(cam.eye.z - std::cos(wa) * drift * in.time)};
      d.count = uint32_t(rings * segs * 6);
    } else if (b.strip) {
      const StripMesh* m = strip_mesh(device, b);
      if (!m) continue;
      const auto& o = b.strip->rows.front().p;
      bb.model = Mat4::identity();
      bb.model.m[12] = float(o[0] + b.strip_origin[0] - cam.eye.x);
      bb.model.m[13] = float(o[1] + b.strip_origin[1] - cam.eye.y);
      bb.model.m[14] = float(o[2] + b.strip_origin[2] - cam.eye.z);
      bb.grid = {float(int(p.kind)), 0, 0, float(slot)};
      bb.ring = {float(m->spacing), 0, 0, 0};
      bb.look.w = float(std::min(2.0, b.strip->width * 0.2));
      bb.flow = {float(b.strip->width), float(b.strip->length), 0, fold(p.flow_speed * in.time)};
      device.write_buffer(uniforms_, uint64_t(slot) * gpu::kUniformAlign, gpu::as_bytes(bb));
      ++slots;
      ++st.bodies;
      d.pipeline = strip_;
      d.vertices = m->vertices;
      d.indices = m->indices;
      for (const Chunk& c : m->chunks) {
        const std::array<double, 3> at{c.center[0] + b.strip_origin[0], c.center[1] + b.strip_origin[1], c.center[2] + b.strip_origin[2]};
        if (!culler.frustum_visible({at[0], at[1], at[2]}, c.radius)) continue;
        // LOD: 격자 간격이 거리의 1.2%를 넘지 않는 데까지 성기게
        const double near = std::hypot(at[0] - cam.eye.x, at[1] - cam.eye.y, at[2] - cam.eye.z) - c.radius;
        const int lod = near > 0 ? std::clamp(int(std::floor(std::log2(std::max(1.0, near * 0.012 / m->spacing)))), 0, kStripLods - 1) : 0;
        ++st.strip_lods[size_t(lod)];
        st.vertices += c.count[lod];
        // 이어진 토막은 한 번에 그린다
        if (!draws.empty() && draws.back().indices.id == d.indices.id && draws.back().first_index + draws.back().count == c.first[lod]) {
          draws.back().count += c.count[lod];
        } else {
          d.first_index = c.first[lod];
          d.count = c.count[lod];
          draws.push_back(d);
        }
      }
      continue;
    } else {
      const double sx = len3(b.axis_x), sz = len3(b.axis_z);
      if (sx < 1e-3 || sz < 1e-3) continue;
      const int nx = std::clamp(int(std::ceil(sx / 0.75)), 2, rings), nz = std::clamp(int(std::ceil(sz / 0.75)), 2, rings);
      const Vec3 o{float(b.position[0] - cam.eye.x), float(b.position[1] - cam.eye.y), float(b.position[2] - cam.eye.z)};
      Mat4 m = Mat4::identity();
      for (int r = 0; r < 3; ++r) {
        m.m[size_t(0 * 4 + r)] = float(b.axis_x[size_t(r)]);
        m.m[size_t(1 * 4 + r)] = float(b.axis_y[size_t(r)]);
        m.m[size_t(2 * 4 + r)] = float(b.axis_z[size_t(r)]);
      }
      m.m[12] = o.x;
      m.m[13] = o.y;
      m.m[14] = o.z;
      bb.model = m;
      bb.grid = {float(int(p.kind)), float(nx), float(nz), float(slot)};
      // 판 무늬 좌표: 로컬 m. 흐름은 로컬 -Z 쪽이라 무늬가 −Z로 흐르게 +Z로 민다. 고인 물은 바람 쪽으로 천천히
      const double drift = p.flow_speed > 0 ? p.flow_speed : 0.15 + 0.03 * in.wind_speed;
      bb.flow = {float(sx), float(sz), p.flow_speed > 0 ? 0.0f : fold(-std::sin(wa) * drift * in.time),
                 fold(p.flow_speed > 0 ? drift * in.time : -std::cos(wa) * drift * in.time)};
      d.count = uint32_t(nx * nz * 6);
    }
    device.write_buffer(uniforms_, uint64_t(slot) * gpu::kUniformAlign, gpu::as_bytes(bb));
    draws.push_back(d);
    st.vertices += d.count;
    ++slots;
    ++st.bodies;
  }
  std::erase_if(strips_, [&](auto& e) {
    if (e.second.used) return false;
    if (e.second.vertices.id) device.destroy_buffer(e.second.vertices);
    if (e.second.indices.id) device.destroy_buffer(e.second.indices);
    return true;
  });
  if (draws.empty()) return st;
  // 카메라가 바다 밑인지 (파도 포함)
  double cam_depth = 0;
  if (ocean) {
    const gfx::WaterWaves waves = gfx::water_waves(ocean->params, in.wind_speed, in.wind_direction, in.seed);
    const double still = ocean->position[1] - cam.eye.y;
    if (std::abs(still) > waves.significant_height * 2 + 0.1) cam_depth = still;  // 파도가 닿지 않는 높이면 풀지 않는다
    else
      cam_depth = still + (fft ? gfx::ocean_height(gfx::ocean_sea(ocean->params, in.wind_speed, in.wind_direction, in.seed), cam.eye.x, cam.eye.z, in.time)
                               : gfx::water_height(waves, cam.eye.x, cam.eye.z, in.time));
    st.underwater = cam_depth > 0;
  }
  fb.screen = {float(w), float(h), st.underwater ? 1.0f : 0.0f, float(std::max(0.0, cam_depth))};
  device.write_buffer(frame_, 0, gpu::as_bytes(fb));
  if (st.underwater && look.underwater && under_.id) {
    gpu::Draw d = draws[size_t(ocean_slot)];
    d.pipeline = under_;
    d.count = 3;
    gpu::PassDesc pass;
    pass.color = color;
    pass.load = true;
    pass.label = "prism.render/underwater";
    device.render(pass, std::span<const gpu::Draw>(&d, 1));
  }
  gpu::PassDesc pass;
  pass.color = color;
  pass.depth = depth;
  pass.load = true;
  pass.load_depth = true;
  pass.label = "prism.render/water";
  device.render(pass, draws);
  return st;
}

}  // namespace prism::scene
