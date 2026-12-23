#include "prism/gfx/local_shadows.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

namespace prism::gfx {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kOneTileDeg = 120;  // 이보다 넓은 스포트는 큐브로 나눈다

Vec3 vec(const V3& v) { return {float(v[0]), float(v[1]), float(v[2])}; }

bool one_tile(const Light& l) { return l.type == LightType::Spot && l.outer_deg <= kOneTileDeg; }

// 가장자리에서 이웃 칸을 읽지 않게 4 px 안쪽까지만 쓴다
float face_cot(const Light& l, uint32_t size) {
  const double half = one_tile(l) ? std::clamp(l.outer_deg, 1.0, kOneTileDeg) * 0.5 * kPi / 180 : kPi / 4;
  return float((1.0 - 8.0 / double(size)) / std::tan(half));
}

// 큰 칸부터 줄(선반)에 채운다. 줄보다 작은 칸은 한 기둥에 위아래로 쌓는다. 쓴 높이를 돌려준다
uint32_t pack(std::vector<LocalShadowFace>& faces, uint32_t width) {
  std::vector<size_t> order(faces.size());
  for (size_t i = 0; i < order.size(); ++i) order[i] = i;
  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return faces[a].size > faces[b].size; });
  uint32_t x = 0, col = 0, shelf = 0, tall = 0, down = 0;
  for (size_t i : order) {
    LocalShadowFace& f = faces[i];
    if (down + f.size > tall) {  // 이 기둥이 찼다
      x += col;
      down = 0;
    }
    if (tall == 0 || (down == 0 && x + f.size > width)) {
      shelf += tall;
      tall = f.size;
      x = down = 0;
    }
    if (down == 0) col = f.size;
    f.x = x;
    f.y = shelf + down;
    down += f.size;
  }
  return shelf + tall;
}

}  // namespace

bool local_shadow_face_used(const Light& l, int face) {
  if (one_tile(l)) return face == 0;
  if (l.type == LightType::Point) return true;
  return face != 5;  // 면광과 180도 안쪽 스포트는 뒤를 비추지 않는다
}

LocalShadowPlan plan_local_shadows(std::span<const Light> lights, uint32_t width, uint32_t max_height,
                                   uint32_t max_tile) {
  LocalShadowPlan plan;
  if (width < kLocalShadowMinTile || max_height < kLocalShadowMinTile) return plan;
  const uint32_t top = std::bit_floor(std::clamp(std::min({width, max_height, max_tile}), kLocalShadowMinTile, 8192u));
  std::vector<uint32_t> size;
  for (const Light& l : lights.first(std::min<size_t>(lights.size(), size_t(kMaxLocalShadows)))) {
    const uint32_t want = uint32_t(std::clamp(l.shadow_resolution, int(kLocalShadowMinTile), 8192));
    size.push_back(std::clamp(std::bit_floor(one_tile(l) ? want : want / 2), kLocalShadowMinTile, top));
  }
  while (!size.empty()) {
    plan.faces.clear();
    for (size_t i = 0; i < size.size(); ++i)
      for (int f = 0; f < kLocalShadowFaces; ++f)
        if (local_shadow_face_used(lights[i], f))
          plan.faces.push_back({int(i), f, 0, 0, size[i], face_cot(lights[i], size[i])});
    plan.height = pack(plan.faces, width);
    if (plan.height <= max_height) return plan;
    // 가장 큰 칸을 쓰는 것 가운데 덜 중요한 것부터 줄인다. 더 줄일 수 없으면 맨 뒤 광원을 뺀다
    size_t big = 0;
    for (size_t i = 0; i < size.size(); ++i)
      if (size[i] >= size[big]) big = i;
    if (size[big] > kLocalShadowMinTile) size[big] /= 2;
    else size.pop_back();
  }
  return {};
}

std::array<Vec3, 3> local_shadow_axes(const Light& l, int face) {
  const Vec3 F = vec(l.forward), R = vec(l.right), U = cross(F, R);
  switch (face) {
    case 1: return {U, F, R};
    case 2: return {U, F, R * -1.0f};
    case 3: return {F, R, U};
    case 4: return {F, R, U * -1.0f};
    case 5: return {R, U, F * -1.0f};
    default: return {R, U, F};
  }
}

Mat4 local_shadow_matrix(const Light& l, const LocalShadowFace& f, uint32_t x, uint32_t y, uint32_t atlas_w,
                         uint32_t atlas_h) {
  const auto [u, v, w] = local_shadow_axes(l, f.face);
  const float W = float(atlas_w), H = float(atlas_h), s = float(f.size);
  const float cx = 2.0f * (float(x) + s * 0.5f) / W - 1.0f, cy = 1.0f - 2.0f * (float(y) + s * 0.5f) / H;
  const Vec3 rx = u * (f.cot * s / W) + w * cx, ry = v * (-f.cot * s / H) + w * cy;
  Mat4 m;
  auto row = [&](int r, Vec3 a, float b) {
    m.at(r, 0) = a.x;
    m.at(r, 1) = a.y;
    m.at(r, 2) = a.z;
    m.at(r, 3) = b;
  };
  row(0, rx, 0);
  row(1, ry, 0);
  row(2, {0, 0, 0}, kLocalShadowNear);  // 깊이 시험: 가까울수록 1 (near / w)
  row(3, w, 0);
  return m;
}

bool local_shadow_sees(const Light& l, const LocalShadowFace& f, Vec3 center, float radius) {
  if (dot(center, center) > (float(l.range) + radius) * (float(l.range) + radius)) return false;
  const auto [u, v, w] = local_shadow_axes(l, f.face);
  const float t = 1.0f / f.cot, reach = radius * std::sqrt(1.0f + t * t);
  const float d = dot(center, w);
  if (d < -radius) return false;
  return std::abs(dot(center, u)) <= d * t + reach && std::abs(dot(center, v)) <= d * t + reach;
}

}  // namespace prism::gfx
