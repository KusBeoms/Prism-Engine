#include "prism/editor/prefab.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <numeric>
#include <sstream>
#include <utility>

#include "prism/editor/geometry.hpp"

namespace prism::editor {
namespace fs = std::filesystem;

// ---------------------------------------------------------------- 창고

PrefabStore& prefab_store() {
  static PrefabStore s;
  return s;
}

const Prefab* PrefabStore::get(std::string_view id) const {
  auto it = items_.find(id);
  return it == items_.end() ? nullptr : &it->second;
}

const Prefab* PrefabStore::put(Prefab p) {
  if (p.id.empty()) p.id = new_asset_id();
  const std::string id = p.id;
  items_.insert_or_assign(id, std::move(p));
  ++revision_;
  ++changes_;
  return &items_.at(id);
}

bool PrefabStore::remove(std::string_view id) {
  auto it = items_.find(id);
  if (it == items_.end()) return false;
  items_.erase(it);
  ++revision_;
  ++changes_;
  return true;
}

std::vector<std::string> PrefabStore::ids() const {
  std::vector<std::string> out;
  for (auto& [id, p] : items_) out.push_back(id);
  return out;
}

void PrefabStore::rescan() {
  const auto before = std::exchange(paths_, {});
  scanned_ = mesh_store().folders();
  for (const std::string& dir : scanned_) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) continue;
    for (auto it = fs::recursive_directory_iterator(dir, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
      if (!it->is_regular_file(ec) || it->path().extension() != ".pprefab") continue;
      Prefab p;
      std::string error;
      if (read_pprefab(it->path().string(), &p, &error) && !p.id.empty()) paths_.insert_or_assign(p.id, it->path().string());
    }
  }
  if (paths_ == before) return;
  ++revision_;
  ++changes_;
}

const std::map<std::string, std::string, std::less<>>& PrefabStore::files() {
  if (scanned_ != mesh_store().folders()) rescan();
  return paths_;
}

std::string PrefabStore::path_of(std::string_view id) {
  files();
  auto it = paths_.find(id);
  if (it == paths_.end()) return {};  // 모르는 id마다 다시 훑지 않는다
  if (fs::exists(it->second)) return it->second;
  rescan();  // 옮겼거나 이름을 바꿨다
  it = paths_.find(id);
  return it == paths_.end() ? std::string{} : it->second;
}

const Prefab* PrefabStore::resolve(std::string_view id) {
  if (const Prefab* p = get(id)) return p;
  const std::string path = path_of(id);
  if (path.empty()) return nullptr;
  Prefab p;
  std::string error;
  if (!read_pprefab(path, &p, &error) || p.id != id) return nullptr;
  const uint64_t was = changes_;
  const Prefab* loaded = put(std::move(p));
  changes_ = was;  // 있던 파일을 읽었을 뿐이다
  return loaded;
}

bool PrefabStore::save(const Prefab& p, const std::string& dir, std::string* error, std::string* path) {
  std::string target = path_of(p.id);
  if (target.empty()) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    target = (fs::path(dir) / pprefab_file_name(p)).string();
  }
  if (!write_pprefab(target, p, error)) return false;
  paths_.insert_or_assign(p.id, target);
  ++revision_;
  ++changes_;
  if (path) *path = target;
  return true;
}

void PrefabStore::clear() {
  items_.clear();
  paths_.clear();
  scanned_.clear();
  ++revision_;
  ++changes_;
}

std::string pprefab_file_name(const Prefab& p) {
  std::string name = p.name.empty() ? std::string("prefab") : p.name;
  for (char& c : name)
    if (std::string_view("/\\:*?\"<>|").find(c) != std::string_view::npos || static_cast<unsigned char>(c) < 32) c = '_';
  return name + "-" + p.id.substr(0, 8) + ".pprefab";
}

bool write_pprefab(const std::string& path, const Prefab& p, std::string* error) {
  Json j = Json::object();
  j.set("prism_prefab", 1);
  j.set("id", p.id);
  j.set("name", p.name);
  j.set("version", double(p.version));
  j.set("tree", p.tree);
  const std::string tmp = path + ".tmp";
  {
    std::ofstream f(tmp, std::ios::binary);
    if (!f) {
      if (error) *error = "파일을 쓸 수 없음: " + path;
      return false;
    }
    f << j.stringify();
    if (!f) {
      if (error) *error = "파일을 다 쓰지 못함: " + path;
      return false;
    }
  }
  std::error_code ec;
  fs::rename(tmp, path, ec);
  if (ec) {
    if (error) *error = "파일을 바꾸지 못함: " + path;
    return false;
  }
  return true;
}

bool read_pprefab(const std::string& path, Prefab* p, std::string* error) {
  std::ifstream f(path, std::ios::binary);
  if (!f) {
    if (error) *error = "파일을 열 수 없음: " + path;
    return false;
  }
  std::stringstream ss;
  ss << f.rdbuf();
  const std::string text = ss.str();
  if (!Json::valid(text)) {
    if (error) *error = "프리팹 파일이 JSON이 아님: " + path;
    return false;
  }
  Json j = Json::parse(text);
  if (!j.is_obj() || j.num("prism_prefab", 0) < 1 || !j["tree"].is_obj()) {
    if (error) *error = "프리팹 파일이 아님: " + path;
    return false;
  }
  p->id = j.str("id");
  p->name = j.str("name");
  p->version = uint64_t(j.num("version", 1));
  p->tree = j["tree"];
  return true;
}

// ---------------------------------------------------------------- 나무와 덮어쓰기

namespace {
void collect_paths(const Scene& sc, NodeId id, const std::string& path, std::map<NodeId, std::string>& out) {
  const Node* n = sc.get(id);
  if (!n) return;
  out[id] = path;
  for (size_t i = 0; i < n->children.size(); ++i)
    collect_paths(sc, n->children[i], path.empty() ? std::to_string(i) : path + "/" + std::to_string(i), out);
}
}  // namespace

std::map<NodeId, std::string> prefab_paths(const Scene& scene, NodeId instance) {
  std::map<NodeId, std::string> out;
  collect_paths(scene, instance, "", out);
  return out;
}

const Json* tree_at(const Json& tree, std::string_view path) {
  const Json* at = &tree;
  size_t pos = 0;
  while (pos < path.size()) {
    size_t slash = path.find('/', pos);
    if (slash == std::string_view::npos) slash = path.size();
    size_t idx = 0;
    for (size_t i = pos; i < slash; ++i) {
      if (path[i] < '0' || path[i] > '9') return nullptr;
      idx = idx * 10 + size_t(path[i] - '0');
    }
    const Json& ch = (*at)["children"];
    if (!ch.is_arr() || idx >= ch.size()) return nullptr;
    at = &ch[idx];
    pos = slash + 1;
  }
  return at;
}

Json node_overrides(const Json& inst, const Json& pre, bool root) {
  Json out = Json::array();
  auto add = [&](const std::string& c, const std::string& k) {
    Json o = Json::object();
    o.set("component", c);
    o.set("key", k);
    out.push(std::move(o));
  };
  auto skip = [&](const std::string& c) { return c == "prefab" || c == "array_item" || (root && c == "transform"); };
  if (inst.is_obj())
    for (auto& [c, v] : inst.obj()) {
      if (skip(c)) continue;
      const Json& p = pre[c];
      if (p.is_null()) {
        add(c, "");
        continue;
      }
      if (!v.is_obj() || !p.is_obj()) {
        if (!(v == p)) add(c, "");
        continue;
      }
      for (auto& [k, x] : v.obj()) {
        if (c == "array" && k == "built") continue;
        if (!(x == p[k])) add(c, k);
      }
      for (auto& [k, x] : p.obj())
        if (!v.has(k) && !(c == "array" && k == "built")) add(c, k);
    }
  if (pre.is_obj())
    for (auto& [c, v] : pre.obj())
      if (!skip(c) && !inst.has(c)) add(c, "");
  return out;
}

namespace {
void tree_mesh_at(const Json& t, const xf::Affine& parent, bool root, MeshData* out) {
  Node n;
  n.components = t["components"].is_obj() ? t["components"] : Json::object();
  const xf::Affine w = root ? parent : parent * node_trs(n).affine();
  if (n.components["mesh"].is_obj()) {
    MeshData m;
    if (node_edit_mesh(n, &m)) {
      std::array<float, 3> tint{0.8f, 0.8f, 0.8f};
      const Json& col = n.components["mesh"]["color"];
      if (col.is_arr() && col.size() == 3)
        for (size_t i = 0; i < 3; ++i) tint[i] = float(col[i].as_num());
      for (MeshMaterial& mt : m.materials)
        for (size_t i = 0; i < 3; ++i) mt.color[i] *= tint[i];
      out->append(m, w);
    }
  }
  if (const Json& ch = t["children"]; ch.is_arr())
    for (auto& c : ch.arr()) tree_mesh_at(c, w, false, out);
}
}  // namespace

bool tree_mesh(const Json& tree, MeshData* out) {
  *out = MeshData{};
  tree_mesh_at(tree, {}, true, out);
  return !out->empty();
}

Thumb make_thumb(const MeshData& mesh, size_t max_triangles) {
  Thumb t;
  const size_t tris = mesh.triangles();
  if (!tris) return t;
  const xf::M3 r = xf::rot_x(25 * xf::kDeg) * xf::rot_y(-35 * xf::kDeg);
  const xf::Box b = mesh.bounds();
  const DVec3 c = b.center();
  auto at = [&](uint32_t v) {
    const auto& p = mesh.positions[v];
    return r * (DVec3{p[0], p[1], p[2]} - c);
  };
  struct Tri {
    float xy[6];
    double depth;
    uint32_t rgba;
  };
  std::vector<Tri> list;
  const size_t step = std::max<size_t>(1, (tris + max_triangles - 1) / max_triangles);
  double extent = 1e-9;
  const DVec3 light = xf::normalize({0.4, 0.75, 0.55});
  for (size_t i = 0; i < tris; i += step) {
    const DVec3 a = at(mesh.indices[i * 3]), bb = at(mesh.indices[i * 3 + 1]), cc = at(mesh.indices[i * 3 + 2]);
    const DVec3 nrm = xf::cross(bb - a, cc - a);
    const double len = xf::length(nrm);
    if (len < 1e-12) continue;
    const DVec3 nn = nrm * (1.0 / len);
    if (nn.z < 0) continue;  // 뒤쪽 면
    Tri tr{};
    const DVec3 pts[3] = {a, bb, cc};
    for (int k = 0; k < 3; ++k) {
      tr.xy[k * 2] = float(pts[k].x);
      tr.xy[k * 2 + 1] = float(-pts[k].y);
      extent = std::max({extent, std::abs(pts[k].x), std::abs(pts[k].y)});
    }
    tr.depth = (a.z + bb.z + cc.z) / 3;
    const auto& mt = mesh.materials.empty() ? MeshMaterial{} : mesh.materials[std::min<size_t>(mesh.material_of(uint32_t(i)), mesh.materials.size() - 1)];
    const double shade = 0.35 + 0.65 * std::max(0.0, xf::dot(nn, light));
    auto ch = [&](float x) { return uint32_t(std::clamp(std::pow(double(x) * shade, 1 / 2.2) * 255.0, 0.0, 255.0)); };
    tr.rgba = ch(mt.color[0]) | (ch(mt.color[1]) << 8) | (ch(mt.color[2]) << 16) | (255u << 24);
    list.push_back(tr);
  }
  std::sort(list.begin(), list.end(), [](const Tri& x, const Tri& y) { return x.depth < y.depth; });
  const float s = float(0.45 / extent);
  for (const Tri& tr : list) {
    for (int k = 0; k < 6; ++k) t.xy.push_back(0.5f + tr.xy[k] * s);
    t.rgba.push_back(tr.rgba);
  }
  return t;
}

}  // namespace prism::editor
