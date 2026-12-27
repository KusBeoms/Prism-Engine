// C5-1 애니메이션 (327–329, 486–491): 키와 보간(ease·linear), 자동 키, 타임라인 자석·밀어내기, 층 합성(안 쓰는 관절은
// 다른 트랙, 둘 다 쓰면 평균), 떨어진 클립 사이 완만한 전환, 두 뼈 IK, glTF 뼈대 메시 가져오기·포즈대로 굽기, 내보내고 다시 읽기.
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

#include "check.hpp"
#include "prism/editor/anim.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/kernel/kernel.hpp"

using prism::DVec3;
using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::NodeId;
namespace anim = prism::editor::anim;
namespace fs = std::filesystem;

namespace {

struct Fx {
  Kernel kernel;
  Editor ed{kernel};
  NodeId body = 0, arm = 0, fore = 0, hand = 0;
  Fx() {
    run("city.new", R"({"from":"empty","size":200})");
    body = make(R"({"name":"몸","shape":"empty"})");
    arm = make(R"({"name":"팔","shape":"empty","parent":)" + idj(body) + "}");
    fore = make(R"({"name":"아래팔","shape":"empty","parent":)" + idj(arm) + "}");
    hand = make(R"({"name":"손","shape":"empty","parent":)" + idj(fore) + "}");
    set(arm, "position", 0, 1, 0);
    set(fore, "position", 0, 1, 0);
    set(fore, "rotation", 0, 0, 10);  // 살짝 굽혀 IK가 굽는 쪽을 안다
    set(hand, "position", 0, 1, 0);
  }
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
  void set(NodeId id, const char* prop, double x, double y, double z) {
    run("transform.set", "{\"items\":[{\"id\":" + idj(id) + ",\"" + prop + "\":[" + std::to_string(x) + "," + std::to_string(y) + "," +
                             std::to_string(z) + "]}]}");
  }
  DVec3 rot(NodeId id) { return prism::editor::node_trs(*ed.scene().get(id)).rotation; }
  DVec3 world(NodeId id) { return prism::editor::node_world(ed.scene(), id).t; }
  void at(double t) { run("anim.time.set", "{\"id\":" + idj(body) + ",\"time\":" + std::to_string(t) + "}"); }
  // 클립 하나: 관절의 z 회전을 0초 0도 → len초 deg도
  int clip_z(const std::string& name, NodeId joint, double deg, double len = 1.0) {
    const int c = int(run("anim.clip.add", "{\"id\":" + idj(body) + ",\"name\":\"" + name + "\",\"length\":" + std::to_string(len) + "}")["clip"].as_num());
    run("anim.pose.set", "{\"items\":[{\"node\":" + idj(joint) + ",\"rotation\":[0,0,0]}],\"key\":false}");
    at(0);
    run("anim.key.set", "{\"nodes\":[" + idj(joint) + "],\"props\":[\"rotation\"],\"time\":0,\"clip\":" + std::to_string(c) + "}");
    run("anim.pose.set", "{\"items\":[{\"node\":" + idj(joint) + ",\"rotation\":[0,0," + std::to_string(deg) + "]}],\"key\":false}");
    run("anim.key.set", "{\"nodes\":[" + idj(joint) + "],\"props\":[\"rotation\"],\"time\":" + std::to_string(len) + ",\"clip\":" +
                            std::to_string(c) + "}");
    return c;
  }
};

bool near(double a, double b, double eps) { return std::abs(a - b) <= eps; }

fs::path temp_dir(const char* tag) {
  static int n = 0;
  fs::path p = fs::temp_directory_path() / (std::string("prism_anim_") + tag + "_" + std::to_string(++n));
  fs::remove_all(p);
  fs::create_directories(p);
  return p;
}

}  // namespace

TEST_CASE("anim: 쿼터니언·ease 기본") {
  CHECK(near(anim::ease(0.5), 0.5, 1e-12));
  CHECK(near(anim::ease(0.25), 0.15625, 1e-12));
  const anim::Quat a = anim::quat_euler_deg({0, 0, 0}), b = anim::quat_euler_deg({0, 0, 90});
  CHECK(near(anim::euler_of(anim::slerp(a, b, 0.5)).z, 45, 1e-6));
  CHECK(near(anim::angle_deg(a, b), 90, 1e-6));
  const DVec3 e{20, -35, 70};
  const DVec3 back = anim::euler_of(anim::quat_euler_deg(e));
  CHECK(near(back.x, e.x, 1e-6) && near(back.y, e.y, 1e-6) && near(back.z, e.z, 1e-6));
}

TEST_CASE("anim: 키를 찍고 ease·linear로 미리보고, 되돌리기 (327·328·329·491)") {
  Fx f;
  CHECK(f.fails("anim.time.set", "{\"id\":" + Fx::idj(f.body) + ",\"time\":0}"));  // 애니메이터 없음
  Json r = f.run("anim.setup", "{\"id\":" + Fx::idj(f.body) + "}");
  CHECK(r["joints"].as_num() == 4);
  CHECK(f.fails("anim.setup", "{\"id\":" + Fx::idj(f.body) + "}"));
  f.ed.set_selection({f.arm});
  f.run("anim.key.set", R"({"props":["rotation"],"time":0})");
  f.run("anim.pose.set", "{\"items\":[{\"node\":" + Fx::idj(f.arm) + ",\"rotation\":[0,0,90]}],\"key\":true}");
  // 자동 키가 꺼졌어도 key:true면 재생 헤드(0)에 찍힌다 → 1초로 옮겨 다시
  f.at(1);
  f.run("anim.pose.set", "{\"items\":[{\"node\":" + Fx::idj(f.arm) + ",\"rotation\":[0,0,90]}],\"key\":true}");
  f.at(0);
  CHECK(near(f.rot(f.arm).z, 90, 1e-6));  // 0초 키도 90으로 바뀌었다
  f.run("anim.key.set", "{\"nodes\":[" + Fx::idj(f.arm) + "],\"props\":[\"rotation\"],\"time\":0}");  // 0으로 되돌리려면 값부터
  f.run("anim.pose.set", "{\"items\":[{\"node\":" + Fx::idj(f.arm) + ",\"rotation\":[0,0,0]}],\"key\":true}");
  f.at(0.5);
  CHECK(near(f.rot(f.arm).z, 45, 1e-4));
  f.at(0.25);
  CHECK(near(f.rot(f.arm).z, 90 * 0.15625, 1e-3));  // ease
  // 0초 키를 linear로
  f.run("anim.key.set", "{\"nodes\":[" + Fx::idj(f.arm) + "],\"time\":0,\"interp\":\"linear\",\"value_from\":\"keep\"}");
  f.at(0.25);
  CHECK(near(f.rot(f.arm).z, 22.5, 1e-3));
  Json info = f.run("anim.info", "{\"id\":" + Fx::idj(f.body) + ",\"node\":" + Fx::idj(f.arm) + "}");
  CHECK(info["keys"].size() == 2);
  CHECK(info["keys"][0].str("interp") == "linear");
  CHECK(info["keys"][1].str("interp") == "ease");
  // 시각 옮기기는 기록에 남지 않는다: 되돌리면 보간 바꾸기가 풀린다
  f.ed.undo();
  f.at(0.25);
  CHECK(near(f.rot(f.arm).z, 90 * 0.15625, 1e-3));
  // 키 지우기
  Json rm = f.run("anim.key.remove", "{\"id\":" + Fx::idj(f.body) + ",\"nodes\":[" + Fx::idj(f.arm) + "],\"time\":1}");
  CHECK(rm["removed"].as_num() == 1);
  CHECK(f.fails("anim.key.remove", "{\"id\":" + Fx::idj(f.body) + ",\"nodes\":[" + Fx::idj(f.arm) + "],\"time\":1}"));
}

TEST_CASE("anim: 자동 키는 다른 명령으로 옮겨도 찍힌다 (328)") {
  Fx f;
  f.run("anim.setup", "{\"id\":" + Fx::idj(f.body) + "}");
  f.run("anim.set", "{\"id\":" + Fx::idj(f.body) + ",\"auto_key\":true}");
  f.at(1.5);
  f.set(f.fore, "position", 0, 2, 0);
  Json info = f.run("anim.info", "{\"id\":" + Fx::idj(f.body) + ",\"node\":" + Fx::idj(f.fore) + "}");
  CHECK(info["keys"].size() == 1);
  CHECK(info["keys"][0].str("prop") == "position");
  CHECK(near(info["keys"][0]["t"].as_num(), 1.5, 1e-6));
  CHECK(near(info["keys"][0]["v"][1].as_num(), 2, 1e-6));
  // 끄면 안 찍힌다
  f.run("anim.set", "{\"id\":" + Fx::idj(f.body) + ",\"auto_key\":false}");
  f.set(f.hand, "position", 0, 3, 0);
  info = f.run("anim.info", "{\"id\":" + Fx::idj(f.body) + ",\"node\":" + Fx::idj(f.hand) + "}");
  CHECK(info["keys"].size() == 0);
}

TEST_CASE("anim: 타임라인에 놓기 — 자석, 밀어내기, 층 합성, 떨어진 클립 사이 전환 (488·489·490)") {
  Fx f;
  const std::string id = Fx::idj(f.body);
  f.run("anim.setup", "{\"id\":" + id + "}");
  const int a = f.clip_z("올리기", f.arm, 90);
  const int b = f.clip_z("굽히기", f.fore, 60);
  const int c = f.clip_z("조금", f.arm, 30);
  f.run("anim.pose.set", "{\"items\":[{\"node\":" + Fx::idj(f.arm) + ",\"rotation\":[0,0,0]},{\"node\":" + Fx::idj(f.fore) +
                             ",\"rotation\":[0,0,10]}],\"key\":false}");
  CHECK(f.fails("anim.clip.place", "{\"id\":" + id + ",\"clip\":9}"));
  Json p = f.run("anim.clip.place", "{\"id\":" + id + ",\"clip\":" + std::to_string(a) + ",\"track\":0,\"start\":0}");
  CHECK(near(p["start"].as_num(), 0, 1e-9));
  // 끝 근처(1.1)에 놓으면 1.0에 붙는다
  p = f.run("anim.clip.place", "{\"id\":" + id + ",\"clip\":" + std::to_string(a) + ",\"track\":0,\"start\":1.1}");
  CHECK(near(p["start"].as_num(), 1.0, 1e-9));
  f.run("anim.clip.unplace", "{\"id\":" + id + ",\"track\":0,\"index\":1}");
  // 겹치게(0.5) 놓으면 뒤로 민다
  p = f.run("anim.clip.place", "{\"id\":" + id + ",\"clip\":" + std::to_string(a) + ",\"track\":0,\"start\":0.5}");
  CHECK(near(p["start"].as_num(), 1.0, 1e-9));
  f.run("anim.clip.unplace", "{\"id\":" + id + ",\"track\":0,\"index\":1}");
  // 다른 트랙: 쓰는 관절이 다르면 둘 다
  f.run("anim.clip.place", "{\"id\":" + id + ",\"clip\":" + std::to_string(b) + ",\"track\":1,\"start\":0}");
  f.run("anim.set", "{\"id\":" + id + ",\"view\":\"timeline\"}");
  f.at(1);
  CHECK(near(f.rot(f.arm).z, 90, 1e-3));
  CHECK(near(f.rot(f.fore).z, 60, 1e-3));
  // 둘 다 쓰는 관절은 평균
  f.run("anim.clip.place", "{\"id\":" + id + ",\"clip\":" + std::to_string(c) + ",\"track\":2,\"start\":0}");
  f.at(1);
  CHECK(near(f.rot(f.arm).z, 60, 1e-3));
  // override는 이긴다
  f.run("anim.layer.set", "{\"id\":" + id + ",\"track\":2,\"mode\":\"override\"}");
  f.at(1);
  CHECK(near(f.rot(f.arm).z, 30, 1e-3));
  f.run("anim.layer.set", "{\"id\":" + id + ",\"track\":2,\"mode\":\"mute\"}");
  f.at(1);
  CHECK(near(f.rot(f.arm).z, 90, 1e-3));
  // 떨어진 클립: 0..1 올리기, 2..3 올리기 → 1..2 사이는 90에서 0으로 완만하게
  f.run("anim.clip.place", "{\"id\":" + id + ",\"clip\":" + std::to_string(a) + ",\"track\":0,\"start\":2,\"snap\":0}");
  f.at(1.5);
  CHECK(near(f.rot(f.arm).z, 45, 1e-3));
  f.at(1.25);
  CHECK(near(f.rot(f.arm).z, 90 - 90 * 0.15625, 1e-3));
  // 옮기기: 트랙 0 두 번째를 트랙 3 시각 4로
  p = f.run("anim.clip.move", "{\"id\":" + id + ",\"track\":0,\"index\":1,\"start\":4,\"to_track\":3}");
  CHECK(p["track"].as_num() == 3);
  Json info = f.run("anim.info", "{\"id\":" + id + "}");
  CHECK(info["tracks"].size() == 4);
  CHECK(info["tracks"][0]["items"].size() == 1);
  CHECK(near(info["length"].as_num(), 5, 1e-9));
  // 클립을 지우면 놓인 것도 사라지고 번호가 당겨진다
  f.run("anim.clip.remove", "{\"id\":" + id + ",\"clip\":" + std::to_string(b) + "}");
  info = f.run("anim.info", "{\"id\":" + id + "}");
  CHECK(info["tracks"][1]["items"].size() == 0);
  CHECK(info["tracks"][2]["items"][0]["clip"].as_num() == c - 1);
}

TEST_CASE("anim: 두 뼈 IK로 손을 목표에 (486)") {
  Fx f;
  f.run("anim.setup", "{\"id\":" + Fx::idj(f.body) + "}");
  Json r = f.run("anim.pose.set", "{\"ik\":{\"node\":" + Fx::idj(f.hand) + ",\"target\":[1,2,0]},\"key\":false}");
  CHECK(r["nodes"].size() == 2);
  const DVec3 w = f.world(f.hand);
  CHECK(near(w.x, 1, 1e-3) && near(w.y, 2, 1e-3) && near(w.z, 0, 1e-3));
  // 닿지 않는 목표는 그쪽으로 쭉 편다
  f.run("anim.pose.set", "{\"ik\":{\"node\":" + Fx::idj(f.hand) + ",\"target\":[0,10,0]},\"key\":false}");
  const DVec3 w2 = f.world(f.hand);
  CHECK(near(w2.y, 3, 1e-2) && near(w2.x, 0, 1e-2));
  CHECK(f.fails("anim.pose.set", "{\"ik\":{\"node\":" + Fx::idj(f.arm) + ",\"target\":[0,0,0]}}"));  // 조부모가 뿌리 밖
}

namespace {

// 두 뼈(j0 원점, j1 위로 1)와 세 정점 메시: v2만 j1을 따른다
std::string skinned_gltf() {
  std::string bin;
  auto put = [&](const void* p, size_t n) { bin.append(static_cast<const char*>(p), n); };
  const float pos[9] = {0, 0, 0, 1, 0, 0, 0, 2, 0};
  const uint16_t joints[12] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0};
  const float weights[12] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
  const float ibm[32] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -1, 0, 1};
  put(pos, sizeof pos);          // 0..36
  put(joints, sizeof joints);    // 36..60
  put(weights, sizeof weights);  // 60..108
  put(ibm, sizeof ibm);          // 108..236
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

TEST_CASE("anim: glTF 뼈대 메시를 가져와 포즈대로 굽고, 내보낸 뒤 다시 읽는다 (486·487)") {
  Fx f;
  const fs::path dir = temp_dir("skin");
  {
    std::ofstream o(dir / "doll.gltf", std::ios::binary);
    o << skinned_gltf();
  }
  Json r = f.run("file.import", "{\"path\":\"" + (dir / "doll.gltf").generic_string() + "\"}");
  CHECK(r["skins"].as_num() == 1);
  CHECK(r["clips"].as_num() == 1);
  const NodeId top = NodeId(r["id"].as_num());
  const prism::editor::Scene& sc = f.ed.scene();
  CHECK(sc.get(top)->components["animator"].is_obj());
  const NodeId mesh_node = NodeId(r["nodes"][1].as_num());
  CHECK(sc.get(mesh_node)->components["skin"].is_obj());
  prism::editor::MeshData m;
  CHECK(anim::skinned_mesh(sc, mesh_node, &m));
  CHECK(near(m.positions[2][1], 2, 1e-5));  // 바인드 포즈 그대로
  // 1초: j1이 z로 90도 → v2(뼈 끝에서 1 위)가 왼쪽으로
  f.run("anim.time.set", "{\"id\":" + Fx::idj(top) + ",\"time\":1}");
  CHECK(anim::skinned_mesh(f.ed.scene(), mesh_node, &m));
  CHECK(near(m.positions[2][0], -1, 1e-4) && near(m.positions[2][1], 1, 1e-4));
  CHECK(near(m.positions[1][0], 1, 1e-5));  // j0만 따르는 정점은 그대로
  // 반쯤: linear 키라 45도
  f.run("anim.time.set", "{\"id\":" + Fx::idj(top) + ",\"time\":0.5}");
  const NodeId j1 = NodeId(r["nodes"][3].as_num());
  CHECK(near(prism::editor::node_trs(*f.ed.scene().get(j1)).rotation.z, 45, 1e-3));
  // ease 키를 하나 더 넣고 내보낸 뒤 다시 읽으면 같은 움직임
  f.run("anim.time.set", "{\"id\":" + Fx::idj(top) + ",\"time\":2}");
  f.run("anim.pose.set", "{\"items\":[{\"node\":" + Fx::idj(j1) + ",\"rotation\":[0,0,0]}],\"key\":true}");
  Json ex = f.run("anim.export", "{\"id\":" + Fx::idj(top) + ",\"path\":\"" + (dir / "out.glb").generic_string() + "\"}");
  CHECK(ex["skins"].as_num() == 1);
  CHECK(ex["clips"].as_num() == 1);
  CHECK(f.fails("anim.export", "{\"id\":" + Fx::idj(top) + ",\"path\":\"" + (dir / "out.obj").generic_string() + "\"}"));
  Json back = f.run("file.import", "{\"path\":\"" + (dir / "out.glb").generic_string() + "\",\"position\":[5,0,0]}");
  CHECK(back["skins"].as_num() == 1);
  const NodeId top2 = NodeId(back["id"].as_num());
  const NodeId j1b = NodeId(back["nodes"][3].as_num());
  for (double t : {0.5, 1.0, 1.5, 2.0}) {
    f.run("anim.time.set", "{\"id\":" + Fx::idj(top) + ",\"time\":" + std::to_string(t) + "}");
    f.run("anim.time.set", "{\"id\":" + Fx::idj(top2) + ",\"time\":" + std::to_string(t) + "}");
    const double za = prism::editor::node_trs(*f.ed.scene().get(j1)).rotation.z;
    const double zb = prism::editor::node_trs(*f.ed.scene().get(j1b)).rotation.z;
    CHECK(near(za, zb, 1e-2));
  }
  fs::remove_all(dir);
}

TEST_CASE("anim: 클립에 사건을 두고 지우고, 처음 재생할 클립을 고른다") {
  Fx f;
  const std::string id = "\"id\":" + Fx::idj(f.body);
  f.run("anim.setup", "{" + id + "}");
  for (int k = 0; k < 2; ++k) {
    f.at(k);
    f.run("anim.pose.set", "{\"items\":[{\"node\":" + Fx::idj(f.arm) + ",\"rotation\":[0,0," + std::to_string(k * 90) + "]}],\"key\":true}");
  }
  auto info = [&] { return f.run("anim.info", "{" + id + "}"); };
  CHECK_EQ(info()["clips"][0]["events"].size(), size_t(0));
  f.run("anim.event.set", "{" + id + R"(,"time":0.6,"name":"hit"})");
  f.run("anim.event.set", "{" + id + R"(,"time":0.2,"name":"step"})");
  f.run("anim.event.set", "{" + id + R"(,"time":0.2,"name":"step"})");  // 같은 것은 하나만
  Json ev = info()["clips"][0]["events"];
  CHECK_EQ(ev.size(), size_t(2));
  CHECK_EQ(ev[0].str("name"), std::string("step"));  // 시각 차례
  CHECK(f.fails("anim.event.set", "{" + id + R"(,"time":0.2})"));
  CHECK(f.fails("anim.event.set", "{" + id + R"(,"time":0.2,"name":"end"})"));
  CHECK(f.fails("anim.event.set", "{" + id + R"(,"time":3000,"name":"late"})"));
  CHECK(f.fails("anim.event.set", "{" + id + R"(,"time":0.4,"remove":true})"));
  f.run("anim.event.set", "{" + id + R"(,"time":0.2,"remove":true})");
  CHECK_EQ(info()["clips"][0]["events"].size(), size_t(1));
  f.run("edit.undo");
  CHECK_EQ(info()["clips"][0]["events"].size(), size_t(2));
  // 씬 파일을 거쳐도 남고, 이름을 바꾸면 따라간다
  const std::string name = info()["clips"][0].str("name");
  f.run("anim.set", "{" + id + ",\"autoplay\":\"" + name + "\"}");
  CHECK(f.fails("anim.set", "{" + id + R"(,"autoplay":"없는 이름"})"));
  f.run("anim.clip.set", "{" + id + R"(,"clip":0,"name":"달리기"})");
  CHECK_EQ(info().str("autoplay"), std::string("달리기"));
  const auto back = prism::editor::Scene::from_json(f.ed.scene().to_json());
  const auto a = anim::parse(back.get(f.body)->components["animator"]);
  CHECK_EQ(a.autoplay, std::string("달리기"));
  CHECK_EQ(a.clips[0].events.size(), size_t(2));
}

namespace {

// 삼각형 하나와 표정 둘: '웃음'은 sparse로 v2만 위로 1, '눈감기'는 v1을 옆으로 1. 처음 무게 0.25·0, 1초에 1·0.5
std::string face_gltf() {
  std::string bin;
  auto put = [&](const void* p, size_t n) { bin.append(static_cast<const char*>(p), n); };
  const float pos[9] = {0, 0, 0, 1, 0, 0, 0, 2, 0};
  const uint16_t at[2] = {2, 0};
  const float up[3] = {0, 1, 0};
  const float side[9] = {0, 0, 0, 1, 0, 0, 0, 0, 0};
  const float times[2] = {0, 1};
  const float amount[4] = {0, 0, 1, 0.5f};
  put(pos, sizeof pos);        // 0..36
  put(at, sizeof at);          // 36..40
  put(up, sizeof up);          // 40..52
  put(side, sizeof side);      // 52..88
  put(times, sizeof times);    // 88..96
  put(amount, sizeof amount);  // 96..112
  return R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],
    "nodes":[{"name":"사람","children":[1]},{"name":"얼굴","mesh":0}],
    "meshes":[{"weights":[0.25,0],"extras":{"targetNames":["웃음","눈감기"]},
               "primitives":[{"attributes":{"POSITION":0},"targets":[{"POSITION":1},{"POSITION":2}]}]}],
    "animations":[{"name":"말하기","samplers":[{"input":3,"output":4}],"channels":[{"sampler":0,"target":{"node":1,"path":"weights"}}]}],
    "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,2,0]},
                 {"componentType":5126,"count":3,"type":"VEC3","sparse":{"count":1,"indices":{"bufferView":1,"componentType":5123},"values":{"bufferView":2}}},
                 {"bufferView":3,"componentType":5126,"count":3,"type":"VEC3"},
                 {"bufferView":4,"componentType":5126,"count":2,"type":"SCALAR","min":[0],"max":[1]},
                 {"bufferView":5,"componentType":5126,"count":4,"type":"SCALAR"}],
    "bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":4},{"buffer":0,"byteOffset":40,"byteLength":12},
                   {"buffer":0,"byteOffset":52,"byteLength":36},{"buffer":0,"byteOffset":88,"byteLength":8},{"buffer":0,"byteOffset":96,"byteLength":16}],
    "buffers":[{"byteLength":112,"uri":"data:application/octet-stream;base64,)" + prism::editor::base64_encode(bin) + "\"}]}";
}

}  // namespace

TEST_CASE("표정: glTF에서 가져와 섞고, 키로 찍고, 되돌리고, 내보낸 뒤 다시 읽는다") {
  Fx f;
  const fs::path dir = temp_dir("face");
  {
    std::ofstream o(dir / "face.gltf", std::ios::binary);
    o << face_gltf();
  }
  Json r = f.run("file.import", "{\"path\":\"" + (dir / "face.gltf").generic_string() + "\"}");
  CHECK(r["clips"].as_num() == 1);
  const NodeId top = NodeId(r["id"].as_num()), face = NodeId(r["nodes"][1].as_num());
  const std::string id = "\"id\":" + Fx::idj(top);
  auto value = [&](NodeId of, size_t i) { return f.run("morph.info", "{\"id\":" + Fx::idj(of) + "}")["morphs"][i].num("value", -1); };
  auto time = [&](NodeId of, double t) { f.run("anim.time.set", "{\"id\":" + Fx::idj(of) + ",\"time\":" + std::to_string(t) + "}"); };
  prism::editor::MeshData m;
  auto shape = [&](NodeId of) {
    m = {};
    return anim::skinned_mesh(f.ed.scene(), of, &m) && m.positions.size() == 3;
  };
  const Json info = f.run("morph.info", "{" + id + "}");
  CHECK_EQ(info["morphs"].size(), size_t(2));
  CHECK(info["morphs"][0].str("name") == "웃음" && info["morphs"][1].str("name") == "눈감기");
  CHECK(info["morphs"][0].num("vertices", 0) == 1 && info["morphs"][1].num("vertices", 0) == 1);
  CHECK(near(value(top, 0), 0.25, 1e-6) && near(value(top, 1), 0, 1e-6));
  CHECK(shape(face));
  CHECK(near(m.positions[2][1], 2.25, 1e-5) && near(m.positions[1][0], 1, 1e-5));

  // 정하기와 되돌리기, 틀린 이름
  f.run("morph.set", "{" + id + R"(,"weights":{"눈감기":1}})");
  CHECK(shape(face));
  CHECK(near(m.positions[2][1], 2.25, 1e-5) && near(m.positions[1][0], 2, 1e-5));
  f.run("morph.set", "{" + id + R"(,"weights":{"눈감기":0.5},"reset":true})");
  CHECK(near(value(top, 0), 0, 1e-6) && near(value(top, 1), 0.5, 1e-6));
  f.run("edit.undo");
  f.run("edit.undo");
  CHECK(near(value(top, 0), 0.25, 1e-6) && near(value(top, 1), 0, 1e-6));
  CHECK(f.fails("morph.set", "{" + id + R"(,"weights":{"찡그림":1}})"));
  CHECK(f.fails("morph.info", "{\"id\":" + Fx::idj(f.body) + "}"));

  // 클립의 무게가 타임라인을 따라간다
  time(top, 0.5);
  CHECK(near(value(top, 0), 0.5, 1e-4) && near(value(top, 1), 0.25, 1e-4));
  CHECK(shape(face));
  CHECK(near(m.positions[2][1], 2.5, 1e-4) && near(m.positions[1][0], 1.25, 1e-4));

  // 2초에 키를 하나 더
  time(top, 2);
  f.run("morph.set", "{" + id + R"(,"weights":{"웃음":-1,"눈감기":0}})");
  CHECK_EQ(f.run("morph.key", "{" + id + R"(,"interp":"linear"})").num("keys", 0), 2.0);
  time(top, 1);
  CHECK(near(value(top, 0), 1, 1e-4));
  time(top, 1.5);
  CHECK(near(value(top, 0), 0, 1e-3) && near(value(top, 1), 0.25, 1e-3));

  // 씬 JSON과 메시 에셋 파일을 거쳐도 그대로
  const auto back = prism::editor::Scene::from_json(f.ed.scene().to_json());
  CHECK_EQ(back.get(top)->components["animator"].stringify(), f.ed.scene().get(top)->components["animator"].stringify());
  const prism::editor::MeshAsset* asset = prism::editor::mesh_store().resolve(f.ed.scene().get(face)->components["mesh"].str("asset"));
  prism::editor::MeshAsset copy;
  std::string why;
  CHECK(asset && prism::editor::decode_pmesh(prism::editor::encode_pmesh(*asset), &copy, &why));
  CHECK_EQ(copy.data.morphs.size(), size_t(2));
  if (asset && copy.data.morphs.size() == 2)
    for (size_t i = 0; i < 2; ++i) {
      CHECK(copy.data.morphs[i].name == asset->data.morphs[i].name && copy.data.morphs[i].verts == asset->data.morphs[i].verts);
      CHECK(copy.data.morphs[i].delta == asset->data.morphs[i].delta);
    }

  // 내보내고 다시 읽기
  f.run("anim.export", "{" + id + ",\"path\":\"" + (dir / "out.glb").generic_string() + "\"}");
  Json again = f.run("file.import", "{\"path\":\"" + (dir / "out.glb").generic_string() + "\"}");
  const NodeId top2 = NodeId(again["id"].as_num());
  CHECK_EQ(f.run("morph.info", "{\"id\":" + Fx::idj(top2) + "}")["morphs"].size(), size_t(2));
  for (double t : {0.0, 0.5, 1.0, 1.5, 2.0}) {
    time(top, t);
    time(top2, t);
    for (size_t i = 0; i < 2; ++i) {
      const double a = value(top, i), b = value(top2, i);
      if (!near(a, b, 1e-2)) std::printf("  %g초 표정 %zu: %g, 다시 읽은 것 %g\n", t, i, a, b);
      CHECK(near(a, b, 1e-2));
    }
  }
  fs::remove_all(dir);
}

TEST_CASE("표정: 잘못된 sparse 자리는 까닭을 알리고 읽지 않는다") {
  Fx f;
  const fs::path dir = temp_dir("badface");
  auto broken = [&](const char* from, const char* to) {
    std::string t = face_gltf();
    const size_t i = t.find(from);
    CHECK(i != std::string::npos);
    t.replace(i, std::strlen(from), to);
    {
      std::ofstream o(dir / "bad.gltf", std::ios::binary);
      o << t;
    }
    return f.fails("file.import", "{\"path\":\"" + (dir / "bad.gltf").generic_string() + "\"}");
  };
  CHECK(broken(R"("sparse":{"count":1)", R"("sparse":{"count":9)"));
  CHECK(broken(R"("indices":{"bufferView":1)", R"("indices":{"bufferView":77)"));
  CHECK(broken(R"("indices":{"bufferView":1,"componentType":5123)", R"("indices":{"bufferView":2,"byteOffset":4,"componentType":5125)"));  // 1.0f = 자리 1065353216
  CHECK(broken(R"("targets":[{"POSITION":1})", R"("targets":[{"POSITION":3})"));
  fs::remove_all(dir);
}
