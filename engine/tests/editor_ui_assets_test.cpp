// C1-8 화면: 에셋 브라우저(목록, 미리보기 그림, 3D 뷰로 끌어 놓기), 인스펙터의 프리팹 줄과 덮어쓴 칸.
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <thread>

#include "check.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/material.hpp"
#include "prism/editor/prefab.hpp"
#include "prism/editor/texlib.hpp"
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

TEST_CASE("에셋 브라우저: 프리팹이 목록에 나오고, 그림을 만들고, 3D 뷰로 끌어 놓으면 그 자리에 놓인다") {
  Fixture f;
  const fs::path dir = temp_dir("ui_assets");
  f.ed.use_data_dir((dir / "data").string());
  prism::editor::prefab_store().clear();
  const NodeId a = f.make(R"({"shape":"cone","name":"고깔"})");
  const std::string args = "{\"ids\":[" + std::to_string(a) + "],\"name\":\"고깔 프리팹\"}";
  const std::string pid = f.run("prefab.create", args.c_str()).str("id");
  CHECK(pid.size() == 32);
  f.ui->show_panel("assets", true);
  f.ui->focus_panel("assets");
  f.ui->set_asset_query("고깔 프리팹");
  for (int i = 0; i < 4; ++i) f.frame();
  const Json& list = f.ui->asset_items();
  CHECK(list["items"].size() == 1 && list["items"][0].str("id") == pid);
  CHECK(f.ui->asset_thumbs() >= 1);

  // 끌어 놓기: 마우스를 3D 뷰 가운데에서 놓는다
  f.ui->surface_at = [](float, float) -> std::optional<DVec3> { return DVec3{3, 0, -4}; };
  const auto v = f.ui->view();
  CHECK(v.w > 0 && v.h > 0);
  const size_t before = f.ed.scene().size();
  ImGuiIO& io = ImGui::GetIO();
  io.AddMousePosEvent(v.x + v.w * 0.5f, v.y + v.h * 0.5f);
  f.frame();
  f.ui->begin_asset_drag(pid);
  f.frame();
  CHECK(f.ed.scene().size() == before + 1);
  const NodeId placed = f.ed.selection().at(0);
  CHECK(f.ed.scene().get(placed)->components["prefab"].str("id") == pid);
  CHECK(std::abs(prism::editor::node_world(f.ed.scene(), placed).t.x - 3) < 1e-9);
  // 3D 뷰 밖(패널 위)에서 놓으면 아무 일도 없다
  io.AddMousePosEvent(5, 5);
  f.frame();
  f.ui->begin_asset_drag(pid);
  f.frame();
  CHECK(f.ed.scene().size() == before + 1);

  // 인스펙터: 덮어쓴 칸이 있는 복사본을 그려도 괜찮고, 영어로도 그린다
  f.ui->show_panel("inspector", true);
  const std::string set = "{\"ids\":[" + std::to_string(placed) + "],\"component\":\"mesh\",\"key\":\"color\",\"value\":[0,1,0]}";
  f.run("scene.set", set.c_str());
  f.frame();
  f.run("settings.set", R"({"language":"en"})");
  f.frame();
  f.frame();
  // 바로 놓기 (두 번 누르기와 같은 길)
  CHECK(f.ui->drop_asset(pid, std::nullopt));
  CHECK(f.ed.scene().size() == before + 2);
}

TEST_CASE("재질: 에셋 목록에 나오고, 3D 뷰의 물체에 끌어 놓으면 입히고, 재질 패널이 값·슬롯을 그린다") {
  Fixture f;
  const fs::path dir = temp_dir("ui_material");
  f.ed.use_data_dir((dir / "data").string());
  prism::editor::material_store().clear();
  const NodeId box = f.make(R"({"shape":"box","name":"상자"})");
  const std::string mid = f.run("material.create", R"({"name":"붉은 재질","base_color":[0.9,0.1,0.1]})").str("id");
  CHECK(!mid.empty());
  f.ui->show_panel("assets", true);
  f.ui->focus_panel("assets");
  f.ui->set_asset_query("붉은");
  for (int i = 0; i < 3; ++i) f.frame();
  const Json& list = f.ui->asset_items();
  CHECK(list["items"].size() == 1 && list["items"][0].str("kind") == "material");

  // 끌어 놓기: 광선이 상자(원점)를 맞힌다
  f.ui->ray_at = [](float, float) -> std::optional<std::pair<DVec3, DVec3>> {
    return std::make_pair(DVec3{0, 0, 5}, DVec3{0, 0, -1});
  };
  const auto v = f.ui->view();
  ImGuiIO& io = ImGui::GetIO();
  io.AddMousePosEvent(v.x + v.w * 0.5f, v.y + v.h * 0.5f);
  f.frame();
  f.ui->begin_asset_drag(mid);
  f.frame();
  CHECK(prism::editor::slot_material(f.ed.scene().get(box)->components["mesh"], 0) == mid);
  CHECK(f.ui->material_selected() == mid);
  // 빗나가면 아무 일도 없다
  f.ui->ray_at = [](float, float) -> std::optional<std::pair<DVec3, DVec3>> {
    return std::make_pair(DVec3{50, 0, 5}, DVec3{0, 0, -1});
  };
  CHECK(!f.ui->drop_material(mid, 10, 10, false));

  // 재질 패널: 미리보기를 달라고 하고, 노드를 고르면 슬롯 목록을 그린다 (한국어·영어)
  int asked = 0;
  f.ui->material_preview = [&](const std::string& m, int) -> uint32_t {
    asked += m == mid ? 1 : 0;
    return 0;
  };
  f.run("selection.set", ("{\"ids\":[" + std::to_string(box) + "]}").c_str());
  f.ui->show_panel("material", true);
  f.ui->focus_panel("material");
  f.frame();
  f.frame();
  CHECK(asked >= 1);
  f.run("settings.set", R"({"language":"en"})");
  f.frame();
  // 재질 빼기 (메시 색으로) 가 되돌리기와 함께 된다
  f.run("material.assign", "{\"material\":\"\"}");
  CHECK(prism::editor::slot_material(f.ed.scene().get(box)->components["mesh"], 0).empty());
  f.run("edit.undo");
  CHECK(prism::editor::slot_material(f.ed.scene().get(box)->components["mesh"], 0) == mid);
}

TEST_CASE("광원 패널: 목록·고른 광원 값·가로등 칸을 그리고, 여러 개를 골라도 된다 (한국어·영어)") {
  Fixture f;
  const NodeId a = f.make(R"({"shape":"light","components":{"light":{"type":"spot","cast_shadow":true}}})");
  const NodeId b = f.make(R"({"shape":"light","components":{"light":{"type":"rect","use_temperature":true}}})");
  f.run("city.props.along", R"({"kind":"lamp","roadClass":"local","spacing":20})");
  f.ui->show_panel("light", true);
  f.ui->focus_panel("light");
  f.run("selection.set", ("{\"ids\":[" + std::to_string(a) + "]}").c_str());
  for (int i = 0; i < 3; ++i) f.frame();
  f.run("selection.set", ("{\"ids\":[" + std::to_string(a) + "," + std::to_string(b) + "]}").c_str());
  f.frame();
  f.run("settings.set", R"({"language":"en"})");
  f.frame();
  f.frame();
  CHECK(f.ui->panel_shown("light"));
  // 패널은 명령으로만 바꾸므로 그리기만으로는 씬이 바뀌지 않는다
  CHECK(f.ed.scene().get(a)->components["light"].str("type") == "spot");
  CHECK(f.run("light.list")["lights"].size() == 2);
}

TEST_CASE("재질 라이브러리 패널: 목록·미리보기 격자를 그리고, 누르면 받아서 재질 패널로 (file:// 데이터셋)") {
  Fixture f;
  const fs::path dir = temp_dir("ui_texlib");
  f.ed.use_data_dir((dir / "data").string());
  prism::editor::material_store().clear();
  f.ui->show_panel("texlib", true);
  if (!prism::editor::Downloader::available()) {
    f.frame();  // curl이 없는 곳: 오류 줄만 그린다
    return;
  }
  // 바탕색 그림 하나뿐인 데이터셋 (미리보기도 바탕색으로)
  const fs::path ds = dir / "dataset";
  fs::create_directories(ds / "sand");
  {
    std::ofstream t(ds / "sand" / "sand_diff_1k.tga", std::ios::binary);
    const uint8_t head[18] = {0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 32, 8};
    const uint8_t px[4] = {120, 180, 220, 255};
    t.write(reinterpret_cast<const char*>(head), 18);
    t.write(reinterpret_cast<const char*>(px), 4);
    std::ofstream idx(ds / "material-index.jsonl");
    idx << R"({"id":"sand","name":"Sand","category":"Ground/Sand","tags":["sand"],"textures":{"baseColor":["sand/sand_diff_1k.tga"]}})" << "\n";
  }
  std::string url = ds.generic_string();
  if (!url.starts_with("/")) url = "/" + url;
  Json cfg = Json::object();
  cfg.set("base_url", "file://" + url + "/");
  f.ed.run("texlib.configure", cfg);
  int thumbs = 0;
  f.ui->image_thumb = [&thumbs](const std::string&) -> uint32_t { return ++thumbs, 7u; };
  bool ready = false;
  for (int i = 0; i < 400 && !ready; ++i) {
    f.frame();
    const Json c = f.ed.run("texlib.catalog");
    ready = c.str("state") == "ready" && c["items"].size() == 1 && !c["items"][0].str("preview").empty();
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
  }
  CHECK(ready);
  for (int i = 0; i < 40; ++i) {  // 0.5초마다 다시 묻는다
    f.frame();
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
  }
  CHECK(thumbs > 0);
  // MCP 길로 받은 뒤 패널이 재질 id를 보여 준다
  Json fa = Json::object();
  fa.set("id", "sand");
  const Json r = f.ed.run("texlib.fetch", fa);
  CHECK(r.str("state") == "ready");  // 그림은 미리보기 때 이미 받았다
  CHECK(!r.str("material").empty());
  f.run("settings.set", R"({"language":"en"})");
  f.frame();
}
