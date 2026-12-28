// 에셋 목록과 프리팹 명령 (C1-8):
// asset.list(폴더·찾기·종류), asset.folder.create, asset.move·asset.rename(id로 잇기 때문에 링크가 남는다), asset.usages(쓰는 곳),
// asset.place(브라우저에서 3D 뷰로 끌어 놓기), prefab.create·prefab.apply(원본에 반영하면 모든 복사본이 따라옴)·
// prefab.revert(덮어쓴 칸을 원본 값으로)·prefab.unpack·prefab.overrides(덮어쓴 칸 목록).
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <set>

#include "editor_impl.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/material.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/prefab.hpp"
#include "prism/editor/state.hpp"

namespace prism::editor {
namespace fs = std::filesystem;
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

Json ids_json(const std::vector<NodeId>& ids) {
  Json a = Json::array();
  for (NodeId id : ids) a.push(double(id));
  return a;
}

std::string lower(std::string s) {
  for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

// 파일이 든 폴더를 라이브러리 뿌리에서 본 길로 ("" 뿌리, 뿌리 밖이면 폴더 경로 그대로)
std::string folder_of(const std::string& file, const std::string& root) {
  if (file.empty()) return "";
  const fs::path dir = fs::path(file).parent_path();
  if (!root.empty()) {
    const fs::path rel = dir.lexically_relative(fs::path(root));
    if (!rel.empty() && *rel.begin() != "..") return rel == "." ? std::string() : rel.generic_string();
  }
  return dir.generic_string();
}

bool safe_folder(const std::string& f) {
  if (f.empty()) return true;
  const fs::path p(f);
  if (p.is_absolute()) return false;
  for (const auto& part : p)
    if (part == ".." || part == ".") return false;
  return true;
}

// 나무에서 메시 에셋 id 모으기
void tree_assets(const Json& t, std::set<std::string>& out) {
  const std::string a = t["components"]["mesh"].str("asset");
  if (!a.empty()) out.insert(a);
  if (t["children"].is_arr())
    for (auto& c : t["children"].arr()) tree_assets(c, out);
}

// 복사본 맨 위 (자기 또는 조상 중 prefab이 있는 가장 가까운 것)
NodeId instance_root(const Scene& sc, NodeId id) {
  for (NodeId at = id; at;) {
    const Node* n = sc.get(at);
    if (!n) return 0;
    if (n->components["prefab"].is_obj()) return at;
    at = n->parent;
  }
  return 0;
}

// 복사본을 원본 나무 꼴로 (맨 위 transform·prefab을 뺀다)
Json instance_tree(const Scene& sc, NodeId inst) {
  Json t = sc.export_subtree(inst);
  Json c = t["components"];
  c.erase("transform");
  c.erase("prefab");
  t.set("components", std::move(c));
  return t;
}

bool same_shape(const Json& a, const Json& b) {
  const Json& ca = a["children"];
  const Json& cb = b["children"];
  if (ca.size() != cb.size()) return false;
  for (size_t i = 0; i < ca.size(); ++i)
    if (!same_shape(ca[i], cb[i])) return false;
  return true;
}

}  // namespace

// 복사본 하나를 원본 old → new로 맞춘다. old와 다르게 바꾼 칸(덮어쓰기)과 덧붙인 자식은 남긴다.
void Editor::Impl::sync_instance(Scene& sc, NodeId inst, const Json& old_tree, const Json& new_tree) {
  struct Ov {
    std::string path, comp, key;
    Json value;
    bool removed = false;
  };
  struct Extra {
    std::string parent;
    Json tree;
  };
  std::vector<Ov> ovs;
  std::vector<Extra> extras;
  std::map<std::string, std::string> names;  // 길 → 바꾼 이름
  const auto paths = prefab_paths(sc, inst);
  bool structure_same = true;
  std::set<std::string> seen;
  for (auto& [id, path] : paths) {
    seen.insert(path);
    const Node* n = sc.get(id);
    const Json* o = tree_at(old_tree, path);
    if (!o) {
      structure_same = false;
      const std::string parent = path.find('/') == std::string::npos ? std::string() : path.substr(0, path.rfind('/'));
      if (tree_at(old_tree, parent)) extras.push_back({parent, sc.export_subtree(id)});
      continue;
    }
    if (n->name != o->str("name")) names[path] = n->name;
    const Json ov = node_overrides(n->components, (*o)["components"], path.empty());
    for (auto& x : ov.arr()) {
      Ov v{path, x.str("component"), x.str("key"), nullptr, false};
      if (v.key.empty()) {
        if (n->components.has(v.comp)) v.value = n->components[v.comp];
        else v.removed = true;
      } else if (n->components[v.comp].has(v.key)) v.value = n->components[v.comp][v.key];
      else v.removed = true;
      ovs.push_back(std::move(v));
    }
  }
  // 원본의 길이 복사본에 모두 있는가
  std::function<void(const Json&, const std::string&)> walk = [&](const Json& t, const std::string& path) {
    if (!seen.count(path)) structure_same = false;
    if (t["children"].is_arr())
      for (size_t i = 0; i < t["children"].size(); ++i)
        walk(t["children"][i], path.empty() ? std::to_string(i) : path + "/" + std::to_string(i));
  };
  walk(old_tree, "");
  const bool in_place = structure_same && same_shape(old_tree, new_tree);

  // 원본 칸 + 덮어쓰기 = 새 컴포넌트
  auto target = [&](const std::string& path, const Json& node_new, const Node& cur) {
    Json comps = node_new["components"].is_obj() ? node_new["components"] : Json::object();
    if (path.empty()) {
      if (node_transform(cur).is_obj()) comps.set("transform", node_transform(cur));
      comps.set("prefab", cur.components["prefab"]);
    }
    for (const Ov& v : ovs) {
      if (v.path != path) continue;
      if (v.key.empty()) {
        if (v.removed) comps.erase(v.comp);
        else comps.set(v.comp, v.value);
      } else if (comps[v.comp].is_obj()) {
        Json c = comps[v.comp];
        if (v.removed) c.erase(v.key);
        else c.set(v.key, v.value);
        comps.set(v.comp, std::move(c));
      }
    }
    return comps;
  };
  auto apply_node = [&](NodeId id, const std::string& path) {
    const Json* nn = tree_at(new_tree, path);
    const Node* cur = sc.get(id);
    if (!nn || !cur) return;
    const Json comps = target(path, *nn, *cur);
    std::vector<std::string> drop;
    for (auto& [k, v] : cur->components.obj())
      if (!comps.has(k)) drop.push_back(k);
    for (const std::string& k : drop) sc.remove_component(id, k);
    for (auto& [k, v] : comps.obj())
      if (!(sc.get(id)->components[k] == v)) sc.set_component(id, k, v);
    const std::string name = names.count(path) ? names[path] : nn->str("name", sc.get(id)->name);
    if (!path.empty() && sc.get(id)->name != name) sc.rename(id, name);
  };

  if (in_place) {
    for (auto& [id, path] : paths) apply_node(id, path);
    return;
  }
  // 다시 짓기: 맨 위는 그대로 두고 자식을 새 나무로
  apply_node(inst, "");
  const std::vector<NodeId> kids = sc.get(inst)->children;
  for (NodeId c : kids) sc.remove(c);
  if (new_tree["children"].is_arr())
    for (auto& c : new_tree["children"].arr()) sc.import_subtree(c, inst);
  for (auto& [id, path] : prefab_paths(sc, inst))
    if (!path.empty()) apply_node(id, path);
  const auto now = prefab_paths(sc, inst);
  for (const Extra& e : extras)
    for (auto& [id, path] : now)
      if (path == e.parent) {
        sc.import_subtree(e.tree, id);
        break;
      }
}

// 에셋 폴더 (작업 폴더의 assets). 메시 창고가 훑는 폴더에 넣어 프리팹·메시를 거기서 찾게 한다.
std::string Editor::Impl::library_dir() {
  const std::string root = asset_dir();
  if (root.empty()) return root;
  const auto& known = mesh_store().folders();
  if (std::find(known.begin(), known.end(), root) == known.end()) {
    std::error_code ec;
    fs::create_directories(root, ec);
    mesh_store().add_folder(root);
  }
  return root;
}

void Editor::Impl::register_library_commands() {
  Editor& E = ed;

  ed.add_component_type({"prefab", "프리팹 복사본",
                         "재사용 원본(프리팹)의 복사본. 원본을 고치면 따라오고, 여기서 바꾼 칸은 덮어쓴 칸으로 남는다",
                         Json::parse(R"J({
    "type":"object","additionalProperties":false,
    "properties":{"id":{"type":"string","pattern":"^[0-9a-f]{32}$","title":"원본 id","x-readonly":true}}})J"),
                         "prism.editor"});

  // ---------------- 목록 ----------------
  def("asset.list", "에셋 목록: 메시·프리팹·재질, 폴더. query는 이름에 든 글자, kind는 종류, folder는 그 폴더만(아래 폴더 포함). folders에는 거르기와 상관없이 모든 폴더가 온다",
      R"J({"type":"object","title":"에셋 목록","x-readonly":true,"x-group":"asset","additionalProperties":false,
          "properties":{"kind":{"type":"string","enum":["all","mesh","prefab","material"],"default":"all","title":"종류"},
                        "query":{"type":"string","maxLength":200,"default":"","title":"찾기"},
                        "folder":{"type":"string","maxLength":400,"title":"폴더 (없으면 모두)"}}})J",
      [this](const Json& a) -> Out {
        const std::string root = library_dir();
        // 밖에서 넣거나 옮긴 파일도 보이게 폴더를 다시 훑는다
        mesh_store().rescan();
        prefab_store().rescan();
        material_store().rescan();
        const std::string kind = a.str("kind", "all"), q = lower(a.str("query"));
        const bool by_folder = a.has("folder");
        const std::string want = a.str("folder");
        Json items = Json::array();
        std::set<std::string> folders;
        auto keep = [&](const std::string& name, const std::string& folder) {
          if (!q.empty() && lower(name).find(q) == std::string::npos) return false;
          if (by_folder && !(folder == want || (!want.empty() && folder.rfind(want + "/", 0) == 0) || want.empty())) return false;
          return true;
        };
        if (kind == "all" || kind == "mesh") {
          std::set<std::string> done;
          auto add_mesh = [&](const std::string& id, const std::string& name, double tris, const std::string& path) {
            const std::string folder = folder_of(path, root);
            folders.insert(folder);
            if (!done.insert(id).second || !keep(name, folder)) return;
            Json e = Json::object();
            e.set("id", id);
            e.set("kind", "mesh");
            e.set("name", name);
            e.set("folder", folder);
            e.set("path", path);
            e.set("triangles", tris);
            items.push(std::move(e));
          };
          for (auto& [id, path] : mesh_store().files()) {
            if (const MeshAsset* m = mesh_store().get(id)) {
              add_mesh(id, m->name, double(m->data.triangles()), path);
              continue;
            }
            Json head;
            if (read_pmesh_head(path, &head)) add_mesh(id, head.str("name"), std::floor(head.num("indices", 0) / 3), path);
          }
          for (const std::string& id : mesh_store().ids())
            if (const MeshAsset* m = mesh_store().get(id)) add_mesh(id, m->name, double(m->data.triangles()), "");
        }
        if (kind == "all" || kind == "material") {
          std::set<std::string> done;
          auto add_mat = [&](const Material& m, const std::string& path) {
            const std::string folder = folder_of(path, root);
            folders.insert(folder);
            if (!done.insert(m.id).second || !keep(m.name, folder)) return;
            Json e = Json::object();
            e.set("id", m.id);
            e.set("kind", "material");
            e.set("name", m.name);
            e.set("folder", folder);
            e.set("path", path);
            Json c = Json::array();
            for (float v : m.base_color) c.push(double(v));
            e.set("color", std::move(c));
            e.set("roughness", double(m.roughness));
            e.set("metallic", double(m.metallic));
            if (!m.base_map.empty()) e.set("base_map", m.base_map);
            e.set("version", double(m.version));
            items.push(std::move(e));
          };
          for (auto& [id, path] : std::map<std::string, std::string, std::less<>>(material_store().files()))
            if (const Material* m = material_store().resolve(id)) add_mat(*m, path);
          for (const std::string& id : material_store().ids())
            if (const Material* m = material_store().get(id)) add_mat(*m, material_store().path_of(id));
        }
        if (kind == "all" || kind == "prefab") {
          std::set<std::string> done;
          auto add_prefab = [&](const Prefab& p, const std::string& path) {
            const std::string folder = folder_of(path, root);
            folders.insert(folder);
            if (!done.insert(p.id).second || !keep(p.name, folder)) return;
            Json e = Json::object();
            e.set("id", p.id);
            e.set("kind", "prefab");
            e.set("name", p.name);
            e.set("folder", folder);
            e.set("path", path);
            size_t count = 0;
            std::function<void(const Json&)> cnt = [&](const Json& t) {
              ++count;
              if (t["children"].is_arr())
                for (auto& c : t["children"].arr()) cnt(c);
            };
            cnt(p.tree);
            e.set("nodes", double(count));
            items.push(std::move(e));
          };
          for (auto& [id, path] : std::map<std::string, std::string, std::less<>>(prefab_store().files()))
            if (const Prefab* p = prefab_store().resolve(id)) add_prefab(*p, path);
          for (const std::string& id : prefab_store().ids())
            if (const Prefab* p = prefab_store().get(id)) add_prefab(*p, prefab_store().path_of(id));
        }
        // folders는 거르기와 상관없이 모두: 폴더 나무와 타일을 한 번에 읽는다
        if (kind != "all") {
          for (const auto& [id, path] : mesh_store().files()) folders.insert(folder_of(path, root));
          for (const auto& [id, path] : material_store().files()) folders.insert(folder_of(path, root));
          for (const auto& [id, path] : prefab_store().files()) folders.insert(folder_of(path, root));
        }
        std::error_code ec;
        if (!root.empty() && fs::is_directory(root, ec))
          for (auto it = fs::recursive_directory_iterator(root, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
            if (it->is_directory(ec)) folders.insert(fs::path(it->path()).lexically_relative(root).generic_string());
        folders.insert("");
        std::vector<Json> sorted(items.arr().begin(), items.arr().end());
        std::stable_sort(sorted.begin(), sorted.end(), [](const Json& x, const Json& y) {
          return x.str("folder") != y.str("folder") ? x.str("folder") < y.str("folder") : x.str("name") < y.str("name");
        });
        Json r = Json::object();
        r.set("root", root);
        Json list = Json::array();
        for (auto& x : sorted) list.push(x);
        r.set("items", std::move(list));
        Json fl = Json::array();
        for (const std::string& f : folders) fl.push(f);
        r.set("folders", std::move(fl));
        return ok(std::move(r));
      });

  def("asset.preview",
      "재질의 바탕색 그림을 줄인 미리보기(PNG 데이터 주소). 처음 부르면 뒤에서 만들기 시작하고 pending에 넣는다: 조금 뒤 같은 id로 다시 부른다. "
      "그림이 없거나 읽지 못하는 재질은 none에 넣는다 (바탕색은 asset.list의 color)",
      R"J({"type":"object","title":"에셋 미리보기","x-readonly":true,"x-group":"asset","additionalProperties":false,"required":["ids"],
          "properties":{"ids":{"type":"array","maxItems":64,"items":{"type":"string","minLength":1,"maxLength":64},"title":"재질 id들"},
                        "size":{"type":"integer","minimum":16,"maximum":256,"default":128,"title":"한 변 (화소)"}}})J",
      [this](const Json& a) -> Out {
        previews.begin();
        Json ready = Json::array(), pending = Json::array(), none = Json::array();
        for (const Json& j : a["ids"].arr()) {
          const Material* m = material_store().resolve(j.as_str());
          ImagePreviewer::Want want;
          if (m) want.path = material_store().resolve_map(*m, m->base_map);
          if (want.path.empty()) {
            none.push(j);
            continue;
          }
          want.tint = m->base_color;
          want.alpha = m->alpha_cutoff > 0 || m->blend;
          want.size = uint32_t(a.num("size", 128));
          std::string url;
          switch (previews.get(want, &url)) {
            case ImagePreviewer::State::Pending: pending.push(j); break;
            case ImagePreviewer::State::Failed: none.push(j); break;
            case ImagePreviewer::State::Ready: {
              Json e = Json::object();
              e.set("id", m->id);
              e.set("url", url);
              ready.push(std::move(e));
            }
          }
        }
        Json r = Json::object();
        r.set("ready", std::move(ready));
        r.set("pending", std::move(pending));
        r.set("none", std::move(none));
        return ok(std::move(r));
      });

  def("asset.folder.create", "에셋 폴더(작업 폴더의 assets 아래)에 새 폴더를 만든다",
      R"J({"type":"object","title":"새 에셋 폴더","x-history":false,"x-group":"asset","additionalProperties":false,"required":["path"],
          "properties":{"path":{"type":"string","minLength":1,"maxLength":400,"title":"폴더 (예: 가구/의자)"}}})J",
      [this](const Json& a) -> Out {
        const std::string root = library_dir();
        if (root.empty()) return err("작업 폴더가 없어 에셋 폴더를 만들 수 없음");
        const std::string f = a.str("path");
        if (!safe_folder(f)) return err("폴더 이름에 .. 이나 절대 경로는 쓸 수 없음");
        std::error_code ec;
        fs::create_directories(fs::path(root) / f, ec);
        if (ec) return err("폴더를 만들지 못함: " + ec.message());
        mesh_store().add_folder(root);
        Json r = Json::object();
        r.set("path", f);
        return ok(std::move(r));
      });

  // 파일로 저장해 두지 않은 것은 먼저 쓴다
  auto file_of = [this](const std::string& id, std::string* kind, std::string* error) -> std::string {
    const std::string root = library_dir();
    if (const MeshAsset* m = mesh_store().resolve(id)) {
      *kind = "mesh";
      std::string p = mesh_store().path_of(id);
      if (p.empty() && !root.empty()) mesh_store().save(*m, root, error, &p);
      return p;
    }
    if (const Prefab* p = prefab_store().resolve(id)) {
      *kind = "prefab";
      std::string path = prefab_store().path_of(id);
      if (path.empty() && !root.empty()) prefab_store().save(*p, root, error, &path);
      return path;
    }
    if (const Material* m = material_store().resolve(id)) {
      *kind = "material";
      std::string path = material_store().path_of(id);
      if (path.empty() && !root.empty()) material_store().save(*m, root, error, &path);
      return path;
    }
    *error = "에셋을 찾지 못함: " + id;
    return {};
  };

  def("asset.move", "에셋을 다른 폴더로 옮긴다. 씬은 id로 잇기 때문에 옮겨도 링크가 남는다",
      R"J({"type":"object","title":"에셋 옮기기","x-history":false,"x-group":"asset","additionalProperties":false,"required":["id","folder"],
          "properties":{"id":{"type":"string","pattern":"^[0-9a-f]{32}$","title":"에셋 id"},
                        "folder":{"type":"string","maxLength":400,"title":"폴더 (빈 글이면 맨 위)"}}})J",
      [this, file_of](const Json& a) -> Out {
        const std::string root = library_dir();
        if (root.empty()) return err("작업 폴더가 없어 옮길 수 없음");
        const std::string f = a.str("folder");
        if (!safe_folder(f)) return err("폴더 이름에 .. 이나 절대 경로는 쓸 수 없음");
        std::string kind, error;
        const std::string from = file_of(a.str("id"), &kind, &error);
        if (from.empty()) return err(error.empty() ? "에셋 파일이 없음" : error);
        const fs::path dir = fs::path(root) / f;
        std::error_code ec;
        fs::create_directories(dir, ec);
        const fs::path to = dir / fs::path(from).filename();
        if (to != fs::path(from)) {
          fs::rename(from, to, ec);
          if (ec) {
            fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
            if (ec) return err("옮기지 못함: " + ec.message());
            fs::remove(from, ec);
          }
        }
        mesh_store().add_folder(root);
        mesh_store().rescan();
        prefab_store().rescan();
        material_store().rescan();
        Json r = Json::object();
        r.set("id", a.str("id"));
        r.set("path", to.generic_string());
        r.set("folder", f);
        return ok(std::move(r));
      });

  def("asset.rename", "에셋 이름을 바꾼다 (파일 이름도). id는 그대로라 씬의 링크가 남는다",
      R"J({"type":"object","title":"에셋 이름 바꾸기","x-history":false,"x-group":"asset","additionalProperties":false,"required":["id","name"],
          "properties":{"id":{"type":"string","pattern":"^[0-9a-f]{32}$","title":"에셋 id"},
                        "name":{"type":"string","minLength":1,"maxLength":200,"title":"새 이름"}}})J",
      [](const Json& a) -> Out {
        const std::string id = a.str("id"), name = a.str("name");
        std::string error;
        if (mesh_store().resolve(id)) {
          if (!mesh_store().rename(id, name, &error)) return err(error);
        } else if (const Prefab* p = prefab_store().resolve(id)) {
          Prefab copy = *p;
          copy.name = name;
          const std::string old = prefab_store().path_of(id);
          prefab_store().put(copy);
          if (!old.empty()) {
            const std::string file = (fs::path(old).parent_path() / pprefab_file_name(copy)).string();
            if (!write_pprefab(file, copy, &error)) return err(error);
            std::error_code ec;
            if (file != old) fs::remove(old, ec);
            prefab_store().rescan();
          }
        } else if (const Material* m = material_store().resolve(id)) {
          Material copy = *m;
          copy.name = name;
          const std::string old = material_store().path_of(id);
          material_store().put(copy);
          if (!old.empty()) {
            const std::string file = (fs::path(old).parent_path() / pmat_file_name(copy)).string();
            if (!write_pmat(file, copy, &error)) return err(error);
            std::error_code ec;
            if (file != old) fs::remove(old, ec);
            material_store().rescan();
          }
        } else
          return err("에셋을 찾지 못함: " + id);
        Json r = Json::object();
        r.set("id", id);
        r.set("name", name);
        return ok(std::move(r));
      });

  def("asset.usages", "에셋을 쓰는 곳: 모든 씬의 노드(메시·프리팹 복사본)와, 그 메시를 담은 프리팹",
      R"J({"type":"object","title":"쓰는 곳 찾기","x-readonly":true,"x-group":"asset","additionalProperties":false,"required":["id"],
          "properties":{"id":{"type":"string","pattern":"^[0-9a-f]{32}$","title":"에셋 id"}}})J",
      [&E](const Json& a) -> Out {
        const std::string id = a.str("id");
        Json nodes = Json::array();
        for (const std::string& name : E.scene_order()) {
          const Scene* sc = E.scene(name);
          if (!sc) continue;
          for (auto& [nid, n] : sc->nodes()) {
            const bool mesh = n.components["mesh"].str("asset") == id;
            const bool inst = n.components["prefab"].str("id") == id;
            bool mat = false;
            if (const Json& ms = n.components["mesh"]["materials"]; ms.is_arr())
              for (auto& x : ms.arr()) mat = mat || (x.is_str() && x.as_str() == id);
            mat = mat || n.components["decal"].str("material") == id;
            if (!mesh && !inst && !mat) continue;
            Json e = Json::object();
            e.set("scene", name);
            e.set("id", double(nid));
            e.set("name", n.name);
            e.set("kind", mesh ? "mesh" : inst ? "prefab" : "material");
            nodes.push(std::move(e));
          }
        }
        Json prefabs = Json::array();
        std::set<std::string> all;
        for (auto& [pid, path] : std::map<std::string, std::string, std::less<>>(prefab_store().files())) all.insert(pid);
        for (const std::string& pid : prefab_store().ids()) all.insert(pid);
        for (const std::string& pid : all)
          if (const Prefab* p = prefab_store().resolve(pid)) {
            std::set<std::string> used;
            tree_assets(p->tree, used);
            if (!used.count(id)) continue;
            Json e = Json::object();
            e.set("id", pid);
            e.set("name", p->name);
            prefabs.push(std::move(e));
          }
        Json r = Json::object();
        r.set("nodes", std::move(nodes));
        r.set("prefabs", std::move(prefabs));
        return ok(std::move(r));
      });

  def("asset.place",
      "에셋을 지금 씬에 놓는다 (에셋 브라우저에서 3D 뷰로 끌어 놓기, 두 번 누르기). position이 있으면 바닥 가운데를 거기에",
      R"J({"type":"object","title":"에셋 놓기","x-group":"asset","additionalProperties":false,"required":["id"],
          "properties":{"id":{"type":"string","pattern":"^[0-9a-f]{32}$","title":"에셋 id"},
                        "position":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"자리 (월드)"},
                        "parent":{"type":"integer","minimum":0,"title":"부모 id"}}})J",
      [this, &E](const Json& a) -> Out {
        Scene& sc = E.scene();
        const std::string id = a.str("id");
        const NodeId parent = NodeId(a.num("parent", 0));
        if (parent && !sc.has(parent)) return err("부모가 없음");
        NodeId made = 0;
        xf::Box local;
        if (const MeshAsset* m = mesh_store().resolve(id)) {
          Json comps = Json::object();
          comps.set("mesh", mesh_component(nullptr, id));
          comps.set("transform", Json::object());
          made = sc.create(m->name.empty() ? std::string("메시") : m->name, parent, std::move(comps));
          local = m->data.bounds();
        } else if (const Prefab* p = prefab_store().resolve(id)) {
          made = sc.import_subtree(p->tree, parent);
          if (made) {
            Json pc = Json::object();
            pc.set("id", id);
            sc.set_component(made, "prefab", std::move(pc));
            MeshData md;
            if (tree_mesh(p->tree, &md)) local = md.bounds();
          }
        } else if (material_store().resolve(id)) {
          return err("재질은 메시 위에 놓는다 (빈 곳에는 놓을 수 없음)");
        } else
          return err("에셋을 찾지 못함: " + id);
        if (!made) return err("놓지 못함");
        if (a["position"].is_arr()) {
          const DVec3 at{a["position"][0].as_num(), a["position"][1].as_num(), a["position"][2].as_num()};
          const DVec3 foot = local.empty() ? DVec3{0, 0, 0} : DVec3{local.center().x, local.lo.y, local.center().z};
          const xf::Affine pw = parent ? node_world(sc, parent) : xf::Affine{};
          xf::Trs t = node_trs(*sc.get(made));
          t.position = xf::inverse(pw).point(at) - foot;
          Json tr = node_transform(*sc.get(made)).is_obj() ? node_transform(*sc.get(made)) : Json::object();
          set_trs(tr, t);
          sc.set_component(made, "transform", std::move(tr));
        }
        E.set_selection({made});
        E.set_label("에셋 놓기: " + sc.get(made)->name);
        Json r = Json::object();
        r.set("id", double(made));
        return ok(std::move(r));
      });

  // ---------------- 프리팹 ----------------
  def("prefab.create",
      "고른 노드(여럿이면 묶어서)를 재사용 원본(프리팹)으로 저장하고, 고른 것은 그 복사본이 된다",
      R"J({"type":"object","title":"프리팹 만들기","x-context":["node"],"x-group":"asset","additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "name":{"type":"string","minLength":1,"maxLength":200,"title":"이름 (없으면 노드 이름)"}}})J",
      [this, &E](const Json& a) -> Out {
        Scene& sc = E.scene();
        auto ids = sc.top_level(ids_or_selection(a));
        if (ids.empty()) return err("프리팹으로 만들 노드가 없음 (고른 것도 없음)");
        NodeId top = ids[0];
        if (ids.size() > 1) {
          Json g = Json::object();
          g.set("ids", ids_json(ids));
          g.set("name", a.str("name", "프리팹"));
          std::string error;
          Json r = E.run("scene.group", g, "editor", &error);
          if (!r.is_obj()) return err(error);
          top = NodeId(r.num("id", 0));
        }
        Prefab p;
        p.name = a.str("name", sc.get(top)->name);
        p.tree = instance_tree(sc, top);
        p.tree.set("name", p.name);
        const Prefab* made = prefab_store().put(std::move(p));
        if (const std::string root = library_dir(); !root.empty()) {
          std::string error;
          if (!prefab_store().save(*made, root, &error)) E.notify("warn", "프리팹 파일을 쓰지 못함: " + error, "prefab.create");
        }
        Json pc = Json::object();
        pc.set("id", made->id);
        sc.set_component(top, "prefab", std::move(pc));
        E.set_selection({top});
        E.set_label("프리팹 만들기: " + made->name);
        Json r = Json::object();
        r.set("id", made->id);
        r.set("node", double(top));
        return ok(std::move(r));
      });

  def("prefab.apply",
      "복사본에서 바꾼 것을 원본(프리팹)에 반영한다. 모든 씬의 다른 복사본이 따라오고, 그쪽에서 덮어쓴 칸은 그대로 남는다",
      R"J({"type":"object","title":"원본에 반영","x-context":["node"],"x-when":{"has":["prefab"],"in":"up"},"x-group":"asset","additionalProperties":false,
          "properties":{"id":{"type":"integer","minimum":1,"title":"복사본(또는 그 안의) 노드 id"}}})J",
      [this, &E](const Json& a) -> Out {
        Scene& sc = E.scene();
        const NodeId given = a.has("id") ? NodeId(a.num("id", 0)) : (E.selection().empty() ? 0 : E.selection().back());
        const NodeId inst = instance_root(sc, given);
        if (!inst) return err("프리팹 복사본이 아님");
        const std::string pid = sc.get(inst)->components["prefab"].str("id");
        const Prefab* p = prefab_store().resolve(pid);
        if (!p) return err("원본 프리팹을 찾지 못함: " + pid);
        for (NodeId s : sc.subtree(inst))
          if (s != inst && sc.get(s)->components["prefab"].str("id") == pid) return err("복사본 안에 같은 프리팹이 들어 있어 반영할 수 없음");
        const Json old_tree = p->tree;
        Prefab next = *p;
        next.tree = instance_tree(sc, inst);
        next.tree.set("name", p->name);
        ++next.version;
        const Prefab* now = prefab_store().put(std::move(next));
        if (const std::string root = library_dir(); !root.empty() || !prefab_store().path_of(pid).empty()) {
          std::string error;
          if (!prefab_store().save(*now, root, &error)) E.notify("warn", "프리팹 파일을 쓰지 못함: " + error, "prefab.apply");
        }
        size_t updated = 0;
        for (const std::string& name : E.scene_order()) {
          Scene* other = E.scene(name);
          if (!other) continue;
          std::vector<NodeId> list;
          for (auto& [nid, n] : other->nodes())
            if (n.components["prefab"].str("id") == pid && !(other == &sc && nid == inst)) list.push_back(nid);
          for (NodeId nid : list)
            if (other->has(nid)) {
              sync_instance(*other, nid, old_tree, now->tree);
              ++updated;
            }
        }
        E.set_label("원본에 반영: " + now->name);
        Json r = Json::object();
        r.set("id", pid);
        r.set("updated", double(updated));
        return ok(std::move(r));
      });

  def("prefab.revert",
      "덮어쓴 칸을 원본 값으로 되돌린다. component·key를 주면 그 칸만, 없으면 그 노드 전부(복사본 맨 위면 아래까지 원본대로)",
      R"J({"type":"object","title":"원본 값으로","x-context":["node"],"x-when":{"has":["prefab"],"in":"up"},"x-group":"asset","additionalProperties":false,
          "properties":{"id":{"type":"integer","minimum":1,"title":"노드 id"},
                        "component":{"type":"string","minLength":1,"title":"컴포넌트"},
                        "key":{"type":"string","minLength":1,"title":"칸"}}})J",
      [this, &E](const Json& a) -> Out {
        Scene& sc = E.scene();
        const NodeId id = a.has("id") ? NodeId(a.num("id", 0)) : (E.selection().empty() ? 0 : E.selection().back());
        const NodeId inst = instance_root(sc, id);
        if (!inst) return err("프리팹 복사본이 아님");
        const Prefab* p = prefab_store().resolve(sc.get(inst)->components["prefab"].str("id"));
        if (!p) return err("원본 프리팹을 찾지 못함");
        const auto paths = prefab_paths(sc, inst);
        const std::string path = paths.at(id);
        const Json* pn = tree_at(p->tree, path);
        if (!pn) return err("원본에 없는 노드 (복사본에서 덧붙인 것)");
        const Json& pc = (*pn)["components"];
        const std::string comp = a.str("component"), key = a.str("key");
        if (!comp.empty()) {
          if (key.empty()) {
            if (pc.has(comp)) sc.set_component(id, comp, pc[comp]);
            else sc.remove_component(id, comp);
          } else {
            Json c = sc.get(id)->components[comp];
            if (!c.is_obj()) return err("컴포넌트가 없음: " + comp);
            if (pc[comp].has(key)) c.set(key, pc[comp][key]);
            else c.erase(key);
            sc.set_component(id, comp, std::move(c));
          }
        } else if (id == inst) {
          sync_instance(sc, inst, instance_tree(sc, inst), p->tree);
        } else {
          Json want = pc.is_obj() ? pc : Json::object();
          std::vector<std::string> drop;
          for (auto& [k, v] : sc.get(id)->components.obj())
            if (!want.has(k)) drop.push_back(k);
          for (auto& k : drop) sc.remove_component(id, k);
          for (auto& [k, v] : want.obj()) sc.set_component(id, k, v);
          sc.rename(id, pn->str("name", sc.get(id)->name));
        }
        E.set_label("원본 값으로");
        return ok();
      });

  def("prefab.unpack", "프리팹 복사본을 보통 노드로 푼다 (원본과의 연결을 끊는다)",
      R"J({"type":"object","title":"프리팹 풀기","x-context":["node"],"x-when":{"has":["prefab"],"in":"up"},"x-group":"asset","additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}}}})J",
      [this, &E](const Json& a) -> Out {
        Scene& sc = E.scene();
        std::vector<NodeId> done;
        for (NodeId id : ids_or_selection(a)) {
          const NodeId inst = instance_root(sc, id);
          if (!inst || std::find(done.begin(), done.end(), inst) != done.end()) continue;
          sc.remove_component(inst, "prefab");
          done.push_back(inst);
        }
        if (done.empty()) return err("고른 것 중 프리팹 복사본이 없음");
        E.set_label("프리팹 풀기");
        Json r = Json::object();
        r.set("ids", ids_json(done));
        return ok(std::move(r));
      });

  def("prefab.overrides", "프리팹 복사본에서 원본과 다르게 바꾼 칸(덮어쓰기)과 덧붙인 노드",
      R"J({"type":"object","title":"덮어쓴 칸","x-readonly":true,"x-group":"asset","additionalProperties":false,
          "properties":{"id":{"type":"integer","minimum":1,"title":"복사본(또는 그 안의) 노드 id"}}})J",
      [&E](const Json& a) -> Out {
        const Scene& sc = E.scene();
        const NodeId id = a.has("id") ? NodeId(a.num("id", 0)) : (E.selection().empty() ? 0 : E.selection().back());
        const NodeId inst = instance_root(sc, id);
        if (!inst) return err("프리팹 복사본이 아님");
        const std::string pid = sc.get(inst)->components["prefab"].str("id");
        const Prefab* p = prefab_store().resolve(pid);
        if (!p) return err("원본 프리팹을 찾지 못함: " + pid);
        Json list = Json::array();
        Json added = Json::array();
        for (auto& [nid, path] : prefab_paths(sc, inst)) {
          const Json* pn = tree_at(p->tree, path);
          const Node* n = sc.get(nid);
          if (!pn) {
            added.push(double(nid));
            continue;
          }
          const Json ovs = node_overrides(n->components, (*pn)["components"], path.empty());
          for (auto& o : ovs.arr()) {
            Json e = o;
            e.set("id", double(nid));
            e.set("path", path);
            list.push(std::move(e));
          }
          if (!path.empty() && n->name != pn->str("name")) {
            Json e = Json::object();
            e.set("id", double(nid));
            e.set("path", path);
            e.set("component", "");
            e.set("key", "name");
            list.push(std::move(e));
          }
        }
        Json r = Json::object();
        r.set("instance", double(inst));
        r.set("prefab", pid);
        r.set("name", p->name);
        r.set("overrides", std::move(list));
        r.set("added", std::move(added));
        return ok(std::move(r));
      });
}

}  // namespace prism::editor
