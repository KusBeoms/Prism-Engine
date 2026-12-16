// 컬링: 절두체(감싸는 구)와 낮은 해상도 CPU 가림 깊이. 설명은 culling.hpp.
#include "prism/gfx/culling.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace prism::gfx {

namespace {
constexpr float kFar = std::numeric_limits<float>::max();
}

void Culler::begin(const Camera& camera, float aspect, bool occlusion, int width, int height) {
  Camera c = camera;
  // 3D 뷰 부분 맞춤(ndc 옮김)은 빼고 뷰 자체의 절두체로
  c.ndc_sx = c.ndc_sy = 1;
  c.ndc_tx = c.ndc_ty = 0;
  vp_ = c.view_proj(aspect);
  eye_ = camera.eye;
  near_ = camera.near_plane;
  active_ = true;
  occlusion_ = occlusion && !camera.ortho;
  occluders_ = 0;
  plane_count_ = 0;
  // 왼·오른·아래·위·가까운(역 Z: z ≤ w)·먼(z ≥ 0, 원근은 무한이라 빠진다)
  const float sign[6] = {1, -1, 1, -1, -1, 1};
  const int row[6] = {0, 0, 1, 1, 2, 2};
  for (int i = 0; i < 6; ++i) {
    std::array<float, 4> p{};
    for (int k = 0; k < 4; ++k) p[size_t(k)] = (i < 5 ? vp_.at(3, k) : 0.0f) + sign[i] * vp_.at(row[i], k);
    const float len = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
    if (len < 1e-6f) continue;
    for (float& v : p) v /= len;
    planes_[size_t(plane_count_++)] = p;
  }
  w_ = std::max(8, width);
  h_ = std::max(8, height);
  depth_.assign(size_t(w_) * size_t(h_), kFar);
}

Culler::Clip Culler::project(DVec3 world) const {
  const Vec3 r = to_float(world - eye_);
  const float x = vp_.at(0, 0) * r.x + vp_.at(0, 1) * r.y + vp_.at(0, 2) * r.z + vp_.at(0, 3);
  const float y = vp_.at(1, 0) * r.x + vp_.at(1, 1) * r.y + vp_.at(1, 2) * r.z + vp_.at(1, 3);
  const float w = vp_.at(3, 0) * r.x + vp_.at(3, 1) * r.y + vp_.at(3, 2) * r.z + vp_.at(3, 3);
  return {x, y, w};
}

bool Culler::frustum_visible(DVec3 center, double radius) const {
  if (!active_) return true;
  const Vec3 r = to_float(center - eye_);
  for (int i = 0; i < plane_count_; ++i) {
    const auto& p = planes_[size_t(i)];
    if (p[0] * r.x + p[1] * r.y + p[2] * r.z + p[3] < -float(radius)) return false;
  }
  return true;
}

void Culler::add_box(const std::array<DVec3, 8>& corners) {
  if (!occlusion_) return;
  std::array<Clip, 8> c;
  for (size_t i = 0; i < 8; ++i) c[i] = project(corners[i]);
  // 상자 면 6개 (삼각형 12개)
  static const int kQuads[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
  const float hw = float(w_) * 0.5f, hh = float(h_) * 0.5f;
  bool any = false;
  auto tri = [&](const Clip& a, const Clip& b, const Clip& d) {
    if (a.w <= near_ || b.w <= near_ || d.w <= near_) return;
    const float depth = std::max({a.w, b.w, d.w});
    // 화면 픽셀 좌표 (y는 아래로)
    const float ax = (a.x / a.w + 1) * hw, ay = (1 - a.y / a.w) * hh;
    const float bx = (b.x / b.w + 1) * hw, by = (1 - b.y / b.w) * hh;
    const float dx = (d.x / d.w + 1) * hw, dy = (1 - d.y / d.w) * hh;
    const float area = (bx - ax) * (dy - ay) - (by - ay) * (dx - ax);
    if (std::abs(area) < 1e-6f) return;
    const int x0 = std::max(0, int(std::floor(std::min({ax, bx, dx})))), x1 = std::min(w_ - 1, int(std::ceil(std::max({ax, bx, dx}))));
    const int y0 = std::max(0, int(std::floor(std::min({ay, by, dy})))), y1 = std::min(h_ - 1, int(std::ceil(std::max({ay, by, dy}))));
    const float s = area > 0 ? 1.0f : -1.0f;
    for (int y = y0; y <= y1; ++y)
      for (int x = x0; x <= x1; ++x) {
        const float px = float(x) + 0.5f, py = float(y) + 0.5f;
        const float e0 = ((bx - ax) * (py - ay) - (by - ay) * (px - ax)) * s;
        const float e1 = ((dx - bx) * (py - by) - (dy - by) * (px - bx)) * s;
        const float e2 = ((ax - dx) * (py - dy) - (ay - dy) * (px - dx)) * s;
        if (e0 < 0 || e1 < 0 || e2 < 0) continue;
        float& z = depth_[size_t(y) * size_t(w_) + size_t(x)];
        z = std::min(z, depth);
        any = true;
      }
  };
  for (const auto& q : kQuads) {
    tri(c[size_t(q[0])], c[size_t(q[1])], c[size_t(q[2])]);
    tri(c[size_t(q[0])], c[size_t(q[2])], c[size_t(q[3])]);
  }
  if (any) ++occluders_;
}

Culler::Result Culler::test(DVec3 center, double radius) const {
  if (!active_) return Result::Visible;
  if (!frustum_visible(center, radius)) return Result::Frustum;
  if (!occlusion_ || occluders_ == 0) return Result::Visible;
  // 구를 감싸는 상자의 꼭짓점으로 화면 범위를 잰다
  float minx = 1e30f, maxx = -1e30f, miny = 1e30f, maxy = -1e30f;
  const float hw = float(w_) * 0.5f, hh = float(h_) * 0.5f;
  for (int i = 0; i < 8; ++i) {
    const DVec3 p{center.x + ((i & 1) ? radius : -radius), center.y + ((i & 2) ? radius : -radius),
                  center.z + ((i & 4) ? radius : -radius)};
    const Clip c = project(p);
    if (c.w <= near_) return Result::Visible;
    const float sx = (c.x / c.w + 1) * hw, sy = (1 - c.y / c.w) * hh;
    minx = std::min(minx, sx);
    maxx = std::max(maxx, sx);
    miny = std::min(miny, sy);
    maxy = std::max(maxy, sy);
  }
  const float nearest = project(center).w - float(radius);
  if (nearest <= near_) return Result::Visible;
  const int x0 = std::max(0, int(std::floor(minx))), x1 = std::min(w_ - 1, int(std::floor(maxx)));
  const int y0 = std::max(0, int(std::floor(miny))), y1 = std::min(h_ - 1, int(std::floor(maxy)));
  if (x0 > x1 || y0 > y1) return Result::Visible;
  for (int y = y0; y <= y1; ++y)
    for (int x = x0; x <= x1; ++x)
      if (depth_[size_t(y) * size_t(w_) + size_t(x)] >= nearest) return Result::Visible;
  return Result::Occluded;
}

}  // namespace prism::gfx
