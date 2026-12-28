// 편집이 끊기지 않게: 노드 하나를 고치면 그 노드만 다시 센다. 그래도 결과는 온 씬을 처음부터 센 것과 같아야 한다.
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/material.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/mirrors.hpp"
#include "prism/editor/prefab.hpp"
#include "prism/kernel/kernel.hpp"

using prism::DVec3;
using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::Node;
using prism::editor::NodeFilter;
using prism::editor::NodeId;
using prism::editor::PickBoxes;
using prism::editor::Scene;
using prism::editor::World;

namespace {

struct Fx {
  Kernel kernel;
  Editor ed{kernel};
  Json run(const char* name, const std::string& args = "{}") {
    std::string error;
    Json r = ed.run(name, Json::parse(args), "editor", &error);
    if (!error.empty()) std::fprintf(stderr, "  %s: %s\n", name, error.c_str());
    CHECK(error.empty());
    return r;
  }
  void frame() { ed.world().update(ed.scene(), &ed.city_model(), {0, 0, 0}, ed.settings()); }
};

std::string vec(double x, double y, double z) {
  return "[" + std::to_string(x) + "," + std::to_string(y) + "," + std::to_string(z) + "]";
}

// 건물 하나 꼴: 맨 위 노드 아래 구역들, 그 아래 조각들. 구역 하나가 셀 하나쯤이다
struct Building {
  NodeId top = 0;
  std::vector<NodeId> zones, parts;
};
Building building(Scene& sc, int zones, int parts) {
  Building b;
  b.top = sc.create("건물");
  for (int z = 0; z < zones; ++z) {
    const NodeId zone = sc.create("구역", b.top, Json::parse(R"({"transform":{"position":)" + vec(z * 200.0, 0, 0) + "}}"));
    b.zones.push_back(zone);
    for (int i = 0; i < parts; ++i)
      b.parts.push_back(sc.create("조각", zone, Json::parse(R"({"transform":{"position":)" + vec(i % 20 * 3.0, i / 400 * 3.0, i / 20 % 20 * 3.0) +
                                                           R"(},"mesh":{"shape":"box","color":[0.5,0.5,0.5]}})")));
  }
  return b;
}

// 조금씩 고쳐 온 셀 표가 처음부터 센 것과 같은가
bool same_as_full(Editor& ed) {
  ed.world().refresh(ed.scene(), &ed.city_model());
  World fresh;
  fresh.set_offset(ed.world().offset());
  fresh.refresh(ed.scene(), &ed.city_model());
  const auto &a = ed.world().cells(), &b = fresh.cells();
  if (a.size() != b.size()) {
    std::fprintf(stderr, "  셀 수 %zu != %zu\n", a.size(), b.size());
    return false;
  }
  for (const auto& [k, c] : b) {
    const auto it = a.find(k);
    if (it == a.end()) return false;
    const auto& d = it->second;
    if (d.nodes != c.nodes || d.node_triangles != c.node_triangles || d.node_bytes != c.node_bytes || d.signature != c.signature ||
        d.city_triangles != c.city_triangles) {
      std::fprintf(stderr, "  셀 (%lld,%lld): 노드 %d/%d 지문 %llx/%llx\n", static_cast<long long>(k.first), static_cast<long long>(k.second),
                   d.nodes, c.nodes, static_cast<unsigned long long>(d.signature), static_cast<unsigned long long>(c.signature));
      return false;
    }
  }
  for (const auto& [id, n] : ed.scene().nodes())
    if (ed.world().node_loaded(ed.scene(), id) != ed.world().loaded(ed.world().cell_of_local(prism::editor::node_world(ed.scene(), id).t.x,
                                                                                               prism::editor::node_world(ed.scene(), id).t.z)))
      return false;
  return true;
}

// 컴포넌트 목록이 온 씬을 훑은 것과 같은가
bool same_index(const Scene& sc) {
  for (const char* name : {"mesh", "light", "transform", "tag", "없음"}) {
    std::set<NodeId> want;
    for (const auto& [id, n] : sc.nodes())
      if (n.components.has(name)) want.insert(id);
    if (sc.with(name) != want) return false;
  }
  return true;
}

bool same_picks(PickBoxes& boxes, const Scene& sc, std::mt19937& rng, int rays) {
  std::uniform_real_distribution<double> at(-50, 700), up(5, 60), aim(-1, 1);
  for (int i = 0; i < rays; ++i) {
    prism::xf::Ray ray{{at(rng), up(rng), at(rng) / 4}, prism::xf::normalize({aim(rng), -std::abs(aim(rng)) - 0.05, aim(rng)})};
    const auto accept = [i](const Node& n) { return i % 3 || n.id % 2; };
    const auto a = boxes.pick(sc, ray, accept), b = prism::editor::pick(sc, ray, accept);
    if (a.id != b.id || a.t != b.t || a.slot != b.slot) {
      std::fprintf(stderr, "  고른 노드 %llu != %llu\n", static_cast<unsigned long long>(a.id), static_cast<unsigned long long>(b.id));
      return false;
    }
  }
  return true;
}

}  // namespace

TEST_CASE("편집 속도: 큰 씬에서 조각 하나를 옮기면 그것만 다시 센다") {
  Fx f;
  const Building b = building(f.ed.scene(), 4, 1000);
  f.frame();
  CHECK(f.ed.world().recounted() == f.ed.scene().size());
  f.frame();
  CHECK(f.ed.world().recounted() == f.ed.scene().size());  // 바뀐 것이 없으면 다시 세지 않는다 (앞의 수 그대로)

  f.run("scene.set", R"({"ids":[)" + std::to_string(b.parts[10]) + R"(],"component":"transform","value":{"position":[1,2,3]}})");
  f.frame();
  CHECK(f.ed.world().recounted() == 1);
  CHECK(same_as_full(f.ed));
  f.ed.undo();
  f.frame();
  CHECK(f.ed.world().recounted() == 1);
  f.ed.redo();
  f.frame();
  CHECK(f.ed.world().recounted() == 1);
  CHECK(same_as_full(f.ed));

  // 구역을 옮기면 그 아래까지, 이름만 바꾸면 아래는 그대로
  f.run("scene.set", R"({"ids":[)" + std::to_string(b.zones[1]) + R"(],"component":"transform","value":{"position":[900,0,0]}})");
  f.frame();
  CHECK(f.ed.world().recounted() == 1001);
  CHECK(same_as_full(f.ed));
  f.run("scene.rename", R"({"id":)" + std::to_string(b.top) + R"(,"name":"새 이름"})");
  f.frame();
  CHECK(f.ed.world().recounted() == 1);
  // 조각이 수천 개인 부모 아래에 하나를 더하고 지워도 형제는 다시 세지 않는다
  const NodeId made = f.ed.scene().create("새 조각", b.top, Json::parse(R"({"mesh":{"shape":"box"}})"));
  f.frame();
  CHECK(f.ed.world().recounted() <= 2);
  CHECK(same_as_full(f.ed));
  f.ed.scene().remove(made);
  f.frame();
  CHECK(f.ed.world().recounted() <= 2);
  CHECK(same_as_full(f.ed));
}

TEST_CASE("편집 속도: 아무렇게나 고쳐도 조금씩 센 것이 처음부터 센 것과 같다") {
  Fx f;
  Building b = building(f.ed.scene(), 3, 60);
  PickBoxes boxes;
  NodeFilter mirrors(prism::editor::is_mirror_plane);
  std::mt19937 rng(7);
  f.frame();
  const auto some = [&]() -> NodeId {
    const auto& nodes = f.ed.scene().nodes();
    if (nodes.empty()) return 0;
    auto it = nodes.begin();
    std::advance(it, std::ptrdiff_t(rng() % nodes.size()));
    return it->first;
  };
  std::uniform_real_distribution<double> at(-600, 600), turn(-180, 180), size(0.2, 3);
  int undone = 0;
  for (int step = 0; step < 240; ++step) {
    const NodeId id = some(), other = some();
    std::string error;
    const auto set = [&](NodeId n, const char* component, const std::string& value) {
      f.ed.run("scene.set", Json::parse(R"({"ids":[)" + std::to_string(n) + R"(],"component":")" + component + R"(","value":)" + value + "}"), "editor", &error);
    };
    switch (rng() % 10) {
      case 0:
      case 1:
        set(id, "transform", R"({"position":)" + vec(at(rng), 0, at(rng)) + R"(,"rotation":)" + vec(0, turn(rng), turn(rng)) + R"(,"scale":)" +
                                 vec(size(rng), size(rng), size(rng)) + "}");
        break;
      case 2: set(id, "light", R"({"type":"point"})"); break;
      case 3: set(id, "mesh", rng() % 2 ? R"({"shape":"plane","mirror":true})" : R"({"shape":"sphere"})"); break;
      case 4: f.ed.run("scene.create", Json::parse(R"({"shape":"box","position":)" + vec(at(rng), 0, at(rng)) + "}"), "editor", &error); break;
      case 5:
        f.ed.run("scene.reparent", Json::parse(R"({"ids":[)" + std::to_string(id) + R"(],"parent":)" + std::to_string(rng() % 3 ? other : 0) + "}"), "editor", &error);
        break;
      case 6:
        if (f.ed.scene().size() > 60 && f.ed.scene().get(id)->children.size() < 20)
          f.ed.run("scene.delete", Json::parse(R"({"ids":[)" + std::to_string(id) + "]}"), "editor", &error);
        break;
      case 7: undone += f.ed.undo(); break;
      case 8: f.ed.redo(); break;
      case 9:
        f.ed.run("component.remove", Json::parse(R"({"ids":[)" + std::to_string(id) + R"(],"component":")" + (rng() % 2 ? "light" : "mesh") + R"("})"), "editor", &error);
        break;
    }
    if (step % 3) f.frame();  // 여러 번 고친 뒤 한 번 세는 때도 있다
    if (step % 5 == 0) {
      CHECK(same_as_full(f.ed));
      CHECK(same_picks(boxes, f.ed.scene(), rng, 12));
      CHECK(same_index(f.ed.scene()));
      std::set<NodeId> want;
      for (const auto& [nid, n] : f.ed.scene().nodes())
        if (prism::editor::is_mirror_plane(n)) want.insert(nid);
      CHECK(mirrors.update(f.ed.scene()) == want);
    }
  }
  CHECK(undone > 0);
}

TEST_CASE("편집 속도: 플레이 중 움직이는 노드와 플레이를 끝낸 뒤에도 셀이 맞다") {
  Fx f;
  const Building b = building(f.ed.scene(), 2, 200);
  PickBoxes boxes;
  std::mt19937 rng(3);
  f.frame();
  CHECK(same_picks(boxes, f.ed.scene(), rng, 4));
  f.run("play.start", R"({"mode":"none"})");
  Scene& sc = f.ed.scene();
  for (int i = 0; i < 40; ++i) {
    sc.set_pose(b.parts[5], {double(i) * 20, 0, 0, 0, double(i), 0, 1, 1, 1});
    sc.set_pose(b.parts[6], {0, double(i), 0, 0, 0, 0, 1, 1, 1});
    if (i == 20) sc.set_off(b.parts[7], true);
    f.frame();
    CHECK(f.ed.world().recounted() <= 3);
  }
  CHECK(same_as_full(f.ed));
  CHECK(same_picks(boxes, sc, rng, 12));
  f.run("play.stop");
  f.frame();
  CHECK(same_as_full(f.ed));
  CHECK(same_picks(boxes, f.ed.scene(), rng, 12));
  CHECK(same_index(f.ed.scene()));
}

TEST_CASE("편집 속도: 사람이 내렸다 올린 빈 셀은 표에 남지 않는다") {
  Fx f;
  building(f.ed.scene(), 1, 10);
  f.frame();
  const size_t cells = f.ed.world().cells().size();
  f.ed.world().set_user_unloaded({{40, 40}}, true);
  f.ed.scene().create("아무것");
  f.frame();
  CHECK(f.ed.world().cells().size() == cells + 1);
  f.ed.world().set_user_unloaded({{40, 40}}, false);
  f.ed.scene().create("아무것");
  f.frame();
  CHECK(f.ed.world().cells().size() == cells);
  CHECK(same_as_full(f.ed));
}

TEST_CASE("편집 속도: 변경 기록이 넘쳐도 프레임마다 읽는 쪽은 놓치지 않는다") {
  Scene sc("a");
  std::vector<NodeId> ids, got;
  for (int i = 0; i < 100; ++i) ids.push_back(sc.create("뼈"));
  uint64_t seen = sc.change_count();
  // 캐릭터 여럿이 움직이는 플레이: 기록 65,536칸을 몇 번 넘긴다
  int missed = 0;
  for (int frame = 0; frame < 3000; ++frame) {
    for (size_t i = 0; i < ids.size(); ++i) sc.set_pose(ids[i], {double(frame), 0, 0, 0, 0, 0, 1, 1, 1});
    missed += !sc.changes_since(seen, &got) || got.size() != ids.size();
    seen = sc.change_count();
  }
  CHECK(missed == 0);
}

TEST_CASE("에셋 번호: 노드 편집에는 그대로이고, 에셋 목록이 달라질 때만 오른다") {
  Fx f;
  const auto dir = std::filesystem::temp_directory_path() /
                   ("prism_asset_rev_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  std::filesystem::create_directories(dir);
  f.ed.use_data_dir(dir.string());
  f.run("asset.list");
  const NodeId box = NodeId(f.run("scene.create", R"({"shape":"box"})")["id"].as_num());
  uint64_t rev = f.ed.asset_revision();
  for (int i = 0; i < 5; ++i)
    f.run("scene.set", R"({"ids":[)" + std::to_string(box) + R"(],"component":"transform","value":{"position":)" + vec(i, 0, 0) + "}}");
  f.ed.undo();
  f.ed.redo();
  f.run("asset.list");
  f.run("asset.list", R"({"kind":"material"})");
  CHECK(f.ed.asset_revision() == rev);

  const auto rose = [&] {
    const bool up = f.ed.asset_revision() > rev;
    f.run("asset.list");
    rev = f.ed.asset_revision();
    return up;
  };
  const std::string id = f.run("prefab.create", R"({"ids":[)" + std::to_string(box) + R"(],"name":"상자"})").str("id");
  CHECK(!id.empty());
  CHECK(rose());
  f.run("asset.rename", R"({"id":")" + id + R"(","name":"새 상자"})");
  CHECK(rose());
  f.run("asset.folder.create", R"({"path":"차"})");
  CHECK(rose());
  f.run("asset.move", R"({"id":")" + id + R"(","folder":"차"})");
  CHECK(rose());
  const std::string wall = f.run("material.create", R"({"name":"벽"})").str("id");
  CHECK(!wall.empty());
  CHECK(rose());
  // 되돌리기로 달라진 것도 알린다
  f.run("material.set", R"({"id":")" + wall + R"(","roughness":0.9})");
  CHECK(rose());
  CHECK(f.ed.undo());
  CHECK(rose());
  // folders는 거르기와 상관없이 모두 온다 (에셋 창이 한 번에 읽는다)
  CHECK(f.run("asset.list", R"({"kind":"material","query":"벽"})")["folders"] == f.run("asset.list")["folders"]);
}
