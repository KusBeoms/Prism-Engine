#include "prism/editor/world.hpp"

#include <algorithm>
#include <cmath>

#include "prism/city/city_model.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/scene.hpp"
#include "prism/editor/simplify.hpp"

namespace prism::editor {
namespace {

constexpr double kCityVertexBytes = 36.0;  // CityVertex
constexpr double kNodeVertexBytes = 44.0;  // 노드 정점 (위치·법선·uv·색)

uint64_t mix(uint64_t h, uint64_t v) {
  h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
  return h;
}

uint64_t hash_str(const std::string& s) {
  uint64_t h = 1469598103934665603ull;
  for (unsigned char ch : s) h = (h ^ ch) * 1099511628211ull;
  return h;
}

double rect_distance(double x, double z, int64_t cx, int64_t cz) {
  const double x0 = double(cx) * kCellSize, z0 = double(cz) * kCellSize;
  const double dx = std::max({x0 - x, 0.0, x - (x0 + kCellSize)});
  const double dz = std::max({z0 - z, 0.0, z - (z0 + kCellSize)});
  return std::sqrt(dx * dx + dz * dz);
}

}  // namespace

const char* state_name(WorldCell::State s) {
  switch (s) {
    case WorldCell::State::Unloaded: return "unloaded";
    case WorldCell::State::Queued: return "queued";
    case WorldCell::State::Loaded: return "loaded";
  }
  return "loaded";
}

World::Key World::cell_of_local(double x, double z) const {
  const CellPos c = to_cell(x + offset_.x, z + offset_.z);
  return {c.cx, c.cz};
}

WorldCell& World::cell(const Key& k) const {
  WorldCell& c = cells_[k];
  c.cx = k.first;
  c.cz = k.second;
  return c;
}

void World::refresh(const Scene& scene, const city::CityModel* city) const {
  const uint64_t crev = city && city->ok() ? city->revision() : 0;
  if (&scene == scene_ && scene.revision() == scene_rev_ && city == city_ && crev == city_rev_) return;
  const bool same = &scene == scene_ && city == city_ && crev == city_rev_;
  const bool known = scene.changes_since(scene_seen_, &changed_);
  scene_ = &scene;
  scene_rev_ = scene.revision();
  scene_seen_ = scene.change_count();
  city_ = city;
  city_rev_ = crev;
  recounted_ = 0;
  if (same && known) recount(scene, changed_);
  else count(scene, city);
}

void World::measure(const Node& n, const xf::Affine& w, uint64_t place, bool own, NodePart& p) const {
  p.cell = cell_of_local(w.t.x, w.t.z);
  p.place = place;
  if (own) {  // 부모만 움직였으면 노드가 가진 것은 그대로다
    const Json& comps = n.components;
    const Json& mesh = comps["mesh"];
    p.is_mesh = mesh.is_obj();
    p.counted = p.is_mesh || comps["light"].is_obj() || comps["decal"].is_obj();
    p.mesh = p.is_mesh ? hash_str(mesh.canonical()) : 0;
    p.triangles = p.counted ? Editor::triangles_of(comps) : 0;
    p.bytes = uint64_t(double(p.triangles) * 3.0 * kNodeVertexBytes);
  }
  p.signature = p.is_mesh ? mix(mix(n.id, p.mesh), place) : 0;
  ++recounted_;
}

void World::put_part(const NodePart& p, bool add) const {
  if (!p.counted) return;
  WorldCell& c = cell(p.cell);
  // 지문은 더하기로 모은다: 노드를 센 차례와 상관없고, 하나만 뺐다가 다시 더할 수 있다
  if (add) {
    ++c.nodes;
    c.signature += p.signature;
    c.node_triangles += p.triangles;
    c.node_bytes += p.bytes;
  } else {
    --c.nodes;
    c.signature -= p.signature;
    c.node_triangles -= p.triangles;
    c.node_bytes -= p.bytes;
  }
}

void World::settle(const Key& k, WorldCell& c, const WorldCell* was) const {
  if (was) {
    c.state = was->state;
    c.lod = was->lod;
    c.distance = was->distance;
  }
  c.user_unloaded = user_unloaded_.count(k) > 0;
  c.focus = focus_.count(k) > 0;
  if (!was) {
    // 새로 내용이 생긴 셀(편집으로 만든 것)은 기다리지 않고 지난 규칙대로 바로 정한다
    c.distance = rect_distance(camera_world_.x, camera_world_.z, k.first, k.second);
    const bool want = !c.user_unloaded && (focus_.empty() ? (!active_ || !streaming_ || c.distance <= radius_) : c.focus);
    c.state = want ? WorldCell::State::Loaded : WorldCell::State::Unloaded;
  }
  if (!active_) c.state = (!c.user_unloaded && (focus_.empty() || c.focus)) ? WorldCell::State::Loaded : WorldCell::State::Unloaded;
}

void World::recount(const Scene& scene, std::vector<NodeId>& changed) const {
  std::set<Key> touched, fresh;  // 내용이 달라진 셀, 그 가운데 이번에 새로 생긴 셀
  const auto put = [&](const NodePart& p, bool add) {
    if (!p.counted) return;
    if (!cells_.count(p.cell)) fresh.insert(p.cell);
    touched.insert(p.cell);
    put_part(p, add);
  };
  for (NodeId id : changed)
    if (!scene.has(id))
      if (auto it = parts_.find(id); it != parts_.end()) {
        put(it->second, false);
        parts_.erase(it);
      }
  visit_changed(scene, changed, [&](const Node& n, const xf::Affine& w, bool own) {
    const auto [it, made] = parts_.try_emplace(n.id);
    NodePart& p = it->second;
    const uint64_t place = place_hash(w);
    const bool moved = made || p.place != place;
    if (!moved && !own) return false;
    put(p, false);  // 새 노드는 counted가 거짓이라 뺄 것이 없다
    measure(n, w, place, own || made, p);
    put(p, true);
    return moved;
  });
  for (const Key& k : fresh) settle(k, cell(k), nullptr);
  // 빈 셀은 표에서 뺀다 (사람이 내렸거나 일하는 셀로 고른 것은 남긴다)
  const auto empty = [&](const Key& k, const WorldCell& c) {
    return c.nodes == 0 && c.city_triangles == 0 && !user_unloaded_.count(k) && !focus_.count(k);
  };
  if (prune_) {
    std::erase_if(cells_, [&](const auto& e) { return empty(e.first, e.second); });
    prune_ = false;
    return;
  }
  for (const Key& k : touched)
    if (auto it = cells_.find(k); it != cells_.end() && empty(k, it->second)) cells_.erase(it);
}

void World::count(const Scene& scene, const city::CityModel* city) const {
  std::map<Key, WorldCell> old;
  old.swap(cells_);
  prune_ = false;
  if (city && city->ok()) {
    const double cs = city->cell_size();
    for (const auto& [key, pc] : city->cells()) {
      if (pc.triangles.empty()) continue;
      WorldCell& c = cell(cell_of_local((double(key.first) + 0.5) * cs, (double(key.second) + 0.5) * cs));
      c.city_triangles += pc.triangles.size() / 3;
      c.city_bytes += uint64_t(double(pc.triangles.size()) * kCityVertexBytes);
      c.signature = mix(c.signature, mix(pc.hash, uint64_t(int64_t(key.first) * 73856093 ^ int64_t(key.second) * 19349663)));
    }
  }
  parts_.clear();
  parts_.reserve(scene.size());
  visit_all(scene, [&](const Node& n, const xf::Affine& w, bool) {
    NodePart& p = parts_[n.id];
    measure(n, w, place_hash(w), true, p);
    put_part(p, true);
    return true;
  });
  for (const Key& k : user_unloaded_) cell(k);
  for (const Key& k : focus_) cell(k);
  // 앞 상태를 잇는다. 새 셀은 처음이면 올라와 있고, 스트리밍 중이면 기다린다.
  for (auto& [k, c] : cells_) {
    auto it = old.find(k);
    settle(k, c, it == old.end() ? nullptr : &it->second);
  }
}

const std::map<World::Key, WorldCell>& World::cells() const { return cells_; }

bool World::update(const Scene& scene, const city::CityModel* city, DVec3 camera_local, const Json& settings, std::span<const DVec3> more) {
  active_ = true;
  streaming_ = settings.flag("world_streaming", true);
  use_hlod_ = settings.flag("world_hlod", true);
  radius_ = settings.num("world_load_radius", 2048);
  camera_world_ = camera_local + offset_;
  refresh(scene, city);
  const double radius = settings.num("world_load_radius", 2048);
  radius_ = radius;
  const double lod1 = settings.num("world_lod1", 300), lod2 = std::max(lod1, settings.num("world_lod2", 800));
  const int per_frame = std::max(1, int(settings.num("world_loads_per_frame", 8)));
  const double budget_tris = settings.num("world_budget_triangles", 2000000);
  const double budget_bytes = settings.num("world_budget_mb", 256) * 1024.0 * 1024.0;

  bool changed = false;
  const double wx = camera_local.x + offset_.x, wz = camera_local.z + offset_.z;
  const CellPos oc = to_cell(wx, wz);
  const Key origin{oc.cx, oc.cz};
  if (!origin_set_ || origin != origin_) {
    if (origin_set_) ++origin_moves_;
    origin_set_ = true;
    origin_ = origin;
    changed = true;
  }

  std::vector<std::pair<double, WorldCell*>> queue;
  for (auto& [k, c] : cells_) {
    c.distance = rect_distance(wx, wz, k.first, k.second);
    for (const DVec3& m : more) c.distance = std::min(c.distance, rect_distance(m.x + offset_.x, m.z + offset_.z, k.first, k.second));
    const int lod = c.distance < lod1 ? 0 : c.distance < lod2 ? 1 : 2;
    if (lod != c.lod) {
      c.lod = lod;
      changed = true;
    }
    c.over_budget = double(c.triangles()) > budget_tris || double(c.bytes()) > budget_bytes;
    const bool want = !c.user_unloaded && (focus_.empty() ? (!streaming_ || c.distance <= radius) : c.focus);
    if (!want) {
      if (c.state != WorldCell::State::Unloaded) {
        c.state = WorldCell::State::Unloaded;
        changed = true;
      }
    } else if (c.state != WorldCell::State::Loaded) {
      if (c.state != WorldCell::State::Queued) {
        c.state = WorldCell::State::Queued;
        changed = true;
      }
      queue.push_back({c.distance, &c});
    }
  }
  std::sort(queue.begin(), queue.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  for (size_t i = 0; i < queue.size() && i < size_t(per_frame); ++i) {
    queue[i].second->state = WorldCell::State::Loaded;
    changed = true;
  }
  if (changed) ++revision_;
  return changed;
}

bool World::loaded(const Key& k) const {
  auto it = cells_.find(k);
  if (it != cells_.end()) return it->second.state == WorldCell::State::Loaded;
  return !user_unloaded_.count(k) && (focus_.empty() || focus_.count(k));
}

bool World::node_loaded(const Scene& scene, NodeId id) const {
  if (&scene != scene_ || scene.revision() != scene_rev_) refresh(scene, city_);
  auto it = parts_.find(id);
  return it == parts_.end() || loaded(it->second.cell);
}

bool World::city_cell_loaded(int ix, int iz, double cell_size) const {
  return loaded(cell_of_local((double(ix) + 0.5) * cell_size, (double(iz) + 0.5) * cell_size));
}

int World::set_user_unloaded(const std::vector<Key>& keys, bool unloaded) {
  int n = 0;
  for (const Key& k : keys) {
    const bool had = user_unloaded_.count(k) > 0;
    if (had == unloaded) continue;
    if (unloaded) user_unloaded_.insert(k);
    else user_unloaded_.erase(k);
    WorldCell& c = cell(k);
    c.user_unloaded = unloaded;
    if (!active_) c.state = (!unloaded && (focus_.empty() || c.focus)) ? WorldCell::State::Loaded : WorldCell::State::Unloaded;
    ++n;
  }
  if (n) ++revision_;
  if (n && !unloaded) prune_ = true;
  return n;
}

void World::set_focus(const std::set<Key>& keys) {
  prune_ = true;
  focus_ = keys;
  for (const Key& k : focus_) cell(k);
  for (auto& [k, c] : cells_) {
    c.focus = focus_.count(k) > 0;
    if (!active_) c.state = (!c.user_unloaded && (focus_.empty() || c.focus)) ? WorldCell::State::Loaded : WorldCell::State::Unloaded;
  }
  ++revision_;
}

double World::farthest() const {
  double far = 0;
  for (const auto& [k, c] : cells_) {
    if (c.state != WorldCell::State::Loaded || (c.city_triangles == 0 && c.nodes == 0)) continue;
    // 편집 원점(offset)에서 셀의 가장 먼 모서리까지: 도시 정점은 편집 좌표의 float로 들어 있다
    const double x0 = double(k.first) * kCellSize - offset_.x, z0 = double(k.second) * kCellSize - offset_.z;
    const double dx = std::max(std::abs(x0), std::abs(x0 + kCellSize));
    const double dz = std::max(std::abs(z0), std::abs(z0 + kCellSize));
    far = std::max(far, std::sqrt(dx * dx + dz * dz));
  }
  return far;
}

double World::precision_mm() const {
  // float 가수 24비트: 거리 d에서 한 칸은 d·2^-23
  return farthest() * std::ldexp(1.0, -23) * 1000.0;
}

int World::build_hlod(const Scene& scene, const city::CityModel* city, const std::vector<Key>& keys, double cluster, int grid) {
  refresh(scene, city);
  std::set<Key> want(keys.begin(), keys.end());
  if (want.empty())
    for (const auto& [k, c] : cells_)
      if (c.city_triangles || c.node_triangles) want.insert(k);
  // 셀마다 든 도시 칸과 노드를 먼저 나누고, 삼각형은 한 셀씩 모아 바로 줄인다.
  // 온 도시를 한꺼번에 모으면 4 km에서 삼각형만 450 MB가 한 벌 더 든다 (웹은 메모리가 한 번 늘면 줄지 않는다)
  struct Source {
    std::vector<const city::PreviewCell*> city;
    std::vector<NodeId> nodes;
  };
  std::map<Key, Source> sources;
  if (city && city->ok()) {
    const double cs = city->cell_size();
    for (const auto& [key, pc] : city->cells()) {
      const Key k = cell_of_local((double(key.first) + 0.5) * cs, (double(key.second) + 0.5) * cs);
      if (want.count(k)) sources[k].city.push_back(&pc);
    }
  }
  for (const auto& [id, n] : scene.nodes()) {
    if (!n.components["mesh"].is_obj()) continue;
    auto kit = parts_.find(id);
    if (kit != parts_.end() && want.count(kit->second.cell)) sources[kit->second.cell].nodes.push_back(id);
  }
  std::vector<city::PreviewVertex> soup;  // 편집 좌표. 셀마다 다시 쓴다
  auto add_node = [&](NodeId id) {
    const Node& n = *scene.get(id);
    const std::string name = node_shape(n);
    if (name.empty()) return;
    const Primitive& p = primitive(name);
    const xf::Affine w = node_world(scene, id) * shape_local(n);
    const xf::M3 nm = xf::inverse(w.l).transposed();
    const Json& col = n.components["mesh"]["color"];
    DVec3 tint{0.8, 0.8, 0.8};
    if (col.is_arr() && col.size() == 3) tint = {col[0].as_num(), col[1].as_num(), col[2].as_num()};
    for (size_t i = 0; i < p.positions.size(); ++i) {
      const DVec3 q = w.point(p.positions[i]);
      const DVec3 nn = xf::normalize(nm * (i < p.normals.size() ? p.normals[i] : DVec3{0, 1, 0}));
      const DVec3 c = i < p.colors.size() ? DVec3{p.colors[i].x * tint.x, p.colors[i].y * tint.y, p.colors[i].z * tint.z} : tint;
      soup.push_back({float(q.x), float(q.y), float(q.z), float(nn.x), float(nn.y), float(nn.z), float(c.x), float(c.y), float(c.z)});
    }
  };
  int built = 0;
  for (const Key& k : want) {
    soup.clear();
    if (auto it = sources.find(k); it != sources.end()) {
      for (const city::PreviewCell* pc : it->second.city) soup.insert(soup.end(), pc->triangles.begin(), pc->triangles.end());
      for (NodeId id : it->second.nodes) add_node(id);
    }
    if (soup.empty()) {
      hlod_.erase(k);
      continue;
    }
    WorldHlod h;
    h.source_triangles = soup.size() / 3;
    h.lod1 = cluster_soup(soup, cluster);
    h.lod1.shrink_to_fit();  // 오래 들고 있을 것이라 늘리다 남은 자리를 돌려준다
    const double x0 = double(k.first) * kCellSize - offset_.x, z0 = double(k.second) * kCellSize - offset_.z;
    h.lod2 = column_impostor(soup, x0, z0, kCellSize, grid);
    h.lod2.shrink_to_fit();
    h.signature = cell(k).signature;
    h.serial = ++hlod_serial_;
    hlod_[k] = std::move(h);
    ++built;
  }
  ++hlod_rev_;
  ++revision_;
  return built;
}

void World::clear_hlod() {
  hlod_.clear();
  ++hlod_rev_;
  ++revision_;
}

bool World::hlod_stale(const Key& k) const {
  auto h = hlod_.find(k);
  if (h == hlod_.end()) return false;
  auto c = cells_.find(k);
  return c == cells_.end() || c->second.signature != h->second.signature;
}

int World::cell_lod(const Key& k) const {
  if (!active_) return 0;
  auto c = cells_.find(k);
  return c == cells_.end() ? 0 : c->second.lod;
}

int World::hlod_level(const Key& k) const {
  if (!active_ || !use_hlod_) return 0;
  auto c = cells_.find(k);
  if (c == cells_.end() || c->second.state != WorldCell::State::Loaded || c->second.lod == 0) return 0;
  if (!hlod_.count(k) || hlod_stale(k)) return 0;
  return c->second.lod;
}

bool World::node_in_hlod(const Scene& scene, NodeId id) const {
  if (hlod_.empty()) return false;
  if (&scene != scene_ || scene.revision() != scene_rev_) refresh(scene, city_);
  auto it = parts_.find(id);
  return it != parts_.end() && it->second.is_mesh && hlod_level(it->second.cell) > 0;
}

}  // namespace prism::editor
