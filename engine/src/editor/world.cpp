#include "prism/editor/world.hpp"

#include <algorithm>
#include <cmath>

#include "prism/city/city_model.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/scene.hpp"

namespace prism::editor {
namespace {

constexpr double kCityVertexBytes = 36.0;  // CityVertex
constexpr double kNodeVertexBytes = 44.0;  // 노드 정점 (위치·법선·uv·색)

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
  scene_ = &scene;
  scene_rev_ = scene.revision();
  city_ = city;
  city_rev_ = crev;
  count(scene, city);
}

void World::count(const Scene& scene, const city::CityModel* city) const {
  std::map<Key, WorldCell> old;
  old.swap(cells_);
  if (city && city->ok()) {
    const double cs = city->cell_size();
    for (const auto& [key, pc] : city->cells()) {
      if (pc.triangles.empty()) continue;
      WorldCell& c = cell(cell_of_local((double(key.first) + 0.5) * cs, (double(key.second) + 0.5) * cs));
      c.city_triangles += pc.triangles.size() / 3;
      c.city_bytes += uint64_t(double(pc.triangles.size()) * kCityVertexBytes);
    }
  }
  node_cell_.clear();
  for (const auto& [id, n] : scene.nodes()) {
    const DVec3 t = node_world(scene, id).t;
    const Key k = cell_of_local(t.x, t.z);
    node_cell_.emplace(id, k);
    const Json& comps = n.components;
    if (!comps["mesh"].is_obj() && !comps["light"].is_obj() && !comps["decal"].is_obj()) continue;
    WorldCell& c = cell(k);
    ++c.nodes;
    const uint64_t tris = Editor::triangles_of(comps);
    c.node_triangles += tris;
    c.node_bytes += uint64_t(double(tris) * 3.0 * kNodeVertexBytes);
  }
  for (const Key& k : user_unloaded_) cell(k);
  for (const Key& k : focus_) cell(k);
  // 앞 상태를 잇는다. 새 셀은 처음이면 올라와 있고, 스트리밍 중이면 기다린다.
  for (auto& [k, c] : cells_) {
    auto it = old.find(k);
    if (it != old.end()) {
      c.state = it->second.state;
      c.lod = it->second.lod;
      c.distance = it->second.distance;
    }
    c.user_unloaded = user_unloaded_.count(k) > 0;
    c.focus = focus_.count(k) > 0;
    if (it == old.end()) {
      // 새로 내용이 생긴 셀(편집으로 만든 것)은 기다리지 않고 지난 규칙대로 바로 정한다
      c.distance = rect_distance(camera_world_.x, camera_world_.z, k.first, k.second);
      const bool want = !c.user_unloaded && (focus_.empty() ? (!active_ || !streaming_ || c.distance <= radius_) : c.focus);
      c.state = want ? WorldCell::State::Loaded : WorldCell::State::Unloaded;
    }
  }
  if (!active_) {
    for (auto& [k, c] : cells_)
      c.state = (!c.user_unloaded && (focus_.empty() || c.focus)) ? WorldCell::State::Loaded : WorldCell::State::Unloaded;
  }
}

const std::map<World::Key, WorldCell>& World::cells() const { return cells_; }

bool World::update(const Scene& scene, const city::CityModel* city, DVec3 camera_local, const Json& settings) {
  active_ = true;
  streaming_ = settings.flag("world_streaming", true);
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
  auto it = node_cell_.find(id);
  return it == node_cell_.end() || loaded(it->second);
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
  return n;
}

void World::set_focus(const std::set<Key>& keys) {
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

}  // namespace prism::editor
