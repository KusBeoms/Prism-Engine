// 프로젝트 파일(.prism): 씬·재질·그림·프리팹·소리·하늘을 한 파일에 담고, 자료실이 빈 곳에서 그대로 열리는가.
// 받은 파일이 나쁘면 까닭을 알리고 지금 씬을 그대로 두는가. 셀 폴더와 예전 파일은 그대로인가.
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/material.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/prefab.hpp"
#include "prism/image/image.hpp"
#include "prism/image/zip.hpp"
#include "prism/kernel/kernel.hpp"

using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::NodeId;
using prism::image::ZipReader;
using prism::image::ZipWriter;
namespace fs = std::filesystem;

namespace {
fs::path temp_dir() {
  const fs::path p = fs::temp_directory_path() / ("prism_project_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  fs::create_directories(p);
  return p;
}
std::string q(const fs::path& p) { return "\"" + p.generic_string() + "\""; }
std::string slurp(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}
struct Fx {
  Kernel kernel;
  Editor ed{kernel};
  std::string last_error;
  explicit Fx(const fs::path& home) {
    kernel.log().set_sink([](const prism::LogRecord&) {});
    std::string error;
    kernel.plugins().add_builtin(&error);
    kernel.plugins().start(&error);
    prism::editor::material_store().clear();
    prism::editor::prefab_store().clear();
    ed.use_data_dir(home.string());
  }
  Json run(const std::string& name, const std::string& args = "{}") { return ed.run(name, Json::parse(args), "editor", &last_error); }
  bool logged(const char* text) {
    return run("log.list", R"({"limit":50})").stringify().find(text) != std::string::npos;
  }
};
void write_png(const fs::path& p, uint8_t shade) {
  std::vector<uint8_t> px(64 * 64 * 4);
  for (size_t i = 0; i < px.size(); ++i) px[i] = i % 4 == 3 ? 255 : uint8_t(shade + i * 7919 % 100);
  const auto b = prism::image::encode_png(px, 64, 64);
  fs::create_directories(p.parent_path());
  std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
}
void write_wav(const fs::path& p) {
  std::string d = "RIFF";
  auto u = [&](uint32_t v, int n) { for (int i = 0; i < n; ++i) d.push_back(char(v >> (8 * i))); };
  u(36 + 200, 4); d += "WAVEfmt "; u(16, 4); u(1, 2); u(1, 2); u(8000, 4); u(16000, 4); u(2, 2); u(16, 2); d += "data"; u(200, 4);
  d.append(200, '\1');
  std::ofstream(p, std::ios::binary) << d;
}
bool rezip(const fs::path& from, const fs::path& to, const std::function<bool(const std::string&, std::string&)>& edit) {
  ZipReader r;
  ZipWriter w;
  std::string e;
  if (!r.open(from, &e) || !w.open(to, &e)) return false;
  for (const auto& en : r.entries()) {
    std::string t;
    if (!r.read_text(en, 1 << 28, &t, &e)) return false;
    if (edit(en.name, t) && !w.add(en.name, t, &e)) return false;
  }
  return w.finish(&e);
}
}  // namespace

TEST_CASE("프로젝트: 자료실이 빈 곳에서 열어도 노드·재질·그림·프리팹·소리·하늘이 같다") {
  const fs::path dir = temp_dir(), file = dir / "보낼 것" / "마을.prism";
  std::string scene_text, scene2_text, mat_id, prefab_id, png, wav;
  {
    Fx f(dir / "home1");
    write_png(dir / "src/벽.png", 20);
    write_png(dir / "src/법선.png", 90);
    write_png(dir / "src/거칠기.png", 150);
    write_wav(dir / "src/종.wav");
    fs::copy_file(dir / "src/벽.png", dir / "src/sky.hdr");
    png = slurp(dir / "src/벽.png");
    wav = slurp(dir / "src/종.wav");
    mat_id = f.run("material.create", R"({"name":"벽돌","roughness":0.3,"base_map":)" + q(dir / "src/벽.png") + R"(,"normal_map":)" +
                   q(dir / "src/법선.png") + R"(,"roughness_map":)" + q(dir / "src/거칠기.png") + R"(,"ao_map":)" + q(dir / "src/거칠기.png") + R"(,"acoustic":{"preset":"brick","impact_clips":[)" + q(dir / "src/종.wav") + "]}}").str("id");
    CHECK(f.last_error == "");
    CHECK(mat_id.size() == 32);
    const auto box = int(f.run("scene.create", R"({"name":"상자","shape":"box","position":[1,2,3]})")["id"].as_num());
    f.run("material.assign", "{\"ids\":[" + std::to_string(box) + "],\"material\":\"" + mat_id + "\"}");
    CHECK(f.last_error == "");
    f.run("prefab.create", "{\"ids\":[" + std::to_string(box) + "],\"name\":\"집\"}");
    CHECK(f.last_error == "");
    CHECK(prism::editor::prefab_store().ids().size() == 1);
    prefab_id = prism::editor::prefab_store().ids()[0];
    f.run("scene.create", R"({"name":"종","shape":"empty"})");
    f.run("scene.set", R"({"component":"sound","value":{"clip":)" + q(dir / "src/종.wav") + "}}");
    CHECK(f.last_error == "");
    f.run("render.settings", "{\"sky_image\":" + q(dir / "src/sky.hdr") + "}");
    CHECK(f.last_error == "");
    f.run("scene.new", R"({"name":"둘째"})");
    f.run("scene.create", R"({"name":"공","shape":"sphere"})");
    const Json r = f.run("file.save.as", "{\"path\":" + q(file) + "}");
    CHECK(f.last_error == "");
    CHECK(r["scenes"].size() == 2);
    CHECK(r["missing"].size() == 0);
    CHECK(!f.ed.scene_dirty("둘째"));
    CHECK(!f.ed.scene_dirty(r["scenes"][0].as_str()));
    CHECK(!fs::exists(file.string() + ".tmp"));
    scene_text = f.ed.scene(r["scenes"][0].as_str())->to_json()["nodes"].stringify();
    // 재질만 고쳐도 저장 안 된 것이 있다고 알린다
    f.run("material.set", "{\"id\":\"" + mat_id + "\",\"roughness\":0.9}");
    CHECK(f.last_error == "");
    CHECK(f.ed.scene_dirty(r["scenes"][0].as_str()));
    f.run("edit.undo");
    CHECK(!f.ed.scene_dirty(r["scenes"][0].as_str()));
    const Json again = f.run("file.save");
    CHECK(f.last_error == "");
    CHECK(again.num("assets", 0) == r.num("assets", -1));
  }
  // 안에 든 것: 표준 이름, 같은 그림은 한 번, 이 컴퓨터의 경로는 없음
  {
    ZipReader z;
    std::string e, t;
    CHECK(z.open(file, &e));
    int images = 0;
    for (const auto& en : z.entries()) {
      images += en.name.ends_with(".png") || en.name.ends_with(".hdr");
      if (en.name.ends_with(".png") || en.name.ends_with(".wav")) continue;
      CHECK(z.read_text(en, 1 << 28, &t, &e));
      CHECK(t.find(dir.generic_string()) == std::string::npos);
    }
    CHECK(images == 4);
    CHECK(z.find("project.json") != nullptr);
    CHECK(z.find("scenes/둘째.pscene") != nullptr);
  }
  fs::rename(dir / "home1", dir / "gone1");  // 저장한 컴퓨터의 자료실과 원본 그림이 없다
  fs::rename(dir / "src", dir / "gone-src");
  {
    Fx f(dir / "home2");
    const Json r = f.run("file.open", "{\"path\":" + q(file) + "}");
    CHECK(f.last_error == "");
    CHECK(r["scenes"].size() == 2);
    CHECK(f.ed.active_scene() == "둘째");  // 저장할 때 보던 씬
    const std::string first = r["scenes"][0].as_str();
    CHECK(!f.ed.scene_dirty(first));
    CHECK(f.ed.scene(first)->size() == 2);
    const auto* m = prism::editor::material_store().resolve(mat_id);
    CHECK(m != nullptr);
    if (m) {
      CHECK(m->name == "벽돌");
      CHECK(std::abs(m->roughness - 0.3f) < 1e-6f);
      CHECK(slurp(prism::editor::material_store().resolve_map(*m, m->base_map)) == png);
      CHECK(!prism::editor::material_store().resolve_map(*m, m->normal_map).empty());
      CHECK(!prism::editor::material_store().resolve_map(*m, m->roughness_map).empty());
      CHECK(m->ao_map == m->roughness_map && m->metallic_map.empty());
      CHECK(slurp(m->acoustic["impact_clips"][0].as_str()) == wav);
    }
    CHECK(prism::editor::prefab_store().resolve(prefab_id) != nullptr);
    std::string clip, sky = f.ed.scene(first)->render().str("sky_image");
    for (auto& [id, n] : f.ed.scene(first)->nodes())
      if (n.components.has("sound")) clip = n.components["sound"].str("clip");
    CHECK(slurp(clip) == wav);
    CHECK(slurp(sky) == png);
    // 파일을 가리키는 칸 말고는 저장한 그대로
    std::string now = f.ed.scene(first)->to_json()["nodes"].stringify();
    const auto cut = [](std::string s) {
      const size_t a = s.find("\"clip\":\""), b = s.find('"', a + 8);
      return a == std::string::npos ? s : s.erase(a, b - a);
    };
    CHECK(cut(now) == cut(scene_text));
    // 다시 저장해도 에셋은 같은 이름 그대로다
    std::string e;
    ZipReader z;
    z.open(file, &e);
    std::vector<std::string> before, after;
    for (auto& en : z.entries()) before.push_back(en.name);
    z.close();  // 윈도우는 연 파일을 바꿔 넣지 못한다
    f.run("file.save");
    CHECK(f.last_error == "");
    CHECK(z.open(file, &e));
    for (auto& en : z.entries()) after.push_back(en.name);
    z.close();
    CHECK(before == after);
    // 씬만 따로 저장하면 소리·하늘 그림이 따라가지 않는 것을 알린다
    f.run("file.save.as", "{\"scene\":\"" + first + "\",\"path\":" + q(dir / "씬만.pscene") + "}");
    CHECK(f.last_error == "");
    CHECK(f.logged("담기지 않은 소리·하늘 그림"));
    // 되돌리면 연 씬이 닫힌다
    CHECK(f.run("file.open", "{\"path\":" + q(file) + "}").flag("already_open", false));
    f.run("edit.undo");
    CHECK(f.run("scene.list")["scenes"].size() == 1);
    CHECK(f.ed.scene().size() == 0);
    CHECK(f.ed.scene_path(f.ed.active_scene()).empty());  // 빈 씬이 프로젝트 파일을 덮어쓰지 않게
  }
  fs::remove_all(dir);
}

TEST_CASE("프로젝트: 담지 못한 것과 담지 않는 것을 알린다") {
  const fs::path dir = temp_dir();
  Fx f(dir / "home");
  std::ofstream(dir / "id_rsa") << "secret";
  std::ofstream(dir / "home" / "secret.txt") << "secret";
  f.run("scene.create", R"({"name":"종","shape":"empty"})");
  f.run("scene.set", R"({"component":"sound","value":{"clip":"/없는 곳/사라짐.wav"}})");
  f.run("scene.new", R"({"name":"빈 씬"})");
  f.run("scene.open", "{\"name\":\"" + f.run("scene.list")["scenes"][0].str("name") + "\"}");
  Json r = f.run("file.save.as", "{\"path\":" + q(dir / "a.prism") + "}");
  CHECK(f.last_error == "");
  CHECK(r["missing"].size() == 1);
  CHECK(r["missing"][0].as_str() == "사라짐.wav");
  CHECK(f.logged("사라짐.wav"));
  CHECK(r["scenes"].size() == 1);  // 손대지 않은 빈 씬은 담지 않는다
  // 다른 프로젝트를 같이 열어 두면 그 씬은 섞지 않는다
  fs::copy_file(dir / "a.prism", dir / "b.prism");
  f.run("file.open", "{\"path\":" + q(dir / "b.prism") + "}");
  CHECK(f.last_error == "");
  f.run("scene.create", R"({"name":"b만","shape":"box"})");
  r = f.run("file.save");
  CHECK(r["scenes"].size() == 1);
  CHECK(r["left_out"].size() == 1);
  // .pscene으로 연 씬은 사본이 담기고 제 파일과 이어져 있다
  f.run("scene.new", R"({"name":"따로"})");
  f.run("scene.create", R"({"name":"공","shape":"sphere"})");
  f.run("file.save.as", "{\"path\":" + q(dir / "따로.pscene") + "}");
  f.run("scene.open", "{\"name\":\"" + r["scenes"][0].as_str() + "\"}");
  r = f.run("file.save");
  CHECK(r["scenes"].size() == 2);
  CHECK(f.ed.scene_path("따로") == (dir / "따로.pscene").generic_string());
  // 연 프로젝트가 하나뿐이면 새 씬은 경로 없이 저장해도 그 프로젝트에 들어간다
  Fx one(dir / "home1");
  one.run("file.open", "{\"path\":" + q(dir / "b.prism") + "}");
  one.run("scene.new", R"({"name":"더한 씬"})");
  one.run("scene.create", R"({"name":"새것","shape":"box"})");
  r = one.run("file.save");
  CHECK(one.last_error == "");
  CHECK(r["scenes"].size() == 3);
  CHECK(one.ed.scene_path("더한 씬") == one.ed.scene_path("따로"));
  fs::remove_all(dir);
}

TEST_CASE("프로젝트: 나쁜 파일은 까닭을 알리고 지금 씬을 그대로 둔다") {
  const fs::path dir = temp_dir();
  Fx f(dir / "home");
  f.run("scene.create", R"({"name":"상자","shape":"box"})");
  f.run("file.save.as", "{\"path\":" + q(dir / "good.prism") + "}");
  CHECK(f.last_error == "");
  f.run("scene.new", R"({"name":"지금"})");
  f.run("scene.create", R"({"name":"그대로","shape":"box"})");
  const std::string before = f.run("scene.list").stringify();
  const fs::path bad = dir / "bad.prism";
  const auto refuse = [&](const char* why) {
    f.run("file.open", "{\"path\":" + q(bad) + "}");
    if (f.last_error.find(why) == std::string::npos) std::printf("  기대: %s, 받음: %s\n", why, f.last_error.c_str());
    CHECK(f.last_error.find(why) != std::string::npos);
    CHECK(f.run("scene.list").stringify() == before);
  };
  const auto edited = [&](const char* entry, const std::function<std::string(std::string)>& fn) {
    CHECK(rezip(dir / "good.prism", bad, [&](const std::string& n, std::string& t) {
      if (n.starts_with(entry)) t = fn(t);
      return !t.empty();
    }));
  };
  const auto swap = [](std::string s, const std::string& a, const std::string& b) {
    const size_t p = s.find(a);
    CHECK(p != std::string::npos);
    return p == std::string::npos ? s : s.replace(p, a.size(), b);
  };
  std::ofstream(bad) << "그냥 글";
  refuse("ZIP");
  edited("project.json", [](std::string) { return ""; });
  refuse("project.json이 없음");
  edited("project.json", [](std::string) { return "{\"format\":"; });
  refuse("JSON이 아님");
  edited("project.json", [&](std::string s) { return swap(s, "\"version\":1", "\"version\":99"); });
  refuse("새 프로젝트 형식");
  edited("project.json", [&](std::string s) { return swap(s, "scenes/", "../scenes/"); });
  refuse("적힌 씬이 파일에 없음");
  edited("scenes/", [&](std::string s) { return swap(s, "\"children\":[]", "\"children\":[1]"); });  // 자기를 자식으로
  refuse("씬이 깨짐");
  edited("scenes/", [&](std::string s) { return swap(s, "\"roots\":[1]", "\"roots\":[\"x\"]"); });
  refuse("씬이 깨짐");
  edited("scenes/", [&](std::string s) { return swap(s, "prism.scene", "prism.other"); });
  refuse("알 수 없는 형식");
  const std::string good = slurp(dir / "good.prism");
  std::ofstream(bad, std::ios::binary | std::ios::trunc) << good.substr(0, good.size() - 30);
  refuse("ZIP");
  // 프로젝트 밖 파일을 가리키면 열리지만 읽지 않는다
  std::ofstream(dir / "남의 것.wav") << "x";
  edited("scenes/", [&](std::string s) {
    return swap(s, "\"components\":{", "\"components\":{\"sound\":{\"clip\":" + q(dir / "남의 것.wav") + "},");
  });
  f.run("file.open", "{\"path\":" + q(bad) + "}");
  CHECK(f.last_error == "");
  CHECK(f.ed.scene().to_json().stringify().find(dir.generic_string()) == std::string::npos);
  CHECK(f.logged("프로젝트 밖"));
  fs::remove_all(dir);
}

TEST_CASE("프로젝트: 부모와 자식의 연결만 끊긴 파일은 고쳐서 연다") {
  // 0.3.1까지는 스크립트가 폴더 안에서 노드를 복사하거나 지운 뒤 플레이를 멈추면 이런 씬이 저장됐다
  const fs::path dir = temp_dir();
  {
    Fx f(dir / "home");
    f.run("scene.create", R"({"name":"폴더","shape":"empty"})");
    f.run("scene.create", R"({"name":"하나","shape":"box","parent":1})");
    f.run("scene.create", R"({"name":"둘","shape":"box","parent":1})");
    f.run("file.save.as", "{\"path\":" + q(dir / "good.prism") + "}");
    CHECK(f.last_error == "");
  }
  bool swapped = false;
  CHECK(rezip(dir / "good.prism", dir / "cut.prism", [&](const std::string& n, std::string& t) {
    const std::string list = "\"children\":[2,3]";
    if (const size_t p = t.find(list); n.starts_with("scenes/") && p != std::string::npos) {
      t.replace(p, list.size(), "\"children\":[77,3]");  // 77은 없고 2는 목록에서 빠졌다
      swapped = true;
    }
    return true;
  }));
  CHECK(swapped);
  Fx f(dir / "home2");
  f.run("file.open", "{\"path\":" + q(dir / "cut.prism") + "}");
  CHECK(f.last_error == "");
  CHECK(f.logged("끊긴 노드 연결"));
  CHECK(f.ed.scene().has(1) && f.ed.scene().get(1)->children == (std::vector<NodeId>{3, 2}));
  CHECK(f.run("scene.tree")["nodes"][0]["children"].size() == 2);
  // 다시 저장하면 다음부터는 그냥 열린다
  f.run("file.save.as", "{\"path\":" + q(dir / "fixed.prism") + "}");
  Fx g(dir / "home3");
  g.run("file.open", "{\"path\":" + q(dir / "fixed.prism") + "}");
  CHECK(g.last_error == "");
  CHECK(!g.logged("끊긴 노드 연결"));
  fs::remove_all(dir);
}

TEST_CASE("프로젝트: 쓰지 못하면 옛 파일이 남고, .pworld는 바뀐 셀만 쓴다") {
  const fs::path dir = temp_dir();
  Fx f(dir / "home");
  f.run("scene.create", R"({"name":"a","shape":"box","position":[0,0,0]})");
  f.run("file.save.as", "{\"path\":" + q(dir / "p.prism") + "}");
  const std::string old = slurp(dir / "p.prism");
  fs::create_directory(dir / "p.prism.tmp");  // 임시 파일을 만들 수 없게
  std::ofstream(dir / "p.prism.tmp" / "x") << "x";
  f.run("scene.create", R"({"name":"b","shape":"box","position":[5000,0,0]})");
  f.run("file.save");
  CHECK(!f.last_error.empty());
  CHECK(slurp(dir / "p.prism") == old);
  CHECK(f.ed.scene_dirty(f.ed.active_scene()));
  f.run("file.save.as", "{\"path\":" + q(dir / "w.pworld") + "}");
  CHECK(f.last_error == "");
  f.run("scene.create", R"({"name":"c","shape":"box","position":[5001,0,0]})");
  const Json r = f.run("file.save");
  CHECK(r["cells_written"].size() == 1);
  CHECK(r["cells_kept"].size() == 1);
  fs::remove_all(dir);
}

TEST_CASE("프로젝트: 버전 3 씬이 든 예전 파일도 스크립트와 날씨까지 열린다") {
  const fs::path dir = temp_dir();
  {
    Fx f(dir / "home");
    f.run("scene.create", R"({"name":"주인공","shape":"box","components":{"script":{"file":"player.ts"}}})");
    f.run("weather.set", R"({"precipitation":0.6,"temperature":-5})");
    f.run("file.save.as", "{\"path\":" + q(dir / "new.prism") + "}");
    CHECK(f.last_error == "");
  }
  int changed = 0;
  CHECK(rezip(dir / "new.prism", dir / "old.prism", [&](const std::string& n, std::string& t) {
    if (!n.starts_with("scenes/")) return true;
    for (const auto& [a, b] : {std::pair<std::string, std::string>{"\"version\":4", "\"version\":3"}, {"\"precip_kind\":\"auto\"", "\"precip_kind\":\"snow\""}})
      for (size_t p = t.find(a); p != std::string::npos; p = t.find(a, p + b.size())) t.replace(p, a.size(), b), ++changed;
    return true;
  }));
  CHECK(changed >= 2);
  Fx g(dir / "home2");
  g.run("file.open", "{\"path\":" + q(dir / "old.prism") + "}");
  CHECK(g.last_error == "");
  CHECK(g.ed.scene().to_json().stringify().find("\"script\":{\"file\":\"player.ts\"") != std::string::npos);
  CHECK(g.run("weather.get").str("falling") == "snow");
  g.run("weather.set", R"({"temperature":10})");  // 기온과 맞던 눈은 기온을 따라 비로 바뀐다
  CHECK(g.run("weather.get").str("falling") == "rain");
  fs::remove_all(dir);
}

TEST_CASE("프로젝트: 사본 저장은 연 파일과의 이음과 저장 안 됨 표시를 그대로 둔다") {
  const fs::path dir = temp_dir();
  Fx f(dir / "home");
  f.run("scene.create", R"({"shape":"box","name":"상자"})");
  CHECK(!f.run("file.save.as", R"({"path":)" + q(dir / "본.prism") + "}").is_null());
  const std::string name = f.ed.active_scene(), path = f.ed.scene_path(name);
  CHECK(!f.ed.scene_dirty(name));
  f.run("scene.create", R"({"shape":"box","name":"나중 상자"})");
  CHECK(f.ed.scene_dirty(name));
  const std::string before = slurp(dir / "본.prism");
  CHECK(!f.run("file.save.copy", R"({"path":)" + q(dir / "사본.prism") + "}").is_null());
  CHECK(f.ed.scene_dirty(name));
  CHECK_EQ(f.ed.scene_path(name), path);
  CHECK(slurp(dir / "본.prism") == before);
  CHECK(f.run("file.save.copy", R"({"path":)" + q(dir / "사본.pscene") + "}").is_null());  // 프로젝트로만
  // 다른 곳에서 저장 안 한 것으로 연다
  Fx g(dir / "home2");
  const Json r = g.run("file.open", R"({"unsaved":true,"path":)" + q(dir / "사본.prism") + "}");
  CHECK_EQ(r.num("nodes", 0), 2.0);
  CHECK(g.ed.scene_dirty(g.ed.active_scene()));
  CHECK(!g.run("file.save").is_null());
  CHECK(!g.ed.scene_dirty(g.ed.active_scene()));
  std::error_code ec;
  fs::remove_all(dir, ec);
}

TEST_CASE("프로젝트: 적어 둔 작업을 되살리면 씬이 이름 그대로 모두 돌아온다") {
  const fs::path dir = temp_dir();
  std::string error, first;
  {
    Fx f(dir / "home");
    f.run("scene.create", R"({"shape":"box","name":"상자"})");
    f.run("material.create", R"({"name":"빨강","base_color":[1,0,0]})");
    f.run("scene.new", R"({"name":"둘째"})");
    f.run("scene.create", R"({"shape":"sphere","name":"공"})");
    first = f.ed.active_scene();
    CHECK(f.ed.write_work((dir / "work.json").string(), &error));
    CHECK(f.ed.scene_dirty("둘째"));
  }
  {
    Fx f(dir / "home");
    CHECK(f.ed.rescue_work((dir / "work.json").string(), (dir / "살림.prism").string(), &error));
    CHECK_EQ(error, std::string());
  }
  Fx f(dir / "home2");
  const Json r = f.run("file.open", R"({"path":)" + q(dir / "살림.prism") + "}");
  CHECK_EQ(r["scenes"].size(), size_t(2));
  CHECK_EQ(f.ed.active_scene(), first);
  // 깨진 것·없는 것은 까닭을 알린다
  std::ofstream(dir / "bad.json") << "{\"format\":\"prism.work\"";
  CHECK(!f.ed.rescue_work((dir / "bad.json").string(), (dir / "x.prism").string(), &error));
  CHECK(!error.empty());
  std::error_code ec;
  fs::remove_all(dir, ec);
}
