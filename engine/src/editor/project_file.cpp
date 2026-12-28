// 프로젝트 파일 .prism: 열린 씬과 그 씬이 쓰는 것을 모두 담은 ZIP 하나. 파일 하나만 옮기면 다른 컴퓨터에서 그대로 열린다.
//
//   project.json          {"format":"prism.project","version":1,"id","engine","start","scenes":[{"name","file"}],"game":{앱으로 내보낼 때의 설정}}
//   scenes/<이름>.pscene  한 파일 씬과 같은 꼴
//   assets/<이름>-<내용 해시>.<확장자>  메시(.pmesh)·재질(.pmat)·프리팹(.pprefab)·그림·소리. 같은 내용은 한 번만
//   ui/                   2D 화면 (screens.json과 화면마다 폴더)
//   scripts/              게임 스크립트와 입력 표 (scripts.json과 파일)
//
// JSON 안에서 파일을 가리키는 칸(아래 kFileKeys)은 담을 때 "assets/…"로, 열 때 푼 자리의 경로로 바꾼다.
// 열면 <작업 폴더>/projects/<프로젝트 id>/에 푼다(웹은 저장되지 않는 임시 폴더). 거기 있는 큰 파일은 다시 풀지 않는다.
// 받은 파일은 믿지 않는다: ZIP 층이 이름·링크·크기를 보고, 여기서 씬 나무와 바깥 경로를 본다. 스크립트는 읽기만 하고 돌리지 않는다.
#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <sstream>
#include <utility>

#include "editor_impl.hpp"
#include "file_internal.hpp"
#include "prism/editor/material.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/prefab.hpp"
#include "prism/editor/state.hpp"
#include "prism/image/zip.hpp"

namespace prism::editor {
namespace fs = std::filesystem;
using image::ZipEntry;
using image::ZipReader;
using image::ZipWriter;
namespace {

constexpr int kProjectVersion = 1;
constexpr uint64_t kMaxText = uint64_t(512) << 20;
#if defined(__EMSCRIPTEN__)
constexpr uint64_t kMaxTotal = uint64_t(2) << 30;
#else
constexpr uint64_t kMaxTotal = uint64_t(64) << 30;
#endif

std::string lower_ext(const std::string& path) {
  std::string e = fs::path(path).extension().string();
  for (char& c : e) c = char(std::tolower(static_cast<unsigned char>(c)));
  return e;
}

// 담는 파일의 확장자. 이 밖의 파일은 담지 않는다: 씬이 엉뚱한 파일(열쇠, 문서)을 가리켜도 새어 나가지 않는다
bool media_file(const std::string& path) {
  const std::string e = lower_ext(path);
  for (const char* k : {".png", ".jpg", ".jpeg", ".webp", ".tga", ".bmp", ".hdr", ".exr", ".ktx2", ".dds", ".wav"})
    if (e == k) return true;
  return false;
}

bool hex_id(std::string_view s) {
  return s.size() == 32 && s.find_first_not_of("0123456789abcdef") == std::string_view::npos;
}

// JSON 안에서 파일을 가리키는 칸
constexpr std::string_view kFileKeys[] = {"clip", "sky_image", "base_map", "normal_map", "roughness_map", "metallic_map", "ao_map", "scrape_clip", "roll_clip"};
constexpr std::string_view kFileListKeys[] = {"impact_clips"};

using MapFile = std::function<std::string(const std::string&)>;
void map_files(Json& j, const MapFile& fn) {
  if (j.is_arr()) {
    for (Json& x : j.arr()) map_files(x, fn);
  } else if (j.is_obj()) {
    for (auto& [key, v] : j.obj()) {
      if (v.is_str()) {
        if (std::find(std::begin(kFileKeys), std::end(kFileKeys), key) != std::end(kFileKeys) && media_file(v.as_str()))
          v = fn(v.as_str());
      } else if (v.is_arr() && std::find(std::begin(kFileListKeys), std::end(kFileListKeys), key) != std::end(kFileListKeys)) {
        for (Json& x : v.arr())
          if (x.is_str() && media_file(x.as_str())) x = fn(x.as_str());
      } else {
        map_files(v, fn);
      }
    }
  }
}

// 노드·프리팹 나무·합친 메시의 조각이 가리키는 에셋 id
struct Refs {
  std::set<std::string> meshes, materials, prefabs;
};
void find_refs(const Json& j, Refs& r) {
  if (j.is_arr()) {
    for (const Json& x : j.arr()) find_refs(x, r);
  } else if (j.is_obj()) {
    for (auto& [key, v] : j.obj()) {
      if (v.is_str()) {
        if (key == "asset" && hex_id(v.as_str())) r.meshes.insert(v.as_str());
        if (key == "material" && hex_id(v.as_str())) r.materials.insert(v.as_str());
      } else if (key == "materials" && v.is_arr()) {
        for (const Json& x : v.arr())
          if (x.is_str() && hex_id(x.as_str())) r.materials.insert(x.as_str());
      } else {
        if (key == "prefab" && v.is_obj() && hex_id(v.str("id"))) r.prefabs.insert(v.str("id"));
        find_refs(v, r);
      }
    }
  }
}

// 내용 해시: 8바이트씩 섞는다 (이름을 정하는 데만 쓴다)
struct ContentHash {
  uint64_t h = 0x9e3779b97f4a7c15ull, size = 0;
  void word(uint64_t w) {
    h = (h ^ w) * 0xff51afd7ed558ccdull;
    h ^= h >> 32;
  }
  void add(const char* p, size_t n) {  // 마지막 조각만 8의 배수가 아닐 수 있다
    size += n;
    for (; n >= 8; p += 8, n -= 8) {
      uint64_t w;
      std::memcpy(&w, p, 8);
      word(w);
    }
    if (n) {
      uint64_t w = 0;
      std::memcpy(&w, p, n);
      word(w);
    }
  }
  std::string text() {
    word(size);
    char b[17];
    std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(h));
    return b;
  }
};

int64_t stamp_of(const fs::path& p) {
  std::error_code ec;
  const auto t = fs::last_write_time(p, ec);
  return ec ? 0 : int64_t(t.time_since_epoch().count());
}

// ZIP 안 이름으로 쓸 수 있게 (UTF-8을 글자 가운데서 자르지 않는다)
std::string clean_name(std::string s, const char* fallback) {
  for (char& c : s)
    if (static_cast<unsigned char>(c) < 32 || c == 127 || std::string_view("/\\:*?\"<>|").find(c) != std::string_view::npos) c = '_';
  if (s.size() > 80) {
    size_t n = 80;
    while (n && (static_cast<unsigned char>(s[n]) & 0xc0) == 0x80) --n;
    s.resize(n);
  }
  while (!s.empty() && (s.back() == '.' || s.back() == ' ')) s.pop_back();
  if (s.empty()) s = fallback;
  return image::zip_safe_name(s) ? s : "_" + s;
}

Json material_file(const Material& m) {
  Json j = material_json(m);
  j.set("prism_material", 1);
  return j;
}
Json prefab_file(const Prefab& p) {
  Json j = Json::object();
  j.set("prism_prefab", 1);
  j.set("id", p.id);
  j.set("name", p.name);
  j.set("version", double(p.version));
  j.set("tree", p.tree);
  return j;
}

// 씬 나무가 맞는가: id가 겹치지 않고, 모든 노드가 뿌리에서 꼭 한 번 닿는다 (돌고 도는 나무는 끝없이 돈다)
// links: 틀린 것이 부모와 자식 사이의 끊긴 연결뿐이다 (Scene::relink로 고칠 수 있다)
bool check_scene(const Json& s, std::string* error, bool* links) {
  *links = false;
  auto id_of = [](const Json& j) -> NodeId {
    return j.is_num() && j.as_num() >= 1 && j.as_num() < 4294967295.0 && j.as_num() == double(uint64_t(j.as_num())) ? NodeId(j.as_num()) : 0;
  };
  auto bad = [&](const char* why) {
    *error = why;
    return false;
  };
  if (!s["nodes"].is_arr() || !s["roots"].is_arr()) return bad("nodes나 roots가 없음");
  std::map<NodeId, const Json*> nodes;
  for (const Json& n : s["nodes"].arr()) {
    const NodeId id = n.is_obj() ? id_of(n["id"]) : 0;
    if (!id || !nodes.emplace(id, &n).second) return bad("노드 id가 틀리거나 겹침");
    if (n.has("children") && !n["children"].is_arr()) return bad("자식 목록이 틀림");
  }
  std::set<NodeId> seen;
  struct Todo {
    NodeId id, parent;
    int depth;
  };
  std::vector<Todo> todo;
  for (const Json& r : s["roots"].arr()) todo.push_back({id_of(r), 0, 0});
  while (!todo.empty()) {
    const Todo t = todo.back();
    todo.pop_back();
    const auto it = nodes.find(t.id);
    if (it == nodes.end() && t.parent) *links = true;
    if (it == nodes.end() || !seen.insert(t.id).second || t.depth > 1000) return bad("노드 나무가 맞지 않음");
    if (NodeId(it->second->num("parent", 0)) != t.parent) return bad("노드의 부모가 맞지 않음");
    if ((*it->second)["children"].is_arr())
      for (const Json& c : (*it->second)["children"].arr()) todo.push_back({id_of(c), t.id, t.depth + 1});
  }
  if (seen.size() == nodes.size()) return true;
  *links = true;
  return bad("이어지지 않은 노드가 있음");
}

// 열어도 되는 씬인가. 끊긴 연결은 replace_scene이 고치므로, 고친 뒤에 맞는지를 본다
bool can_open(const Json& s, std::string* error) {
  bool links = false;
  if (check_scene(s, error, &links)) return true;
  if (!links) return false;
  Scene fixed = Scene::from_json(s);
  fixed.relink();
  return check_scene(fixed.to_json(), error, &links);
}

Json strings(const std::set<std::string>& v) {
  Json a = Json::array();
  for (auto& s : v) a.push(s);
  return a;
}

std::string some_names(const std::set<std::string>& v) {
  std::string s;
  size_t n = 0;
  for (auto& x : v) {
    if (n == 5) return s + " 외 " + std::to_string(v.size() - 5) + "개";
    s += (n++ ? ", " : "") + x;
  }
  return s;
}

}  // namespace

std::vector<std::string> file::media_under(Json scene, const std::string& dir) {
  std::set<std::string> found;
  const std::string root = fs::path(dir).generic_string() + "/";
  map_files(scene, [&](const std::string& p) {
    if (fs::path(p).generic_string().rfind(root, 0) == 0) found.insert(fs::path(p).filename().string());
    return p;
  });
  return {found.begin(), found.end()};
}

bool file::is_project_path(const std::string& path) { return lower_ext(path) == ".prism"; }

// ---------------------------------------------------------------- 푼 자리

std::string Editor::Impl::projects_dir() const {
#if !defined(__EMSCRIPTEN__)  // 웹의 작업 폴더는 통째로 IndexedDB에 남으므로 큰 에셋을 풀지 않는다
  if (!data_dir.empty()) return (fs::path(data_dir) / "projects").string();
#endif
  std::error_code ec;
  const fs::path tmp = fs::temp_directory_path(ec);
  return ((ec ? fs::path("/tmp") : tmp) / "prism-projects").string();
}

// 오래 안 쓴 푼 자리를 지운다: 최근 것 셋과 하루 안에 쓴 것, 지금 연 것은 남긴다
void Editor::Impl::prune_projects() {
  std::error_code ec;
  std::vector<std::pair<int64_t, fs::path>> dirs;
  for (auto& e : fs::directory_iterator(projects_dir(), ec)) {
    if (!e.is_directory(ec) || e.is_symlink(ec) || !hex_id(e.path().filename().string())) continue;
    const bool open = std::any_of(projects.begin(), projects.end(), [&](auto& p) { return p.second.dir == e.path().string(); });
    if (!open) dirs.push_back({stamp_of(e.path() / "used"), e.path()});
  }
  std::sort(dirs.begin(), dirs.end(), [](auto& a, auto& b) { return a.first > b.first; });
  const auto day = std::chrono::duration_cast<fs::file_time_type::duration>(std::chrono::hours(24)).count();
  const int64_t now = int64_t(fs::file_time_type::clock::now().time_since_epoch().count());
  for (size_t i = 3; i < dirs.size(); ++i)
    if (now - dirs[i].first > day) fs::remove_all(dirs[i].second, ec);
}

// 앱 id가 있으면 그것, 없으면 프로젝트 id. 내보낸 앱(editor-app/src/export/project.ts)이 정하는 id와 같다
std::string Editor::Impl::saves_dir() {
  if (data_dir.empty()) return {};
  std::string id = plugin_call("game.settings.get").str("id");
  if (id.empty()) {
    const auto f = files.find(ed.playing() ? ed.play().scene : ed.scene().name());
    const auto p = f == files.end() ? projects.end() : projects.find(f->second.path);
    id = p == projects.end() ? "unsaved" : "prism.game.g" + p->second.id.substr(0, 16);
  }
  return (fs::path(data_dir) / "saves" / id).string();
}

Json Editor::Impl::plugin_call(const std::string& name, const Json& args) {
  const CommandResult r = ed.kernel().commands().call(name, args.stringify());
  return r.ok && Json::valid(r.json) ? Json::parse(r.json) : Json(nullptr);
}

// 씬 JSON에 안 들어가지만 프로젝트에는 담기는 것(쓰는 재질·프리팹, 2D 화면)의 지문
uint64_t Editor::Impl::project_extra(const std::string& name) {
  const Scene* sc = ed.scene(name);
  const auto f = files.find(name);
  if (!sc || f == files.end()) return 0;
  const auto p = projects.find(f->second.path);
  if (p == projects.end()) return 0;
  Refs refs;
  for (auto& [id, n] : sc->nodes()) find_refs(n.components, refs);
  std::string text;
  for (const std::string& id : refs.prefabs)
    if (const Prefab* pf = prefab_store().resolve(id)) {
      text += pf->tree.stringify() + pf->name;
      find_refs(pf->tree, refs);
    }
  for (const std::string& id : refs.materials)
    if (const Material* m = material_store().resolve(id)) {
      Json j = material_json(*m);
      j.erase("version");  // 고쳤다 되돌리면 같은 것으로
      text += j.stringify();
    }
  // 화면·스크립트의 글. .ts에서 바꾼 .js는 에디터가 뒤늦게 넣기도 하는 것이라 고친 것으로 세지 않는다
  auto sources = [](const Json& table) {
    std::string t;
    if (table.is_obj())
      for (const auto& [path, body] : table.obj())
        if (!path.ends_with(".js") || !table.has(path.substr(0, path.size() - 2) + "ts")) t += path + '\n' + body.as_str();
    return t;
  };
  if (plugin_call("ui.root.get").str("path") == p->second.ui_dir()) {
    std::string t;
    const Json all = plugin_call("ui.get");
    if (all["screens"].is_arr())
      for (const Json& s : all["screens"].arr())
        t += s.str("name") + '\n' + s.str("entry") + (s.flag("visible", false) ? "\n1\n" : "\n0\n") + sources(s["files"]);
    p->second.ui_hash = content_hash(t);
    p->second.game = plugin_call("game.settings.get");
  }
  if (plugin_call("script.root.get").str("path") == p->second.scripts_dir()) {
    const Json all = plugin_call("script.get");
    p->second.scripts_hash = content_hash(all["input"].stringify() + plugin_call("net.server.get").str("url") + sources(all["files"]));
  }
  return content_hash(text + std::to_string(p->second.ui_hash) + (p->second.scripts_hash ? std::to_string(p->second.scripts_hash) : "") +
                      p->second.game.stringify());
}

// ---------------------------------------------------------------- 저장

std::string Editor::Impl::save_project(const std::string& scene, const std::string& path, Json* result) {
  std::string from = files[scene].path;
  if (from.empty() && projects.count(path) && std::any_of(ed.scene_order_.begin(), ed.scene_order_.end(), [&](auto& n) { return ed.scene_path(n) == path; }))
    from = path;  // 연 프로젝트에 새 씬을 더한다
  const Project* old = nullptr;
  if (auto it = projects.find(from); it != projects.end()) old = &it->second;

  // 담을 씬: 열린 씬 모두. 다른 .prism에 든 씬과, 아무것도 없는 새 씬은 뺀다
  std::vector<std::string> names, own;
  std::set<std::string> left_out;
  for (const std::string& n : ed.scene_order_) {
    const auto f = files.find(n);
    const std::string at = f == files.end() ? std::string() : f->second.path;
    const bool mine = n == scene || at.empty() || at == path || at == from;
    if (!mine && file::is_project_path(at)) {
      left_out.insert(n);
      continue;
    }
    if (n != scene && at.empty() && !ed.scene_dirty(n)) continue;
    names.push_back(n);
    if (mine) own.push_back(n);  // .pscene·.pworld로 연 씬은 사본만 담고 제 파일과 이어 둔다
  }

  Project next;
  const bool same = old && from == path;
  next.id = same ? old->id : new_asset_id();
  next.dir = (fs::path(projects_dir()) / next.id).string();
  std::error_code ec;
  fs::create_directories(next.dir, ec);
  std::ofstream(fs::path(next.dir) / "used", std::ios::trunc) << path;

  // 지난번에 읽거나 쓴 그 파일이면 같은 에셋은 압축된 채로 옮긴다
  ZipReader last;
  const bool reuse = same && old->stamp && stamp_of(path) == old->stamp && last.open(path, nullptr);

  struct Item {
    std::string name, text;
    fs::path file;
  };
  std::vector<Item> assets;
  std::map<std::string, std::string> by_hash;  // 내용 → 이름
  std::set<std::string> missing;
  auto place = [&](const std::string& stem, const std::string& ext, const std::string& hash) {
    auto [it, fresh] = by_hash.try_emplace(hash + ext, "assets/" + clean_name(stem, "asset") + "-" + hash + ext);
    if (fresh) assets.push_back({it->second, {}, {}});
    return std::pair{it->second, fresh};
  };
  auto add_text = [&](const std::string& stem, const std::string& ext, std::string text) {
    ContentHash h;
    h.add(text.data(), text.size());
    const auto [name, fresh] = place(stem, ext, h.text());
    if (fresh) assets.back().text = std::move(text);
    return name;
  };
  auto add_file = [&](const std::string& file) -> std::string {
    const uint64_t size = fs::file_size(file, ec);
    if (ec || !fs::is_regular_file(file, ec)) return {};
    FileHash& c = file_hashes[file];
    const int64_t stamp = stamp_of(file);
    if (c.hash.empty() || c.size != size || c.stamp != stamp) {
      std::ifstream in(file, std::ios::binary);
      std::vector<char> buf(size_t(1) << 20);
      ContentHash h;
      while (in.read(buf.data(), std::streamsize(buf.size())), in.gcount() > 0) h.add(buf.data(), size_t(in.gcount()));
      if (h.size != size) return {};
      c = {size, stamp, h.text()};
    }
    std::string stem = fs::path(file).stem().string();
    // 프로젝트에서 푼 파일이면 이름에 이미 해시가 붙어 있다
    if (const std::string tail = "-" + c.hash; stem.ends_with(tail)) stem.resize(stem.size() - tail.size());
    const auto [name, fresh] = place(stem, lower_ext(file), c.hash);
    if (fresh) assets.back().file = file;
    return name;
  };
  const MapFile pack = [&](const std::string& ref) -> std::string {
    if (std::string name = add_file(ref); !name.empty()) return name;
    const std::string bare = fs::path(ref).filename().string();
    missing.insert(bare);
    return bare;  // 이 컴퓨터의 폴더 이름은 남기지 않는다
  };

  std::vector<Item> scenes;
  Refs refs;
  Json list = Json::array();
  std::set<std::string> used;
  std::string start;
  for (const std::string& n : names) {
    Json j = file::scene_file(ed.scene(n)->to_json());
    find_refs(j, refs);
    map_files(j, pack);
    const std::string base = clean_name(n, "scene");
    std::string entry, key;
    for (int i = 1;; ++i) {
      entry = "scenes/" + base + (i > 1 ? "-" + std::to_string(i) : "") + ".pscene";
      key = entry;
      for (char& c : key) c = char(std::tolower(static_cast<unsigned char>(c)));
      if (used.insert(key).second) break;
    }
    Json s = Json::object();
    s.set("name", n);
    s.set("file", entry);
    list.push(std::move(s));
    if (n == ed.active_ || start.empty()) start = n;
    scenes.push_back({entry, j.stringify(), {}});
  }

  // 에셋이 가리키는 에셋까지 끝까지 따라간다
  std::set<std::string> done;
  for (bool more = true; more;) {
    more = false;
    const Refs now = refs;
    for (const std::string& id : now.prefabs) {
      if (!done.insert("p" + id).second) continue;
      more = true;
      const Prefab* p = prefab_store().resolve(id);
      if (!p) {
        missing.insert("프리팹 " + id.substr(0, 8));
        continue;
      }
      Json j = prefab_file(*p);
      find_refs(j, refs);
      map_files(j, pack);
      add_text(p->name, ".pprefab", j.stringify());
    }
    for (const std::string& id : now.meshes) {
      if (!done.insert("m" + id).second) continue;
      more = true;
      const MeshAsset* a = mesh_store().get(id);
      std::string file = mesh_store().path_of(id);
      Json parts;
      if (!a && !file.empty()) {
        Json head;
        if (read_pmesh_head(file, &head)) parts = head["parts"];
      } else if (a) {
        parts = a->parts;
      }
      find_refs(parts, refs);
      if (!file.empty() && !add_file(file).empty()) continue;
      if (a) add_text(a->name, ".pmesh", encode_pmesh(*a));
      else missing.insert("메시 " + id.substr(0, 8));
    }
    for (const std::string& id : now.materials) {
      if (!done.insert("t" + id).second) continue;
      more = true;
      const Material* m = material_store().resolve(id);
      if (!m) {
        missing.insert("재질 " + id.substr(0, 8));
        continue;
      }
      Material copy = *m;
      for (std::string* map : copy.maps()) {
        if (map->empty()) continue;
        const std::string real = material_store().resolve_map(*m, *map);
        const std::string name = pack(!real.empty() && media_file(real) ? real : *map);
        *map = fs::path(name).filename().string();  // 재질 파일과 같은 폴더
      }
      Json acoustic = copy.acoustic;
      map_files(acoustic, pack);
      copy.acoustic = std::move(acoustic);
      add_text(copy.name, ".pmat", material_file(copy).stringify());
    }
  }

  // 게임 설정: 2D 화면 표처럼 지금 것이 이 프로젝트의 것일 때만 담는다
  next.game = old && plugin_call("ui.root.get").str("path") != old->ui_dir() ? old->game : plugin_call("game.settings.get");
  Json game = next.game;
  if (game.is_obj() && media_file(game.str("icon"))) game.set("icon", pack(game.str("icon")));

  // 2D 화면과 스크립트: 지금 표가 이 프로젝트의 것이면 표를 쓰고, 다른 파일의 것으로 바뀌어 있으면 지난번에 푼 것을 그대로 담는다
  std::vector<Item> screens;
  auto folder = [&](const char* root_get, const char* root_set, bool has, const std::string& to, const std::string& before, const char* index,
                    const std::string& prefix) -> std::string {
    const std::string root = plugin_call(root_get).str("path");
    if (old && root != before && fs::exists(fs::path(before) / index, ec)) {
      if (!same) fs::copy(before, to, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
    } else {
      fs::remove_all(to, ec);
      if (has || root != to) {  // 비어 있어도 폴더는 정한다: 나중에 만든 것이 이 프로젝트에 남게
        Json a = Json::object();
        a.set("path", to);
        a.set("load", false);
        if (plugin_call(root_set, a).is_null() && has) return "쓰지 못함: " + to;
      }
    }
    std::vector<Item> found;
    for (auto it = fs::recursive_directory_iterator(to, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
      if (std::error_code e2; it->is_regular_file(e2) && !it->is_symlink(e2))
        found.push_back({prefix + it->path().lexically_relative(to).generic_string(), {}, it->path()});
    if (found.size() > 1 || has) screens.insert(screens.end(), found.begin(), found.end());  // 하나면 빈 목록 파일뿐
    return {};
  };
  if (std::string e = folder("ui.root.get", "ui.root.set", plugin_call("ui.get")["screens"].size() > 0, next.ui_dir(), old ? old->ui_dir() : "", "screens.json", "ui/"); !e.empty())
    return e;
  const Json scripts = plugin_call("script.get");
  if (std::string e = folder("script.root.get", "script.root.set", scripts["files"].size() + scripts["input"].size() > 0 || !plugin_call("net.server.get").str("url").empty(), next.scripts_dir(),
                             old ? old->scripts_dir() : "", "scripts.json", "scripts/");
      !e.empty())
    return e;
  std::sort(screens.begin(), screens.end(), [](auto& a, auto& b) { return a.name < b.name; });

  // 쓰기: 옆에 다 쓴 뒤 바꿔 넣는다
  Json head = Json::object();
  head.set("format", "prism.project");
  head.set("version", kProjectVersion);
  head.set("id", next.id);
  head.set("engine", PRISM_ENGINE_VERSION);
  head.set("start", start);
  head.set("scenes", std::move(list));
  if (game.is_obj()) head.set("game", std::move(game));
  const fs::path target = path, tmp = path + ".tmp";
  if (target.has_parent_path()) fs::create_directories(target.parent_path(), ec);
  std::string error;
  const bool written = [&] {
    ZipWriter zip;
    if (!zip.open(tmp, &error) || !zip.add("project.json", head.stringify(), &error)) return false;
    for (const auto* group : {&scenes, &assets, &screens})
      for (const Item& it : *group) {
        const ZipEntry* e = reuse && group == &assets ? last.find(it.name) : nullptr;
        if (!(e ? zip.add_raw(*e, last, &error)
                : it.file.empty() ? zip.add(it.name, it.text, &error) : zip.add_file(it.name, it.file, &error)))
          return false;
      }
    return zip.finish(&error);
  }();
  last.close();
  ec.clear();
  if (written) {
    fs::rename(tmp, target, ec);
    if (ec) error = "파일을 바꿔 넣지 못함: " + path;
  }
  if (!written || ec) {
    fs::remove(tmp, ec);
    return error;
  }

  next.stamp = stamp_of(target);
  if (same) {
    next.ui_hash = old->ui_hash;
    next.scripts_hash = old->scripts_hash;
  }
  projects[path] = std::move(next);
  for (const std::string& n : own) {
    SceneFile& f = files[n];
    f.path = path;
    f.cells.clear();
    f.saved = true;
    f.saved_hash = file::scene_content_hash(*ed.scene(n));
    f.saved_extra = project_extra(n);
    hash_cache.erase(n);
  }
  if (std::find(own.begin(), own.end(), ed.active_) != own.end()) ed.mark_saved();

  if (!missing.empty()) ed.notify("warn", "찾지 못해 담지 못한 파일: " + some_names(missing), "file.save");
  if (!left_out.empty()) ed.notify("warn", "다른 프로젝트의 씬이라 담지 않음: " + some_names(left_out), "file.save");
  std::set<std::string> shaders;
  for (auto& e : fs::directory_iterator(ed.shaders().dir(), ec))
    if (e.path().extension() == ".wgsl") shaders.insert(e.path().stem().string());
  if (!shaders.empty())
    ed.notify("warn", "고친 셰이더는 이 컴퓨터의 설정이라 담지 않음: " + some_names(shaders), "file.save");

  Json r = Json::object();
  r.set("scene", scene);
  r.set("path", path);
  Json saved = Json::array();
  for (const std::string& n : names) saved.push(n);
  r.set("scenes", std::move(saved));
  r.set("assets", double(assets.size()));
  r.set("bytes", double(fs::file_size(target, ec)));
  r.set("missing", strings(missing));
  r.set("left_out", strings(left_out));
  r.set("shaders_left_out", strings(shaders));
  *result = std::move(r);
  return {};
}

std::string Editor::Impl::save_copy(const std::string& path, Json* result) {
  if (!file::is_project_path(path)) return "사본은 프로젝트 파일(.prism)로만 쓴다: " + path;
  const std::string root = plugin_call("ui.root.get").str("path"), scripts = plugin_call("script.root.get").str("path");
  // 파일과의 이음을 잠깐 비우면 모든 씬이 이 사본에 담긴다. 쓰고 나서 되돌린다
  auto files_before = std::exchange(files, {});
  auto projects_before = std::exchange(projects, {});
  const uint64_t saved_seq = ed.saved_seq_;
  hash_cache.clear();
  const std::string why = save_project(ed.active_, path, result);
  files = std::move(files_before);
  projects = std::move(projects_before);
  ed.saved_seq_ = saved_seq;
  hash_cache.clear();
  Json a = Json::object();
  a.set("path", root);
  a.set("load", false);
  plugin_call("ui.root.set", a);
  a.set("path", scripts);
  plugin_call("script.root.set", a);
  return why;
}

// ---------------------------------------------------------------- 갑자기 끝날 때를 위한 적어 두기

bool Editor::write_work(const std::string& path, std::string* error) {
  Json j = Json::object();
  j.set("format", "prism.work");
  j.set("version", 1);
  j.set("active", active_);
  Refs refs;
  Json scenes = Json::array(), dirs = Json::array(), materials = Json::array(), prefabs = Json::array();
  for (const std::string& n : scene_order_) {
    Json data = file::scene_file(scene(n)->to_json());
    find_refs(data, refs);
    Json s = Json::object();
    s.set("name", n);
    s.set("data", std::move(data));
    scenes.push(std::move(s));
  }
  for (auto& [file, p] : impl_->projects) dirs.push(p.dir);
  // 재질·프리팹은 고친 판이 메모리에만 있을 수 있어 같이 적는다 (프리팹이 쓰는 재질까지)
  for (const std::string& id : std::set<std::string>(refs.prefabs))
    if (const Prefab* p = prefab_store().resolve(id)) {
      Json f = prefab_file(*p);
      find_refs(f, refs);
      prefabs.push(std::move(f));
    }
  for (const std::string& id : refs.materials)
    if (const Material* m = material_store().resolve(id)) materials.push(material_file(*m));
  j.set("scenes", std::move(scenes));
  j.set("dirs", std::move(dirs));
  j.set("materials", std::move(materials));
  j.set("prefabs", std::move(prefabs));
  j.set("ui", impl_->plugin_call("ui.get"));
  j.set("scripts", impl_->plugin_call("script.get"));
  j.set("game", impl_->plugin_call("game.settings.get"));
  // 다 쓴 뒤 바꿔 넣는다: 쓰다가 죽어도 앞의 것이 남는다
  const fs::path tmp = path + ".tmp";
  std::error_code ec;
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    out << j.stringify();
    if (!out.flush()) {
      if (error) *error = "쓸 수 없음: " + path;
      out.close();
      fs::remove(tmp, ec);
      return false;
    }
  }
  fs::rename(tmp, path, ec);
  if (ec && error) *error = "바꿔 넣지 못함: " + path;
  return !ec;
}

bool Editor::rescue_work(const std::string& path, const std::string& project, std::string* error) {
  std::ifstream in(path, std::ios::binary);
  std::stringstream text;
  text << in.rdbuf();
  if (!in || !Json::valid(text.str())) {
    *error = "적어 둔 작업을 읽을 수 없음";
    return false;
  }
  const Json j = Json::parse(text.str());
  if (j.str("format") != "prism.work" || !j["scenes"].is_arr()) {
    *error = "적어 둔 작업이 아님";
    return false;
  }
  for (const Json& d : j["dirs"].arr())
    if (d.is_str()) mesh_store().add_folder((fs::path(d.as_str()) / "assets").string());
  material_store().rescan();
  prefab_store().rescan();
  // 재질·프리팹은 파일 읽기와 같은 길로 (꼴이 틀린 것은 건너뛴다)
  const std::string tmp = path + ".asset";
  std::error_code ec;
  auto put = [&](const Json& list, auto read) {
    for (const Json& a : list.arr()) {
      std::ofstream(tmp, std::ios::binary | std::ios::trunc) << a.stringify();
      read();
    }
  };
  std::string why;
  put(j["materials"], [&] {
    Material m;
    if (read_pmat(tmp, &m, &why) && !m.id.empty()) material_store().put(std::move(m));
  });
  put(j["prefabs"], [&] {
    Prefab p;
    if (read_pprefab(tmp, &p, &why) && !p.id.empty()) prefab_store().put(std::move(p));
  });
  fs::remove(tmp, ec);
  bool any = false;
  for (const Json& s : j["scenes"].arr()) {
    Json data;
    int from = 0;
    if (!file::scene_from_file(s["data"], &data, &from, &why)) continue;
    const bool reuse = scene(s.str("name")) && !scene_dirty(s.str("name"));  // 켤 때 있는 빈 씬
    const std::string name = reuse ? s.str("name") : file::unique_scene_name(*this, s.str("name", "씬"));
    data.set("name", name);
    if (!reuse) impl_->create_scene(name);
    impl_->replace_scene(name, data);
    if (!any || s.str("name") == j.str("active")) active_ = name;
    any = true;
  }
  if (!any) {
    *error = "적어 둔 작업에 읽을 수 있는 씬이 없음";
    return false;
  }
  for (const auto& [key, command] : {std::pair{"ui", "ui.put"}, std::pair{"scripts", "script.put"}, std::pair{"game", "game.settings.put"}})
    if (j[key].is_obj()) impl_->plugin_call(command, j[key]);
  Json r;
  *error = impl_->save_copy(project, &r);
  return error->empty();
}

// ---------------------------------------------------------------- 열기

std::string Editor::Impl::open_project(const std::string& path, Json* result) {
  ZipReader zip;
  std::string error;
  image::ZipLimits limits;
  limits.total = kMaxTotal;
  if (!zip.open(path, &error, limits)) return error + ": " + path;
  auto read_json = [&](const ZipEntry& e, Json* out) {
    std::string text;
    if (!zip.read_text(e, kMaxText, &text, &error)) return false;
    if (!Json::valid(text)) {
      error = "JSON이 아님: " + e.name;
      return false;
    }
    *out = Json::parse(text);
    return true;
  };

  // 1. 씬까지 다 읽어 본 뒤에야 무엇이든 바꾼다
  const ZipEntry* pj = zip.find("project.json");
  Json head;
  if (!pj) return "프리즘 프로젝트가 아님 (project.json이 없음): " + path;
  if (!read_json(*pj, &head)) return error;
  if (!head.is_obj() || head.str("format") != "prism.project") return "프리즘 프로젝트가 아님: " + path;
  const double version = head.num("version", 0);
  if (version > kProjectVersion) return "이 에디터보다 새 프로젝트 형식이라 열 수 없음. 에디터를 새로 받으세요";
  if (version < 1) return "프로젝트 형식 버전이 없음";
  if (!head["scenes"].is_arr() || !head["scenes"].size()) return "프로젝트에 씬이 없음";
  struct Opened {
    std::string name;
    Json scene;
  };
  std::vector<Opened> scenes;
  Refs before;  // 이미 연 씬이 쓰는 에셋
  for (const std::string& n : ed.scene_order_)
    for (auto& [id, node] : ed.scene(n)->nodes()) find_refs(node.components, before);
  for (const Json& s : head["scenes"].arr()) {
    const std::string file = s.is_obj() ? s.str("file") : std::string();
    const ZipEntry* e = file.starts_with("scenes/") ? zip.find(file) : nullptr;
    if (!e) return "프로젝트에 적힌 씬이 파일에 없음: " + file;
    Json j, scene;
    int from = 0;
    if (!read_json(*e, &j)) return error;
    if (!file::scene_from_file(j, &scene, &from, &error) || !can_open(scene, &error)) return "씬이 깨짐 (" + file + "): " + error;
    std::string name = s.str("name", scene.str("name"));
    if (name.empty() || name.size() > 400) name = "씬";
    scenes.push_back({name, std::move(scene)});
  }

  // 2. 풀 자리
  Project p;
  p.id = head.str("id");
  if (!hex_id(p.id) || std::any_of(projects.begin(), projects.end(), [&](auto& q) { return q.second.id == p.id && q.first != path; }))
    p.id = new_asset_id();  // 같은 프로젝트의 사본을 나란히 열었으면 자리를 나눈다
  p.dir = (fs::path(projects_dir()) / p.id).string();
  prune_projects();
  std::error_code ec;
  const fs::path assets = fs::path(p.dir) / "assets";
  fs::create_directories(assets, ec);
  if (ec) return "프로젝트를 풀 폴더를 만들지 못함: " + assets.string();
#if !defined(__EMSCRIPTEN__)
  if (const auto space = fs::space(assets, ec); !ec && zip.total() + (uint64_t(256) << 20) > space.available + 0ull) {
    uint64_t have = 0;  // 이미 풀어 둔 것은 다시 쓰지 않는다
    for (const ZipEntry& e : zip.entries())
      if (std::error_code e2; e.name.starts_with("assets/") && fs::file_size(fs::path(p.dir) / e.name, e2) == e.size && !e2) have += e.size;
    if (zip.total() - have + (uint64_t(256) << 20) > space.available)
      return "디스크 자리가 모자람 (풀면 " + std::to_string(zip.total() >> 20) + "MB)";
  }
#endif
  std::ofstream(fs::path(p.dir) / "used", std::ios::trunc) << path;

  size_t outside = 0;
  const MapFile unpack = [&](const std::string& ref) -> std::string {
    if (const ZipEntry* e = ref.starts_with("assets/") ? zip.find(ref) : nullptr) return (fs::path(p.dir) / e->name).string();
    const std::string bare = fs::path(ref).filename().string();
    if (bare != ref) ++outside;  // 이 컴퓨터의 다른 파일을 읽게 하지 않는다
    return bare;
  };

  // 3. 에셋. 큰 파일은 이름에 내용 해시가 있으므로 크기가 같으면 다시 풀지 않는다
  std::vector<Material> materials;
  std::vector<Prefab> prefabs;
  for (const ZipEntry& e : zip.entries()) {
    if (!e.name.starts_with("assets/")) continue;
    const std::string ext = lower_ext(e.name);
    const fs::path to = fs::path(p.dir) / e.name;
    if (ext == ".pmat" || ext == ".pprefab") {
      Json j;
      if (!read_json(e, &j)) return error;
      if (!j.is_obj()) return "에셋이 깨짐: " + e.name;
      map_files(j, unpack);
      fs::create_directories(to.parent_path(), ec);
      {
        std::ofstream out(to, std::ios::binary | std::ios::trunc);
        out << j.stringify();
        if (!out) return "쓸 수 없음: " + to.string();
      }
      if (ext == ".pmat") {
        Material m;
        if (!read_pmat(to.string(), &m, &error)) return "에셋이 깨짐: " + e.name;
        materials.push_back(std::move(m));
      } else {
        Prefab pf;
        if (!read_pprefab(to.string(), &pf, &error)) return "에셋이 깨짐: " + e.name;
        prefabs.push_back(std::move(pf));
      }
    } else if (ext == ".pmesh" || media_file(e.name)) {
      if (fs::file_size(to, ec) == e.size && !ec && e.size >= (1u << 16)) continue;
      if (!zip.extract(e, to, &error)) return error;
    }
  }
  fs::remove_all(p.ui_dir(), ec);
  fs::remove_all(p.scripts_dir(), ec);
  for (const ZipEntry& e : zip.entries())
    if ((e.name.starts_with("ui/") || e.name.starts_with("scripts/")) && !zip.extract(e, fs::path(p.dir) / e.name, &error)) return error;

  // 4. 창고. 이미 연 씬이 쓰는 에셋이 다르면 그 씬을 바꾸지 않는다
  mesh_store().add_folder(assets.string());
  material_store().rescan();
  prefab_store().rescan();
  size_t kept = 0;
  auto file_key = [&](const Material& m, const std::string& map) {  // 같은 그림인가: 크기와 앞뒤 내용
    const std::string real = material_store().resolve_map(m, map);
    std::ifstream in(real, std::ios::binary);
    if (real.empty() || !in) return std::string();
    std::vector<char> buf(1 << 16);
    ContentHash h;
    in.read(buf.data(), std::streamsize(buf.size()));
    h.add(buf.data(), size_t(in.gcount()));
    in.clear();
    in.seekg(0, std::ios::end);
    const auto size = in.tellg();
    in.seekg(std::max<std::streamoff>(0, std::streamoff(size) - std::streamoff(buf.size())));
    in.read(buf.data(), std::streamsize(buf.size()));
    h.add(buf.data(), size_t(in.gcount()));
    h.word(uint64_t(std::streamoff(size)));
    return h.text();
  };
  auto same_material = [&](Material a, Material b) {
    Json x = material_json(a), y = material_json(b);
    for (Json* j : {&x, &y}) {
      j->erase("version");
      for (const char* k : Material::kMapKeys) j->erase(k);
    }
    if (!(x == y)) return false;
    for (size_t i = 0; i < Material::kMapKeys.size(); ++i)
      if (file_key(a, *a.maps()[i]) != file_key(b, *b.maps()[i])) return false;
    return true;
  };
  for (Material& m : materials) {
    if (m.id.empty()) continue;
    const Material* have = material_store().resolve(m.id);
    if (have && same_material(*have, m)) continue;
    if (have && before.materials.count(m.id)) ++kept;
    else material_store().put(std::move(m));
  }
  for (Prefab& pf : prefabs) {
    if (pf.id.empty()) continue;
    const Prefab* have = prefab_store().resolve(pf.id);
    if (have && have->tree == pf.tree) continue;
    if (have && before.prefabs.count(pf.id)) ++kept;
    else prefab_store().put(std::move(pf));
  }
  ed.touch_assets();

  // 게임 설정. 없는 예전 파일은 기본값, 값이 틀리면 기본값으로 두고 알린다
  Json game = head["game"].is_obj() ? head["game"] : Json::object();
  if (!game.str("icon").empty()) {
    const std::string icon = unpack(game.str("icon"));
    game.set("icon", icon.find('/') == std::string::npos ? std::string() : icon);  // 담기지 못한 아이콘
  }
  p.game = plugin_call("game.settings.put", game);
  if (p.game.is_null()) {
    p.game = plugin_call("game.settings.put");
    if (!p.game.is_null()) ed.notify("warn", "게임 설정이 맞지 않아 기본값으로 엶", "file.open");
  }

  // 5. 씬
  p.stamp = stamp_of(path);
  zip.close();
  projects[path] = p;
  Json ui = Json::object();
  ui.set("path", p.ui_dir());
  ui.set("load", true);
  plugin_call("ui.root.set", ui);
  ui.set("path", p.scripts_dir());
  plugin_call("script.root.set", ui);  // 읽은 스크립트는 사람이 켤 때까지 막힌다
  std::string start;
  Json names = Json::array();
  double nodes = 0;
  for (Opened& o : scenes) {
    map_files(o.scene, unpack);
    // 켤 때 있던 손대지 않은 빈 씬과 이름이 같으면 그 자리를 이어받는다 (안 그러면 열 때마다 이름에 (2)가 붙는다)
    const bool reuse = ed.scene(o.name) && ed.scene_path(o.name).empty() && !ed.scene_dirty(o.name);
    const std::string name = reuse ? o.name : file::unique_scene_name(ed, o.name);
    if (start.empty() || o.name == head.str("start")) start = name;
    if (SceneDelta* d = reuse && ed.txn_ ? &delta_for(name) : nullptr; d && !d->whole) {
      d->whole = true;
      d->whole_before = ed.scene(name)->to_json();
    }
    o.scene.set("name", name);
    if (!reuse) create_scene(name);
    replace_scene(name, o.scene);
    hash_cache.erase(name);
    SceneFile& f = files[name];
    f = {};
    f.path = path;
    f.saved = true;
    f.saved_hash = file::scene_content_hash(*ed.scene(name));
    f.saved_extra = project_extra(name);
    names.push(name);
    nodes += double(ed.scene(name)->size());
  }
  ed.active_ = start;
  ed.set_selection({});
  if (outside) ed.notify("warn", "프로젝트 밖을 가리키는 파일 " + std::to_string(outside) + "곳은 읽지 않음", "file.open");
  if (kept) ed.notify("warn", "이미 연 씬이 쓰는 재질·프리팹 " + std::to_string(kept) + "개는 프로젝트 것과 달라 지금 것을 그대로 둠", "file.open");
  Json r = Json::object();
  r.set("scene", start);
  r.set("path", path);
  r.set("version", version);
  r.set("nodes", nodes);
  r.set("scenes", std::move(names));
  *result = std::move(r);
  return {};
}

}  // namespace prism::editor
