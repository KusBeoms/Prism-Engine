#include "prism/editor/material.hpp"
#include "prism/editor/acoustics.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <utility>

#include "prism/editor/mesh.hpp"
#include "prism/editor/state.hpp"

namespace prism::editor {
namespace fs = std::filesystem;

namespace {
float clamp01(double v) { return float(std::clamp(std::isfinite(v) ? v : 0.0, 0.0, 1.0)); }

bool read_vec(const Json& j, float* out, size_t n, double lo, double hi) {
  if (!j.is_arr() || j.size() != n) return false;
  for (size_t i = 0; i < n; ++i)
    if (!j[i].is_num()) return false;
  for (size_t i = 0; i < n; ++i) {
    const double v = j[i].as_num();
    out[i] = float(std::clamp(std::isfinite(v) ? v : 0.0, lo, hi));
  }
  return true;
}

Json vec_json(const float* v, size_t n) {
  Json a = Json::array();
  for (size_t i = 0; i < n; ++i) a.push(double(v[i]));
  return a;
}

int64_t stamp_of(const std::string& path) {
  std::error_code ec;
  const auto t = fs::last_write_time(path, ec);
  return ec ? 0 : int64_t(t.time_since_epoch().count());
}
}  // namespace

Json material_json(const Material& m) {
  Json j = Json::object();
  j.set("id", m.id);
  j.set("name", m.name);
  j.set("base_color", vec_json(m.base_color.data(), 3));
  j.set("roughness", double(m.roughness));
  j.set("metallic", double(m.metallic));
  j.set("emissive", vec_json(m.emissive.data(), 3));
  j.set("emissive_strength", double(m.emissive_strength));
  j.set("base_map", m.base_map);
  j.set("normal_map", m.normal_map);
  j.set("normal_strength", double(m.normal_strength));
  j.set("roughness_map", m.roughness_map);
  j.set("metallic_map", m.metallic_map);
  j.set("ao_map", m.ao_map);
  j.set("ao_strength", double(m.ao_strength));
  j.set("uv_scale", vec_json(m.uv_scale.data(), 2));
  j.set("acoustic", acoustics::sanitize_overrides(m.acoustic));
  j.set("alpha_mode", m.alpha_mode());
  j.set("alpha_cutoff", double(m.alpha_cutoff));
  j.set("opacity", double(m.opacity));
  j.set("transmission", double(m.transmission));
  j.set("ior", double(m.ior));
  j.set("thin", m.thin);
  j.set("version", double(m.version));
  return j;
}

void apply_material_json(Material& m, const Json& j, bool merge_acoustic) {
  if (!j.is_obj()) return;
  if (j["name"].is_str()) m.name = j["name"].as_str();
  read_vec(j["base_color"], m.base_color.data(), 3, 0.0, 1.0);
  if (j["roughness"].is_num()) m.roughness = clamp01(j["roughness"].as_num());
  if (j["metallic"].is_num()) m.metallic = clamp01(j["metallic"].as_num());
  read_vec(j["emissive"], m.emissive.data(), 3, 0.0, 1.0);
  if (j["emissive_strength"].is_num())
    m.emissive_strength = float(std::clamp(j["emissive_strength"].as_num(), 0.0, 1e5));
  if (j["base_map"].is_str()) m.base_map = j["base_map"].as_str();
  if (j["normal_map"].is_str()) m.normal_map = j["normal_map"].as_str();
  if (j["normal_strength"].is_num()) m.normal_strength = float(std::clamp(j["normal_strength"].as_num(), 0.0, 4.0));
  if (j["roughness_map"].is_str()) m.roughness_map = j["roughness_map"].as_str();
  if (j["metallic_map"].is_str()) m.metallic_map = j["metallic_map"].as_str();
  if (j["ao_map"].is_str()) m.ao_map = j["ao_map"].as_str();
  if (j["ao_strength"].is_num()) m.ao_strength = clamp01(j["ao_strength"].as_num());
  read_vec(j["uv_scale"], m.uv_scale.data(), 2, 0.001, 1000.0);
  if (j["acoustic"].is_obj())
    m.acoustic = merge_acoustic ? acoustics::merge_overrides(m.acoustic, j["acoustic"]) : acoustics::sanitize_overrides(j["acoustic"]);
  if (j["alpha_cutoff"].is_num()) m.alpha_cutoff = float(std::clamp(j["alpha_cutoff"].as_num(), 0.0, 1.0));
  if (j["opacity"].is_num()) m.opacity = clamp01(j["opacity"].as_num());
  if (const std::string mode = j.str("alpha_mode"); mode == "blend") {
    m.blend = true;
  } else if (mode == "cutout") {
    m.blend = false;
    if (m.alpha_cutoff <= 0) m.alpha_cutoff = 0.5f;
  } else if (mode == "opaque") {
    m.blend = false;
    m.alpha_cutoff = 0;
  } else if (j["opacity"].is_num() && m.opacity < 1 && m.alpha_cutoff <= 0) {
    m.blend = true;  // 불투명한 재질의 불투명도만 낮추면 비치기를 바란 것이다
  }
  if (j["transmission"].is_num()) m.transmission = clamp01(j["transmission"].as_num());
  if (j["ior"].is_num()) m.ior = float(std::clamp(j["ior"].as_num(), 1.0, 2.5));
  m.thin = j.flag("thin", m.thin);
}

std::string slot_material(const Json& mesh, uint32_t slot) {
  const Json& a = mesh["materials"];
  if (!a.is_arr() || slot >= a.size() || !a[slot].is_str()) return {};
  return a[slot].as_str();
}

// ---------------------------------------------------------------- 창고

MaterialStore& material_store() {
  static MaterialStore s;
  return s;
}

const Material* MaterialStore::get(std::string_view id) const {
  auto it = items_.find(id);
  return it == items_.end() ? nullptr : &it->second;
}

const Material* MaterialStore::put(Material m) {
  if (m.id.empty()) m.id = new_asset_id();
  if (auto it = items_.find(m.id); it != items_.end()) m.version = std::max(m.version, it->second.version + 1);
  const std::string id = m.id;
  items_.insert_or_assign(id, std::move(m));
  ++revision_;
  ++changes_;
  return &items_.at(id);
}

bool MaterialStore::remove(std::string_view id) {
  auto it = items_.find(id);
  if (it == items_.end()) return false;
  items_.erase(it);
  ++revision_;
  ++changes_;
  return true;
}

std::vector<std::string> MaterialStore::ids() const {
  std::vector<std::string> out;
  for (auto& [id, m] : items_) out.push_back(id);
  return out;
}

void MaterialStore::rescan() {
  const auto before = std::exchange(paths_, {});
  scanned_ = mesh_store().folders();
  std::map<std::string, uint64_t> versions;
  for (const std::string& dir : scanned_) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) continue;
    for (auto it = fs::recursive_directory_iterator(dir, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
      if (!it->is_regular_file(ec) || it->path().extension() != ".pmat") continue;
      Material m;
      std::string error;
      if (!read_pmat(it->path().string(), &m, &error) || m.id.empty()) continue;
      // 자료실과 씬 옆에 같은 재질이 있으면 나중에 고친 쪽 (판이 같으면 먼저 본 자료실)
      const auto [seen, fresh] = versions.try_emplace(m.id, m.version);
      if (!fresh && m.version <= seen->second) continue;
      seen->second = m.version;
      paths_.insert_or_assign(m.id, it->path().string());
    }
  }
  if (paths_ == before) return;
  ++revision_;
  ++changes_;
}

const std::map<std::string, std::string, std::less<>>& MaterialStore::files() {
  if (scanned_ != mesh_store().folders()) rescan();
  return paths_;
}

std::string MaterialStore::path_of(std::string_view id) {
  files();
  auto it = paths_.find(id);
  if (it == paths_.end()) return {};  // 모르는 id마다 다시 훑지 않는다 (그리기가 노드마다 부른다)
  if (fs::exists(it->second)) return it->second;
  rescan();  // 옮겼거나 이름을 바꿨다
  it = paths_.find(id);
  return it == paths_.end() ? std::string{} : it->second;
}

const Material* MaterialStore::resolve(std::string_view id) {
  if (id.empty()) return nullptr;
  if (const Material* m = get(id)) return m;
  const std::string path = path_of(id);
  if (path.empty()) return nullptr;
  Material m;
  std::string error;
  if (!read_pmat(path, &m, &error) || m.id != id) return nullptr;
  stamps_[m.id] = stamp_of(path);
  const uint64_t was = changes_;
  const Material* loaded = put(std::move(m));
  changes_ = was;  // 있던 파일을 읽었을 뿐이다
  return loaded;
}

bool MaterialStore::save(const Material& m, const std::string& dir, std::string* error, std::string* path) {
  std::string target = path_of(m.id);
  if (target.empty()) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    target = (fs::path(dir) / pmat_file_name(m)).string();
  }
  if (!write_pmat(target, m, error)) return false;
  paths_.insert_or_assign(m.id, target);
  stamps_[m.id] = stamp_of(target);
  ++revision_;
  ++changes_;
  if (path) *path = target;
  return true;
}

bool MaterialStore::save_copy(const Material& m, const std::string& dir, std::string* error) {
  std::error_code ec;
  fs::create_directories(dir, ec);
  Material copy = m;
  for (std::string* map : copy.maps()) {
    const std::string from = resolve_map(m, *map);
    if (from.empty()) continue;  // 못 찾은 그림은 적힌 경로 그대로
    const fs::path src(from), sub = fs::path(dir) / "textures";
    const fs::path rel = fs::absolute(src, ec).lexically_normal().lexically_relative(fs::absolute(dir, ec).lexically_normal());
    if (!rel.empty() && *rel.begin() != "..") {  // 이미 이 폴더 안
      *map = rel.generic_string();
      continue;
    }
    // 이름이 같은 다른 그림과 겹치지 않게 원래 폴더의 해시를 붙인다
    char tag[17];
    std::snprintf(tag, sizeof tag, "%08x", unsigned(content_hash(src.parent_path().generic_string()) & 0xffffffffu));
    const fs::path to = sub / (src.stem().string() + "-" + tag + src.extension().string());
    fs::create_directories(sub, ec);
    const bool same = fs::exists(to, ec) && fs::file_size(to, ec) == fs::file_size(src, ec) &&
                      fs::last_write_time(to, ec) >= fs::last_write_time(src, ec);
    if (!same && !fs::copy_file(src, to, fs::copy_options::overwrite_existing, ec)) {
      if (error) *error = "그림을 옮겨 쓰지 못함: " + from;
      return false;
    }
    *map = "textures/" + to.filename().generic_string();
  }
  return write_pmat((fs::path(dir) / pmat_file_name(m)).string(), copy, error);
}

std::vector<std::string> MaterialStore::poll() {
  std::vector<std::string> changed;
  for (auto& [id, m] : items_) {
    auto p = paths_.find(id);
    if (p == paths_.end()) continue;
    const int64_t now = stamp_of(p->second);
    auto s = stamps_.find(id);
    if (now == 0 || (s != stamps_.end() && s->second == now)) continue;
    const bool first = s == stamps_.end();
    stamps_[id] = now;
    if (first) continue;  // 처음 보는 시각: 기억만 한다
    Material fresh;
    std::string error;
    if (!read_pmat(p->second, &fresh, &error) || fresh.id != id) continue;
    fresh.version = m.version + 1;
    m = std::move(fresh);
    changed.push_back(id);
  }
  if (!changed.empty()) ++revision_, ++changes_;
  return changed;
}

std::string MaterialStore::resolve_map(const Material& m, const std::string& map) {
  if (map.empty()) return {};
  std::error_code ec;
  const fs::path p(map);
  if (p.is_absolute()) return fs::exists(p, ec) ? map : std::string{};
  if (const std::string own = path_of(m.id); !own.empty()) {
    const fs::path q = fs::path(own).parent_path() / p;
    if (fs::exists(q, ec)) return q.string();
  }
  for (const std::string& dir : mesh_store().folders()) {
    const fs::path q = fs::path(dir) / p;
    if (fs::exists(q, ec)) return q.string();
  }
  return fs::exists(p, ec) ? map : std::string{};
}

const std::string& MaterialStore::map_path(const Material& m, const std::string& map) {
  static const std::string none;
  if (map.empty()) return none;
  if (found_changes_ != changes_) {
    found_.clear();
    found_changes_ = changes_;
  }
  const auto now = std::chrono::steady_clock::now();
  std::vector<FoundMap>& list = found_[m.id];
  auto it = std::find_if(list.begin(), list.end(), [&](const FoundMap& f) { return f.map == map; });
  if (it == list.end()) it = list.insert(list.end(), {map, {}, {}});
  else if (now - it->at < std::chrono::milliseconds(500)) return it->path;
  ++map_lookups_;
  it->path = resolve_map(m, map);
  it->at = now;
  return it->path;
}

void MaterialStore::clear() {
  items_.clear();
  found_.clear();
  paths_.clear();
  stamps_.clear();
  scanned_.clear();
  ++revision_;
  ++changes_;
}

std::string pmat_file_name(const Material& m) {
  std::string name = m.name.empty() ? std::string("material") : m.name;
  for (char& c : name)
    if (std::string_view("/\\:*?\"<>|").find(c) != std::string_view::npos || static_cast<unsigned char>(c) < 32) c = '_';
  return name + "-" + m.id.substr(0, 8) + ".pmat";
}

bool write_pmat(const std::string& path, const Material& m, std::string* error) {
  Json j = material_json(m);
  j.set("prism_material", 1);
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

bool read_pmat(const std::string& path, Material* m, std::string* error) {
  std::ifstream f(path, std::ios::binary);
  if (!f) {
    if (error) *error = "파일을 열 수 없음: " + path;
    return false;
  }
  std::stringstream ss;
  ss << f.rdbuf();
  const std::string text = ss.str();
  if (!Json::valid(text)) {
    if (error) *error = "재질 파일이 JSON이 아님: " + path;
    return false;
  }
  const Json j = Json::parse(text);
  if (!j.is_obj() || j.num("prism_material", 0) < 1) {
    if (error) *error = "재질 파일이 아님: " + path;
    return false;
  }
  *m = Material{};
  m->id = j.str("id");
  m->version = uint64_t(std::max(1.0, j.num("version", 1)));
  apply_material_json(*m, j);
  return true;
}

}  // namespace prism::editor
