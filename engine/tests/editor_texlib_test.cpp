// 온라인 재질 라이브러리 (texlib.*): 목록 읽기·안전한 경로, file:// 데이터셋에서 목록·미리보기(없으면 바탕색)·재질 받기.
// 실제 Hugging Face 대신 임시 폴더를 file:// 주소로 쓴다 (curl 프로그램이 있어야 한다. 없으면 받기 부분은 건너뛴다).
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/material.hpp"
#include "prism/editor/texlib.hpp"
#include "prism/kernel/kernel.hpp"

using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
namespace fs = std::filesystem;

namespace {

fs::path temp_dir(const char* tag) {
  const auto n = std::chrono::steady_clock::now().time_since_epoch().count();
  fs::path p = fs::temp_directory_path() / (std::string("prism_") + tag + "_" + std::to_string(n));
  fs::remove_all(p);
  fs::create_directories(p);
  return p;
}

// 2×2 비압축 TGA (BGRA, 아래에서 위로)
void write_tga(const fs::path& p, uint8_t r, uint8_t g, uint8_t b) {
  fs::create_directories(p.parent_path());
  std::ofstream f(p, std::ios::binary);
  const uint8_t head[18] = {0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 2, 0, 32, 8};
  f.write(reinterpret_cast<const char*>(head), 18);
  for (int i = 0; i < 4; ++i) {
    const uint8_t px[4] = {b, g, r, 255};
    f.write(reinterpret_cast<const char*>(px), 4);
  }
}

std::string file_url(const fs::path& p) {
  std::string s = p.generic_string();
  if (!s.starts_with("/")) s = "/" + s;  // Windows: file:///C:/...
  return "file://" + s + "/";
}

struct Fx {
  Kernel kernel;
  Editor ed{kernel};
  fs::path dir;
  explicit Fx(const char* tag) : dir(temp_dir(tag)) {
    kernel.log().set_sink([](const prism::LogRecord&) {});
    std::string error;
    kernel.plugins().add_builtin(&error);
    kernel.plugins().start(&error);
    prism::editor::material_store().clear();
    ed.use_data_dir((dir / "data").string());
  }
  Json run(const std::string& name, const Json& args = Json::object()) {
    std::string error;
    Json r = ed.run(name, args, "mcp", &error);
    last_error = error;
    return r;
  }
  // 조건이 맞을 때까지 status를 부르며 기다린다 (최대 10초)
  template <class F>
  bool wait(F done) {
    for (int i = 0; i < 400; ++i) {
      run("texlib.status");
      if (done()) return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    return false;
  }
  std::string last_error;
};

}  // namespace

TEST_CASE("texlib: 안전한 경로와 목록 읽기") {
  using prism::editor::texlib_safe_path;
  CHECK(texlib_safe_path("brick_wall/brick_wall_diff_1k.jpg"));
  CHECK(!texlib_safe_path("../etc/passwd"));
  CHECK(!texlib_safe_path("/abs/x.jpg"));
  CHECK(!texlib_safe_path("a//b.jpg"));
  CHECK(!texlib_safe_path("a/b c.jpg"));
  CHECK(!texlib_safe_path("a/\"x\".jpg"));
  CHECK(prism::editor::texlib_base_ok("https://huggingface.co/datasets/a/b/resolve/main/"));
  CHECK(!prism::editor::texlib_base_ok("http://example.com/"));
  CHECK(!prism::editor::texlib_base_ok("https://x.com/a b/"));
  CHECK(!prism::editor::texlib_base_ok("https://x.com/no-slash"));

  int skipped = 0;
  const auto list = prism::editor::texlib_parse_index(
      R"({"id":"brick","name":"Brick","category":"Wall/Brick","tags":["red"],"textures":{"baseColor":["brick/b.jpg"],"normalOpenGL":["brick/n.jpg"],"packedARM":["brick/arm.jpg"]}})"
      "\n"
      R"({"id":"bad","textures":{"baseColor":["../../x.jpg"]}})"
      "\n\n"
      R"({"id":"../up","textures":{"baseColor":["a/b.jpg"]}})"
      "\nnot json\n",
      &skipped);
  CHECK(list.size() == 1);
  CHECK(skipped == 3);
  CHECK(list[0].name == "Brick");
  CHECK(list[0].arm == "brick/arm.jpg");
  CHECK(list[0].tags.size() == 1);
}

TEST_CASE("texlib: 크기 표는 안전한 경로만 읽고, 틀린 글이면 빈 표") {
  const auto s = prism::editor::texlib_parse_sizes(
      R"({"materials":[{"id":"a","files":[{"filename":"a.jpg","size":10},{"filename":"../x","size":1},{"filename":"b.jpg"},{"filename":"c.jpg","size":-4}]},{"id":"../b","files":[{"filename":"a.jpg","size":1}]},{"id":"c"}]})");
  CHECK(s.size() == 1);
  CHECK(s.count("a/a.jpg") == 1 && s.at("a/a.jpg") == 10);
  CHECK(prism::editor::texlib_parse_sizes("<html>").empty());
  CHECK(prism::editor::texlib_parse_sizes("[1]").empty());
}

TEST_CASE("texlib: file:// 데이터셋에서 목록·미리보기·재질 받기") {
  Fx f("texlib");
  // 명령은 MCP 도구로도 보인다 (점 → _)
  CHECK(f.ed.meta("texlib.fetch").has_value());
  CHECK(f.ed.meta("texlib.status")->readonly);
  if (!prism::editor::Downloader::available()) return;  // curl이 없는 곳

  const fs::path ds = f.dir / "dataset";
  write_tga(ds / "red_brick" / "red_brick_diff_1k.tga", 200, 40, 30);
  write_tga(ds / "red_brick" / "red_brick_nor_gl_1k.tga", 128, 128, 255);
  write_tga(ds / "red_brick" / "red_brick_arm_1k.tga", 255, 204, 0);  // 거칠기 0.8, 금속도 0
  write_tga(ds / "grass" / "grass_diff_1k.tga", 40, 160, 40);
  {
    std::ofstream idx(ds / "material-index.jsonl");
    idx << R"({"id":"red_brick","name":"Red Brick","category":"Brick/Wall","tags":["brick","red"],"source":"https://polyhaven.com/a/red_brick","textures":{"baseColor":["red_brick/red_brick_diff_1k.tga"],"normalOpenGL":["red_brick/red_brick_nor_gl_1k.tga"],"packedARM":["red_brick/red_brick_arm_1k.tga"]}})"
        << "\n"
        << R"({"id":"grass","name":"Grass","category":"Ground/Grass","tags":["grass"],"textures":{"baseColor":["grass/grass_diff_1k.tga"]}})"
        << "\n";
  }

  {
    std::ofstream man(ds / "manifest.json");
    man << R"({"materials":[{"id":"red_brick","files":[{"filename":"red_brick_diff_1k.tga","size":34},{"filename":"red_brick_nor_gl_1k.tga","size":34},{"filename":"red_brick_arm_1k.tga","size":34},{"filename":"red_brick_disp_1k.png","size":9999}]}]})";
  }

  Json cfg = Json::object();
  cfg.set("base_url", "ftp://nope/");
  f.run("texlib.configure", cfg);
  CHECK(!f.last_error.empty());
  cfg.set("base_url", file_url(ds));
  f.run("texlib.configure", cfg);
  CHECK(f.last_error.empty());

  // 목록: 처음엔 loading, 받으면 ready
  Json c = f.run("texlib.catalog");
  CHECK(f.last_error.empty());
  CHECK(f.wait([&] { return f.run("texlib.catalog")["state"].as_str() == "ready"; }));
  Json q = Json::object();
  q.set("query", "RED");
  c = f.run("texlib.catalog", q);
  CHECK(c.num("total", 0) == 1);
  CHECK(c["items"][0].str("id") == "red_brick");
  CHECK(c["categories"].size() == 2);
  // 받을 크기: 쓰는 파일(바탕색·법선·ARM)만 더한다. 표에 없는 재질은 모른다
  CHECK(f.wait([&] { return !f.run("texlib.catalog", q).flag("sizes_pending", true); }));
  CHECK(f.run("texlib.catalog", q)["items"][0].num("bytes", -1) == 102);
  CHECK(!f.run("texlib.catalog", q)["items"][0].flag("cached", true));
  q = Json::object();
  q.set("category", "Ground");
  CHECK(f.run("texlib.catalog", q).num("total", 0) == 1);
  CHECK(f.run("texlib.catalog", q)["items"][0].num("bytes", -1) == -1);

  // 미리보기: previews/가 없으면 바탕색 그림으로
  Json ids = Json::array();
  ids.push("grass");
  Json pa = Json::object();
  pa.set("ids", ids);
  f.run("texlib.preview", pa);
  CHECK(f.last_error.empty());
  CHECK(f.wait([&] { return !f.run("texlib.preview", pa)["ready"].str("grass").empty(); }));
  CHECK(!f.run("texlib.status").flag("previews_in_dataset", true));

  // 화면에 바로 쓰는 데이터 주소로
  pa.set("data", true);
  CHECK(f.wait([&] { return f.run("texlib.preview", pa)["ready"].str("grass").starts_with("data:image/png;base64,"); }));

  // 받기: 처음엔 downloading, 끝나면 재질이 생긴다
  Json fa = Json::object();
  fa.set("id", "red_brick");
  const uint64_t changes = f.ed.asset_changes();
  Json r = f.run("texlib.fetch", fa);
  CHECK(f.last_error.empty());
  CHECK(r.str("state") == "downloading");
  std::string mat;
  CHECK(f.wait([&] {
    Json s = f.run("texlib.status");
    for (const Json& x : s["recent"].arr())
      if (x.str("id") == "red_brick") mat = x.str("material");
    return !mat.empty();
  }));
  const prism::editor::Material* m = prism::editor::material_store().resolve(mat);
  CHECK(m != nullptr);
  if (!m) return;
  CHECK(f.ed.asset_changes() > changes);  // 에셋 창이 다시 읽는다
  CHECK(m->name == "Red Brick");
  CHECK(m->base_map == "texlib/red_brick/red_brick_diff_1k.tga");
  // ARM 한 장을 거칠기·가림 그림으로. 금속이 아닌 재질은 금속도 0에 그림도 비운다
  CHECK(m->roughness == 1.0f);
  CHECK(m->roughness_map == "texlib/red_brick/red_brick_arm_1k.tga");
  CHECK(m->ao_map == m->roughness_map && m->ao_strength == 1.0f);
  CHECK(m->metallic == 0.0f && m->metallic_map.empty());
  CHECK(!prism::editor::material_store().resolve_map(*m, m->roughness_map).empty());
  CHECK(!prism::editor::material_store().resolve_map(*m, m->base_map).empty());
  CHECK(fs::exists(f.dir / "data" / "assets" / "texlib" / "red_brick" / "red_brick_nor_gl_1k.tga"));

  // 다시 받으면 같은 재질을 바로
  r = f.run("texlib.fetch", fa);
  CHECK(r.str("state") == "ready");
  CHECK(r.str("material") == mat);
  // 목록에도 보인다
  q = Json::object();
  q.set("query", "brick");
  Json item = f.run("texlib.catalog", q)["items"][0];
  CHECK(item.flag("cached", false));
  CHECK(item.num("bytes", -1) == 0);
  CHECK(item.str("material") == mat);

  // 없는 재질
  fa.set("id", "nope");
  f.run("texlib.fetch", fa);
  CHECK(!f.last_error.empty());
}
