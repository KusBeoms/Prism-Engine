#include "prism/kit/samples.hpp"

#include <cmath>
#include <deque>

#include "prism/kit/rng.hpp"

namespace prism::kit {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kFloor = 6;  // 문 높이 5가 들어가는 층고
constexpr double kBlock = 48, kRoad = 12;
constexpr int kGrid = 4;
}  // namespace

Part sample_building(int seed) {
  Mulberry32 r(static_cast<uint32_t>(seed));
  const double w = 4 * js_round(range(r, 4, 6));
  const double d = 4 * js_round(range(r, 3.5, 5));
  const int floors = 2 + static_cast<int>(std::floor(r() * 3));
  const double h = floors * kFloor;
  const Hex wall = pick(r, {city::plaster, city::brick, neutral::bone, neutral::ash});
  const Hex roof_c = pick(r, {city::tile_red, city::tile_blue, neutral::slate});
  enum Roof { Flat, Gable, Tower };
  const Roof roof = pick(r, {Flat, Gable, Tower});

  std::vector<Geo> solid;
  solid.push_back(box(w, h, d, wall));
  solid.push_back(box(2.4, 0.3, 1.6, city::awning, 0, 5, d / 2 + 0.6));
  solid.push_back(panel(4, 5, neutral::wood, 0, 2.5, d / 2 + 0.05));
  for (int f = 1; f < floors; ++f) solid.push_back(box(w + 0.4, 0.4, d + 0.4, neutral::stone, 0, f * kFloor - 0.2));
  if (roof == Flat) solid.push_back(box(w + 0.6, 0.6, d + 0.6, neutral::slate, 0, h));
  if (roof == Gable) solid.push_back(gable(w + 0.8, 3, d + 0.8, roof_c, 0, h));
  if (roof == Tower) {
    solid.push_back(box(w * 0.6, 3, d * 0.6, wall, 0, h));
    solid.push_back(taper(w * 0.7, d * 0.7, 0, 0, 5, roof_c, 0, h + 3));
  }

  std::vector<Geo> win;
  const std::array<std::array<double, 4>, 4> faces = {{
      {0, d / 2, 0, w},
      {0, -d / 2, kPi, w},
      {w / 2, 0, kPi / 2, d},
      {-w / 2, 0, -kPi / 2, d},
  }};
  for (int f = 0; f < floors; ++f) {
    for (const auto& [x, z, ry, len] : faces) {
      const int n = static_cast<int>(std::floor(len / 5));
      for (int i = 0; i < n; ++i) {
        const double s = (i - (n - 1) / 2.0) * 5;
        if (f == 0 && z > 0 && std::abs(s) < 3) continue;  // 문 자리
        const Hex lit = r() < 0.4 ? accent::amber : city::glass;
        const double c = std::cos(ry), sn = std::sin(ry);
        win.push_back(panel(2, 2.6, lit, x + s * c + 0.05 * sn, f * kFloor + 3.6, z - s * sn + 0.05 * c, ry));
      }
    }
  }
  return {merge(solid), merge(win)};
}

Part sample_tree(int kind, int seed) {
  const Hex leaves[] = {accent::green, accent::lime, accent::teal};
  const Hex leaf = leaves[kind], dark = neutral::coal;
  std::vector<Geo> parts;
  parts.push_back(prism(5, kind == 1 ? 0.6 : 0.5, 3, neutral::wood));
  if (kind == 0) {
    const double radii[] = {3, 2.3, 1.6};
    for (int i = 0; i < 3; ++i) {
      Geo c = cone(radii[i], 3.6, leaf, 0, 2 + i * 2, 0, 0, 6);
      parts.push_back(std::move(gradient_y(c, dark, leaf)));
    }
  } else if (kind == 1) {
    Geo a = ico(2.6, 0, leaf, 0, 5, 0);
    Geo b = ico(1.9, 0, accent::lime, 0.8, 6.6, 0.4);
    parts.push_back(std::move(wobble(a, 0.3, seed)));
    parts.push_back(std::move(wobble(b, 0.3, seed + 1)));
  } else {
    parts.push_back(frustum(6, 1.8, 0.9, 4, leaf, 0, 2.4));
    parts.push_back(cone(1.2, 5, accent::green, 0, 6, 0, 0, 6));
  }
  Geo solid = merge(parts);
  speckle(solid, 0.08, seed);
  return {std::move(solid), std::nullopt};
}

Part sample_rock(int seed) {
  Geo g = ico(1.6, 0, neutral::stone, 0, 0.9, 0, 0, 0.6);
  wobble(g, 0.25, seed);
  speckle(g, 0.1, seed);
  return {std::move(g), std::nullopt};
}

Part sample_lamp() {
  const Geo a = prism(6, 0.45, 0.6, neutral::steel), b = prism(6, 0.18, 6.2, neutral::slate),
            c = box(1.4, 0.16, 0.16, neutral::slate), d = taper(1.1, 1.1, 0.5, 0.5, 0.4, neutral::steel);
  const Placed list[] = {{.g = &a}, {.g = &b}, {.g = &c, .x = 0.6, .y = 6.1}, {.g = &d, .x = 1.3, .y = 6.1}};
  return {merge_placed(list), ico(0.28, 0, accent::amber, 1.3, 5.95, 0)};
}

const std::array<Shot, 8> kShots = {{
    {"street", "거리 눈높이", {0, 1.7, 70}, {0, 4, 0}},
    {"crossing", "교차로", {14, 2, 14}, {-30, 3, -30}},
    {"facade", "건물 정면", {-8, 6, 28}, {-24, 8, 8}},
    {"park", "공원 나무", {40, 3, -40}, {70, 2, -70}},
    {"low", "올려다보기", {-20, 1, -6}, {-30, 30, -30}},
    {"oblique", "비스듬한 위", {90, 45, 90}, {0, 0, 0}},
    {"aerial", "조감", {0, 220, 40}, {0, 0, 0}},
    {"horizon", "먼 지평선", {-160, 12, 160}, {60, 10, -60}},
}};

ProvingGround build_proving_ground(int seed) {
  Mulberry32 r(static_cast<uint32_t>(seed));
  std::deque<Geo> store;  // Placed가 가리키는 지오메트리(주소가 바뀌지 않게 deque)
  auto keep = [&](Geo g) -> const Geo* { return &store.emplace_back(std::move(g)); };
  std::vector<Placed> solids, glows, props;
  ProvingGround pg;
  const double span = kGrid * (kBlock + kRoad);
  solids.push_back({.g = keep(box(span + 200, 0.5, span + 200, neutral::stone, 0, -0.5, 0))});
  for (int bx = 0; bx < kGrid; ++bx) {
    for (int bz = 0; bz < kGrid; ++bz) {
      const double cx = (bx - (kGrid - 1) / 2.0) * (kBlock + kRoad), cz = (bz - (kGrid - 1) / 2.0) * (kBlock + kRoad);
      const bool park = bx == kGrid - 1 && bz == 0;
      solids.push_back({.g = keep(box(kBlock, 0.3, kBlock, park ? accent::green : neutral::ash, cx, 0, cz))});
      if (park) {
        for (int i = 0; i < 18; ++i) {
          const Geo* t = keep(sample_tree(i % 3, seed + i).solid);
          // TS 객체 리터럴처럼 x, z, ry 순서로 난수를 뽑는다.
          const double px = cx + (r() - 0.5) * (kBlock - 6);
          const double pz = cz + (r() - 0.5) * (kBlock - 6);
          const double ry = r() * 6.28;
          props.push_back({.g = t, .x = px, .z = pz, .ry = ry});
        }
        continue;
      }
      // 블록 하나에 건물 4채(2×2). 가운데 한 블록은 높은 탑.
      for (int i = 0; i < 4; ++i) {
        const double ox = (i % 2 ? 1 : -1) * kBlock / 4, oz = (i < 2 ? 1 : -1) * kBlock / 4;
        Part p = sample_building(static_cast<int>(std::floor(r() * 1e6)));
        const double s = bx == 1 && bz == 1 && i == 0 ? 2.2 : 1;
        const double ry = pick(r, {0.0, kPi / 2, kPi, -kPi / 2});
        solids.push_back({.g = keep(std::move(p.solid)), .x = cx + ox, .z = cz + oz, .ry = ry, .s = s});
        if (p.glow) glows.push_back({.g = keep(std::move(*p.glow)), .x = cx + ox, .z = cz + oz, .ry = ry, .s = s});
        ++pg.buildings;
      }
      // 가로등
      const int corners[4][2] = {{-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
      for (const auto& [lx, lz] : corners) {
        Part lamp = sample_lamp();
        const double px = cx + lx * (kBlock / 2 + 2), pz = cz + lz * (kBlock / 2 + 2);
        props.push_back({.g = keep(std::move(lamp.solid)), .x = px, .z = pz});
        if (lamp.glow) glows.push_back({.g = keep(std::move(*lamp.glow)), .x = px, .z = pz});
      }
    }
  }
  // 도로 중앙선(가는 판)
  for (int k = 0; k <= kGrid; ++k) {
    const double o = (k - kGrid / 2.0) * (kBlock + kRoad);
    solids.push_back({.g = keep(box(span, 0.05, 0.4, city::awning, 0, 0.01, o))});
    solids.push_back({.g = keep(box(0.4, 0.05, span, city::awning, o, 0.01, 0))});
  }
  solids.push_back({.g = keep(cyl(3, 40, neutral::slate, 0, 0, 0))});
  pg.solid = merge_placed(solids);
  pg.props = merge_placed(props);
  pg.glow = merge_placed(glows);
  return pg;
}

std::array<double, 3> proving_ground_sun(TimeOfDay time) {
  if (time == TimeOfDay::Day) return {80, 140, 60};
  if (time == TimeOfDay::Dusk) return {160, 30, 40};
  return {-60, 120, -80};
}

}  // namespace prism::kit
