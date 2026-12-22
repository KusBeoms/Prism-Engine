// prism_mcp: Prism Engine 에디터 코어를 MCP 서버(stdio)로 띄운다.
//   prism_mcp                 화면 없는 MCP 서버 (Claude Desktop·Claude Code 등의 mcp 설정에 이 실행 파일을 넣는다)
//   prism_mcp --render        창 없이 Vulkan으로 3D 뷰를 그린다: view_* (카메라, 요소 고르기, 화면 저장)를 쓰고
//                             view_screenshot이 그림(image)을 돌려준다. GPU가 없으면 소프트웨어 Vulkan(lavapipe)으로,
//                             Vulkan 장치가 아예 없으면 화면 없이 돈다
//   prism_mcp --readonly      AI가 읽기만 한다
//   prism_mcp --approval      AI 명령을 사람이 확인한 뒤 적용 (화면 있는 에디터에서 쓴다)
//   prism_mcp --docs          모든 명령 문서(마크다운)를 찍고 끝낸다
// 로그는 stderr로 간다. stdout은 MCP 메시지만 쓴다.
#include <cstdio>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>

#include "city_renderer.hpp"
#include "editor_view.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/mcp_server.hpp"
#include "prism/kernel/kernel.hpp"
#include "viewer_commands.hpp"

namespace {

// 창 없이 3D 뷰를 그리는 것: 장치, 도시, 에디터 화면(3D 뷰 명령이 여기서 등록된다), 그릴 곳
struct Renderer {
  std::unique_ptr<prism::gpu::Device> device;
  prism::scene::CityRenderer city;
  prism::viewer::ViewerState state;
  prism::viewer::EditorView view;
  prism::scene::RenderTargets targets;
  static constexpr uint32_t kW = 1280, kH = 800;

  bool init(prism::Kernel& kernel, prism::editor::Editor& ed, std::string* error) {
    device = prism::gpu::create_vulkan_device({}, error);
    if (!device) return false;
    if (!city.init(*device, error)) return false;
    state.city = &city;
    prism::viewer::register_commands(kernel, state);
    if (!view.init(*device, ed, state.orbit, prism::scene::kCityBase, city, error)) return false;
    state.view = &view;
    if (!targets.ensure(*device, kW, kH)) {
      *error = device->last_error();
      return false;
    }
    return true;
  }

  // 프레임 하나: 화면 저장의 픽셀 읽기도 이때 끝난다
  void frame() {
    view.begin_frame(float(kW), float(kH), 1.0f, 1.0f / 60.0f);
    view.draw_scene(targets);
    view.render(targets.color);
    ++state.frames;
  }

  ~Renderer() {
    if (device) view.shutdown();
  }
};

}  // namespace

int main(int argc, char** argv) {
  bool docs = false, readonly = false, approval = false, render = false;
  for (int i = 1; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--docs")) docs = true;
    else if (!std::strcmp(argv[i], "--readonly")) readonly = true;
    else if (!std::strcmp(argv[i], "--approval")) approval = true;
    else if (!std::strcmp(argv[i], "--render")) render = true;
    else {
      std::fprintf(stderr, "쓰는 법: prism_mcp [--render] [--readonly] [--approval] [--docs]\n");
      return 2;
    }
  }
  prism::Kernel kernel;
  std::string error;
  if (!kernel.plugins().add_builtin(&error) || !kernel.plugins().start(&error)) {
    std::fprintf(stderr, "플러그인을 올리지 못함: %s\n", error.c_str());
    return 1;
  }
  prism::editor::Editor editor(kernel);
#ifdef PRISM_TEMPLATE_DIR
  editor.set_template_dir(PRISM_TEMPLATE_DIR);
#endif
  if (docs) {
    std::cout << prism::editor::commands_markdown(editor);
    return 0;
  }
  editor.mcp().readonly = readonly;
  editor.mcp().approval = approval;
  prism::editor::McpServer server(editor);
  std::unique_ptr<Renderer> renderer;
  if (render) {
    renderer = std::make_unique<Renderer>();
    if (renderer->init(kernel, editor, &error)) {
      renderer->frame();
      server.tick = [r = renderer.get()] { r->frame(); };
      std::fprintf(stderr, "[prism_mcp] 창 없이 3D 뷰를 그린다 (%ux%u)\n", Renderer::kW, Renderer::kH);
    } else {
      std::fprintf(stderr, "[prism_mcp] 3D 뷰를 그리지 못해 화면 없이 돈다: %s\n", error.c_str());
      renderer.reset();
    }
  }
  std::ios::sync_with_stdio(false);
  return server.run(std::cin, std::cout);
}
