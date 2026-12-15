#include "prism/kit/geo.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "prism/kit/rng.hpp"

namespace prism::kit {

namespace {

constexpr double kPi = 3.14159265358979323846;

// 넓이 0 삼각형을 버리는 삼각형 수프(TS의 Soup). JS 숫자처럼 double로 쌓는다.
struct Soup {
  std::vector<double> pos;
  void tri(const V3& a, const V3& b, const V3& c) {
    const double ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2];
    const double vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
    const double cx = uy * vz - uz * vy, cy = uz * vx - ux * vz, cz = ux * vy - uy * vx;
    if (cx * cx + cy * cy + cz * cz < 1e-10) return;
    pos.insert(pos.end(), {a[0], a[1], a[2], b[0], b[1], b[2], c[0], c[1], c[2]});
  }
  void quad(const V3& a, const V3& b, const V3& c, const V3& d) {
    tri(a, b, c);
    tri(a, c, d);
  }
};

using XZ = std::array<double, 2>;

// 수프 → 색칠·회전·이동한 지오메트리 (sy: 세로 스케일)
Geo build(const Soup& s, Hex color, double x, double y, double z, double ry, double sy = 1) {
  const auto& p = s.pos;
  Geo g;
  g.position.resize(p.size());
  g.color.resize(p.size());
  const auto col = rgb(color);
  const double c = std::cos(ry), n = std::sin(ry);
  for (std::size_t i = 0; i < p.size(); i += 3) {
    g.position[i] = static_cast<float>(p[i] * c + p[i + 2] * n + x);
    g.position[i + 1] = static_cast<float>(p[i + 1] * sy + y);
    g.position[i + 2] = static_cast<float>(-p[i] * n + p[i + 2] * c + z);
    g.color[i] = col[0];
    g.color[i + 1] = col[1];
    g.color[i + 2] = col[2];
  }
  g.compute_normals();
  return g;
}

// 위에서 봐서 반시계 방향인 n각형 고리
std::vector<XZ> ngon(int n, double r) {
  std::vector<XZ> out(static_cast<std::size_t>(n));
  for (int i = 0; i < n; ++i) {
    const double a = (static_cast<double>(i) / n) * kPi * 2;
    out[static_cast<std::size_t>(i)] = {r * std::cos(a), -r * std::sin(a)};
  }
  return out;
}
// 같은 방향의 직사각형 고리(4점)
std::vector<XZ> rect(double w, double d) { return {{w / 2, -d / 2}, {-w / 2, -d / 2}, {-w / 2, d / 2}, {w / 2, d / 2}}; }

// 아래 고리 → 위 고리(높이 h) 옆면 + 윗면/아랫면 부채꼴
Soup loft(const std::vector<XZ>& bottom, const std::vector<XZ>& top, double h) {
  Soup s;
  const std::size_t n = bottom.size();
  auto B = [&](std::size_t i) -> V3 { return {bottom[i % n][0], 0, bottom[i % n][1]}; };
  auto T = [&](std::size_t i) -> V3 { return {top[i % n][0], h, top[i % n][1]}; };
  for (std::size_t i = 0; i < n; ++i) s.quad(B(i), B(i + 1), T(i + 1), T(i));
  for (std::size_t i = 1; i + 1 < n; ++i) {
    s.tri(T(0), T(i), T(i + 1));
    s.tri(B(0), B(i + 1), B(i));
  }
  return s;
}

V3 lerp(const V3& a, const V3& b, double t) {
  return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
}

double length(const V3& v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

// three Vector3.normalize: 1/길이를 곱한다(길이 0이면 그대로)
V3 normalize(const V3& v) {
  const double l = length(v);
  const double k = 1 / (l != 0 ? l : 1);
  return {v[0] * k, v[1] * k, v[2] * k};
}

// three r128 PolyhedronGeometry(이코사면체)의 위치. 면을 detail로 나누고 반지름 구에 올린다.
std::vector<float> icosahedron(double radius, int detail) {
  const double t = (1 + std::sqrt(5.0)) / 2;
  const double v[] = {-1, t, 0, 1, t, 0, -1, -t, 0, 1, -t, 0, 0, -1, t, 0, 1, t,
                      0, -1, -t, 0, 1, -t, t, 0, -1, t, 0, 1, -t, 0, -1, -t, 0, 1};
  const int idx[] = {0, 11, 5, 0, 5, 1, 0, 1, 7, 0, 7, 10, 0, 10, 11, 1, 5, 9, 5, 11, 4, 11, 10, 2, 10, 7, 6, 7, 1, 8,
                     3, 9, 4, 3, 4, 2, 3, 2, 6, 3, 6, 8, 3, 8, 9, 4, 9, 5, 2, 4, 11, 6, 2, 10, 8, 6, 7, 9, 8, 1};
  auto vert = [&](int i) -> V3 { return {v[i * 3], v[i * 3 + 1], v[i * 3 + 2]}; };
  std::vector<double> buf;
  auto push = [&](const V3& p) { buf.insert(buf.end(), {p[0], p[1], p[2]}); };
  const int cols = detail + 1;
  for (std::size_t f = 0; f < std::size(idx); f += 3) {
    const V3 a = vert(idx[f]), b = vert(idx[f + 1]), c = vert(idx[f + 2]);
    std::vector<std::vector<V3>> grid(static_cast<std::size_t>(cols + 1));
    for (int i = 0; i <= cols; ++i) {
      const V3 aj = lerp(a, c, static_cast<double>(i) / cols), bj = lerp(b, c, static_cast<double>(i) / cols);
      const int rows = cols - i;
      for (int j = 0; j <= rows; ++j) {
        grid[static_cast<std::size_t>(i)].push_back(j == 0 && i == cols ? aj
                                                                   : lerp(aj, bj, static_cast<double>(j) / rows));
      }
    }
    for (int i = 0; i < cols; ++i) {
      const auto& r0 = grid[static_cast<std::size_t>(i)];
      const auto& r1 = grid[static_cast<std::size_t>(i + 1)];
      for (int j = 0; j < 2 * (cols - i) - 1; ++j) {
        const std::size_t k = static_cast<std::size_t>(j / 2);
        if (j % 2 == 0) {
          push(r0[k + 1]);
          push(r1[k]);
          push(r0[k]);
        } else {
          push(r0[k + 1]);
          push(r1[k + 1]);
          push(r1[k]);
        }
      }
    }
  }
  std::vector<float> out(buf.size());
  for (std::size_t i = 0; i < buf.size(); i += 3) {
    const V3 n = normalize({buf[i], buf[i + 1], buf[i + 2]});
    for (std::size_t k = 0; k < 3; ++k) out[i + k] = static_cast<float>(n[k] * radius);
  }
  return out;
}

V3 read3(const std::vector<float>& a, std::size_t i) { return {a[i * 3], a[i * 3 + 1], a[i * 3 + 2]}; }
void write3(std::vector<float>& a, std::size_t i, const V3& v) {
  for (std::size_t k = 0; k < 3; ++k) a[i * 3 + k] = static_cast<float>(v[k]);
}

// 3×3 행렬(열 우선)을 위치에 곱하고 더한다.
void transform(Geo& g, const std::array<double, 9>& m, const V3& t, bool rotate_normals) {
  for (std::size_t i = 0; i < g.count(); ++i) {
    const V3 p = read3(g.position, i);
    write3(g.position, i,
           {m[0] * p[0] + m[3] * p[1] + m[6] * p[2] + t[0], m[1] * p[0] + m[4] * p[1] + m[7] * p[2] + t[1],
            m[2] * p[0] + m[5] * p[1] + m[8] * p[2] + t[2]});
    const V3 n = read3(g.normal, i);
    const V3 r = rotate_normals ? V3{m[0] * n[0] + m[3] * n[1] + m[6] * n[2], m[1] * n[0] + m[4] * n[1] + m[7] * n[2],
                                     m[2] * n[0] + m[5] * n[1] + m[8] * n[2]}
                                : n;
    write3(g.normal, i, normalize(r));
  }
}

constexpr std::array<double, 9> kIdentity3 = {1, 0, 0, 0, 1, 0, 0, 0, 1};

}  // namespace

void Geo::compute_normals() {
  normal.assign(position.size(), 0.0f);
  for (std::size_t i = 0; i + 2 < count(); i += 3) {
    const V3 a = read3(position, i), b = read3(position, i + 1), c = read3(position, i + 2);
    const V3 cb = {c[0] - b[0], c[1] - b[1], c[2] - b[2]}, ab = {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
    const V3 n = {cb[1] * ab[2] - cb[2] * ab[1], cb[2] * ab[0] - cb[0] * ab[2], cb[0] * ab[1] - cb[1] * ab[0]};
    for (std::size_t k = 0; k < 3; ++k) write3(normal, i + k, n);
  }
  // three의 normalizeNormals: float에 담긴 값을 다시 읽어 정규화한다.
  for (std::size_t i = 0; i < count(); ++i) write3(normal, i, normalize(read3(normal, i)));
}

Geo box(double w, double h, double d, Hex color, double x, double y, double z, double ry) {
  return build(loft(rect(w, d), rect(w, d), h), color, x, y, z, ry);
}
Geo taper(double wb, double db, double wt, double dt, double h, Hex color, double x, double y, double z, double ry) {
  return build(loft(rect(wb, db), rect(wt, dt), h), color, x, y, z, ry);
}
Geo gable(double w, double h, double d, Hex color, double x, double y, double z, double ry) {
  return build(loft(rect(w, d), rect(0, d), h), color, x, y, z, ry);
}
Geo prism(int n, double r, double h, Hex color, double x, double y, double z, double ry) {
  return build(loft(ngon(n, r), ngon(n, r), h), color, x, y, z, ry);
}
Geo cyl(double r, double h, Hex color, double x, double y, double z, double ry, int seg) {
  return prism(seg, r, h, color, x, y, z, ry);
}
Geo frustum(int n, double rb, double rt, double h, Hex color, double x, double y, double z, double ry) {
  return build(loft(ngon(n, rb), ngon(n, rt), h), color, x, y, z, ry);
}
Geo cone(double r, double h, Hex color, double x, double y, double z, double ry, int seg) {
  return frustum(seg, r, 0, h, color, x, y, z, ry);
}

Geo wedge(double w, double h, double d, Hex color, double x, double y, double z, double ry) {
  Soup s;
  const double hw = w / 2, hd = d / 2;
  const V3 a{-hw, 0, hd}, b{hw, 0, hd}, c{hw, 0, -hd}, e{-hw, 0, -hd}, f{hw, h, -hd}, g{-hw, h, -hd};
  s.quad(a, e, c, b);
  s.quad(a, b, f, g);
  s.quad(c, e, g, f);
  s.tri(b, c, f);
  s.tri(a, g, e);
  return build(s, color, x, y, z, ry);
}

Geo panel(double w, double h, Hex color, double x, double y, double z, double ry) {
  Soup s;
  s.quad({-w / 2, -h / 2, 0}, {w / 2, -h / 2, 0}, {w / 2, h / 2, 0}, {-w / 2, h / 2, 0});
  return build(s, color, x, y, z, ry);
}

Geo ico(double r, int detail, Hex color, double x, double y, double z, double ry, double sy) {
  const std::vector<float> p = icosahedron(r, detail);
  Soup s;
  for (std::size_t i = 0; i + 8 < p.size(); i += 9) {
    s.tri({p[i], p[i + 1], p[i + 2]}, {p[i + 3], p[i + 4], p[i + 5]}, {p[i + 6], p[i + 7], p[i + 8]});
  }
  return build(s, color, x, y, z, ry, sy);
}

Geo& wobble(Geo& geo, double amp, int seed) {
  auto q = [](double v) { return to_int32(js_round(v * 64)); };
  for (std::size_t i = 0; i < geo.count(); ++i) {
    const V3 p = read3(geo.position, i);
    const int32_t kx = q(p[0]), ky = q(p[1]), kz = q(p[2]);
    auto mix_key = [](int32_t a, int32_t b) {
      return to_int32(static_cast<double>(a) * 31 + static_cast<double>(b));
    };
    write3(geo.position, i,
           {p[0] + (hash2(kx, mix_key(ky, kz), seed) - 0.5) * 2 * amp,
            p[1] + (hash2(ky, mix_key(kz, kx), to_int32(seed + 1.0)) - 0.5) * 2 * amp,
            p[2] + (hash2(kz, mix_key(kx, ky), to_int32(seed + 2.0)) - 0.5) * 2 * amp});
  }
  geo.compute_normals();
  return geo;
}

Geo& speckle(Geo& geo, double amp, int seed) {
  for (std::size_t t = 0; t < geo.count(); t += 3) {
    const double k = 1 + (hash2(static_cast<int32_t>(t), seed, 7) - 0.5) * 2 * amp;
    for (std::size_t i = t; i < t + 3 && i < geo.count(); ++i) {
      const V3 c = read3(geo.color, i);
      write3(geo.color, i, {std::min(1.0, c[0] * k), std::min(1.0, c[1] * k), std::min(1.0, c[2] * k)});
    }
  }
  return geo;
}

Geo& gradient_y(Geo& geo, Hex bottom, Hex top) {
  double lo = std::numeric_limits<double>::infinity(), hi = -lo;
  for (std::size_t i = 0; i < geo.count(); ++i) {
    lo = std::min(lo, static_cast<double>(geo.position[i * 3 + 1]));
    hi = std::max(hi, static_cast<double>(geo.position[i * 3 + 1]));
  }
  const double span = hi - lo != 0 ? hi - lo : 1;
  for (std::size_t i = 0; i < geo.count(); ++i) {
    const auto c = rgb(mix(bottom, top, (geo.position[i * 3 + 1] - lo) / span));
    for (std::size_t k = 0; k < 3; ++k) geo.color[i * 3 + k] = c[k];
  }
  return geo;
}

Geo merge_placed(std::span<const Placed> list) {
  std::size_t total = 0;
  bool surface = false;
  for (const Placed& it : list) {
    total += it.g->count();
    surface = surface || !it.g->surface.empty();
  }
  Geo out;
  out.position.resize(total * 3);
  out.normal.resize(total * 3);
  out.color.assign(total * 3, 1.0f);
  if (surface) out.surface.resize(total * 3);
  std::size_t o = 0;
  for (const Placed& it : list) {
    const Geo& g = *it.g;
    const double c = std::cos(it.ry), sn = std::sin(it.ry);
    const bool has_color = !g.color.empty(), has_surface = !g.surface.empty();
    for (std::size_t i = 0; i < g.count() * 3; i += 3, o += 3) {
      const double px = g.position[i], py = g.position[i + 1], pz = g.position[i + 2];
      out.position[o] = static_cast<float>((px * c + pz * sn) * it.s + it.x);
      out.position[o + 1] = static_cast<float>(py * it.s + it.y);
      out.position[o + 2] = static_cast<float>((-px * sn + pz * c) * it.s + it.z);
      const double nx = g.normal[i], ny = g.normal[i + 1], nz = g.normal[i + 2];
      out.normal[o] = static_cast<float>(nx * c + nz * sn);
      out.normal[o + 1] = static_cast<float>(ny);
      out.normal[o + 2] = static_cast<float>(-nx * sn + nz * c);
      if (surface) {
        out.surface[o] = has_surface ? g.surface[i] : 0.0f;
        out.surface[o + 1] = has_surface ? g.surface[i + 1] : 4.0f;
        out.surface[o + 2] = has_surface ? g.surface[i + 2] : 0.0f;
      }
      if (has_color) {
        out.color[o] = g.color[i];
        out.color[o + 1] = g.color[i + 1];
        out.color[o + 2] = g.color[i + 2];
      }
    }
  }
  return out;
}

Geo merge(std::span<const Geo> list) {
  std::vector<Placed> placed;
  placed.reserve(list.size());
  for (const Geo& g : list) placed.push_back({.g = &g});
  return merge_placed(placed);
}

Geo beam(const V3& a, const V3& b, double width, Hex color, double depth) {
  const V3 d = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
  const double len = length(d);
  Geo g = box(width, len, depth, color);
  transform(g, kIdentity3, {0, -len / 2, 0}, false);
  // three Quaternion.setFromUnitVectors((0,1,0), d) → makeRotationFromQuaternion
  const V3 to = normalize(d);
  double qx, qy, qz, qw;
  const double r = to[1] + 1;
  if (r < std::numeric_limits<double>::epsilon()) {
    qx = 0, qy = 0, qz = 1, qw = 0;
  } else {
    qx = to[2], qy = 0, qz = -to[0], qw = r;
  }
  const double ql = std::sqrt(qx * qx + qy * qy + qz * qz + qw * qw);
  if (ql == 0) {
    qx = qy = qz = 0, qw = 1;
  } else {
    qx /= ql, qy /= ql, qz /= ql, qw /= ql;
  }
  const double x2 = qx + qx, y2 = qy + qy, z2 = qz + qz;
  const double xx = qx * x2, xy = qx * y2, xz = qx * z2, yy = qy * y2, yz = qy * z2, zz = qz * z2;
  const double wx = qw * x2, wy = qw * y2, wz = qw * z2;
  const std::array<double, 9> m = {1 - (yy + zz), xy + wz, xz - wy, xy - wz, 1 - (xx + zz),
                                   yz + wx,       xz + wy, yz - wx, 1 - (xx + yy)};
  transform(g, m, {0, 0, 0}, true);
  transform(g, kIdentity3, {(a[0] + b[0]) * 0.5, (a[1] + b[1]) * 0.5, (a[2] + b[2]) * 0.5}, false);
  return g;
}

std::vector<Geo> ring(double radius, double width, Hex color, double x, double y, double z, double tilt,
                      int segments) {
  auto point = [&](double a) -> V3 {
    return {x + std::cos(a) * radius, y + std::sin(a) * radius * std::cos(tilt),
            z + std::sin(a) * radius * std::sin(tilt)};
  };
  std::vector<Geo> out;
  out.reserve(static_cast<std::size_t>(segments));
  for (int i = 0; i < segments; ++i) {
    out.push_back(beam(point(i * kPi * 2 / segments), point((i + 1) * kPi * 2 / segments), width, color));
  }
  return out;
}

}  // namespace prism::kit
