#pragma once
// 로우폴리 지오메트리 키트(kit/prim.ts, merge.ts, structure.ts).
// 전부 비인덱스 삼각형(면마다 정점 분리) + 정점색이고 법선은 면 법선이다.
// 공통 인자: (…치수, color, x, y, z, ry). 바닥면이 y에 놓이고(ico만 중심), ry는 Y축 회전(라디안).
// TS와 같은 값을 내려고 계산은 double로 하고 결과는 float에 담는다.
#include <array>
#include <cstddef>
#include <span>
#include <vector>

#include "prism/kit/palette.hpp"

namespace prism::kit {

struct Geo {
  std::vector<float> position;  // xyz, 정점마다
  std::vector<float> normal;    // xyz
  std::vector<float> color;     // rgb (0..1)
  std::vector<float> surface;   // 비어 있거나 xyz (표면 디테일 힌트, merge가 기본값 0,4,0)
  std::size_t count() const { return position.size() / 3; }
  std::size_t triangles() const { return count() / 3; }
  // 비인덱스 삼각형의 면 법선을 다시 만든다(three의 computeVertexNormals와 같은 식).
  void compute_normals();
};

using V3 = std::array<double, 3>;

Geo box(double w, double h, double d, Hex color, double x = 0, double y = 0, double z = 0, double ry = 0);
// 위아래 크기가 다른 사각 기둥. 위 크기 0이면 사각뿔
Geo taper(double wb, double db, double wt, double dt, double h, Hex color, double x = 0, double y = 0, double z = 0,
          double ry = 0);
// 박공 지붕: 능선이 z 방향, 아래 폭 w
Geo gable(double w, double h, double d, Hex color, double x = 0, double y = 0, double z = 0, double ry = 0);
// n각 기둥
Geo prism(int n, double r, double h, Hex color, double x = 0, double y = 0, double z = 0, double ry = 0);
Geo cyl(double r, double h, Hex color, double x = 0, double y = 0, double z = 0, double ry = 0, int seg = 8);
Geo frustum(int n, double rb, double rt, double h, Hex color, double x = 0, double y = 0, double z = 0,
            double ry = 0);
Geo cone(double r, double h, Hex color, double x = 0, double y = 0, double z = 0, double ry = 0, int seg = 8);
// 경사로: 앞(+z)이 높이 0, 뒤(-z)가 높이 h
Geo wedge(double w, double h, double d, Hex color, double x = 0, double y = 0, double z = 0, double ry = 0);
// 한 면짜리 판(+z를 향함). y는 판 중심
Geo panel(double w, double h, Hex color, double x = 0, double y = 0, double z = 0, double ry = 0);
// 이코스피어(three r128 IcosahedronGeometry와 같은 분할). 중심이 (x,y,z), sy로 납작하게
Geo ico(double r, int detail, Hex color, double x = 0, double y = 0, double z = 0, double ry = 0, double sy = 1);

// 정점을 시드 해시로 ±amp 흔든다(같은 모서리는 같이 움직여 틈이 안 생김)
Geo& wobble(Geo& geo, double amp, int seed = 0);
// 삼각형마다 밝기를 ±amp 흔든다
Geo& speckle(Geo& geo, double amp, int seed = 0);
// 정점색을 아래→위 세로 그라디언트로 다시 칠한다
Geo& gradient_y(Geo& geo, Hex bottom, Hex top);

// 병합 입력: 지오메트리 + 배치(이동 · Y회전 · 균등 배율)
struct Placed {
  const Geo* g = nullptr;
  double x = 0, y = 0, z = 0, ry = 0, s = 1;
};
// 배치를 정점에 굽고 이어 붙여 지오메트리 1개로 만든다. 색 없는 입력은 흰색
Geo merge_placed(std::span<const Placed> list);
Geo merge(std::span<const Geo> list);

// 선분 a→b를 따라 놓인 보(단면 width×depth)
Geo beam(const V3& a, const V3& b, double width, Hex color, double depth);
inline Geo beam(const V3& a, const V3& b, double width, Hex color) { return beam(a, b, width, color, width); }
// 고리를 보 segments개로
std::vector<Geo> ring(double radius, double width, Hex color, double x = 0, double y = 0, double z = 0,
                      double tilt = 0, int segments = 20);

}  // namespace prism::kit
