// 에디터 파일 명령 (C1-7): 씬 저장·열기, 다른 이름으로 저장, 씬 복제, 형식 버전과 예전 파일 바꾸기(백업),
// 셀 폴더 저장(바뀐 셀만 쓴다), 자동 저장과 비정상 종료 뒤 복구.
//
// 파일 꼴 (버전 4: 내리는 것을 기온이 정한다. 3까지는 비·진눈깨비·눈을 따로 적었다):
//   한 파일   {"format":"prism.scene","version":4,"name","next_id","roots","layers","render","environment","audio","nodes":[...]}
//   셀 폴더   <폴더>/scene.json {"format":"prism.world","version":4,"name","next_id","roots","layers","render","environment","audio","cells":["0_0",...]}
//             <폴더>/cells/<cx>_<cz>.json {"format":"prism.cell","version":4,"cell":[cx,cz],"nodes":[...]}
//   render(그리기 설정)·environment(시간대·날씨·바람)·audio(소리 설정)는 있을 때만 쓴다.
//   프로젝트(.prism)는 project_file.cpp. 안의 씬은 위의 한 파일 꼴이다.
//   버전 3    비·진눈깨비·눈을 precip_kind에 따로 적었다. 열면 4로 바꾸고 <파일>.v3.bak 백업을 남긴다.
//   버전 2    render·environment가 없다 (그 값은 기본값). 열면 4로 바꾸고 <파일>.v2.bak 백업을 남긴다.
//   버전 1    {"name","next_id","roots","nodes"} (형식 이름 없음). 열면 4로 바꾸고 <파일>.v1.bak 백업을 남긴다.
// 노드 꼴은 Scene::node_json 그대로다. 셀은 맨 위 노드의 월드 위치로 정하고, 그 아래는 함께 간다.
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#include "editor_impl.hpp"
#include "file_internal.hpp"
#include "prism/editor/material.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/prefab.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/state.hpp"
#include "prism/gfx/environment.hpp"

namespace prism::editor {
namespace fs = std::filesystem;
namespace {
constexpr int kVersion = 4;

Json head(const char* format, const Json& scene) {
  Json j = Json::object();
  j.set("format", format);
  j.set("version", kVersion);
  j.set("name", scene["name"]);
  j.set("next_id", scene["next_id"]);
  j.set("roots", scene["roots"]);
  j.set("layers", scene["layers"].is_arr() ? scene["layers"] : Json::array());
  if (scene["city"].is_obj()) j.set("city", scene["city"]);
  if (scene["render"].is_obj()) j.set("render", scene["render"]);
  if (scene["environment"].is_obj()) j.set("environment", scene["environment"]);
  if (scene["audio"].is_obj()) j.set("audio", scene["audio"]);
  if (scene["physics"].is_obj()) j.set("physics", scene["physics"]);
  return j;
}

// 버전 3까지는 내리는 것을 기온과 따로 적었다. 적힌 종류가 그 기온에서 저절로 내릴 것과 같거나 내리는 것이 없으면
// auto로 바꾸고, 다르면(영상인데 눈 같은 것) 못 박은 채로 두어 연 결과가 같게 한다.
void upgrade_precip(Json* scene) {
  double temperature = 20;  // 환경 기본값(구름 조금)의 기온
  auto fix = [&](Json o, const char* amount) {
    const std::string was = o.str("precip_kind", "rain");
    int kind = 0;
    for (size_t i = 0; i < 3; ++i)
      if (gfx::kPrecipKindNames[i] == was) kind = int(i);
    const double fixed = gfx::snow_share(gfx::PrecipKind(kind), temperature);
    const bool same = o.num(amount, 0) <= 0 || std::abs(fixed - gfx::snow_share(gfx::PrecipKind::Auto, temperature)) < 1e-9;
    o.set("precip_kind", same ? std::string("auto") : was);
    return o;
  };
  if (const Json& env = (*scene)["environment"]; env.is_obj() && env["state"].is_obj()) {
    temperature = env["state"].num("temperature", temperature);
    Json e = env;
    e.set("state", fix(e["state"], "precipitation"));
    scene->set("environment", std::move(e));
  }
  if ((*scene)["render"].is_obj()) scene->set("render", fix((*scene)["render"], "rain"));
}
}  // namespace

namespace file {

// 같은 파일인가: 윈도우의 \\ 와 / 차이, ./ 같은 꼴을 맞춰 본다.
bool same_file(const std::string& a, const std::string& b) {
  if (a == b) return true;
  std::error_code ec;
  if (std::filesystem::equivalent(a, b, ec) && !ec) return true;
  return std::filesystem::path(a).lexically_normal().generic_string() ==
         std::filesystem::path(b).lexically_normal().generic_string();
}

// 씬 JSON(Scene::to_json) → 한 파일 꼴
Json scene_file(const Json& scene) {
  Json j = head("prism.scene", scene);
  j.set("nodes", scene["nodes"]);
  return j;
}

// 저장 안 된 것인지 볼 내용: next_id는 빼고 잰다 (만들고 되돌리면 같은 내용이어야 하므로)
uint64_t scene_content_hash(const Scene& sc) {
  Json j = sc.to_json();
  j.set("next_id", 0);
  return content_hash(j.stringify());
}

// 읽은 파일 → Scene::from_json 꼴. 버전 1이면 *from에 1.
bool scene_from_file(const Json& j, Json* scene, int* from, std::string* error) {
  if (!j.is_obj()) {
    *error = "씬 파일이 JSON 객체가 아님";
    return false;
  }
  const std::string format = j.str("format");
  if (format.empty()) {
    if (!j["nodes"].is_arr() || !j["roots"].is_arr()) {
      *error = "씬 파일이 아님 (format도 nodes·roots도 없음)";
      return false;
    }
    *from = 1;
  } else if (format == "prism.scene") {
    *from = int(j.num("version", 0));
    if (*from > kVersion) {
      *error = "이 에디터보다 새 형식(버전 " + std::to_string(*from) + ")이라 열 수 없음. 에디터를 새로 받으세요";
      return false;
    }
    if (*from < 1) {
      *error = "형식 버전이 없음";
      return false;
    }
  } else {
    *error = "알 수 없는 형식: " + format;
    return false;
  }
  Json s = Json::object();
  s.set("name", j.str("name", "씬"));
  s.set("next_id", j.num("next_id", 1));
  s.set("roots", j["roots"]);
  s.set("nodes", j["nodes"]);
  s.set("layers", j["layers"].is_arr() ? j["layers"] : Json::array());
  if (j["city"].is_obj()) s.set("city", j["city"]);
  if (j["render"].is_obj()) s.set("render", j["render"]);
  if (j["environment"].is_obj()) s.set("environment", j["environment"]);
  if (j["audio"].is_obj()) s.set("audio", j["audio"]);
  if (j["physics"].is_obj()) s.set("physics", j["physics"]);
  if (*from < 4) upgrade_precip(&s);
  *scene = std::move(s);
  return true;
}

std::string unique_scene_name(Editor& E, const std::string& want) {
  if (!E.scene(want)) return want;
  for (int i = 2;; ++i) {
    std::string n = want + " (" + std::to_string(i) + ")";
    if (!E.scene(n)) return n;
  }
}

}  // namespace file

namespace {
using namespace file;

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

constexpr const char* kRecoveryFile = "recovery.json";

bool read_text(const fs::path& path, std::string* out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  std::ostringstream ss;
  ss << in.rdbuf();
  *out = ss.str();
  return bool(in) || in.eof();
}

// 다 쓴 뒤 바꿔 넣는다: 쓰다가 꺼져도 옛 파일이 남는다
bool write_text(const fs::path& path, const std::string& text, std::string* error) {
  std::error_code ec;
  if (path.has_parent_path()) fs::create_directories(path.parent_path(), ec);
  const fs::path tmp = path.string() + ".tmp";
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) {
      if (error) *error = "파일을 쓸 수 없음: " + path.string();
      return false;
    }
    out << text;
    if (!out) {
      if (error) *error = "파일을 다 쓰지 못함: " + path.string();
      return false;
    }
  }
  fs::rename(tmp, path, ec);
  if (ec) {
    fs::remove(path, ec);
    fs::rename(tmp, path, ec);
  }
  if (ec && error) *error = "파일을 바꿔 넣지 못함: " + path.string();
  return !ec;
}

bool is_world_path(const std::string& path) {
  if (path.empty()) return false;
  if (path.back() == '/' || path.back() == '\\') return true;
  if (fs::path(path).extension() == ".pworld") return true;
  std::error_code ec;
  return fs::is_directory(path, ec);
}

Json strings(const std::vector<std::string>& v) {
  Json a = Json::array();
  for (auto& s : v) a.push(s);
  return a;
}

// 셀마다 노드 JSON 묶기 (맨 위 노드의 셀로)
std::map<CellKey, Json> split_cells(const Scene& sc, DVec3 origin) {
  std::map<CellKey, Json> cells;
  for (NodeId root : sc.roots()) {
    Json& arr = cells.try_emplace(node_cell(sc, root, origin), Json::array()).first->second;
    for (NodeId id : sc.subtree(root)) arr.push(sc.node_json(id));
  }
  return cells;
}

Json cell_file(CellKey key, Json nodes) {
  Json j = Json::object();
  j.set("format", "prism.cell");
  j.set("version", kVersion);
  Json c = Json::array();
  c.push(key.cx);
  c.push(key.cz);
  j.set("cell", std::move(c));
  j.set("nodes", std::move(nodes));
  return j;
}

}  // namespace

// ---------------- Editor 쪽 ----------------

uint64_t Editor::Impl::scene_hash(const std::string& name) {
  Scene* sc = ed.scene(name);
  if (!sc) return 0;
  const uint64_t key = ed.seq_ * 1000003ull + ed.pos_;
  HashCache& c = hash_cache[name];
  if (c.key != key) {
    c.key = key;
    c.hash = scene_content_hash(*sc);
    c.extra_key = 0;
  }
  return c.hash;
}

// 프로젝트의 재질·화면이 저장한 뒤 바뀌었는가 (기록이나 창고가 바뀔 때만 다시 잰다)
bool Editor::Impl::project_changed(const std::string& name) {
  const SceneFile& f = files[name];
  if (!projects.count(f.path)) return false;
  scene_hash(name);
  HashCache& c = hash_cache[name];
  const uint64_t key = 1 + material_store().revision() * 1000003ull + prefab_store().revision();
  if (c.extra_key != key) {
    c.extra_key = key;
    c.extra = project_extra(name);
  }
  return c.extra != f.saved_extra;
}

void Editor::set_data_dir(std::string dir) {
  impl_->data_dir = std::move(dir);
  impl_->recovery = false;
  shaders_->set_dir(impl_->data_dir.empty() ? std::string() : (fs::path(impl_->data_dir) / "shaders").string());
  if (impl_->data_dir.empty() || !impl_->recovery_on) return;
  std::error_code ec;
  fs::create_directories(fs::path(impl_->data_dir) / "recovery", ec);
  impl_->recovery = fs::exists(fs::path(impl_->data_dir) / "recovery" / kRecoveryFile, ec);
  if (impl_->recovery) notify("warn", "지난번에 저장하지 않고 끝난 작업이 있음. 파일 메뉴의 '복구'로 다시 열 수 있음", "file");
}

const std::string& Editor::data_dir() const { return impl_->data_dir; }

std::string Editor::default_data_dir() {
  auto env = [](const char* k) -> std::string {
    const char* v = std::getenv(k);
    return v ? std::string(v) : std::string();
  };
  if (auto h = env("PRISM_HOME"); !h.empty()) return h;
#if defined(__EMSCRIPTEN__)
  return "/prism";  // 웹: IndexedDB에 이어 붙인 폴더 (main_web.cpp)
#elif defined(_WIN32)
  if (auto a = env("APPDATA"); !a.empty()) return (fs::path(a) / "Prism").string();
  return {};
#elif defined(__APPLE__)
  if (auto h = env("HOME"); !h.empty()) return (fs::path(h) / "Library" / "Application Support" / "Prism").string();
  return {};
#else
  if (auto x = env("XDG_CONFIG_HOME"); !x.empty()) return (fs::path(x) / "prism").string();
  if (auto h = env("HOME"); !h.empty()) return (fs::path(h) / ".config" / "prism").string();
  return {};
#endif
}

void Editor::use_data_dir(const std::string& dir) {
  if (dir.empty()) return;
  std::error_code ec;
  fs::create_directories(dir, ec);
  set_settings_path((fs::path(dir) / "settings.json").string());
  set_data_dir(dir);
  mesh_store().add_folder((fs::path(dir) / "assets").string());
}

void Editor::set_recovery(bool on) {
  impl_->recovery_on = on;
  if (!on) impl_->recovery = false;
}

bool Editor::recovery_available() const { return impl_->recovery; }

std::string Editor::scene_path(std::string_view scene) const {
  auto it = impl_->files.find(scene);
  return it == impl_->files.end() ? std::string{} : it->second.path;
}

bool Editor::scene_dirty(std::string_view scene) {
  const std::string name(scene);
  Scene* sc = this->scene(name);
  if (!sc) return false;
  auto it = impl_->files.find(name);
  if (it == impl_->files.end() || !it->second.saved) return sc->size() > 0 || !sc->layers().arr().empty() || sc->city().is_obj();
  return impl_->scene_hash(name) != it->second.saved_hash || impl_->project_changed(name);
}

bool Editor::autosave_now(std::string* error) {
  if (impl_->data_dir.empty()) {
    if (error) *error = "자동 저장 폴더가 정해지지 않음";
    return false;
  }
  Json scenes = Json::array();
  for (auto& name : scene_order_) {
    Json s = Json::object();
    s.set("name", name);
    s.set("path", scene_path(name));
    s.set("dirty", scene_dirty(name));
    if (auto p = impl_->projects.find(scene_path(name)); p != impl_->projects.end()) s.set("project", p->second.id);
    s.set("data", scene_file(scene(name)->to_json()));
    scenes.push(std::move(s));
  }
  Json j = Json::object();
  j.set("format", "prism.recovery");
  j.set("version", kVersion);
  j.set("active", active_);
  j.set("scenes", std::move(scenes));
  impl_->last_autosave = now();
  return write_text(fs::path(impl_->data_dir) / "recovery" / kRecoveryFile, j.stringify(), error);
}

bool Editor::autosave_tick() {
  if (impl_->data_dir.empty() || !impl_->recovery_on || playing()) return false;  // 플레이 중 상태는 저장하지 않는다
  const double t = now();
  if (impl_->last_autosave < 0) {
    impl_->last_autosave = t;
    return false;
  }
  const double minutes = settings_.num("autosave_minutes", 5);
  if (minutes <= 0 || t - impl_->last_autosave < minutes * 60.0) return false;
  bool any = false;
  for (auto& name : scene_order_) any = any || scene_dirty(name);
  impl_->last_autosave = t;
  // 복구할 것을 기다리는 동안은 덮어쓰지 않는다
  if (impl_->recovery) return false;
  const fs::path rec = fs::path(impl_->data_dir) / "recovery" / kRecoveryFile;
  std::error_code ec;
  if (!any) {
    fs::remove(rec, ec);  // 다 저장했으면 복구할 것도 없다
    return false;
  }
  std::string error;
  if (!autosave_now(&error)) {
    notify("warn", "자동 저장 실패: " + error, "file");
    return false;
  }
  return true;
}

void Editor::Impl::on_exit() {
  if (data_dir.empty() || !recovery_on || recovery) return;  // 복구를 고르지 않은 채 끝나면 남겨 둔다
  bool any = false;
  for (auto& name : ed.scene_order_) any = any || ed.scene_dirty(name);
  std::error_code ec;
  const fs::path rec = fs::path(data_dir) / "recovery" / kRecoveryFile;
  if (any) {
    // 저장 안 한 채 닫으면 마지막 상태를 남긴다 (다음에 다시 열 수 있게)
    std::string error;
    ed.autosave_now(&error);
  } else {
    fs::remove(rec, ec);
  }
}

// ---------------- 명령 ----------------

void Editor::Impl::register_file_commands() {
  Editor& E = ed;

  // 씬을 path에 쓴다 (한 파일 또는 셀 폴더). 결과에 쓴 셀과 건너뛴 셀.
  auto save_to = [this, &E](const std::string& name, const std::string& path, Json* result) -> std::string {
    Scene* sc = E.scene(name);
    if (!sc) return "없는 씬: " + name;
    const Json whole = sc->to_json();
    SceneFile& f = files[name];
    std::string error;
    Json r = Json::object();
    r.set("scene", name);
    r.set("path", path);
    if (is_world_path(path)) {
      const fs::path dir = path;
      if (f.path != path) f.cells.clear();  // 다른 폴더면 처음부터 다 쓴다
      auto cells = split_cells(*sc, E.world_origin);
      std::vector<std::string> written, kept, removed, keys;
      for (auto& [key, nodes] : cells) {
        const std::string k = key.str();
        keys.push_back(k);
        const std::string text = cell_file(key, std::move(nodes)).stringify();
        const uint64_t h = content_hash(text);
        const fs::path file = dir / "cells" / (k + ".json");
        std::error_code ec;
        auto it = f.cells.find(k);
        if (it != f.cells.end() && it->second == h && fs::exists(file, ec)) {
          kept.push_back(k);
          continue;
        }
        if (!write_text(file, text, &error)) return error;
        f.cells[k] = h;
        written.push_back(k);
      }
      // 비게 된 셀 파일 지우기
      std::error_code ec;
      if (fs::is_directory(dir / "cells", ec))
        for (auto& e : fs::directory_iterator(dir / "cells", ec)) {
          if (e.path().extension() != ".json") continue;
          const std::string k = e.path().stem().string();
          if (std::find(keys.begin(), keys.end(), k) != keys.end()) continue;
          fs::remove(e.path(), ec);
          f.cells.erase(k);
          removed.push_back(k);
        }
      Json manifest = head("prism.world", whole);
      manifest.set("cells", strings(keys));
      if (!write_text(dir / "scene.json", manifest.stringify(), &error)) return error;
      r.set("cells_written", strings(written));
      r.set("cells_kept", strings(kept));
      r.set("cells_removed", strings(removed));
    } else {
      if (!write_text(path, scene_file(whole).stringify(), &error)) return error;
    }
    f.path = path;
    f.saved = true;
    f.saved_hash = scene_content_hash(*sc);
    if (name == E.active_) E.mark_saved();
    *result = std::move(r);
    return {};
  };

  auto save_cmd = [this, &E, save_to](const Json& a) -> Out {
    const std::string name = a.str("scene", E.active_);
    if (!E.scene(name)) return err("없는 씬: " + name);
    std::string path = a.str("path");
    if (path.empty()) path = E.scene_path(name);
    if (path.empty()) {  // 프로젝트를 하나 열어 두고 만든 새 씬은 그 프로젝트에 넣는다
      std::set<std::string> open;
      for (auto& n : E.scene_order_)
        if (const std::string p = E.scene_path(n); projects.count(p)) open.insert(p);
      if (open.size() == 1) path = *open.begin();
    }
    if (path.empty()) return err("처음 저장하는 씬이라 경로가 필요함 (다른 이름으로 저장)");
    Json r;
    const bool project = is_project_path(path);
    std::string error = project ? save_project(name, path, &r) : save_to(name, path, &r);
    if (!error.empty()) return err(error);
    if (!project) {
      store_assets_near(name, path);
      // 프로젝트에서 푼 소리·하늘 그림은 씬 파일 옆으로 가지 않는다
      std::string list;
      for (auto& m : file::media_under(E.scene(name)->to_json(), projects_dir())) list += (list.empty() ? "" : ", ") + m;
      if (!list.empty()) E.notify("warn", "씬 파일에 담기지 않은 소리·하늘 그림: " + list + ". 다른 컴퓨터로 옮기려면 .prism으로 저장하세요", "file.save");
    }
    // 저장했으면 복구 파일은 필요 없다 (다른 씬도 다 저장됐을 때)
    bool any = false;
    for (auto& n : E.scene_order_) any = any || E.scene_dirty(n);
    if (!any && !data_dir.empty() && !recovery) {
      std::error_code ec;
      fs::remove(fs::path(data_dir) / "recovery" / kRecoveryFile, ec);
    }
    E.notify("info", "저장함: " + path, "file.save");
    return ok(std::move(r));
  };

  def("file.save", "파일로 저장한다. path가 없으면 지난번 경로. .prism이면 열린 씬 모두와 쓰는 메시·재질·그림·소리·2D 화면을 파일 하나에 담는다(담지 못한 것은 missing). .pscene은 지금 씬만, .pworld나 폴더 경로면 셀마다 나눠 바뀐 셀만 쓴다",
      R"J({"type":"object","title":"저장","x-history":false,"x-group":"file","additionalProperties":false,
          "properties":{"path":{"type":"string","title":"경로 (.prism 프로젝트, .pscene 씬만, .pworld 셀 폴더)"},
                        "scene":{"type":"string","title":"씬 이름(없으면 지금 씬)"}}})J",
      save_cmd);
  def("file.save.as", "새 경로로 저장한다(.prism 프로젝트, .pscene, .pworld). 그다음부터 저장은 그 경로로 간다",
      R"J({"type":"object","title":"다른 이름으로 저장","x-history":false,"x-group":"file","additionalProperties":false,
          "required":["path"],
          "properties":{"path":{"type":"string","minLength":1,"title":"경로 (.prism 프로젝트, .pscene 씬만, .pworld 셀 폴더)"},
                        "scene":{"type":"string","title":"씬 이름(없으면 지금 씬)"}}})J",
      save_cmd);

  def("file.save.copy", "열린 씬 모두와 쓰는 에셋을 .prism 사본 하나로 쓴다. 지금 연 파일과의 이음과 저장 안 됨 표시는 그대로다",
      R"J({"type":"object","title":"사본 저장","x-history":false,"x-group":"file","additionalProperties":false,"required":["path"],
          "x-ui":"none","x-ui-why":"엔진을 바꿔 켤 때 에디터가 하던 작업을 옮기는 데 쓴다. 사람은 다른 이름으로 저장을 쓴다",
          "properties":{"path":{"type":"string","minLength":1,"title":"경로 (.prism)"}}})J",
      [this](const Json& a) -> Out {
        Json r;
        const std::string why = save_copy(a.str("path"), &r);
        return why.empty() ? ok(std::move(r)) : err(why);
      });

  def("file.open", "프로젝트(.prism, 안의 씬 모두)나 씬 파일(.pscene), 셀 폴더(.pworld)를 새 씬으로 연다. 예전 형식이면 새 형식으로 바꾸고 백업을 남긴다. 되돌리면 닫힌다",
      R"J({"type":"object","title":"열기","x-group":"file","additionalProperties":false,"required":["path"],
          "properties":{"path":{"type":"string","minLength":1,"title":"경로"},
                        "upgrade":{"type":"boolean","default":true,"title":"예전 형식이면 새 형식으로 다시 쓰기(백업 남김)"},
                        "unsaved":{"type":"boolean","default":false,"title":"저장 안 한 것으로 열기 (옮겨 온 작업)"}}})J",
      [this, &E, save_to](const Json& a) -> Out {
        const std::string path = a.str("path");
        // 이미 연 파일이면 그 씬으로
        for (auto& [name, f] : files)
          if (same_file(f.path, path) && E.scene(name)) {
            E.active_ = name;
            E.selection_.clear();
            Json r = Json::object();
            r.set("scene", name);
            r.set("already_open", true);
            return ok(std::move(r));
          }
        if (is_project_path(path)) {
          Json r;
          if (const std::string why = open_project(path, &r); !why.empty()) return err(why);
          if (a.flag("unsaved", false))
            for (auto& n : r["scenes"].arr()) files[n.as_str()].saved = false;
          E.set_label("열기: " + fs::path(path).filename().string());
          return ok(std::move(r));
        }
        use_assets_near(path);
        Json scene;
        int from = 0;
        std::string error, text;
        std::map<std::string, uint64_t> cell_hashes;
        if (is_world_path(path)) {
          const fs::path dir = path;
          if (!read_text(dir / "scene.json", &text) || !Json::valid(text)) return err("셀 폴더의 scene.json을 읽을 수 없음: " + path);
          Json m = Json::parse(text);
          if (m.str("format") != "prism.world") return err("셀 폴더가 아님: " + path);
          from = int(m.num("version", 0));
          if (from > kVersion) return err("이 에디터보다 새 형식(버전 " + std::to_string(from) + ")이라 열 수 없음");
          Json nodes = Json::array();
          for (auto& c : m["cells"].arr()) {
            std::string ct;
            const fs::path file = dir / "cells" / (c.as_str() + ".json");
            if (!read_text(file, &ct) || !Json::valid(ct)) return err("셀 파일을 읽을 수 없음: " + file.string());
            cell_hashes[c.as_str()] = content_hash(ct);
            const Json cell = Json::parse(ct);
            for (auto& n : cell["nodes"].arr()) nodes.push(n);
          }
          scene = Json::object();
          scene.set("name", m.str("name", "씬"));
          scene.set("next_id", m.num("next_id", 1));
          scene.set("roots", m["roots"]);
          scene.set("nodes", std::move(nodes));
          scene.set("layers", m["layers"].is_arr() ? m["layers"] : Json::array());
          if (m["city"].is_obj()) scene.set("city", m["city"]);
          if (m["render"].is_obj()) scene.set("render", m["render"]);
          if (m["environment"].is_obj()) scene.set("environment", m["environment"]);
          if (m["audio"].is_obj()) scene.set("audio", m["audio"]);
          if (m["physics"].is_obj()) scene.set("physics", m["physics"]);
          if (from < 4) upgrade_precip(&scene);
        } else {
          if (!read_text(path, &text)) return err("파일을 읽을 수 없음: " + path);
          if (!Json::valid(text)) return err("JSON이 아님: " + path);
          if (!scene_from_file(Json::parse(text), &scene, &from, &error)) return err(error + ": " + path);
        }
        const std::string name = unique_scene_name(E, scene.str("name", fs::path(path).stem().string()));
        scene.set("name", name);
        create_scene(name);
        replace_scene(name, scene);
        E.active_ = name;
        E.selection_.clear();
        SceneFile& f = files[name];
        f.path = path;
        f.cells = std::move(cell_hashes);
        f.saved = true;
        f.saved_hash = scene_content_hash(*E.scene(name));
        hash_cache.erase(name);
        Json r = Json::object();
        r.set("scene", name);
        r.set("path", path);
        r.set("version", from);
        r.set("nodes", double(E.scene(name)->size()));
        if (from < kVersion && !is_world_path(path) && a.flag("upgrade", true)) {
          // 예전 파일: 백업을 남기고 새 형식으로 다시 쓴다
          const std::string backup = path + ".v" + std::to_string(from) + ".bak";
          std::error_code ec;
          fs::copy_file(path, backup, fs::copy_options::overwrite_existing, ec);
          if (ec) return err("백업을 만들지 못해 바꾸지 않음: " + backup);
          Json saved;
          error = save_to(name, path, &saved);
          if (!error.empty()) return err(error);
          r.set("upgraded", true);
          r.set("backup", backup);
          E.notify("info", "예전 형식(버전 " + std::to_string(from) + ") 파일을 새 형식으로 바꿈. 백업: " + backup, "file.open");
        }
        E.set_label("열기: " + fs::path(path).filename().string());
        return ok(std::move(r));
      });

  def("scene.clone", "씬을 통째로 복제한 새 씬을 만들고 연다 (파일 경로는 따라가지 않음)",
      R"J({"type":"object","title":"씬 복제본 만들기","x-group":"scene","additionalProperties":false,
          "properties":{"name":{"type":"string","minLength":1,"maxLength":80,"title":"새 씬 이름"},
                        "source":{"type":"string","title":"복제할 씬(없으면 지금 씬)"}}})J",
      [this, &E](const Json& a) -> Out {
        const std::string source = a.str("source", E.active_);
        Scene* src = E.scene(source);
        if (!src) return err("없는 씬: " + source);
        // 이름이 겹치면 " (2)"를 붙인다
        const std::string name = unique_scene_name(E, a.has("name") ? a.str("name") : source + " 복제");
        Json j = src->to_json();
        j.set("name", name);
        create_scene(name);
        replace_scene(name, j);
        E.active_ = name;
        E.selection_.clear();
        E.set_label("씬 복제: " + source + " → " + name);
        Json r = Json::object();
        r.set("name", name);
        return ok(std::move(r));
      });

  def("file.status", "씬마다 파일 경로와 저장 안 된 것, 셀 폴더면 셀마다 저장 상태, 자동 저장과 복구",
      R"J({"type":"object","title":"파일 상태","x-readonly":true,"x-group":"file","additionalProperties":false,
          "properties":{"cells":{"type":"boolean","default":false,"title":"지금 씬의 셀마다 상태"}}})J",
      [this, &E](const Json& a) -> Out {
        Json scenes = Json::array();
        for (auto& name : E.scene_order_) {
          Json s = Json::object();
          s.set("name", name);
          s.set("path", E.scene_path(name));
          s.set("dirty", E.scene_dirty(name));
          s.set("active", name == E.active_);
          scenes.push(std::move(s));
        }
        Json r = Json::object();
        r.set("scenes", std::move(scenes));
        if (a.flag("cells", false)) {
          // 셀마다: saved(쓴 것과 같음), changed(바뀜), new(아직 안 씀)
          const SceneFile* f = nullptr;
          if (auto it = files.find(E.active_); it != files.end()) f = &it->second;
          Json cells = Json::array();
          for (auto& [key, nodes] : split_cells(E.scene(), E.world_origin)) {
            Json c = Json::object();
            c.set("cell", key.str());
            c.set("cx", key.cx);
            c.set("cz", key.cz);
            c.set("nodes", double(nodes.size()));
            const uint64_t h = content_hash(cell_file(key, std::move(nodes)).stringify());
            std::string status = "new";
            if (f && is_world_path(f->path)) {
              auto it = f->cells.find(key.str());
              status = it == f->cells.end() ? "new" : it->second == h ? "saved" : "changed";
            } else if (f && f->saved) {
              status = E.scene_dirty(E.active_) ? "changed" : "saved";
            }
            c.set("status", status);
            cells.push(std::move(c));
          }
          r.set("cells", std::move(cells));
        }
        Json auto_save = Json::object();
        auto_save.set("minutes", E.settings_.num("autosave_minutes", 5));
        auto_save.set("dir", data_dir);
        auto_save.set("recovery", recovery);
        r.set("autosave", std::move(auto_save));
        r.set("format_version", kVersion);
        return ok(std::move(r));
      });

  def("file.autosave", "지금 모든 씬을 복구 파일에 써 둔다 (자동 저장과 같은 것)",
      R"J({"type":"object","title":"지금 자동 저장","x-history":false,"x-group":"file","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) -> Out {
        std::string error;
        if (!E.autosave_now(&error)) return err(error);
        return ok();
      });

  def("file.recover", "지난번에 저장하지 않고 끝난 작업을 다시 연다 (복구한 씬은 '(복구)'가 붙고 저장 안 된 상태)",
      R"J({"type":"object","title":"복구","x-history":false,"x-group":"file","additionalProperties":false,"properties":{}})J",
      [this, &E](const Json&) -> Out {
        if (data_dir.empty()) return err("자동 저장 폴더가 정해지지 않음");
        std::string text;
        const fs::path rec = fs::path(data_dir) / "recovery" / kRecoveryFile;
        if (!read_text(rec, &text) || !Json::valid(text)) return err("복구할 작업이 없음");
        Json j = Json::parse(text);
        if (j.str("format") != "prism.recovery") return err("복구 파일이 아님");
        Json opened = Json::array();
        std::string first;
        for (auto& s : j["scenes"].arr()) {
          if (!s.flag("dirty", true) && !s.str("path").empty()) continue;  // 저장돼 있던 씬은 파일에서 열면 된다
          Json scene;
          int from = 0;
          std::string error;
          if (!scene_from_file(s["data"], &scene, &from, &error)) continue;
          const std::string name = unique_scene_name(E, s.str("name", "씬") + " (복구)");
          scene.set("name", name);
          create_scene(name);
          replace_scene(name, scene);
          SceneFile& f = files[name];
          f.path = s.str("path");
          f.saved = false;
          // 프로젝트에서 연 씬이면 풀어 둔 에셋을 다시 잇는다
          if (const std::string id = s.str("project"); id.size() == 32 && id.find_first_not_of("0123456789abcdef") == std::string::npos) {
            Project p;
            p.id = id;
            p.dir = (fs::path(projects_dir()) / id).string();
            std::error_code e2;
            if (fs::is_directory(p.dir, e2)) {
              mesh_store().add_folder((fs::path(p.dir) / "assets").string());
              if (!projects.count(f.path) && fs::exists(fs::path(p.ui_dir()) / "screens.json", e2)) {
                Json ui = Json::object();
                ui.set("path", p.ui_dir());
                ui.set("load", true);
                plugin_call("ui.root.set", ui);
              }
              if (!projects.count(f.path) && fs::exists(fs::path(p.scripts_dir()) / "scripts.json", e2)) {
                Json scripts = Json::object();
                scripts.set("path", p.scripts_dir());
                scripts.set("load", true);
                plugin_call("script.root.set", scripts);
              }
              projects.try_emplace(f.path, std::move(p));
            }
          }
          opened.push(name);
          if (first.empty()) first = name;
        }
        if (!first.empty()) {
          E.active_ = first;
          E.selection_.clear();
        }
        recovery = false;
        std::error_code ec;
        fs::remove(rec, ec);
        E.set_label("복구한 씬 " + std::to_string(opened.size()) + "개");
        Json r = Json::object();
        r.set("scenes", std::move(opened));
        return ok(std::move(r));
      });

  def("file.recover.discard", "지난번에 저장하지 않고 끝난 작업을 버린다",
      R"J({"type":"object","title":"복구 파일 버리기","x-history":false,"x-group":"file","x-irreversible":"저장하지 않은 지난 작업이 사라짐",
          "additionalProperties":false,"properties":{}})J",
      [this](const Json&) -> Out {
        recovery = false;
        if (!data_dir.empty()) {
          std::error_code ec;
          fs::remove(fs::path(data_dir) / "recovery" / kRecoveryFile, ec);
        }
        return ok();
      });

  default_keys["file.save"] = {"Ctrl+S"};
  default_keys["file.save.as"] = {"Ctrl+Shift+S"};
  default_keys["file.open"] = {"Ctrl+O"};
}

}  // namespace prism::editor
