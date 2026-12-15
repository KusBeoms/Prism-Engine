// C1-8: 오토 레이아웃, 배열(줄·격자·둥글게·곡선·흩뿌리기)과 굽기, 축별 맞추기, 간격 똑같이, 거울 복사, 같은 자리 교체.
#include <cmath>
#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/kernel/kernel.hpp"

using prism::DVec3;
using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::NodeId;
namespace xf = prism::xf;

namespace {

bool near(double a, double b, double eps = 1e-4) { return std::abs(a - b) <= eps; }
bool near3(DVec3 a, DVec3 b, double eps = 1e-4) { return near(a.x, b.x, eps) && near(a.y, b.y, eps) && near(a.z, b.z, eps); }

struct Fx {
  Kernel kernel;
  Editor ed{kernel};
  Fx() {
    kernel.log().set_sink([](const prism::LogRecord&) {});
    std::string error;
    kernel.plugins().add_builtin(&error);
    kernel.plugins().start(&error);
  }
  Json run(const std::string& name, const std::string& args = "{}") {
    std::string error;
    Json r = ed.run(name, Json::parse(args), "editor", &error);
    last_error = error;
    return r;
  }
  NodeId make(const std::string& args) { return NodeId(run("scene.create", args)["id"].as_num()); }
  DVec3 local(NodeId id) { return prism::editor::node_trs(*ed.scene().get(id)).position; }
  DVec3 world(NodeId id) { return prism::editor::node_world(ed.scene(), id).t; }
  xf::Box box(NodeId id) { return prism::editor::node_world_bounds(ed.scene(), id); }
  const std::vector<NodeId>& kids(NodeId id) { return ed.scene().get(id)->children; }
  std::string last_error;
};

std::string ids(std::initializer_list<NodeId> list) {
  std::string s = "[";
  for (NodeId id : list) s += (s.size() > 1 ? "," : "") + std::to_string(id);
  return s + "]";
}
std::string n(NodeId id) { return std::to_string(id); }

}  // namespace

TEST_CASE("오토 레이아웃: 간격대로 늘어놓고, 넣고 빼면 다시 자리 잡고, 값을 바꾸면 따라오고, 한 번에 되돌린다") {
  Fx f;
  const NodeId a = f.make(R"({"shape":"box","position":[4,3,1]})");
  const NodeId b = f.make(R"({"shape":"box","position":[-2,0,7],"components":{"mesh":{"size":[2,2,2]}}})");
  const NodeId c = f.make(R"({"shape":"box","position":[9,1,-3]})");
  Json r = f.run("layout.make", "{\"ids\":" + ids({a, b, c}) + ",\"gap\":0.5}");
  CHECK(f.last_error.empty());
  const NodeId L = NodeId(r["id"].as_num());
  CHECK(f.kids(L).size() == 3);
  // 줄 방향 x: 0부터 상자 1, 틈 0.5, 상자 2, 틈 0.5, 상자 1. 높이는 바닥을 0에, 옆(z)은 가운데로
  CHECK(near3(f.local(a), {0.5, 0.5, 0}));
  CHECK(near3(f.local(b), {2.5, 1, 0}));
  CHECK(near3(f.local(c), {4.5, 0.5, 0}));
  // 하나 넣으면 끝에 붙는다
  const NodeId d = f.make(R"({"shape":"box","position":[50,50,50]})");
  f.run("scene.reparent", "{\"ids\":" + ids({d}) + ",\"parent\":" + n(L) + "}");
  CHECK(f.last_error.empty());
  CHECK(near3(f.local(d), {6, 0.5, 0}));
  // 하나 빼면 당겨진다
  f.run("scene.delete", "{\"ids\":" + ids({b}) + "}");
  CHECK(f.last_error.empty());
  CHECK(near3(f.local(c), {2, 0.5, 0}));
  CHECK(near3(f.local(d), {3.5, 0.5, 0}));
  // 간격 숫자를 바꾸면 따라온다. 되돌리기 한 번이면 값과 자리가 같이 돌아온다
  f.run("scene.set", "{\"ids\":" + ids({L}) + ",\"component\":\"layout\",\"key\":\"gap\",\"value\":2}");
  CHECK(near3(f.local(c), {3.5, 0.5, 0}) && near3(f.local(d), {6.5, 0.5, 0}));
  f.run("edit.undo");
  CHECK(near(f.ed.scene().get(L)->components["layout"].num("gap", 0), 0.5));
  CHECK(near3(f.local(c), {2, 0.5, 0}) && near3(f.local(d), {3.5, 0.5, 0}));
  // 가운데 맞춤, 세로 방향
  f.run("scene.set", "{\"ids\":" + ids({L}) + ",\"component\":\"layout\",\"value\":{\"direction\":\"y\",\"justify\":\"center\"}}");
  CHECK(near3(f.local(a), {0, -1.5, 0}) && near3(f.local(d), {0, 1.5, 0}));
  // 숨긴 것은 자리를 차지하지 않는다
  f.run("node.hide", "{\"ids\":" + ids({c}) + ",\"hidden\":true}");
  CHECK(near3(f.local(a), {0, -0.75, 0}) && near3(f.local(d), {0, 0.75, 0}));
  // 굽으면 규칙이 빠지고 자리는 그대로
  f.run("array.bake", "{\"ids\":" + ids({L}) + "}");
  CHECK(f.last_error.empty() && !f.ed.scene().get(L)->components["layout"].is_obj());
  f.run("scene.delete", "{\"ids\":" + ids({a}) + "}");
  CHECK(near3(f.local(d), {0, 0.75, 0}));
}

TEST_CASE("배열: 줄로 복제하고, 개수를 바꾸면 다시 만들고, 원본을 고치면 따라오고, 굽는다") {
  Fx f;
  const NodeId s = f.make(R"({"name":"기둥","shape":"box","position":[1,0.5,2]})");
  Json r = f.run("array.make", "{\"ids\":" + ids({s}) + ",\"count\":4,\"offset\":[3,0,0]}");
  CHECK(f.last_error.empty());
  const NodeId A = NodeId(r["id"].as_num());
  CHECK(f.kids(A).size() == 4);
  CHECK(near3(f.world(s), {1, 0.5, 2}));
  const NodeId last = f.kids(A)[3];
  CHECK(f.ed.scene().get(last)->components["array_item"].is_obj());
  CHECK(near3(f.world(last), {10, 0.5, 2}));
  CHECK(f.ed.scene().get(last)->name == "기둥 3");
  // 개수 2로
  f.run("scene.set", "{\"ids\":" + ids({A}) + ",\"component\":\"array\",\"key\":\"count\",\"value\":2}");
  CHECK(f.kids(A).size() == 2 && near3(f.world(f.kids(A)[1]), {4, 0.5, 2}));
  f.run("edit.undo");
  CHECK(f.kids(A).size() == 4);
  // 원본 크기를 바꾸면 복제본도
  f.run("scene.set", "{\"ids\":" + ids({s}) + ",\"component\":\"mesh\",\"key\":\"size\",\"value\":[1,3,1]}");
  CHECK(f.kids(A).size() == 4);
  CHECK(near(f.box(f.kids(A)[2]).size().y, 3));
  // 복제본을 손으로 옮긴 것은 다시 만들기 전까지 남는다
  const NodeId item = f.kids(A)[1];
  f.run("scene.set", "{\"ids\":" + ids({item}) + ",\"component\":\"transform\",\"key\":\"position\",\"value\":[3,5,0]}");
  CHECK(f.ed.scene().has(item) && near(f.local(item).y, 5));
  f.run("array.apply", "{\"ids\":" + ids({A}) + "}");
  CHECK(!f.ed.scene().has(item) && f.kids(A).size() == 4);
  // 격자
  f.run("scene.set", "{\"ids\":" + ids({A}) + ",\"component\":\"array\",\"value\":{\"mode\":\"grid\",\"counts\":[2,1,3],\"spacing\":[2,2,4]}}");
  CHECK(f.kids(A).size() == 6);
  CHECK(near3(f.world(f.kids(A).back()), {3, 0.5, 10}));
  // 굽기
  f.run("array.bake", "{\"ids\":" + ids({f.kids(A)[2]}) + "}");
  CHECK(f.last_error.empty() && !f.ed.scene().get(A)->components["array"].is_obj());
  for (NodeId k : f.kids(A)) CHECK(!f.ed.scene().get(k)->components["array_item"].is_obj());
  f.run("scene.set", "{\"ids\":" + ids({s}) + ",\"component\":\"mesh\",\"key\":\"size\",\"value\":[1,1,1]}");
  CHECK(f.kids(A).size() == 6 && near(f.box(f.kids(A)[2]).size().y, 3));
}

TEST_CASE("배열: 둥글게, 곡선 따라 방향 돌리기, 흩뿌리기는 씨앗이 같으면 같은 자리") {
  Fx f;
  const NodeId s = f.make(R"({"shape":"box","position":[0,0,0]})");
  const NodeId A = NodeId(f.run("array.make", "{\"ids\":" + ids({s}) + ",\"mode\":\"radial\",\"count\":4}")["id"].as_num());
  CHECK(f.last_error.empty());
  f.run("scene.set", "{\"ids\":" + ids({s}) + ",\"component\":\"transform\",\"key\":\"position\",\"value\":[5,0,0]}");
  CHECK(f.kids(A).size() == 4);
  const DVec3 c = f.world(A);
  CHECK(near3(f.world(f.kids(A)[1]) - c, {0, 0, -5}));
  CHECK(near3(f.world(f.kids(A)[2]) - c, {-5, 0, 0}));
  // 곡선 따라
  const NodeId curve = f.make(R"({"shape":"curve","position":[0,0,0]})");
  f.run("scene.set", "{\"ids\":" + ids({curve}) + ",\"component\":\"curve\",\"key\":\"smooth\",\"value\":false}");
  const NodeId s2 = f.make(R"({"shape":"box","position":[20,0,0]})");
  const NodeId P = NodeId(f.run("array.make", "{\"ids\":" + ids({s2}) + ",\"mode\":\"path\",\"count\":3,\"curve\":" + n(curve) + "}")["id"].as_num());
  CHECK(f.last_error.empty());
  CHECK(f.kids(P).size() == 4);
  CHECK(near3(f.world(f.kids(P)[1]), {0, 0, 0}));
  const double half = (5 + std::sqrt(50.0)) / 2 - 5;
  CHECK(near3(f.world(f.kids(P)[2]), {5 + half / std::sqrt(2.0), 0, half / std::sqrt(2.0)}));
  CHECK(near3(f.world(f.kids(P)[3]), {10, 0, 5}));
  const xf::Affine w3 = prism::editor::node_world(f.ed.scene(), f.kids(P)[3]);
  CHECK(near3(xf::normalize(w3.l.col(0)), {std::sqrt(0.5), 0, std::sqrt(0.5)}));
  // 곡선 점을 옮기면 따라온다
  f.run("scene.set", "{\"ids\":" + ids({curve}) + ",\"component\":\"curve\",\"key\":\"points\",\"value\":[[0,0,0],[0,0,10]]}");
  CHECK(f.kids(P).size() == 4 && near3(f.world(f.kids(P)[2]), {0, 0, 5}));
  // 곡선 노드를 옮겨도
  f.run("scene.set", "{\"ids\":" + ids({curve}) + ",\"component\":\"transform\",\"key\":\"position\",\"value\":[1,2,3]}");
  CHECK(near3(f.world(f.kids(P)[3]), {1, 2, 13}));
  // 곡선은 선 가까이를 누르면 골라진다
  const auto hit = prism::editor::pick(f.ed.scene(), xf::Ray{{1.1, 10, 8}, {0, -1, 0}},
                                       [](const prism::editor::Node& nd) { return nd.components["curve"].is_obj(); });
  CHECK(hit.id == curve);
  const auto miss = prism::editor::pick(f.ed.scene(), xf::Ray{{3, 10, 8}, {0, -1, 0}},
                                        [](const prism::editor::Node& nd) { return nd.components["curve"].is_obj(); });
  CHECK(miss.id == 0);
  // 흩뿌리기
  const NodeId s3 = f.make(R"({"shape":"sphere","position":[0,0,-30]})");
  const NodeId S = NodeId(f.run("array.make", "{\"ids\":" + ids({s3}) + ",\"mode\":\"scatter\",\"count\":12,\"seed\":7,\"area\":[8,0,6]}")["id"].as_num());
  CHECK(f.last_error.empty() && f.kids(S).size() == 13);
  std::vector<DVec3> before;
  for (size_t i = 1; i < f.kids(S).size(); ++i) {
    const DVec3 p = f.local(f.kids(S)[i]);
    CHECK(std::abs(p.x) <= 4 && std::abs(p.z) <= 3 && near(p.y, 0));
    before.push_back(p);
  }
  f.run("array.apply", "{\"ids\":" + ids({S}) + "}");
  for (size_t i = 1; i < f.kids(S).size(); ++i) CHECK(near3(f.local(f.kids(S)[i]), before[i - 1]));
  // 밀도: 48㎡ × 0.5 = 24개
  f.run("scene.set", "{\"ids\":" + ids({S}) + ",\"component\":\"array\",\"key\":\"density\",\"value\":0.5}");
  CHECK(f.kids(S).size() == 25);
}

TEST_CASE("축별 맞추기와 간격 똑같이") {
  Fx f;
  const NodeId a = f.make(R"({"shape":"box","position":[0,0,0]})");
  const NodeId b = f.make(R"({"shape":"box","position":[1.5,2,0],"components":{"mesh":{"size":[1,3,1]}}})");
  const NodeId c = f.make(R"({"shape":"box","position":[10,-1,0]})");
  f.run("align.nodes", "{\"ids\":" + ids({a, b, c}) + ",\"axis\":\"y\",\"to\":\"min\"}");
  CHECK(f.last_error.empty());
  CHECK(near(f.box(a).lo.y, -1.5) && near(f.box(b).lo.y, -1.5) && near(f.box(c).lo.y, -1.5));
  f.run("align.nodes", "{\"ids\":" + ids({c, a}) + ",\"axis\":\"y\",\"to\":\"max\",\"relative\":\"first\"}");
  CHECK(near(f.box(a).hi.y, -0.5));
  f.run("align.distribute", "{\"ids\":" + ids({c, a, b}) + ",\"axis\":\"x\"}");
  CHECK(f.last_error.empty());
  // 양 끝(a·c)은 그대로, 사이 틈이 같다: (11 - 3) / 2 = 4
  CHECK(near(f.box(a).lo.x, -0.5) && near(f.box(c).hi.x, 10.5));
  CHECK(near(f.box(b).lo.x, 4.5));
  f.run("align.distribute", "{\"ids\":" + ids({a, b, c}) + ",\"axis\":\"x\",\"gap\":1}");
  CHECK(near(f.box(b).lo.x, 1.5) && near(f.box(c).lo.x, 3.5));
  f.run("align.distribute", "{\"ids\":" + ids({a, b}) + ",\"axis\":\"x\"}");
  CHECK(!f.last_error.empty());
}

TEST_CASE("거울 복사: 아래 노드까지 뒤집힌 자리, 메시는 뒤집힌 에셋, 원본은 그대로") {
  Fx f;
  const NodeId p = f.make(R"({"shape":"empty","position":[2,0,1],"components":{"transform":{"rotation":[0,30,0]}}})");
  const NodeId k = f.make(R"({"shape":"stairs","parent":)" + n(p) + R"(,"position":[1,0,0]})");
  const DVec3 kw = f.world(k);
  const xf::Box kb = f.box(k);
  Json r = f.run("transform.mirror", "{\"ids\":" + ids({p}) + ",\"axis\":\"x\",\"pivot\":\"origin\"}");
  CHECK(f.last_error.empty() && r["ids"].size() == 1);
  const NodeId p2 = NodeId(r["ids"][0].as_num());
  CHECK(p2 != p && f.kids(p2).size() == 1);
  const NodeId k2 = f.kids(p2)[0];
  CHECK(near3(f.world(k2), {-kw.x, kw.y, kw.z}));
  const xf::Box kb2 = f.box(k2);
  CHECK(near(kb2.lo.x, -kb.hi.x) && near(kb2.hi.x, -kb.lo.x) && near(kb2.lo.z, kb.lo.z) && near(kb2.hi.z, kb.hi.z));
  CHECK(f.ed.scene().get(k2)->components["mesh"].str("asset").size() == 32);
  CHECK(near3(f.world(k), kw) && f.ed.scene().get(k)->components["mesh"].str("asset").empty());
  f.run("edit.undo");
  CHECK(!f.ed.scene().has(p2));
  // 복사 없이 제자리에서 (고른 것 가운데 기준이면 상자 자리는 그대로)
  const NodeId box = f.make(R"({"shape":"box","position":[3,0,0]})");
  f.run("transform.mirror", "{\"ids\":" + ids({box}) + ",\"axis\":\"z\",\"copy\":false}");
  CHECK(f.last_error.empty() && near3(f.world(box), {3, 0, 0}));
}

TEST_CASE("같은 자리 교체: 다른 노드로, 도형으로") {
  Fx f;
  const NodeId a = f.make(R"({"shape":"box","position":[1,0,0],"components":{"transform":{"rotation":[0,90,0],"scale":[2,2,2]}}})");
  const NodeId b = f.make(R"({"shape":"box","position":[5,0,0]})");
  const NodeId tree = f.make(R"({"name":"나무","shape":"cylinder","position":[0,0,-20]})");
  f.make(R"({"name":"잎","shape":"sphere","parent":)" + n(tree) + R"(,"position":[0,1,0]})");
  Json r = f.run("scene.replace", "{\"ids\":" + ids({a, b}) + ",\"with_node\":" + n(tree) + "}");
  CHECK(f.last_error.empty() && r["ids"].size() == 2);
  CHECK(!f.ed.scene().has(a) && !f.ed.scene().has(b) && f.ed.scene().has(tree));
  const NodeId t1 = NodeId(r["ids"][0].as_num());
  CHECK(f.ed.scene().get(t1)->name == "나무" && f.kids(t1).size() == 1);
  CHECK(near3(f.world(t1), {1, 0, 0}));
  CHECK(near(prism::editor::node_trs(*f.ed.scene().get(t1)).scale.x, 2));
  f.run("scene.replace", "{\"ids\":" + ids({NodeId(r["ids"][1].as_num())}) + ",\"with_shape\":\"cone\"}");
  CHECK(f.last_error.empty() && f.ed.scene().get(NodeId(r["ids"][1].as_num()))->components["mesh"].str("shape") == "cone");
  f.run("scene.replace", "{\"ids\":" + ids({t1}) + "}");
  CHECK(!f.last_error.empty());
}
