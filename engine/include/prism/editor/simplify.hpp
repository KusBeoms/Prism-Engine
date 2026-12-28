// 메시 줄이기 (C3c-2, 289·428): 정점 모으기(격자 칸 하나에 든 정점을 평균 한 점으로 모으고, 세 꼭짓점이 겹친 삼각형은 버린다).
// 메시 LOD 단계(mesh.lod.generate)와 셀 합친 메시(world.hlod.build)가 같이 쓴다.
// 2.5D 기둥 임포스터: 셀을 격자 기둥으로 나눠 기둥마다 가장 높은 곳에 윗면, 낮은 이웃 쪽에 옆면을 세운다.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "prism/city/json.hpp"
#include "prism/city/preview_mesh.hpp"
#include "prism/editor/geometry.hpp"

namespace prism::editor {

using SoupVertex = city::PreviewVertex;  // 위치·법선·색 (도시 정점과 같은 배치, 36바이트)

// 칸 크기 cell(m)로 모은다. 법선은 새 면의 법선, 색은 꼭짓점 원래 색.
std::vector<SoupVertex> cluster_soup(const std::vector<SoupVertex>& tris, double cell);
// 삼각형 수가 target 이하가 되는 가장 작은 칸을 찾아 모은다 (반으로 나눠 찾기). 원래가 target 이하면 그대로.
std::vector<SoupVertex> simplify_soup(const std::vector<SoupVertex>& tris, size_t target_triangles);

// 셀(원점 x0,z0, 한 변 size m)을 grid×grid 기둥으로 나눈 임포스터
std::vector<SoupVertex> column_impostor(const std::vector<SoupVertex>& tris, double x0, double z0, double size, int grid);

// 도형(primitive 이름)을 삼각형 비율 ratio(0..1]로 줄인 것 (한 번 만들면 기억한다)
const Primitive& lod_primitive(std::string_view shape, double ratio);

// 칸 크기 cell(모양 단위)로 모은 것. 원래 법선·정점색·UV와 재질 슬롯, 판의 평면을 지킨다 (화면에서 한 화소보다 작게 어긋날 때 쓰는 자동 LOD).
// from을 주면 남은 삼각형마다 src의 몇 번째 삼각형에서 왔는지 담는다.
Primitive cluster_primitive(const Primitive& src, double cell, std::vector<uint32_t>* from = nullptr);

// 노드 "lod" 성분(levels:[{ratio, distance}])에서 카메라 거리 distance(m)에 맞는 단계.
// 0은 원래 메시, k는 distance가 그 단계 거리 이상인 마지막 단계(1부터). ratio에 그 단계 비율(0이면 1).
int lod_level(const city::Json& lod, double distance, double* ratio = nullptr);
// 그리기용 도형 이름 "모양#lod:비율" (비율은 천분율 정수). level 0이면 모양 그대로.
std::string lod_shape_name(const std::string& shape, double ratio);
// "모양#lod:비율"을 나눈다. 아니면 false.
bool parse_lod_shape(std::string_view name, std::string* shape, double* ratio);

}  // namespace prism::editor
