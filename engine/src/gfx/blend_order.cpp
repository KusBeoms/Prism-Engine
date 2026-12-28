#include "prism/gfx/blend_order.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace prism::gfx {

namespace {

using D3 = std::array<double, 3>;
double dot(const D3& a, const D3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
D3 cross(const D3& a, const D3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }

struct Prepared {
  D3 axis[3];
  double size = 0;  // 가장 긴 반 변
};

// 상자의 면 법선 셋 (길이 1). 얇은 판의 0인 축은 나머지 둘에서 만든다
Prepared prepare(const BlendBox& b) {
  Prepared p;
  double len[3];
  for (size_t i = 0; i < 3; ++i) {
    len[i] = std::sqrt(dot(b.half[i], b.half[i]));
    p.size = std::max(p.size, len[i]);
  }
  for (size_t i = 0; i < 3; ++i) {
    D3 n = b.half[i];
    double l = len[i];
    if (l <= p.size * 1e-6) {
      n = cross(b.half[(i + 1) % 3], b.half[(i + 2) % 3]);
      l = std::sqrt(dot(n, n));
    }
    for (double& x : n) x = l > 0 ? x / l : 0;
    p.axis[i] = n;
  }
  return p;
}

// a가 뒤면 1, b가 뒤면 -1, 모르면 0 (눈은 원점)
int behind(const BlendBox& a, const Prepared& pa, const BlendBox& b, const Prepared& pb) {
  const double eps = 1e-4 * std::max(pa.size, pb.size);
  int found = 0;
  double best = -1e300;
  for (size_t k = 0; k < 6; ++k) {
    const D3& n = k < 3 ? pa.axis[k] : pb.axis[k - 3];
    if (dot(n, n) < 0.5) continue;
    double ra = 0, rb = 0;
    for (size_t i = 0; i < 3; ++i) {
      ra += std::abs(dot(a.half[i], n));
      rb += std::abs(dot(b.half[i], n));
    }
    const double ca = dot(a.center, n), cb = dot(b.center, n);
    const double gap = std::abs(ca - cb) - ra - rb;
    if (gap < -eps || gap <= best) continue;  // 겹치는 축, 또는 더 넓게 갈라진 축이 이미 있다
    if (ra + rb <= eps && std::abs(ca - cb) <= eps) continue;  // 한 면 위에 나란히 놓인 두 판: 이 축으로는 앞뒤가 없다
    const double cut = ca < cb ? 0.5 * ((ca + ra) + (cb - rb)) : 0.5 * ((ca - ra) + (cb + rb));
    if (std::abs(cut) <= eps) continue;  // 눈이 가르는 면 위에 있다
    best = gap;
    const bool a_low = ca < cb, eye_low = 0 < cut;
    found = a_low == eye_low ? -1 : 1;  // 눈과 같은 쪽이 앞
  }
  return found;
}

}  // namespace

std::vector<uint32_t> blend_order(std::span<const BlendBox> boxes) {
  const size_t n = boxes.size();
  std::vector<uint32_t> rest(n);
  std::iota(rest.begin(), rest.end(), 0u);
  std::vector<double> dist(n);
  for (size_t i = 0; i < n; ++i) dist[i] = dot(boxes[i].center, boxes[i].center);
  std::stable_sort(rest.begin(), rest.end(), [&](uint32_t a, uint32_t b) { return dist[a] > dist[b]; });
  if (n < 2 || n > kBlendPairLimit) return rest;
  std::vector<Prepared> prep(n);
  for (size_t i = 0; i < n; ++i) prep[i] = prepare(boxes[i]);
  // over[i]: i보다 먼저 그려야 하는 것의 수, front[i]: i 다음에 그려야 하는 것들
  std::vector<uint32_t> over(n, 0);
  std::vector<std::vector<uint32_t>> front(n);
  for (uint32_t i = 0; i < n; ++i)
    for (uint32_t j = i + 1; j < n; ++j) {
      const int s = behind(boxes[i], prep[i], boxes[j], prep[j]);
      if (!s) continue;
      front[s > 0 ? i : j].push_back(s > 0 ? j : i);
      ++over[s > 0 ? j : i];
    }
  std::vector<uint32_t> out;
  out.reserve(n);
  while (!rest.empty()) {
    // 앞에 그릴 것이 남지 않은 것 가운데 가장 먼 것. 모두 막혔으면(차례가 돌고 돈다) 그냥 가장 먼 것
    auto it = std::find_if(rest.begin(), rest.end(), [&](uint32_t i) { return over[i] == 0; });
    if (it == rest.end()) it = rest.begin();
    const uint32_t i = *it;
    rest.erase(it);
    out.push_back(i);
    over[i] = 0;
    for (uint32_t j : front[i])
      if (over[j]) --over[j];
  }
  return out;
}

void blend_triangles(std::span<const std::array<float, 3>> centers, const std::array<float, 3>& eye, std::vector<uint32_t>& order) {
  const size_t n = centers.size();
  order.resize(n);
  static thread_local std::vector<float> key;
  key.resize(n);
  float lo = 1e30f, hi = 0;
  for (size_t i = 0; i < n; ++i) {
    const float x = centers[i][0] - eye[0], y = centers[i][1] - eye[1], z = centers[i][2] - eye[2];
    key[i] = std::sqrt(x * x + y * y + z * z);
    lo = std::min(lo, key[i]);
    hi = std::max(hi, key[i]);
  }
  if (n < 4096) {
    std::iota(order.begin(), order.end(), 0u);
    std::stable_sort(order.begin(), order.end(), [](uint32_t a, uint32_t b) { return key[a] > key[b]; });
    return;
  }
  // 큰 메시: 거리를 65536칸으로 나눠 세어 담는다 (삼각형 수에 비례하는 시간)
  constexpr uint32_t kBins = 65536;
  static thread_local std::vector<uint32_t> at;
  at.assign(kBins + 1, 0);
  const float k = hi > lo ? float(kBins - 1) / (hi - lo) : 0.0f;
  const auto bin = [&](size_t i) { return std::min(kBins - 1, uint32_t((hi - key[i]) * k)); };
  for (size_t i = 0; i < n; ++i) ++at[bin(i) + 1];
  for (uint32_t b = 0; b < kBins; ++b) at[b + 1] += at[b];
  for (size_t i = 0; i < n; ++i) order[at[bin(i)]++] = uint32_t(i);
}

}  // namespace prism::gfx
