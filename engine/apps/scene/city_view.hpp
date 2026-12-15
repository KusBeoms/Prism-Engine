// C1-3 도시 그림: 표본 원본(city_sample.json)을 C++ citygen으로 지어 지형·도로 리본·건물·소품·나무를
// 삼각형 목록으로 만든다. GPU에 기대지 않는다(장면 앱이 올려서 그린다). 메시 만들기는 prism/city/preview_mesh.
#pragma once

#include <string>

#include "prism/city/preview_mesh.hpp"

namespace prism::scene {

// 장면 앱의 Vertex와 같은 배치(위치, 법선, 색 각 float 3개 = 36바이트)
using CityVertex = city::PreviewVertex;
using CityMesh = city::PreviewMesh;

// 표본 도시 원본(JSON 글)
const char* city_sample_json();
// 표본 도시를 짓는다. 원본이 틀리거나 빌드가 실패하면 빈 메시와 error.
CityMesh build_city_mesh(std::string* error);

}  // namespace prism::scene
