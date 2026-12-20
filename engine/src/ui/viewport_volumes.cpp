// 3D 뷰의 구역 표시 (C4b 221·C4c 186): 후처리 구역은 상자 선으로 그린다 (고르면 밝게, 섞이는 거리는 바깥 옅은 상자).
// 카메라가 들어간 구역은 노랗게. 프로브 볼륨은 청록 상자, 고르면 프로브 자리마다 작은 십자.
// 날씨 구역(자연현상 1단계)은 하늘색 상자, 카메라가 들어가면 노랗게. 입자 방출기(2단계)는 주황 모양과 나오는 쪽 선.
// 값 고치기는 인스펙터(scene.set post_volume·probe_volume)와 MCP가 같은 길이다.
#include <algorithm>
#include <array>

#include "prism/editor/fx.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/particles.hpp"
#include "prism/editor/post_volumes.hpp"
#include "prism/editor/probe_volumes.hpp"
#include "prism/editor/water.hpp"
#include "prism/editor/weather_zones.hpp"
#include "prism/ui/viewport.hpp"

namespace prism::ui {
namespace {

constexpr ImU32 kVolume = IM_COL32(150, 120, 255, 120);
constexpr ImU32 kVolumeSel = IM_COL32(190, 160, 255, 255);
constexpr ImU32 kVolumeIn = IM_COL32(255, 210, 90, 220);
constexpr ImU32 kProbe = IM_COL32(80, 210, 200, 140);
constexpr ImU32 kProbeSel = IM_COL32(120, 240, 230, 255);
constexpr ImU32 kWeather = IM_COL32(110, 170, 255, 120);
constexpr ImU32 kWeatherSel = IM_COL32(150, 200, 255, 255);
constexpr ImU32 kEmitter = IM_COL32(255, 160, 70, 150);
constexpr ImU32 kEmitterSel = IM_COL32(255, 190, 110, 255);
constexpr ImU32 kWater = IM_COL32(80, 170, 255, 150);
constexpr ImU32 kWaterSel = IM_COL32(130, 200, 255, 255);
constexpr ImU32 kFire = IM_COL32(255, 90, 60, 150);
constexpr ImU32 kFireSel = IM_COL32(255, 130, 100, 255);
constexpr int kProbeMarksMax = 1024;  // 이보다 많으면 프로브 자리 십자는 안 그린다

}  // namespace

void Viewport::draw_box_lines(ImDrawList* dl, const xf::Affine& world, DVec3 half, ImU32 color, float thickness) const {
  std::array<DVec3, 8> c;
  for (int i = 0; i < 8; ++i)
    c[size_t(i)] = world.point({(i & 1) ? half.x : -half.x, (i & 2) ? half.y : -half.y, (i & 4) ? half.z : -half.z});
  static constexpr int kEdges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3},
                                        {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
  for (const auto& e : kEdges) draw_line(dl, c[size_t(e[0])], c[size_t(e[1])], color, thickness);
}

void Viewport::volume_draw(ImDrawList* dl) {
  const auto& sel = ed_.selection();
  const DVec3 eye = camera_.eye();
  for (const editor::PostVolume& v : editor::post_volumes(ed_.scene())) {
    if (!node_visible(v.id)) continue;
    const bool on = std::find(sel.begin(), sel.end(), v.id) != sel.end();
    const bool in = editor::post_volume_weight(v, eye) > 0;
    if (v.unbound) {
      // 어디서나 먹는 구역: 가운데 작은 상자만
      draw_box_lines(dl, v.world, {0.5, 0.5, 0.5}, on ? kVolumeSel : kVolume, on ? 2.0f : 1.0f);
      continue;
    }
    draw_box_lines(dl, v.world, v.half, in ? kVolumeIn : on ? kVolumeSel : kVolume, on ? 2.0f : 1.2f);
    if (on && v.blend > 0) {
      // 섞이는 거리: 노드 크기로 나눠 노드 안 길이로 (대략)
      const xf::Affine& w = v.world;
      const double sx = std::max(1e-6, xf::length(w.vector({1, 0, 0})));
      const double sy = std::max(1e-6, xf::length(w.vector({0, 1, 0})));
      const double sz = std::max(1e-6, xf::length(w.vector({0, 0, 1})));
      draw_box_lines(dl, w, {v.half.x + v.blend / sx, v.half.y + v.blend / sy, v.half.z + v.blend / sz},
                     (kVolumeSel & 0x00FFFFFF) | 0x50000000, 1.0f);
    }
  }
  // 날씨 구역: 범위 상자, 고르면 섞이는 거리까지
  for (const editor::WeatherZone& z : editor::weather_zones(ed_.scene())) {
    if (!node_visible(z.id)) continue;
    const bool on = std::find(sel.begin(), sel.end(), z.id) != sel.end();
    const bool in = editor::weather_zone_weight(z, eye) > 0;
    draw_box_lines(dl, z.world, z.half, in ? kVolumeIn : on ? kWeatherSel : kWeather, on ? 2.0f : 1.2f);
    if (on && z.blend > 0) {
      const xf::Affine& w = z.world;
      const double sx = std::max(1e-6, xf::length(w.vector({1, 0, 0})));
      const double sy = std::max(1e-6, xf::length(w.vector({0, 1, 0})));
      const double sz = std::max(1e-6, xf::length(w.vector({0, 0, 1})));
      draw_box_lines(dl, w, {z.half.x + z.blend / sx, z.half.y + z.blend / sy, z.half.z + z.blend / sz},
                     (kWeatherSel & 0x00FFFFFF) | 0x50000000, 1.0f);
    }
  }
  // 입자 방출기: 나오는 자리 모양과 나오는 쪽 (빠르기 × 1초 길이)
  for (const editor::ParticleEmitter& e : editor::particle_emitters(ed_.scene())) {
    if (!node_visible(e.id)) continue;
    const bool on = std::find(sel.begin(), sel.end(), e.id) != sel.end();
    const ImU32 col = on ? kEmitterSel : kEmitter;
    const float th = on ? 2.0f : 1.2f;
    const gfx::ParticleParams& p = e.params;
    const DVec3 half{std::max(0.05, p.shape_size[0] * 0.5), std::max(0.05, p.shape_size[1] * 0.5),
                     std::max(0.05, p.shape_size[2] * 0.5)};
    if (p.shape == gfx::EmitShape::Point) {
      draw_box_lines(dl, e.world, {0.1, 0.1, 0.1}, col, th);
    } else if (p.shape == gfx::EmitShape::Disc) {
      draw_box_lines(dl, e.world, {half.x, 0.01, half.z}, col, th);
    } else {
      draw_box_lines(dl, e.world, half, col, th);
    }
    const DVec3 d{p.direction[0], p.direction[1], p.direction[2]};
    const double len = std::max(0.5, std::min(20.0, p.speed));
    const DVec3 tip = e.world.point(d * (len / std::max(1e-9, xf::length(d))));
    draw_line(dl, e.world.t, tip, col, th);
  }
  // 물 (자연현상 7단계): 판 물의 테두리와 흐름 쪽 (바다는 끝이 없어 고를 때만 노드 둘레 10 m 표시)
  for (const editor::WaterBody& b : editor::water_bodies(ed_.scene())) {
    if (!node_visible(b.id)) continue;
    const bool on = std::find(sel.begin(), sel.end(), b.id) != sel.end();
    const ImU32 col = on ? kWaterSel : kWater;
    if (b.params.kind == gfx::WaterKind::Ocean) {
      if (!on) continue;
      xf::Affine flat;
      flat.t = b.world.t;
      draw_box_lines(dl, flat, {10, 0.01, 10}, col, 2.0f);
      continue;
    }
    draw_box_lines(dl, b.world, {0.5, 0.005, 0.5}, col, on ? 2.0f : 1.2f);
    if (b.params.flow_speed > 0) draw_line(dl, b.world.t, b.world.point({0, 0, -0.45}), col, on ? 2.0f : 1.2f);
  }
  // 불 영역 (자연현상 9단계): 판 테두리, 고르면 타는 칸을 작은 네모로
  for (const editor::FireArea& a : editor::fire_areas(ed_.scene())) {
    if (!node_visible(a.id)) continue;
    const bool on = std::find(sel.begin(), sel.end(), a.id) != sel.end();
    draw_box_lines(dl, a.world, {0.5, 0.005, 0.5}, on ? kFireSel : kFire, on ? 2.0f : 1.2f);
    if (!on) continue;
    auto it = ed_.fx.fires.find(a.id);
    if (it == ed_.fx.fires.end()) continue;
    const gfx::FireGrid& g = it->second.grid;
    int drawn = 0;
    for (int z = 0; z < g.nz() && drawn < 512; ++z)
      for (int x = 0; x < g.nx() && drawn < 512; ++x)
        if (g.state(x, z) == gfx::FireGrid::kBurning) {
          xf::Affine c;
          c.t = editor::fire_cell_center(a, x, z);
          draw_box_lines(dl, c, {a.cell_size * 0.3, 0.01, a.cell_size * 0.3}, IM_COL32(255, 200, 60, 230), 1.0f);
          ++drawn;
        }
  }
  // 프로브 볼륨 (186): 범위 상자, 고르면 프로브 자리
  const std::vector<editor::ProbeVolume> probes = editor::probe_volumes(ed_.scene());
  for (size_t i = 0; i < probes.size(); ++i) {
    const editor::ProbeVolume& v = probes[i];
    if (!node_visible(v.id)) continue;
    const bool on = std::find(sel.begin(), sel.end(), v.id) != sel.end();
    xf::Affine box;
    box.t = v.center;
    // 쓰는 것은 첫째뿐: 나머지는 옅게
    const ImU32 col = on ? kProbeSel : i == 0 ? kProbe : (kProbe & 0x00FFFFFF) | 0x40000000;
    draw_box_lines(dl, box, {v.size.x * 0.5, v.size.y * 0.5, v.size.z * 0.5}, col, on ? 2.0f : 1.2f);
    if (!on) continue;
    const gfx::ProbeGrid g = editor::probe_grid(v);
    const int total = gfx::probe_total(g);
    if (total > kProbeMarksMax) continue;
    const double r = std::clamp(std::min({g.spacing[0], g.spacing[1], g.spacing[2]}) * 0.12, 0.05, 0.5);
    for (int k = 0; k < total; ++k) {
      const gfx::V3 p = gfx::probe_position(g, k);
      const DVec3 c{p[0], p[1], p[2]};
      draw_line(dl, c - DVec3{r, 0, 0}, c + DVec3{r, 0, 0}, kProbeSel, 1.0f);
      draw_line(dl, c - DVec3{0, r, 0}, c + DVec3{0, r, 0}, kProbeSel, 1.0f);
      draw_line(dl, c - DVec3{0, 0, r}, c + DVec3{0, 0, r}, kProbeSel, 1.0f);
    }
  }
}

}  // namespace prism::ui
