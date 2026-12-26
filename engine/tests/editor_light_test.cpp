// C3a 광원 (177~185): 광원은 보통 노드처럼 옮기고·복제하고·묶이고, light.list·light.unit·light.aim 명령,
// 스키마 검사, 노드에서 셰이더 광원 만들기(색온도, 단위, 꺼진 것·숨긴 것 빼기), 도시 가로등 한꺼번에 켜기.
#include <cmath>
#include <string>

#include "check.hpp"
#include "prism/city/city_model.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/lights.hpp"
#include "prism/kernel/kernel.hpp"

using prism::DVec3;
using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::NodeId;
namespace gfx = prism::gfx;
namespace xf = prism::xf;

namespace {

bool near(double a, double b, double eps = 1e-6) { return std::abs(a - b) <= eps * std::max(1.0, std::abs(b)); }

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
  NodeId light(const std::string& light, DVec3 p) {
    char buf[512];
    std::snprintf(buf, sizeof buf, R"({"shape":"light","position":[%g,%g,%g],"components":{"light":%s}})", p.x, p.y, p.z,
                  light.c_str());
    return NodeId(run("scene.create", buf)["id"].as_num());
  }
  const Json& comp(NodeId id) { return ed.scene().get(id)->components["light"]; }
  Json find(NodeId id) {
    const Json all = run("light.list");
    for (const Json& l : all["lights"].arr())
      if (NodeId(l.num("id", 0)) == id) return l;
    return Json();
  }
};

DVec3 v3(const Json& j) { return {j[0].as_num(), j[1].as_num(), j[2].as_num()}; }

}  // namespace

TEST_CASE("광원: 보통 노드처럼 옮기고 복제하고 묶어도 빛이 따라간다") {
  Fx f;
  const NodeId a = f.light(R"({"type":"spot","intensity":1200})", {1, 4, 2});
  CHECK(a != 0);
  Json l = f.find(a);
  CHECK(l.str("type") == "spot");
  CHECK(near(v3(l["position"]).y, 4));
  // 새 광원은 아래를 비춘다
  CHECK(near(v3(l["direction"]).y, -1, 1e-9));
  // 옮기기
  CHECK(!f.run("transform.set", "{\"items\":[{\"id\":" + std::to_string(a) + ",\"position\":[5,6,7]}]}").is_null());
  CHECK(near(v3(f.find(a)["position"]).x, 5));
  // 복제: 광원도 같이
  const Json d = f.run("scene.duplicate", "{\"ids\":[" + std::to_string(a) + "],\"offset\":[2,0,0]}");
  CHECK(f.run("light.list")["lights"].size() == 2);
  // 묶기: 그룹을 옮기면 광원 월드 자리도
  CHECK(!f.run("scene.group", "{\"ids\":[" + std::to_string(a) + "]}").is_null());
  const NodeId g = f.ed.scene().get(a)->parent;
  CHECK(g != 0);
  CHECK(!f.run("transform.set", "{\"items\":[{\"id\":" + std::to_string(g) + ",\"position\":[0,10,0]}]}").is_null());
  const auto sl = prism::editor::node_light(f.ed.scene(), a);
  CHECK(sl.has_value());
  CHECK(std::abs(sl->position[1] - 6) > 1e-3);  // 그룹을 따라 옮겨졌다
  (void)d;
}

TEST_CASE("광원: 스키마가 틀린 값을 막고, 꺼진 광원·숨긴 노드는 셰이딩에서 빠진다") {
  Fx f;
  const NodeId a = f.light(R"({"type":"point"})", {0, 2, 0});
  const std::string ids = "{\"ids\":[" + std::to_string(a) + "],\"component\":\"light\",";
  CHECK(f.run("scene.set", ids + "\"key\":\"type\",\"value\":\"laser\"}").is_null());
  CHECK(f.run("scene.set", ids + "\"key\":\"cone_deg\",\"value\":200}").is_null());
  CHECK(f.run("scene.set", ids + "\"key\":\"intensity\",\"value\":-1}").is_null());
  CHECK(f.run("scene.set", ids + "\"key\":\"shadow_resolution\",\"value\":777}").is_null());
  CHECK(!f.run("scene.set", ids + "\"key\":\"shadow_resolution\",\"value\":2048}").is_null());
  CHECK(prism::editor::scene_lights(f.ed.scene()).size() == 1);
  CHECK(!f.run("scene.set", ids + "\"key\":\"enabled\",\"value\":false}").is_null());
  CHECK(prism::editor::scene_lights(f.ed.scene()).empty());
  CHECK(f.ed.undo());
  CHECK(prism::editor::scene_lights(f.ed.scene()).size() == 1);
  CHECK(prism::editor::scene_lights(f.ed.scene(), {}, [&](NodeId id) { return id != a; }).empty());
}

TEST_CASE("광원: 색온도는 색을 바꾸고, 세기는 단위에 맞게 칸델라가 된다") {
  Fx f;
  const NodeId warm = f.light(R"({"type":"point","color":[1,1,1],"use_temperature":true,"temperature":2700,"intensity":800})", {0, 2, 0});
  const NodeId sun = f.light(R"({"type":"directional","unit":"lux","intensity":3})", {0, 50, 0});
  const auto w = prism::editor::node_light(f.ed.scene(), warm);
  CHECK(w.has_value());
  CHECK(w->color[0] > w->color[2] * 1.5);       // 따뜻한 색: 빨강이 파랑보다 훨씬
  CHECK(near(w->candela, 800 / (4 * 3.14159265358979), 1e-9));  // 점광원 lm/4π
  const auto s = prism::editor::node_light(f.ed.scene(), sun);
  CHECK(s.has_value());
  CHECK(near(s->candela, 3));  // 방향광은 lux 그대로
}

TEST_CASE("light.unit: 밝기를 그대로 두고 숫자만 바꾸며, 되돌리기 된다") {
  Fx f;
  const NodeId a = f.light(R"({"type":"spot","intensity":1000,"unit":"lm"})", {0, 3, 0});
  const double cd0 = f.find(a).num("candela", 0);
  const std::string arg = "{\"ids\":[" + std::to_string(a) + "],\"unit\":\"cd\"}";
  CHECK(!f.run("light.unit", arg).is_null());
  CHECK(f.comp(a).str("unit") == "cd");
  CHECK(near(f.comp(a).num("intensity", 0), cd0, 1e-4));
  CHECK(near(f.find(a).num("candela", 0), cd0, 1e-4));
  // lux: 1 m에서의 밝기 = 칸델라
  CHECK(!f.run("light.unit", "{\"ids\":[" + std::to_string(a) + "],\"unit\":\"lux\"}").is_null());
  CHECK(near(f.comp(a).num("intensity", 0), cd0, 1e-4));
  CHECK(!f.run("light.unit", "{\"ids\":[" + std::to_string(a) + "],\"unit\":\"lm\"}").is_null());
  CHECK(near(f.comp(a).num("intensity", 0), 1000, 1e-5));
  // keep:false면 숫자는 그대로
  CHECK(!f.run("light.unit", "{\"ids\":[" + std::to_string(a) + "],\"unit\":\"cd\",\"keep\":false}").is_null());
  CHECK(near(f.comp(a).num("intensity", 0), 1000));
  CHECK(f.ed.undo());
  CHECK(f.comp(a).str("unit") == "lm");
  // 광원이 아닌 노드만이면 실패
  const NodeId box = NodeId(f.run("scene.create", R"({"shape":"box"})")["id"].as_num());
  CHECK(f.run("light.unit", "{\"ids\":[" + std::to_string(box) + "],\"unit\":\"cd\"}").is_null());
}

TEST_CASE("light.aim: 점이나 방향을 비추게 돌리고, 돌린 부모 아래에서도 맞다") {
  Fx f;
  const NodeId a = f.light(R"({"type":"spot"})", {0, 5, 0});
  CHECK(!f.run("light.aim", "{\"ids\":[" + std::to_string(a) + "],\"target\":[5,0,0]}").is_null());
  DVec3 d = v3(f.find(a)["direction"]);
  const DVec3 want = xf::normalize(DVec3{5, -5, 0});
  CHECK(xf::dot(d, want) > 0.9999);
  CHECK(!f.run("light.aim", "{\"ids\":[" + std::to_string(a) + "],\"direction\":[0,0,-1]}").is_null());
  d = v3(f.find(a)["direction"]);
  CHECK(xf::dot(d, DVec3{0, 0, -1}) > 0.9999);
  // 돌린 부모
  CHECK(!f.run("scene.group", "{\"ids\":[" + std::to_string(a) + "]}").is_null());
  const NodeId g = f.ed.scene().get(a)->parent;
  CHECK(!f.run("transform.set", "{\"items\":[{\"id\":" + std::to_string(g) + ",\"rotation\":[0,40,25]}]}").is_null());
  CHECK(!f.run("light.aim", "{\"ids\":[" + std::to_string(a) + "],\"direction\":[1,-1,1]}").is_null());
  d = v3(f.find(a)["direction"]);
  CHECK(xf::dot(d, xf::normalize(DVec3{1, -1, 1})) > 0.9999);
  // 같은 자리는 틀림
  const DVec3 p = v3(f.find(a)["position"]);
  char buf[160];
  std::snprintf(buf, sizeof buf, "{\"ids\":[%u],\"target\":[%.9f,%.9f,%.9f]}", unsigned(a), p.x, p.y, p.z);
  CHECK(f.run("light.aim", buf).is_null());
  CHECK(f.run("light.aim", "{\"ids\":[" + std::to_string(a) + "]}").is_null());
}

TEST_CASE("도시 가로등: 등마다 아래로 비추는 스포트, render.settings로 한꺼번에 켜고 밝기·색온도") {
  Fx f;
  f.run("city.new", R"({"from":"sample"})");
  CHECK(!f.run("city.props.along", R"({"kind":"lamp","roadClass":"local","spacing":20})").is_null());
  const auto lamps = prism::editor::street_lamps(f.ed.city_model());
  CHECK(lamps.size() > 3);
  Json st = f.run("light.list")["street"];
  CHECK(int(st.num("lamps", 0)) == int(lamps.size()));
  CHECK(!st.flag("on", true));
  CHECK(prism::editor::street_lights(lamps, f.ed.render_settings()).empty());
  CHECK(!f.run("render.settings", R"({"street_lights":true,"street_light_lm":9000,"street_light_kelvin":3000})").is_null());
  st = f.run("light.list")["street"];
  CHECK(st.flag("on", false));
  CHECK(near(st.num("lumens", 0), 9000));
  const auto sl = prism::editor::street_lights(lamps, f.ed.render_settings(), {100, 0, 0});
  CHECK(sl.size() == lamps.size());
  CHECK(sl[0].type == gfx::LightType::Spot);
  CHECK(sl[0].street);
  CHECK(near(sl[0].forward[1], -1));
  CHECK(near(sl[0].position[0], lamps[0].x + 100));
  CHECK(sl[0].color[0] > sl[0].color[2]);  // 3000 K는 따뜻하다
  CHECK(near(sl[0].candela, 9000 / (4 * 3.14159265358979), 1e-9));
  // 틀린 값은 막는다
  CHECK(f.run("render.settings", R"({"street_light_lm":-5})").is_null());
  // 되돌리면 꺼진다
  CHECK(f.ed.undo());
  CHECK(!f.ed.render_settings().street_lights);
  // render.info에 셰이딩한 광원 수 칸이 있다
  const Json info = f.run("render.info");
  CHECK(info.has("lights"));
  CHECK(info.has("lights_total"));
}

TEST_CASE("해와 달 (184): 해를 지평선 아래로 끌면 달빛·밤, render.info가 알리고 되돌리기 된다") {
  Fx f;
  Json info = f.run("render.info");
  CHECK(info["sky"].str("direct") == "sun");
  CHECK(info["sky"].str("phase") == "day");
  f.run("render.settings", R"({"sun_elevation":-30,"sun_azimuth":120})");
  CHECK(f.last_error.empty());
  info = f.run("render.info");
  CHECK(info["sky"].str("direct") == "moon");
  CHECK(info["sky"].str("phase") == "night");
  CHECK(info["sky"]["direction"].arr().size() == 3);
  CHECK(info["sky"]["direction"].arr()[1].as_num() > 0.4);  // 달은 하늘 위
  // 해 높이는 −90..90만 받는다 (스키마)
  f.run("render.settings", R"({"sun_elevation":-200})");
  CHECK(!f.last_error.empty());
  Json s = f.run("render.settings");
  CHECK(near(s["settings"].num("sun_elevation", 0), -30));
  f.run("edit.undo");
  s = f.run("render.settings");
  CHECK(near(s["settings"].num("sun_elevation", 0), 53));
}

TEST_CASE("하늘·구름·안개 (218·219): render.settings로 고치고, 틀린 값은 막고, 되돌리기 된다") {
  Fx f;
  Json s = f.run("render.settings");
  CHECK(s["settings"].str("sky_mode") == "simple");
  CHECK(!s["settings"].flag("fog", true));
  CHECK(!s["settings"].flag("clouds", true));
  f.run("render.settings",
        R"({"sky_mode":"physical","atmo_rayleigh":2,"atmo_mie":0.5,"clouds":true,"cloud_cover":0.8,"cloud_height":2000,
            "fog":true,"fog_distance_density":0.3,"fog_height_density":5,"fog_height":10,"fog_height_falloff":50,
            "fog_color":[0.9,0.7,0.5],"fog_sun_scatter":0.3,"fog_max":0.8})");
  CHECK(f.last_error.empty());
  const gfx::RenderSettings& rs = f.ed.render_settings();
  CHECK(rs.sky_mode == 1);
  CHECK(near(rs.atmo_rayleigh, 2));
  CHECK(rs.clouds);
  CHECK(near(rs.cloud_cover, 0.8));
  CHECK(rs.fog);
  CHECK(near(rs.fog_height_density, 5));
  CHECK(near(rs.fog_color[2], 0.5));
  s = f.run("render.settings");
  CHECK(s["settings"].str("sky_mode") == "physical");
  CHECK(s["settings"]["fog_color"].size() == 3);
  // 틀린 값: 모르는 하늘, 범위 밖, 색 칸 수
  f.last_error.clear();
  f.run("render.settings", R"({"sky_mode":"cube"})");
  CHECK(!f.last_error.empty());
  f.last_error.clear();
  f.run("render.settings", R"({"cloud_cover":2})");
  CHECK(!f.last_error.empty());
  f.last_error.clear();
  f.run("render.settings", R"({"fog_color":[1,1]})");
  CHECK(!f.last_error.empty());
  CHECK(rs.sky_mode == 1);
  // 그림 하늘: 경로와 돌림
  f.last_error.clear();
  f.run("render.settings", R"({"sky_mode":"image","sky_image":"sky/studio.hdr","sky_image_rotation":90,"sky_image_intensity":2})");
  CHECK(f.last_error.empty());
  CHECK(f.ed.render_settings().sky_mode == 2);
  CHECK(f.ed.render_settings().sky_image == "sky/studio.hdr");
  // render.info는 하늘 칸을 알린다
  const Json info = f.run("render.info");
  CHECK(info["sky"].has("mode"));
  CHECK(info["sky"].has("fog"));
  CHECK(info["sky"].has("clouds"));
  CHECK(info["sky"]["direct_color"].size() == 3);
  // 되돌리면 하나씩 돌아간다
  f.run("edit.undo");
  CHECK(f.ed.render_settings().sky_mode == 1);
  f.run("edit.undo");
  CHECK(f.ed.render_settings().sky_mode == 0);
  CHECK(!f.ed.render_settings().fog);
}
