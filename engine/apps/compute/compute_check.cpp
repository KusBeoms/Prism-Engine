#include "compute_check.hpp"

#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

#include "image.hpp"
#include "prism/gfx/ocean_fft.hpp"
#include "prism/gfx/particles.hpp"
#include "prism/shaders/prism_shaders.hpp"

namespace prism::compute_check {
namespace {

constexpr uint32_t N = 8;                      // 3D 텍스처 한 변
constexpr uint32_t kSamples = N * N * N + 1;  // 칸마다 하나 + CPU 텍스처 하나

struct State {
  gpu::BufferHandle samples, args, corners;
  gpu::TextureHandle target;
  Done done;
  gpu::Device* device = nullptr;
  std::vector<uint8_t> image;
};

// 입자 계산 셰이더를 몇 걸음 돌리고 읽어 CPU 판과 견준다
void run_particles(gpu::Device& device, std::shared_ptr<State> st);
void run_ocean(gpu::Device& device, std::shared_ptr<State> st);
void run_instances(gpu::Device& device, std::shared_ptr<State> st);

// 입자 검사 (자연현상 2단계): 같은 시뮬레이션 블록으로 GPU(particles.wgsl cs_main)와 CPU(gfx::particle_step)를 돌려 견준다
constexpr uint32_t kParticles = 256;
constexpr int kParticleSteps = 6;

std::vector<gfx::ParticleSimBlock> particle_blocks() {
  gfx::ParticleParams p;
  gfx::particle_preset("sparks", p);  // 중력·땅 부딪힘·튐
  p.max_particles = int(kParticles);
  p.shape = gfx::EmitShape::Sphere;
  p.shape_size = {1, 1, 1};
  p.wind = 0.6;
  gfx::WeatherState w;
  w.wind_speed = 6;
  w.gust = 0.8;
  w.wind_direction = 70;
  gfx::EmitterFrame f;
  f.position = {1003.5, 2.0, -2001.25};
  const std::array<double, 3> anchor{1000, 0, -2000};
  std::vector<gfx::ParticleSimBlock> out;
  uint32_t cursor = 0;
  for (int k = 0; k < kParticleSteps; ++k) {
    const uint32_t count = k < 4 ? 70u : 0u;  // 넷째에 한 바퀴 돌아 앞 칸을 다시 낸다
    out.push_back(gfx::particle_sim_block(p, f, anchor, w, 12.5 + k / 30.0, 1.0f / 30.0f, cursor, count, kParticles,
                                          0x1234u + uint32_t(k), 7));
    cursor = (cursor + count) % kParticles;
  }
  return out;
}

std::vector<gfx::GpuParticle> particles_initial() {
  std::vector<gfx::GpuParticle> v(kParticles);
  for (auto& q : v) {
    std::memset(&q, 0, sizeof q);
    q.p[3] = -1;
  }
  return v;
}

}  // namespace

std::string check_particles(std::span<const gfx::GpuParticle> gpu_values) {
  if (gpu_values.size() < kParticles) return "입자 수가 모자람";
  std::vector<gfx::GpuParticle> cpu = particles_initial();
  for (const gfx::ParticleSimBlock& b : particle_blocks())
    for (uint32_t i = 0; i < kParticles; ++i) gfx::particle_step(b, i, cpu[i]);
  int alive = 0;
  for (uint32_t i = 0; i < kParticles; ++i) {
    const gfx::GpuParticle& g = gpu_values[i];
    const gfx::GpuParticle& c = cpu[i];
    if ((g.p[3] < 0) != (c.p[3] < 0))
      return "입자 " + std::to_string(i) + "의 삶이 다름 (GPU 나이 " + std::to_string(g.p[3]) + ", CPU " + std::to_string(c.p[3]) + ")";
    if (c.p[3] < 0) continue;
    ++alive;
    for (int k = 0; k < 4; ++k) {
      const float tol_p = 2e-3f + 1e-4f * std::fabs(c.p[k]);
      const float tol_v = 2e-3f + 1e-3f * std::fabs(c.v[k]);
      if (std::fabs(g.p[k] - c.p[k]) > tol_p || std::fabs(g.v[k] - c.v[k]) > tol_v)
        return "입자 " + std::to_string(i) + "의 값이 다름 (칸 " + std::to_string(k) + ": GPU 자리 " + std::to_string(g.p[k]) +
               " 속도 " + std::to_string(g.v[k]) + ", CPU 자리 " + std::to_string(c.p[k]) + " 속도 " + std::to_string(c.v[k]) + ")";
    }
  }
  if (alive < 200) return "산 입자가 너무 적음: " + std::to_string(alive);
  return {};
}

std::string check_samples(std::span<const float> v) {
  if (v.size() < size_t(kSamples) * 4) return "읽은 값 수가 모자람";
  for (uint32_t z = 0; z < N; ++z)
    for (uint32_t y = 0; y < N; ++y)
      for (uint32_t x = 0; x < N; ++x) {
        const float* s = &v[size_t(x + N * (y + N * z)) * 4];
        const float want[4] = {float(x) / (N - 1), float(y) / (N - 1), float(z) / (N - 1), 1.0f};
        for (int c = 0; c < 4; ++c)
          if (std::fabs(s[c] - want[c]) > 2e-3f)  // half float: 1/1024 남짓
            return "3D 텍스처 칸 (" + std::to_string(x) + ", " + std::to_string(y) + ", " + std::to_string(z) +
                   ")의 값이 " + std::to_string(s[c]) + " (기대 " + std::to_string(want[c]) + ")";
      }
  const float* u = &v[size_t(N * N * N) * 4];
  if (std::fabs(u[0] - 1.0f) > 1e-2f || std::fabs(u[1]) > 1e-2f)
    return "CPU가 채운 3D 텍스처의 위 판 값이 " + std::to_string(u[0]) + ", " + std::to_string(u[1]) + " (기대 1, 0)";
  return {};
}

std::string check_image(std::span<const uint8_t> rgba, uint32_t width, uint32_t height) {
  if (rgba.size() != size_t(width) * height * 4) return "픽셀 수가 맞지 않음";
  for (auto [x, y] : {std::array<uint32_t, 2>{2, 2}, {width - 3, 2}, {2, height - 3}, {width - 3, height - 3}}) {
    auto c = image::at(rgba, width, x, y);
    if (c[0] > 8 || c[1] > 8 || c[2] > 8) return image::describe("모서리가 검정이 아님", c);
  }
  auto c = image::at(rgba, width, width / 2, height / 2);
  if (c[1] < 200 || c[0] > 8 || c[2] > 8) return image::describe("가운데가 초록이 아님 (간접 그리기)", c);
  return {};
}

void run(gpu::Device& device, Done done) {
  auto st = std::make_shared<State>();
  st->done = std::move(done);
  st->device = &device;
  auto fail = [&](const std::string& why) { st->done(why + ": " + device.last_error(), {}); };
  // 3D 텍스처 둘: 계산 셰이더가 채우는 것, CPU가 채우는 것 (아래 판 검정, 위 판 빨강)
  gpu::TextureHandle filled = device.create_texture({.width = N, .height = N, .format = gpu::Format::RGBA16Float,
                                                     .depth = N, .storage = true});
  gpu::TextureHandle uploaded =
      device.create_texture({.width = 2, .height = 2, .format = gpu::Format::RGBA8Unorm, .depth = 2});
  if (!filled.id || !uploaded.id) return fail("3D 텍스처를 만들지 못함");
  std::array<uint8_t, 2 * 2 * 2 * 4> bytes{};
  for (int i = 4; i < 8; ++i) {
    bytes[size_t(i) * 4] = 255;
    bytes[size_t(i) * 4 + 3] = 255;
  }
  if (!device.write_texture(uploaded, bytes)) return fail("3D 텍스처를 채우지 못함");

  st->samples = device.create_buffer({uint64_t(kSamples) * 16, gpu::BufferUsage::Storage});
  st->args = device.create_buffer({16, gpu::BufferUsage::Storage | gpu::BufferUsage::Indirect});
  st->corners = device.create_buffer({3 * 16, gpu::BufferUsage::Storage});
  if (!st->samples.id || !st->args.id || !st->corners.id) return fail("저장 버퍼를 만들지 못함");

  gpu::ComputePipelineDesc fill_desc;
  fill_desc.shader = &shaders::compute_check;
  fill_desc.entry = "cs_fill";
  fill_desc.images = 1;
  fill_desc.image_format[0] = gpu::Format::RGBA16Float;
  fill_desc.image_3d[0] = true;
  gpu::ComputePipelineDesc read_desc;
  read_desc.shader = &shaders::compute_check;
  read_desc.entry = "cs_read";
  read_desc.textures = 2;
  read_desc.texture_3d[0] = read_desc.texture_3d[1] = true;
  read_desc.buffers = 3;
  gpu::PipelineHandle fill = device.create_compute_pipeline(fill_desc);
  gpu::PipelineHandle read = device.create_compute_pipeline(read_desc);
  if (!fill.id || !read.id) return fail("계산 파이프라인을 만들지 못함");

  gpu::Dispatch ds[2];
  ds[0].pipeline = fill;
  ds[0].x = ds[0].y = ds[0].z = N / 4;
  ds[0].images[0] = filled;
  ds[1].pipeline = read;
  ds[1].x = ds[1].y = ds[1].z = N / 4;
  ds[1].textures[0] = filled;
  ds[1].textures[1] = uploaded;
  ds[1].buffers[0] = st->samples;
  ds[1].buffers[1] = st->args;
  ds[1].buffers[2] = st->corners;
  device.compute(ds, "compute check");

  // 계산 셰이더가 적은 꼭짓점을 정점 셰이더가 읽고, 간접 그리기로 그린다
  st->target = device.create_texture({kWidth, kHeight, gpu::Format::RGBA8Unorm});
  gpu::TextureHandle dummy = device.create_texture({1, 1, gpu::Format::RGBA8Unorm});
  gpu::BufferHandle uniforms = device.create_buffer({256, gpu::BufferUsage::Uniform});
  gpu::PipelineDesc pd;
  pd.shader = &shaders::compute_draw;
  pd.uniform_size = 16;
  pd.texture = true;
  pd.frame_uniform_size = 16;
  pd.storage = true;
  gpu::PipelineHandle draw_pipeline = device.create_pipeline(pd);
  if (!st->target.id || !dummy.id || !uniforms.id || !draw_pipeline.id) return fail("그리기를 준비하지 못함");
  gpu::Draw draw;
  draw.pipeline = draw_pipeline;
  draw.uniforms = uniforms;
  draw.texture = dummy;
  draw.frame_uniforms = uniforms;
  draw.storage[0] = draw.storage[1] = draw.storage[2] = st->corners;
  draw.indirect = st->args;
  gpu::PassDesc pass;
  pass.color = st->target;
  pass.label = "compute check draw";
  device.render(pass, std::span(&draw, 1));

  gpu::Device* dev = &device;
  device.read_buffer(st->samples, 0, uint64_t(kSamples) * 16, [st, dev](bool ok, std::span<const uint8_t> raw) {
    if (!ok) {
      st->done("저장 버퍼를 읽지 못함: " + dev->last_error(), {});
      return;
    }
    std::vector<float> values(raw.size() / 4);
    std::memcpy(values.data(), raw.data(), values.size() * 4);
    std::string why = check_samples(values);
    dev->read_texture(st->target, [st, why](bool ok2, std::span<const uint8_t> rgba) {
      if (!ok2) {
        st->done("그림을 읽지 못함", {});
        return;
      }
      std::string w = why.empty() ? check_image(rgba, kWidth, kHeight) : why;
      if (!w.empty()) {
        st->done(w, rgba);
        return;
      }
      st->image.assign(rgba.begin(), rgba.end());
      run_particles(*st->device, st);
    });
  });
}

namespace {
void run_particles(gpu::Device& device, std::shared_ptr<State> st) {
  gpu::ComputePipelineDesc cd;
  cd.shader = &shaders::particles;
  cd.uniform_size = sizeof(gfx::ParticleSimBlock);
  cd.buffers = 1;
  cd.textures = 2;
  const gpu::PipelineHandle pipe = device.create_compute_pipeline(cd);
  constexpr uint32_t kSlot = 2 * gpu::kUniformAlign;
  const gpu::TextureHandle none = device.create_texture({1, 1, gpu::Format::RGBA8Unorm});  // 장면 없이 (y = 0 땅)
  // 위에서 본 지도: 어디나 깊이 1. 뒤 절반의 걸음은 y = 0 판 대신 이 지도의 땅(같은 높이)에 부딪혀 같은 답이 나와야 한다
  const uint8_t one[4] = {255, 0, 0, 255};
  const gpu::TextureHandle map = device.create_texture({1, 1, gpu::Format::RGBA8Unorm});
  const std::vector<gfx::GpuParticle> init = particles_initial();
  const gpu::BufferHandle buf = device.create_buffer(
      {uint64_t(kParticles) * sizeof(gfx::GpuParticle), gpu::BufferUsage::Storage},
      std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(init.data()), init.size() * sizeof(gfx::GpuParticle)));
  std::vector<gfx::ParticleSimBlock> blocks = particle_blocks();
  for (size_t i = blocks.size() / 2; i < blocks.size(); ++i) {
    blocks[i].wind2[1] = -1000;       // 판은 멀리 아래로
    blocks[i].ground[2] = 1 / 512.0f;
    blocks[i].ground[3] = -10;
    blocks[i].ground2[0] = 10;        // 높이 = 1 × 10 − 10 = 0
  }
  const gpu::BufferHandle uni = device.create_buffer({uint64_t(blocks.size()) * kSlot, gpu::BufferUsage::Uniform});
  if (!pipe.id || !buf.id || !uni.id || !none.id || !map.id || !device.write_texture(map, one)) {
    st->done("입자 계산을 준비하지 못함: " + device.last_error(), st->image);
    return;
  }
  std::vector<uint8_t> staging(blocks.size() * kSlot, 0);
  for (size_t i = 0; i < blocks.size(); ++i) std::memcpy(staging.data() + i * kSlot, &blocks[i], sizeof blocks[i]);
  device.write_buffer(uni, 0, staging);
  // 걸음마다 따로 부른다 (앞 걸음이 쓴 것을 다음 걸음이 읽는다)
  for (size_t i = 0; i < blocks.size(); ++i) {
    gpu::Dispatch d;
    d.pipeline = pipe;
    d.x = (kParticles + 63) / 64;
    d.uniforms = uni;
    d.uniform_offset = uint32_t(i * kSlot);
    d.buffers[0] = buf;
    d.textures[0] = none;
    d.textures[1] = map;
    device.compute(std::span(&d, 1), "compute check particles");
  }
  gpu::Device* dev = &device;
  device.read_buffer(buf, 0, uint64_t(kParticles) * sizeof(gfx::GpuParticle), [st, dev](bool ok, std::span<const uint8_t> raw) {
    if (!ok) {
      st->done("입자 버퍼를 읽지 못함: " + dev->last_error(), st->image);
      return;
    }
    std::vector<gfx::GpuParticle> v(raw.size() / sizeof(gfx::GpuParticle));
    std::memcpy(v.data(), raw.data(), v.size() * sizeof(gfx::GpuParticle));
    if (const std::string why = check_particles(v); !why.empty()) st->done(why, st->image);
    else run_ocean(*dev, st);
  });
}

// FFT 바다 검사 (자연현상 7단계): ocean_fft.wgsl이 역변환한 수면과 CPU(gfx::OceanSurface)의 수면이 격자점마다 같은가
void run_ocean(gpu::Device& device, std::shared_ptr<State> st) {
  constexpr uint32_t n = uint32_t(gfx::kOceanCpuN), kCells = 3 * n * n, kBits = 6, kSteps = 1 + 2 * kBits;
  constexpr double kTime = 1234.5;
  struct Block {
    float a[4], size[4], stage[4];
  };
  gfx::WaterParams p;
  gfx::water_preset("ocean", p);
  const gfx::OceanSea sea = gfx::ocean_sea(p, 12, 40, 5);
  std::vector<float> h0;
  gfx::ocean_spectrum(sea, int(n), h0);
  gpu::PipelineHandle pipes[2];
  for (int i = 0; i < 2; ++i) {
    gpu::ComputePipelineDesc cd;
    cd.shader = &shaders::ocean_fft;
    cd.entry = i ? "cs_butterfly" : "cs_spectrum";
    cd.uniform_size = sizeof(Block);
    cd.buffers = 2;
    cd.images = 2;
    pipes[i] = device.create_compute_pipeline(cd);
  }
  const gpu::BufferHandle src = device.create_buffer({h0.size() * 4, gpu::BufferUsage::Storage}, gpu::as_bytes(std::span<const float>(h0)));
  const gpu::BufferHandle work = device.create_buffer({uint64_t(kCells) * 32, gpu::BufferUsage::Storage});
  const gpu::BufferHandle uni = device.create_buffer({uint64_t(kSteps) * gpu::kUniformAlign, gpu::BufferUsage::Uniform});
  const gpu::TextureDesc td{.width = 4, .height = 4, .format = gpu::Format::RGBA16Float, .storage = true};
  const gpu::TextureHandle maps[2] = {device.create_texture(td), device.create_texture(td)};
  if (!pipes[0].id || !pipes[1].id || !src.id || !work.id || !uni.id || !maps[0].id || !maps[1].id) {
    st->done("FFT 바다를 준비하지 못함: " + device.last_error(), st->image);
    return;
  }
  std::vector<uint8_t> staging(size_t(kSteps) * gpu::kUniformAlign, 0);
  std::vector<gpu::Dispatch> ds(kSteps);
  for (uint32_t i = 0; i < kSteps; ++i) {
    Block b{{float(n), float(kBits), float(kTime / gfx::kOceanPeriod - std::floor(kTime / gfx::kOceanPeriod)), 1},
            {float(gfx::kOceanSize[0]), float(gfx::kOceanSize[1]), float(gfx::kOceanSize[2]), 0},
            {i > kBits ? 1.0f : 0.0f, i ? float((i - 1) % kBits) : 0.0f, 0, 0}};
    std::memcpy(staging.data() + size_t(i) * gpu::kUniformAlign, &b, sizeof b);
    ds[i].pipeline = pipes[i ? 1 : 0];
    ds[i].x = (i ? kCells / 2 : kCells) / 64;
    ds[i].uniforms = uni;
    ds[i].uniform_offset = i * gpu::kUniformAlign;
    ds[i].buffers[0] = src;
    ds[i].buffers[1] = work;
    ds[i].images[0] = maps[0];
    ds[i].images[1] = maps[1];
  }
  device.write_buffer(uni, 0, staging);
  device.compute(ds, "compute check ocean");
  gpu::Device* dev = &device;
  device.read_buffer(work, 0, uint64_t(kCells) * 32, [st, dev, sea](bool ok, std::span<const uint8_t> raw) {
    if (!ok) {
      st->done("FFT 바다 버퍼를 읽지 못함: " + dev->last_error(), st->image);
      return;
    }
    std::vector<float> v(raw.size() / 4);
    std::memcpy(v.data(), raw.data(), v.size() * 4);
    gfx::OceanSurface cpu;
    cpu.update(sea, kTime);
    double worst = 0, sum2 = 0;
    for (size_t c = 0; c < size_t(gfx::kOceanCascades); ++c)
      for (size_t i = 0; i < size_t(n) * n; ++i) {
        const std::array<double, 3> d = cpu.cell(int(c), int(i % n), int(i / n));
        const float* g = &v[(c * n * n + i) * 8];  // x 밀림, z 밀림 (배율 곱하기 전), 높이
        worst = std::max({worst, std::abs(d[0] - double(g[0])), std::abs(d[2] - double(g[1])), std::abs(d[1] - double(g[2]))});
        sum2 += d[1] * d[1];
      }
    const double rms = std::sqrt(sum2 / (n * n));
    std::string why;
    if (!(rms > 0.2)) why = "FFT 바다: 파도가 없음";
    if (!(worst < 0.01)) why = "FFT 바다: GPU와 CPU 수면이 " + std::to_string(worst) + " m 다르다";
    if (!why.empty()) st->done(why, st->image);
    else run_instances(*dev, st);
  });
}

// 인스턴스 그리기 검사: 네모 하나를 자리 버퍼의 가운데 셋(instance_offset부터 instances개)에만 그린다.
// 앞(0번)과 뒤(4번) 자리는 왼쪽 위라서, 하나라도 그려지면 거기가 검정이 아니다.
void run_instances(gpu::Device& device, std::shared_ptr<State> st) {
  constexpr uint32_t kSize = 64;
  const float corners[] = {0, 0, 1, 0, 1, 1, 0, 1};
  const uint32_t indices[] = {0, 1, 2, 0, 2, 3};
  const float places[5][8] = {{-1, 0, 1, 1, 1, 1, 0, 1},   // 왼쪽 위, 노랑 (건너뜀)
                              {0, 0, 1, 1, 1, 0, 0, 1},    // 오른쪽 위, 빨강
                              {-1, -1, 1, 1, 0, 1, 0, 1},  // 왼쪽 아래, 초록
                              {0, -1, 1, 1, 0, 0, 1, 1},   // 오른쪽 아래, 파랑
                              {-1, 0, 1, 1, 1, 1, 1, 1}};  // 왼쪽 위, 하양 (넘침)
  const gpu::BufferHandle vb = device.create_buffer({sizeof corners, gpu::BufferUsage::Vertex}, gpu::as_bytes(std::span<const float>(corners)));
  const gpu::BufferHandle ib = device.create_buffer({sizeof indices, gpu::BufferUsage::Index}, gpu::as_bytes(std::span<const uint32_t>(indices)));
  const gpu::BufferHandle at = device.create_buffer({sizeof places, gpu::BufferUsage::Vertex},
                                                    gpu::as_bytes(std::span<const float>(&places[0][0], 40)));
  gpu::PipelineDesc pd;
  pd.shader = &shaders::instance_check;
  pd.vertex.stride = 8;
  pd.vertex.attribute_count = 1;
  pd.vertex.attributes[0] = {0, gpu::VertexFormat::Float32x2, 0};
  pd.instance.stride = 32;
  pd.instance.attribute_count = 2;
  pd.instance.attributes[0] = {1, gpu::VertexFormat::Float32x4, 0};
  pd.instance.attributes[1] = {2, gpu::VertexFormat::Float32x4, 16};
  const gpu::PipelineHandle pipe = device.create_pipeline(pd);
  const gpu::TextureHandle target = device.create_texture({kSize, kSize, gpu::Format::RGBA8Unorm});
  if (!vb.id || !ib.id || !at.id || !pipe.id || !target.id) {
    st->done("인스턴스 그리기를 준비하지 못함: " + device.last_error(), st->image);
    return;
  }
  gpu::Draw d;
  d.pipeline = pipe;
  d.vertices = vb;
  d.indices = ib;
  d.count = 6;
  d.instance_data = at;
  d.instance_offset = 32;
  d.instances = 3;
  gpu::PassDesc pass;
  pass.color = target;
  pass.label = "compute check instances";
  device.render(pass, std::span(&d, 1));
  device.read_texture(target, [st](bool ok, std::span<const uint8_t> rgba) {
    std::string why;
    if (!ok || rgba.size() < size_t(kSize) * kSize * 4) why = "인스턴스 그림을 읽지 못함";
    const uint8_t want[4][3] = {{0, 0, 0}, {255, 0, 0}, {0, 255, 0}, {0, 0, 255}};
    for (uint32_t q = 0; q < 4 && why.empty(); ++q) {
      const uint8_t* px = &rgba[((q / 2 ? 48u : 16u) * kSize + (q % 2 ? 48u : 16u)) * 4];
      for (int c = 0; c < 3; ++c)
        if (px[c] != want[q][c]) why = "인스턴스 그리기: " + std::to_string(q) + "번 칸의 색이 다르다";
    }
    st->done(why, st->image);
  });
}
}  // namespace

}  // namespace prism::compute_check
