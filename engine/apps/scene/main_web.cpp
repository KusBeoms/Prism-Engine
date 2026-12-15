// 웹 판 장면 검사: 브라우저 WebGPU로 같은 장면을 그리고 같은 검사를 한다.
// 결과는 JS가 prism_check_result()로 읽는다(JSON). 그림은 MEMFS의 /out.png에 쓴다.
#include <emscripten/emscripten.h>

#include <cstdio>
#include <memory>
#include <string>

#include "image.hpp"
#include "prism/kernel/commands.hpp"
#include "scene.hpp"

namespace {

std::unique_ptr<prism::gpu::Device> g_device;
prism::scene::Targets g_targets;
uint32_t g_validation_errors = 0;
std::string g_adapter;
std::string g_result;  // 비어 있으면 아직 안 끝남

void finish(const std::string& why) {
  std::string reason = why;
  if (reason.empty() && g_validation_errors > 0)
    reason = "WebGPU 검증 오류 " + std::to_string(g_validation_errors) + "개";
  g_result = std::string("{\"ok\":") + (reason.empty() ? "true" : "false") + ",\"why\":" + prism::json_quote(reason) +
             ",\"adapter\":" + prism::json_quote(g_adapter) +
             ",\"validation_errors\":" + std::to_string(g_validation_errors) + "}";
  std::printf("결과: %s\n", g_result.c_str());
}

void check_tonemap(size_t k) {
  if (k >= g_targets.pbr.tonemap.size()) {
    finish({});
    return;
  }
  if (!g_targets.pbr.tonemap[k].id) {
    finish("톤매핑 그리기 실패");
    return;
  }
  g_device->read_texture(g_targets.pbr.tonemap[k], [k](bool ok, std::span<const uint8_t> rgba) {
    const std::string why = ok ? prism::scene::check_tonemap(k, rgba) : "톤매핑 픽셀 읽기 실패";
    if (!why.empty()) {
      finish(why);
      return;
    }
    check_tonemap(k + 1);
  });
}

void check_furnace() {
  if (!g_targets.pbr.furnace.id) {
    finish("흰 노 그리기 실패: " + g_device->last_error());
    return;
  }
  g_device->read_texture(g_targets.pbr.furnace, [](bool ok, std::span<const uint8_t> rgba) {
    if (!ok) {
      finish("흰 노 픽셀 읽기 실패");
      return;
    }
    prism::image::write_png("/furnace.png", rgba, prism::scene::kFurnaceWidth, prism::scene::kFurnaceHeight);
    const std::string why = prism::scene::check_furnace(rgba);
    if (!why.empty()) {
      finish(why);
      return;
    }
    check_tonemap(0);
  });
}

void check_city() {
  g_device->read_texture(g_targets.city, [](bool ok, std::span<const uint8_t> rgba) {
    if (!ok) {
      finish("도시 픽셀 읽기 실패");
      return;
    }
    prism::image::write_png("/city.png", rgba, prism::scene::kWidth, prism::scene::kHeight);
    const std::string why = prism::scene::check_city(rgba);
    if (!why.empty()) {
      finish(why);
      return;
    }
    check_furnace();
  });
}

void check_ground() {
  g_device->read_texture(g_targets.ground, [](bool ok, std::span<const uint8_t> rgba) {
    if (!ok) {
      finish("시험장 픽셀 읽기 실패");
      return;
    }
    prism::image::write_png("/ground.png", rgba, prism::scene::kWidth, prism::scene::kHeight);
    std::string why = prism::scene::check_ground(rgba);
    if (!why.empty()) {
      finish(why);
      return;
    }
    check_city();
  });
}

void check_probe() {
  g_device->read_texture(g_targets.probe, [](bool ok, std::span<const uint8_t> rgba) {
    std::string why = ok ? prism::scene::check_probe(rgba) : "감김 검사 픽셀 읽기 실패";
    if (!why.empty()) {
      finish(why);
      return;
    }
    check_ground();
  });
}

}  // namespace

extern "C" EMSCRIPTEN_KEEPALIVE const char* prism_check_result() { return g_result.c_str(); }

int main() {
  using namespace prism;
  gpu::create_webgpu_device({.validation = true, .validation_error_sink = &g_validation_errors},
                            [](std::unique_ptr<gpu::Device> device, std::string error) {
    if (!device) {
      finish("WebGPU 장치를 만들지 못함: " + error);
      return;
    }
    g_device = std::move(device);
    g_adapter = g_device->info().adapter;
    std::printf("장치: %s (%s)\n", g_adapter.c_str(), g_device->info().driver.c_str());
    g_targets = scene::draw(*g_device);
    if (!g_targets.main.id || !g_targets.probe.id || !g_targets.ground.id || !g_targets.city.id) {
      finish("그리기 실패: " + g_device->last_error());
      return;
    }
    g_device->read_texture(g_targets.main, [](bool ok, std::span<const uint8_t> rgba) {
      if (!ok) {
        finish("픽셀 읽기 실패");
        return;
      }
      image::write_png("/out.png", rgba, scene::kWidth, scene::kHeight);
      std::string why = scene::check_main(rgba);
      if (!why.empty()) {
        finish(why);
        return;
      }
      check_probe();
    });
  });
  return 0;  // 런타임은 살아 있고 콜백이 이어서 돈다
}
