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
