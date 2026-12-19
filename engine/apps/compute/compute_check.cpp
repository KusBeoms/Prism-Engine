#include "compute_check.hpp"

#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

#include "image.hpp"
#include "prism/shaders/prism_shaders.hpp"

namespace prism::compute_check {
namespace {

constexpr uint32_t N = 8;                      // 3D 텍스처 한 변
constexpr uint32_t kSamples = N * N * N + 1;  // 칸마다 하나 + CPU 텍스처 하나

struct State {
  gpu::BufferHandle samples, args, corners;
  gpu::TextureHandle target;
  Done done;
};

}  // namespace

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
      st->done(w, rgba);
    });
  });
}

}  // namespace prism::compute_check
