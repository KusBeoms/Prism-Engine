#include "prism/gfx/shadows.hpp"

#include <algorithm>
#include <cmath>

namespace prism::gfx {

namespace {

struct D3 {
  double x = 0, y = 0, z = 0;
};
D3 d3(Vec3 v) { return {double(v.x), double(v.y), double(v.z)}; }
D3 operator+(D3 a, D3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
D3 operator-(D3 a, D3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
D3 operator*(D3 a, double k) { return {a.x * k, a.y * k, a.z * k}; }
double dot3(D3 a, D3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
D3 cross3(D3 a, D3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
D3 norm3(D3 a) {
  const double l = std::sqrt(dot3(a, a));
  return l > 1e-12 ? a * (1.0 / l) : D3{0, 1, 0};
}

// 한 행에 a·p + b
void set_row(Mat4& m, int row, D3 a, double b) {
  m.at(row, 0) = float(a.x);
  m.at(row, 1) = float(a.y);
  m.at(row, 2) = float(a.z);
  m.at(row, 3) = float(b);
}

}  // namespace

std::array<double, kMaxCascades> cascade_splits(double near_plane, double distance, int count, double split) {
  std::array<double, kMaxCascades> out{};
  count = std::clamp(count, 1, kMaxCascades);
  const double n = std::max(near_plane, 0.05);
  const double f = std::max(distance, n * 2);
  const double lambda = std::clamp(split, 0.0, 1.0);
  for (int i = 0; i < count; ++i) {
    const double t = double(i + 1) / double(count);
    const double lg = n * std::pow(f / n, t);
    const double un = n + (f - n) * t;
    out[size_t(i)] = lambda * lg + (1 - lambda) * un;
  }
  out[size_t(count - 1)] = f;
  return out;
}

CascadeSet compute_cascades(const CascadeInput& in) {
  CascadeSet set;
  const int count = std::clamp(in.count, 1, kMaxCascades);
  const int tile = std::max(in.tile, 16);
  const std::array<double, kMaxCascades> splits = cascade_splits(in.near_plane, in.distance, count, in.split);

  // 카메라 틀
  const D3 fwd = norm3(d3(in.forward));
  D3 right = cross3(fwd, d3(in.up));
  if (dot3(right, right) < 1e-10) right = cross3(fwd, D3{0, 0, 1});
  right = norm3(right);
  const D3 up = cross3(right, fwd);
  const double ty = std::tan(double(in.fov_y) * 0.5);
  const double tx = ty * std::max(double(in.aspect), 1e-3);
  // 거리 d인 점의 앞쪽 깊이는 d·cos(모서리 반각) 이상
  const double cmin = 1.0 / std::sqrt(1.0 + tx * tx + ty * ty);

  // 빛 틀: L은 빛 쪽, (lr, lu)는 그림자 지도의 가로·세로
  const D3 L = norm3(d3(in.to_light));
  D3 lr = cross3(D3{0, 1, 0}, L);
  if (dot3(lr, lr) < 1e-8) lr = cross3(D3{0, 0, 1}, L);
  lr = norm3(lr);
  const D3 lu = cross3(L, lr);
  const D3 eye{in.eye.x, in.eye.y, in.eye.z};

  double start = in.near_plane;
  for (int i = 0; i < count; ++i) {
    const double z1 = splits[size_t(i)];
    const double z0 = std::max(double(in.near_plane), start * cmin);
    // 그 깊이 구간 절두체를 감싸는 구: 가운데는 보는 축 위
    const double k = tx * tx + ty * ty;
    const double zc = std::min(z1, 0.5 * (z0 + z1) * (1.0 + k));
    double r = 0;
    for (double z : {z0, z1})
      for (double sx : {-1.0, 1.0})
        for (double sy : {-1.0, 1.0}) {
          const D3 c = fwd * z + right * (sx * z * tx) + up * (sy * z * ty);
          const D3 d = c - fwd * zc;
          r = std::max(r, std::sqrt(dot3(d, d)));
        }
    r = std::ceil(r * 16.0) / 16.0;  // 크기가 조금씩 흔들리지 않게
    const double texel = 2.0 * r / double(tile);
    // 가운데를 월드의 빛 틀 텍셀 격자에 붙인다
    const D3 cw = eye + fwd * zc;
    const double cx = std::round(dot3(cw, lr) / texel) * texel;
    const double cy = std::round(dot3(cw, lu) / texel) * texel;
    const double cz = dot3(cw, L);
    const D3 snapped = lr * cx + lu * cy + L * cz;
    const D3 c = snapped - eye;  // 카메라 상대

    const double back = r, front = r + std::max(in.reach, 0.0);
    // lx = (p-c)·lr / r, ly = (p-c)·lu / r, depth = ((p-c)·L + back) / (back + front)
    const double inv_r = 1.0 / r, inv_d = 1.0 / (back + front);
    const D3 ax = lr * inv_r, ay = lu * inv_r, az = L * inv_d;
    const double bx = -dot3(c, ax), by = -dot3(c, ay), bz = -dot3(c, az) + back * inv_d;
    const int col = i % 2, row = i / 2;

    Mat4 rm;  // 클립: x = col - 0.5 + lx/2, y = 0.5 - row + ly/2
    set_row(rm, 0, ax * 0.5, bx * 0.5 + col - 0.5);
    set_row(rm, 1, ay * 0.5, by * 0.5 + 0.5 - row);
    set_row(rm, 2, az, bz);
    set_row(rm, 3, {0, 0, 0}, 1);
    Mat4 sm;  // 픽셀: px = T(col + 0.5 + lx/2), py = T(row + 0.5 - ly/2)
    const double T = tile;
    set_row(sm, 0, ax * (0.5 * T), T * (col + 0.5 + 0.5 * bx));
    set_row(sm, 1, ay * (-0.5 * T), T * (row + 0.5 - 0.5 * by));
    set_row(sm, 2, az, bz);
    set_row(sm, 3, {0, 0, 0}, 1);

    set.splits[size_t(i)] = float(z1);
    set.texel[size_t(i)] = float(texel);
    set.radius[size_t(i)] = float(r);
    set.center[size_t(i)] = {float(c.x), float(c.y), float(c.z)};
    set.raster[size_t(i)] = rm;
    set.sample[size_t(i)] = sm;
    start = z1;
  }
  set.count = count;
  return set;
}

}  // namespace prism::gfx
