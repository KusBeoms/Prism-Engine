#pragma once
// 빌드 결과 → 미리보기 삼각형 (지형·도로 리본·건물·소품·나무). GPU에 기대지 않는다.
// 장면 앱·뷰어·에디터가 같이 쓴다. 셀(기본 64m)로 나눠 셀마다 해시를 두면, 원본을 고친 뒤
// 바뀐 셀만 다시 올릴 수 있다 (diff_cells).
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "prism/city/city_build.hpp"

namespace prism::city {

// 위치, 법선, 색 (float 3개씩 = 36바이트)
struct PreviewVertex {
  float px, py, pz;
  float nx, ny, nz;
  float r, g, b;
};

struct PreviewMesh {
  std::vector<PreviewVertex> triangles;  // 인덱스 없는 삼각형 목록, 도시 원점 기준 미터
  double min_x = 0, min_z = 0, max_x = 0, max_z = 0;  // 지형 범위
  int buildings = 0, props = 0, trees = 0, ribbon_triangles = 0;
  int grass = 0, painted_trees = 0;  // 붓으로 칠한 풀 포기, 나무 (trees에는 넣지 않는다)
  bool foliage_capped = false;
};

/** 빌드 결과에서 미리보기 메시를 만든다. terrain에 원본의 terrain 객체를 주면
 *  칠한 흙·풀·바위 층으로 땅을 물들이고 칠한 풀·나무를 심는다 (281·283) */
PreviewMesh preview_mesh(const CityBuildResult& r, const Json* terrain = nullptr);

using CellKey = std::pair<int, int>;  // (x 칸, z 칸)
struct PreviewCell {
  std::vector<PreviewVertex> triangles;
  uint64_t hash = 0;
};
/** 삼각형을 무게중심이 든 칸으로 나눈다 */
std::map<CellKey, PreviewCell> split_cells(const PreviewMesh& m, double cell = 64);
/** 앞 칸들과 비교해 내용이 바뀌었거나 새로 생겼거나 사라진 칸 */
struct CellDiff {
  std::vector<CellKey> changed, removed;
  size_t total = 0;  // 새 칸 수
};
CellDiff diff_cells(const std::map<CellKey, PreviewCell>& before, const std::map<CellKey, PreviewCell>& after);
std::string cell_name(CellKey k);  // "3_-2"

}  // namespace prism::city
