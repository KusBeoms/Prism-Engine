#pragma once
// 도시를 8 m 타일로 나눈 표시판. 일감이 어디를 읽었는지, 무엇이 어디에서 바뀌었는지 적어
// 다시 돌려야 하는 일감만 고른다 (partial_build.hpp).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace prism::city {

struct TileGrid {
  static constexpr double kTile = 8;
  double x0 = 0, z0 = 0;
  int cols = 0, rows = 0, words = 0;
  static TileGrid over(double x0, double z0, double x1, double z1) {
    TileGrid g;
    g.x0 = x0, g.z0 = z0;
    g.cols = std::max(1, static_cast<int>(std::ceil((x1 - x0) / kTile)) + 1);
    g.rows = std::max(1, static_cast<int>(std::ceil((z1 - z0) / kTile)) + 1);
    g.words = (g.cols + 63) / 64;
    return g;
  }
  // 판 밖은 가장자리 타일로 모은다. 겹치는 두 네모는 모은 뒤에도 겹친다
  int col(double x) const { return static_cast<int>(std::clamp(std::floor((x - x0) / kTile), 0.0, static_cast<double>(cols - 1))); }
  int row(double z) const { return static_cast<int>(std::clamp(std::floor((z - z0) / kTile), 0.0, static_cast<double>(rows - 1))); }
};

/** 표시한 타일만 간직하는 줄인 판 */
struct TileSet {
  int w0 = 0, w1 = 0, j0 = 0, j1 = 0;
  std::vector<std::uint64_t> bits;
};

class TileMap {
 public:
  explicit TileMap(const TileGrid& g = {}) : g_(g), bits_(static_cast<std::size_t>(g.words) * static_cast<std::size_t>(g.rows)) { reset_box(); }
  void mark(double x0, double z0, double x1, double z1) {
    const int i0 = g_.col(x0), i1 = g_.col(x1), a = g_.row(z0), b = g_.row(z1), p = i0 >> 6, q = i1 >> 6;
    const std::uint64_t lo = ~0ull << (i0 & 63), hi = ~0ull >> (63 - (i1 & 63));
    w0_ = std::min(w0_, p), w1_ = std::max(w1_, q + 1), j0_ = std::min(j0_, a), j1_ = std::max(j1_, b + 1);
    for (int j = a; j <= b; ++j) {
      auto* row = &bits_[static_cast<std::size_t>(j) * static_cast<std::size_t>(g_.words)];
      if (p == q) { row[p] |= lo & hi; continue; }
      row[p] |= lo;
      for (int w = p + 1; w < q; ++w) row[w] = ~0ull;
      row[q] |= hi;
    }
  }
  bool empty() const { return w0_ >= w1_; }
  bool hits(const TileSet& s) const {
    for (int j = std::max(s.j0, j0_); j < std::min(s.j1, j1_); ++j)
      for (int w = std::max(s.w0, w0_); w < std::min(s.w1, w1_); ++w)
        if (bits_[at(j, w)] & s.bits[static_cast<std::size_t>(j - s.j0) * static_cast<std::size_t>(s.w1 - s.w0) + static_cast<std::size_t>(w - s.w0)]) return true;
    return false;
  }
  bool hits(double x0, double z0, double x1, double z1) const {
    if (empty()) return false;
    for (int j = g_.row(z0); j <= g_.row(z1); ++j)
      for (int i = g_.col(x0); i <= g_.col(x1); ++i)
        if (bits_[at(j, i >> 6)] >> (i & 63) & 1) return true;
    return false;
  }
  /** 표시한 것을 떼어 가고 비운다 */
  TileSet take() {
    TileSet s;
    if (!empty()) {
      s.w0 = w0_, s.w1 = w1_, s.j0 = j0_, s.j1 = j1_;
      s.bits.reserve(static_cast<std::size_t>(w1_ - w0_) * static_cast<std::size_t>(j1_ - j0_));
      for (int j = j0_; j < j1_; ++j)
        for (int w = w0_; w < w1_; ++w) { s.bits.push_back(bits_[at(j, w)]); bits_[at(j, w)] = 0; }
    }
    reset_box();
    return s;
  }

 private:
  std::size_t at(int j, int w) const { return static_cast<std::size_t>(j) * static_cast<std::size_t>(g_.words) + static_cast<std::size_t>(w); }
  void reset_box() { w0_ = 1 << 30, w1_ = 0, j0_ = 1 << 30, j1_ = 0; }
  TileGrid g_;
  std::vector<std::uint64_t> bits_;
  int w0_ = 0, w1_ = 0, j0_ = 0, j1_ = 0;
};

/** 일감이 읽은 자리(또는 바뀐 자리): 도로·교차로, 땅 높이, 장애물의 자리, 장애물의 높이 */
struct ReadTrack {
  explicit ReadTrack(const TileGrid& g) : roads(g), ground(g), things(g), heights(g) {}
  TileMap roads, ground, things, heights;
};
struct ReadSet {
  TileSet roads, ground, things, heights;
};
}  // namespace prism::city
