#include "particles.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "prism/shaders/prism_shaders.hpp"

namespace prism::scene {
namespace {

// shaders/particles.wgsl의 Draw와 같은 배치
struct DrawBlock {
  Mat4 view_proj;
  Vec4 anchor, right, up, c0, c1, sun_dir, sun_color, ambient, misc, cloud0, cloud1;
};
static_assert(sizeof(DrawBlock) == 240 && sizeof(DrawBlock) <= gpu::kUniformAlign);
constexpr uint32_t kSimSlot = 2 * gpu::kUniformAlign;  // 시뮬레이션 칸 하나
static_assert(sizeof(gfx::ParticleSimBlock) <= kSimSlot);

constexpr double kReanchor = 1000;  // 방출기가 닻에서 이보다 멀어지면 풀을 비우고 닻을 옮긴다 (m)
constexpr uint32_t kGroup = 64;
constexpr size_t kMaxSmoke = 32;       // 그림자를 드리우는 연기 방출기 (가까운 것부터)
constexpr double kSmokeRange = 300;    // 이보다 먼 연기는 그림자를 만들지 않는다 (m)

// shaders/smoke_shadow.wgsl의 Smoke와 같은 배치
struct SmokeBlock {
  Vec4 anchor, map, off, look;
};

Vec4 f4(const std::array<double, 4>& v) { return {float(v[0]), float(v[1]), float(v[2]), float(v[3])}; }

}  // namespace

bool ParticleRenderer::init(gpu::Device& device, std::string* error) {
  tex_dummy_ = device.create_texture({1, 1, gpu::Format::RGBA8Unorm});
  frame_dummy_ = device.create_buffer({256, gpu::BufferUsage::Uniform});
  if (!tex_dummy_.id || !frame_dummy_.id) {
    if (error) *error = "입자: 빈 텍스처·버퍼를 만들지 못함";
    return false;
  }
  smoke_uniforms_ = device.create_buffer({(kMaxSmoke + 1) * gpu::kUniformAlign, gpu::BufferUsage::Uniform});
  return smoke_uniforms_.id && set_shader(device, "particles", shaders::particles, error) &&
         set_shader(device, "smoke_shadow", shaders::smoke_shadow, error);
}

bool ParticleRenderer::set_shader(gpu::Device& device, const std::string& name, const gpu::ShaderBlob& shader, std::string* error) {
  if (name == "smoke_shadow") {
    gpu::PipelineDesc pd;
    pd.shader = &shader;
    pd.color_format = gpu::Format::RGBA16Float;
    pd.uniform_size = sizeof(SmokeBlock);
    pd.texture = true;
    pd.frame_uniform_size = 16;
    pd.storage = true;
    pd.depth_write = false;
    pd.blend_mode = gpu::Blend::Add;
    const gpu::PipelineHandle draw = device.create_pipeline(pd);
    pd.vertex_entry = "vs_base";
    pd.fragment_entry = "fs_base";
    const gpu::PipelineHandle base = device.create_pipeline(pd);
    if (!draw.id || !base.id) {
      if (error) *error = "연기 그림자 파이프라인을 만들지 못함: " + device.last_error();
      return false;
    }
    smoke_ = draw;
    smoke_base_ = base;
    return true;
  }
  gpu::ComputePipelineDesc cd;
  cd.shader = &shader;
  cd.uniform_size = sizeof(gfx::ParticleSimBlock);
  cd.buffers = 1;
  cd.textures = 2;  // 장면(거리), 위에서 본 지도
  const gpu::PipelineHandle sim = device.create_compute_pipeline(cd);
  gpu::PipelineHandle draws[2];
  for (int k = 0; k < 2; ++k) {
    gpu::PipelineDesc pd;
    pd.shader = &shader;
    pd.color_format = gpu::Format::RGBA16Float;
    pd.depth_format = gpu::Format::Depth32Float;
    pd.depth_write = false;
    pd.uniform_size = sizeof(DrawBlock);
    pd.texture = true;
    pd.frame_uniform_size = 16;
    pd.storage = true;
    pd.blend_mode = k == 0 ? gpu::Blend::Over : gpu::Blend::Add;
    draws[k] = device.create_pipeline(pd);
  }
  if (!sim.id || !draws[0].id || !draws[1].id) {
    if (error) *error = "입자 파이프라인을 만들지 못함: " + device.last_error();
    return false;  // 앞의 파이프라인을 그대로 쓴다 (파이프라인은 장치와 함께 산다)
  }
  sim_ = sim;
  draw_alpha_ = draws[0];
  draw_add_ = draws[1];
  return true;
}

void ParticleRenderer::release_pool(gpu::Device& device, Pool& p) {
  if (p.buffer.id) device.destroy_buffer(p.buffer);
  p.buffer = {};
  p.capacity = 0;
}

bool ParticleRenderer::make_pool(gpu::Device& device, Pool& p, uint32_t capacity, const std::array<double, 3>& anchor) {
  release_pool(device, p);
  // 처음에는 모두 죽은 입자 (나이 -1)
  std::vector<gfx::GpuParticle> dead(capacity);
  for (gfx::GpuParticle& q : dead) {
    std::memset(&q, 0, sizeof q);
    q.p[3] = -1;
  }
  p.buffer = device.create_buffer({uint64_t(capacity) * sizeof(gfx::GpuParticle), gpu::BufferUsage::Storage},
                                  std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(dead.data()),
                                                           dead.size() * sizeof(gfx::GpuParticle)));
  if (!p.buffer.id) return false;
  p.capacity = capacity;
  p.anchor = anchor;
  p.cursor = 0;
  p.carry = 0;
  return true;
}

bool ParticleRenderer::ensure_uniforms(gpu::Device& device, uint32_t slots) {
  if (slots <= uniform_slots_ && uniforms_.id) return true;
  if (uniforms_.id) device.destroy_buffer(uniforms_);
  uint32_t n = std::max(8u, uniform_slots_);
  while (n < slots) n *= 2;
  uniforms_ = device.create_buffer({uint64_t(n) * gpu::kUniformAlign, gpu::BufferUsage::Uniform});
  uniform_slots_ = uniforms_.id ? n : 0;
  return uniforms_.id != 0;
}

void ParticleRenderer::simulate(gpu::Device& device, const ParticleFrameInput& in, float dt, const ParticleScene& scene) {
  ++frame_;
  stats_ = {};
  stats_.smoke_shadows = smoke_shadows_;
  drawn_.clear();
  dt = std::clamp(dt, 0.0f, 0.1f);  // 멈췄다 돌아온 큰 걸음은 자른다
  std::vector<gfx::ParticleSimBlock> blocks;
  for (const ParticleEmitterInput& e : in.emitters) {
    Pool& p = pools_[e.id];
    const uint32_t cap = uint32_t(std::clamp(e.params.max_particles, 1, gfx::kMaxParticlesPerEmitter));
    const std::array<double, 3>& pos = e.frame.position;
    const double away = std::sqrt((pos[0] - p.anchor[0]) * (pos[0] - p.anchor[0]) +
                                  (pos[1] - p.anchor[1]) * (pos[1] - p.anchor[1]) +
                                  (pos[2] - p.anchor[2]) * (pos[2] - p.anchor[2]));
    if (!p.buffer.id || p.capacity != cap || p.restart != e.restart || away > kReanchor) {
      if (!make_pool(device, p, cap, pos)) {
        pools_.erase(e.id);
        continue;
      }
      p.restart = e.restart;
    }
    p.seen = frame_;
    p.params = e.params;
    uint32_t count = e.emitting ? gfx::spawn_count(e.params.rate, dt, p.carry) : 0;
    count = std::min(cap, count + e.burst);
    const uint32_t seed = gfx::particle_hash(uint32_t(frame_) ^ gfx::particle_hash(uint32_t(e.id) ^ uint32_t(e.id >> 32)));
    blocks.push_back(gfx::particle_sim_block(e.params, e.frame, p.anchor, in.weather, in.time, dt, p.cursor, count, cap,
                                             seed, in.wind_seed));
    p.cursor = (p.cursor + count) % cap;
    drawn_.push_back(e.id);
    stats_.spawned += count;
  }
  // 이번 프레임에 없던 방출기는 버린다
  for (auto it = pools_.begin(); it != pools_.end();) {
    if (it->second.seen != frame_) {
      release_pool(device, it->second);
      it = pools_.erase(it);
    } else {
      ++it;
    }
  }
  stats_.emitters = int(drawn_.size());
  for (const auto& [id, p] : pools_) {
    stats_.capacity += p.capacity;
    stats_.bytes += uint64_t(p.capacity) * sizeof(gfx::GpuParticle);
  }
  if (drawn_.empty() || !sim_.id) return;
  if (!ensure_uniforms(device, uint32_t(drawn_.size()) * 3)) return;
  std::vector<uint8_t> staging(drawn_.size() * kSimSlot, 0);
  stats_.colliding = 0;
  for (size_t i = 0; i < blocks.size(); ++i) {
    gfx::ParticleSimBlock& b = blocks[i];
    if (b.wind2[2] > 0.5f && (scene.color.id || scene.ground)) {
      ++stats_.colliding;
      std::copy(std::begin(scene.view_proj.m), std::end(scene.view_proj.m), b.view_proj);
      const auto& a = pools_.at(drawn_[i]).anchor;
      const double off[3] = {a[0] - scene.eye.x, a[1] - scene.eye.y, a[2] - scene.eye.z};
      for (int c = 0; c < 3; ++c) b.eye[c] = float(off[c]);
      b.eye[3] = scene.color.id ? 1.0f : 0.0f;
      if (const gfx::RainCover* g = scene.ground) {
        b.ground[0] = float(g->off[0]);
        b.ground[1] = float(g->off[1]);
        b.ground[2] = float(1 / g->extent);
        b.ground[3] = float(g->floor);
        b.ground2[0] = float(g->height);
      }
    }
    std::memcpy(staging.data() + i * kSimSlot, &b, sizeof b);
  }
  device.write_buffer(uniforms_, 0, staging);
  std::vector<gpu::Dispatch> ds(drawn_.size());
  for (size_t i = 0; i < drawn_.size(); ++i) {
    const Pool& p = pools_.at(drawn_[i]);
    ds[i].pipeline = sim_;
    ds[i].x = (p.capacity + kGroup - 1) / kGroup;
    ds[i].uniforms = uniforms_;
    ds[i].uniform_offset = uint32_t(i * kSimSlot);
    ds[i].textures[0] = scene.color.id ? scene.color : tex_dummy_;
    ds[i].textures[1] = scene.ground ? scene.ground_map : tex_dummy_;
    ds[i].buffers[0] = p.buffer;
  }
  device.compute(ds, "prism.fx/particles");
}

bool ParticleRenderer::any_between(const DVec3& eye, double nearest, double farthest) const {
  return std::any_of(drawn_.begin(), drawn_.end(), [&](uint64_t id) {
    const auto it = pools_.find(id);
    if (it == pools_.end()) return false;
    const auto& a = it->second.anchor;
    const double d = std::sqrt((a[0] - eye.x) * (a[0] - eye.x) + (a[1] - eye.y) * (a[1] - eye.y) + (a[2] - eye.z) * (a[2] - eye.z));
    return d >= nearest && d < farthest;
  });
}

void ParticleRenderer::draw(gpu::Device& device, gpu::TextureHandle color, gpu::TextureHandle depth, const Camera& cam,
                            const Mat4& view_proj, const Vec4& sun_dir, const Vec4& sun_color, const Vec3& ambient,
                            gpu::TextureHandle cloud_map, const float (&cloud0)[4], const float (&cloud1)[4], double nearest, double farthest) {
  if (drawn_.empty() || !draw_alpha_.id || uniform_slots_ < drawn_.size() * 3) return;
  // 카메라 오른쪽·위 (월드)
  const Vec3 f = normalize(to_float(cam.target - cam.eye));
  const Vec3 r = normalize(cross(f, cam.up));
  const Vec3 up = cross(r, f);
  const uint32_t base = uint32_t(drawn_.size()) * 2;  // 그리기 칸은 계산 칸 뒤
  std::vector<uint8_t> staging(drawn_.size() * gpu::kUniformAlign, 0);
  std::vector<gpu::Draw> draws;
  // 더하기는 순서가 상관없고, 알파 섞기는 먼 방출기부터
  std::vector<size_t> order(drawn_.size());
  for (size_t i = 0; i < order.size(); ++i) order[i] = i;
  auto dist = [&](size_t i) {
    const auto& a = pools_.at(drawn_[i]).anchor;
    const double dx = a[0] - cam.eye.x, dy = a[1] - cam.eye.y, dz = a[2] - cam.eye.z;
    return dx * dx + dy * dy + dz * dz;
  };
  std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return dist(a) > dist(b); });
  for (size_t k = 0; k < order.size(); ++k) {
    const size_t i = order[k];
    const double away = std::sqrt(dist(i));
    const Pool& p = pools_.at(drawn_[i]);
    const gfx::ParticleParams& pp = p.params;
    DrawBlock b{};
    b.view_proj = view_proj;
    b.anchor = {float(p.anchor[0] - cam.eye.x), float(p.anchor[1] - cam.eye.y), float(p.anchor[2] - cam.eye.z),
                float(pp.spin * 3.14159265358979323846 / 180.0)};
    b.right = {r.x, r.y, r.z, float(pp.size_start)};
    b.up = {up.x, up.y, up.z, float(pp.size_end)};
    b.c0 = f4(pp.color_start);
    b.c1 = f4(pp.color_end);
    b.sun_dir = {sun_dir.x, sun_dir.y, sun_dir.z, float(std::clamp(pp.size_jitter, 0.0, 1.0))};
    b.sun_color = {sun_color.x, sun_color.y, sun_color.z, float(std::max(0.0, pp.emissive))};
    b.ambient = {ambient.x, ambient.y, ambient.z, pp.lit ? 1.0f : 0.0f};
    b.misc = {pp.blend == gfx::ParticleBlend::Add ? 1.0f : 0.0f, 0, 0, 0};
    b.cloud0 = {cloud0[0], cloud0[1], cloud_map.id ? cloud0[2] : 0.0f, cloud0[3]};
    b.cloud1 = {cloud1[0], cloud1[1], cloud1[2], cloud1[3]};
    std::memcpy(staging.data() + k * gpu::kUniformAlign, &b, sizeof b);
    gpu::Draw d;
    d.pipeline = pp.blend == gfx::ParticleBlend::Add ? draw_add_ : draw_alpha_;
    d.count = p.capacity * 6;
    d.uniforms = uniforms_;
    d.uniform_offset = uint32_t((base + k) * gpu::kUniformAlign);
    d.texture = cloud_map.id ? cloud_map : tex_dummy_;
    d.frame_uniforms = frame_dummy_;
    for (auto& s : d.storage) s = p.buffer;
    if (away >= nearest && away < farthest) draws.push_back(d);
  }
  if (draws.empty()) return;
  device.write_buffer(uniforms_, uint64_t(base) * gpu::kUniformAlign, staging);
  gpu::PassDesc pass;
  pass.color = color;
  pass.depth = depth;
  pass.load = true;
  pass.load_depth = true;
  pass.label = "prism.fx/particles";
  device.render(pass, draws);
}

gpu::TextureHandle ParticleRenderer::render_smoke_shadow(gpu::Device& device, const DVec3& eye, const std::array<double, 2>& k,
                                                         double strength, gpu::TextureHandle clouds, uint32_t clouds_size,
                                                         std::array<double, 2>& off, double& extent) {
  smoke_shadows_ = 0;
  if (!smoke_.id || !smoke_base_.id || strength <= 0) return {};
  // 빛을 받는 알파 입자 가운데 덩어리가 큰 것(연기·먼지·김)만
  struct Item {
    const Pool* pool;
    double x, y, z, reach, away;
  };
  std::array<Item, kMaxSmoke> items;
  size_t n = 0;
  for (const auto& [id, p] : pools_) {
    const gfx::ParticleParams& q = p.params;
    if (q.blend != gfx::ParticleBlend::Alpha || !q.lit || std::max(q.size_start, q.size_end) < 0.4 ||
        std::max(q.color_start[3], q.color_end[3]) < 0.1)
      continue;
    Item it{&p, p.anchor[0] - eye.x, p.anchor[1] - eye.y, p.anchor[2] - eye.z, 0, 0};
    it.away = std::sqrt(it.x * it.x + it.y * it.y + it.z * it.z);
    if (it.away > kSmokeRange) continue;
    it.reach = std::min(60.0, std::max({q.shape_size[0], q.shape_size[1], q.shape_size[2]}) + q.size_end + (q.speed + 2.5 * q.wind) * q.lifetime * 0.6);
    if (n == items.size()) {  // 꽉 차면 가장 먼 것을 갈아 끼운다
      auto far = std::max_element(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.away < b.away; });
      if (far->away > it.away) *far = it;
      continue;
    }
    items[n++] = it;
  }
  if (n == 0) return {};
  // 해 쪽으로 누른 자리들을 감싸는 네모. 한 변은 √2배씩 끊어 연기가 자라도 덜 흔들린다
  double lo[2] = {1e300, 1e300}, hi[2] = {-1e300, -1e300};
  const double stretch = std::sqrt(1 + k[0] * k[0] + k[1] * k[1]);
  for (size_t i = 0; i < n; ++i) {
    const double y = items[i].y + items[i].reach * 0.5;  // 연기는 위로 간다
    const double c[2] = {items[i].x - k[0] * y, items[i].z - k[1] * y};
    for (int a = 0; a < 2; ++a) {
      lo[a] = std::min(lo[a], c[a] - items[i].reach * stretch);
      hi[a] = std::max(hi[a], c[a] + items[i].reach * stretch);
    }
  }
  const double want = std::clamp(std::max(hi[0] - lo[0], hi[1] - lo[1]), 16.0, 600.0);
  extent = 16 * std::pow(2.0, std::ceil(std::log2(want / 16) * 2) / 2);
  off = {-(lo[0] + hi[0]) / 2, -(lo[1] + hi[1]) / 2};
  const uint32_t size = std::max(256u, clouds.id ? clouds_size : 0u);
  if (size != smoke_n_) {
    if (smoke_map_.id) device.destroy_texture(smoke_map_);
    smoke_map_ = device.create_texture({size, size, gpu::Format::RGBA16Float});
    smoke_n_ = smoke_map_.id ? size : 0;
    if (!smoke_n_) return {};
  }
  std::array<uint8_t, (kMaxSmoke + 1) * gpu::kUniformAlign> staging{};
  std::array<gpu::Draw, kMaxSmoke + 1> draws;
  for (size_t i = 0; i <= n; ++i) {
    SmokeBlock b{};
    b.map = {float(k[0]), float(k[1]), float(1 / extent), float(strength)};
    b.off = {float(off[0]), float(off[1]), clouds.id ? 1.0f : 0.0f, 0};
    gpu::Draw& d = draws[i];
    d.texture = clouds.id ? clouds : tex_dummy_;
    d.uniforms = smoke_uniforms_;
    d.uniform_offset = uint32_t(i * gpu::kUniformAlign);
    d.frame_uniforms = frame_dummy_;
    const Pool& p = *items[i ? i - 1 : 0].pool;
    for (auto& s : d.storage) s = p.buffer;
    if (i == 0) {
      d.pipeline = smoke_base_;
      d.count = 3;
    } else {
      const gfx::ParticleParams& q = p.params;
      b.anchor = {float(items[i - 1].x), float(items[i - 1].y), float(items[i - 1].z), float(std::clamp(q.size_jitter, 0.0, 1.0))};
      b.look = {float(q.size_start), float(q.size_end), float(q.color_start[3]), float(q.color_end[3])};
      d.pipeline = smoke_;
      d.count = p.capacity * 6;
    }
    std::memcpy(staging.data() + i * gpu::kUniformAlign, &b, sizeof b);
  }
  device.write_buffer(smoke_uniforms_, 0, std::span<const uint8_t>(staging.data(), (n + 1) * gpu::kUniformAlign));
  gpu::PassDesc pass;
  pass.color = smoke_map_;
  for (float& c : pass.clear) c = 0;
  pass.label = "prism.fx/smoke_shadow";
  device.render(pass, std::span<const gpu::Draw>(draws.data(), n + 1));
  smoke_shadows_ = int(n);
  return smoke_map_;
}

gpu::BufferHandle ParticleRenderer::pool_buffer(uint64_t id) const {
  auto it = pools_.find(id);
  return it == pools_.end() ? gpu::BufferHandle{} : it->second.buffer;
}

uint32_t ParticleRenderer::pool_capacity(uint64_t id) const {
  auto it = pools_.find(id);
  return it == pools_.end() ? 0 : it->second.capacity;
}

void ParticleRenderer::shutdown(gpu::Device& device) {
  for (auto& [id, p] : pools_) release_pool(device, p);
  pools_.clear();
  sim_ = draw_alpha_ = draw_add_ = {};
  if (uniforms_.id) device.destroy_buffer(uniforms_);
  if (frame_dummy_.id) device.destroy_buffer(frame_dummy_);
  if (tex_dummy_.id) device.destroy_texture(tex_dummy_);
  if (smoke_uniforms_.id) device.destroy_buffer(smoke_uniforms_);
  if (smoke_map_.id) device.destroy_texture(smoke_map_);
  smoke_uniforms_ = {};
  smoke_map_ = {};
  smoke_n_ = 0;
  uniforms_ = frame_dummy_ = {};
  tex_dummy_ = {};
  uniform_slots_ = 0;
}

}  // namespace prism::scene
