// 웹 판 UI 그리개 검사: 브라우저 WebGPU로 같은 장면을 그리고 같은 검사를 한다.
// 결과는 JS가 prism_check_result()로 읽는다(JSON). 그림은 MEMFS의 /out.png에 쓴다.
#include <emscripten/emscripten.h>

#include <cstdio>
#include <memory>
#include <string>

#include "prism/kernel/commands.hpp"
#include "image.hpp"
#include "ui_check.hpp"

namespace {

std::unique_ptr<prism::gpu::Device> g_device;
uint32_t g_validation_errors = 0;
std::string g_result;  // 비어 있으면 아직 안 끝남

void finish(bool ok, const std::string& why, const std::string& adapter) {
  g_result = std::string("{\"ok\":") + (ok ? "true" : "false") + ",\"why\":" + prism::json_quote(why) +
             ",\"adapter\":" + prism::json_quote(adapter) +
             ",\"validation_errors\":" + std::to_string(g_validation_errors) + "}";
  std::printf("결과: %s\n", g_result.c_str());
}

}  // namespace

extern "C" EMSCRIPTEN_KEEPALIVE const char* prism_check_result() { return g_result.c_str(); }

int main() {
  using namespace prism;
  gpu::create_webgpu_device({.validation = true, .validation_error_sink = &g_validation_errors},
                            [](std::unique_ptr<gpu::Device> device, std::string error) {
    if (!device) {
      finish(false, "WebGPU 장치를 만들지 못함: " + error, "");
      return;
    }
    g_device = std::move(device);
    std::string adapter = g_device->info().adapter;
    std::printf("장치: %s (%s)\n", adapter.c_str(), g_device->info().driver.c_str());
    std::string why_draw;
    gpu::TextureHandle target = ui_check::draw(*g_device, &why_draw);
    if (target.id == 0) {
      finish(false, "그리기 실패: " + why_draw, adapter);
      return;
    }
    g_device->read_texture(target, [adapter](bool ok, std::span<const uint8_t> rgba) {
      if (!ok) {
        finish(false, "픽셀 읽기 실패", adapter);
        return;
      }
      image::write_png("/out.png", rgba, ui_check::kWidth, ui_check::kHeight);
      std::string why = ui_check::check(rgba, ui_check::kWidth, ui_check::kHeight);
      if (why.empty() && g_validation_errors > 0) why = "WebGPU 검증 오류 " + std::to_string(g_validation_errors) + "개";
      finish(why.empty(), why, adapter);
    });
  });
  return 0;  // 런타임은 살아 있고 콜백이 이어서 돈다
}
