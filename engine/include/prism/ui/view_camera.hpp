// 에디터 3D 뷰 카메라: 한 점을 보고 도는 궤도 카메라에 날기(WASD)와 위에서 본 평면도(직교)를 더했다.
// 좌표는 에디터 좌표(도시 기준 미터, double). 그릴 때는 world_origin(도시 자리)을 더해 prism::Camera로 바꾼다.
// 고르기 광선과 화면 투영도 같은 식이라 그림과 마우스가 어긋나지 않는다.
#pragma once

#include <algorithm>
#include <cmath>

#include "prism/editor/xform.hpp"
#include "prism/world/camera.hpp"

namespace prism::ui {

// 3D 뷰가 차지하는 곳 (ImGui 좌표, 논리 픽셀)
struct ViewRect {
  float x = 0, y = 0, w = 0, h = 0;
  bool contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
  float aspect() const { return h > 0 ? w / h : 1.0f; }
};

struct ViewCamera {
  double yaw = 40.2;     // +z에서 +x 쪽으로 돈 각도(도)
  double pitch = 29.3;   // 땅에서 올려다본 각도(위에서 내려다봄)
  double distance = 337.6;
  DVec3 target{-15, 0, -10};
  float fov_deg = 55.0f;
  bool ortho = false;    // 위에서 본 평면도(직교)
  double fly_speed = 1.0;  // 날기 빠르기 배율(휠로 바꾼다)

  static constexpr double kMinDistance = 0.5, kMaxDistance = 20000.0;

  DVec3 forward() const {  // 눈에서 목표로
    if (ortho) return {0, -1, 0};
    const double cp = std::cos(pitch * xf::kDeg), sp = std::sin(pitch * xf::kDeg);
    const double cy = std::cos(yaw * xf::kDeg), sy = std::sin(yaw * xf::kDeg);
    return {-cp * sy, -sp, -cp * cy};
  }
  // 화면 오른쪽·위 (look_at과 같은 식)
  DVec3 up_hint() const {
    if (!ortho) return {0, 1, 0};
    const double cy = std::cos(yaw * xf::kDeg), sy = std::sin(yaw * xf::kDeg);
    return {-sy, 0, -cy};
  }
  DVec3 right() const { return xf::normalize(xf::cross(forward(), up_hint())); }
  DVec3 up() const { return xf::cross(right(), forward()); }
  DVec3 eye() const {
    if (ortho) return target + DVec3{0, distance + 1000.0, 0};
    return target - forward() * distance;
  }
  // 직교일 때 화면 세로 넓이(m): 원근에서 같은 거리로 보던 넓이
  double ortho_height() const { return 2.0 * distance * std::tan(double(fov_deg) * xf::kDeg * 0.5); }

  // 그리기용 카메라. view는 3D 뷰 자리, display는 그림 전체(같은 논리 픽셀).
  Camera camera(DVec3 origin, ViewRect view, float display_w, float display_h) const {
    Camera c;
    c.eye = origin + eye();
    c.target = origin + eye() + forward();
    c.up = to_float(up_hint());
    c.fov_y = fov_deg * kPi / 180.0f;
    c.near_plane = float(std::clamp(distance * 0.002, 0.02, 5.0));
    c.ortho = ortho;
    c.ortho_height = float(ortho_height());
    c.ortho_depth = float(distance + 1000.0 + 5000.0);
    c.view_aspect = view.aspect();
    if (display_w > 0 && display_h > 0 && view.w > 0 && view.h > 0) {
      c.ndc_sx = view.w / display_w;
      c.ndc_sy = view.h / display_h;
      c.ndc_tx = 2.0f * (view.x + view.w * 0.5f) / display_w - 1.0f;
      c.ndc_ty = 1.0f - 2.0f * (view.y + view.h * 0.5f) / display_h;
    }
    return c;
  }

  // 화면 점(논리 픽셀)을 지나는 광선 (에디터 좌표)
  xf::Ray ray(float sx, float sy, ViewRect view) const {
    const double nx = view.w > 0 ? 2.0 * (sx - view.x) / view.w - 1.0 : 0.0;
    const double ny = view.h > 0 ? 1.0 - 2.0 * (sy - view.y) / view.h : 0.0;
    const double half_h = std::tan(double(fov_deg) * xf::kDeg * 0.5);
    const double aspect = view.aspect();
    if (ortho) {
      const double hh = ortho_height() * 0.5;
      return {eye() + right() * (nx * hh * aspect) + up() * (ny * hh), forward()};
    }
    return {eye(), xf::normalize(forward() + right() * (nx * half_h * aspect) + up() * (ny * half_h))};
  }

  // 에디터 좌표 점을 화면 점으로. 카메라 뒤면 false. depth는 눈에서 앞쪽 거리.
  bool project(DVec3 p, ViewRect view, float* sx, float* sy, double* depth = nullptr) const {
    const DVec3 d = p - eye();
    const double z = xf::dot(d, forward());
    if (depth) *depth = z;
    double nx, ny;
    const double aspect = view.aspect();
    if (ortho) {
      const double hh = ortho_height() * 0.5;
      nx = xf::dot(d, right()) / (hh * aspect);
      ny = xf::dot(d, up()) / hh;
    } else {
      if (z <= 1e-6) return false;
      const double half_h = std::tan(double(fov_deg) * xf::kDeg * 0.5);
      nx = xf::dot(d, right()) / (z * half_h * aspect);
      ny = xf::dot(d, up()) / (z * half_h);
    }
    *sx = float(view.x + (nx + 1.0) * 0.5 * view.w);
    *sy = float(view.y + (1.0 - ny) * 0.5 * view.h);
    return true;
  }
  // 그 깊이에서 화면 한 픽셀이 몇 m인지
  double meters_per_pixel(double depth, ViewRect view) const {
    if (ortho) return ortho_height() / std::max(1.0f, view.h);
    return 2.0 * std::max(depth, 1e-3) * std::tan(double(fov_deg) * xf::kDeg * 0.5) / std::max(1.0f, view.h);
  }

  void orbit(double dx_px, double dy_px) {
    yaw = std::fmod(yaw - dx_px * 0.3 + 360.0, 360.0);
    if (!ortho) pitch = std::clamp(pitch + dy_px * 0.3, -89.0, 89.0);
  }
  void zoom(double wheel_steps) { distance = std::clamp(distance * std::pow(0.88, wheel_steps), kMinDistance, kMaxDistance); }
  void pan(double dx_px, double dy_px, ViewRect view) {
    const double m = meters_per_pixel(distance, view);
    target = target + right() * (-dx_px * m) + up() * (dy_px * m);
  }
  // 날기: move는 (오른쪽, 위, 앞) 단위 입력. 빠르기는 높이·거리에 맞춘다(높이 날수록 빠르게).
  double fly_meters_per_second() const {
    const double height = std::abs(eye().y);
    return std::clamp(std::max(height, distance * 0.5) * 0.8, 2.0, 4000.0) * fly_speed;
  }
  void fly(DVec3 move, double dt) {
    const double v = fly_meters_per_second() * dt;
    const DVec3 delta = right() * (move.x * v) + DVec3{0, move.y * v, 0} + forward() * (move.z * v);
    target = target + delta;
  }
  // 상자가 화면에 꽉 차게 (F)
  void frame(const xf::Box& box, ViewRect view) {
    if (box.empty()) return;
    target = box.center();
    const double radius = std::max(0.25, xf::length(box.size()) * 0.5);
    const double half = std::tan(double(fov_deg) * xf::kDeg * 0.5) * std::min(1.0, double(view.aspect()));
    distance = std::clamp(radius / std::max(0.05, half) * 1.15, kMinDistance, kMaxDistance);
  }
};

}  // namespace prism::ui
