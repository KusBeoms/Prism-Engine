// C3d 플레이 (410·411·412): 지금 자리에서 시작, 멈춤과 한 프레임씩, 몸체 떨어짐, 걷기 충돌, 멈춘 뒤 바뀐 값 남기기·버리기.
#include <cmath>
#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/game_abi.h"
#include "prism/kernel/kernel.hpp"

using prism::DVec3;
using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::NodeId;
using prism::editor::PlayInput;
using prism::editor::Scene;

namespace {

struct Fx {
  Kernel kernel;
  Editor ed{kernel};
  Fx() { run("city.new", R"({"from":"empty","size":200})"); }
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
  double bottom(NodeId id) { return prism::editor::node_world_bounds(ed.scene(), id).lo.y; }
  double x_of(NodeId id) { return prism::editor::node_world(ed.scene(), id).t.x; }
  void tick(double seconds, const PlayInput* in = nullptr) {
    for (int i = 0; i < int(seconds * 60.0 + 0.5); ++i) ed.play_tick(1.0 / 60.0, in);
  }
};

bool near(double a, double b, double eps = 0.02) { return std::abs(a - b) <= eps; }

// 스크립트 대신 게임 호스트 표를 바로 부르는 실행기: clone과 destroy는 이 표의 spawn과 destroy다
struct GameFx : Fx {
  const PrismGameHostV1* game = nullptr;
  PrismGameRunnerV1 runner{};
  GameFx() {
    runner.struct_size = sizeof runner;
    runner.user = this;
    runner.start = [](void* u, const PrismGameHostV1* h) -> int32_t {
      static_cast<GameFx*>(u)->game = h;
      return 1;
    };
    runner.fixed_update = runner.update = [](void*, double) {};
    runner.contacts = [](void*, const PrismGameContact*, uint32_t) {};
    runner.stop = [](void* u) { static_cast<GameFx*>(u)->game = nullptr; };
    kernel.services()[PRISM_GAME_RUNNER_SERVICE] = &runner;
  }
  void play() {
    run("play.start", R"({"mode":"game"})");
    ed.play_tick(1.0 / 60.0);
  }
  NodeId clone(NodeId id) { return NodeId(game->spawn(game->host, id, nullptr)); }
  void destroy(NodeId id) { game->destroy(game->host, id); }
};

// 부모와 자식이 서로를 가리키고 없는 노드를 가리키지 않는지
bool linked(const Scene& s) {
  size_t seen = 0;
  const auto list = [&](const std::vector<NodeId>& ids, NodeId parent) {
    for (NodeId id : ids) {
      const auto* n = s.get(id);
      if (!n || n->parent != parent) return false;
      ++seen;
    }
    return true;
  };
  if (!list(s.roots(), 0)) return false;
  for (const auto& [id, n] : s.nodes())
    if (!list(n.children, id)) return false;
  return seen == s.nodes().size();
}

}  // namespace

TEST_CASE("play: 멈춘 채 한 프레임씩 넘기면 몸체가 떨어져 바닥에 멈춘다 (410·412)") {
  Fx f;
  const NodeId floor = f.make(R"({"name":"바닥","shape":"box","position":[0,-0.5,0],"components":{"mesh":{"size":[20,1,20]}}})");
  const NodeId ball = f.make(R"({"name":"공","shape":"box","position":[0,5,0],"components":{"body":{"type":"dynamic"}}})");
  CHECK(floor && ball);
  const double y0 = f.bottom(ball);
  CHECK(f.fails("play.stop"));  // 플레이 중이 아님
  Json s = f.run("play.start", R"({"mode":"none","paused":true})");
  CHECK(s.flag("active", false));
  CHECK(s.flag("paused", false));
  CHECK(s.num("bodies", 0) == 1);
  CHECK(f.fails("play.start"));  // 이미 플레이 중
  f.tick(1.0);
  CHECK(f.bottom(ball) == y0);  // 멈춘 동안은 시간이 가지 않는다
  s = f.run("play.step");
  CHECK(s.num("frames", 0) == 1);
  CHECK(f.bottom(ball) < y0);
  s = f.run("play.step", R"({"frames":240})");
  CHECK(near(f.bottom(ball), 0.0));  // 바닥 윗면(0)에 선다
  CHECK(near(s.num("time", 0), 241.0 / 60.0, 0.001));
  // 다시 돌려도 바닥을 뚫지 않는다
  f.run("play.pause", R"({"on":false})");
  CHECK(!f.ed.play().paused);
  f.tick(0.5);
  CHECK(near(f.bottom(ball), 0.0));
  Json ch = f.run("play.changes");
  CHECK(ch.num("count", 0) == 1);
  CHECK(ch["changes"][0].num("id", 0) == double(ball));
  CHECK(ch["changes"][0].flag("by_play", false));
  CHECK(!ch["changes"][0].flag("by_edit", true));
  CHECK(ch["changes"][0]["fields"][0].as_str() == "transform");
  f.run("play.stop");
  CHECK(!f.ed.playing());
  CHECK(near(f.bottom(ball), y0, 1e-9));  // 기본은 버린다
}

TEST_CASE("play: 멈춘 뒤 바뀐 값을 모두·고른 것만 남기거나 버리고, 남긴 것은 되돌리기 한 번으로 풀린다 (411)") {
  Fx f;
  f.make(R"({"name":"바닥","shape":"box","position":[0,-0.5,0],"components":{"mesh":{"size":[20,1,20]}}})");
  const NodeId a = f.make(R"({"name":"A","shape":"box","position":[-2,4,0],"components":{"body":{"type":"dynamic"}}})");
  const NodeId b = f.make(R"({"name":"B","shape":"box","position":[2,4,0],"components":{"body":{"type":"dynamic"}}})");
  const double ya = f.bottom(a), yb = f.bottom(b);
  const size_t hist0 = f.ed.history().size(), pos0 = f.ed.history_pos();

  // 1) 버리기: 플레이 중 고친 이름·새 노드도 없어지고, 그 기록도 남지 않는다
  f.run("play.start", R"({"mode":"none"})");
  f.tick(3.0);
  f.run("scene.rename", "{\"id\":" + std::to_string(b) + ",\"name\":\"B2\"}");
  const NodeId extra = f.make(R"({"name":"플레이 중 만든 것","shape":"sphere","position":[5,0,5]})");
  CHECK(f.ed.scene().get(extra));
  Json ch = f.run("play.changes");
  CHECK(ch.num("count", 0) == 3);
  bool b_both = false, added = false;
  for (size_t i = 0; i < ch["changes"].size(); ++i) {
    const Json& c = ch["changes"][i];
    if (c.num("id", 0) == double(b)) b_both = c.flag("by_play", false) && c.flag("by_edit", false);
    if (c.num("id", 0) == double(extra)) added = c.str("kind") == "added";
  }
  CHECK(b_both);
  CHECK(added);
  Json r = f.run("play.stop", R"({"keep":"none"})");
  CHECK(r.num("kept", -1) == 0);
  CHECK(r.num("discarded", 0) == 3);
  CHECK(!f.ed.scene().get(extra));
  CHECK(f.ed.scene().get(b)->name == "B");
  CHECK(near(f.bottom(a), ya, 1e-9));
  CHECK(f.ed.history().size() == hist0);
  CHECK(f.ed.history_pos() == pos0);

  // 2) 고른 것만: A의 떨어진 자리만 남고, B는 처음 자리. 되돌리기 한 번에 A도 돌아간다
  f.run("play.start", R"({"mode":"none"})");
  f.tick(3.0);
  f.run("scene.rename", "{\"id\":" + std::to_string(b) + ",\"name\":\"B3\"}");
  CHECK(f.fails("play.stop", R"({"keep":"ids"})"));  // ids 없음
  r = f.run("play.stop", "{\"keep\":\"ids\",\"ids\":[" + std::to_string(a) + "]}");
  CHECK(r.num("kept", 0) == 1);
  CHECK(near(f.bottom(a), 0.0));
  CHECK(near(f.bottom(b), yb, 1e-9));
  CHECK(f.ed.scene().get(b)->name == "B");
  CHECK(f.ed.history().size() == hist0 + 1);
  CHECK(f.ed.history().back().label == "플레이에서 남긴 값");
  CHECK(f.ed.undo());
  CHECK(near(f.bottom(a), ya, 1e-9));
  CHECK(f.ed.redo());
  CHECK(near(f.bottom(a), 0.0));
  CHECK(f.ed.undo());

  // 3) 모두 남기기: 새 노드와 고친 이름까지, 되돌리기 한 번으로 모두 풀린다
  f.run("play.start", R"({"mode":"none"})");
  f.tick(3.0);
  f.run("scene.rename", "{\"id\":" + std::to_string(b) + ",\"name\":\"B4\"}");
  const NodeId kept_new = f.make(R"({"name":"남길 새 노드","shape":"box","position":[6,0,6]})");
  r = f.run("play.stop", R"({"keep":"all"})");
  CHECK(r.num("kept", 0) == 3);
  CHECK(f.ed.scene().get(kept_new));
  CHECK(f.ed.scene().get(b)->name == "B4");
  CHECK(near(f.bottom(b), 0.0));
  CHECK(f.ed.undo());
  CHECK(!f.ed.scene().get(kept_new));
  CHECK(f.ed.scene().get(b)->name == "B");
  CHECK(near(f.bottom(b), yb, 1e-9));
  CHECK(f.ed.redo());
  CHECK(f.ed.scene().get(kept_new));
  // 남긴 기록 뒤에 다시 고칠 수 있다 (씬이 깨지지 않음)
  CHECK(f.ed.scene().roots().size() == 4);
}

TEST_CASE("play: 걷기 플레이어는 땅에 서고, 벽에 막히고, 낮은 턱에 올라서고, 뛰고, 날기는 막힘이 없다 (410)") {
  Fx f;
  f.ed.view_eye = {0, 10, 0};
  f.make(R"({"name":"벽","shape":"box","position":[3,1.5,0],"components":{"mesh":{"size":[1,3,10]}}})");
  f.make(R"({"name":"턱","shape":"box","position":[0,0.15,-4],"components":{"mesh":{"size":[4,0.3,2]}}})");
  Json s = f.run("play.start");
  CHECK(s.str("mode") == "walk");
  CHECK(near(s["player"]["feet"][1].as_num(), 0.0));  // 카메라 아래 땅
  CHECK(near(s["player"]["eye"][1].as_num(), 1.7));
  PlayInput in;
  in.move = {1, 0, 0};
  f.tick(2.0, &in);
  const prism::editor::Player& p = f.ed.play().player;
  CHECK(p.feet.x <= 2.5 - 0.3 + 0.01);  // 벽 왼쪽 면(2.5)에서 반지름만큼
  CHECK(p.feet.x > 2.0);
  CHECK(p.on_ground);
  // 턱 (0.3 m) 위로 올라선다
  in.move = {-1, 0, 0};
  f.tick(0.6, &in);
  in.move = {0, 0, -1};
  f.tick(1.0, &in);  // z 0 → -4 (턱은 z -5..-3)
  CHECK(p.feet.z < -3.5);
  CHECK(near(p.feet.y, 0.3));
  // 뛰기
  in = PlayInput{};
  in.jump = true;
  f.tick(1.0 / 60.0, &in);
  in.jump = false;
  f.tick(0.2, &in);
  CHECK(p.feet.y > 0.8);
  f.tick(1.5, &in);
  CHECK(near(p.feet.y, 0.3));
  // 멈추면 입력이 있어도 서 있다
  f.run("play.pause");
  const double z = p.feet.z;
  in.move = {0, 0, 1};
  f.tick(0.5, &in);
  CHECK(p.feet.z == z);
  f.run("play.stop");
  // 날기: 카메라 자리에서, 위로 올라가고 벽을 지난다
  f.ed.view_eye = {0, 5, 0};
  s = f.run("play.start", R"({"mode":"fly"})");
  CHECK(near(s["player"]["eye"][1].as_num(), 5.0));
  in = PlayInput{};
  in.move = {1, 0, 0};
  in.up = 1;
  f.tick(1.0, &in);
  CHECK(f.ed.play().player.feet.x > 5.0);
  CHECK(f.ed.play().player.feet.y > 5.0);
  f.run("play.stop");
  // 점에서 시작
  s = f.run("play.start", R"({"from":"point","point":[-5,0,5]})");
  CHECK(near(s["player"]["feet"][0].as_num(), -5.0));
  CHECK(f.fails("play.start", R"({"from":"point"})") );
  f.run("play.stop");
  CHECK(f.fails("play.start", R"({"from":"point"})"));
  // 단축키
  CHECK(f.ed.command_for_key("Alt+P") == "play.start");
}

TEST_CASE("play: play.step의 input으로 AI도 플레이어를 걷게 하고 뛰게 한다") {
  Fx f;
  f.ed.view_eye = {0, 10, 0};
  Json s = f.run("play.start");
  CHECK(s.str("mode") == "walk");
  s = f.run("play.step", R"({"frames":60,"input":{"move":[1,0]}})");
  CHECK(near(s["player"]["feet"][0].as_num(), 4.0, 0.2));  // 걷기 4 m/s로 1초
  s = f.run("play.step", R"({"frames":60,"input":{"move":[0,0,-5],"run":true}})");  // 길이는 1로 줄인다
  CHECK(near(s["player"]["feet"][2].as_num(), -8.0, 0.3));
  s = f.run("play.step", R"({"frames":12,"input":{"jump":true}})");
  CHECK(s["player"]["feet"][1].as_num() > 0.3);
  s = f.run("play.step", R"({"frames":120,"input":{"jump":true}})");  // 뛰기는 첫 프레임에만
  CHECK(near(s["player"]["feet"][1].as_num(), 0.0));
  CHECK(f.fails("play.step", R"({"input":{"move":[1]}})"));
  f.run("play.stop");
}

TEST_CASE("play: 스크립트가 폴더 안에서 복사하고 지운 노드가 멈춘 뒤 씬 나무에 남지 않는다") {
  GameFx f;
  const NodeId folder = f.make(R"({"name":"선수들","shape":"empty"})");
  const std::string in = ",\"parent\":" + std::to_string(folder) + "}";
  const NodeId a = f.make(R"({"name":"본보기","shape":"box")" + in);
  const NodeId b = f.make(R"({"name":"공","shape":"sphere")" + in);
  const std::string before = f.ed.scene().to_json().stringify();
  const auto stopped = [&](const char* args) {
    f.run("play.stop", args);
    CHECK(linked(f.ed.scene()));
    return f.run("scene.tree", R"({"depth":64,"flags":true})");  // 에디터가 멈춘 뒤 바로 부른다
  };

  f.play();
  CHECK(f.clone(a) != 0);
  f.destroy(b);
  const Json tree = stopped("{}");
  CHECK(tree["nodes"][0]["children"].size() == 2);
  CHECK(f.ed.scene().get(folder)->children == (std::vector<NodeId>{a, b}));  // 지운 것도 제자리로
  CHECK(f.ed.scene().to_json()["nodes"] == Json::parse(before)["nodes"]);

  // 모두 남기면 복사한 것은 폴더 안에, 지운 것은 없는 채로. 되돌리면 처음으로
  f.play();
  const NodeId c = f.clone(a);
  f.destroy(b);
  stopped(R"({"keep":"all"})");
  CHECK(f.ed.scene().get(folder)->children == (std::vector<NodeId>{a, c}));
  f.run("edit.undo");
  CHECK(linked(f.ed.scene()));
  CHECK(f.ed.scene().to_json()["nodes"] == Json::parse(before)["nodes"]);

  // 고른 것의 값만 남길 때는 새 노드를 버린다
  f.play();
  const NodeId d = f.clone(a);
  f.run("scene.rename", "{\"id\":" + std::to_string(a) + ",\"name\":\"새 이름\"}");
  stopped(("{\"keep\":\"ids\",\"ids\":[" + std::to_string(a) + "," + std::to_string(d) + "]}").c_str());
  CHECK(f.ed.scene().get(a)->name == "새 이름");
  CHECK(f.ed.scene().get(folder)->children == (std::vector<NodeId>{a, b}));
}

TEST_CASE("play: 플레이 중 고친 것과 스크립트가 만든 것이 섞여도 멈추거나 되돌린 씬이 끊기지 않는다") {
  GameFx f;
  const NodeId folder = f.make(R"({"name":"선수들","shape":"empty"})");
  const std::string in = ",\"parent\":" + std::to_string(folder) + "}";
  const NodeId a = f.make(R"({"name":"본보기","shape":"box")" + in);
  const std::string before = f.ed.scene().to_json()["nodes"].stringify();

  // 스크립트가 만든 노드를 사람이 지운다: 멈출 때 그 기록을 되돌리며 되살아난 노드도 버린다
  f.play();
  const NodeId c = f.clone(a);
  f.run("scene.delete", "{\"ids\":[" + std::to_string(c) + "]}");
  CHECK(!f.ed.scene().get(c));
  f.run("play.stop");
  CHECK(linked(f.ed.scene()));
  CHECK(f.ed.scene().to_json()["nodes"].stringify() == before);

  // 사람이 만든 뒤 스크립트가 복사본을 지우고, 플레이 중에 되돌린다: 부모의 옛 자식 목록에는 지운 복사본이 있다
  f.play();
  const NodeId d = f.clone(a);
  f.make(R"({"name":"플레이 중","shape":"box")" + in);
  f.destroy(d);
  const NodeId e = f.clone(a);
  f.run("edit.undo");
  CHECK(linked(f.ed.scene()));
  CHECK(f.ed.scene().get(e) != nullptr);
  f.run("scene.tree");
  f.run("play.stop");
  CHECK(linked(f.ed.scene()));
  CHECK(f.ed.scene().to_json()["nodes"].stringify() == before);
}
