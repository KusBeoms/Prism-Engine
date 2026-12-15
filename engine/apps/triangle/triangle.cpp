#include "triangle.hpp"

#include "image.hpp"
#include "prism/shaders/prism_shaders.hpp"

namespace prism::triangle {

gpu::TextureHandle draw(gpu::Device& device) {
  gpu::TextureHandle target = device.create_texture({kWidth, kHeight, gpu::Format::RGBA8Unorm});
  if (target.id == 0) return {};
  gpu::PipelineDesc pd;
  pd.shader = &shaders::triangle;
  gpu::PipelineHandle pipeline = device.create_pipeline(pd);
  if (pipeline.id == 0) return {};
  gpu::PassDesc pass;
  pass.color = target;
  gpu::Draw draw;
  draw.pipeline = pipeline;
  draw.count = 3;
  device.render(pass, std::span(&draw, 1));
  return target;
}

std::string check(std::span<const uint8_t> rgba, uint32_t width, uint32_t height) {
  if (rgba.size() != size_t(width) * height * 4) return "픽셀 수가 맞지 않음";
  for (auto [x, y] : {std::array<uint32_t, 2>{2, 2}, {width - 3, 2}, {2, height - 3}, {width - 3, height - 3}}) {
    auto c = image::at(rgba, width, x, y);
    if (c[0] > 8 || c[1] > 8 || c[2] > 8) return image::describe("모서리가 검정이 아님", c);
  }
  auto center = image::at(rgba, width, width / 2, height / 2);
  if (int(center[0]) + center[1] + center[2] < 120) return image::describe("가운데가 칠해지지 않음", center);
  // 꼭짓점 (0,0.8) 빨강, (-0.8,-0.8) 초록, (0.8,-0.8) 파랑. 안쪽으로 조금 들어간 점을 본다.
  struct Probe { float x, y; int channel; const char* name; };
  for (Probe p : {Probe{0.0f, 0.70f, 0, "위 꼭짓점이 빨강이 아님"}, Probe{-0.70f, -0.75f, 1, "왼쪽 아래가 초록이 아님"},
                  Probe{0.70f, -0.75f, 2, "오른쪽 아래가 파랑이 아님"}}) {
    auto [x, y] = image::to_pixel(p.x, p.y, width, height);
    auto c = image::at(rgba, width, x, y);
    int v = c[size_t(p.channel)];
    int o1 = c[size_t((p.channel + 1) % 3)], o2 = c[size_t((p.channel + 2) % 3)];
    if (v < 128 || v <= o1 * 2 || v <= o2 * 2) return image::describe(p.name, c);
  }
  return {};
}

}  // namespace prism::triangle
