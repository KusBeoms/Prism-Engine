// Dear ImGui 그리개: ImGui가 만든 그리기 목록을 우리 RHI(Vulkan·WebGPU)로 그린다.
// 네이티브와 웹이 같은 코드를 쓴다. ImGui의 백엔드 폴더(imgui_impl_*)는 쓰지 않는다.
//
// 텍스처: ImTextureID에는 RHI 텍스처 핸들 번호를 넣는다(to_imgui). 뷰포트 그림처럼
// 앱이 만든 텍스처도 ImGui::Image(to_imgui(handle), ...)로 그대로 보여 줄 수 있다.
// ImGui 1.92부터는 글꼴 아틀라스를 그리개가 직접 만들고 고친다(ImGuiBackendFlags_RendererHasTextures).
// 그 전 판(시스템 패키지 1.90 등)은 시작할 때 아틀라스를 한 번 올린다.
#pragma once

#include <imgui.h>

#include <cstdint>
#include <string>
#include <type_traits>
#include <vector>

#include "prism/gpu/device.hpp"

namespace prism::ui {

// RHI 텍스처 핸들 ↔ ImTextureID (ImGui 판에 따라 포인터이거나 64비트 정수다)
template <class Id = ImTextureID>
Id to_imgui(gpu::TextureHandle t) {
  if constexpr (std::is_pointer_v<Id>)
    return reinterpret_cast<Id>(static_cast<uintptr_t>(t.id));
  else
    return static_cast<Id>(t.id);
}
template <class Id = ImTextureID>
gpu::TextureHandle from_imgui(Id id) {
  if constexpr (std::is_pointer_v<Id>)
    return {static_cast<uint32_t>(reinterpret_cast<uintptr_t>(id))};
  else
    return {static_cast<uint32_t>(id)};
}

class ImGuiRenderer {
public:
  ImGuiRenderer() = default;
  ~ImGuiRenderer();
  ImGuiRenderer(const ImGuiRenderer&) = delete;
  ImGuiRenderer& operator=(const ImGuiRenderer&) = delete;

  // ImGui 컨텍스트를 만든 뒤 부른다. 파이프라인과 버퍼를 만들고 io에 그리개 이름·기능을 적는다.
  bool init(gpu::Device& device);
  // 글꼴을 바꾼 뒤(1.92 전 판에서) 아틀라스를 다시 올린다. 1.92부터는 할 일이 없다.
  bool upload_fonts();
  // ImGui::Render() 뒤의 그리기 목록을 target에 그린다. load면 target 위에 겹쳐 그린다(아니면 clear로 지운다).
  // target 크기는 DisplaySize × FramebufferScale이어야 한다.
  bool render(ImDrawData* data, gpu::TextureHandle target, bool load = true, const float* clear = nullptr);
  // 장치를 지우기 전에 부른다(ImGui가 아직 살아 있어야 한다).
  void shutdown();

  const std::string& error() const { return error_; }
  // 마지막 render가 낸 그리기 수 (테스트용)
  uint32_t last_draws() const { return last_draws_; }

private:
  bool ensure(gpu::BufferHandle& buffer, uint64_t& capacity, uint64_t need, uint32_t usage);
#if IMGUI_VERSION_NUM >= 19200
  void update_texture(ImTextureData* tex);
#endif

  gpu::Device* device_ = nullptr;
  gpu::PipelineHandle pipeline_;
  gpu::BufferHandle uniforms_;
  gpu::BufferHandle vertices_;
  gpu::BufferHandle indices_;
  uint64_t vertex_capacity_ = 0;
  uint64_t index_capacity_ = 0;
  gpu::TextureHandle font_;  // 1.92 전 판의 글꼴 아틀라스
  std::vector<gpu::TextureHandle> owned_;  // 1.92 판에서 그리개가 만든 텍스처
  std::vector<uint8_t> vertex_bytes_;
  std::vector<uint32_t> index_words_;
  std::vector<gpu::Draw> draws_;
  std::string error_;
  uint32_t last_draws_ = 0;
};

// 한국어가 보이는 글꼴을 찾아 넣는다. paths 가운데 처음 열리는 파일을 쓰고, 없으면 ImGui 기본 글꼴(영문)만 둔다.
// 돌려주는 값: 쓴 글꼴 파일 경로(없으면 빈 문자열). size_px는 논리 픽셀 크기.
std::string load_fonts(ImGuiIO& io, float size_px, const std::vector<std::string>& paths);
// 지금까지 그리려고 했지만 글꼴에 없어 "?"로 나온 글자들 (겹치지 않게, 코드 차례, UTF-8). 없으면 빈 문자열.
// 그릴 때 ImGui가 남긴 표를 읽을 뿐이라 프레임 비용이 없다. ImGui 1.92 전 판은 늘 빈 문자열.
std::string missing_glyphs(const ImFontAtlas& atlas);
// 운영체제마다 흔히 있는 한국어 글꼴 경로 (PRISM_FONT 환경 변수가 있으면 맨 앞)
std::vector<std::string> default_font_paths();
// ImGui 기본 글꼴(영문만). 새 판은 크기로 비트맵/벡터를 고르는 짐작을 쓰지 않고 벡터 글꼴을 바로 넣는다.
template <class Atlas>
void add_default_font(Atlas* atlas, const ImFontConfig* cfg = nullptr) {
  if constexpr (requires { atlas->AddFontDefaultVector(cfg); }) atlas->AddFontDefaultVector(cfg);
  else atlas->AddFontDefault(cfg);
}

}  // namespace prism::ui
