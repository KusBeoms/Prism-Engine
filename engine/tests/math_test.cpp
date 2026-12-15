#include <cmath>

#include "check.hpp"
#include "prism/math.hpp"
#include "prism/world/camera.hpp"
#include "prism/world/origin.hpp"

using namespace prism;

namespace {
bool near_eq(float a, float b, float eps = 1e-5f) { return std::fabs(a - b) <= eps; }
Vec4 project(const Mat4& m, Vec3 p) { return m * Vec4{p.x, p.y, p.z, 1}; }
}  // namespace

TEST_CASE("math: 행렬 곱과 이동") {
  Mat4 t = Mat4::translation({1, 2, 3});
  Mat4 s = Mat4::scale({2, 2, 2});
  Vec4 p = project(t * s, {1, 1, 1});  // 먼저 크기, 그다음 이동
  CHECK(near_eq(p.x, 3) && near_eq(p.y, 4) && near_eq(p.z, 5) && near_eq(p.w, 1));
  Mat4 i = Mat4::identity() * t;
  for (int k = 0; k < 16; ++k) CHECK(i.m[k] == t.m[k]);
}

TEST_CASE("math: y축 회전은 위에서 볼 때 반시계") {
  Vec4 p = project(Mat4::rotation_y(kPi / 2), {1, 0, 0});
  CHECK(near_eq(p.x, 0) && near_eq(p.z, -1));
}

TEST_CASE("math: reverse-Z 투영(가까운 평면 1, 멀수록 0)") {
  Mat4 proj = perspective_reverse_z(kPi / 2, 1.0f, 0.5f);
  Vec4 at_near = project(proj, {0, 0, -0.5f});
  CHECK(near_eq(at_near.z / at_near.w, 1.0f));
  Vec4 far = project(proj, {0, 0, -1000.0f});
  float d = far.z / far.w;
  CHECK(d > 0 && d < 0.001f);
  // fov 90도: 거리 1에서 y = 1이 화면 맨 위
  Vec4 top = project(proj, {0, 1, -1});
  CHECK(near_eq(top.y / top.w, 1.0f));
}

TEST_CASE("math: look_at은 앞을 -z로 둔다") {
  Mat4 view = look_at({0, 0, 0}, {1, 0, 0}, {0, 1, 0});
  Vec4 p = project(view, {5, 0, 0});
  CHECK(near_eq(p.x, 0) && near_eq(p.y, 0) && near_eq(p.z, -5));
}

TEST_CASE("camera: 먼 월드 좌표도 카메라 근처는 정밀하다") {
  // 4000 km 떨어진 곳. float로 바로 쓰면 0.5 m 단위로 반올림된다.
  DVec3 base{4'000'000.0, 0, -4'000'000.0};
  Camera cam;
  cam.eye = base + DVec3{0, 1.5, 10};
  cam.target = base;
  Mat4 model = cam.model_relative(base + DVec3{0.013, 0, 0});
  CHECK(near_eq(model.at(0, 3), 0.013f, 1e-6f));
  CHECK(near_eq(model.at(2, 3), -10.0f, 1e-6f));
  CHECK(float(base.x + 0.013) == float(base.x));  // 같은 값을 float로 바로 쓰면 13 mm가 사라진다
}

TEST_CASE("origin: 셀 좌표는 TS world/origin.ts와 같다") {
  CellPos c = to_cell(-1.0, 513.5);
  CHECK(c.cx == -1 && c.cz == 2);
  CHECK(c.x == 255.0 && c.z == 1.5);
  DVec3 w = from_cell(c);
  CHECK(w.x == -1.0 && w.z == 513.5);
  CHECK(cell_key(-1, 2) == "-1,2");
}

TEST_CASE("math: 역행렬은 투영·보기 행렬을 되돌린다") {
  Mat4 vp = perspective_reverse_z(kPi / 3, 1.6f, 0.5f) * look_at({0, 0, 0}, {1, -0.3f, 2}, {0, 1, 0});
  Mat4 id = inverse(vp) * vp;
  for (int r = 0; r < 4; ++r)
    for (int c = 0; c < 4; ++c) CHECK(near_eq(id.at(r, c), r == c ? 1.0f : 0.0f, 1e-4f));
  Vec4 p = project(vp, {3, 1, 7});
  Vec4 back = inverse(vp) * p;
  CHECK(near_eq(back.x / back.w, 3, 1e-3f) && near_eq(back.y / back.w, 1, 1e-3f) && near_eq(back.z / back.w, 7, 1e-3f));
  Mat4 o = ortho_reverse_z(10, 5, 100) * Mat4::translation({1, 2, 3});
  Mat4 oi = inverse(o) * o;
  CHECK(near_eq(oi.at(0, 3), 0, 1e-5f) && near_eq(oi.at(2, 2), 1, 1e-5f));
}
