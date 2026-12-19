// 소리 개편 1단계: 재질 소리 값. 프리셋 값 범위, 질량 법칙, 바꾼 칸 얹기·정리, 재질 파일 왕복·예전 파일,
// material.set으로 일부만 바꾸기와 되돌리기, 노드가 쓰는 소리 재질(몸체 > 재질 > 짐작 > 기본).
#include <chrono>
#include <cmath>
#include <filesystem>
#include <string>

#include "check.hpp"
#include "prism/editor/acoustics.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/material.hpp"
#include "prism/kernel/kernel.hpp"

using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::NodeId;
namespace ac = prism::editor::acoustics;
namespace fs = std::filesystem;

namespace {

fs::path temp_dir(const char* tag) {
  const auto n = std::chrono::steady_clock::now().time_since_epoch().count();
  fs::path p = fs::temp_directory_path() / (std::string("prism_ac_") + tag + "_" + std::to_string(n));
  fs::create_directories(p);
  return p;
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
  Json run(const std::string& name, const std::string& args = "{}") {
    std::string error;
    Json r = ed.run(name, Json::parse(args), "editor", &error);
    last_error = error;
    return r;
  }
  std::string last_error;
};

std::string q(const std::string& s) { return "\"" + s + "\""; }

}  // namespace

TEST_CASE("소리 재질: 프리셋 값이 범위 안이고, 단단한 면은 흡음이 작고 흡음재는 크다") {
  CHECK(ac::presets().size() >= 20);
  CHECK(ac::presets().front().name == "generic");
  for (const ac::Preset& p : ac::presets()) {
    CHECK(!p.source.empty());
    for (float a : p.values.absorption) CHECK(a >= 0 && a <= 1);
    for (float t : p.values.transmission_db) CHECK(t >= 0 && t <= 80);
    CHECK(p.values.density > 0 && p.values.young > 0);
    CHECK(p.values.scattering >= 0 && p.values.scattering <= 1);
  }
  const ac::Acoustic concrete = ac::preset_values("concrete"), panel = ac::preset_values("acoustic_panel");
  CHECK(concrete.absorption[3] < 0.1f);
  CHECK(panel.absorption[3] > 0.9f);
  // 질량 법칙: 무거운 벽이 더 막고, 높은 소리를 더 막는다 (옥타브마다 약 6 dB)
  CHECK(concrete.transmission_db[3] > ac::preset_values("glass").transmission_db[3] + 15);
  const ac::Bands b = ac::mass_law_db(2300, 0.15);
  CHECK(std::abs((b[4] - b[3]) - 6.02f) < 0.1f);
  CHECK(std::abs(b[3] - (20 * std::log10(345.0 * 1000) - 47)) < 0.01);
  // 모르는 이름은 generic
  CHECK(ac::preset_values("없는것").preset == "generic");
}

TEST_CASE("소리 재질: 바꾼 칸만 프리셋 위에 얹고, 틀린 값은 묶거나 건너뛴다") {
  Json o = Json::parse(R"({"preset":"wood","hardness":2,"absorption":[0.5,0.5,0.5,0.5,0.5,0.5,0.5],"transmission_db":[1,2],
                           "impact_clips":["a.wav","",3,"b.wav"],"scrape_clip":"s.wav","unknown":1})");
  const ac::Acoustic a = ac::resolve(o);
  CHECK(a.preset == "wood");
  CHECK(a.hardness == 1.0f);
  CHECK(a.absorption[0] == 0.5f);
  CHECK(a.transmission_db == ac::preset_values("wood").transmission_db);  // 7칸이 아니라 건너뜀
  CHECK_EQ(a.impact_clips.size(), size_t(2));
  CHECK(a.scrape_clip == "s.wav");
  // 밀도·두께만 바꾸면 투과는 질량 법칙으로 다시
  const ac::Acoustic thick = ac::resolve(Json::parse(R"({"preset":"wood","thickness":0.2})"));
  CHECK(thick.transmission_db[3] > ac::preset_values("wood").transmission_db[3] + 15);
  const Json clean = ac::sanitize_overrides(o);
  CHECK(!clean.has("unknown"));
  CHECK(!clean.has("transmission_db"));
  CHECK_EQ(clean["impact_clips"].size(), size_t(2));
  CHECK(!ac::sanitize_overrides(Json::parse(R"({"preset":"없는것"})")).has("preset"));
  // 합치기: 준 칸만 덮고, reset이면 먼저 비운다
  Json m = ac::merge_overrides(clean, Json::parse(R"({"roughness":0.25})"));
  CHECK(m.str("preset") == "wood");
  CHECK(m.num("roughness", 0) == 0.25);
  Json r = ac::merge_overrides(clean, Json::parse(R"({"reset":true,"preset":"metal"})"));
  CHECK_EQ(r.size(), size_t(1));
  CHECK(r.str("preset") == "metal");
}

TEST_CASE("소리 재질: 재질 이름과 PBR로 프리셋을 짐작한다") {
  prism::editor::Material m;
  m.name = "Old Plywood Board";
  CHECK(ac::guess_preset(m) == "plywood");
  m.name = "붉은 벽돌";
  CHECK(ac::guess_preset(m) == "brick");
  m.name = "건물 외벽";  // '물'에 걸리지 않는다
  CHECK(ac::guess_preset(m) == "generic");
  m.name = "무늬";
  m.metallic = 0.9f;
  CHECK(ac::guess_preset(m) == "metal");
}

TEST_CASE("소리 재질: material.set으로 일부만 바꾸고 되돌리며, .pmat 파일에 남고 예전 파일도 읽힌다") {
  Fx f("set");
  const std::string id = f.run("material.create", R"({"name":"바닥"})").str("id");
  CHECK(f.last_error.empty());
  f.run("material.set", "{\"id\":" + q(id) + R"(,"acoustic":{"preset":"tile","roughness":0.3}})");
  CHECK(f.last_error.empty());
  f.run("material.set", "{\"id\":" + q(id) + R"(,"acoustic":{"hardness":0.7}})");
  const prism::editor::Material* m = prism::editor::material_store().get(id);
  CHECK(m && m->acoustic.str("preset") == "tile");
  CHECK(m && m->acoustic.num("roughness", 0) == 0.3);
  CHECK(m && m->acoustic.num("hardness", 0) == 0.7);
  f.run("edit.undo");
  m = prism::editor::material_store().get(id);
  CHECK(m && !m->acoustic.has("hardness"));
  CHECK(m && m->acoustic.str("preset") == "tile");
  // 파일 왕복
  const std::string path = prism::editor::material_store().path_of(id);
  CHECK(!path.empty());
  prism::editor::Material back;
  std::string why;
  CHECK(prism::editor::read_pmat(path, &back, &why));
  CHECK(back.acoustic.str("preset") == "tile");
  // 예전 파일(acoustic 칸 없음)은 빈 칸으로 읽힌다
  prism::editor::Material old = back;
  old.acoustic = Json::object();
  const std::string old_path = (f.dir / "old.pmat").string();
  CHECK(prism::editor::write_pmat(old_path, old, &why));
  prism::editor::Material read_old;
  CHECK(prism::editor::read_pmat(old_path, &read_old, &why));
  CHECK_EQ(read_old.acoustic.size(), size_t(0));
  // 틀린 칸은 명령이 막는다
  f.run("material.set", "{\"id\":" + q(id) + R"(,"acoustic":{"preset":"없는것"}})");
  CHECK(!f.last_error.empty());
}

TEST_CASE("소리 재질: 노드가 쓰는 소리 재질은 몸체 > 재질 > 짐작 > 기본, audio.material.of·presets") {
  Fx f("node");
  const NodeId box = NodeId(f.run("scene.create", R"({"shape":"box"})")["id"].as_num());
  Json r = f.run("audio.material.of", "{\"id\":" + std::to_string(box) + "}");
  CHECK(r.str("from") == "default");
  CHECK(r["values"].str("preset") == "generic");
  const std::string glass = f.run("material.create", R"({"name":"창유리"})").str("id");
  f.run("material.assign", "{\"ids\":[" + std::to_string(box) + "],\"material\":" + q(glass) + "}");
  CHECK(f.last_error.empty());
  r = f.run("audio.material.of", "{\"id\":" + std::to_string(box) + "}");
  CHECK(r.str("from") == "guess");
  CHECK(r["values"].str("preset") == "glass");
  f.run("material.set", "{\"id\":" + q(glass) + R"(,"acoustic":{"preset":"plastic"}})");
  r = f.run("audio.material.of", "{\"id\":" + std::to_string(box) + "}");
  CHECK(r.str("from") == "material");
  CHECK(r["values"].str("preset") == "plastic");
  f.run("scene.set", "{\"ids\":[" + std::to_string(box) + R"(],"component":"body","key":"type","value":"dynamic"})");
  f.run("scene.set", "{\"ids\":[" + std::to_string(box) + R"(],"component":"body","key":"sound_material","value":"metal"})");
  CHECK(f.last_error.empty());
  r = f.run("audio.material.of", "{\"id\":" + std::to_string(box) + "}");
  CHECK(r.str("from") == "body");
  CHECK(r["values"].str("preset") == "metal");
  Json p = f.run("audio.material.presets");
  CHECK(p["presets"].size() == ac::presets().size());
  CHECK_EQ(p["bands_hz"].size(), size_t(7));
}

TEST_CASE("소리 재질: audio.material.set은 칸 하나씩 바꾸고 되돌린다 (에디터 창·MCP 같은 명령)") {
  Fx f("aset");
  const std::string id = f.run("material.create", R"({"name":"문"})").str("id");
  Json r = f.run("audio.material.set", "{\"material\":" + q(id) + R"(,"preset":"wood","scrape_clip":"scrape.wav"})");
  CHECK(f.last_error.empty());
  CHECK(r["values"].str("preset") == "wood");
  CHECK(r["values"].str("scrape_clip") == "scrape.wav");
  f.run("audio.material.set", "{\"material\":" + q(id) + R"(,"reset":true,"preset":"metal"})");
  const prism::editor::Material* m = prism::editor::material_store().get(id);
  CHECK(m && m->acoustic.str("preset") == "metal" && !m->acoustic.has("scrape_clip"));
  f.run("edit.undo");
  m = prism::editor::material_store().get(id);
  CHECK(m && m->acoustic.str("preset") == "wood" && m->acoustic.str("scrape_clip") == "scrape.wav");
  f.run("audio.material.set", R"({"material":"없는재질","preset":"wood"})");
  CHECK(!f.last_error.empty());
}
