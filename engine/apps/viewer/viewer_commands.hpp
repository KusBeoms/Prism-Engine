// 뷰어 명령: 창(네이티브)과 캔버스(웹) 뷰어가 같은 C++ 명령을 커널에 등록한다.
// TS 에디터와 MCP는 prism_command_call로 이 명령을 부른다(웹은 WASM 내보내기, 다리는 editor/native-bridge.ts).
// 읽기만 하는 명령은 스키마에 "x-readonly": true를 단다(TS 쪽이 readonly로 등록한다).
#pragma once

#include <cstdint>
#include <string>

#include "city_renderer.hpp"
#include "prism/kernel/kernel.hpp"
#include "prism/ui/view_camera.hpp"

namespace prism::viewer {

class EditorView;

struct ViewerState {
  ui::ViewCamera orbit;  // 3D 뷰 카메라 (에디터 뷰와 같은 것)
  scene::CityRenderer* city = nullptr;
  uint32_t width = 0, height = 0;  // 마지막으로 그린 크기(픽셀)
  uint64_t frames = 0;
  std::string adapter;
  std::string backend;
  bool hardware_rays = false;  // 장치가 하드웨어 광선 추적을 받는가
  const EditorView* view = nullptr;  // 에디터 화면 (글꼴 상태를 묻는다). 없으면 글꼴 칸이 빈다
};

// viewer.camera.get, viewer.camera.set, viewer.camera.reset, viewer.stats
void register_commands(Kernel& kernel, ViewerState& state);

}  // namespace prism::viewer
