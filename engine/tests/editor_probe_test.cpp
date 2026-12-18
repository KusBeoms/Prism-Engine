// C4c 프로브 GI (186): probe_volume 노드를 만들고, 값은 scene.set으로 바꾸고, probe.info·render.info가 쓰는 볼륨과
// 격자를 알린다. probe.bake는 다시 굽기 요청 수를 올린다 (실제 굽기는 그리기가 한다: material_check).
#include <cmath>
#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/probe_volumes.hpp"
#include "prism/kernel/kernel.hpp"

using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::NodeId;

namespace {

bool near(double a, double b, double eps = 1e-6) { return std::abs(a - b) <= eps; }

struct Fx {
  Kernel kernel;
  Editor ed{kernel};
  std::string last_error;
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
};

}  // namespace

TEST_CASE("프로브 볼륨 (186): 만들기·값 바꾸기·정보·다시 굽기") {
  Fx f;
  Json none = f.run("probe.info");
  CHECK(f.last_error.empty());
  CHECK(none.num("volumes", -1) == 0);
  CHECK(!none["active"].is_obj());

  const NodeId v = NodeId(f.run("scene.create", R"({"shape":"probe_volume","position":[1,2,3]})")["id"].as_num());
  CHECK(v != 0);
  CHECK(f.last_error.empty());
  CHECK(f.ed.scene().get(v)->name == "프로브 볼륨");
  auto pv = prism::editor::active_probe_volume(f.ed.scene());
  CHECK(pv.has_value());
  CHECK((pv && pv->counts[0] == 8 && pv->counts[1] == 3 && pv->counts[2] == 8));

  f.run("scene.set", "{\"ids\":[" + std::to_string(v) +
                         "],\"component\":\"probe_volume\",\"value\":{\"size\":[4,2,6],\"counts\":[3,2,4]}}");
  CHECK(f.last_error.empty());
  Json info = f.run("probe.info");
  CHECK(info.num("volumes", -1) == 1);
  const Json& act = info["active"];
  CHECK(act.is_obj());
  CHECK(act.num("id", -1) == double(v));
  CHECK(act.num("probes", -1) == 24);
  CHECK(act["counts"].is_arr());
  CHECK(act["counts"].size() == 3);
  // 격자: 상자 모서리 [-1,1,0]에서 시작, 간격 4/2, 2/1, 6/3
  CHECK(near(act["origin"][0].as_num(), -1));
  CHECK(near(act["origin"][1].as_num(), 1));
  CHECK(near(act["origin"][2].as_num(), 0));
  CHECK(near(act["spacing"][0].as_num(), 2));
  CHECK(near(act["spacing"][1].as_num(), 2));
  CHECK(near(act["spacing"][2].as_num(), 2));

  // 범위를 벗어난 수는 스키마가 막는다
  f.run("scene.set", "{\"ids\":[" + std::to_string(v) +
                         "],\"component\":\"probe_volume\",\"value\":{\"counts\":[1,2,2]}}");
  CHECK(!f.last_error.empty());

  // 다시 굽기: 요청 수가 오른다
  const double req = info.num("request", -1);
  Json baked = f.run("probe.bake");
  CHECK(f.last_error.empty());
  CHECK(f.run("probe.info").num("request", -1) == req + 1);
  (void)baked;

  // render.info에도 같은 볼륨
  Json ri = f.run("render.info");
  CHECK(ri["probes"]["active"].is_obj());

  // 끄면 쓰는 볼륨이 없다
  f.run("scene.set", "{\"ids\":[" + std::to_string(v) + "],\"component\":\"probe_volume\",\"key\":\"enabled\",\"value\":false}");
  CHECK(!f.run("probe.info")["active"].is_obj());
}
