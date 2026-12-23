// 자연현상 7단계: 물. 파도 식이 결정적이고 CPU 수면 높이가 GPU 수면(정점을 옮긴 자리)과 1 cm 안으로 맞는지,
// 바람은 파도 높이만 바꾸는지, water.* 명령과 water 컴포넌트, render.settings 물 칸.
// 그리기 자체(수면·굴절·물 밑·물빛 무늬)는 gpu.editor.vulkan이 검증 오류 없이 물을 그렸는지 본다.
#include <cmath>
#include <string>
#include <vector>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/water.hpp"
#include "prism/gfx/ocean_fft.hpp"
#include "prism/gfx/ripples.hpp"
#include "prism/gfx/water.hpp"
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

}  // namespace

TEST_CASE("물: 미리 설정 넷과 바람이 정하는 파고") {
  CHECK(gfx::water_preset_names().size() == 4);
  gfx::WaterParams ocean, lake;
  CHECK(gfx::water_preset("ocean", ocean));
  CHECK(gfx::water_preset("lake", lake));
  CHECK(!gfx::water_preset("pond", lake));
  CHECK(ocean.kind == gfx::WaterKind::Ocean);
  const gfx::WaterWaves calm = gfx::water_waves(ocean, 3, 45), storm = gfx::water_waves(ocean, 15, 45);
  CHECK(storm.significant_height > calm.significant_height * 4);
  CHECK(std::abs(storm.significant_height - 0.21 * 225 / gfx::kWaterGravity) < 0.05);  // 바다는 PM 어림 그대로
  // 바람은 높이만 바꾼다: 파장·방향·처음 위상은 같다 (바람이 바뀌어도 수면이 튀지 않는다)
  for (int i = 0; i < gfx::kWaterWaves; ++i) {
    CHECK(calm.w[size_t(i)].k == storm.w[size_t(i)].k);
    CHECK(calm.w[size_t(i)].phase0 == storm.w[size_t(i)].phase0);
  }
  CHECK(gfx::water_waves(lake, 15, 45).significant_height < 0.4);  // 호수는 짧은 파도만
  // 같은 값이면 늘 같다
  const gfx::WaterWaves again = gfx::water_waves(ocean, 15, 45);
  CHECK(gfx::water_height(again, 12.5, -40, 33.3) == gfx::water_height(storm, 12.5, -40, 33.3));
}

TEST_CASE("물: CPU 수면 높이가 옮긴 정점 자리와 1 cm 안으로 맞는다") {
  gfx::WaterParams ocean;
  gfx::water_preset("ocean", ocean);
  ocean.choppiness = 1;
  const gfx::WaterWaves waves = gfx::water_waves(ocean, 18, 120, 7);
  double worst = 0;
  for (int i = 0; i < 200; ++i) {
    // GPU가 격자 점 (x0, z0)를 옮긴 자리
    const double x0 = -300 + i * 3.7, z0 = 150 - i * 1.9, t = 10 + i * 0.37;
    const auto d = gfx::water_displacement(waves, x0, z0, t);
    const double h = gfx::water_height(waves, x0 + d[0], z0 + d[2], t);
    worst = std::max(worst, std::abs(h - d[1]));
  }
  CHECK(worst < 0.01);
  // 셰이더 위상: k·(D·(p − o)) + water_phase(o)가 k·(D·p) − ωt + φ와 같다 (2π로 접어서)
  const gfx::WaterWave& w = waves.w[3];
  const double ox = 51234.5, oz = -8765.25, px = ox + 13.0, pz = oz - 7.0, t = 1234.5;
  const double a = w.k * (w.dir_x * (px - ox) + w.dir_z * (pz - oz)) + gfx::water_phase(w, ox, oz, t);
  const double b = w.k * (w.dir_x * px + w.dir_z * pz) - w.omega * t + w.phase0;
  CHECK(std::abs(std::sin(a) - std::sin(b)) < 1e-6);
}

TEST_CASE("물: 만들기·미리 설정·되돌리기와 수면 높이") {
  Fx f;
  const Json made = f.run("scene.create", R"({"name":"호수","shape":"water","position":[10,1,10]})");
  CHECK(f.last_error.empty());
  const int id = int(made["id"].as_num());
  const Json node = f.run("scene.node", "{\"id\":" + std::to_string(id) + "}");
  CHECK(node["components"]["water"]["kind"].as_str() == "lake");
  CHECK(node["components"]["transform"]["scale"][0].as_num() == 20);
  f.run("water.preset", "{\"name\":\"river\",\"ids\":[" + std::to_string(id) + "]}");
  CHECK(f.last_error.empty());
  Json info = f.run("water.info");
  CHECK(info["count"].as_num() == 1);
  CHECK(info["bodies"][0]["kind"].as_str() == "river");
  CHECK(info["bodies"][0]["flow_speed"].as_num() == 1.5);
  f.run("edit.undo");
  CHECK(f.run("water.info")["bodies"][0]["kind"].as_str() == "lake");
  const Json presets = f.run("water.presets");
  CHECK(presets["presets"].size() == 4);
  for (const Json& p : presets["presets"].arr()) CHECK(!p.str("title").empty());  // 단추 이름
  // 판 안이면 수면 높이, 밖이면 없음
  Json h = f.run("water.height", R"({"x":12,"z":8})");
  CHECK(h["found"].as_bool());
  CHECK(std::abs(h["level"].as_num() - 1) < 1e-9);
  CHECK(std::abs(h["height"].as_num() - 1) < 0.3);
  CHECK(!f.run("water.height", R"({"x":40,"z":8})")["found"].as_bool());
  // 바다는 어디서나, 둘이 덮으면 높은 쪽
  f.run("scene.create", R"({"name":"바다","shape":"water","components":{"transform":{"position":[0,-2,0]},"water":{"kind":"ocean"}}})");
  CHECK(f.run("water.height", R"({"x":4000,"z":-900})")["found"].as_bool());
  CHECK(f.run("water.height", R"({"x":12,"z":8})")["id"].as_num() == id);
  // 같은 시각이면 같은 값
  CHECK(f.run("water.height", R"({"x":4000,"z":-900,"time":12})")["height"].as_num() ==
        f.run("water.height", R"({"x":4000,"z":-900,"time":12})")["height"].as_num());
  // 스키마가 모르는 종류와 끝값을 막는다
  f.run("scene.create", R"({"name":"웅덩이","shape":"water","components":{"water":{"kind":"pond"}}})");
  CHECK(!f.last_error.empty());
  f.run("scene.create", R"({"name":"맑음","shape":"water","components":{"water":{"clarity":100}}})");
  CHECK(!f.last_error.empty());
}

TEST_CASE("FFT 바다: 바람이 정한 파고이고, 수면 높이가 옮긴 자리와 맞고, 시각이 접혀도 이어진다") {
  gfx::WaterParams ocean;
  gfx::water_preset("ocean", ocean);
  const gfx::OceanSea sea = gfx::ocean_sea(ocean, 12, 30, 3);
  gfx::OceanSurface s;
  double sum2 = 0;
  int count = 0;
  for (double t : {0.0, 77.0, 300.0}) {
    s.update(sea, t);
    for (double x = 3; x < 700; x += 23)
      for (double z = 5; z < 700; z += 23) sum2 += std::pow(s.displacement(x, z)[1], 2), ++count;
  }
  const double hs = 4 * std::sqrt(sum2 / count);
  CHECK(std::abs(hs - sea.height) < sea.height * 0.3);  // 유의 파고 (씨앗마다 조금 다르다)
  CHECK(sea.height == gfx::water_waves(ocean, 12, 30, 3).significant_height);
  s.update(sea, 41.5);
  for (double x0 : {-300.0, 12.0, 90000.5}) {
    const auto d = s.displacement(x0, 40);
    CHECK(std::abs(s.height(x0 + d[0], 40 + d[2]) - d[1]) < 0.03);
  }
  const double a = gfx::ocean_height(sea, 10, 20, 100), b = gfx::ocean_height(sea, 10, 20, 100 + gfx::kOceanPeriod);
  CHECK(std::abs(a - b) < 1e-4);
  // 바람 쪽으로 나아간다: 조금 뒤의 수면은 바람 쪽으로 민 지금 수면과 더 닮았다
  gfx::OceanSurface later;
  later.update(sea, 42.0);
  double with = 0, against = 0;
  const double dx = std::sin(sea.direction) * 4, dz = std::cos(sea.direction) * 4;
  for (double x = 0; x < 700; x += 17)
    for (double z = 0; z < 700; z += 17) {
      const double h = later.displacement(x, z)[1];
      with += h * s.displacement(x - dx, z - dz)[1];
      against += h * s.displacement(x + dx, z + dz)[1];
    }
  CHECK(with > against);
  CHECK(std::abs(0.5 * std::erfc(gfx::whitecap_level(20) / std::sqrt(2.0)) - 0.105) < 0.003);
  CHECK(gfx::whitecap_level(3) > 10);
  std::vector<float> none;
  ocean.waves = 0;
  gfx::ocean_spectrum(gfx::ocean_sea(ocean, 12, 30), 64, none);
  CHECK(std::all_of(none.begin(), none.end(), [](float v) { return v == 0; }));
}

TEST_CASE("FFT 바다: water.height는 화면과 같은 바다를 쓴다 (설정·품질 낮음이면 파도 12개)") {
  Fx f;
  f.run("scene.create", R"({"name":"바다","shape":"water","components":{"water":{"kind":"ocean"}}})");
  f.run("weather.set", R"({"enabled":true})");
  f.run("wind.set", R"({"speed":12})");
  auto h = [&] { return f.run("water.height", R"({"x":31,"z":-12,"time":50})")["height"].as_num(); };
  CHECK(f.ed.ocean_fft());
  const double fft = h();
  f.run("render.settings", R"({"water_fft":false})");
  CHECK(!f.ed.ocean_fft());
  const double waves = h();
  CHECK(std::abs(fft - waves) > 1e-6);
  f.run("edit.undo");
  CHECK(h() == fft);
  f.run("render.quality", R"({"profile":"low"})");
  CHECK(!f.ed.ocean_fft());
  CHECK(h() == waves);
}

TEST_CASE("물: 바다는 하나만 그리고, 숨긴 물은 뺀다") {
  Fx f;
  f.run("scene.create", R"({"name":"바다1","shape":"water","components":{"water":{"kind":"ocean"}}})");
  f.run("scene.create", R"({"name":"바다2","shape":"water","components":{"water":{"kind":"ocean"}}})");
  f.run("scene.create", R"({"name":"꺼진 호수","shape":"water","components":{"water":{"enabled":false}}})");
  CHECK(editor::water_bodies(f.ed.scene()).size() == 1);
}

TEST_CASE("물: render.settings 물 칸을 바꾸고 되돌린다") {
  Fx f;
  f.run("render.settings", R"({"water":false,"water_caustics":false,"underwater":false})");
  CHECK(f.last_error.empty());
  CHECK(!f.ed.render_settings().water);
  CHECK(!f.ed.render_settings().water_caustics);
  CHECK(!f.ed.render_settings().underwater);
  f.run("edit.undo");
  CHECK(f.ed.render_settings().water);
  const Json info = f.run("render.info");
  CHECK(info["settings"]["water"].as_bool());
}

TEST_CASE("물: 곡선 강 띠는 점을 따라 고른 폭으로 이어지고 길이를 잰다") {
  // 동쪽으로 40 m 간 뒤 남쪽으로 30 m (직각으로 꺾임, 높이는 2 m 내려간다)
  const std::vector<std::array<double, 3>> pts{{0, 2, 0}, {40, 1, 0}, {40, 0, 30}};
  const auto s = gfx::water_strip(pts, 8, false);
  CHECK(s != nullptr);
  CHECK(std::abs(s->length - (std::sqrt(1601.0) + std::sqrt(901.0))) < 1e-6);
  CHECK(s->rows.size() > 40);
  for (size_t i = 0; i < s->rows.size(); ++i) {
    const auto& r = s->rows[i];
    CHECK(std::abs(r.right[0] * r.right[0] + r.right[1] * r.right[1] - 1) < 1e-9);  // 가로 쪽은 수평 단위 벡터
    if (i) CHECK(r.along > s->rows[i - 1].along);
  }
  // 흐름은 첫 점에서 끝 점으로: 첫 구간은 +X로 흐르니 오른쪽은 +Z
  CHECK(s->rows.front().right[1] > 0.99);
  // 가운데·가장자리 안은 물, 밖과 양 끝 너머는 아니다. 높이는 곡선을 따른다
  const auto mid = gfx::water_strip_at(*s, 20, 3.9);
  CHECK(mid && std::abs(*mid - 1.5) < 0.05);
  CHECK(!gfx::water_strip_at(*s, 20, 4.2));
  CHECK(!gfx::water_strip_at(*s, -0.5, 0));
  CHECK(gfx::water_strip_at(*s, 43, 15));
  CHECK(!gfx::water_strip_at(*s, 40, 31));
  CHECK(!gfx::water_strip({{{0, 0, 0}}}, 8, false));  // 점 하나는 강이 아니다
  CHECK(!gfx::water_strip({{{1, 0, 1}, {1, 0, 1}}}, 8, false));
  // 아주 긴 강도 칸 수에 한계가 있다
  CHECK(gfx::water_strip({{{0, 0, 0}, {50000, 0, 0}}}, 30, false)->rows.size() <= size_t(gfx::kWaterStripRows) + 1);
}

TEST_CASE("물: 급하게 꺾은 강 안쪽은 겹치지 않고 빈틈도 없다") {
  auto area = [&](std::array<double, 2> a, std::array<double, 2> b, std::array<double, 2> c) {
    return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
  };
  // 거의 되돌아가는 V자와 직각, 왼쪽·오른쪽, 모서리가 줄 사이 여러 자리에 오게. 폭 12
  for (double turn : {-150.0, -90.0, 90.0, 143.0, 165.0})
    for (double len : {40.0, 40.37}) {
      const double a = turn * 3.14159265358979 / 180;
      const std::vector<std::array<double, 3>> pts{{0, 0, 0}, {len, 0, 0}, {len + 50 * std::cos(a), 0, 50 * std::sin(a)}};
      const auto s = gfx::water_strip(pts, 12, false), narrow = gfx::water_strip(pts, 11.4, false);
      const int nx = 16, rows = int(s->rows.size());
      std::vector<std::array<double, 2>> v;
      for (const auto& r : s->rows) {
        CHECK(r.left >= 0 && r.left <= 6 && r.reach >= 0 && r.reach <= 6);
        for (int i = 0; i <= nx; ++i) {
          const double x = std::clamp((double(i) / nx - 0.5) * 12, -r.left, r.reach);
          v.push_back({r.p[0] + r.right[0] * x, r.p[2] + r.right[1] * x});
        }
      }
      std::vector<uint32_t> idx;
      gfx::water_strip_indices(0, rows - 1, nx, 1, idx);
      double sum = 0, folded = 0;
      for (size_t t = 0; t < idx.size(); t += 3) {
        const double k = area(v[idx[t]], v[idx[t + 1]], v[idx[t + 2]]) / 2;
        sum += std::abs(k);
        folded += std::max(0.0, -k);
      }
      CHECK(std::min(folded, sum - folded) < sum * 0.002);  // 뒤집힌 세모(겹침)가 거의 없다
      // 물이라고 답한 자리(둥근 바깥이 조금 깎이므로 좁게 묻는다)는 한 겹으로 덮는다
      int points = 0, bad = 0;
      for (double x = -1; x < len + 8; x += 0.73)
        for (double z = -50; z < 50; z += 0.61) {
          if (!gfx::water_strip_at(*narrow, x, z)) continue;
          int cover = 0;
          for (size_t t = 0; t < idx.size(); t += 3) {
            const auto &p0 = v[idx[t]], &p1 = v[idx[t + 1]], &p2 = v[idx[t + 2]];
            const double p = area(p0, p1, {x, z}), q = area(p1, p2, {x, z}), r = area(p2, p0, {x, z});
            cover += std::abs(area(p0, p1, p2)) > 1e-9 && ((p > 0 && q > 0 && r > 0) || (p < 0 && q < 0 && r < 0));
          }
          ++points;
          bad += cover != 1;
        }
      if (bad * 100 >= points) std::printf("turn %g len %g: %d/%d, folded %g/%g\n", turn, len, bad, points, folded, sum);
      CHECK(bad * 100 < points);  // 모서리 둘레 1% 안
    }
}

TEST_CASE("물: 곡선 강 LOD는 세모를 줄이되 토막 끝 줄은 그대로다") {
  const int nx = 11, r0 = 64, r1 = 128;
  size_t before = 0;
  for (int skip : {1, 2, 4, 8}) {
    std::vector<uint32_t> idx;
    const size_t n = gfx::water_strip_indices(r0, r1, nx, skip, idx);
    CHECK(n == idx.size() && n % 3 == 0);
    if (skip == 1) CHECK(n == size_t((r1 - r0) * nx * 6));
    if (before) CHECK(n < before * 6 / 10);
    before = n;
    double area = 0;
    std::vector<int> ends(size_t(nx + 1) * 2, 0);
    for (size_t t = 0; t < n; t += 3) {
      double p[3][2];
      for (size_t k = 0; k < 3; ++k) {
        const int row = int(idx[t + k]) / (nx + 1), col = int(idx[t + k]) % (nx + 1);
        CHECK(row >= r0 && row <= r1);
        if (row == r0) ends[size_t(col)] = 1;
        if (row == r1) ends[size_t(nx + 1 + col)] = 1;
        p[k][0] = col, p[k][1] = row;
      }
      const double a = (p[1][0] - p[0][0]) * (p[2][1] - p[0][1]) - (p[1][1] - p[0][1]) * (p[2][0] - p[0][0]);
      CHECK(a > 0);
      area += a / 2;
    }
    CHECK(std::abs(area - double((r1 - r0) * nx)) < 1e-9);  // 빈틈도 겹침도 없다
    CHECK(std::count(ends.begin(), ends.end(), 1) == (nx + 1) * 2);
  }
}

TEST_CASE("물: water.river로 곡선 강을 만들고, 점을 옮기고 끼우고 빼고, 되돌린다") {
  Fx f;
  const Json made = f.run("water.river", R"({"name":"한강","points":[[100,2,0],[140,2,10],[180,1,0]],"width":12})");
  CHECK(f.last_error.empty());
  const std::string id = std::to_string(int(made["id"].as_num()));
  CHECK(made["length"].as_num() > 80);
  Json body = f.run("water.info")["bodies"][0];
  CHECK(body["kind"].as_str() == "river");
  CHECK(body["curved"].as_bool());
  CHECK(body["size"][0].as_num() == 12);
  CHECK(std::abs(body["size"][1].as_num() - made["length"].as_num()) < 1e-9);
  CHECK(f.run("water.height", R"({"x":140,"z":13})")["found"].as_bool());
  CHECK(!f.run("water.height", R"({"x":140,"z":20})")["found"].as_bool());
  // 점은 월드 좌표로 준다
  f.run("curve.point", "{\"id\":" + id + R"(,"index":1,"at":[140,2,15]})");
  CHECK(f.last_error.empty());
  f.run("curve.point", "{\"id\":" + id + R"(,"index":1,"at":[140,2,20]})");
  const Json line = f.run("curve.info", "{\"id\":" + id + "}");
  CHECK(line["points"].size() == 3);
  CHECK(std::abs(line["points"][1][2].as_num() - 20) < 1e-9);  // 월드 좌표로 돌려준다
  CHECK(std::abs(line["length"].as_num() - f.run("water.info")["bodies"][0]["size"][1].as_num()) < 1e-6);
  CHECK(f.run("water.height", R"({"x":140,"z":20})")["found"].as_bool());
  f.run("curve.point", "{\"id\":" + id + R"(,"op":"insert","index":3,"at":[220,1,0]})");
  CHECK(f.run("water.height", R"({"x":210,"z":0})")["found"].as_bool());
  f.run("curve.point", "{\"id\":" + id + R"(,"op":"remove","index":3})");
  CHECK(!f.run("water.height", R"({"x":210,"z":0})")["found"].as_bool());
  f.run("curve.point", "{\"id\":" + id + R"(,"op":"remove","index":9})");
  CHECK(!f.last_error.empty());
  f.run("curve.point", "{\"id\":" + id + R"(,"op":"remove","index":0})");
  f.run("curve.point", "{\"id\":" + id + R"(,"op":"remove","index":0})");
  CHECK(!f.last_error.empty());  // 점은 둘보다 적어질 수 없다
  for (int i = 0; i < 5; ++i) f.run("edit.undo");
  CHECK(f.run("water.height", R"({"x":140,"z":13})")["found"].as_bool());
  // 미리 설정을 바꿔도 폭은 남는다
  f.run("water.preset", "{\"name\":\"waterfall\",\"ids\":[" + id + "]}");
  CHECK(f.run("water.info")["bodies"][0]["size"][0].as_num() == 12);
  const auto bodies = editor::water_bodies(f.ed.scene());
  CHECK(bodies.size() == 1 && bodies[0].strip != nullptr);
}

TEST_CASE("물: 판 강을 곡선 강으로 바꾸면 자리·폭·길이·흐름 쪽이 그대로다") {
  Fx f;
  const Json made = f.run("scene.create", R"({"name":"개울","shape":"water","components":{
      "transform":{"position":[50,3,-20],"rotation":[0,90,0],"scale":[6,1,40]},"water":{"kind":"river"}}})");
  CHECK(f.last_error.empty());
  const std::string id = std::to_string(int(made["id"].as_num()));
  const auto old = editor::water_bodies(f.ed.scene())[0];
  const Json r = f.run("water.river", "{\"id\":" + id + "}");
  CHECK(f.last_error.empty());
  CHECK(std::abs(r["length"].as_num() - 40) < 1e-6);
  const Json body = f.run("water.info")["bodies"][0];
  CHECK(std::abs(body["size"][0].as_num() - 6) < 1e-6);
  const auto now = editor::water_bodies(f.ed.scene())[0];
  CHECK(now.strip != nullptr);
  const auto flow = prism::xf::normalize(old.world.vector({0, 0, -1}));
  const auto &a = now.strip->rows.front().p, &b = now.strip->rows.back().p;
  CHECK(std::abs((b[0] - a[0]) / 40 - flow.x) < 1e-6);
  CHECK(std::abs((b[2] - a[2]) / 40 - flow.z) < 1e-6);
  f.run("edit.undo");
  CHECK(editor::water_bodies(f.ed.scene())[0].strip == nullptr);
  // 바다는 곡선이 있어도 끝없는 수면
  f.run("scene.create", R"({"name":"바다","shape":"water","components":{"water":{"kind":"ocean"},"curve":{}}})");
  for (const auto& w : editor::water_bodies(f.ed.scene()))
    if (w.params.kind == gfx::WaterKind::Ocean) CHECK(w.strip == nullptr);
  f.run("water.river", R"({"points":[[0,0,0]]})");
  CHECK(!f.last_error.empty());
}

TEST_CASE("물결: 민 물은 들고 난 양이 같고, 서 있으면 밀지 않고, 떨어지면 빠르기를 알린다") {
  gfx::Ripples r;
  gfx::RippleWalker w;
  gfx::RippleBody b;
  b.center = {0, 0, 0};
  b.half_height = 0.5;
  const double dt = 1.0 / 60;
  CHECK(!r.move(w, b, 0, 0, dt).fell);  // 이미 떠 있던 것
  CHECK(r.pushes().empty());
  for (int i = 0; i < 30; ++i) r.move(w, b, 0, i * dt, dt);
  CHECK(r.pushes().empty());
  for (int i = 1; i <= 30; ++i) {
    b.center.x = i * 0.1;  // 6 m/s
    r.move(w, b, 0, i * dt, dt);
  }
  CHECK(r.pushes().size() == 30);
  for (size_t i = 1; i < r.pushes().size(); ++i) {
    CHECK(r.pushes()[i].push_from == r.pushes()[i - 1].push_to);
    CHECK(r.pushes()[i].from.x == r.pushes()[i - 1].to.x);
  }
  CHECK(r.pushes().back().foam > 0.9f);
  b.center.x = 100;  // 순간이동
  r.move(w, b, 0, 1, dt);
  CHECK(r.pushes().size() == 30);
  // 물 위에서 떨어진다
  gfx::RippleWalker f;
  b.center = {0, 2, 0};
  int fell = 0;
  double speed = 0;
  for (int i = 0; i < 60; ++i) {
    b.center.y = std::max(-0.2, 2 - i * dt * 4);
    const gfx::RippleEntry e = r.move(f, b, 0, 1 + i * dt, dt);
    fell += e.fell;
    if (e.fell) speed = e.speed;
  }
  CHECK(fell == 1);
  CHECK(std::abs(speed - 4) < 0.01);
  // 물 밖이거나 깊이 잠기면 밀지 않는다
  r.clear();
  gfx::RippleWalker deep;
  for (int i = 0; i < 10; ++i) {
    b.center = {i * 0.1, -20, 0};
    r.move(deep, b, 0, i * dt, dt);
    b.center.y = 5;
    r.move(f, b, std::nan(""), i * dt, dt);
  }
  CHECK(r.pushes().size() <= 1);  // f가 물에서 나온 한 번
  r.forget(100);
  CHECK(r.pushes().empty());
}

TEST_CASE("물결: wake 노드가 호수를 지나면 물을 밀고, water.splash는 물이 있는 자리에만 된다") {
  Fx f;
  f.run("scene.create", R"({"name":"호수","shape":"water","components":{"water":{"kind":"lake"},"transform":{"position":[0,1,0],"scale":[40,1,40]}}})");
  const std::string id = std::to_string(int(f.run("scene.create", R"({"shape":"box","position":[0,1,0]})")["id"].as_num()));
  auto drive = [&] {
    f.ed.fx.ripples.clear();
    for (int i = 0; i <= 20; ++i) {
      f.run("scene.set", R"({"ids":[)" + id + R"(],"component":"transform","key":"position","value":[0,1,)" + std::to_string(i * 0.25) + "]}");
      f.ed.environment_tick(0.05);
    }
    return f.ed.fx.ripples.pushes().size();
  };
  CHECK(drive() == 0);
  f.run("scene.set", R"({"ids":[)" + id + R"(],"component":"wake","value":{}})");
  CHECK(f.last_error.empty());
  CHECK(drive() >= 19);
  f.ed.fx.ripples.clear();
  const Json hit = f.run("water.splash", R"({"x":3,"z":4})");
  CHECK(std::abs(hit["position"][1].as_num() - 1) < 0.5);
  CHECK(f.ed.fx.ripples.pushes().size() == 1);
  f.run("water.splash", R"({"x":300,"z":4})");
  CHECK(!f.last_error.empty());
  f.run("render.quality", R"({"profile":"low"})");
  CHECK(f.ed.render_settings().water_ripples);
  CHECK(!gfx::effective(f.ed.render_settings(), f.ed.render_quality()).water_ripples);
}
