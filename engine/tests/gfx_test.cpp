// 그리기 수식의 CPU 판 검사: BRDF 백색로, DFG LUT, SH 조도, 환경 아틀라스, 톤매핑, 품질 단계.
// GPU 셰이더(pbr.wgsl·post.wgsl)는 같은 식을 쓰고, GPU 시험(prism_editor_check)이 셰이더 결과를 이 값과 비교한다.
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include "check.hpp"
#include "prism/gfx/blend_order.hpp"
#include "prism/gfx/brdf.hpp"
#include "prism/gfx/culling.hpp"
#include "prism/gfx/probes.hpp"
#include "prism/gfx/raytrace.hpp"
#include "prism/shaders/prism_shaders.hpp"
#include "prism/gfx/render_settings.hpp"
#include "prism/gfx/sky.hpp"
#include "prism/gfx/tonemap.hpp"
#include "prism/gfx/shadows.hpp"
#include "prism/gpu/half.hpp"

using namespace prism::gfx;
using prism::DVec3;
using prism::Vec3;
using prism::Vec4;
using prism::normalize;
using prism::to_float;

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
#include "prism/gfx/local_shadows.hpp"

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

TEST_CASE("gfx: 그림자 단계 나누기는 늘어나고 마지막이 그림자 거리다") {
  for (double split : {0.0, 0.5, 1.0}) {
    const auto s = cascade_splits(0.1, 200, 4, split);
    for (int i = 1; i < 4; ++i) CHECK(s[size_t(i)] > s[size_t(i - 1)]);
    CHECK(std::fabs(s[3] - 200) < 1e-9);
  }
  // 로그 쪽이 가까운 단계를 더 짧게 자른다
  CHECK(cascade_splits(0.1, 200, 4, 1.0)[0] < cascade_splits(0.1, 200, 4, 0.0)[0]);
  CHECK(std::fabs(cascade_splits(0.1, 200, 1, 0.75)[0] - 200) < 1e-9);
}

TEST_CASE("gfx: 점·스포트·면광 그림자 칸은 겹치지 않고, 행렬이 셰이더와 같은 자리에 쓴다") {
  std::vector<Light> lights;
  for (int i = 0; i < 8; ++i) {
    Light l;
    l.type = i % 4 == 0 ? LightType::Point : i % 4 == 1 ? LightType::Spot : i % 4 == 2 ? LightType::Rect : LightType::Disk;
    l.range = 10;
    l.outer_deg = i == 1 ? 60 : 150;  // 좁은 스포트는 칸 하나, 넓은 것은 큐브
    l.shadow_resolution = i < 3 ? 4096 : 1024;
    lights.push_back(l);
  }
  for (uint32_t max_h : {8192u, 4096u, 1024u, 256u}) {
    const LocalShadowPlan plan = plan_local_shadows(lights, 2048, max_h, 2048);
    CHECK(plan.height <= max_h);
    CHECK(!plan.faces.empty());
    for (size_t i = 0; i < plan.faces.size(); ++i) {
      const LocalShadowFace& a = plan.faces[i];
      CHECK(a.size >= uint32_t(kLocalShadowMinTile) && a.x + a.size <= 2048 && a.y + a.size <= plan.height);
      for (size_t j = i + 1; j < plan.faces.size(); ++j) {
        const LocalShadowFace& b = plan.faces[j];
        CHECK((a.x + a.size <= b.x || b.x + b.size <= a.x || a.y + a.size <= b.y || b.y + b.size <= a.y));
      }
      // 면 축 위 점은 칸 한가운데, 가로로 기운 점은 셰이더 식(tan × cot × 반 칸)만큼 옆에 찍힌다
      const Light& l = lights[size_t(a.light)];
      const auto [u, v, w] = local_shadow_axes(l, a.face);
      const prism::Mat4 m = local_shadow_matrix(l, a, a.x, a.y + 512, 2048, 8192);
      const Vec3 p = w * 4.0f + u * 1.0f + v * 0.5f;
      const Vec4 c = m * Vec4{p.x, p.y, p.z, 1};
      const float px = (c.x / c.w * 0.5f + 0.5f) * 2048, py = (0.5f - c.y / c.w * 0.5f) * 8192;
      const float half = 0.5f * a.cot * float(a.size);
      CHECK(std::fabs(px - (float(a.x) + float(a.size) * 0.5f + 0.25f * half)) < 0.05f);
      CHECK(std::fabs(py - (float(a.y + 512) + float(a.size) * 0.5f + 0.125f * half)) < 0.05f);
      CHECK(std::fabs(c.w - 4.0f) < 1e-4f);
      CHECK(local_shadow_sees(l, a, w * 4.0f, 0.1f));
      CHECK(!local_shadow_sees(l, a, w * -4.0f, 0.1f));
      CHECK(!local_shadow_sees(l, a, w * 40.0f, 0.1f));
    }
  }
  CHECK(plan_local_shadows({}, 2048, 4096, 1024).faces.empty());
  RenderSettings s;
  CHECK(effective(s, quality_profile("low")).local_shadows == 0);
  CHECK(effective(s, quality_profile("web")).local_shadows == 4);
}

TEST_CASE("gfx: 그림자 단계는 보이는 점을 제 칸 안에 넣고, 빛에 가까울수록 깊이가 크다") {
  CascadeInput in;
  in.eye = {4'000'000.0, 30.0, -4'000'000.0};
  in.forward = normalize(Vec3{0.3f, -0.4f, -1.0f});
  in.fov_y = 1.0f;
  in.aspect = 1.6f;
  in.near_plane = 0.1f;
  in.to_light = normalize(Vec3{0.5f, 0.8f, 0.3f});
  in.distance = 200;
  in.count = 4;
  in.tile = 1024;
  const CascadeSet set = compute_cascades(in);
  CHECK(set.count == 4);
  const Vec3 fwd = in.forward;
  const Vec3 right = normalize(Vec3{-fwd.z, 0, fwd.x});
  const Vec3 up{right.y * fwd.z - right.z * fwd.y, right.z * fwd.x - right.x * fwd.z, right.x * fwd.y - right.y * fwd.x};
  const float ty = std::tan(0.5f), tx = ty * 1.6f;
  int checked = 0;
  for (float d : {0.5f, 3.0f, 12.0f, 40.0f, 90.0f, 150.0f, 199.0f})
    for (float sx : {-0.95f, 0.0f, 0.95f})
      for (float sy : {-0.95f, 0.0f, 0.95f}) {
        Vec3 dir{fwd.x + right.x * sx * tx + up.x * sy * ty, fwd.y + right.y * sx * tx + up.y * sy * ty,
                 fwd.z + right.z * sx * tx + up.z * sy * ty};
        dir = normalize(dir);
        const Vec3 p{dir.x * d, dir.y * d, dir.z * d};
        int ci = 0;
        while (ci < 3 && d >= set.splits[size_t(ci)]) ++ci;
        const Vec4 s = set.sample[size_t(ci)] * Vec4{p.x, p.y, p.z, 1};
        const float lo_x = float(ci % 2) * 1024, lo_y = float(ci / 2) * 1024;
        CHECK(s.x >= lo_x);
        CHECK(s.x < lo_x + 1024);
        CHECK(s.y >= lo_y);
        CHECK(s.y < lo_y + 1024);
        CHECK(s.z > 0);
        CHECK(s.z < 1);
        // 그리기 행렬과 같은 픽셀 (NDC → 픽셀, y는 아래로)
        const Vec4 c = set.raster[size_t(ci)] * Vec4{p.x, p.y, p.z, 1};
        CHECK(std::fabs((c.x + 1) * 0.5f * 2048 - s.x) < 0.05f);
        CHECK(std::fabs((1 - c.y) * 0.5f * 2048 - s.y) < 0.05f);
        CHECK(std::fabs(c.z - s.z) < 1e-6f);
        // 빛 쪽으로 1 m 옮긴 점은 더 깊다 (빛에 가깝다)
        const Vec4 n = set.sample[size_t(ci)] * Vec4{p.x + in.to_light.x, p.y + in.to_light.y, p.z + in.to_light.z, 1};
        CHECK(n.z > s.z);
        ++checked;
      }
  CHECK(checked == 63);
  // 텍셀은 가까운 단계가 더 촘촘하다
  for (int i = 1; i < 4; ++i) CHECK(set.texel[size_t(i)] > set.texel[size_t(i - 1)]);
}

TEST_CASE("gfx: 카메라가 조금 움직여도 월드 한 점의 그림자 텍셀 소수부는 그대로다 (떨림 없음)") {
  CascadeInput in;
  in.eye = {100.0, 20.0, 50.0};
  in.forward = normalize(Vec3{0, -0.3f, -1});
  in.to_light = normalize(Vec3{0.2f, 1, 0.4f});
  in.distance = 120;
  in.count = 2;
  const CascadeSet a = compute_cascades(in);
  const DVec3 world{103.0, 0.0, 30.0};
  auto px = [&](const CascadeSet& s, DVec3 eye) {
    const Vec3 p = to_float(world - eye);
    return s.sample[0] * Vec4{p.x, p.y, p.z, 1};
  };
  const Vec4 pa = px(a, in.eye);
  in.eye = {100.37, 20.0, 49.81};  // 옆으로 조금 (돌지 않음)
  const CascadeSet b = compute_cascades(in);
  CHECK(std::fabs(a.radius[0] - b.radius[0]) < 1e-6f);
  const Vec4 pb = px(b, in.eye);
  auto frac = [](float v) { return v - std::floor(v); };
  CHECK(std::fabs(frac(pa.x) - frac(pb.x)) < 0.02f);
  CHECK(std::fabs(frac(pa.y) - frac(pb.y)) < 0.02f);
}

TEST_CASE("gfx: 그림자 깊이를 두 칸으로 나눴다 합치면 거의 그대로다") {
  for (float d : {0.0f, 0.1234567f, 0.5f, 0.999f}) {
    const auto e = encode_shadow_depth(d);
    CHECK(std::fabs(e[0] + e[1] / 1024.0f - d) < 1e-6f);
  }
}

TEST_CASE("gfx: 해가 높으면 한낮 하늘, 지면 노을, 지평선 아래면 달빛과 밤하늘 (184)") {
  using namespace prism::gfx;
  // 한낮은 예전 하늘과 같다 (기본 해 높이 53도)
  const SkyParams day = sky_for_sun(53, 59);
  const SkyParams base;
  CHECK(day.zenith == base.zenith);
  CHECK(day.horizon == base.horizon);
  const DirectLight noon = direct_light(53, 59);
  CHECK(!noon.moon);
  CHECK(std::string(noon.phase) == "day");
  CHECK(std::abs(noon.color[0] - 1.0) < 1e-9);
  const V3 d = sun_direction(53, 59);
  for (size_t i = 0; i < 3; ++i) CHECK(std::abs(noon.dir[i] - d[i]) < 1e-12);
  // 노을: 지평선이 붉고 해 빛도 붉다
  const SkyParams dusk = sky_for_sun(2, 59);
  CHECK(dusk.horizon[0] > dusk.horizon[2] * 2);
  const DirectLight low = direct_light(3, 59);
  CHECK(std::string(low.phase) == "dusk");
  CHECK(low.color[0] > low.color[2] * 2);
  // 밤: 달이 해 반대쪽 하늘에 뜨고, 빛은 어둡고 푸르다. 하늘도 아주 어둡다
  const DirectLight night = direct_light(-30, 59);
  CHECK(night.moon);
  CHECK(std::string(night.phase) == "night");
  CHECK(night.dir[1] > 0.4);
  const V3 sun = sun_direction(-30, 59);
  CHECK(night.dir[0] * sun[0] + night.dir[2] * sun[2] < 0);  // 수평으로는 반대쪽
  CHECK(night.color[2] > night.color[0]);
  CHECK(night.color[2] < 0.05);
  const SkyParams dark = sky_for_sun(-30, 59);
  CHECK(dark.zenith[2] < 0.02);
  CHECK(dark.sun_dir == night.dir);  // 밤 무리는 달 둘레
}

TEST_CASE("gfx: 컬링은 화면 밖과 가리개 뒤만 빼고, 애매하면 그린다 (429)") {
  prism::Camera cam;
  cam.eye = {1000000.0, 0, 5000000.0};  // 먼 곳에서도 카메라 상대로 잰다
  cam.target = cam.eye + DVec3{0, 0, -1};
  Culler c;
  c.begin(cam, 16.0f / 9.0f, true, 160, 90);
  auto at = [&](double x, double y, double z) { return cam.eye + DVec3{x, y, z}; };
  CHECK(c.test(at(0, 0, -20), 1) == Culler::Result::Visible);
  CHECK(c.test(at(0, 0, 20), 1) == Culler::Result::Frustum);    // 뒤
  CHECK(c.test(at(500, 0, -20), 1) == Culler::Result::Frustum);  // 옆
  CHECK(c.test(at(0, 0, 1), 2) == Culler::Result::Visible);      // 눈을 감싸는 구
  CHECK(c.test(at(22, 0, -20), 5) == Culler::Result::Visible);   // 가장자리에 걸침
  // 앞 10 m에 벽 (가로 10, 세로 8, 두께 1)
  std::array<DVec3, 8> box;
  for (int i = 0; i < 8; ++i) box[size_t(i)] = at((i & 1) ? 5 : -5, (i & 2) ? 4 : -4, (i & 4) ? -10 : -11);
  c.add_box(box);
  CHECK(c.occluders() == 1);
  CHECK(c.depth_at(80, 45) < 12.0f);
  CHECK(c.test(at(0, 0, -40), 2) == Culler::Result::Occluded);   // 벽 뒤
  CHECK(c.test(at(0, 0, -5), 1) == Culler::Result::Visible);     // 벽 앞
  CHECK(c.test(at(0, 0, -40), 40) == Culler::Result::Visible);   // 벽보다 큰 것
  CHECK(c.test(at(60, 0, -80), 2) == Culler::Result::Visible);   // 벽 옆으로 보임
  // 가림을 끄면 절두체만
  c.begin(cam, 16.0f / 9.0f, false);
  c.add_box(box);
  CHECK(c.occluders() == 0);
  CHECK(c.test(at(0, 0, -40), 2) == Culler::Result::Visible);
  // 직교(평면도)는 절두체만 쓴다
  cam.ortho = true;
  c.begin(cam, 1.0f, true);
  CHECK(!c.occlusion());
}

#include "prism/gfx/atmosphere.hpp"

TEST_CASE("gfx: 물리 하늘은 천정이 파랗고, 해가 낮으면 지평선 쪽 직사광이 붉어진다 (218)") {
  using namespace prism::gfx;
  const AtmoParams p;
  const auto tr = transmittance_lut(p);
  CHECK(tr.size() == size_t(kTransW * kTransH * 3));
  for (float v : tr) CHECK((v >= 0.0f && v <= 1.0f + 1e-5f));
  // 한낮: 천정은 파랑이 빨강보다 세다
  const Atmosphere noon = build_atmosphere(sun_direction(53, 0), {1, 1, 1}, p);
  CHECK(noon.lut.size() == size_t(kSkyViewW * kSkyViewH * 3));
  const V3 z = noon.radiance({0, 1, 0});
  CHECK(z[2] > z[0] * 1.5);
  // 해질녘: 해 빛이 붉고 약해진다
  const Atmosphere dusk = build_atmosphere(sun_direction(2, 0), {1, 1, 1}, p);
  const V3 dn = noon.direct(), dd = dusk.direct();
  CHECK(dd[0] > dd[2] * 2);
  CHECK(dd[2] < dn[2]);
  // 해 쪽 지평선은 반대쪽 지평선보다 밝다 (빛무리)
  const V3 sun = sun_direction(2, 0);
  const V3 toward = normalize3({sun[0], 0.02, sun[2]}), away = normalize3({-sun[0], 0.02, -sun[2]});
  CHECK(dusk.radiance(toward)[0] > dusk.radiance(away)[0]);
  // 땅 아래는 하늘보다 어둡고 음수가 아니다
  const V3 g = noon.radiance({0, -1, 0});
  for (int c = 0; c < 3; ++c) CHECK(g[c] >= 0);
  // LUT 좌표: 해 방향은 u=0, 반대는 u=1
  const auto u0 = sky_view_uv(normalize3({sun[0], 0.3, sun[2]}), sun);
  const auto u1 = sky_view_uv(normalize3({-sun[0], 0.3, -sun[2]}), sun);
  CHECK(u0[0] < 0.05);
  CHECK(u1[0] > 0.95);
  // 공기 원근의 소광은 파랑이 빨강보다 크다
  const V3 ext = ground_extinction(p);
  CHECK(ext[2] > ext[0]);
}

TEST_CASE("gfx: 해·달 원반은 낮을수록 붉고, 원반 안에서도 아래쪽이 더 붉다") {
  using namespace prism::gfx;
  constexpr double deg = 3.14159265358979323846 / 180;
  const AtmoParams p;
  const V3 high = disc_transmittance(60 * deg, p), low = disc_transmittance(2 * deg, p), set = disc_transmittance(0, p);
  CHECK(high[2] > 0.6);
  CHECK(high[0] < 1);
  for (size_t c = 0; c < 3; ++c) {
    CHECK(low[c] < high[c]);
    CHECK(set[c] < low[c]);
    CHECK(set[c] > 0);
  }
  CHECK(low[0] > low[1]);
  CHECK(low[1] > low[2]);
  CHECK(disc_transmittance(-1 * deg, p)[0] == set[0]);  // 지평선 아래는 지평선 값
  // LUT가 성기지 않은 높은 곳에서는 LUT와 같다
  const V3 lut = sun_transmittance(transmittance_lut(p), std::sin(60 * deg), p);
  for (size_t c = 0; c < 3; ++c) CHECK(std::abs(lut[c] - high[c]) < 0.02);
  CHECK(sky_disc(2 * deg, 0.02, p).slope > 5 * sky_disc(40 * deg, 0.02, p).slope);
  CHECK(sky_disc(40 * deg, 0.02, p).slope > 0);
  CHECK(sky_disc(-5 * deg, 0.02, p).slope == 0);
}

TEST_CASE("gfx: 물리 하늘 빛은 −4도 아래에서 달로 바뀐다") {
  using namespace prism::gfx;
  const PhysicalLight day = physical_light(30, 10, 3);
  CHECK(!day.moon);
  CHECK(std::abs(day.E[0] - 3) < 1e-9);
  const PhysicalLight dusk = physical_light(-3, 10, 3);
  CHECK(!dusk.moon);
  const PhysicalLight night = physical_light(-30, 10, 3);
  CHECK(night.moon);
  CHECK(night.dir[1] > 0.4);
  CHECK(night.E[2] > night.E[0]);
  CHECK(night.E[2] < 0.1);
  // 어스름: 막 −4도 아래로 가면 달빛은 거의 0에서 시작한다
  CHECK(physical_light(-4.1, 10, 3).E[2] < 0.01);
}

TEST_CASE("gfx: 등장방형 그림 하늘은 방향을 제자리에서 읽고, 줄이면 평균이 같다 (218)") {
  using namespace prism::gfx;
  SkyImage img;
  img.width = 64;
  img.height = 32;
  img.rgb.assign(size_t(64 * 32 * 3), 0.0f);
  for (int y = 0; y < 32; ++y)
    for (int x = 0; x < 64; ++x) {
      float* px = &img.rgb[size_t((y * 64 + x) * 3)];
      px[0] = y < 16 ? 2.0f : 0.0f;  // 위쪽 절반은 빨강
      px[1] = y < 16 ? 0.0f : 1.0f;  // 아래쪽 절반은 초록
      px[2] = float(x) / 63.0f;       // 가로로 파랑이 늘어난다
    }
  const V3 up = sample_equirect(img, normalize3({0.1, 0.9, 0.1}), 0);
  CHECK(up[0] > 1.9);
  CHECK(up[1] < 0.1);
  const V3 down = sample_equirect(img, normalize3({0.1, -0.9, 0.1}), 0);
  CHECK(down[1] > 0.9);
  // +z 쪽은 u = 0.5, 돌림 90도면 0.75
  CHECK(std::abs(equirect_uv({0, 0, 1}, 0)[0] - 0.5) < 1e-9);
  CHECK(std::abs(equirect_uv({0, 0, 1}, 90)[0] - 0.75) < 1e-9);
  CHECK(std::abs(equirect_uv({0, 1, 0}, 0)[1]) < 1e-9);
  // 줄이기: 가로 16으로, 전체 평균은 그대로
  const SkyImage small = downsample_equirect(img, 16);
  CHECK(small.width == 16);
  CHECK(small.height == 8);
  double a = 0, b = 0;
  for (float v : img.rgb) a += v;
  for (float v : small.rgb) b += v;
  CHECK(std::abs(a / double(img.rgb.size()) - b / double(small.rgb.size())) < 1e-4);
  // 더 작으면 건드리지 않는다
  CHECK(downsample_equirect(img, 4096).width == 64);
}

TEST_CASE("gfx: 함수로 굽는 환경은 하늘 값 굽기와 같다") {
  using namespace prism::gfx;
  SkyParams p;
  p.sun_dir = sun_direction(40, 30);
  const EnvBake a = bake_environment(p);
  const EnvBake b = bake_environment([&](V3 d) { return sky_radiance(p, d); });
  CHECK(a.half.size() == b.half.size());
  size_t diff = 0;
  for (size_t i = 0; i < a.half.size(); ++i) diff += a.half[i] != b.half[i] ? 1 : 0;
  CHECK(diff == 0);
  for (size_t k = 0; k < a.sh.size(); ++k) CHECK(std::abs(a.sh[k] - b.sh[k]) < 1e-9);
}

// ── SH 프로브 GI (C4 186) ──
TEST_CASE("gfx: 고른 큐브의 프로브 조도는 π·휘도") {
  const int n = kProbeFaceSize;
  std::vector<float> faces(size_t(6 * n * n * 3), 2.0f);
  const SH9 sh = cube_irradiance_sh(faces, n);
  for (const V3 d : {V3{0, 1, 0}, V3{1, 0, 0}, V3{0, -0.6, 0.8}}) {
    const V3 e = eval_sh(sh, d);
    for (int c = 0; c < 3; ++c) CHECK(std::fabs(e[size_t(c)] - 2 * kPiD) < 0.02 * 2 * kPiD);
  }
}

TEST_CASE("gfx: 하늘을 큐브로 그린 프로브 조도는 무차별 적분과 가깝다") {
  const SkyParams p = sky_for_sun(35, 120);
  const int n = kProbeFaceSize;
  std::vector<float> faces(size_t(6 * n * n * 3));
  for (int f = 0; f < 6; ++f)
    for (int y = 0; y < n; ++y)
      for (int x = 0; x < n; ++x) {
        const V3 L = sky_radiance(p, cube_texel_dir(f, x, y, n));
        for (size_t c = 0; c < 3; ++c) faces[((size_t(f) * size_t(n) + size_t(y)) * size_t(n) + size_t(x)) * 3 + c] = float(L[c]);
      }
  const SH9 sh = cube_irradiance_sh(faces, n);
  for (const V3 d : {V3{0, 1, 0}, V3{0.6, 0.8, 0}, V3{0, 0, -1}}) {
    const V3 a = eval_sh(sh, d), b = brute_irradiance(p, d, 40000);
    for (size_t c = 0; c < 3; ++c) CHECK(std::fabs(a[c] - b[c]) < 0.06 * std::max(b[c], 0.1));
  }
}

TEST_CASE("gfx: 큐브 면 방향은 화면 오른쪽·위를 따른다") {
  const auto& f = cube_faces();
  CHECK(std::fabs(f[0].right[2] - (1)) < 1e-9);   // +x를 보면 오른쪽이 +z
  CHECK(std::fabs(f[5].right[0] - 1) < 1e-9);  // -z를 보면 오른쪽이 +x
  const V3 top = cube_texel_dir(4, 8, 0, 16);  // +z 면 맨 위 줄은 위쪽으로 기운다
  CHECK(top[1] > 0.5);
}

TEST_CASE("gfx: 프로브 격자는 상자 모서리에서 모서리까지, 섞기는 볼륨 안에서만") {
  const ProbeGrid g = grid_in_box({10, 2, -4}, {8, 4, 8}, {3, 2, 5});
  CHECK(probe_total(g) == 30);
  const V3 first = probe_position(g, 0), last = probe_position(g, 29);
  CHECK(std::fabs(first[0] - (6)) < 1e-9);
  CHECK(std::fabs(first[1] - (0)) < 1e-9);
  CHECK(std::fabs(last[2] - (0)) < 1e-9);
  // 아래쪽 프로브는 어둡고 위쪽은 밝다: 가운데 높이에서는 그 사이
  std::vector<SH9> sh(30);
  for (int i = 0; i < 30; ++i) {
    const double L = probe_position(g, i)[1] > 1 ? 4.0 : 1.0;
    for (size_t c = 0; c < 3; ++c) sh[size_t(i)][c] = L / 0.282095;
  }
  V3 e{};
  CHECK(sample_probes(g, sh, {10, 2, -4}, {1, 0, 0}, 0, &e));
  CHECK(e[0] > 1.5);
  CHECK(e[0] < 3.5);
  CHECK(!sample_probes(g, sh, {10, 9, -4}, {0, 1, 0}, 0, &e));
  CHECK(grid_in_box({0, 0, 0}, {1, 1, 1}, {64, 64, 64}).counts[0] <= kProbeAxisMax);
  const ProbeGrid big = grid_in_box({0, 0, 0}, {1, 1, 1}, {32, 32, 32});
  CHECK(probe_total(big) <= kProbeMax);
  CHECK(pack_probe_texture(g, sh).size() == size_t(9 * 3 * 2 * 5 * 4));
}

// 레이트레이싱 (C6): BVH 추적이 모든 삼각형을 다 시험한 정답과 같은가
namespace {
struct Lcg {
  uint32_t s = 12345;
  float next() {
    s = s * 1664525u + 1013904223u;
    return float(s >> 8) / float(1u << 24);
  }
  float range(float a, float b) { return a + (b - a) * next(); }
};

std::vector<RtTriangle> random_triangles(Lcg& r, int n, float extent) {
  std::vector<RtTriangle> tris;
  for (int i = 0; i < n; ++i) {
    RtTriangle t;
    const std::array<float, 3> c{r.range(-extent, extent), r.range(-extent, extent), r.range(-extent, extent)};
    for (auto& v : t.v)
      for (size_t k = 0; k < 3; ++k) v[k] = c[k] + r.range(-1.5f, 1.5f);
    t.albedo = rt_pack_color(r.next(), r.next(), r.next());
    tris.push_back(t);
  }
  return tris;
}
}  // namespace

TEST_CASE("raytrace: BVH 추적은 다 시험한 정답과 같은 삼각형·거리를 낸다") {
  Lcg r;
  const std::vector<RtTriangle> tris = random_triangles(r, 2000, 20);
  RtInstance inst;
  inst.mesh = build_rt_mesh(tris);
  CHECK(inst.mesh != nullptr);
  CHECK(inst.mesh->triangle_count() == 2000);
  RtScene scene;
  CHECK(scene.pack(std::span<const RtInstance>(&inst, 1)));
  int hits = 0;
  for (int i = 0; i < 2000; ++i) {
    const std::array<float, 3> o{r.range(-30, 30), r.range(-30, 30), r.range(-30, 30)};
    std::array<float, 3> d{r.range(-1, 1), r.range(-1, 1), r.range(-1, 1)};
    const RtHit a = scene.trace(o, d, 1e9f);
    const RtHit b = rt_brute_force(tris, o, d, 1e9f);
    CHECK(a.hit == b.hit);
    if (a.hit && b.hit) {
      ++hits;
      CHECK(std::fabs(a.t - b.t) < 1e-4f * std::max(1.0f, b.t));
      CHECK(a.albedo == b.albedo);
      CHECK(std::fabs(a.normal[0] * b.normal[0] + a.normal[1] * b.normal[1] + a.normal[2] * b.normal[2]) > 0.999f);
    }
  }
  CHECK(hits > 200);  // 정말 닿는 광선을 충분히 시험했는가
}

TEST_CASE("raytrace: 인스턴스 변환(돌림·늘림·옮김)을 거쳐도 정답과 같고, 메시가 그대로면 다시 올리지 않는다") {
  Lcg r;
  const std::vector<RtTriangle> local = random_triangles(r, 300, 5);
  auto mesh = build_rt_mesh(local);
  std::vector<RtInstance> insts;
  std::vector<RtTriangle> world;
  for (int k = 0; k < 6; ++k) {
    const float a = 0.7f * float(k), s = 1.0f + 0.3f * float(k);
    RtInstance in;
    in.mesh = mesh;
    // y축으로 돌리고 x는 늘린 뒤 옮긴다
    in.m = {std::cos(a) * s, 0, std::sin(a), 20.0f * float(k) - 50,
            0, 1, 0, float(k),
            -std::sin(a) * s, 0, std::cos(a), 5};
    insts.push_back(in);
    for (const RtTriangle& t : local) {
      RtTriangle w = t;
      for (auto& v : w.v) {
        const auto p = v;
        v = {in.m[0] * p[0] + in.m[1] * p[1] + in.m[2] * p[2] + in.m[3],
             in.m[4] * p[0] + in.m[5] * p[1] + in.m[6] * p[2] + in.m[7],
             in.m[8] * p[0] + in.m[9] * p[1] + in.m[10] * p[2] + in.m[11]};
      }
      world.push_back(w);
    }
  }
  RtScene scene;
  CHECK(scene.pack(insts));
  const uint64_t version = scene.geometry_version();
  CHECK(scene.stats().instances == 6 && scene.stats().meshes == 1 && scene.stats().triangles == 300);
  int hits = 0;
  for (int i = 0; i < 1500; ++i) {
    const std::array<float, 3> o{r.range(-70, 90), r.range(-10, 15), r.range(-20, 30)};
    const std::array<float, 3> d{r.range(-1, 1), r.range(-1, 1), r.range(-1, 1)};
    const RtHit a = scene.trace(o, d, 1e9f);
    const RtHit b = rt_brute_force(world, o, d, 1e9f);
    CHECK(a.hit == b.hit);
    if (a.hit && b.hit) {
      ++hits;
      CHECK(std::fabs(a.t - b.t) < 1e-3f * std::max(1.0f, b.t));
      CHECK(std::fabs(a.normal[0] * b.normal[0] + a.normal[1] * b.normal[1] + a.normal[2] * b.normal[2]) > 0.995f);
      // 아무거나 닿기(그림자)도 닿는다고 한다
      CHECK(scene.trace(o, d, b.t + 1e-3f, true).hit);
    }
  }
  CHECK(hits > 100);
  // 인스턴스만 움직이면 아래층은 그대로 (위층만 새로)
  insts[0].m[3] += 3;
  CHECK(!scene.pack(insts));
  CHECK(scene.geometry_version() == version);
  // 메시 하나를 새로 지으면 다시 묶는다
  insts[1].mesh = build_rt_mesh(local);
  CHECK(scene.pack(insts));
  CHECK(scene.geometry_version() == version + 1);
  CHECK(scene.stats().meshes == 2);
  // 비어도 GPU 버퍼는 비지 않는다 (마디·삼각형 자리 하나씩)
  RtScene empty;
  empty.pack({});
  CHECK(empty.nodes().size() == 8 && empty.tris().size() == prism::gfx::kRtTriFloats && !empty.trace({0, 0, 0}, {0, 0, 1}, 10).hit);
}

TEST_CASE("raytrace: 굽은 메시는 상자만 다시 맞춰도 정답과 같고, 움직이지 않는 메시는 다시 올리지 않는다") {
  uint32_t seed = 7;
  auto rnd = [&] {
    seed = seed * 1664525u + 1013904223u;
    return float(seed >> 8) / float(1 << 24) * 2 - 1;
  };
  std::vector<RtTriangle> tris(200);
  for (RtTriangle& t : tris) {
    const std::array<float, 3> c{rnd() * 3, rnd() * 3, rnd() * 3};
    for (auto& v : t.v) v = {c[0] + rnd() * 0.4f, c[1] + rnd() * 0.4f, c[2] + rnd() * 0.4f};
  }
  const auto still = build_rt_mesh(tris), rest = build_rt_mesh(tris, true);
  CHECK(rest->order.size() == tris.size());
  RtScene scene;
  std::vector<std::shared_ptr<RtMesh>> keep;
  uint64_t version = 0;
  for (int pose = 1; pose <= 3; ++pose) {
    std::vector<RtTriangle> bent = tris;
    std::vector<std::array<float, 3>> corners;
    for (RtTriangle& t : bent)
      for (auto& v : t.v) {  // 비틀기: 높이에 따라 돌린다
        const float a = v[1] * 0.4f * float(pose);
        v = {v[0] * std::cos(a) - v[2] * std::sin(a), v[1] + 0.2f * float(pose), v[0] * std::sin(a) + v[2] * std::cos(a)};
        corners.push_back(v);
      }
    auto now = std::make_shared<RtMesh>();
    CHECK(refit_rt_mesh(*rest, corners, *now));
    keep.push_back(now);
    RtInstance far;
    far.mesh = still;
    far.m[3] = 1000;
    RtInstance here;
    here.mesh = now;
    const RtInstance both[2] = {far, here};
    CHECK(scene.pack(both));
    CHECK(scene.geometry_version() > version);
    version = scene.geometry_version();
    CHECK(scene.nodes_from() == (pose == 1 ? 0 : still->nodes.size()));
    CHECK(scene.tris_from() == (pose == 1 ? 0 : still->tris.size()));
    CHECK(!scene.pack(both));
    int hits = 0;
    for (int i = 0; i < 300; ++i) {
      const std::array<float, 3> o{rnd() * 6, rnd() * 6, rnd() * 6}, d{rnd() * 3 - o[0], rnd() * 3 - o[1], rnd() * 3 - o[2]};
      const RtHit want = rt_brute_force(bent, o, d, 100), got = scene.trace(o, d, 100);
      CHECK(want.hit == got.hit);
      if (want.hit && got.hit) CHECK(std::fabs(want.t - got.t) < 1e-3f);
      hits += want.hit;
    }
    CHECK(hits > 20);
  }
  CHECK(!refit_rt_mesh(*still, {}, *keep[0]));  // 차례를 남기지 않고 지은 것은 못 쓴다
}

TEST_CASE("raytrace: 재질의 빛은 8비트 셋과 지수로 담기고, 물이 아닌 삼각형 자리에 실린다") {
  auto unpack = [](uint32_t e, int c) {
    return double((e >> (8 * c)) & 255u) / 255.0 * std::exp2(double(e >> 24) - 64.0);
  };
  for (const std::array<float, 3> c : {std::array<float, 3>{0.5f, 0.25f, 0.1f}, {7000.f, 4312.f, 2673.f}, {1.f, 1.f, 1.f}, {0.003f, 0.f, 0.001f}}) {
    const uint32_t e = rt_pack_emission(c[0], c[1], c[2]);
    const double top = std::max({c[0], c[1], c[2]});
    for (int k = 0; k < 3; ++k) CHECK(std::abs(unpack(e, k) - double(c[size_t(k)])) <= top / 200.0);
  }
  CHECK(rt_pack_emission(0, 0, 0) == 0);
  CHECK(rt_pack_emission(-1, 0, 0) == 0);
}

TEST_CASE("눈: 늘 쓰는 진입점은 눈 깊이·자국 코드를 부르지 않는다") {
  // 갈래로 꺼 두어도 코드가 든 것만으로 모든 화소가 느려진다. 눈용 진입점(fs_snow, 재질은 shade_snow)만 부른다
  for (const prism::gpu::ShaderBlob& b : {prism::shaders::pbr, prism::shaders::material}) {
    const std::string s(b.wgsl);
    CHECK(s.find("fn fs_snow(") != std::string::npos);
    size_t calls = 0;
    for (size_t at = s.find("snow_relief("); at != std::string::npos; at = s.find("snow_relief(", at + 1)) {
      const size_t fn = s.rfind("\nfn ", at);
      const std::string name = s.substr(fn + 4, s.find('(', fn) - fn - 4);
      if (name == "snow_relief") continue;  // 정의
      ++calls;
      CHECK((name == "fs_snow" || name == "shade_snow"));
    }
    CHECK(calls == 1);
  }
}

TEST_CASE("raytrace: 셰이더 셋의 광선 추적 블록(rt begin … rt end)이 똑같다") {
  auto block = [](const prism::gpu::ShaderBlob& b) {
    const std::string s(b.wgsl);
    const size_t a = s.find("// ── rt begin");
    const size_t e = s.find("// ── rt end ──");
    CHECK(a != std::string::npos && e != std::string::npos && a < e);
    return a == std::string::npos || e == std::string::npos ? std::string() : s.substr(a, e - a);
  };
  const std::string pbr = block(prism::shaders::pbr);
  CHECK(pbr.size() > 1000);
  CHECK(block(prism::shaders::material) == pbr);
  CHECK(block(prism::shaders::raytrace) == pbr);
}

TEST_CASE("raytrace: 하드웨어 광선 판을 만들 표시가 있고, 인스턴스 기록이 준 순서와 메시의 첫 삼각형을 안다") {
  for (const prism::gpu::ShaderBlob* b : {&prism::shaders::pbr, &prism::shaders::material, &prism::shaders::raytrace}) {
    const std::string_view s = b->wgsl_text();
    const size_t a = s.find("// ── rt sw begin"), e = s.find("// ── rt sw end");
    CHECK(a != std::string_view::npos);
    CHECK(e != std::string_view::npos);
    CHECK(a < e);
    CHECK((b->spirv == nullptr) == (b->spirv_rq == nullptr));  // 네이티브는 둘 다, 웹은 둘 다 없다
  }
  using namespace prism::gfx;
  auto strip = [](int n) {  // 삼각형 n개
    std::vector<RtTriangle> t(static_cast<size_t>(n));
    for (size_t i = 0; i < t.size(); ++i) {
      const float x = float(i);
      t[i].v[0] = {x, 0, 0};
      t[i].v[1] = {x + 1, 0, 0};
      t[i].v[2] = {x, 1, 0};
    }
    return build_rt_mesh(t);
  };
  const auto one = strip(3), two = strip(7);
  std::vector<RtInstance> in(5);
  for (size_t i = 0; i < in.size(); ++i) {
    in[i].mesh = i == 2 ? nullptr : i % 2 ? two : one;  // 빈 메시는 건너뛴다
    in[i].m[3] = float(i) * 100.0f;
  }
  RtScene scene;
  scene.pack(in);
  CHECK(scene.order().size() == 4);
  const size_t base = std::bit_cast<uint32_t>(scene.top()[2]);
  for (size_t k = 0; k < scene.order().size(); ++k) {
    const RtInstance& src = in[scene.order()[k]];
    CHECK(src.mesh != nullptr);
    if (!src.mesh) return;
    const float* rec = scene.top().data() + (base + k * 4) * 4;
    CHECK(std::abs(rec[3] + src.m[3]) < 1e-3f);  // 월드 → 물체의 옮김
    const size_t first = std::bit_cast<uint32_t>(rec[13]);
    CHECK(std::memcmp(src.mesh->tris.data(), scene.tris().data() + first * kRtTriFloats, src.mesh->tris.size() * sizeof(float)) == 0);
  }
}

TEST_CASE("raytrace: 물 면은 보통 광선이 지나가고, 물을 보는 광선만 닿는다") {
  using prism::gfx::RtTriangle;
  std::vector<RtTriangle> tris(2);
  tris[0].v[0] = {-10, 0, -10};  // 수면 y = 0 (앞면이 위)
  tris[0].v[1] = {0, 0, 20};
  tris[0].v[2] = {10, 0, -10};
  tris[0].water = 6.0f;
  tris[1].v[0] = {-10, -3, -10};  // 바닥 y = -3
  tris[1].v[1] = {0, -3, 20};
  tris[1].v[2] = {10, -3, -10};
  prism::gfx::RtScene scene;
  const std::vector<prism::gfx::RtInstance> inst{{prism::gfx::build_rt_mesh(tris)}};
  scene.pack(inst);
  const auto bottom = scene.trace({0, 5, 0}, {0, -1, 0}, 100);
  CHECK(bottom.hit && std::fabs(bottom.t - 8) < 1e-4f && bottom.water == 0);
  CHECK(scene.trace({0, 1, 0}, {0, -1, 0}, 2, true).hit == false);  // 그림자 광선은 물에 막히지 않는다
  const auto surface = scene.trace({0, 5, 0}, {0, -1, 0}, 100, false, true);
  CHECK(surface.hit && std::fabs(surface.t - 5) < 1e-4f && surface.water == 6.0f && surface.front);
  CHECK(!scene.trace({0, -1, 0}, {0, 1, 0}, 100, false, true).front);  // 물속에서 보면 뒷면
}

TEST_CASE("raytrace: 그림 아틀라스 칸과 닿은 곳 UV (경로 추적·GI가 재질 그림을 읽는다)") {
  using prism::gfx::RtAtlas;
  RtAtlas atlas;
  // 2×1 그림: 왼쪽 검정, 오른쪽 흰색 → 칸 평균 0.5
  const std::vector<float> img{0, 0, 0, 1, 1, 1};
  const uint32_t t0 = atlas.add("a.png", 2, 1, img);
  CHECK(t0 == 0);
  CHECK(atlas.add("a.png", 2, 1, img) == 0);  // 같은 그림은 같은 칸
  const std::vector<float> red{1, 0, 0};
  CHECK(atlas.add("b.png", 1, 1, red) == 1);
  CHECK(atlas.tiles() == 2);
  CHECK(std::fabs(atlas.average(0)[0] - 0.5f) < 1e-5f);
  CHECK(atlas.levels().size() == RtAtlas::kLevels);
  CHECK(atlas.levels()[0].size() == size_t(RtAtlas::kSize) * RtAtlas::kSize * 4);
  // 0단: 칸 0 왼쪽 위는 검정, 오른쪽 끝은 흰색 (sRGB 255). 칸 1은 빨강
  CHECK(atlas.levels()[0][0] == 0);
  CHECK(atlas.levels()[0][(RtAtlas::kTile - 1) * 4] == 255);
  CHECK(atlas.levels()[0][RtAtlas::kTile * 4] == 255 && atlas.levels()[0][RtAtlas::kTile * 4 + 1] == 0);
  // 6단 한 화소가 칸 평균 (선형 0.5 → sRGB 188)
  CHECK(std::abs(int(atlas.levels()[6][0]) - 188) <= 1);

  // 삼각형 UV와 칸: 닿은 곳의 UV가 무게 중심으로 섞여 나온다
  RtTriangle t;
  t.v[0] = {0, 0, 0};
  t.v[1] = {1, 0, 0};
  t.v[2] = {0, 1, 0};
  t.uv[0] = {0, 0};
  t.uv[1] = {4, 0};
  t.uv[2] = {0, 2};
  t.tile = 1;
  RtInstance inst;
  inst.mesh = build_rt_mesh(std::span<const RtTriangle>(&t, 1));
  RtScene scene;
  scene.pack(std::span<const RtInstance>(&inst, 1));
  const auto h = scene.trace({0.25f, 0.5f, -1}, {0, 0, 1}, 10);
  CHECK(h.hit && h.tile == 1);
  CHECK(std::fabs(h.uv[0] - 1.0f) < 1e-3f && std::fabs(h.uv[1] - 1.0f) < 1e-3f);

  // 오려 내기: 문턱은 칸 말 위 8비트에 담기고 칸 번호는 그대로 나온다
  t.alpha_cutoff = 128;
  inst.mesh = build_rt_mesh(std::span<const RtTriangle>(&t, 1));
  uint32_t word = 0;
  std::memcpy(&word, &inst.mesh->tris[15], 4);
  CHECK((word >> 16) == 128u);
  scene.pack(std::span<const RtInstance>(&inst, 1));
  CHECK(scene.trace({0.25f, 0.5f, -1}, {0, 0, 1}, 10).tile == 1);

  // 거칠기·금속도 그림 칸: 재질 말의 위 16비트에 칸 + 1. 거칠기·금속도 바이트는 그대로. 유리는 그 자리를 투과·굴절률로 쓴다
  t.material = prism::gfx::rt_pack_material(0.5f, 1.0f);
  const uint32_t plain = t.material;
  auto material_word = [&] {
    uint32_t w = 0;
    const auto mesh = build_rt_mesh(std::span<const RtTriangle>(&t, 1));
    std::memcpy(&w, &mesh->tris[7], 4);
    return w;
  };
  CHECK(material_word() == plain);
  CHECK((plain >> 16) == 0u);  // 그림이 없으면 0
  t.orm = 3;
  CHECK((material_word() >> 16) == 4u && (material_word() & 0xffffu) == (plain & 0xffffu));
  t.transmission = 1;
  CHECK((material_word() >> 16) == 255u);  // 투과 1, 얇은 판
}

TEST_CASE("raytrace: 유리는 표시 비트·투과·굴절률이 담기고, 보통 광선은 지나간다") {
  using namespace prism::gfx;
  RtTriangle t;
  t.v[0] = {0, 0, 0};
  t.v[1] = {1, 0, 0};
  t.v[2] = {0, 1, 0};
  t.transmission = 1.0f;
  t.ior = 1.5f;
  RtInstance inst;
  inst.m = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
  auto words = [&] {
    inst.mesh = build_rt_mesh(std::span<const RtTriangle>(&t, 1));
    std::array<uint32_t, 2> w{};
    std::memcpy(&w[0], &inst.mesh->tris[7], 4);
    std::memcpy(&w[1], &inst.mesh->tris[15], 4);
    return w;
  };
  auto w = words();
  CHECK((w[1] & (1u << 25)) != 0);
  CHECK(((w[0] >> 16) & 255u) == 255u);
  CHECK(std::fabs(1.0 + (double(w[0] >> 24) - 1.0) / 254.0 * 1.5 - 1.5) < 0.005);
  RtScene scene;
  scene.pack(std::span<const RtInstance>(&inst, 1));
  CHECK(!scene.trace({0.25f, 0.25f, -1}, {0, 0, 1}, 10).hit);
  t.ior = 0;  // 얇은 판
  w = words();
  CHECK((w[0] >> 24) == 0u);
  t.transmission = 0;
  w = words();
  CHECK((w[1] & (1u << 25)) == 0);
  RtScene solid;
  solid.pack(std::span<const RtInstance>(&inst, 1));
  CHECK(solid.trace({0.25f, 0.25f, -1}, {0, 0, 1}, 10).hit);
}

TEST_CASE("raytrace: 그림 아틀라스 알파는 덮임 (잎 오려 내기)") {
  using prism::gfx::RtAtlas;
  RtAtlas atlas;
  // 2×1 그림: 왼쪽 비고(0) 오른쪽 덮임(1) → 0단 알파 0/255, 6단 평균 128
  const std::vector<float> img{0, 1, 0, 0, 1, 0};
  const std::vector<float> cover{0, 1};
  CHECK(atlas.add("leaf.png", 2, 1, img, cover) == 0);
  CHECK(atlas.levels()[0][3] == 0);
  CHECK(atlas.levels()[0][(RtAtlas::kTile - 1) * 4 + 3] == 255);
  CHECK(std::abs(int(atlas.levels()[6][3]) - 128) <= 1);
  // 알파 없이 넣으면 덮임 1
  const std::vector<float> red{1, 0, 0};
  CHECK(atlas.add("b.png", 1, 1, red) == 1);
  CHECK(atlas.levels()[0][RtAtlas::kTile * 4 + 3] == 255);
}

TEST_CASE("raytrace: 반투명은 표시 비트와 불투명도가 담긴다") {
  using namespace prism::gfx;
  RtTriangle t;
  t.v[1] = {1, 0, 0};
  t.v[2] = {0, 1, 0};
  t.blend = true;
  t.alpha_cutoff = 102;
  auto word = [&] {
    const auto mesh = build_rt_mesh(std::span<const RtTriangle>(&t, 1));
    uint32_t w = 0;
    std::memcpy(&w, &mesh->tris[15], 4);
    return w;
  };
  CHECK(word() == (0xffffu | 102u << 16 | 1u << 26));  // 그림이 없어도 불투명도가 남는다
  t.tile = 5;
  CHECK(word() == (5u | 102u << 16 | 1u << 26));
  t.transmission = 1;  // 유리가 먼저다
  CHECK((word() >> 25) == 1u);
}

TEST_CASE("blend_order: 가르는 면으로 앞뒤를 정하고, 먼 것부터 그린다") {
  using namespace prism::gfx;
  auto box = [](double x, double y, double z, double hx, double hy, double hz) {
    BlendBox b;
    b.center = {x, y, z};
    b.half[0] = {hx, 0, 0};
    b.half[1] = {0, hy, 0};
    b.half[2] = {0, 0, hz};
    return b;
  };
  // 눈은 원점에서 -z를 본다. 나란한 세 판
  std::vector<BlendBox> v{box(0, 0, -2, 1, 1, 0), box(0.3, 0, -4, 1, 1, 0), box(-0.3, 0, -3, 1, 1, 0)};
  CHECK((blend_order(v) == std::vector<uint32_t>{1, 2, 0}));
  // 큰 판 바로 뒤 구석의 작은 물체: 가운데 거리로는 작은 것이 더 멀지 않지만 판 뒤에 있다
  v = {box(8, 0, -2, 10, 3, 0), box(0, 0, -3, 0.2, 0.2, 0.2)};
  CHECK((blend_order(v) == std::vector<uint32_t>{1, 0}));
  // 바닥 판(눈 아래) 위에 선 것은 판보다 나중
  v = {box(0, -1, -1, 5, 0, 5), box(0, -0.5, -6, 0.2, 0.4, 0.2)};
  CHECK((blend_order(v) == std::vector<uint32_t>{0, 1}));
  // 겹쳐서 가를 수 없으면 가운데가 먼 것부터
  v = {box(0, 0, -3, 1, 1, 1), box(0, 0, -3.5, 1, 1, 1)};
  CHECK((blend_order(v) == std::vector<uint32_t>{1, 0}));
  // 차례가 돌고 도는 것도 하나씩 다 나온다. 많으면 거리로만
  v = {box(0, 0.5, -3, 2, 0.1, 0.1), box(1, 0, -3, 0.1, 2, 0.5), box(0, 0, -3.2, 2, 0.4, 0.05)};
  CHECK(blend_order(v).size() == 3);
  v.clear();
  for (int i = 0; i < 300; ++i) v.push_back(box(0, 0, -1.0 - (i * 7 % 300), 0.1, 0.1, 0.1));
  const std::vector<uint32_t> many = blend_order(v);
  CHECK(many.size() == 300);
  for (size_t i = 1; i < many.size(); ++i) CHECK(v[many[i - 1]].center[2] <= v[many[i]].center[2]);
  CHECK(blend_order({}).empty());
}

TEST_CASE("blend_triangles: 먼 삼각형부터, 큰 메시도 하나도 빠지지 않는다") {
  using namespace prism::gfx;
  for (const size_t n : {size_t(0), size_t(1), size_t(100), size_t(20000)}) {
    std::vector<std::array<float, 3>> c(n);
    uint32_t seed = 7;
    for (auto& p : c)
      for (float& x : p) x = float((seed = seed * 1664525u + 1013904223u) >> 16) / 65536.0f;
    std::vector<uint32_t> order;
    blend_triangles(c, {2, 0, 0}, order);
    CHECK(order.size() == n);
    std::vector<bool> seen(n, false);
    float last = 1e30f;
    bool sorted = true;
    for (uint32_t i : order) {
      seen[i] = true;
      const float d = std::hypot(c[i][0] - 2, c[i][1], c[i][2]);
      sorted = sorted && d <= last + 1e-4f;
      last = d;
    }
    CHECK(sorted);
    CHECK(std::count(seen.begin(), seen.end(), true) == std::ptrdiff_t(n));
  }
}
