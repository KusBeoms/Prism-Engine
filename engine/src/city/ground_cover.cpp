#include "prism/city/ground_cover.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <string>

namespace prism::city {
namespace {

const Json::Array& items(const Json& j) {
  static const Json::Array none;
  return j.is_arr() ? j.arr() : none;
}

struct Stroke {
  std::vector<std::array<double, 2>> pts;
  double r = 1;
  double x0 = 0, z0 = 0, x1 = 0, z1 = 0;  // 반경까지 넓힌 상자
};

bool read_stroke(const Json& s, Stroke* out) {
  out->pts.clear();
  for (const auto& p : items(s["pts"]))
    if (p.is_arr() && p.size() >= 2 && p[0].is_num() && p[1].is_num()) out->pts.push_back({p[0].as_num(), p[1].as_num()});
  out->r = s.num("r", 0);
  if (out->pts.empty() || !(out->r > 0)) return false;
  out->x0 = out->x1 = out->pts[0][0];
  out->z0 = out->z1 = out->pts[0][1];
  for (const auto& p : out->pts) {
    out->x0 = std::min(out->x0, p[0]);
    out->x1 = std::max(out->x1, p[0]);
    out->z0 = std::min(out->z0, p[1]);
    out->z1 = std::max(out->z1, p[1]);
  }
  out->x0 -= out->r;
  out->z0 -= out->r;
  out->x1 += out->r;
  out->z1 += out->r;
  return true;
}

// 점에서 획(꺾은 선)까지 거리
double dist(const Stroke& s, double x, double z) {
  if (s.pts.size() == 1) return std::hypot(x - s.pts[0][0], z - s.pts[0][1]);
  double best = 1e300;
  for (std::size_t k = 1; k < s.pts.size(); ++k) {
    const double ax = s.pts[k - 1][0], az = s.pts[k - 1][1], dx = s.pts[k][0] - ax, dz = s.pts[k][1] - az;
    const double l2 = dx * dx + dz * dz;
    const double f = l2 > 0 ? std::clamp(((x - ax) * dx + (z - az) * dz) / l2, 0.0, 1.0) : 0.0;
    best = std::min(best, std::hypot(x - ax - dx * f, z - az - dz * f));
  }
  return best;
}

double ease01(double v) {
  v = std::clamp(v, 0.0, 1.0);
  return v * v * (3 - 2 * v);
}

uint32_t hash3(int32_t a, int32_t b, uint32_t c) {
  uint32_t h = 2166136261u;
  for (uint32_t v : {uint32_t(a), uint32_t(b), c}) {
    h = (h ^ v) * 16777619u;
    h ^= h >> 15;
    h *= 2246822519u;
    h ^= h >> 13;
  }
  return h;
}
double unit(uint32_t h) { return double(h & 0xffffffu) / double(0x1000000u); }

}  // namespace

std::vector<std::array<float, 3>> layer_weights(const Terrain& t, const Json& paint) {
  const std::size_t n = std::size_t(std::max(t.cols, 0)) * std::size_t(std::max(t.rows, 0));
  std::vector<std::array<float, 3>> w(n, {0, 0, 0});
  if (n == 0) return w;
  for (const auto& e : items(paint)) paint_layer(t, e, w);
  return w;
}

void paint_layer(const Terrain& t, const Json& e, std::vector<std::array<float, 3>>& w) {
  Stroke s;
  if (!read_stroke(e, &s)) return;
  const std::string layer = e.str("layer");
  int slot = -1;
  for (int k = 0; k < 3; ++k)
    if (layer == kGroundLayers[k]) slot = k;
  if (slot < 0 && layer != "clear") return;
  const double strength = std::clamp(e.num("strength", 1), 0.0, 1.0);
  const int i0 = std::max(0, int(std::floor((s.x0 - t.x0) / t.cell))), i1 = std::min(t.cols - 1, int(std::ceil((s.x1 - t.x0) / t.cell)));
  const int j0 = std::max(0, int(std::floor((s.z0 - t.z0) / t.cell))), j1 = std::min(t.rows - 1, int(std::ceil((s.z1 - t.z0) / t.cell)));
  for (int j = j0; j <= j1; ++j)
    for (int i = i0; i <= i1; ++i) {
      const double d = dist(s, t.x0 + i * t.cell, t.z0 + j * t.cell);
      if (d >= s.r) continue;
      const float f = float(ease01(1 - d / s.r) * strength);
      auto& v = w[std::size_t(j) * std::size_t(t.cols) + std::size_t(i)];
      for (int k = 0; k < 3; ++k) v[std::size_t(k)] += ((k == slot ? 1.0f : 0.0f) - v[std::size_t(k)]) * f;
    }
}

std::vector<GroundBox> foliage_blocks(const Json& colliders) {
  std::vector<GroundBox> blocks;
  for (const auto& c : items(colliders)) {
    if (c.num("y1", 0) - c.num("y0", 0) <= 3.5) continue;
    const Json& s = c["shape"];
    const std::string kind = s.str("t");
    if (kind == "aabb") blocks.push_back({s.num("x0", 0), s.num("z0", 0), s.num("x1", 0), s.num("z1", 0)});
    else if (kind == "obb") {
      const double r = std::hypot(s.num("hw", 0), s.num("hd", 0));
      blocks.push_back({s.num("cx", 0) - r, s.num("cz", 0) - r, s.num("cx", 0) + r, s.num("cz", 0) + r});
    }
  }
  return blocks;
}

Foliage scatter_foliage(const Terrain& t, const Json& foliage, const Json& colliders) {
  if (items(foliage).empty()) return {};
  return scatter_foliage(t, foliage, foliage_blocks(colliders), nullptr);
}

Foliage scatter_foliage(const Terrain& t, const Json& foliage, const std::vector<GroundBox>& blocks, const GroundBox* clip) {
  Foliage out;
  if (t.cols < 2 || t.rows < 2 || items(foliage).empty()) return out;
  const double tx1 = t.x0 + (t.cols - 1) * t.cell, tz1 = t.z0 + (t.rows - 1) * t.cell;
  for (int kind = 0; kind < 2; ++kind) {  // 0 풀, 1 나무
    const char* name = kind ? "tree" : "grass";
    const double cell = kind ? 4.0 : 1.0;
    std::vector<Stroke> strokes;
    std::vector<const Json*> src;
    double x0 = 1e300, z0 = 1e300, x1 = -1e300, z1 = -1e300;
    for (const auto& e : items(foliage)) {
      if (e.str("kind") != name) continue;
      Stroke s;
      if (!read_stroke(e, &s)) continue;
      x0 = std::min(x0, s.x0), z0 = std::min(z0, s.z0), x1 = std::max(x1, s.x1), z1 = std::max(z1, s.z1);
      strokes.push_back(std::move(s));
      src.push_back(&e);
    }
    if (strokes.empty()) continue;
    x0 = std::max(x0, t.x0), z0 = std::max(z0, t.z0), x1 = std::min(x1, tx1), z1 = std::min(z1, tz1);
    if (clip) x0 = std::max(x0, clip->x0), z0 = std::max(z0, clip->z0), x1 = std::min(x1, clip->x1), z1 = std::min(z1, clip->z1);
    const std::size_t cap = kind ? kMaxTrees : kMaxGrass;
    std::size_t& count = kind ? out.trees : out.grass;
    for (int j = int(std::floor(z0 / cell)); j <= int(std::floor(z1 / cell)) && !out.capped; ++j)
      for (int i = int(std::floor(x0 / cell)); i <= int(std::floor(x1 / cell)); ++i) {
        const uint32_t h = hash3(i, j, uint32_t(kind) * 7919u + 17u);
        const double x = (i + 0.15 + 0.7 * unit(h)) * cell, z = (j + 0.15 + 0.7 * unit(hash3(j, i, h))) * cell;
        if (x < t.x0 || z < t.z0 || x > tx1 || z > tz1) continue;
        // 마지막으로 덮은 획이 정한다
        const Json* last = nullptr;
        for (std::size_t k = strokes.size(); k-- > 0;)
          if (x >= strokes[k].x0 && x <= strokes[k].x1 && z >= strokes[k].z0 && z <= strokes[k].z1 && dist(strokes[k], x, z) < strokes[k].r) {
            last = src[k];
            break;
          }
        if (!last || last->flag("erase", false)) continue;
        const double p = std::clamp(last->num("density", 0) / 100.0 * cell * cell, 0.0, 1.0);
        if (unit(hash3(i, j, h ^ 0x9e3779b9u)) >= p) continue;
        const int gi = std::clamp(int(std::lround((x - t.x0) / t.cell)), 0, t.cols - 1);
        const int gj = std::clamp(int(std::lround((z - t.z0) / t.cell)), 0, t.rows - 1);
        const std::size_t gk = std::size_t(gj) * std::size_t(t.cols) + std::size_t(gi);
        if (gk < t.road.size() && t.road[gk]) continue;
        bool blocked = false;
        for (const GroundBox& b : blocks)
          if (x >= b.x0 && x <= b.x1 && z >= b.z0 && z <= b.z1) {
            blocked = true;
            break;
          }
        if (blocked) continue;
        if (count >= cap) {
          out.capped = true;
          break;
        }
        const uint32_t h2 = hash3(i ^ 0x5bd1e995, j, h);
        out.items.push_back({x, sample_bilinear(t, x, z), z, 0.75 + 0.5 * unit(h2), unit(h2 >> 7) * 2 * std::numbers::pi, kind == 1});
        ++count;
      }
  }
  return out;
}

}  // namespace prism::city
