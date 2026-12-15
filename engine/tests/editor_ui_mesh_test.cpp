// C1-8 화면: 파일 끌어 놓기(가져오기 설정 폼, 바로 가져오기, 씬 파일 열기, 모르는 파일), 파일 고르기 창.
#include <chrono>
#include <cmath>
#include <filesystem>

#include "check.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/mesh_io.hpp"
#include "ui_fixture.hpp"

using Fixture = prism::test::UiFixture;
using prism::DVec3;
using prism::editor::Json;
using prism::editor::NodeId;
namespace fs = std::filesystem;

namespace {
fs::path temp_dir(const char* tag) {
  const auto n = std::chrono::steady_clock::now().time_since_epoch().count();
  fs::path p = fs::temp_directory_path() / (std::string("prism_") + tag + "_" + std::to_string(n));
  fs::create_directories(p);
  return p;
}
}  // namespace

TEST_CASE("파일 끌어 놓기: 설정 폼을 먼저 열고, 놓은 자리에 가져온다") {
  Fixture f;
  const fs::path dir = temp_dir("drop");
  prism::editor::ExportItem it{"원뿔", prism::editor::MeshData::from_primitive("cone", {1, 0.5f, 0}), {}};
  std::string error;
  CHECK(prism::editor::export_model((dir / "cone.glb").string(), {it}, {}, nullptr, &error));
  f.frame();
  const size_t before = f.ed.scene().size();
  f.ui->drop_file((dir / "cone.glb").string(), DVec3{4, 0, -2});
  f.frame();
  CHECK(f.ui->form_command() == "file.import");
  CHECK(f.ui->form_args().str("unit") == "auto");
  CHECK(f.ui->form_args()["position"].is_arr());
  f.ui->form_args().set("unit", "cm");
  CHECK(f.ui->submit_form());
  CHECK(f.ed.scene().size() == before + 1);
  const NodeId id = f.ed.selection().at(0);
  const auto b = prism::editor::node_world_bounds(f.ed.scene(), id);
  CHECK(std::abs(b.size().x - 0.01) < 1e-4);  // cm로 읽어 100분의 1
  CHECK(std::abs(prism::editor::node_world(f.ed.scene(), id).t.x - 4) < 1e-9);
  // 묻지 않기로 하면 바로 가져온다
  f.run("settings.set", R"({"import_ask":false})");
  f.ui->drop_file((dir / "cone.glb").string(), std::nullopt);
  f.frame();
  CHECK(f.ui->form_command().empty());
  CHECK(f.ed.scene().size() == before + 2);
  // 모르는 파일은 알리기만 한다
  f.ui->drop_file((dir / "notes.txt").string(), std::nullopt);
  CHECK(f.ed.scene().size() == before + 2);
  // 씬 파일은 연다
  const std::string save_args = "{\"path\":\"" + (dir / "s.pscene").generic_string() + "\"}";
  f.run("file.save.as", save_args.c_str());
  const size_t scenes = f.ed.scene_order().size();
  f.ui->drop_file((dir / "s.pscene").string(), std::nullopt);
  CHECK(f.ed.scene_order().size() == scenes);  // 이미 연 파일이면 그 씬으로
}

TEST_CASE("파일 고르기 창: 앱이 채우면 쓸 수 있다") {
  Fixture f;
  CHECK(!prism::ui::has_file_dialog());
  bool asked = false;
  prism::ui::set_file_dialog([&](bool, const std::string&, std::function<void(std::string)> done) {
    asked = true;
    done("/tmp/a.glb");
  });
  CHECK(prism::ui::has_file_dialog());
  f.ui->open_form("file.export", Json::object());
  f.frame();
  CHECK(f.ui->form_command() == "file.export");
  prism::ui::set_file_dialog(nullptr);
  CHECK(!asked);  // 단추를 누르지 않았다
}
