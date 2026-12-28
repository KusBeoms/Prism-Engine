// 레이트레이싱 (C6): 삼각형 BVH를 CPU에서 지어 GPU 저장 버퍼 셋으로 올리고, 셰이더가 광선을 직접 추적한다.
// 소프트웨어 BVH라 하드웨어 광선 추적이 없는 Vulkan(MoltenVK)과 WebGPU에서도 같은
// WGSL로 돈다. 셰이더 쪽 추적은 shaders/pbr.wgsl·material.wgsl·raytrace.wgsl의 "rt begin … rt end" 블록이다(세 벌 같다).
//
// 광선 질의(VK_KHR_ray_query)를 받는 장치에서는 순회만 장치의 가속 구조(engine/apps/scene/rt_accel.hpp)가 맡고,
// 닿은 삼각형의 재질은 여기 배치(tris·top)에서 그대로 읽는다.
//
// 두 층 BVH: 메시(도시 칸·메시 노드)마다 아래층 BVH(RtMesh)를 한 번 짓고, 프레임마다 인스턴스(카메라 상대 변환)를 모아
// 위층 BVH만 새로 짓는다. 한 칸이 바뀌면 그 칸의 RtMesh만 다시 짓는다.
// 뼈대 메시처럼 프레임마다 굽는 것(RtMesh::dynamic)은 묶음 뒤쪽에 모아, 나무 모양은 두고 상자만 다시 맞춘 뒤 그 뒤쪽만 올린다.
//
// GPU 배치 (모두 vec4<f32> 배열, 정수는 비트 그대로 bitcast):
//   nodes  (binding 9):  마디 하나 = vec4 둘. [lo.xyz, a] [hi.xyz, count]
//                        count = 0이면 속 마디, 자식은 a와 a+1. count > 0이면 잎, 삼각형 a..a+count-1.
//   tris   (binding 10): 삼각형 하나 = vec4 넷. [v0.xyz, 바탕색 RGBA8(선형)] [e1.xyz, 재질 RGBA8(금속도, 거칠기) | 거칠기·금속도 그림 칸 + 1 << 16 (유리·물은 다른 값)] [e2.xyz, 물이 보이는 깊이(m, 물 면만)]
//                        [uv0, uv1, uv2 (pack2x16float), 그림 아틀라스 칸 (아래 16비트, 0xffff 없음) | 오려 내기 문턱·255 << 16 | 물 면 << 24 | 유리 << 25 | 반투명 << 26 (그때 문턱 자리는 불투명도·255)]
//                        물 면은 보통 광선(그림자·가림·GI)이 지나가고, 반사와 경로 추적처럼 물을 보는 광선만 닿는다
//   top    (binding 11): [위층 마디 수, 인스턴스 수, 인스턴스 시작(vec4 번호), 0]
//                        위층 마디(vec4 둘씩, 1번부터, 잎의 a는 인스턴스 번호)
//                        인스턴스 하나 = vec4 넷: 월드→물체 3×4 행 셋, [아래층 뿌리 마디 번호, 메시의 첫 삼각형 번호, 0, 0]
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace prism::gfx {

constexpr uint32_t kRtNoTile = 0xffffu;
constexpr size_t kRtTriFloats = 16;  // 삼각형 하나의 float 수 (vec4 넷)

struct RtTriangle {
  std::array<float, 3> v[3];
  uint32_t albedo = 0xffc0c0c0u;  // RGBA8 선형 (r가 낮은 바이트). 그림이 있으면 바탕색 × 그 칸 평균
  uint32_t material = 0x0000cc00u;  // r 금속도·255, g 거칠기·255 (기본 거칠기 0.8)
  std::array<float, 2> uv[3]{};     // 그림 좌표 (재질 되풀이를 곱한 값)
  uint32_t tile = kRtNoTile;        // RtAtlas 칸
  float water = 0;                  // 0보다 크면 물 면: 보이는 깊이 (m). 재질 b에 물결 기울기·255
  uint32_t emission = 0;            // 스스로 내는 빛 (rt_pack_emission, 0 없음). 물 면은 쓰지 않는다
  float transmission = 0;           // 0보다 크면 유리: 보통 광선(그림자·가림·GI)은 지나가고 경로 추적만 닿는다
  float ior = 0;                    // 유리 굴절률 (0이면 얇은 판: 꺾이지 않는다)
  uint32_t orm = kRtNoTile;         // 거칠기(G)·금속도(B) 그림의 RtAtlas 칸. material에는 그 칸 평균을 곱해 둔다. 유리·물은 쓰지 않는다
  uint8_t alpha_cutoff = 0;         // 오려 내기 문턱·255 (0 끔). 칸 알파가 이보다 작은 곳은 광선이 지나간다 (GPU만)
  // 반투명(섞기): alpha_cutoff는 문턱이 아니라 불투명도·255. 광선은 칸 알파 × 불투명도의 확률로 닿고, 그림자 광선은 그만큼 어두워져 지나간다 (GPU만).
  // 유리·물이면 쓰지 않는다
  bool blend = false;
};

// 광선 그림 아틀라스: 바탕색 그림마다 64×64 칸 하나 (2048×2048에 1024칸, sRGB 8비트, 알파는 덮임).
// 밉 7단(64 → 1)을 선형으로 평균해 두어 6단의 한 화소가 칸 평균이다. 경로 추적·픽셀 GI·프로브 광선이
// 닿은 곳의 그림 색을 읽고(raytrace.wgsl), 칸 평균으로 나눠 바탕색(평균을 곱한 값)에 곱한다.
class RtAtlas {
public:
  static constexpr uint32_t kTile = 64, kSize = 2048, kPerRow = kSize / kTile, kLevels = 7;
  // 선형 RGB w×h 그림(w·h ≥ 1)을 칸에 넣는다. alpha(w·h개, 0..1)가 있으면 칸 알파로 (오려 내기), 없으면 1.
  // 같은 key면 같은 칸. 가득 찼으면 kRtNoTile
  uint32_t add(const std::string& key, uint32_t w, uint32_t h, std::span<const float> rgb,
               std::span<const float> alpha = {});
  // 칸의 선형 평균 색
  std::array<float, 3> average(uint32_t tile) const;
  uint64_t version() const { return version_; }
  uint32_t tiles() const { return uint32_t(keys_.size()); }
  // 밉 단마다 RGBA8 (sRGB로 담은 색). 처음 add 전에는 빈다
  const std::vector<std::vector<uint8_t>>& levels() const { return levels_; }

private:
  std::map<std::string, uint32_t> keys_;
  std::vector<std::array<float, 3>> averages_;
  std::vector<std::vector<uint8_t>> levels_;
  uint64_t version_ = 0;
};

// RGBA8로 묶기 (0..1을 넘으면 자른다)
uint32_t rt_pack_color(float r, float g, float b);
uint32_t rt_pack_material(float roughness, float metallic);
// 스스로 내는 빛 (선형, 1을 넘어도 된다): 8비트 셋 + 함께 쓰는 지수(+64). 0이면 0
uint32_t rt_pack_emission(float r, float g, float b);

// 아래층 BVH 하나 (물체 공간)
struct RtMesh {
  std::vector<float> nodes;  // 마디마다 8
  std::vector<float> tris;   // 삼각형마다 kRtTriFloats
  std::array<float, 3> lo{0, 0, 0}, hi{0, 0, 0};
  std::vector<uint32_t> order;  // 삼각형 자리마다 처음 준 번호 (keep_order로 지었을 때만, refit_rt_mesh가 쓴다)
  bool dynamic = false;         // 자주 바뀌는 메시: RtScene이 묶음 뒤쪽에 둔다
  uint32_t node_count() const { return uint32_t(nodes.size() / 8); }
  uint32_t triangle_count() const { return uint32_t(tris.size() / kRtTriFloats); }
};

// 삼각형으로 BVH를 짓는다 (SAH 칸 나누기, 잎에 4개 이하). 삼각형이 없으면 nullptr.
std::shared_ptr<const RtMesh> build_rt_mesh(std::span<const RtTriangle> triangles, bool keep_order = false);
// 굽은 자세: rest(keep_order로 지은 것)의 나무와 재질을 그대로 쓰고 자리만 corners(처음 준 삼각형 순서로 꼭짓점 셋씩)로 바꿔
// 상자를 아래에서 위로 다시 맞춘다. 새로 짓기보다 훨씬 빠르다. 수가 맞지 않으면 false
bool refit_rt_mesh(const RtMesh& rest, std::span<const std::array<float, 3>> corners, RtMesh& out);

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
  std::array<float, 2> uv{0, 0};
  uint32_t tile = kRtNoTile;
  float water = 0;    // 물 면이면 보이는 깊이 (m)
  bool front = true;  // 앞면에 닿았다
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
  // 위층 인스턴스 기록 순서마다 pack에 준 인스턴스 번호 (하드웨어 위층의 인스턴스 번호가 이 순서다)
  const std::vector<uint32_t>& order() const { return order_; }
  uint64_t geometry_version() const { return geometry_version_; }
  // 마지막 pack에서 바뀐 곳의 시작 (float 번호). 움직이는 메시만 바뀌었으면 그 앞은 다시 올리지 않아도 된다
  // 그대로인 메시 묶음이 바뀔 때만 오른다 (프로브 굽기처럼 움직이는 자세를 좇지 않는 것의 열쇠)
  uint64_t still_version() const { return still_version_; }
  size_t nodes_from() const { return nodes_from_; }
  size_t tris_from() const { return tris_from_; }
  const RtStats& stats() const { return stats_; }
  // GPU 셰이더와 같은 방식의 CPU 추적 (시험·도구). any면 처음 닿는 것에서 멈춘다.
  // see_water가 거짓이면 물 면을 지나간다.
  RtHit trace(std::array<float, 3> origin, std::array<float, 3> dir, float tmax, bool any = false,
              bool see_water = false) const;

private:
  using Held = std::map<const RtMesh*, std::shared_ptr<const RtMesh>>;
  void append(const Held& meshes);
  Held held_, moving_;  // 묶은 메시: 그대로인 것, 움직이는 것 (주소가 다시 쓰이지 않게 잡아 둔다)
  uint64_t still_version_ = 0;
  size_t nodes_from_ = 0, tris_from_ = 0;
  size_t still_nodes_ = 0, still_tris_ = 0;  // 그대로인 것이 차지한 앞부분 (float 수)
  struct Base {
    uint32_t node = 0, tri = 0;
  };
  std::map<const RtMesh*, Base> root_, still_root_;  // 묶은 메시의 뿌리 마디와 첫 삼각형 (still_root_: 그대로인 것만)
  std::vector<uint32_t> order_;
  std::vector<float> nodes_, tris_, top_;
  uint64_t geometry_version_ = 0;
  RtStats stats_;
};

// 같은 삼각형들을 BVH 없이 다 시험한다 (시험용 정답)
RtHit rt_brute_force(std::span<const RtTriangle> triangles, std::array<float, 3> origin, std::array<float, 3> dir,
                     float tmax);

}  // namespace prism::gfx
