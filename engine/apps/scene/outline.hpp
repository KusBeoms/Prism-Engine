// 선택 테두리 그리기 (shaders/outline.wgsl, 패스 prism.editor/outline):
//   mask     고른 부품만 화소마다 번호로 그린다. 장면 거리(HDR 알파)로 가린 화소를 버리므로 세 그리기 방식이 같은 길을 쓴다
//   compose  다 그린 화면 그림에 번호가 바뀌는 자리만 선으로 섞는다. 비용은 화소 수로 정해지고 부품 수와 상관없다
// 카메라·씬·선택이 그대로면 앞 프레임의 가면을 다시 쓴다 (비용도 줄고, TAA 흔들림 때문에 가장자리가 떨리지도 않는다).
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "prism/gpu/device.hpp"
#include "prism/math.hpp"
#include "prism/world/camera.hpp"

namespace prism::scene {

// 그리기 하나의 값 (shaders/outline.wgsl의 Part)
struct OutlinePart {
  Mat4 model;
  uint32_t ids[4]{0, 0, 0, 0};  // x 번호 또는 목록의 시작, y 0 노드 하나, 1 합친 묶음, 2 인스턴스 묶음
  Vec4 map{1, 1, 0, 0};
  Vec4 sway{0, 0, 0, 0};
};
static_assert(sizeof(OutlinePart) <= gpu::kUniformAlign);

// 번호와 갈래를 한 값에: 아래 24비트 번호(1부터), 위 8비트 갈래
enum class OutlineKind : uint32_t { Hover = 1, Picked = 2, Active = 3 };
constexpr uint32_t outline_code(uint32_t index, OutlineKind kind) { return (index & 0xFFFFFFu) | (uint32_t(kind) << 24); }

// 가면을 그릴 때 부품 목록을 만드는 쪽(NodeRenderer)에 주는 것
struct OutlineView {
  Camera camera;                // 흔들지 않은 카메라
  float aspect = 1;
  bool pbr = true;              // 장면을 PBR 경로로 그렸다
  gpu::PipelineHandle part;     // 정점 stride 44
  gpu::PipelineHandle instanced;
  gpu::TextureHandle scene;     // HDR 장면 (알파 = 거리)
  gpu::BufferHandle frame;
};
struct OutlineDraws {
  std::vector<gpu::Draw> draws;
  // 부품들이 있는 화면 자리 (NDC, 최소 x·y, 최대 x·y). 테두리는 이 안에서만 찾는다
  Vec4 bounds{-1, -1, 1, 1};
  bool still = true;  // 거짓이면 카메라가 그대로여도 모양이 움직인다 (바람): 가면을 다시 쓰지 않는다
};

struct OutlineInput {
  std::function<OutlineDraws(const OutlineView&)> parts;  // 비면 테두리 없음
  uint64_t key = 0;      // 선택·씬이 바뀌면 바뀌는 값 (카메라와 크기는 여기서 본다)
  bool moving = false;   // 플레이처럼 늘 다시 그려야 할 때
  float scale = 1;       // 논리 픽셀 하나가 몇 화소인가 (선 두께)
  std::array<Vec4, 3> colors{};  // 가리킴, 고름, 마지막에 고름 (sRGB, 곧은 알파)
};

class OutlineRenderer {
public:
  bool init(gpu::Device& device, std::string* error);
  void shutdown(gpu::Device& device);
  bool set_shader(gpu::Device& device, const gpu::ShaderBlob& shader, std::string* error);
  // 불투명한 노드까지 그린 뒤, 물·입자·후처리 앞에 부른다. w, h는 화면 그림 안 뷰의 크기, scene_w는 장면의 가로
  void mask(gpu::Device& device, const OutlineInput& in, const Camera& camera, float aspect, uint32_t w, uint32_t h,
            gpu::TextureHandle scene, bool pbr, uint32_t scene_w, uint32_t scene_h, const float wind[4], const float eye[4]);
  void compose(gpu::Device& device, const OutlineInput& in, gpu::TextureHandle output, const gpu::Rect& view);
  int draws() const { return draws_; }          // 지금 가면에 든 그리기 수
  uint64_t masks() const { return masks_; }     // 가면을 그린 횟수 (시험·통계)

private:
  gpu::PipelineHandle part_, instanced_, edge_;
  gpu::BufferHandle frame_, edge_block_;
  gpu::TextureHandle ids_, depth_;
  uint32_t w_ = 0, h_ = 0;
  bool valid_ = false;
  std::array<float, 16> seen_view_{};
  DVec3 seen_eye_{};
  uint64_t seen_key_ = 0;
  uint32_t seen_scene_ = 0;
  Vec4 bounds_{-1, -1, 1, 1};
  int draws_ = 0;
  uint64_t masks_ = 0;
};

}  // namespace prism::scene
