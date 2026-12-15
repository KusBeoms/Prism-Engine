// 작은 수학: 벡터, 4x4 행렬, 카메라 투영. 헤더만 있고 의존성이 없다.
// 규칙
//  - 오른손 좌표계, y 위쪽. 카메라는 -z를 본다.
//  - Mat4는 열 우선(column-major): m[열 * 4 + 행]. WGSL mat4x4<f32>와 같은 배치라 그대로 올린다.
//  - 투영은 reverse-Z, 먼 평면 없음: 가까운 평면이 깊이 1, 무한히 먼 곳이 0. 깊이 비교는 Greater.
//  - 월드 위치는 double(DVec3)로 들고, GPU에는 카메라 기준 상대 위치(float)만 보낸다(카메라 상대 렌더링).
#pragma once

#include <cmath>
#include <cstdint>

namespace prism {

struct Vec3 {
  float x = 0, y = 0, z = 0;
  constexpr Vec3 operator+(Vec3 o) const { return {x + o.x, y + o.y, z + o.z}; }
  constexpr Vec3 operator-(Vec3 o) const { return {x - o.x, y - o.y, z - o.z}; }
  constexpr Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
  constexpr Vec3 operator-() const { return {-x, -y, -z}; }
  constexpr bool operator==(const Vec3&) const = default;
};

constexpr float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(Vec3 v) { return std::sqrt(dot(v, v)); }
inline Vec3 normalize(Vec3 v) {
  float l = length(v);
  return l > 0 ? v * (1.0f / l) : Vec3{};
}

struct Vec4 {
  float x = 0, y = 0, z = 0, w = 0;
};

// 월드 위치(미터). float로는 원점에서 수 km만 멀어져도 cm가 흔들려서 double로 둔다.
struct DVec3 {
  double x = 0, y = 0, z = 0;
  constexpr DVec3 operator+(DVec3 o) const { return {x + o.x, y + o.y, z + o.z}; }
  constexpr DVec3 operator-(DVec3 o) const { return {x - o.x, y - o.y, z - o.z}; }
  constexpr bool operator==(const DVec3&) const = default;
};

// double 차이를 float로: 카메라 근처의 상대 위치는 작아서 float로도 정확하다.
constexpr Vec3 to_float(DVec3 v) { return {float(v.x), float(v.y), float(v.z)}; }

struct Mat4 {
  float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

  constexpr float& at(int row, int col) { return m[col * 4 + row]; }
  constexpr float at(int row, int col) const { return m[col * 4 + row]; }

  static constexpr Mat4 identity() { return {}; }

  static constexpr Mat4 translation(Vec3 t) {
    Mat4 r;
    r.at(0, 3) = t.x;
    r.at(1, 3) = t.y;
    r.at(2, 3) = t.z;
    return r;
  }

  static constexpr Mat4 scale(Vec3 s) {
    Mat4 r;
    r.at(0, 0) = s.x;
    r.at(1, 1) = s.y;
    r.at(2, 2) = s.z;
    return r;
  }

  // y축 회전(라디안). 위에서 봤을 때 반시계(+x가 -z 쪽으로).
  static Mat4 rotation_y(float radians) {
    Mat4 r;
    float c = std::cos(radians), s = std::sin(radians);
    r.at(0, 0) = c;
    r.at(0, 2) = s;
    r.at(2, 0) = -s;
    r.at(2, 2) = c;
    return r;
  }

  constexpr Mat4 operator*(const Mat4& o) const {
    Mat4 r;
    for (int row = 0; row < 4; ++row)
      for (int col = 0; col < 4; ++col) {
        float v = 0;
        for (int k = 0; k < 4; ++k) v += at(row, k) * o.at(k, col);
        r.at(row, col) = v;
      }
    return r;
  }

  constexpr Vec4 operator*(Vec4 v) const {
    return {at(0, 0) * v.x + at(0, 1) * v.y + at(0, 2) * v.z + at(0, 3) * v.w,
            at(1, 0) * v.x + at(1, 1) * v.y + at(1, 2) * v.z + at(1, 3) * v.w,
            at(2, 0) * v.x + at(2, 1) * v.y + at(2, 2) * v.z + at(2, 3) * v.w,
            at(3, 0) * v.x + at(3, 1) * v.y + at(3, 2) * v.z + at(3, 3) * v.w};
  }
};

// 원근 투영, reverse-Z, 먼 평면 없음. fov_y는 라디안. 클립 z = near, w = -z_view.
// 깊이(z/w) = near / 거리: 가까운 평면에서 1, 멀어질수록 0에 가까워진다.
inline Mat4 perspective_reverse_z(float fov_y, float aspect, float near_plane) {
  float f = 1.0f / std::tan(fov_y * 0.5f);
  Mat4 r;
  r.at(0, 0) = f / aspect;
  r.at(1, 1) = f;
  r.at(2, 2) = 0;
  r.at(2, 3) = near_plane;
  r.at(3, 2) = -1;
  r.at(3, 3) = 0;
  return r;
}

// 직교 투영, reverse-Z: 눈 앞 0m에서 깊이 1, depth m에서 0. width·height는 보이는 넓이(m).
inline Mat4 ortho_reverse_z(float width, float height, float depth) {
  Mat4 r;
  r.at(0, 0) = 2.0f / width;
  r.at(1, 1) = 2.0f / height;
  r.at(2, 2) = 1.0f / depth;  // z_view는 앞쪽이 음수: z = 1 + z_view/depth
  r.at(2, 3) = 1.0f;
  return r;
}

// 보기 행렬: eye에서 target을 본다. 카메라 상대 렌더링에서는 eye를 원점(0,0,0)으로 준다.
inline Mat4 look_at(Vec3 eye, Vec3 target, Vec3 up) {
  Vec3 f = normalize(target - eye);
  Vec3 s = normalize(cross(f, up));
  Vec3 u = cross(s, f);
  Mat4 r;
  r.at(0, 0) = s.x;
  r.at(0, 1) = s.y;
  r.at(0, 2) = s.z;
  r.at(1, 0) = u.x;
  r.at(1, 1) = u.y;
  r.at(1, 2) = u.z;
  r.at(2, 0) = -f.x;
  r.at(2, 1) = -f.y;
  r.at(2, 2) = -f.z;
  r.at(0, 3) = -dot(s, eye);
  r.at(1, 3) = -dot(u, eye);
  r.at(2, 3) = dot(f, eye);
  return r;
}

// 역행렬 (여인수 전개, double로 계산). 특이 행렬이면 단위 행렬.
// 투영 × 보기 행렬을 되돌려 화면 점에서 시선 방향을 얻는 데 쓴다(하늘·TAA 재투영).
inline Mat4 inverse(const Mat4& a) {
  double m[16];
  for (int i = 0; i < 16; ++i) m[i] = double(a.m[i]);
  double inv[16];
  inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
  inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
  inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
  inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
  inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
  inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
  inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
  inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
  inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
  inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
  inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
  inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
  inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
  inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
  inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
  inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
  const double det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
  if (det == 0 || !std::isfinite(det)) return Mat4::identity();
  Mat4 r;
  for (int i = 0; i < 16; ++i) r.m[i] = float(inv[i] / det);
  return r;
}

inline constexpr float kPi = 3.14159265358979323846f;

}  // namespace prism
