// 반투명 그리기 차례: 반투명은 뒤에 있는 것부터 섞어야 색이 맞는다.
// 물체끼리는 상자(OBB) 두 개를 가르는 면을 찾아 눈이 어느 쪽에 있는지로 앞뒤를 정하고(가운데 거리만 보면 큰 판과 작은 물체가 뒤바뀐다),
// 가르는 면이 없거나(겹친 상자) 차례가 돌고 도는 것은 가운데가 먼 것부터 둔다. 물체 안에서는 삼각형 가운데가 먼 것부터.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace prism::gfx {

struct BlendBox {
  std::array<double, 3> center{0, 0, 0};                // 눈 기준
  std::array<std::array<double, 3>, 3> half{};          // 상자의 반 축 셋 (길이 = 반 변). 얇은 판은 하나가 0
};

// 이보다 많으면 둘씩 견주지 않고 가운데 거리로만 줄 세운다 (개수의 제곱으로 늘지 않게)
constexpr size_t kBlendPairLimit = 128;

// 그릴 차례 (먼 것부터). 돌려준 값은 boxes의 번호
std::vector<uint32_t> blend_order(std::span<const BlendBox> boxes);

// 삼각형 차례 (먼 것부터): centers는 삼각형 가운데, eye는 같은 공간의 눈. order는 삼각형 번호로 채운다
void blend_triangles(std::span<const std::array<float, 3>> centers, const std::array<float, 3>& eye, std::vector<uint32_t>& order);

}  // namespace prism::gfx
