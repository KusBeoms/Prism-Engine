// 레이트레이싱 (C6): 삼각형 BVH를 CPU에서 지어 GPU 저장 버퍼 셋으로 올리고, 셰이더가 광선을 직접 추적한다.
// 하드웨어 광선 추적(VK_KHR_ray_query)에 기대지 않는 소프트웨어 BVH라 Vulkan(MoltenVK·lavapipe 포함)과 WebGPU에서 같은
// WGSL로 돈다. 셰이더 쪽 추적은 shaders/pbr.wgsl·material.wgsl·raytrace.wgsl의 "rt begin … rt end" 블록이다(세 벌 같다).
//
// 두 층 BVH: 메시(도시 칸·메시 노드)마다 아래층 BVH(RtMesh)를 한 번 짓고, 프레임마다 인스턴스(카메라 상대 변환)를 모아
// 위층 BVH만 새로 짓는다. 한 칸이 바뀌면 그 칸의 RtMesh만 다시 짓는다.
//
// GPU 배치 (모두 vec4<f32> 배열, 정수는 비트 그대로 bitcast):
//   nodes  (binding 9):  마디 하나 = vec4 둘. [lo.xyz, a] [hi.xyz, count]
//                        count = 0이면 속 마디, 자식은 a와 a+1. count > 0이면 잎, 삼각형 a..a+count-1.
//   tris   (binding 10): 삼각형 하나 = vec4 셋. [v0.xyz, 바탕색 RGBA8(선형)] [e1.xyz, 재질 RGBA8(거칠기, 금속도)] [e2.xyz, 0]
//   top    (binding 11): [위층 마디 수, 인스턴스 수, 인스턴스 시작(vec4 번호), 0]
//                        위층 마디(vec4 둘씩, 1번부터, 잎의 a는 인스턴스 번호)
//                        인스턴스 하나 = vec4 넷: 월드→물체 3×4 행 셋, [아래층 뿌리 마디 번호, 0, 0, 0]
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <vector>

namespace prism::gfx {

struct RtTriangle {
  std::array<float, 3> v[3];
  uint32_t albedo = 0xffc0c0c0u;  // RGBA8 선형 (r가 낮은 바이트)
  uint32_t material = 0x0000cc00u;  // r 금속도·255, g 거칠기·255 (기본 거칠기 0.8)
};

// RGBA8로 묶기 (0..1을 넘으면 자른다)
uint32_t rt_pack_color(float r, float g, float b);
uint32_t rt_pack_material(float roughness, float metallic);

// 아래층 BVH 하나 (물체 공간)
struct RtMesh {
  std::vector<float> nodes;  // 마디마다 8
  std::vector<float> tris;   // 삼각형마다 12
  std::array<float, 3> lo{0, 0, 0}, hi{0, 0, 0};
  uint32_t node_count() const { return uint32_t(nodes.size() / 8); }
  uint32_t triangle_count() const { return uint32_t(tris.size() / 12); }
};

// 삼각형으로 BVH를 짓는다 (SAH 칸 나누기, 잎에 4개 이하). 삼각형이 없으면 nullptr.
std::shared_ptr<const RtMesh> build_rt_mesh(std::span<const RtTriangle> triangles);

struct RtInstance {
  std::shared_ptr<const RtMesh> mesh;
  // 물체 → 월드(카메라 상대) 3×4 행렬, 행 우선 (x' = m[0]x + m[1]y + m[2]z + m[3] …)
  std::array<float, 12> m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
};

struct RtHit {
  bool hit = false;
  float t = 0;
  std::array<float, 3> normal{0, 1, 0};  // 월드, 정규화 (광선 쪽을 향하도록 뒤집지는 않는다)
  uint32_t albedo = 0, material = 0;
};

struct RtStats {
  uint32_t meshes = 0, instances = 0, triangles = 0, nodes = 0, top_nodes = 0;
  uint64_t bytes = 0;  // 세 버퍼 합
};

// 프레임마다 인스턴스를 받아 GPU 배치로 묶는다
class RtScene {
public:
  // 인스턴스를 묶고 위층을 짓는다. 아래층 묶음(nodes·tris)이 바뀌었으면 true (다시 올려야 한다).
  bool pack(std::span<const RtInstance> instances);
  const std::vector<float>& nodes() const { return nodes_; }
  const std::vector<float>& tris() const { return tris_; }
  const std::vector<float>& top() const { return top_; }
  uint64_t geometry_version() const { return geometry_version_; }
  const RtStats& stats() const { return stats_; }
  // GPU 셰이더와 같은 방식의 CPU 추적 (시험·도구). any면 처음 닿는 것에서 멈춘다.
  RtHit trace(std::array<float, 3> origin, std::array<float, 3> dir, float tmax, bool any = false) const;

private:
  std::map<const RtMesh*, std::shared_ptr<const RtMesh>> held_;  // 묶은 메시 (주소가 다시 쓰이지 않게 잡아 둔다)
  std::map<const RtMesh*, uint32_t> root_;                     // 묶은 메시의 뿌리 마디 번호
  std::vector<float> nodes_, tris_, top_;
  uint64_t geometry_version_ = 0;
  RtStats stats_;
};

// 같은 삼각형들을 BVH 없이 다 시험한다 (시험용 정답)
RtHit rt_brute_force(std::span<const RtTriangle> triangles, std::array<float, 3> origin, std::array<float, 3> dir,
                     float tmax);

}  // namespace prism::gfx
