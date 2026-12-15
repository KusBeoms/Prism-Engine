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

  // 투영 * 보기 (카메라가 원점에 있는 좌표계)
  Mat4 view_proj(float aspect) const {
    Mat4 view = look_at({}, to_float(target - eye), up);
    return perspective_reverse_z(fov_y, aspect, near_plane) * view;
  }

  // 월드 위치에 있는 물체의 모델 행렬(카메라 상대). local은 회전·크기처럼 위치가 없는 부분.
  Mat4 model_relative(DVec3 world_position, const Mat4& local = Mat4::identity()) const {
    return Mat4::translation(to_float(world_position - eye)) * local;
  }
};

}  // namespace prism
