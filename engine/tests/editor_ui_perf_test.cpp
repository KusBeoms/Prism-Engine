// C1-8 화면: 성능 패널(프레임 그래프·예산 선·통계), 3D 뷰 구석 통계, 셰이더 패널과 오류 띠.
#include <chrono>
#include <filesystem>

#include "check.hpp"
#include "prism/editor/shader_live.hpp"
#include "ui_fixture.hpp"

using Fixture = prism::test::UiFixture;
using prism::editor::Json;
namespace fs = std::filesystem;

namespace {
fs::path temp_dir(const char* tag) {
  const auto n = std::chrono::steady_clock::now().time_since_epoch().count();
  fs::path p = fs::temp_directory_path() / (std::string("prism_") + tag + "_" + std::to_string(n));
  fs::create_directories(p);
  return p;
}
const char kSrc[] = "@vertex fn vs_main() -> @builtin(position) vec4<f32> { return vec4<f32>(0.0); }\n";
const prism::gpu::ShaderBlob kBlob{"uimesh", kSrc, sizeof(kSrc) - 1, nullptr, 0};
}  // namespace

TEST_CASE("성능 패널과 3D 뷰 구석 통계: 프레임 그래프를 그리고, 설정을 켜면 통계 세 줄을 겹쳐 그린다") {
  Fixture f;
  for (int i = 0; i < 50; ++i) f.ed.record_frame(i % 7 == 0 ? 30.0 : 12.0);
  f.ed.view().draw_calls = 5;
  f.ed.view().visible_nodes = 1;
  f.ui->show_panel("perf", true);
  f.ui->focus_panel("perf");
  f.frame();
  f.frame();
  CHECK(f.ui->overlay_lines().empty());
  f.run("settings.set", R"({"stats_overlay": true})");
  f.frame();
  CHECK(f.ui->overlay_lines().size() == 3);
  CHECK(f.ui->overlay_lines()[1].find("5") != std::string::npos);
  f.run("settings.set", R"({"language":"en"})");
  f.frame();
  CHECK(f.ui->overlay_lines()[1].find("draws") != std::string::npos);
}

TEST_CASE("셰이더 패널: 고를 수 있고, 오류가 나면 3D 뷰에 띠를 그리며 고친 원문을 저장한다") {
  Fixture f;
  const fs::path dir = temp_dir("ui_shader");
  f.ed.use_data_dir((dir / "data").string());
  auto& live = f.ed.shaders();
  live.set_compiler("");
  live.add(kBlob);
  bool ok = true;
  live.set_checker([&ok](const prism::gpu::ShaderBlob&, prism::editor::ShaderLive::Done done) {
    done(ok, ok ? "" : "bad token", ok ? 0u : 1u);
  });
  f.ui->show_panel("shaders", true);
  f.ui->focus_panel("shaders");
  f.frame();
  f.frame();
  CHECK(!f.ui->shader_selected().empty());
  f.ui->select_shader("uimesh");
  f.frame();
  CHECK(f.ui->shader_text() == kSrc);
  ok = false;
  std::string error;
  CHECK(!live.write("uimesh", "garbage", &error));
  CHECK(f.ed.status().flag("shader_errors", false));
  f.frame();
  f.frame();
  ok = true;
  CHECK(live.write("uimesh", kSrc, &error));
  f.frame();
  CHECK(live.state("uimesh").status == "ok");
}
