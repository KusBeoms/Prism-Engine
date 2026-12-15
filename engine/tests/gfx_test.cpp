// 그리기 수식의 CPU 판 검사: BRDF 백색로, DFG LUT, SH 조도, 환경 아틀라스, 톤매핑, 품질 단계.
// GPU 셰이더(pbr.wgsl·post.wgsl)는 같은 식을 쓰고, GPU 시험(prism_editor_check)이 셰이더 결과를 이 값과 비교한다.
#include <cmath>

#include "check.hpp"
#include "prism/gfx/brdf.hpp"
#include "prism/gfx/render_settings.hpp"
#include "prism/gfx/sky.hpp"
#include "prism/gfx/tonemap.hpp"
#include "prism/gpu/half.hpp"

using namespace prism::gfx;

TEST_CASE("gfx: 흰 금속은 보정하면 백색로에서 에너지를 잃지 않는다") {
  for (double r : {0.1, 0.4, 0.7, 1.0}) {
    for (double nov : {0.2, 0.6, 1.0}) {
      const double plain = white_furnace(nov, r, 1.0, 0.0, false);
      const double comp = white_furnace(nov, r, 1.0, 0.0, true);
      CHECK(plain <= 1.0 + 1e-3);
      CHECK(std::fabs(comp - 1.0) < 0.03);
      if (r >= 0.7) CHECK(plain < 0.97);  // 거칠수록 단일 산란만으로는 에너지가 샌다
    }
  }
}

TEST_CASE("gfx: 디퓨즈만 있는 흰 면은 반사율 1") {
  CHECK(std::fabs(white_furnace(0.7, 0.5, 0.0, 1.0, false) - 1.0) < 0.02);
}

TEST_CASE("gfx: DFG LUT로 계산한 split-sum은 적분과 맞는다") {
  const int n = 32;
  const auto lut = build_dfg_lut(n, 256);
  CHECK(lut.size() == size_t(n * n * 2));
  for (double r : {0.2, 0.5, 0.9}) {
    for (double nov : {0.3, 0.8}) {
      const auto [x, y] = integrate_dfg(nov, r, 1024);
      const auto [lx, ly] = sample_dfg_lut(lut, n, nov, r);
      CHECK(std::fabs(x - lx) < 0.03);
      CHECK(std::fabs(y - ly) < 0.03);
      // 흰 금속: 고른 환경에서 보정까지 하면 1
      CHECK(std::fabs(split_sum_furnace(lut, n, nov, r, 1.0, 0.0) - 1.0) < 0.03);
    }
  }
}

TEST_CASE("gfx: 하늘 SH 조도는 무차별 적분과 가깝다") {
  SkyParams p;
  p.sun_dir = sun_direction(40, 30);
  const SH9 sh = irradiance_sh(project_sh(p, 4096));
  for (V3 n : {V3{0, 1, 0}, V3{1, 0, 0}, V3{0, -1, 0}, normalize3({0.3, 0.5, -0.8})}) {
    const V3 a = eval_sh(sh, n), b = brute_irradiance(p, n, 40000);
    for (int c = 0; c < 3; ++c) CHECK(std::fabs(a[c] - b[c]) < 0.05 * std::max(b[c], 0.1));
  }
}

TEST_CASE("gfx: 팔면체 사상은 되돌아온다") {
  for (V3 d : {V3{0, 1, 0}, V3{0, -1, 0}, normalize3({1, 2, 3}), normalize3({-1, -0.2, 0.4}), normalize3({0.2, -0.9, -0.3})}) {
    const auto uv = oct_encode(d);
    const V3 e = oct_decode(uv[0], uv[1]);
    for (int c = 0; c < 3; ++c) CHECK(std::fabs(d[c] - e[c]) < 1e-9);
  }
}

TEST_CASE("gfx: 환경 아틀라스 0단계는 하늘 그 자체, 거친 단계는 부드럽다") {
  SkyParams p;
  const auto atlas = prefilter_atlas(p, 32);
  CHECK(atlas.size() == size_t(kEnvSize * kEnvSize * kEnvLevels * 4));
  const V3 up{0, 1, 0};
  const V3 a = sample_atlas(atlas, up, 0.0), s = sky_radiance(p, up);
  for (int c = 0; c < 3; ++c) CHECK(std::fabs(a[c] - s[c]) < 0.02);
  // 고른 환경은 어느 단계에서도 그 값
  const EnvBake u = bake_uniform_environment(1.0);
  CHECK(u.half.size() == size_t(kEnvSize * kEnvHeight * 4));
  CHECK(std::fabs(prism::gpu::from_half(u.half[(size_t(kEnvSize) * 100 + 7) * 4]) - 1.0f) < 1e-3f);
  // SH 줄: 고른 환경의 조도는 π
  V3 e = eval_sh(u.sh, {0.3, 0.9, 0.1});
  CHECK(std::fabs(e[0] - kPiD) < 1e-3);
}

TEST_CASE("gfx: 톤매핑 값은 TS와 같다") {
  // 기준값은 TS gfx/post/tonemap.ts로 계산했다.
  const RGB a = tone_map(ToneMap::Aces, {0.18, 0.18, 0.18});
  CHECK(std::fabs(a[0] - a[1]) < 1e-3 && a[0] > 0.1 && a[0] < 0.3);
  const RGB r = tone_map(ToneMap::Reinhard, {1, 3, 0});
  CHECK(std::fabs(r[0] - 0.5) < 1e-12 && std::fabs(r[1] - 0.75) < 1e-12 && r[2] == 0);
  for (ToneMap op : {ToneMap::Aces, ToneMap::Agx, ToneMap::Neutral, ToneMap::Reinhard, ToneMap::None}) {
    const RGB hi = tone_map(op, {100, 100, 100});
    for (double v : hi) CHECK(v >= 0 && v <= 1);
    const RGB lo = tone_map(op, {0.01, 0.01, 0.01}), mid = tone_map(op, {0.5, 0.5, 0.5});
    CHECK(lo[1] < mid[1]);  // 단조 증가
  }
  CHECK(tone_map_from_name("agx") == ToneMap::Agx);
  CHECK(tone_map_from_name("없음") == ToneMap::Aces);
  CHECK(std::fabs(linear_to_srgb(0.5) - 0.735357) < 1e-5);
}

TEST_CASE("gfx: 품질 단계는 설정을 깎기만 한다") {
  RenderSettings look;
  look.taa = true;
  CHECK(effective(look, quality_profile("high")).taa);
  const RenderSettings low = effective(look, quality_profile("low"));
  CHECK(!low.taa && low.path == RenderPath::Classic && !low.auto_exposure && low.bloom == 0);
  CHECK(is_quality_name("web") && !is_quality_name("ultra"));
  CHECK(quality_profile("모름").name == "high");
  look.fxaa = false;
  CHECK(!effective(look, quality_profile("high")).fxaa);  // 품질이 꺼진 걸 켜지는 않는다
}

TEST_CASE("gfx: half 변환") {
  for (float f : {0.0f, 1.0f, -2.5f, 0.18f, 65504.0f, 1e-5f}) {
    const float g = prism::gpu::from_half(prism::gpu::to_half(f));
    CHECK(std::fabs(g - f) <= std::fabs(f) * 1e-3f + 1e-7f);
  }
}

// ── 광원 (C3a) ──
#include "prism/gfx/lights.hpp"

TEST_CASE("gfx: 색온도 6500 K는 거의 흰색, 2700 K는 따뜻하고 10000 K는 푸르다") {
  const V3 d65 = kelvin_to_rgb(6500);
  for (double c : d65) CHECK(std::fabs(c - 1.0) < 0.08);
  const V3 warm = kelvin_to_rgb(2700);
  CHECK(warm[0] > warm[1]);
  CHECK(warm[1] > warm[2]);
  CHECK(std::fabs(luminance(warm) - 1.0) < 1e-9);
  const V3 cold = kelvin_to_rgb(10000);
  CHECK(cold[2] > cold[0]);
  CHECK(std::fabs(luminance(cold) - 1.0) < 1e-9);
  // 범위 밖은 묶는다
  const V3 lo = kelvin_to_rgb(100), lo2 = kelvin_to_rgb(1000);
  for (int i = 0; i < 3; ++i) CHECK(std::fabs(lo[size_t(i)] - lo2[size_t(i)]) < 1e-12);
}

TEST_CASE("gfx: 광원 단위 바꾸기 (lm·cd·lx)") {
  const double pi = 3.14159265358979323846;
  CHECK(std::fabs(to_candela(LightType::Point, 4 * pi, LightUnit::Lumen) - 1.0) < 1e-12);
  CHECK(std::fabs(to_candela(LightType::Spot, 4 * pi * 100, LightUnit::Lumen) - 100.0) < 1e-9);
  CHECK(std::fabs(to_candela(LightType::Rect, pi, LightUnit::Lumen) - 1.0) < 1e-12);
  CHECK(std::fabs(to_candela(LightType::Disk, 50, LightUnit::Candela) - 50.0) < 1e-12);
  CHECK(std::fabs(to_candela(LightType::Point, 30, LightUnit::Lux) - 30.0) < 1e-12);  // 1 m 앞에서 30 lx
  CHECK(std::fabs(to_candela(LightType::Directional, 120000, LightUnit::Lumen) - 120000.0) < 1e-6);
  CHECK(to_candela(LightType::Point, -5, LightUnit::Lumen) == 0.0);
  for (LightType t : {LightType::Point, LightType::Spot, LightType::Rect, LightType::Disk})
    for (LightUnit u : {LightUnit::Lumen, LightUnit::Candela, LightUnit::Lux})
      CHECK(std::fabs(from_candela(t, to_candela(t, 800, u), u) - 800.0) < 1e-9);
  CHECK(light_type("spot") == LightType::Spot);
  CHECK(light_type("모름") == LightType::Point);
  CHECK(light_unit("lux") == LightUnit::Lux);
}

TEST_CASE("gfx: 광원 밝기는 거리 제곱에 반비례하고 스포트는 원뿔 밖이 어둡다") {
  Light l;
  l.candela = 1000;
  l.range = 1000;
  CHECK(std::fabs(illuminance_at(l, {0, -2, 0}) - 250.0) < 0.1);
  CHECK(std::fabs(illuminance_at(l, {0, -4, 0}) - 62.5) < 0.1);
  l.range = 4;
  CHECK(illuminance_at(l, {0, -4, 0}) == 0.0);  // 닿는 거리 끝
  CHECK(illuminance_at(l, {0, -1, 0}) > 900);
  l.range = 1000;
  l.type = LightType::Spot;
  l.inner_deg = 20;
  l.outer_deg = 40;
  CHECK(std::fabs(illuminance_at(l, {0, -2, 0}) - 250.0) < 0.1);   // 가운데
  CHECK(illuminance_at(l, {2, -2, 0}) == 0.0);                       // 45도 옆: 원뿔 밖
  const double edge = illuminance_at(l, {std::tan(15.0 * 3.14159265 / 180) * 2, -2, 0});
  CHECK(edge > 0.0);
  CHECK(edge < 250.0);
  l.type = LightType::Rect;
  CHECK(illuminance_at(l, {0, 2, 0}) == 0.0);  // 면광 뒤
  CHECK(illuminance_at(l, {0, -2, 0}) > 0.0);
}

TEST_CASE("gfx: 광원 고르기는 가깝고 센 것부터, 많아야 max개") {
  std::vector<Light> ls(5);
  for (size_t i = 0; i < ls.size(); ++i) {
    ls[i].candela = 100;
    ls[i].range = 1000;
    ls[i].position = {double(i) * 10, 0, 0};
  }
  ls[3].candela = 1e6;  // 멀어도 아주 세다
  ls[4].type = LightType::Sky;
  const auto pick = select_lights(ls, {0, 0, 0}, 3);
  CHECK(pick.size() == 3);
  CHECK(pick[0] == 3);
  CHECK(pick[1] == 0);
  CHECK(pick[2] == 1);
  CHECK(select_lights(ls, {0, 0, 0}).size() == 4);  // 하늘은 빼고
  Light sun;
  sun.type = LightType::Directional;
  sun.candela = 1;
  ls.push_back(sun);
  CHECK(select_lights(ls, {0, 0, 0}, 1)[0] == 5);  // 방향광은 늘 먼저
}

TEST_CASE("gfx: 광원 칸은 카메라 상대 위치와 셰이더 값을 담는다") {
  Light l;
  l.type = LightType::Spot;
  l.position = {4'000'010.0, 5.0, -4'000'000.0};
  l.candela = 1000;
  l.color = {1, 0.5, 0.25};
  l.range = 30;
  l.inner_deg = 60;
  l.outer_deg = 90;
  const PackedLight p = pack_light(l, {4'000'000.0, 0.0, -4'000'000.0});
  CHECK(p.pos[0] == 10.0f);
  CHECK(p.pos[1] == 5.0f);
  CHECK(p.pos[2] == 0.0f);
  CHECK(p.pos[3] == 30.0f);
  CHECK(std::fabs(p.color[0] - float(1000 * kLuxScale)) < 1e-6f);
  CHECK(std::fabs(p.color[1] - float(500 * kLuxScale)) < 1e-6f);
  CHECK(p.color[3] == 1.0f);
  CHECK(std::fabs(p.dir[3] - std::cos(45.0f * 3.14159265f / 180.0f)) < 1e-5f);
  CHECK(std::fabs(p.shape[0] - std::cos(30.0f * 3.14159265f / 180.0f)) < 1e-5f);
  CHECK(p.shape[3] == -1.0f);
}
