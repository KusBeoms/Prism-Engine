// 자연현상 2단계: GPU 입자의 CPU 쪽. 미리 설정, 내는 수(나머지 이어 받기), 한 걸음 식(낳기·나이·죽음·중력·땅 튐·고리 버퍼),
// GPU 판 바람과 environment의 바람이 같은 값인지, 명령(particles.*)과 되돌리기·저장.
// GPU와 CPU가 같은 값인지는 gpu.compute.vulkan(웹은 Chrome WebGPU)이 본다.
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/particles.hpp"
#include "prism/gfx/particles.hpp"
#include "prism/kernel/kernel.hpp"

using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::NodeId;
namespace fs = std::filesystem;
namespace gfx = prism::gfx;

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

std::vector<gfx::GpuParticle> dead(uint32_t n) {
  std::vector<gfx::GpuParticle> v(n);
  for (auto& q : v) {
    std::memset(&q, 0, sizeof q);
    q.p[3] = -1;
  }
  return v;
}

}  // namespace

TEST_CASE("입자 미리 설정과 내는 수") {
  CHECK(gfx::particle_preset_names().size() == 8);
  for (std::string_view n : gfx::particle_preset_names()) {
    gfx::ParticleParams p;
    CHECK(gfx::particle_preset(n, p));
    CHECK(p.max_particles >= 1);
    CHECK(p.lifetime > 0);
  }
  gfx::ParticleParams none;
  CHECK(!gfx::particle_preset("rainbow", none));
  // 1초에 10개, 60분의 1초 걸음 60번이면 10개 (나머지를 이어 받는다)
  double carry = 0;
  uint32_t total = 0;
  for (int i = 0; i < 60; ++i) total += gfx::spawn_count(10, 1.0 / 60, carry);
  CHECK(total == 10);
  CHECK(gfx::spawn_count(-5, 1, carry) == 0);
}

TEST_CASE("입자 한 걸음: 낳기, 중력, 수명, 고리 버퍼") {
  gfx::ParticleParams p;
  p.speed = 10, p.speed_jitter = 0, p.spread = 0, p.lifetime = 1, p.lifetime_jitter = 0;
  p.gravity = 1, p.drag = 0, p.wind = 0;
  gfx::EmitterFrame f;
  f.position = {5, 2, 3};
  const std::array<double, 3> anchor{5, 0, 3};
  gfx::WeatherState w;
  const uint32_t cap = 4;
  auto q = dead(cap);
  // 셋을 낸다 (칸 0, 1, 2)
  gfx::ParticleSimBlock b = gfx::particle_sim_block(p, f, anchor, w, 0, 0.01f, 0, 3, cap, 7);
  for (uint32_t i = 0; i < cap; ++i) gfx::particle_step(b, i, q[i]);
  CHECK(q[0].p[3] >= 0);
  CHECK(q[2].p[3] >= 0);
  CHECK(q[3].p[3] < 0);
  CHECK(near(q[0].v[3], 1, 1e-6));
  CHECK(near(q[0].p[1], 2, 0.2));       // 닻 기준 높이 2 근처에서 낸다
  CHECK(q[0].v[1] > 9.5);               // 위로 10 m/s
  // 0.5초 동안 떨어진다: 높이 2 + 10t - 4.9t² 근처
  b = gfx::particle_sim_block(p, f, anchor, w, 0, 0.01f, 3, 0, cap, 8);
  for (int k = 0; k < 50; ++k)
    for (uint32_t i = 0; i < cap; ++i) gfx::particle_step(b, i, q[i]);
  CHECK(near(q[0].p[1], 2 + 10 * 0.5 - 4.905 * 0.25, 0.15));
  CHECK(near(q[0].v[1], 10 - 9.81 * 0.5, 0.15));
  // 고리 버퍼: cursor 3에서 둘을 내면 칸 3과 0을 새로 낸다
  b = gfx::particle_sim_block(p, f, anchor, w, 0, 0.01f, 3, 2, cap, 9);
  for (uint32_t i = 0; i < cap; ++i) gfx::particle_step(b, i, q[i]);
  CHECK(q[3].p[3] >= 0);
  CHECK(q[0].p[3] < 0.02f);             // 새로 났다
  CHECK(q[1].p[3] > 0.5f);              // 그대로 산다
  // 수명 1초가 지나면 죽는다
  b = gfx::particle_sim_block(p, f, anchor, w, 0, 0.1f, 1, 0, cap, 10);
  for (int k = 0; k < 12; ++k)
    for (uint32_t i = 0; i < cap; ++i) gfx::particle_step(b, i, q[i]);
  for (uint32_t i = 0; i < cap; ++i) CHECK(q[i].p[3] < 0);
}

TEST_CASE("입자 땅 튐과 바람") {
  gfx::ParticleParams p;
  p.speed = 0, p.spread = 0, p.lifetime = 10, p.gravity = 1, p.drag = 0, p.wind = 0, p.collide = true, p.bounce = 0.5;
  gfx::EmitterFrame f;
  f.position = {0, 1, 0};
  gfx::WeatherState w;
  auto q = dead(1);
  gfx::ParticleSimBlock b = gfx::particle_sim_block(p, f, {0, 0, 0}, w, 0, 0.01f, 0, 1, 1, 3);
  gfx::particle_step(b, 0, q[0]);
  b.spawn[1] = 0;
  for (int k = 0; k < 300; ++k) {
    gfx::particle_step(b, 0, q[0]);
    CHECK(q[0].p[1] >= -1e-6f);  // 땅 아래로 가지 않는다
  }
  // 바람만 받는 입자는 바람 쪽으로 간다
  p.collide = false, p.gravity = 0, p.drag = 5, p.wind = 1;
  w.wind_direction = 90, w.wind_speed = 8, w.gust = 0;
  q = dead(1);
  b = gfx::particle_sim_block(p, f, {0, 0, 0}, w, 0, 0.05f, 0, 1, 1, 4);
  gfx::particle_step(b, 0, q[0]);
  b.spawn[1] = 0;
  for (int k = 0; k < 60; ++k) gfx::particle_step(b, 0, q[0]);
  CHECK(near(q[0].v[0], 8, 0.3));
  CHECK(std::abs(q[0].v[2]) < 0.3);
  // GPU 판 바람식(float)은 environment의 wind_at(double)과 같은 잡음이다: 돌풍이 있어도 거의 같은 값
  w.gust = 0.9;
  const std::array<double, 3> at{123.4, 5.6, -78.9};
  const auto want = gfx::wind_at(w, at, 3.25, 11);
  p.drag = 1000, p.wind = 1;  // 한 걸음에 바람 속도가 된다
  f.position = at;
  q = dead(1);
  b = gfx::particle_sim_block(p, f, {120, 0, -80}, w, 3.25, 0.05f, 0, 1, 1, 5, 11);
  b.shape[0] = 0;
  gfx::particle_step(b, 0, q[0]);
  b.spawn[1] = 0;
  b.origin[3] = 1e-4f;  // 거의 안 움직이며 그 자리 바람을 받는다
  gfx::particle_step(b, 0, q[0]);
  CHECK(near(q[0].v[0], want[0], 0.05));
  CHECK(near(q[0].v[2], want[2], 0.05));
}

TEST_CASE("particles.* 명령: 방출기 만들기, 미리 설정, 정보, 한꺼번에 내기, 되돌리기, 저장") {
  Fx f;
  const NodeId id = NodeId(f.run("scene.create", R"({"shape":"particle_emitter","position":[1,2,3]})")["id"].as_num());
  CHECK(id != 0);
  CHECK(f.last_error.empty());
  CHECK(f.ed.scene().get(id)->name == "입자 방출기");
  Json info = f.run("particles.info");
  CHECK(info["count"].as_num() == 1);
  CHECK(info["emitters"][0]["preset"].as_str() == "smoke");
  Json r = f.run("particles.preset", "{\"name\":\"fire\",\"ids\":[" + std::to_string(id) + "]}");
  CHECK(f.last_error.empty());
  const auto em = prism::editor::particle_emitters(f.ed.scene());
  CHECK(em.size() == 1);
  CHECK(em[0].params.blend == gfx::ParticleBlend::Add);
  CHECK(near(em[0].world.t.y, 2));
  info = f.run("particles.info");
  CHECK(info["emitters"][0]["preset"].as_str() == "fire");
  CHECK(info["gpu_bytes"].as_num() == 1000 * 48);
  // 값 하나 바꾸기는 scene.set
  f.run("scene.set", "{\"ids\":[" + std::to_string(id) + "],\"component\":\"particle_emitter\",\"key\":\"rate\",\"value\":5}");
  CHECK(f.last_error.empty());
  CHECK(near(prism::editor::particle_emitters(f.ed.scene())[0].params.rate, 5));
  f.run("scene.set", "{\"ids\":[" + std::to_string(id) + "],\"component\":\"particle_emitter\",\"key\":\"shape\",\"value\":\"cube\"}");
  CHECK(!f.last_error.empty());
  // 되돌리기 두 번이면 연기로
  f.run("edit.undo");
  f.run("edit.undo");
  CHECK(f.run("particles.info")["emitters"][0]["preset"].as_str() == "smoke");
  // 한꺼번에 내기·처음부터는 기록에 남지 않는다
  f.run("particles.burst", "{\"count\":50,\"ids\":[" + std::to_string(id) + "]}");
  CHECK(f.ed.particle_runtime[id].burst == 50);
  f.run("particles.restart");
  CHECK(f.ed.particle_runtime[id].restart == 1);
  f.run("edit.undo");
  CHECK(f.ed.scene().get(id) == nullptr);  // 되돌리기는 만들기를 지운다 (burst·restart는 건너뛴다)
  f.run("particles.burst", "{\"count\":5}");
  CHECK(!f.last_error.empty());
  f.run("particles.preset", R"({"name":"rainbow","ids":[1]})");
  CHECK(!f.last_error.empty());
  const Json presets = f.run("particles.presets");
  CHECK(presets["presets"].size() == 8);
  for (const Json& p : presets["presets"].arr()) CHECK(!p.str("title").empty());  // 단추 이름
  // 저장·열기
  f.run("edit.redo");
  f.run("particles.preset", "{\"name\":\"sparks\",\"ids\":[" + std::to_string(id) + "]}");
  const auto n = std::chrono::steady_clock::now().time_since_epoch().count();
  const fs::path dir = fs::temp_directory_path() / ("prism_particles_" + std::to_string(n));
  fs::create_directories(dir);
  const fs::path file = dir / "p.pscene";
  f.run("file.save.as", "{\"path\":\"" + file.generic_string() + "\"}");
  CHECK(f.last_error.empty());
  Fx g;
  g.run("file.open", "{\"path\":\"" + file.generic_string() + "\"}");
  CHECK(g.last_error.empty());
  const auto loaded = prism::editor::particle_emitters(g.ed.scene());
  CHECK(loaded.size() == 1);
  CHECK(loaded[0].params.collide);
  CHECK(near(loaded[0].params.speed, 6));
  fs::remove_all(dir);
}

TEST_CASE("입자: 장면에 부딪히기는 설정으로 끄고 품질 낮음에서 저절로 꺼진다") {
  gfx::RenderSettings s;
  CHECK(s.particle_collision);
  CHECK(gfx::effective(s, gfx::quality_profile("high")).particle_collision);
  CHECK(!gfx::effective(s, gfx::quality_profile("low")).particle_collision);
}
