#include "prism/city/terrain.hpp"

#include <cmath>
#include <stdexcept>

#include "prism/city/bytes.hpp"

namespace prism::city {
namespace {
void push_var(std::vector<std::uint8_t>& out, std::int64_t v) {
  while (v >= 0x80) {
    out.push_back(static_cast<std::uint8_t>((v & 0x7f) | 0x80));
    v /= 128;
  }
  out.push_back(static_cast<std::uint8_t>(v));
}
double read_var(const std::vector<std::uint8_t>& b, std::size_t& p) {
  double v = 0, m = 1;
  for (;;) {
    if (p >= b.size()) throw std::runtime_error("city-terrain: varint 데이터가 끝났다");
    const auto c = b[p++];
    v += (c & 0x7f) * m;
    if (c < 0x80) return v;
    m *= 128;
  }
}
std::int32_t to_int32(double v) {
  if (!std::isfinite(v)) return 0;
  const double t = std::trunc(v);
  const double m = std::fmod(t, 4294967296.0);
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::int64_t>(m < 0 ? m + 4294967296.0 : m)));
}

template <class F>
void for_cells(const Terrain& t, double x0, double z0, double x1, double z1, F&& f) {
  const int i0 = static_cast<int>(js::max(t.window.i0, std::floor((x0 - t.x0) / t.cell)));
  const int i1 = static_cast<int>(js::min(std::min(t.cols - 1, t.window.i1), std::ceil((x1 - t.x0) / t.cell)));
  const int j0 = static_cast<int>(js::max(t.window.j0, std::floor((z0 - t.z0) / t.cell)));
  const int j1 = static_cast<int>(js::min(std::min(t.rows - 1, t.window.j1), std::ceil((z1 - t.z0) / t.cell)));
  for (int j = j0; j <= j1; ++j)
    for (int i = i0; i <= i1; ++i) f(static_cast<std::size_t>(j) * static_cast<std::size_t>(t.cols) + static_cast<std::size_t>(i), t.x0 + i * t.cell, t.z0 + j * t.cell);
}

double lat(double i, double j, double seed) {
  const std::int64_t s = static_cast<std::int64_t>(js::imul(to_int32(i), 374761393)) + js::imul(to_int32(j), 668265263) +
                         js::imul(to_int32(seed), 2246822519LL);
  std::uint32_t h = static_cast<std::uint32_t>(s);
  h = static_cast<std::uint32_t>(js::imul(h ^ (h >> 13), 1274126177));
  h ^= h >> 16;
  return (static_cast<double>(h) / 4294967295.0) * 2 - 1;
}
double vnoise(double x, double z, double seed) {
  const double i = std::floor(x), j = std::floor(z), fx = x - i, fz = z - j, u = fx * fx * (3 - 2 * fx), v = fz * fz * (3 - 2 * fz);
  const double a = lat(i, j, seed), b = lat(i + 1, j, seed), c = lat(i, j + 1, seed), d = lat(i + 1, j + 1, seed);
  return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v;
}
std::array<double, 4> cr_w(double f) {
  return {(-f * f * f + 2 * f * f - f) / 2, (3 * f * f * f - 5 * f * f + 2) / 2, (-3 * f * f * f + 4 * f * f + f) / 2, (f * f * f - f * f) / 2};
}
}  // namespace

std::string encode_heights(const std::vector<double>& cm) {
  std::vector<std::uint8_t> out;
  double prev = 0;
  for (double c : cm) {
    const double v = js::round(c), d = v - prev;
    push_var(out, static_cast<std::int64_t>(d >= 0 ? d * 2 : -d * 2 - 1));
    prev = v;
  }
  return bytes_to_b64(out);
}
std::vector<std::int32_t> decode_heights(std::string_view b64, std::size_t n) {
  const auto b = b64_to_bytes(b64);
  std::size_t p = 0;
  std::vector<std::int32_t> cm(n);
  double prev = 0;
  for (std::size_t i = 0; i < n; ++i) {
    const double z = read_var(b, p);
    prev += std::fmod(z, 2) != 0 ? -(z + 1) / 2 : z / 2;
    cm[i] = to_int32(prev);
  }
  if (p != b.size()) throw std::runtime_error("city-terrain: 높이 데이터 길이가 격자와 맞지 않는다");
  return cm;
}
std::string encode_land(const std::vector<std::uint8_t>& land) {
  std::vector<std::uint8_t> out;
  int cur = 0;
  std::int64_t run = 0;
  for (auto l : land) {
    const int v = l ? 1 : 0;
    if (v == cur) ++run;
    else { push_var(out, run); cur = v; run = 1; }
  }
  push_var(out, run);
  return bytes_to_b64(out);
}
std::vector<std::uint8_t> decode_land(std::string_view b64, std::size_t n) {
  const auto b = b64_to_bytes(b64);
  std::size_t p = 0, i = 0;
  int cur = 0;
  std::vector<std::uint8_t> land(n, 0);
  while (p < b.size()) {
    const auto run = static_cast<std::size_t>(read_var(b, p));
    if (i + run > n) throw std::runtime_error("city-terrain: 마스크 길이가 격자보다 길다");
    if (cur) for (std::size_t k = i; k < i + run; ++k) land[k] = 1;
    i += run;
    cur ^= 1;
  }
  if (i != n) throw std::runtime_error("city-terrain: 마스크 길이가 격자와 맞지 않는다");
  return land;
}
std::string checksum_cm(const std::vector<std::int32_t>& cm) {
  std::uint32_t h = 0x811c9dc5u;
  for (auto v : cm) {
    const auto u = static_cast<std::uint32_t>(v);
    for (int s = 0; s < 32; s += 8) {
      h ^= (u >> s) & 255u;
      h = static_cast<std::uint32_t>(js::imul(h, 0x01000193));
    }
  }
  static const char* hex = "0123456789abcdef";
  std::string o(8, '0');
  for (int k = 0; k < 8; ++k) o[static_cast<std::size_t>(7 - k)] = hex[(h >> (4 * k)) & 15];
  return o;
}

Terrain make_terrain(const HeightGridRef& g, const std::vector<std::int32_t>& cm) {
  const std::size_t n = static_cast<std::size_t>(g.cols) * static_cast<std::size_t>(g.rows);
  if (cm.size() != n) throw std::runtime_error("citygen: 높이 배열 길이가 cols*rows 와 다르다");
  Terrain t;
  t.cell = g.cell; t.x0 = g.x0; t.z0 = g.z0; t.cols = g.cols; t.rows = g.rows;
  t.h.resize(n);
  for (std::size_t i = 0; i < n; ++i) t.h[i] = cm[i] / 100.0;
  t.road.assign(n, 0);
  return t;
}
Terrain terrain_from_source(const CitySource& src, const std::vector<std::int32_t>* base) {
  const auto& g = src.grid;
  const std::size_t n = static_cast<std::size_t>(g.cols) * static_cast<std::size_t>(g.rows);
  std::vector<std::int32_t> cm;
  if (g.data) cm = decode_heights(*g.data, n);
  else if (base) {
    if (base->size() != n) throw std::runtime_error("citygen: 기본 높이 격자 크기가 원본 격자와 다르다");
    cm = *base;
  } else throw std::runtime_error("citygen: terrain.grid.data 가 없고 기본 높이도 주어지지 않았다");
  if (g.hash && checksum_cm(cm) != *g.hash) throw std::runtime_error("citygen: 높이 격자 해시가 일치하지 않는다");
  return make_terrain(g, cm);
}

double sample_bilinear(const Terrain& t, double x, double z) {
  const double u = clamp((x - t.x0) / t.cell, 0, t.cols - 1), v = clamp((z - t.z0) / t.cell, 0, t.rows - 1);
  const double fi = js::min(std::floor(u), t.cols - 2), fj = js::min(std::floor(v), t.rows - 2);
  const double fu = u - fi, fv = v - fj;
  const auto i = static_cast<std::size_t>(fi), j = static_cast<std::size_t>(fj), c = static_cast<std::size_t>(t.cols);
  const double a = t.h[j * c + i], b = t.h[j * c + i + 1], d = t.h[(j + 1) * c + i], e = t.h[(j + 1) * c + i + 1];
  return a + (b - a) * fu + (d - a) * fv + (a - b - d + e) * fu * fv;
}
double sample_bicubic(const Terrain& t, double x, double z) {
  const double u = clamp((x - t.x0) / t.cell, 0, t.cols - 1), v = clamp((z - t.z0) / t.cell, 0, t.rows - 1);
  const double i = std::floor(u), j = std::floor(v);
  const auto wu = cr_w(u - i), wv = cr_w(v - j);
  double r = 0;
  for (int b = 0; b < 4; ++b) {
    const auto jj = static_cast<std::size_t>(clamp(j - 1 + b, 0, t.rows - 1));
    double row = 0;
    for (int a = 0; a < 4; ++a)
      row += wu[static_cast<std::size_t>(a)] * t.h[jj * static_cast<std::size_t>(t.cols) + static_cast<std::size_t>(clamp(i - 1 + a, 0, t.cols - 1))];
    r += wv[static_cast<std::size_t>(b)] * row;
  }
  return r;
}
double slope_at(const Terrain& t, double x, double z) {
  const double e = t.cell / 2;
  const double gx = (sample_bilinear(t, x + e, z) - sample_bilinear(t, x - e, z)) / (2 * e);
  const double gz = (sample_bilinear(t, x, z + e) - sample_bilinear(t, x, z - e)) / (2 * e);
  return hyp(gx, gz);
}
std::vector<float> slope_map(const Terrain& t) {
  const int c = t.cols;
  std::vector<float> out(static_cast<std::size_t>(t.cols) * static_cast<std::size_t>(t.rows));
  for (int j = 0; j < t.rows; ++j)
    for (int i = 0; i < c; ++i) {
      const int i0 = std::max(0, i - 1), i1 = std::min(c - 1, i + 1), j0 = std::max(0, j - 1), j1 = std::min(t.rows - 1, j + 1);
      auto H = [&](int jj, int ii) { return t.h[static_cast<std::size_t>(jj) * static_cast<std::size_t>(c) + static_cast<std::size_t>(ii)]; };
      const double gx = (H(j, i1) - H(j, i0)) / ((i1 - i0) * t.cell), gz = (H(j1, i) - H(j0, i)) / ((j1 - j0) * t.cell);
      out[static_cast<std::size_t>(j) * static_cast<std::size_t>(c) + static_cast<std::size_t>(i)] = static_cast<float>(hyp(gx, gz));
    }
  return out;
}

SiteReport site_report(const Terrain& t, double cx, double cz, double w, double d, double rotDeg, double maxSlope, double maxAlt) {
  const double th = (rotDeg * js::kPi) / 180, co = jsmath::cos(th), si = jsmath::sin(th);
  const int nx = static_cast<int>(js::max(3, std::ceil(w / (t.cell / 2)) + 1)), nz = static_cast<int>(js::max(3, std::ceil(d / (t.cell / 2)) + 1));
  double n = 0, mn = js::kInf, mx = -js::kInf, ms = 0, sumS = 0, sx = 0, sz = 0, sh = 0, sxx = 0, szz = 0, sxz = 0, sxh = 0, szh = 0;
  for (int a = 0; a < nx; ++a)
    for (int b = 0; b < nz; ++b) {
      const double lx = -w / 2 + (w * a) / (nx - 1), lz = -d / 2 + (d * b) / (nz - 1);
      const double x = cx + lx * co + lz * si, z = cz - lx * si + lz * co, hh = sample_bilinear(t, x, z), s = slope_at(t, x, z);
      n++; mn = js::min(mn, hh); mx = js::max(mx, hh); ms = js::max(ms, s); sumS += s;
      sx += lx; sz += lz; sh += hh; sxx += lx * lx; szz += lz * lz; sxz += lx * lz; sxh += lx * hh; szh += lz * hh;
    }
  const double mxl = sx / n, mzl = sz / n, mh = sh / n;
  const double cxx = sxx / n - mxl * mxl, czz = szz / n - mzl * mzl, cxz = sxz / n - mxl * mzl, cxh = sxh / n - mxl * mh, czh = szh / n - mzl * mh;
  const double det = cxx * czz - cxz * cxz;
  const double gx = std::fabs(det) > 1e-12 ? (cxh * czz - czh * cxz) / det : 0, gz = std::fabs(det) > 1e-12 ? (czh * cxx - cxh * cxz) / det : 0;
  const double plane = hyp(gx, gz);
  const bool okSlope = plane <= maxSlope && ms <= maxSlope * 2, okAlt = mx <= maxAlt;
  return {ms, sumS / n, plane, mn, mx, mx - mn, sample_bilinear(t, cx, cz), okSlope, okAlt, okSlope && okAlt};
}

double warp_at(const TerrainWarp& w, double x, double z) {
  double s = 0, a = 1, f = 1 / w.lambda, n = 0;
  for (int o = 0; o < 3; ++o) {
    s += a * vnoise(x * f + o * 17.3, z * f - o * 9.1, w.seed + o * 101);
    n += a; a *= 0.5; f *= 2;
  }
  return (w.amp * s) / n * 1.6;
}
void apply_pad(Terrain& t, const TerrainEdit& e) {
  const double y = e.y ? *e.y : sample_bilinear(t, e.x, e.z), k = clamp(10 / js::max(e.falloff, 2), 0.2, 5);
  const double R = e.r * (1 + (e.warp ? 0.18 : 0)) + js::min(300, 150 / k);
  for_cells(t, e.x - R, e.z - R, e.x + R, e.z + R, [&](std::size_t idx, double x, double z) {
    const double dd = hyp(x - e.x, z - e.z), wv = e.warp ? warp_at(*e.warp, x, z) : 0;
    const double rf = e.r * (1 + clamp(0.8 * wv, 0, 0.18));
    if (dd <= rf) { t.h[idx] = y; t.road[idx] |= 2; }
    else if (dd < R) {
      const double kk = e.warp ? k * clamp(1 + 0.5 * wv, 0.9, 1.2) : k, env = (dd - rf) * kk;
      t.h[idx] = clamp(t.h[idx], y - env, y + env);
    }
  });
}
void apply_brush(Terrain& t, const TerrainEdit& e) {
  const auto& pts = e.pts;
  if (pts.empty()) return;
  if (!e.times.empty()) return apply_dabs(t, e);
  std::vector<double> snapCopy;
  if (e.mode == "smooth") snapCopy = t.h;
  const std::vector<double>& snap = e.mode == "smooth" ? snapCopy : t.h;
  double target = 0;
  if (e.mode == "flatten") {
    for (const auto& p : pts) target += sample_bilinear(t, p[0], p[1]);
    target /= static_cast<double>(pts.size());
  }
  double xmn = js::kInf, xmx = -js::kInf, zmn = js::kInf, zmx = -js::kInf;
  for (const auto& p : pts) { xmn = js::min(xmn, p[0]); xmx = js::max(xmx, p[0]); zmn = js::min(zmn, p[1]); zmx = js::max(zmx, p[1]); }
  const double ext = e.r * (1 + (e.warp ? js::min(0.9, e.warp->amp * 1.6) : 0));
  for_cells(t, xmn - ext, zmn - ext, xmx + ext, zmx + ext, [&](std::size_t idx, double x, double z) {
    double d = js::kInf;
    if (pts.size() == 1) d = hyp(x - pts[0][0], z - pts[0][1]);
    else for (std::size_t k = 1; k < pts.size(); ++k) d = js::min(d, dist_point_seg(x, z, pts[k - 1], pts[k]));
    if (e.warp) d /= js::max(0.35, 1 + warp_at(*e.warp, x, z));
    if (d >= e.r) return;
    const double w = smooth01(1 - d / e.r), st = clamp(e.strength, 0, 1);
    const double lift = e.amount ? *e.amount : e.strength;
    if (e.mode == "raise") t.h[idx] += lift * w;
    else if (e.mode == "lower") t.h[idx] -= lift * w;
    else if (e.mode == "flatten") t.h[idx] += (target - t.h[idx]) * w * st;
    else {
      const int i = static_cast<int>(idx % static_cast<std::size_t>(t.cols)), j = static_cast<int>(idx / static_cast<std::size_t>(t.cols));
      double sum = 0, cnt = 0;
      for (int dj = -1; dj <= 1; ++dj)
        for (int di = -1; di <= 1; ++di) {
          const int ii = i + di, jj = j + dj;
          if (ii >= 0 && jj >= 0 && ii < t.cols && jj < t.rows) { sum += snap[static_cast<std::size_t>(jj) * static_cast<std::size_t>(t.cols) + static_cast<std::size_t>(ii)]; cnt++; }
        }
      t.h[idx] += (sum / cnt - t.h[idx]) * w * st;
    }
  });
}
void apply_dabs(Terrain& t, const TerrainEdit& e, std::size_t from, std::optional<double> goal) {
  if (e.pts.empty()) return;
  constexpr double kStep = 0.1, kRate = 6;  // 부드럽게는 0.1초마다 한 번 고른다. 세기 1이면 1초에 e^-6만 남는다
  const double st = clamp(e.strength, 0, 1), rate = e.amount ? *e.amount : e.strength;
  // 평평하게: 획을 시작한 자리의 높이로 맞춘다
  const double target = goal ? *goal : e.mode == "flatten" ? sample_bilinear(t, e.pts[0][0], e.pts[0][1]) : 0;
  const auto cols = static_cast<std::size_t>(t.cols);
  std::vector<std::pair<std::size_t, double>> next;
  for (std::size_t k = from; k < e.pts.size() && k < e.times.size(); ++k) {
    const double px = e.pts[k][0], pz = e.pts[k][1], time = e.times[k];
    auto each = [&](auto&& f) {
      for_cells(t, px - e.r, pz - e.r, px + e.r, pz + e.r, [&](std::size_t idx, double x, double z) {
        const double d = hyp(x - px, z - pz);
        if (d < e.r) f(idx, smooth01(1 - d / e.r));
      });
    };
    if (e.mode == "raise" || e.mode == "lower") {
      const double lift = (e.mode == "raise" ? rate : -rate) * time;
      each([&](std::size_t idx, double w) { t.h[idx] += lift * w; });
    } else if (e.mode == "flatten") {
      each([&](std::size_t idx, double w) { t.h[idx] += (target - t.h[idx]) * (1 - std::exp(-kRate * st * w * time)); });
    } else {
      for (double left = time; left > 1e-9; left -= kStep) {
        const double dt = js::min(left, kStep);
        next.clear();
        each([&](std::size_t idx, double w) {
          const std::size_t i = idx % cols, j = idx / cols;
          double sum = 0, cnt = 0;
          for (std::size_t jj = j ? j - 1 : 0; jj <= j + 1 && jj < static_cast<std::size_t>(t.rows); ++jj)
            for (std::size_t ii = i ? i - 1 : 0; ii <= i + 1 && ii < cols; ++ii) { sum += t.h[jj * cols + ii]; cnt++; }
          next.emplace_back(idx, t.h[idx] + (sum / cnt - t.h[idx]) * (1 - std::exp(-2 * kRate * st * w * dt)));
        });
        for (const auto& [idx, h] : next) t.h[idx] = h;
      }
    }
  }
}
void apply_pre_edits(Terrain& t, const std::vector<TerrainEdit>& edits) {
  for (const auto& e : edits) {
    if (e.kind == "pad") apply_pad(t, e);
    else if (e.kind == "brush") apply_brush(t, e);
    else if (e.kind == "path") apply_path(t, e);
  }
}

void apply_path(Terrain& t, const TerrainEdit& e) {
  if (e.pts.size() < 2) return;
  // 높이: 시작·끝 사이를 길이 비율로 곧게 잇는다
  std::vector<double> along(e.pts.size(), 0);
  for (std::size_t k = 1; k < e.pts.size(); ++k)
    along[k] = along[k - 1] + hyp(e.pts[k][0] - e.pts[k - 1][0], e.pts[k][1] - e.pts[k - 1][1]);
  const double total = js::max(along.back(), 1e-9);
  const double ya = e.y0 ? *e.y0 : sample_bilinear(t, e.pts.front()[0], e.pts.front()[1]);
  const double yb = e.y1 ? *e.y1 : sample_bilinear(t, e.pts.back()[0], e.pts.back()[1]);
  std::vector<CorridorVertex> v;
  const double hw = js::max(e.width, 0.5) / 2;
  for (std::size_t k = 0; k < e.pts.size(); ++k)
    v.push_back({e.pts[k][0], e.pts[k][1], ya + (yb - ya) * along[k] / total, hw, hw, hw, hw});
  carve_corridor(t, v, e.cut, e.fill, e.shoulder, false, 0, 0);
}

void carve_corridor(Terrain& t, const std::vector<CorridorVertex>& v, double cut, double fill, double shoulder, bool mark_road,
                    double pave_drop, double verge_rise) {
  const double cutR = js::max(cut, 0.5), fillR = js::max(fill, 0.5), reach = js::min(80, 14 * js::max(cutR, fillR));
  // 격자만 한 표를 다시 쓴다. 번호표(turn)가 이번 것이 아니면 비어 있는 칸이다
  struct Slot { double d = 0, h0 = 0; std::uint32_t turn = 0; };
  thread_local std::vector<Slot> best;
  thread_local std::uint32_t turn = 0;
  if (best.size() != t.h.size() || ++turn == 0) { best.assign(t.h.size(), {}); turn = 1; }
  for (std::size_t k = 1; k < v.size(); ++k) {
    const auto& a = v[k - 1];
    const auto& b = v[k];
    const double dx = b.x - a.x, dz = b.z - a.z, l2 = dx * dx + dz * dz, l = std::sqrt(l2);
    if (l < 1e-9) continue;
    const double wmax = js::max({a.hwL, a.hwR, b.hwL, b.hwR}) + shoulder + reach;
    const double nx = -dz / l, nz = dx / l;
    for_cells(t, js::min(a.x, b.x) - wmax, js::min(a.z, b.z) - wmax, js::max(a.x, b.x) + wmax, js::max(a.z, b.z) + wmax, [&](std::size_t idx, double x, double z) {
      const double f = clamp(((x - a.x) * dx + (z - a.z) * dz) / l2, 0, 1), px = a.x + dx * f, pz = a.z + dz * f;
      const double dd = hyp(x - px, z - pz);
      const bool right = (x - px) * nx + (z - pz) * nz >= 0;
      Slot& e = best[idx];
      if (e.turn != turn) e = {js::kInf, t.h[idx], turn};
      if (dd >= e.d) return;
      e.d = dd;
      const double y = a.y + (b.y - a.y) * f;
      const double wc = right ? a.wcR + (b.wcR - a.wcR) * f : a.wcL + (b.wcL - a.wcL) * f;
      const double hw = (right ? a.hwR + (b.hwR - a.hwR) * f : a.hwL + (b.hwL - a.hwL) * f) + shoulder;
      if (dd <= wc) { t.h[idx] = y - pave_drop; if (mark_road) t.road[idx] |= 1; }
      else if (dd <= hw) { t.h[idx] = y + verge_rise; if (mark_road) t.road[idx] |= 1; }
      else {
        const double ex = dd - hw, base = y + verge_rise;
        t.h[idx] = e.h0 > base ? js::min(e.h0, base + ex / cutR) : js::max(e.h0, base - ex / fillR);
      }
    });
  }
}
void raster_triangles(Terrain& t, const std::vector<double>& tris, double drop) {
  for (std::size_t q = 0; q + 8 < tris.size(); q += 9) {
    const double ax = tris[q], ay = tris[q + 1], az = tris[q + 2], bx = tris[q + 3], by = tris[q + 4], bz = tris[q + 5], cx = tris[q + 6], cy = tris[q + 7], cz = tris[q + 8];
    const double den = (bz - cz) * (ax - cx) + (cx - bx) * (az - cz);
    if (std::fabs(den) < 1e-9) continue;
    for_cells(t, js::min({ax, bx, cx}), js::min({az, bz, cz}), js::max({ax, bx, cx}), js::max({az, bz, cz}), [&](std::size_t idx, double x, double z) {
      const double w1 = ((bz - cz) * (x - cx) + (cx - bx) * (z - cz)) / den, w2 = ((cz - az) * (x - cx) + (ax - cx) * (z - cz)) / den, w3 = 1 - w1 - w2;
      if (w1 < -1e-6 || w2 < -1e-6 || w3 < -1e-6) return;
      t.h[idx] = w1 * ay + w2 * by + w3 * cy - drop;
      t.road[idx] |= 1;
    });
  }
}

std::vector<std::uint8_t> terrain_mask(const Terrain& t) {
  const auto sl = slope_map(t);
  std::vector<std::uint8_t> m(t.h.size());
  for (std::size_t i = 0; i < m.size(); ++i) {
    const double s = sl[i];
    m[i] = static_cast<std::uint8_t>((s < 0.03 ? 0 : s < defaults::kBuildingMaxSlope ? 1 : s < 0.3 ? 2 : 3) | (t.h[i] > defaults::kBuildingMaxAlt ? 4 : 0) | (t.road[i] ? 8 : 0));
  }
  return m;
}
Json encode_terrain_compiled(const Terrain& t, bool withMask) {
  std::vector<double> cm(t.h.size());
  for (std::size_t i = 0; i < cm.size(); ++i) cm[i] = to_int32(js::round(t.h[i] * 100));
  Json o = Json::object();
  o.set("cell", t.cell); o.set("x0", t.x0); o.set("z0", t.z0); o.set("cols", t.cols); o.set("rows", t.rows);
  o.set("heightData", encode_heights(cm));
  if (withMask) o.set("surfaceMask", encode_bytes_rle(terrain_mask(t)));
  return o;
}
}  // namespace prism::city
