// C1-3 도시 그림: 표본 원본(city_sample.json)을 C++ citygen으로 지어 지형·도로 리본·건물·소품·나무를
// 삼각형 목록으로 만든다. GPU에 기대지 않는다(장면 앱이 올려서 그린다).
#pragma once

#include <string>
#include <vector>

namespace prism::scene {

// 장면 앱의 Vertex와 같은 배치(위치, 법선, 색 각 float 3개 = 36바이트)
struct CityVertex {
  float px, py, pz;
  float nx, ny, nz;
  float r, g, b;
};

struct CityMesh {
  std::vector<CityVertex> triangles;  // 인덱스 없는 삼각형 목록, 도시 원점 기준 미터
  double min_x = 0, min_z = 0, max_x = 0, max_z = 0;  // 지형 범위
  int buildings = 0, props = 0, trees = 0, ribbon_triangles = 0;
};

// 표본 도시를 짓는다. 원본이 틀리거나 빌드가 실패하면 빈 메시와 error.
CityMesh build_city_mesh(std::string* error);

}  // namespace prism::scene
