// C++ kit가 TS kit와 같은 지오메트리를 내는지 fixtures/kit.txt(gen_kit.ts가 만든 기준)와 비교한다.
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "prism/kit/geo.hpp"
#include "prism/kit/rng.hpp"
#include "prism/kit/samples.hpp"

#ifndef PRISM_KIT_FIXTURE
#error "PRISM_KIT_FIXTURE가 정의되어야 한다"
#endif

using namespace prism::kit;

namespace {

struct Record {
  std::string kind;  // geo, sum, val
  std::map<std::string, std::vector<double>> rows;  // p, n, c (geo·sum), v (val)
  std::size_t count = 0;
};

const std::map<std::string, Record>& fixture() {
  static const std::map<std::string, Record> data = [] {
    std::map<std::string, Record> out;
    std::ifstream in(PRISM_KIT_FIXTURE);
    if (!in) {
      std::fprintf(stderr, "kit 기준 파일을 못 열었다: %s\n", PRISM_KIT_FIXTURE);
      return out;
    }
    std::string line;
    Record* cur = nullptr;
    while (std::getline(in, line)) {
      if (line.empty() || line[0] == '#') continue;
      std::istringstream ss(line);
      std::string tag;
      ss >> tag;
      if (tag == "geo" || tag == "sum" || tag == "val") {
        std::string name;
        ss >> name;
        Record& r = out[name];
        r.kind = tag;
        if (tag == "val") {
          double v;
          while (ss >> v) r.rows["v"].push_back(v);
          cur = nullptr;
        } else {
          ss >> r.count;
          cur = &r;
        }
      } else if (cur) {
        double v;
        auto& row = cur->rows[tag];
        while (ss >> v) row.push_back(v);
      }
    }
    return out;
  }();
  return data;
}

const Record* find(const std::string& name) {
  auto it = fixture().find(name);
  if (it == fixture().end()) {
    ::prism::test::fail(__FILE__, __LINE__, "기준에 없는 이름: " + name);
    return nullptr;
  }
  return &it->second;
}

bool close(double a, double b, double tol) { return std::fabs(a - b) <= tol * std::max(1.0, std::fabs(b)); }

void same_rows(const std::string& name, const char* attr, const std::vector<float>& got,
               const std::vector<double>& want, double tol) {
  if (got.size() != want.size()) {
    ::prism::test::fail(__FILE__, __LINE__,
                        name + "." + attr + " 길이 " + std::to_string(got.size()) + " vs " + std::to_string(want.size()));
    return;
  }
  for (std::size_t i = 0; i < got.size(); ++i) {
    if (!close(got[i], want[i], tol)) {
      char buf[160];
      std::snprintf(buf, sizeof buf, "%s.%s[%zu] = %.9g, 기준 %.9g", name.c_str(), attr, i, got[i], want[i]);
      ::prism::test::fail(__FILE__, __LINE__, buf);
      return;
    }
  }
}

void same_geo(const std::string& name, const Geo& g) {
  const Record* r = find(name);
  if (!r) return;
  if (g.count() != r->count) {
    ::prism::test::fail(__FILE__, __LINE__,
                        name + " 정점 수 " + std::to_string(g.count()) + " vs " + std::to_string(r->count));
    return;
  }
  same_rows(name, "p", g.position, r->rows.at("p"), 2e-6);
  same_rows(name, "n", g.normal, r->rows.at("n"), 2e-5);
  same_rows(name, "c", g.color, r->rows.at("c"), 2e-6);
}

double weight(std::size_t i) { return static_cast<double>((static_cast<uint32_t>(i) * 2654435761u) % 1000u) / 1000.0; }

// 큰 지오메트리: 개수, 합, 가중 합, 절댓값 합, 최소, 최대
void same_summary(const std::string& name, const Geo& g) {
  const Record* r = find(name);
  if (!r) return;
  if (g.count() != r->count) {
    ::prism::test::fail(__FILE__, __LINE__,
                        name + " 정점 수 " + std::to_string(g.count()) + " vs " + std::to_string(r->count));
    return;
  }
  auto check = [&](const char* attr, const std::vector<float>& a) {
    double s = 0, ws = 0, abs = 0, lo = INFINITY, hi = -INFINITY;
    for (std::size_t i = 0; i < a.size(); ++i) {
      const double v = a[i];
      s += v, ws += v * weight(i), abs += std::fabs(v), lo = std::min(lo, v), hi = std::max(hi, v);
    }
    const auto& w = r->rows.at(attr);
    // 정점마다 float 반올림이 1 ulp(약 6e-8) 다를 수 있다. 그 몇 배만 허용한다.
    const double tol = 2e-7 * w[3] + 1e-4;
    const double got[] = {static_cast<double>(a.size()), s, ws, abs, lo, hi};
    const char* names[] = {"개수", "합", "가중 합", "절댓값 합", "최소", "최대"};
    for (int k = 0; k < 6; ++k) {
      const double t = k >= 4 ? 1e-5 * std::max(1.0, std::fabs(w[k])) : tol;
      if (std::fabs(got[k] - w[k]) > t) {
        char buf[200];
        std::snprintf(buf, sizeof buf, "%s.%s %s %.12g, 기준 %.12g", name.c_str(), attr, names[k], got[k], w[k]);
        ::prism::test::fail(__FILE__, __LINE__, buf);
      }
    }
  };
  check("p", g.position);
  check("n", g.normal);
  check("c", g.color);
}

std::vector<double> val(const std::string& name) {
  const Record* r = find(name);
  return r ? r->rows.at("v") : std::vector<double>{};
}

}  // namespace

TEST_CASE("kit: 기준 파일을 읽는다") { CHECK(fixture().size() > 40); }

TEST_CASE("kit: mulberry32, hash2, 노이즈, mix가 TS와 같다") {
  Mulberry32 r(42);
  const auto seq = val("mulberry32_42");
  CHECK_EQ(seq.size(), std::size_t{16});
  for (std::size_t i = 0; i < seq.size(); ++i) CHECK(r() == seq[i]);

  const int32_t h[][3] = {{0, 0, 0}, {1, 2, 3}, {-5, 7, 11}, {123456, -654321, 99}, {2147483647, INT32_MIN, 7}};
  const auto hw = val("hash2");
  for (std::size_t i = 0; i < hw.size() && i < 5; ++i) CHECK(hash2(h[i][0], h[i][1], h[i][2]) == hw[i]);

  const double n[][3] = {{0.5, 0.25, 0}, {12.3, -4.7, 5}, {-100.01, 33.3, 2}};
  const auto nw = val("noise");
  CHECK_EQ(nw.size(), std::size_t{6});
  for (std::size_t i = 0; i < 3 && nw.size() == 6; ++i) {
    const auto s = static_cast<int32_t>(n[i][2]);
    CHECK(close(noise2(n[i][0], n[i][1], s), nw[i * 2], 1e-14));
    CHECK(close(fbm(n[i][0], n[i][1], 4, s), nw[i * 2 + 1], 1e-14));
  }
  const auto mw = val("mix");
  CHECK_EQ(mw.size(), std::size_t{4});
  if (mw.size() == 4) {
    CHECK_EQ(static_cast<double>(mix(neutral::coal, accent::green, 0)), mw[0]);
    CHECK_EQ(static_cast<double>(mix(neutral::coal, accent::green, 0.37)), mw[1]);
    CHECK_EQ(static_cast<double>(mix(city::brick, neutral::white, 0.5)), mw[2]);
    CHECK_EQ(static_cast<double>(mix(0, 0xffffff, 1.5)), mw[3]);
  }
}

TEST_CASE("kit: 프리미티브가 TS와 같다") {
  same_geo("box", box(2, 3, 4, city::brick, 1, 2, 3, 0.7));
  same_geo("taper", taper(3, 2, 1, 0.5, 2, neutral::stone, -1, 0, 2, -0.3));
  same_geo("gable", gable(4, 2, 6, city::tile_red, 0, 5, 0, 1.2));
  same_geo("prism", ::prism::kit::prism(5, 1.5, 3, neutral::wood, 0.5, 0, -0.5, 0.2));
  same_geo("cyl", cyl(2, 4, neutral::slate));
  same_geo("frustum", frustum(6, 1.8, 0.9, 4, accent::teal, 0, 2.4));
  same_geo("cone", cone(1.2, 5, accent::green, 0, 6, 0, 0, 6));
  same_geo("wedge", wedge(3, 1, 4, neutral::ash, 2, 0, 1, 0.4));
  same_geo("panel", panel(2, 2.6, accent::amber, 1, 3.6, 2, 3.14159265358979323846 / 2));
  same_geo("ico0", ico(1.6, 0, neutral::stone, 0, 0.9, 0, 0, 0.6));
  same_geo("ico1", ico(2, 1, accent::lime, 1, 2, 3, 0.5));
  same_geo("ico2", ico(1, 2, accent::cyan));
}

TEST_CASE("kit: 흔들기·얼룩·그라디언트·병합·보가 TS와 같다") {
  Geo w = ico(2.6, 0, accent::green, 0, 5, 0);
  same_geo("wobble", wobble(w, 0.3, 7));
  Geo s = box(2, 2, 2, neutral::fog);
  same_geo("speckle", speckle(s, 0.2, 3));
  Geo c = cone(3, 3.6, accent::green, 0, 2, 0, 0, 6);
  same_geo("gradient", gradient_y(c, neutral::coal, accent::green));
  const Geo a = box(1, 1, 1, city::glass), b = cone(1, 2, accent::red), p = panel(1, 1, neutral::white);
  const Placed list[] = {{.g = &a}, {.g = &b, .x = 3, .y = 1, .z = -2, .ry = 0.8, .s = 1.5},
                         {.g = &p, .x = -2, .ry = -1.1, .s = 0.5}};
  same_geo("merge", merge_placed(list));
  same_geo("beam", beam({0, 0, 0}, {3, 4, -2}, 0.3, neutral::steel, 0.5));
  same_geo("beam_down", beam({1, 5, 1}, {1, 0, 1}, 0.2, neutral::steel));
  same_geo("ring", merge(ring(5, 0.2, accent::violet, 1, 2, 3, 0.6, 12)));
}

TEST_CASE("kit: 건물·나무·바위·가로등 샘플이 TS와 같다") {
  for (int seed : {1, 2, 3, 77, 123456}) {
    Part b = sample_building(seed);
    same_geo("building_" + std::to_string(seed), b.solid);
    CHECK(b.glow.has_value());
    if (b.glow) same_geo("building_" + std::to_string(seed) + "_glow", *b.glow);
  }
  for (int kind : {0, 1, 2}) same_geo("tree_" + std::to_string(kind), sample_tree(kind, 5).solid);
  same_geo("rock", sample_rock(9).solid);
  Part lamp = sample_lamp();
  same_geo("lamp", lamp.solid);
  CHECK(lamp.glow.has_value());
  if (lamp.glow) same_geo("lamp_glow", *lamp.glow);
}

TEST_CASE("kit: 시험장(시드 1)이 TS와 같다") {
  ProvingGround pg = build_proving_ground(1);
  same_summary("pg_solid", pg.solid);
  same_summary("pg_props", pg.props);
  same_summary("pg_glow", pg.glow);
  const auto b = val("pg_buildings");
  CHECK(!b.empty() && pg.buildings == static_cast<int>(b[0]));
}

TEST_CASE("kit: srgb 색 모드") {
  set_color_mode(ColorMode::Srgb);
  Geo g = box(1, 1, 1, city::brick);
  set_color_mode(ColorMode::Legacy);
  same_geo("srgb_box", g);
}
