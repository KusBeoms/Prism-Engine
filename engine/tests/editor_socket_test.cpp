// 메시 소켓: 겉면 점에 소켓 두기, 다른 노드를 붙이면 자식이 되어 그 자리·법선을 따른다, 소켓 노드를 옮기면 따라간다,
// 되돌리기, 소켓 지우기·떼기, 뼈대 메시 포즈를 따라가기(정점 소켓), 저장한 씬 JSON에 남기.
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/sockets.hpp"
#include "prism/kernel/kernel.hpp"

using prism::DVec3;
using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::NodeId;
namespace fs = std::filesystem;

namespace {

struct Fx {
  Kernel kernel;
  Editor ed{kernel};
  Fx() { run("city.new", R"({"from":"empty","size":200})"); }
  static std::string idj(NodeId id) { return std::to_string(id); }
  Json run(const char* name, const std::string& args = "{}") {
    std::string error;
    Json r = ed.run(name, Json::parse(args), "editor", &error);
    if (!error.empty()) std::fprintf(stderr, "  %s: %s\n", name, error.c_str());
    return r;
  }
  bool fails(const char* name, const std::string& args = "{}") {
    std::string error;
    ed.run(name, Json::parse(args), "editor", &error);
    return !error.empty();
  }
  NodeId make(const std::string& args) { return NodeId(run("scene.create", args)["id"].as_num()); }
  DVec3 world(NodeId id) { return prism::editor::node_world(ed.scene(), id).t; }
  DVec3 up(NodeId id) { return prism::xf::normalize(prism::editor::node_world(ed.scene(), id).l.col(1)); }
};

bool near(double a, double b, double eps) { return std::abs(a - b) <= eps; }
bool near(DVec3 a, DVec3 b, double eps) { return near(a.x, b.x, eps) && near(a.y, b.y, eps) && near(a.z, b.z, eps); }
DVec3 v3(const Json& j) { return {j[0].as_num(), j[1].as_num(), j[2].as_num()}; }

}  // namespace

TEST_CASE("socket: 겉면에 두고 붙이면 자리와 법선을 따른다") {
  Fx f;
  const NodeId box = f.make(R"({"name":"상자","shape":"box","position":[3,0,0]})");
  const NodeId hat = f.make(R"({"name":"모자","shape":"sphere","position":[-5,0,0]})");
  // 위에서 내려다본 점 → 윗면 가운데, 법선 위
  Json s = f.run("socket.add", R"({"id":)" + Fx::idj(box) + R"(,"name":"top","point":[3,10,0]})");
  CHECK(s["valid"].as_bool());
  const DVec3 p = v3(s["point"]);
  CHECK(near(p.x, 3, 1e-6) && near(p.z, 0, 1e-6) && p.y > 0);
  CHECK(near(v3(s["normal"]), {0, 1, 0}, 1e-9));
  // 옆에서 본 점 → 옆면, 법선 +x
  Json side = f.run("socket.add", R"({"id":)" + Fx::idj(box) + R"(,"name":"side","point":[10,0,0]})");
  CHECK(near(v3(side["normal"]), {1, 0, 0}, 1e-9));
  CHECK(f.run("socket.list", R"({"id":)" + Fx::idj(box) + "}")["nodes"][0]["sockets"].size() == 2);
  // 같은 이름은 바꾼다
  f.run("socket.add", R"({"id":)" + Fx::idj(box) + R"(,"name":"side","point":[-10,0,0]})");
  Json list = f.run("socket.list", R"({"id":)" + Fx::idj(box) + "}")["nodes"][0]["sockets"];
  CHECK(list.size() == 2);
  CHECK(near(v3(list[1]["normal"]), {-1, 0, 0}, 1e-9));
  CHECK(f.run("socket.list")["nodes"].size() == 1);  // id가 없으면 씬 전체

  // 붙이면 자식이 되고 그 자리에, y축이 법선
  Json at = f.run("attach.set", R"({"ids":[)" + Fx::idj(hat) + R"(],"target":)" + Fx::idj(box) + R"(,"socket":"top"})");
  CHECK(at["ids"].size() == 1);
  CHECK(f.ed.scene().get(hat)->parent == box);
  CHECK(near(f.world(hat), p, 1e-6));
  CHECK(near(f.up(hat), {0, 1, 0}, 1e-6));
  CHECK(f.run("socket.list", R"({"id":)" + Fx::idj(box) + "}")["nodes"][0]["sockets"][0]["attached"].size() == 1);
  // 덧붙인 위치는 소켓 축 기준 (위로 0.5)
  f.run("attach.set", R"({"ids":[)" + Fx::idj(hat) + R"(],"target":)" + Fx::idj(box) + R"(,"socket":"top","position":[0,0.5,0]})");
  CHECK(near(f.world(hat), p + DVec3{0, 0.5, 0}, 1e-6));
  // 옆 소켓으로 옮기면 법선(-x)이 y축
  f.run("attach.set", R"({"ids":[)" + Fx::idj(hat) + R"(],"target":)" + Fx::idj(box) + R"(,"socket":"side"})");
  CHECK(near(f.up(hat), {-1, 0, 0}, 1e-6));
  f.run("edit.undo");
  CHECK(near(f.world(hat), p + DVec3{0, 0.5, 0}, 1e-6));

  // 소켓 노드를 돌리면 따라 돈다 (자식이라)
  f.run("transform.set", R"({"items":[{"id":)" + Fx::idj(box) + R"(,"rotation":[0,0,90]}]})");
  CHECK(near(f.up(hat), {-1, 0, 0}, 1e-6));
  f.ed.sockets_tick();  // 바뀐 것이 없으면 아무것도 안 쓴다
  CHECK(near(f.up(hat), {-1, 0, 0}, 1e-6));

  // 잘못된 입력
  CHECK(f.fails("attach.set", R"({"ids":[)" + Fx::idj(hat) + R"(],"target":)" + Fx::idj(box) + R"(,"socket":"없음"})"));
  CHECK(f.fails("attach.set", R"({"ids":[)" + Fx::idj(box) + R"(],"target":)" + Fx::idj(hat) + R"(,"socket":"top"})"));  // 자기 아래
  const NodeId empty = f.make(R"({"name":"빈","shape":"empty"})");
  CHECK(f.fails("socket.add", R"({"id":)" + Fx::idj(empty) + R"(,"name":"x"})"));
  CHECK(f.fails("socket.add", R"({"id":)" + Fx::idj(box) + R"(,"name":"v","vertex":100000})"));

  // 떼면 월드 자리를 두고 소켓 노드의 부모(맨 위)로
  const DVec3 before = f.world(hat);
  f.run("attach.clear", R"({"ids":[)" + Fx::idj(hat) + "]}");
  CHECK(f.ed.scene().get(hat)->parent == 0);
  CHECK(!f.ed.scene().get(hat)->components["attach"].is_obj());
  CHECK(near(f.world(hat), before, 1e-6));
  f.run("edit.undo");
  CHECK(f.ed.scene().get(hat)->parent == box);

  // 소켓을 지우면 붙은 노드는 남고 attach만 떨어진다
  Json rm = f.run("socket.remove", R"({"id":)" + Fx::idj(box) + R"(,"name":"top"})");
  CHECK(rm["detached"].size() == 1);
  CHECK(f.ed.scene().has(hat));
  CHECK(!f.ed.scene().get(hat)->components["attach"].is_obj());
  CHECK(f.fails("socket.remove", R"({"id":)" + Fx::idj(box) + R"(,"name":"top"})"));
  f.run("edit.undo");
  CHECK(f.ed.scene().get(hat)->components["attach"].is_obj());

  // 씬 JSON에 남는다
  const Json saved = f.ed.scene().to_json();
  const auto back = prism::editor::Scene::from_json(saved);
  CHECK(back.get(box)->components["sockets"]["list"].size() == 2);
  CHECK(back.get(hat)->components["attach"].str("socket") == "top");
}

TEST_CASE("socket: 가까운 점 찾기와 정점 소켓") {
  prism::editor::MeshData m;
  m.positions = {{0, 0, 0}, {1, 0, 0}, {0, 0, -1}};
  m.indices = {0, 1, 2};
  namespace so = prism::editor::sockets;
  so::Closest c;
  CHECK(so::closest(m, {0.25, 3, -0.25}, &c));
  CHECK(near(c.point, {0.25, 0, -0.25}, 1e-12));
  CHECK(near(c.distance, 3, 1e-12));
  CHECK(so::closest(m, {5, 0, 0}, &c));  // 삼각형 밖 → 꼭짓점
  CHECK(near(c.point, {1, 0, 0}, 1e-12));
  CHECK(so::at_vertex(m, 2, &c));
  CHECK(near(c.bary, {0, 0, 1}, 1e-12));
  CHECK(!so::at_vertex(m, 7, &c));
  so::Socket s;
  s.bary = {1.0 / 3, 1.0 / 3, 1.0 / 3};
  s.offset = 0.5;
  prism::xf::Affine fr;
  CHECK(so::frame(m, s, &fr));
  CHECK(near(fr.t, {1.0 / 3, 0.5, -1.0 / 3}, 1e-12));  // 반시계 → 법선 +y
  CHECK(near(fr.l.col(1), {0, 1, 0}, 1e-12));
  s.triangle = 3;
  CHECK(!so::frame(m, s, &fr));
  // 목록 왕복
  std::vector<so::Socket> list{{"a", 0, {0, 1, 0}, 0.1, false}};
  const auto again = so::parse(so::to_json(list));
  CHECK(again.size() == 1 && again[0].name == "a" && !again[0].align && near(again[0].bary, {0, 1, 0}, 1e-12));
}

namespace {

// 두 뼈(j0 원점, j1 위로 1)와 세 정점 메시: v2만 j1을 따른다 (editor_anim_test와 같은 꼴)
std::string skinned_gltf() {
  std::string bin;
  auto put = [&](const void* p, size_t n) { bin.append(static_cast<const char*>(p), n); };
  const float pos[9] = {0, 0, 0, 1, 0, 0, 0, 2, 0};
  const uint16_t joints[12] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0};
  const float weights[12] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
  const float ibm[32] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -1, 0, 1};
  put(pos, sizeof pos);
  put(joints, sizeof joints);
  put(weights, sizeof weights);
  put(ibm, sizeof ibm);
  const std::string doc = R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],
    "nodes":[{"name":"인형","children":[1,2]},{"name":"몸통","mesh":0,"skin":0},{"name":"j0","children":[3]},{"name":"j1","translation":[0,1,0]}],
    "meshes":[{"primitives":[{"attributes":{"POSITION":0,"JOINTS_0":1,"WEIGHTS_0":2}}]}],
    "skins":[{"joints":[2,3],"inverseBindMatrices":3}],
    "animations":[{"name":"흔들기","samplers":[{"input":4,"output":5,"interpolation":"LINEAR"}],"channels":[{"sampler":0,"target":{"node":3,"path":"rotation"}}]}],
    "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,2,0]},
                 {"bufferView":1,"componentType":5123,"count":3,"type":"VEC4"},
                 {"bufferView":2,"componentType":5126,"count":3,"type":"VEC4"},
                 {"bufferView":3,"componentType":5126,"count":2,"type":"MAT4"},
                 {"bufferView":4,"componentType":5126,"count":2,"type":"SCALAR","min":[0],"max":[1]},
                 {"bufferView":5,"componentType":5126,"count":2,"type":"VEC4"}],
    "bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":24},
                   {"buffer":0,"byteOffset":60,"byteLength":48},{"buffer":0,"byteOffset":108,"byteLength":128},
                   {"buffer":0,"byteOffset":236,"byteLength":8},{"buffer":0,"byteOffset":244,"byteLength":32}],
    "buffers":[{"byteLength":276,"uri":"data:application/octet-stream;base64,)";
  const float times[2] = {0, 1};
  const float s = float(std::sqrt(0.5));
  const float quats[8] = {0, 0, 0, 1, 0, 0, s, s};  // 0도 → z 90도
  put(times, sizeof times);
  put(quats, sizeof quats);
  return doc + prism::editor::base64_encode(bin) + "\"}]}";
}

}  // namespace

TEST_CASE("socket: 뼈대 메시의 정점 소켓은 포즈를 따라간다") {
  Fx f;
  const fs::path dir = fs::temp_directory_path() / "prism_socket_skin";
  fs::remove_all(dir);
  fs::create_directories(dir);
  {
    std::ofstream o(dir / "doll.gltf", std::ios::binary);
    o << skinned_gltf();
  }
  Json r = f.run("file.import", "{\"path\":\"" + (dir / "doll.gltf").generic_string() + "\"}");
  const NodeId top = NodeId(r["id"].as_num());
  const NodeId body = NodeId(r["nodes"][1].as_num());
  const NodeId cup = f.make(R"({"name":"컵","shape":"sphere"})");
  Json s = f.run("socket.add", R"({"id":)" + Fx::idj(body) + R"(,"name":"hand","vertex":2})");
  CHECK(s["valid"].as_bool());
  f.run("attach.set", R"({"ids":[)" + Fx::idj(cup) + R"(],"target":)" + Fx::idj(body) + R"(,"socket":"hand"})");
  const DVec3 bind = f.world(cup);
  CHECK(near(bind - f.world(body), {0, 2, 0}, 1e-5));
  // 1초: j1이 z로 90도 → v2가 (-1, 1)로. 매 프레임 따라가기가 옮긴다
  f.run("anim.time.set", "{\"id\":" + Fx::idj(top) + ",\"time\":1}");
  f.ed.sockets_tick();
  CHECK(near(f.world(cup) - f.world(body), {-1, 1, 0}, 1e-4));
  CHECK(near(v3(f.run("socket.list", R"({"id":)" + Fx::idj(body) + "}")["nodes"][0]["sockets"][0]["point"]) - f.world(body), {-1, 1, 0}, 1e-3));
  fs::remove_all(dir);
}
