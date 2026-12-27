// 자연현상 9단계: 불·폭발·자국. 불 번짐 격자가 결정적이고 바람 쪽으로 더 번지며 비에 꺼지는지,
// fx.* / fire.* 명령, 자국 수 한도, 폭발이 둘레 불 영역에 불을 붙이는지, fire 컴포넌트와 그리기 설정 렌즈 칸.
// 그리기 자체(자국·열 아지랑이·렌즈)는 gpu.editor.vulkan이 검증 오류 없이 그렸는지 본다.
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/fx.hpp"
#include "prism/gfx/fire.hpp"
#include "prism/gfx/render_settings.hpp"
#include "prism/kernel/kernel.hpp"

using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
namespace gfx = prism::gfx;
namespace editor = prism::editor;

namespace {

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

// 가운데에 불을 붙이고 secs초 걷는다 (0.5초 걸음)
gfx::FireGrid burn(double wind_x, double wind_z, double wet, double rain, double secs, uint32_t seed = 7) {
  gfx::FireGrid g;
  g.reset(41, 41);
  g.ignite(20, 20);
  gfx::FireParams p;
  p.burn_time = 1000;  // 다 타지 않게 (번짐만 본다)
  p.spread = 0.6;
  for (double t = 0; t < secs; t += 0.5) g.step(0.5, p, wind_x, wind_z, wet, rain, seed);
  return g;
}

// 가운데에서 +x 쪽과 -x 쪽에 붙은 칸 수
std::pair<int, int> sides(const gfx::FireGrid& g) {
  int plus = 0, minus = 0;
  for (int z = 0; z < g.nz(); ++z)
    for (int x = 0; x < g.nx(); ++x)
      if (g.state(x, z) != gfx::FireGrid::kFuel) (x > 20 ? plus : x < 20 ? minus : plus) += x == 20 ? 0 : 1;
  return {plus, minus};
}

}  // namespace

TEST_CASE("불: 같은 씨앗이면 같게 번지고 바람 쪽으로 더 번진다") {
  const gfx::FireGrid a = burn(0, 0, 0, 0, 20), b = burn(0, 0, 0, 0, 20);
  for (int z = 0; z < a.nz(); ++z)
    for (int x = 0; x < a.nx(); ++x) CHECK(a.state(x, z) == b.state(x, z));
  CHECK(a.count(gfx::FireGrid::kBurning) > 10);
  const auto [plus, minus] = sides(burn(8, 0, 0, 0, 20));
  CHECK(plus > minus * 2);
}

TEST_CASE("불: 젖으면 덜 번지고 비가 오면 꺼지며, 다 탄 칸은 다시 붙지 않는다") {
  const int dry = burn(0, 0, 0, 0, 20).count(gfx::FireGrid::kBurning);
  const int wet = burn(0, 0, 0.9, 0, 20).count(gfx::FireGrid::kBurning);
  CHECK(wet < dry);
  CHECK(burn(0, 0, 0, 1, 30).count(gfx::FireGrid::kBurning) == 0);
  gfx::FireGrid g;
  g.reset(3, 3);
  CHECK(g.ignite(1, 1));
  CHECK(!g.ignite(1, 1));
  gfx::FireParams p;
  p.burn_time = 2;
  p.spread = 0;
  gfx::FireStep st;
  for (int i = 0; i < 5; ++i) st = g.step(1, p, 0, 0, 0, 0, 1);
  CHECK(g.state(1, 1) == gfx::FireGrid::kBurnt);
  CHECK(!g.ignite(1, 1));
  CHECK(g.count(gfx::FireGrid::kBurnt) == 1);
}

TEST_CASE("불·폭발: 명령이 불 영역에 불을 붙이고 다 탄 칸에 검댕을 남긴다") {
  Fx f;
  const Json made = f.run("scene.create", R"({"name":"풀밭","shape":"fire"})");
  const int id = int(made["id"].as_num());
  CHECK(id > 0);
  Json info = f.run("fx.info");
  CHECK(info["fires"].size() == 1);
  CHECK(info["fires"][0].num("cells", 0) == 100);  // 20 m × 20 m, 칸 2 m
  // 불 붙이기 (가운데) → 번진다
  const std::string sid = std::to_string(id);
  f.run("scene.set", R"({"ids":[)" + sid + R"(],"component":"fire","key":"burn_time","value":3})");
  f.run("scene.set", R"({"ids":[)" + sid + R"(],"component":"fire","key":"spread","value":0.8})");
  CHECK(f.run("fire.ignite", R"({"ids":[)" + std::to_string(id) + "]}").num("ignited", 0) == 1);
  for (int i = 0; i < 8; ++i) f.ed.environment_tick(1.0);
  info = f.run("fx.info");
  CHECK(info["fires"][0].num("burning", 0) + info["fires"][0].num("burnt", 0) > 3);
  CHECK(info["fires"][0].num("burnt", 0) >= 1);
  CHECK(info["decals"]["by_kind"].num("soot", 0) == info["fires"][0].num("burnt", 0));
  // 끄기
  f.run("fire.extinguish");
  CHECK(f.run("fx.info")["fires"][0].num("burning", -1) == 0);
  // 폭발: 둘레 칸에 불, 그을음 자국 하나 (처음 상태에서)
  f.run("fx.clear");
  const Json ex = f.run("fx.explode", R"({"position":[5,0,5],"size":3})");
  CHECK(ex.num("ignited", 0) > 0);
  info = f.run("fx.info");
  CHECK(info["explosions"].size() == 1);
  CHECK(info["decals"]["by_kind"].num("scorch", 0) == 1);
  // 8초가 지나면 폭발은 사라진다
  for (int i = 0; i < 10; ++i) f.ed.environment_tick(1.0);
  CHECK(f.run("fx.info")["explosions"].size() == 0);
  f.run("fx.clear");
  info = f.run("fx.info");
  CHECK(info["decals"].num("count", -1) == 0);
  CHECK(info["fires"][0].num("burnt", -1) == 0);
  // ids를 준 지우기: 그 불 영역과 거기 남은 검댕만 처음으로, 다른 영역·자국은 그대로
  CHECK(info["fires"][0]["position"].size() == 3);  // 창의 "터뜨리기"가 쓰는 자리
  const Json far_made = f.run("scene.create", R"({"name":"먼 풀밭","shape":"fire","position":[100,0,0]})");
  const std::string far = std::to_string(int(far_made["id"].as_num()));
  f.run("scene.set", R"({"ids":[)" + far + R"(],"component":"fire","key":"burn_time","value":3})");
  f.run("fire.ignite", R"({"ids":[)" + sid + "," + far + "]}");
  for (int i = 0; i < 4; ++i) f.ed.environment_tick(1.0);
  f.run("fx.decal", R"({"position":[0,0,0],"kind":"paint"})");
  const auto fire_of = [&](const std::string& want) {
    const Json now = f.run("fx.info");
    for (const Json& x : now["fires"].arr())
      if (std::to_string(int(x.num("id", 0))) == want) return x;
    return Json();
  };
  const double far_burnt = fire_of(far).num("burnt", 0);
  CHECK(far_burnt >= 1);
  f.run("fx.clear", R"({"ids":[)" + sid + "]}");
  CHECK(f.last_error.empty());
  CHECK(fire_of(sid).num("burnt", -1) == 0);
  CHECK(fire_of(sid).num("burning", -1) == 0);
  CHECK(fire_of(far).num("burnt", 0) == far_burnt);
  info = f.run("fx.info");
  CHECK(info["decals"]["by_kind"].num("soot", -1) == far_burnt);
  CHECK(info["decals"]["by_kind"].num("paint", 0) == 1);
}

TEST_CASE("자국: 종류·수명, 2048개가 넘으면 오래된 것부터 버린다") {
  Fx f;
  CHECK(f.run("fx.decal", R"({"position":[0,0,0],"kind":"paint","lifetime":2})").num("count", 0) == 1);
  CHECK(f.run("fx.info")["decals"]["by_kind"].num("paint", 0) == 1);
  f.run("fx.decal", R"({"position":[0,0,0],"normal":[0,0,0]})");
  CHECK(!f.last_error.empty());  // 법선 0
  f.ed.environment_tick(1.0);
  f.ed.environment_tick(1.0);
  f.ed.environment_tick(0.5);
  CHECK(f.run("fx.info")["decals"].num("count", -1) == 0);  // 수명 2초가 지났다
  for (int i = 0; i < 2100; ++i) f.run("fx.decal", R"({"position":[1,0,1],"kind":"wet"})");
  CHECK(f.run("fx.info")["decals"].num("count", 0) == double(editor::kMaxFxDecals));
}

TEST_CASE("렌즈·열 아지랑이·흔들림: 그리기 설정 칸이 바뀌고 끝값을 막는다") {
  Fx f;
  CHECK(f.ed.render_settings().lens_flare == 0.6);
  CHECK(f.ed.render_settings().camera_shake);
  f.run("render.settings", R"({"lens_flare":1.5,"lens_starburst":1.2,"lens_blades":7,"chromatic_aberration":0.4,"heat_haze":0.7,"lens_rain":false,"camera_shake":false})");
  const gfx::RenderSettings& s = f.ed.render_settings();
  CHECK(s.lens_flare == 1.5);
  CHECK(s.lens_starburst == 1.2);
  CHECK(s.lens_blades == 7);
  CHECK(s.chromatic_aberration == 0.4);
  CHECK(s.heat_haze == 0.7);
  CHECK(!s.lens_rain);
  CHECK(!s.camera_shake);
  f.run("render.settings", R"({"lens_dirt":2})");
  CHECK(f.ed.render_settings().lens_dirt == 2);
  f.run("render.settings", R"({"heat_haze":5})");
  CHECK(!f.last_error.empty());  // 스키마가 1 넘게는 받지 않는다
}

TEST_CASE("눈 위 자국: 걸음마다 왼발·오른발, 순간이동은 잇지 않고, 눈이 오면 메워진다") {
  gfx::SnowTracks s;
  gfx::TrackWalker w;
  gfx::TrackParams p;
  s.walk(w, p, {0, 0, 0});
  for (int i = 1; i <= 100; ++i) s.walk(w, p, {0, 0, i * 0.07 + 0.001});
  CHECK(s.tracks().size() == 10);  // 7 m를 0.7 m 걸음으로
  CHECK(s.tracks()[0].at.x * s.tracks()[1].at.x < 0);
  CHECK(std::abs(s.tracks()[1].at.z - s.tracks()[0].at.z - 0.7) < 1e-9);
  CHECK(s.walk(w, p, {500, 0, 0}) == 0);
  s.fill(1, 90);
  CHECK(std::abs(s.tracks()[0].press - 0.5f) < 0.01f);
  s.fill(1, 100);
  CHECK(s.tracks().empty());
}

TEST_CASE("눈 위 자국: tracks 노드가 쌓인 눈을 지나가면 남고, 눈이 없거나 떠 있으면 남지 않는다") {
  Fx f;
  const std::string id = std::to_string(int(f.run("scene.create", R"({"shape":"box","position":[0,0.5,0]})")["id"].as_num()));
  f.run("scene.set", R"({"ids":[)" + id + R"(],"component":"tracks","value":{"kind":"wheels","width":1.6,"size":0.25}})");
  CHECK(f.last_error.empty());
  auto drive = [&](double y) {
    for (int i = 0; i <= 20; ++i) {
      f.run("scene.set", R"({"ids":[)" + id + R"(],"component":"transform","key":"position","value":[0,)" + std::to_string(y) + "," + std::to_string(i * 0.25) + "]}");
      f.ed.environment_tick(0.05);
    }
    return f.run("fx.info").num("snow_tracks", -1);
  };
  CHECK(drive(0.5) == 0);
  f.run("render.settings", R"({"snow_cover":1})");
  CHECK(drive(0.5) >= 36);  // 5 m, 바퀴 둘
  f.run("fx.clear");
  CHECK(drive(3) == 0);
  CHECK(f.run("snow.track", R"({"position":[0,0,0],"direction":[1,0,0]})").num("count", 0) == 1);
  // 비는 메우지 않고 눈은 메운다
  f.run("render.settings", R"({"rain":1,"precip_kind":"rain"})");
  for (int i = 0; i < 200; ++i) f.ed.environment_tick(1);
  CHECK(f.run("fx.info").num("snow_tracks", -1) == 1);
  f.run("render.settings", R"({"precip_kind":"snow"})");
  for (int i = 0; i < 200; ++i) f.ed.environment_tick(1);
  CHECK(f.run("fx.info").num("snow_tracks", -1) == 0);
  CHECK(f.run("snow.track", R"({"position":[0,0,0],"direction":[1,0,0]})").num("count", 0) == 1);
  f.run("render.settings", R"({"snow_cover":0})");
  f.ed.environment_tick(0.05);
  CHECK(f.run("fx.info").num("snow_tracks", -1) == 0);
}

TEST_CASE("겉면 불: 점이 고르게 뿌려지고 같은 씨앗이면 같게, 위쪽으로 더 번진다") {
  // 폭 10 m × 높이 20 m 벽
  const std::vector<std::array<double, 3>> wall{{0, 0, 0}, {10, 0, 0}, {10, 20, 0}, {0, 0, 0}, {10, 20, 0}, {0, 20, 0}};
  double spacing = 1;
  const auto pts = gfx::fire_surface_points(wall, spacing, 400);
  CHECK(pts.size() > 150);
  CHECK(pts.size() <= 400);
  for (const auto& p : pts) CHECK(std::abs(p.n[2] - 1) < 1e-9);
  double tight = 0.01;
  CHECK(gfx::fire_surface_points(wall, tight, 100).size() <= 100);
  CHECK(tight > 1);  // 한도에 맞춰 간격이 넓어졌다
  auto burn_wall = [&](double rain, int steps) {
    gfx::FireSurface f;
    f.reset(pts, spacing);
    size_t mid = 0;
    for (size_t i = 0; i < pts.size(); ++i)
      if (std::hypot(pts[i].p[0] - 5, pts[i].p[1] - 10) < std::hypot(pts[mid].p[0] - 5, pts[mid].p[1] - 10)) mid = i;
    CHECK(f.ignite(mid));
    gfx::FireParams p;
    p.burn_time = 1000;
    for (int i = 0; i < steps; ++i) f.step(0.5, p, {0, 0, 0}, {0, 1, 0}, 0, rain, 3);
    return f;
  };
  const gfx::FireSurface a = burn_wall(0, 12), b = burn_wall(0, 12);
  double above = 0, below = 0;
  for (size_t i = 0; i < a.size(); ++i) {
    CHECK(a.state(i) == b.state(i));
    if (a.state(i) == gfx::FireGrid::kBurning) (a.point(i).p[1] > 10 ? above : below) += 1;
  }
  CHECK(above > 5);
  CHECK(above > below * 1.5);
  CHECK(burn_wall(1, 60).count(gfx::FireGrid::kBurning) == 0);
}

TEST_CASE("겉면 불: 풀밭의 불이 상자로, 상자에서 옆 상자로 옮고, 타지 않는 상자는 그대로다") {
  Fx f;
  const auto id_of = [](const Json& j) { return std::to_string(int(j["id"].as_num())); };
  const std::string grass = id_of(f.run("scene.create", R"({"name":"풀밭","shape":"fire"})"));
  const std::string a = id_of(f.run("scene.create", R"({"name":"나무 상자","shape":"box","position":[0,1,0]})"));
  const std::string b = id_of(f.run("scene.create", R"({"name":"옆 상자","shape":"box","position":[1.4,1,0]})"));
  f.run("scene.create", R"({"name":"돌","shape":"box","position":[-1.4,1,0]})");
  for (const std::string& id : {a, b}) f.run("scene.set", R"({"ids":[)" + id + R"(],"component":"flammable","value":{"spread":1,"burn_time":4}})");
  CHECK(f.last_error.empty());
  Json info = f.run("fx.info");
  CHECK(info["flammables"].size() == 2);
  CHECK(info["flammables"][0].num("points", -1) == 0);  // 불이 오기 전에는 아무것도 만들지 않는다
  f.run("fire.ignite", R"({"ids":[)" + grass + "]}");
  for (int i = 0; i < 120; ++i) f.ed.environment_tick(0.25);
  info = f.run("fx.info");
  for (size_t i = 0; i < 2; ++i)
    CHECK(info["flammables"][i].num("burning", 0) + info["flammables"][i].num("burnt", 0) > 10);
  CHECK(info["decals"]["by_kind"].num("soot", 0) > 10);
  CHECK(f.ed.fx.surfaces.size() == 2);
  // 옮기면 불도 따라간다
  f.run("fx.clear");
  f.run("fire.ignite", R"({"ids":[)" + a + R"(],"position":[0,1.5,0]})");
  const prism::DVec3 before = editor::fire_point_now(f.ed.fx.surfaces.begin()->second, 0);
  f.run("scene.set", R"({"ids":[)" + a + R"(],"component":"transform","key":"position","value":[50,1,0]})");
  f.ed.environment_tick(0.1);
  CHECK(std::abs(editor::fire_point_now(f.ed.fx.surfaces.begin()->second, 0).x - before.x - 50) < 1e-6);
  CHECK(f.run("fire.extinguish").num("extinguished", 0) >= 1);
  // 노드를 지우면 불도 사라진다
  f.run("scene.delete", R"({"ids":[)" + a + "]}");
  f.ed.environment_tick(0.1);
  CHECK(f.ed.fx.surfaces.empty());
}

TEST_CASE("겉면 불: 도시 건물에 붙고, 풀밭의 불이 옆 건물로 옮는다") {
  Fx f;
  f.run("city.new", R"({"from":"sample"})");
  CHECK(f.last_error.empty());
  const auto boxes = f.ed.city_model().building_boxes();
  CHECK(!boxes.empty());
  if (boxes.empty()) return;
  const auto& b = boxes[0];
  const std::string at = "[" + std::to_string(b.cx) + "," + std::to_string(b.y0) + "," + std::to_string(b.cz) + "]";
  CHECK(f.run("fire.ignite", R"({"position":)" + at + "}").num("ignited", 0) == 1);
  Json info = f.run("fx.info");
  CHECK(info["buildings"].num("count", 0) == 1);
  for (int i = 0; i < 80; ++i) f.ed.environment_tick(0.5);
  CHECK(f.run("fx.info")["buildings"].num("burning", 0) > 10);
  f.run("fx.clear");
  CHECK(f.run("fx.info")["buildings"].num("count", -1) == 0);
  // 건물을 덮는 풀밭: 켜면 옮고 끄면 옮지 않는다
  const std::string grass = std::to_string(int(f.run("scene.create", R"({"shape":"fire","position":)" + at + "}")["id"].as_num()));
  for (const bool on : {false, true}) {
    f.run("fx.clear");
    f.run("scene.set", R"({"ids":[)" + grass + R"(],"component":"fire","value":{"spread":1.5,"buildings":)" + (on ? "true" : "false") + "}}");
    f.run("fire.ignite", R"({"ids":[)" + grass + "]}");
    for (int i = 0; i < 80; ++i) f.ed.environment_tick(0.5);
    CHECK((f.run("fx.info")["buildings"].num("count", 0) > 0) == on);
  }
}
