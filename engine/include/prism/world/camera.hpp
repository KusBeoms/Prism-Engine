// 카메라: 월드 위치는 double, GPU 행렬은 카메라를 원점으로 둔 float.
// 물체를 그릴 때는 model_relative()로 (물체 위치 - 카메라 위치)를 double로 빼서 float로 보낸다.
// 그래서 카메라가 원점에서 수천 km 떨어져 있어도 카메라 근처는 float 정밀도 그대로다.
#pragma once

#include "prism/math.hpp"

namespace prism {

struct Camera {
  DVec3 eye;
  DVec3 target{0, 0, -1};
  Vec3 up{0, 1, 0};
  float fov_y = 60.0f * kPi / 180.0f;
  float near_plane = 0.1f;
  // 직교 투영(위에서 본 평면도). 참이면 화면 세로가 ortho_height 미터다.
  bool ortho = false;
  float ortho_height = 100.0f;
  float ortho_depth = 20000.0f;  // 직교일 때 보이는 깊이(눈에서 먼 곳까지)
  // 그림 일부(에디터 3D 뷰)에만 장면을 맞출 때: NDC를 x' = x*sx + tx, y' = y*sy + ty로 옮긴다.
  float ndc_sx = 1, ndc_sy = 1, ndc_tx = 0, ndc_ty = 0;
  float view_aspect = 0;  // 0보다 크면 그림 비율 대신 이 비율(3D 뷰의 가로/세로)

  // 투영 * 보기 (카메라가 원점에 있는 좌표계)
  Mat4 view_proj(float aspect) const {
    if (view_aspect > 0) aspect = view_aspect;
    Mat4 view = look_at({}, to_float(target - eye), up);
    Mat4 proj = ortho ? ortho_reverse_z(ortho_height * aspect, ortho_height, ortho_depth)
                      : perspective_reverse_z(fov_y, aspect, near_plane);
    Mat4 adjust;
    adjust.at(0, 0) = ndc_sx;
    adjust.at(1, 1) = ndc_sy;
    adjust.at(0, 3) = ndc_tx;
    adjust.at(1, 3) = ndc_ty;
    return adjust * proj * view;
  }

  // 월드 위치에 있는 물체의 모델 행렬(카메라 상대). local은 회전·크기처럼 위치가 없는 부분.
  Mat4 model_relative(DVec3 world_position, const Mat4& local = Mat4::identity()) const {
    return Mat4::translation(to_float(world_position - eye)) * local;
  }
};

}  // namespace prism
