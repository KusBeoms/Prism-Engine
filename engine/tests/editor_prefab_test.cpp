// C1-8: 프리팹(재사용 원본)과 에셋 목록. 원본에 반영하면 모든 복사본이 따라오고 덮어쓴 칸은 남는다,
// 폴더·찾기·종류, 옮기고 이름 바꿔도 링크가 남음, 쓰는 곳 찾기, 끌어 놓기, 미리보기 그림.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/prefab.hpp"
#include "prism/kernel/kernel.hpp"

using prism::DVec3;
using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::MeshAsset;
using prism::editor::MeshData;
using prism::editor::NodeId;
namespace fs = std::filesystem;
namespace xf = prism::xf;

namespace {

bool near(double a, double b, double eps = 1e-4) { return std::abs(a - b) <= eps; }

fs::path temp_dir(const char* tag) {
  const auto n = std::chrono::steady_clock::now().time_since_epoch().count();
  fs::path p = fs::temp_directory_path() / (std::string("prism_") + tag + "_" + std::to_string(n));
  fs::remove_all(p);
  fs::create_directories(p);
  return p;
}

std::string q(const std::string& s) { return "\"" + s + "\""; }
std::string n(NodeId id) { return std::to_string(id); }

struct Fx {
  Kernel kernel;
  Editor ed{kernel};
  fs::path dir;
  explicit Fx(const char* tag) : dir(temp_dir(tag)) {
    kernel.log().set_sink([](const prism::LogRecord&) {});
    std::string error;
    kernel.plugins().add_builtin(&error);
    kernel.plugins().start(&error);
    prism::editor::prefab_store().clear();
    ed.use_data_dir((dir / "data").string());
  }
  Json run(const std::string& name, const std::string& args = "{}") {
    std::string error;
    Json r = ed.run(name, Json::parse(args), "editor", &error);
    last_error = error;
    return r;
  }
  NodeId make(const std::string& args) { return NodeId(run("scene.create", args)["id"].as_num()); }
  const prism::editor::Node* node(NodeId id) { return ed.scene().get(id); }
  const std::vector<NodeId>& kids(NodeId id) { return ed.scene().get(id)->children; }
  double size_x(NodeId id) { return node(id)->components["mesh"]["size"][0].as_num(); }
  // 노드와 아래의 월드 상자 (자식이 있는 빈 노드 자기 상자는 뺀다)
  xf::Box tree_box(NodeId id) {
    xf::Box b;
    for (NodeId s : ed.scene().subtree(id)) {
      const auto* nd = ed.scene().get(s);
      if (!nd->children.empty() && !nd->components["mesh"].is_obj()) continue;
      const xf::Box w = prism::editor::node_world_bounds(ed.scene(), s);
      if (!w.empty()) {
        b.add(w.lo);
        b.add(w.hi);
      }
    }
    return b;
  }
  std::string last_error;
};

}  // namespace

TEST_CASE("프리팹: 만들기, 놓기, 원본에 반영하면 다른 복사본이 따라오고 덮어쓴 칸은 남는다") {
  Fx f("prefab");
  const NodeId a = f.make(R"({"shape":"box","name":"다리","position":[0,0.5,0]})");
  const NodeId b = f.make(R"({"shape":"box","name":"판","position":[0,1.5,0]})");
  Json r = f.run("prefab.create", "{\"ids\":[" + n(a) + "," + n(b) + "],\"name\":\"탁자\"}");
  CHECK(f.last_error.empty());
  const std::string pid = r.str("id");
  const NodeId inst1 = NodeId(r["node"].as_num());
  CHECK(pid.size() == 32);
  CHECK(f.node(inst1)->components["prefab"].str("id") == pid);
  CHECK(f.kids(inst1).size() == 2);
  // 파일이 에셋 폴더에
  const std::string file = prism::editor::prefab_store().path_of(pid);
  CHECK(!file.empty() && fs::exists(file));
  CHECK(file.find((f.dir / "data" / "assets").string()) == 0);

  // 놓기: 바닥 가운데가 그 점에
  Json p = f.run("asset.place", "{\"id\":" + q(pid) + ",\"position\":[10,0,0]}");
  CHECK(f.last_error.empty());
  const NodeId inst2 = NodeId(p["id"].as_num());
  CHECK(f.node(inst2)->components["prefab"].str("id") == pid);
  const xf::Box wb = f.tree_box(inst2);
  CHECK(near(wb.lo.y, 0) && near((wb.lo.x + wb.hi.x) / 2, 10) && near((wb.lo.z + wb.hi.z) / 2, 0));
  CHECK(f.kids(inst2).size() == 2);

  // 복사본 2에서 다리 크기를 덮어쓴다
  const NodeId leg2 = f.kids(inst2)[0];
  f.run("scene.set", "{\"ids\":[" + n(leg2) + "],\"component\":\"mesh\",\"key\":\"size\",\"value\":[0.3,1,0.3]}");
  Json ov = f.run("prefab.overrides", "{\"id\":" + n(inst2) + "}");
  CHECK(f.last_error.empty());
  CHECK(ov["overrides"].size() == 1);
  CHECK(ov["overrides"][0].str("component") == "mesh" && ov["overrides"][0].str("key") == "size");
  // 맨 위 자리는 덮어쓰기가 아니다
  CHECK(f.run("prefab.overrides", "{\"id\":" + n(inst1) + "}")["overrides"].size() == 0);

  // 복사본 1에서 판 색과 다리 크기를 바꾸고 원본에 반영
  const NodeId leg1 = f.kids(inst1)[0], top1 = f.kids(inst1)[1];
  f.run("scene.set", "{\"ids\":[" + n(top1) + "],\"component\":\"mesh\",\"key\":\"color\",\"value\":[1,0,0]}");
  f.run("scene.set", "{\"ids\":[" + n(leg1) + "],\"component\":\"mesh\",\"key\":\"size\",\"value\":[2,1,2]}");
  Json ap = f.run("prefab.apply", "{\"id\":" + n(top1) + "}");
  CHECK(f.last_error.empty());
  CHECK(ap["updated"].as_num() == 1);
  // 복사본 2: 판 색은 따라오고, 덮어쓴 다리 크기는 남는다
  const NodeId top2 = f.kids(inst2)[1];
  CHECK(f.node(top2)->components["mesh"]["color"][0].as_num() == 1);
  CHECK(near(f.size_x(leg2), 0.3));
  // 자리도 그대로
  CHECK(near(f.tree_box(inst2).center().x, 10, 0.6));

  // 한 칸만 원본 값으로
  f.run("prefab.revert", "{\"id\":" + n(leg2) + ",\"component\":\"mesh\",\"key\":\"size\"}");
  CHECK(f.last_error.empty());
  CHECK(near(f.size_x(leg2), 2));
  CHECK(f.run("prefab.overrides", "{\"id\":" + n(inst2) + "}")["overrides"].size() == 0);

  // 되돌리기 한 번에 원본 값으로 가기 전
  f.run("edit.undo");
  CHECK(near(f.size_x(leg2), 0.3));
  f.run("edit.redo");
  CHECK(near(f.size_x(leg2), 2));
}

TEST_CASE("프리팹: 나무 모양을 바꿔 반영해도 덮어쓴 칸과 덧붙인 자식이 남고, 풀면 끊긴다") {
  Fx f("prefab_tree");
  const NodeId a = f.make(R"({"shape":"box","name":"몸"})");
  Json r = f.run("prefab.create", "{\"ids\":[" + n(a) + "],\"name\":\"로봇\"}");
  CHECK(f.last_error.empty());
  const std::string pid = r.str("id");
  // 한 노드만이면 묶지 않고 그 노드가 복사본
  CHECK(NodeId(r["node"].as_num()) == a);
  const NodeId inst2 = NodeId(f.run("asset.place", "{\"id\":" + q(pid) + ",\"position\":[5,0,0]}")["id"].as_num());
  // 복사본 2: 몸 크기를 덮어쓰고 자식을 덧붙인다
  f.run("scene.set", "{\"ids\":[" + n(inst2) + "],\"component\":\"mesh\",\"key\":\"size\",\"value\":[3,1,1]}");
  const NodeId extra = f.make("{\"shape\":\"sphere\",\"name\":\"모자\",\"parent\":" + n(inst2) + "}");
  CHECK(f.node(extra)->parent == inst2);
  // 복사본 1에 팔을 붙여 반영 (나무 모양이 바뀜)
  const NodeId arm = f.make("{\"shape\":\"cylinder\",\"name\":\"팔\",\"parent\":" + n(a) + "}");
  CHECK(f.node(arm)->parent == a);
  f.run("prefab.apply", "{\"id\":" + n(a) + "}");
  CHECK(f.last_error.empty());
  bool has_arm = false, has_hat = false;
  for (NodeId c : f.kids(inst2)) {
    has_arm = has_arm || f.node(c)->name == "팔";
    has_hat = has_hat || f.node(c)->name == "모자";
  }
  CHECK(has_arm && has_hat);
  CHECK(near(f.size_x(inst2), 3));
  Json ov = f.run("prefab.overrides", "{\"id\":" + n(inst2) + "}");
  CHECK(ov["added"].size() == 1);
  // 같은 프리팹을 품은 복사본은 반영할 수 없다
  f.run("scene.reparent", "{\"ids\":[" + n(inst2) + "],\"parent\":" + n(a) + "}");
  f.run("prefab.apply", "{\"id\":" + n(a) + "}");
  CHECK(!f.last_error.empty());
  f.run("edit.undo");
  // 풀기
  f.run("prefab.unpack", "{\"ids\":[" + n(inst2) + "]}");
  CHECK(f.last_error.empty());
  CHECK(!f.node(inst2)->components.has("prefab"));
  CHECK(!f.run("prefab.overrides", "{\"id\":" + n(inst2) + "}").is_obj());
}

TEST_CASE("에셋 목록: 폴더·찾기·종류, 옮기고 이름을 바꿔도 링크가 남고, 쓰는 곳을 찾는다") {
  Fx f("library");
  const fs::path root = f.dir / "data" / "assets";
  // 메시 에셋 하나를 파일로
  MeshAsset m;
  m.id = prism::editor::new_asset_id();
  m.name = "원뿔 돌";
  m.data = MeshData::from_primitive("cone", {0.5f, 0.5f, 0.5f});
  std::string error;
  fs::create_directories(root);
  CHECK(prism::editor::write_pmesh((root / prism::editor::pmesh_file_name(m)).string(), m, &error));
  // 프리팹 하나
  const NodeId a = f.make(R"({"shape":"box","name":"상자"})");
  const std::string pid = f.run("prefab.create", "{\"ids\":[" + n(a) + "],\"name\":\"나무 상자\"}").str("id");

  // 같은 프로세스의 다른 시험 폴더도 훑으므로 이 시험 폴더 것만 센다
  auto mine = [&](const Json& r) {
    size_t c = 0;
    for (auto& it : r["items"].arr()) c += it.str("path").rfind(root.string(), 0) == 0 ? 1 : 0;
    return c;
  };
  Json all = f.run("asset.list");
  CHECK(f.last_error.empty());
  bool mesh_seen = false, prefab_seen = false;
  for (auto& it : all["items"].arr()) {
    mesh_seen = mesh_seen || (it.str("id") == m.id && it.str("kind") == "mesh" && it.num("triangles", 0) > 0);
    prefab_seen = prefab_seen || (it.str("id") == pid && it.str("kind") == "prefab");
  }
  CHECK(mesh_seen && prefab_seen);
  CHECK(mine(all) == 2);
  CHECK(mine(f.run("asset.list", R"({"kind":"prefab"})")) == 1);
  CHECK(mine(f.run("asset.list", R"({"query":"원뿔 돌"})")) == 1);
  CHECK(f.run("asset.list", R"({"query":"없는 이름 xyz"})")["items"].size() == 0);

  // 메시를 놓고, 폴더를 만들어 옮긴다
  const NodeId placed = NodeId(f.run("asset.place", "{\"id\":" + q(m.id) + ",\"position\":[0,0,4]}")["id"].as_num());
  CHECK(f.last_error.empty());
  CHECK(f.node(placed)->components["mesh"].str("asset") == m.id);
  CHECK(near(f.tree_box(placed).lo.y, 0));
  f.run("asset.folder.create", R"({"path":"돌/작은"})");
  CHECK(f.last_error.empty() && fs::is_directory(root / "돌" / "작은"));
  CHECK(!f.run("asset.folder.create", R"({"path":"../밖"})").is_obj());
  f.run("asset.move", "{\"id\":" + q(m.id) + ",\"folder\":\"돌/작은\"}");
  CHECK(f.last_error.empty());
  CHECK(prism::editor::mesh_store().path_of(m.id).find("작은") != std::string::npos);
  Json in_folder = f.run("asset.list", R"({"folder":"돌"})");
  CHECK(in_folder["items"].size() == 1 && in_folder["items"][0].str("folder") == "돌/작은");
  f.run("asset.move", "{\"id\":" + q(pid) + ",\"folder\":\"돌\"}");
  CHECK(f.last_error.empty());
  CHECK(prism::editor::prefab_store().path_of(pid).find("돌") != std::string::npos);
  // 이름 바꾸기: 파일 이름도, 링크는 그대로
  f.run("asset.rename", "{\"id\":" + q(m.id) + ",\"name\":\"자갈\"}");
  CHECK(f.last_error.empty());
  CHECK(prism::editor::mesh_store().path_of(m.id).find("자갈") != std::string::npos);
  CHECK(prism::editor::mesh_store().resolve(m.id)->name == "자갈");
  CHECK(prism::editor::node_shape(*f.node(placed)) == "asset:" + m.id);
  f.run("asset.rename", "{\"id\":" + q(pid) + ",\"name\":\"큰 상자\"}");
  CHECK(prism::editor::prefab_store().path_of(pid).find("큰 상자") != std::string::npos);
  // 다시 읽어도 찾는다 (창고를 비우고)
  prism::editor::prefab_store().clear();
  CHECK(prism::editor::prefab_store().resolve(pid) && prism::editor::prefab_store().resolve(pid)->name == "큰 상자");

  // 쓰는 곳
  Json u = f.run("asset.usages", "{\"id\":" + q(m.id) + "}");
  CHECK(u["nodes"].size() == 1 && NodeId(u["nodes"][0]["id"].as_num()) == placed);
  Json up = f.run("asset.usages", "{\"id\":" + q(pid) + "}");
  CHECK(up["nodes"].size() == 1 && NodeId(up["nodes"][0]["id"].as_num()) == a);

  // 미리보기 그림: 0..1 칸 안, 삼각형마다 색 하나
  const prism::editor::Thumb t = prism::editor::make_thumb(m.data);
  CHECK(!t.rgba.empty() && t.xy.size() == t.rgba.size() * 6);
  bool inside = true;
  for (float v : t.xy) inside = inside && v >= -1e-4f && v <= 1.0001f;
  CHECK(inside);
}
