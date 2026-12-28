#include "prism/editor/mesh.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <mutex>
#include <numeric>
#include <random>
#include <sstream>
#include <unordered_map>
#include <utility>

#include "prism/editor/geometry.hpp"

namespace prism::editor {

namespace {

using V3 = std::array<float, 3>;

DVec3 d3(const V3& v) { return {double(v[0]), double(v[1]), double(v[2])}; }
V3 f3(DVec3 v) { return {float(v.x), float(v.y), float(v.z)}; }

}  // namespace

xf::Box MeshData::bounds() const {
  xf::Box b;
  for (const V3& p : positions) b.add(d3(p));
  return b;
}

void MeshData::normalize_subs() {
  if (materials.empty()) materials.push_back({"기본", {0.8f, 0.8f, 0.8f}, {}});
  if (subs.empty() && !indices.empty()) subs.push_back({0, uint32_t(indices.size()), 0});
  for (Sub& s : subs)
    if (s.material >= materials.size()) s.material = 0;
}

void MeshData::compute_normals() {
  std::vector<DVec3> acc(positions.size());
  for (size_t i = 0; i + 2 < indices.size(); i += 3) {
    const uint32_t a = indices[i], b = indices[i + 1], c = indices[i + 2];
    if (a >= positions.size() || b >= positions.size() || c >= positions.size()) continue;
    const DVec3 n = xf::cross(d3(positions[b]) - d3(positions[a]), d3(positions[c]) - d3(positions[a]));  // 넓이로 무게
    acc[a] = acc[a] + n;
    acc[b] = acc[b] + n;
    acc[c] = acc[c] + n;
  }
  normals.resize(positions.size());
  for (size_t i = 0; i < acc.size(); ++i) {
    const double l = xf::length(acc[i]);
    normals[i] = l > 1e-20 ? f3(acc[i] * (1.0 / l)) : V3{0, 1, 0};
  }
}

void MeshData::flip() {
  for (size_t i = 0; i + 2 < indices.size(); i += 3) std::swap(indices[i + 1], indices[i + 2]);
  for (V3& n : normals) n = {-n[0], -n[1], -n[2]};
}

int MeshData::morph(std::string_view name) const {
  for (size_t i = 0; i < morphs.size(); ++i)
    if (morphs[i].name == name) return int(i);
  return -1;
}

bool MeshData::apply_morphs(const std::vector<float>& amount, std::vector<V3>* p, std::vector<V3>* n) const {
  bool any = false;
  const bool nor = n && n->size() == positions.size();
  for (size_t i = 0; i < morphs.size() && i < amount.size(); ++i) {
    const float w = amount[i];
    if (w == 0) continue;
    any = true;
    const Morph& m = morphs[i];
    for (size_t k = 0; k < m.verts.size(); ++k)
      for (size_t c = 0; c < 3; ++c) {
        (*p)[m.verts[k]][c] += m.delta[k][c] * w;
        if (nor) (*n)[m.verts[k]][c] += m.delta[k][c + 3] * w;
      }
  }
  if (any && nor)
    for (size_t i = 0; i < morphs.size() && i < amount.size(); ++i)
      if (amount[i] != 0)
        for (uint32_t v : morphs[i].verts) {
          V3& q = (*n)[v];
          const float l = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
          if (l > 1e-9f) q = {q[0] / l, q[1] / l, q[2] / l};
        }
  return any;
}

void MeshData::transform(const xf::Affine& a) {
  for (V3& p : positions) p = f3(a.point(d3(p)));
  const xf::M3 nm = xf::inverse(a.l).transposed();
  for (Morph& m : morphs)
    for (size_t k = 0; k < m.verts.size(); ++k) {
      std::array<float, 6>& d = m.delta[k];
      const V3 p = f3(a.l * d3({d[0], d[1], d[2]}));
      V3 q = f3(nm * d3({d[3], d[4], d[5]}));
      // 법선 차이는 옮긴 뒤 길이 1로 맞춘 법선에 얹히므로 같은 비율로 줄인다
      if (m.verts[k] < normals.size()) {
        const double l = xf::length(nm * d3(normals[m.verts[k]]));
        if (l > 1e-12) q = {float(q[0] / l), float(q[1] / l), float(q[2] / l)};
      }
      d = {p[0], p[1], p[2], q[0], q[1], q[2]};
    }
  for (V3& n : normals) n = f3(xf::normalize(nm * d3(n)));
  if (xf::det(a.l) < 0)
    for (size_t i = 0; i + 2 < indices.size(); i += 3) std::swap(indices[i + 1], indices[i + 2]);
}

std::pair<uint32_t, uint32_t> MeshData::append(const MeshData& other_in, const xf::Affine& a,
                                                const std::vector<std::string>* other_tags,
                                                std::vector<std::string>* tags) {
  MeshData other = other_in;
  other.normalize_subs();
  if (other.normals.size() != other.positions.size()) other.compute_normals();
  other.transform(a);
  if (!positions.empty()) normalize_subs();  // 빈 메시에는 안 쓰는 기본 재질을 끼우지 않는다
  if (normals.size() != positions.size()) compute_normals();
  const bool uv = !uvs.empty() || !other.uvs.empty();
  if (uv) {
    uvs.resize(positions.size(), {0, 0});
    other.uvs.resize(other.positions.size(), {0, 0});
  }
  const bool col = !colors.empty() || !other.colors.empty();
  if (col) {
    colors.resize(positions.size(), {1, 1, 1});
    other.colors.resize(other.positions.size(), {1, 1, 1});
  }
  const uint32_t base = uint32_t(positions.size());
  const uint32_t first = uint32_t(indices.size());
  positions.insert(positions.end(), other.positions.begin(), other.positions.end());
  normals.insert(normals.end(), other.normals.begin(), other.normals.end());
  if (uv) uvs.insert(uvs.end(), other.uvs.begin(), other.uvs.end());
  if (col) colors.insert(colors.end(), other.colors.begin(), other.colors.end());
  // 재질: 이름·색·그림이 같으면 같이 쓴다
  std::vector<uint32_t> remap(other.materials.size());
  for (size_t m = 0; m < other.materials.size(); ++m) {
    const MeshMaterial& om = other.materials[m];
    const std::string tag = other_tags && m < other_tags->size() ? (*other_tags)[m] : std::string();
    if (tags) tags->resize(materials.size());
    uint32_t found = uint32_t(materials.size());
    for (size_t k = 0; k < materials.size(); ++k)
      if (materials[k].name == om.name && materials[k].color == om.color && materials[k].texture == om.texture &&
          (!tags || (*tags)[k] == tag))
        found = uint32_t(k);
    if (found == materials.size()) {
      materials.push_back(om);
      if (tags) tags->push_back(tag);
    }
    remap[m] = found;
  }
  for (const Sub& s : other.subs) {
    Sub n{uint32_t(indices.size()), s.count, remap[s.material]};
    for (uint32_t i = 0; i < s.count; ++i) indices.push_back(other.indices[s.first + i] + base);
    // 바로 앞 슬롯과 재질이 같으면 잇는다
    if (!subs.empty() && subs.back().material == n.material && subs.back().first + subs.back().count == n.first)
      subs.back().count += n.count;
    else
      subs.push_back(n);
  }
  return {first, uint32_t(indices.size()) - first};
}

uint32_t MeshData::material_of(uint32_t triangle) const {
  const uint32_t at = triangle * 3;
  for (const Sub& s : subs)
    if (at >= s.first && at < s.first + s.count) return s.material;
  return 0;
}

MeshData MeshData::subset(const std::vector<uint32_t>& tris) const {
  MeshData out;
  out.materials = materials;
  if (out.materials.empty()) out.materials.push_back({"기본", {0.8f, 0.8f, 0.8f}, {}});
  std::unordered_map<uint32_t, uint32_t> remap;
  auto vert = [&](uint32_t v) {
    auto [it, fresh] = remap.emplace(v, uint32_t(out.positions.size()));
    if (fresh) {
      out.positions.push_back(positions[v]);
      if (v < normals.size()) out.normals.push_back(normals[v]);
      if (v < uvs.size()) out.uvs.push_back(uvs[v]);
      if (v < colors.size()) out.colors.push_back(colors[v]);
    }
    return it->second;
  };
  // 재질 순서대로 모은다
  std::map<uint32_t, std::vector<uint32_t>> by_mat;
  for (uint32_t t : tris)
    if (size_t(t) * 3 + 2 < indices.size()) by_mat[material_of(t)].push_back(t);
  for (auto& [mat, list] : by_mat) {
    Sub s{uint32_t(out.indices.size()), 0, mat};
    for (uint32_t t : list)
      for (int k = 0; k < 3; ++k) out.indices.push_back(vert(indices[size_t(t) * 3 + size_t(k)]));
    s.count = uint32_t(out.indices.size()) - s.first;
    out.subs.push_back(s);
  }
  if (out.normals.size() != out.positions.size()) out.normals.clear();
  if (out.uvs.size() != out.positions.size()) out.uvs.clear();
  if (out.colors.size() != out.positions.size()) out.colors.clear();
  // 안 쓰는 재질을 뺀다
  std::vector<uint32_t> used;
  for (const Sub& s : out.subs)
    if (std::find(used.begin(), used.end(), s.material) == used.end()) used.push_back(s.material);
  std::vector<MeshMaterial> mats;
  for (uint32_t m : used) mats.push_back(out.materials[m]);
  for (Sub& s : out.subs) s.material = uint32_t(std::find(used.begin(), used.end(), s.material) - used.begin());
  out.materials = std::move(mats);
  if (out.materials.empty()) out.materials.push_back({"기본", {0.8f, 0.8f, 0.8f}, {}});
  return out;
}

std::vector<std::vector<uint32_t>> MeshData::loose_parts(double weld) const {
  // 같은 자리의 정점을 하나로 (격자에 담아 찾는다)
  const size_t n = positions.size();
  std::vector<uint32_t> canon(n);
  std::map<std::array<int64_t, 3>, uint32_t> grid;
  const double inv = 1.0 / std::max(weld, 1e-12);
  for (size_t i = 0; i < n; ++i) {
    const std::array<int64_t, 3> key{int64_t(std::llround(double(positions[i][0]) * inv)),
                                     int64_t(std::llround(double(positions[i][1]) * inv)),
                                     int64_t(std::llround(double(positions[i][2]) * inv))};
    canon[i] = grid.emplace(key, uint32_t(i)).first->second;
  }
  // 합집합 찾기
  std::vector<uint32_t> parent(n);
  std::iota(parent.begin(), parent.end(), 0u);
  auto find = [&](uint32_t x) {
    while (parent[x] != x) x = parent[x] = parent[parent[x]];
    return x;
  };
  auto unite = [&](uint32_t a, uint32_t b) {
    a = find(a);
    b = find(b);
    if (a != b) parent[std::max(a, b)] = std::min(a, b);
  };
  for (size_t i = 0; i + 2 < indices.size(); i += 3) {
    unite(canon[indices[i]], canon[indices[i + 1]]);
    unite(canon[indices[i]], canon[indices[i + 2]]);
  }
  std::map<uint32_t, std::vector<uint32_t>> parts;
  for (size_t t = 0; t * 3 + 2 < indices.size(); ++t) parts[find(canon[indices[t * 3]])].push_back(uint32_t(t));
  std::vector<std::vector<uint32_t>> out;
  for (auto& [root, tris] : parts) out.push_back(std::move(tris));
  return out;
}

std::vector<std::pair<uint32_t, std::vector<uint32_t>>> MeshData::material_parts() const {
  std::map<uint32_t, std::vector<uint32_t>> m;
  for (size_t t = 0; t * 3 + 2 < indices.size(); ++t) m[material_of(uint32_t(t))].push_back(uint32_t(t));
  return {m.begin(), m.end()};
}

bool node_edit_mesh(const Node& node, MeshData* out) {
  const Json& m = node.components["mesh"];
  if (!m.is_obj()) return false;
  const std::string asset = m.str("asset");
  if (!asset.empty()) {
    const MeshAsset* a = mesh_store().resolve(asset);
    if (!a) return false;
    *out = a->data;
  } else {
    *out = MeshData::from_primitive(m.str("shape", "box"), {1, 1, 1});
  }
  out->transform(shape_local(node));
  return true;
}

MeshTopology mesh_topology(const MeshData& m, double weld) {
  MeshTopology t;
  const double inv = 1.0 / std::max(weld, 1e-12);
  std::map<std::array<int64_t, 3>, uint32_t> grid;
  t.vert_of.resize(m.positions.size());
  for (size_t i = 0; i < m.positions.size(); ++i) {
    const auto& p = m.positions[i];
    const std::array<int64_t, 3> key{int64_t(std::llround(double(p[0]) * inv)), int64_t(std::llround(double(p[1]) * inv)),
                                     int64_t(std::llround(double(p[2]) * inv))};
    auto [it, fresh] = grid.emplace(key, uint32_t(t.verts.size()));
    if (fresh) t.verts.push_back({double(p[0]), double(p[1]), double(p[2])});
    t.vert_of[i] = it->second;
  }
  std::set<std::array<uint32_t, 2>> seen;
  for (size_t i = 0; i + 2 < m.indices.size(); i += 3) {
    const std::array<uint32_t, 3> f{t.vert_of[m.indices[i]], t.vert_of[m.indices[i + 1]], t.vert_of[m.indices[i + 2]]};
    t.faces.push_back(f);
    for (int k = 0; k < 3; ++k) {
      uint32_t a = f[size_t(k)], b = f[size_t((k + 1) % 3)];
      if (a == b) continue;
      if (a > b) std::swap(a, b);
      if (seen.insert({a, b}).second) t.edges.push_back({a, b});
    }
  }
  return t;
}

std::vector<uint32_t> MeshTopology::points_of(std::string_view mode, const std::vector<uint32_t>& elements) const {
  std::set<uint32_t> out;
  for (uint32_t e : elements) {
    if (mode == "vertex") {
      if (e < verts.size()) out.insert(e);
    } else if (mode == "edge") {
      if (e < edges.size()) out.insert(edges[e].begin(), edges[e].end());
    } else if (e < faces.size()) {
      out.insert(faces[e].begin(), faces[e].end());
    }
  }
  return {out.begin(), out.end()};
}

MeshData MeshData::from_primitive(std::string_view shape, std::array<float, 3> color) {
  const Primitive& p = primitive(shape);
  MeshData m;
  m.materials.push_back({std::string(shape), color, {}});
  // 같은 자리·같은 법선의 정점을 하나로
  std::map<std::array<float, 6>, uint32_t> seen;
  for (size_t i = 0; i < p.positions.size(); ++i) {
    const V3 pos = f3(p.positions[i]);
    const V3 nrm = i < p.normals.size() ? f3(p.normals[i]) : V3{0, 1, 0};
    const std::array<float, 6> key{pos[0], pos[1], pos[2], nrm[0], nrm[1], nrm[2]};
    auto [it, fresh] = seen.emplace(key, uint32_t(m.positions.size()));
    if (fresh) {
      m.positions.push_back(pos);
      m.normals.push_back(nrm);
    }
    m.indices.push_back(it->second);
  }
  m.subs.push_back({0, uint32_t(m.indices.size()), 0});
  return m;
}

std::string new_asset_id() {
  static std::mutex mu;
  static std::mt19937_64 rng{uint64_t(std::random_device{}()) ^ uint64_t(std::chrono::steady_clock::now().time_since_epoch().count())};
  std::lock_guard lock(mu);
  static const char* kHex = "0123456789abcdef";
  std::string s;
  for (int k = 0; k < 2; ++k) {
    uint64_t v = rng();
    for (int i = 0; i < 16; ++i, v >>= 4) s.push_back(kHex[v & 15]);
  }
  return s;
}

// ---------------------------------------------------------------- 창고

const MeshAsset* MeshStore::get(std::string_view id) const {
  auto it = index_.find(id);
  return it == index_.end() ? nullptr : assets_[it->second].get();
}

const MeshAsset* MeshStore::put(MeshAsset asset) {
  const size_t before = assets_.size();
  const MeshAsset* a = add(std::move(asset));
  if (assets_.size() != before) ++changes_;
  return a;
}

const MeshAsset* MeshStore::add(MeshAsset asset) {
  if (asset.id.empty()) asset.id = new_asset_id();
  if (const MeshAsset* old = get(asset.id)) return old;
  asset.data.normalize_subs();
  if (asset.data.normals.size() != asset.data.positions.size()) asset.data.compute_normals();
  index_[asset.id] = assets_.size();
  assets_.push_back(std::make_shared<const MeshAsset>(std::move(asset)));
  ++revision_;
  return assets_.back().get();
}

std::vector<std::string> MeshStore::ids() const {
  std::vector<std::string> out;
  for (auto& a : assets_) out.push_back(a->id);
  return out;
}

void MeshStore::scan(const std::string& dir) {
  std::error_code ec;
  if (!std::filesystem::is_directory(dir, ec)) return;
  for (auto it = std::filesystem::recursive_directory_iterator(dir, ec);
       !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
    if (!it->is_regular_file(ec) || it->path().extension() != ".pmesh") continue;
    Json head;
    if (read_pmesh_head(it->path().string(), &head) && !head.str("id").empty())
      paths_.insert_or_assign(head.str("id"), it->path().string());
  }
}

void MeshStore::add_folder(const std::string& dir) {
  if (dir.empty()) return;
  std::erase(folders_, dir);
  folders_.push_back(dir);
  ++revision_;
  ++changes_;
  scan(dir);  // 나중 폴더가 같은 id를 덮어 먼저 쓰인다
}

void MeshStore::rescan() {
  const auto before = std::exchange(paths_, {});
  for (const std::string& d : folders_) scan(d);
  if (paths_ == before) return;  // 그대로면 그리기와 에셋 창이 다시 읽을 것이 없다
  ++revision_;
  ++changes_;
}

std::string MeshStore::path_of(std::string_view id) {
  auto it = paths_.find(id);
  if (it != paths_.end() && std::filesystem::exists(it->second)) return it->second;
  rescan();  // 옮겼거나 이름을 바꿨을 수 있다
  it = paths_.find(id);
  return it == paths_.end() ? std::string{} : it->second;
}

const MeshAsset* MeshStore::resolve(std::string_view id) {
  if (const MeshAsset* a = get(id)) return a;
  if (id.empty() || folders_.empty()) return nullptr;
  auto it = paths_.find(id);
  if (it == paths_.end()) return nullptr;  // 모르는 id마다 다시 훑지 않는다 (path_of가 훑는다)
  MeshAsset a;
  std::string error;
  if (!read_pmesh(it->second, &a, &error) || a.id != id) {
    const std::string p = path_of(id);
    if (p.empty() || !read_pmesh(p, &a, &error) || a.id != id) return nullptr;
  }
  return add(std::move(a));  // 있던 파일을 읽었을 뿐이다
}

bool MeshStore::save(const MeshAsset& asset, const std::string& dir, std::string* error, std::string* path) {
  auto known = paths_.find(asset.id);
  std::error_code ec;
  // 이미 dir 안(아래 폴더 포함)에 있으면 그대로 둔다 (브라우저에서 폴더로 옮긴 것)
  auto inside = [&](const std::string& file) {
    const auto rel = std::filesystem::path(file).parent_path().lexically_relative(std::filesystem::path(dir));
    return !rel.empty() && *rel.begin() != "..";
  };
  if (known != paths_.end() && inside(known->second) && std::filesystem::exists(known->second, ec)) {
    if (path) *path = known->second;
    return true;
  }
  std::filesystem::create_directories(dir, ec);
  const std::string file = (std::filesystem::path(dir) / pmesh_file_name(asset)).string();
  if (!std::filesystem::exists(file, ec) && !write_pmesh(file, asset, error)) return false;
  if (std::find(folders_.begin(), folders_.end(), dir) == folders_.end()) folders_.push_back(dir);
  paths_.insert_or_assign(asset.id, file);
  ++revision_;
  ++changes_;
  if (path) *path = file;
  return true;
}

bool MeshStore::rename(std::string_view id, const std::string& name, std::string* error) {
  const MeshAsset* a = resolve(id);
  if (!a) {
    if (error) *error = "메시 에셋을 찾지 못함: " + std::string(id);
    return false;
  }
  MeshAsset copy = *a;
  copy.name = name;
  const std::string old = path_of(id);
  if (!old.empty()) {
    const std::string file = (std::filesystem::path(old).parent_path() / pmesh_file_name(copy)).string();
    if (!write_pmesh(file, copy, error)) return false;
    std::error_code ec;
    if (file != old) std::filesystem::remove(old, ec);
    paths_.insert_or_assign(std::string(id), file);
  }
  auto& slot = assets_[index_.at(std::string(id))];
  retired_.push_back(slot);  // 다른 곳이 들고 있는 포인터가 살아 있게
  slot = std::make_shared<const MeshAsset>(std::move(copy));
  ++revision_;
  ++changes_;
  return true;
}

MeshStore& mesh_store() {
  static MeshStore store;
  return store;
}

// ---------------------------------------------------------------- .pmesh

namespace {

constexpr uint32_t kPmeshVersion = 1;

template <class T>
void put_raw(std::string& out, const std::vector<T>& v) {
  if (!v.empty()) out.append(reinterpret_cast<const char*>(v.data()), v.size() * sizeof(T));
}

template <class T>
bool get_raw(std::string_view& in, std::vector<T>& v, size_t count) {
  const size_t bytes = count * sizeof(T);
  if (in.size() < bytes) return false;
  v.resize(count);
  if (bytes) std::memcpy(v.data(), in.data(), bytes);
  in.remove_prefix(bytes);
  return true;
}

void put_u32(std::string& out, uint32_t v) { out.append(reinterpret_cast<const char*>(&v), 4); }
bool get_u32(std::string_view& in, uint32_t* v) {
  if (in.size() < 4) return false;
  std::memcpy(v, in.data(), 4);
  in.remove_prefix(4);
  return true;
}

}  // namespace

std::string encode_pmesh(const MeshAsset& a) {
  MeshData m = a.data;
  m.normalize_subs();
  if (m.normals.size() != m.positions.size()) m.compute_normals();
  if (m.uvs.size() != m.positions.size()) m.uvs.clear();
  if (m.colors.size() != m.positions.size()) m.colors.clear();
  Json h = Json::object();
  h.set("id", a.id);
  h.set("name", a.name);
  h.set("source", a.source);
  h.set("vertices", double(m.positions.size()));
  h.set("indices", double(m.indices.size()));
  h.set("uvs", !m.uvs.empty());
  h.set("colors", !m.colors.empty());
  const bool skin = m.skinned();
  if (skin) h.set("skin", true);
  if (!m.morphs.empty()) {
    Json list = Json::array();
    for (const MeshData::Morph& mo : m.morphs) {
      Json j = Json::object();
      j.set("name", mo.name);
      j.set("count", double(mo.verts.size()));
      list.push(std::move(j));
    }
    h.set("morphs", std::move(list));
  }
  Json mats = Json::array();
  for (auto& mt : m.materials) {
    Json j = Json::object();
    j.set("name", mt.name);
    j.set("color", Json::numbers(mt.color.begin(), mt.color.end()));
    if (!mt.texture.empty()) j.set("texture", mt.texture);
    mats.push(j);
  }
  h.set("materials", mats);
  Json subs = Json::array();
  for (auto& s : m.subs) {
    Json j = Json::array();
    j.push(double(s.first));
    j.push(double(s.count));
    j.push(double(s.material));
    subs.push(j);
  }
  h.set("subs", subs);
  h.set("parts", a.parts);
  const std::string head = h.stringify();
  std::string out = "PMSH";
  put_u32(out, kPmeshVersion);
  put_u32(out, uint32_t(head.size()));
  out += head;
  put_raw(out, m.positions);
  put_raw(out, m.normals);
  put_raw(out, m.uvs);
  put_raw(out, m.colors);
  put_raw(out, m.indices);
  if (skin) {
    put_raw(out, m.joints);
    put_raw(out, m.weights);
  }
  for (const MeshData::Morph& mo : m.morphs) {
    put_raw(out, mo.verts);
    put_raw(out, mo.delta);
  }
  return out;
}

bool decode_pmesh(std::string_view in, MeshAsset* a, std::string* error) {
  auto fail = [&](const char* why) {
    if (error) *error = why;
    return false;
  };
  if (in.size() < 12 || in.substr(0, 4) != "PMSH") return fail("pmesh가 아님");
  in.remove_prefix(4);
  uint32_t version = 0, head_len = 0;
  get_u32(in, &version);
  get_u32(in, &head_len);
  if (version != kPmeshVersion) return fail("모르는 pmesh 판");
  if (in.size() < head_len) return fail("pmesh가 잘림");
  const std::string_view head_text = in.substr(0, head_len);
  in.remove_prefix(head_len);
  if (!Json::valid(head_text)) return fail("pmesh 머리가 JSON이 아님");
  const Json h = Json::parse(head_text);
  MeshAsset out;
  out.id = h.str("id");
  out.name = h.str("name");
  out.source = h.str("source");
  if (h["parts"].is_arr()) out.parts = h["parts"];
  const size_t nv = size_t(h.num("vertices", 0)), ni = size_t(h.num("indices", 0));
  if (h["materials"].is_arr())
    for (const Json& j : h["materials"].arr()) {
      MeshMaterial mt;
      mt.name = j.str("name");
      if (j["color"].is_arr() && j["color"].size() == 3)
        for (size_t k = 0; k < 3; ++k) mt.color[k] = float(j["color"][k].is_num() ? j["color"][k].as_num() : 0.8);
      mt.texture = j.str("texture");
      out.data.materials.push_back(mt);
    }
  if (h["subs"].is_arr())
    for (const Json& j : h["subs"].arr())
      if (j.is_arr() && j.size() == 3 && j[0].is_num() && j[1].is_num() && j[2].is_num())
        out.data.subs.push_back({uint32_t(j[0].as_num()), uint32_t(j[1].as_num()), uint32_t(j[2].as_num())});
  if (!get_raw(in, out.data.positions, nv) || !get_raw(in, out.data.normals, nv) ||
      (h.flag("uvs", false) && !get_raw(in, out.data.uvs, nv)) ||
      (h.flag("colors", false) && !get_raw(in, out.data.colors, nv)) || !get_raw(in, out.data.indices, ni))
    return fail("pmesh 배열이 잘림");
  if (h.flag("skin", false) && (!get_raw(in, out.data.joints, nv) || !get_raw(in, out.data.weights, nv)))
    return fail("pmesh 뼈 무게가 잘림");
  if (h["morphs"].is_arr())
    for (const Json& j : h["morphs"].arr()) {
      MeshData::Morph mo;
      mo.name = j.str("name");
      const size_t n = size_t(std::max(0.0, j.num("count", 0)));
      if (n > nv || !get_raw(in, mo.verts, n) || !get_raw(in, mo.delta, n)) return fail("pmesh 표정이 잘림");
      for (uint32_t v : mo.verts)
        if (v >= nv) return fail("pmesh 표정이 범위 밖");
      out.data.morphs.push_back(std::move(mo));
    }
  for (uint32_t i : out.data.indices)
    if (i >= nv) return fail("pmesh 인덱스가 범위 밖");
  for (auto& s : out.data.subs)
    if (size_t(s.first) + s.count > ni) return fail("pmesh 슬롯이 범위 밖");
  *a = std::move(out);
  return true;
}

bool write_pmesh(const std::string& path, const MeshAsset& asset, std::string* error) {
  std::ofstream f(path, std::ios::binary | std::ios::trunc);
  const std::string bytes = encode_pmesh(asset);
  f.write(bytes.data(), std::streamsize(bytes.size()));
  if (!f) {
    if (error) *error = "파일을 쓸 수 없음: " + path;
    return false;
  }
  return true;
}

bool read_pmesh(const std::string& path, MeshAsset* asset, std::string* error) {
  std::ifstream f(path, std::ios::binary);
  if (!f) {
    if (error) *error = "파일을 열 수 없음: " + path;
    return false;
  }
  std::stringstream ss;
  ss << f.rdbuf();
  return decode_pmesh(ss.str(), asset, error);
}

// ---------------------------------------------------------------- base64

std::string base64_encode(std::string_view in) {
  static const char* k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve((in.size() + 2) / 3 * 4);
  size_t i = 0;
  for (; i + 2 < in.size(); i += 3) {
    const uint32_t v = uint32_t(uint8_t(in[i])) << 16 | uint32_t(uint8_t(in[i + 1])) << 8 | uint8_t(in[i + 2]);
    out += k[v >> 18 & 63];
    out += k[v >> 12 & 63];
    out += k[v >> 6 & 63];
    out += k[v & 63];
  }
  if (i < in.size()) {
    uint32_t v = uint32_t(uint8_t(in[i])) << 16;
    if (i + 1 < in.size()) v |= uint32_t(uint8_t(in[i + 1])) << 8;
    out += k[v >> 18 & 63];
    out += k[v >> 12 & 63];
    out += i + 1 < in.size() ? k[v >> 6 & 63] : '=';
    out += '=';
  }
  return out;
}

bool base64_decode(std::string_view in, std::string* out) {
  auto val = [](char c) -> int {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+' || c == '-') return 62;
    if (c == '/' || c == '_') return 63;
    return -1;
  };
  out->clear();
  uint32_t acc = 0;
  int bits = 0;
  for (char c : in) {
    if (c == '=' || c == '\n' || c == '\r' || c == ' ') continue;
    const int v = val(c);
    if (v < 0) return false;
    acc = (acc << 6) | uint32_t(v);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out->push_back(char((acc >> bits) & 0xff));
    }
  }
  return true;
}

}  // namespace prism::editor

namespace prism::editor {

bool read_pmesh_head(const std::string& path, Json* head) {
  std::ifstream f(path, std::ios::binary);
  char magic[4];
  uint32_t version = 0, len = 0;
  if (!f.read(magic, 4) || std::memcmp(magic, "PMSH", 4) != 0) return false;
  if (!f.read(reinterpret_cast<char*>(&version), 4) || !f.read(reinterpret_cast<char*>(&len), 4)) return false;
  if (len > (1u << 26)) return false;
  std::string text(len, '\0');
  if (!f.read(text.data(), std::streamsize(len)) || !Json::valid(text)) return false;
  *head = Json::parse(text);
  return head->is_obj();
}

std::string pmesh_file_name(const MeshAsset& asset) {
  // 60바이트까지, 글자 중간에서 자르지 않는다
  size_t cut = std::min<size_t>(asset.name.size(), 60);
  while (cut > 0 && cut < asset.name.size() && (static_cast<unsigned char>(asset.name[cut]) & 0xC0) == 0x80) --cut;
  std::string name;
  for (char c : asset.name.substr(0, cut)) {
    const auto u = static_cast<unsigned char>(c);
    const bool bad = u < 32 || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' ||
                     c == '>' || c == '|';
    name.push_back(bad ? '_' : c);
  }
  if (name.empty()) name = "mesh";
  return name + "-" + asset.id.substr(0, 8) + ".pmesh";
}

}  // namespace prism::editor
