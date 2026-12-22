// Dear ImGui 그리개 (RHI 위). 설명은 prism/ui/imgui_renderer.hpp.
#include "prism/ui/imgui_renderer.hpp"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <set>

#include "prism/shaders/prism_ui_shaders.hpp"

namespace prism::ui {
namespace {

struct Uniforms {
  float scale[2];
  float translate[2];
};

// ImDrawVert: pos(8) uv(8) col(4). 기본 배치를 쓴다고 컴파일할 때 확인한다.
static_assert(sizeof(ImDrawVert) == 20, "ImDrawVert 배치가 기본과 다르다 (imconfig.h)");

}  // namespace

ImGuiRenderer::~ImGuiRenderer() { shutdown(); }

bool ImGuiRenderer::init(gpu::Device& device) {
  device_ = &device;
  gpu::PipelineDesc pd;
  pd.shader = &shaders::imgui;
  pd.vertex.stride = sizeof(ImDrawVert);
  pd.vertex.attribute_count = 3;
  pd.vertex.attributes[0] = {0, gpu::VertexFormat::Float32x2, offsetof(ImDrawVert, pos)};
  pd.vertex.attributes[1] = {1, gpu::VertexFormat::Float32x2, offsetof(ImDrawVert, uv)};
  pd.vertex.attributes[2] = {2, gpu::VertexFormat::Unorm8x4, offsetof(ImDrawVert, col)};
  pd.uniform_size = sizeof(Uniforms);
  pd.texture = true;
  pd.blend = true;
  pipeline_ = device.create_pipeline(pd);
  if (!pipeline_.id) {
    error_ = "UI 파이프라인: " + device.last_error();
    return false;
  }
  uniforms_ = device.create_buffer({gpu::kUniformAlign, gpu::BufferUsage::Uniform});
  if (!uniforms_.id) {
    error_ = "UI 유니폼 버퍼: " + device.last_error();
    return false;
  }
  ImGuiIO& io = ImGui::GetIO();
  io.BackendRendererName = "prism_rhi";
  io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;  // base_vertex를 쓴다(64K 정점 넘는 목록)
#if IMGUI_VERSION_NUM >= 19200
  io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
  ImGuiPlatformIO& pio = ImGui::GetPlatformIO();
  pio.Renderer_TextureMaxWidth = pio.Renderer_TextureMaxHeight = 8192;
  return true;
#else
  return upload_fonts();
#endif
}

bool ImGuiRenderer::upload_fonts() {
#if IMGUI_VERSION_NUM >= 19200
  return true;
#else
  ImGuiIO& io = ImGui::GetIO();
  unsigned char* pixels = nullptr;
  int w = 0, h = 0;
  io.Fonts->GetTexDataAsRGBA32(&pixels, &w, &h);
  if (font_.id) device_->destroy_texture(font_);
  font_ = device_->create_texture({uint32_t(w), uint32_t(h), gpu::Format::RGBA8Unorm});
  if (!font_.id || !device_->write_texture(font_, {pixels, size_t(w) * size_t(h) * 4})) {
    error_ = "글꼴 텍스처: " + device_->last_error();
    return false;
  }
  io.Fonts->SetTexID(to_imgui(font_));
  return true;
#endif
}

#if IMGUI_VERSION_NUM >= 19200
void ImGuiRenderer::update_texture(ImTextureData* tex) {
  if (tex->Status == ImTextureStatus_WantDestroy) {
    if (tex->UnusedFrames > 0 || tex->RefCount == 0) {  // 아직 그리는 중이면 다음 프레임에
      gpu::TextureHandle h = from_imgui(tex->GetTexID());
      if (h.id) {
        device_->destroy_texture(h);
        std::erase_if(owned_, [&](gpu::TextureHandle o) { return o.id == h.id; });
      }
      tex->SetTexID(ImTextureID_Invalid);
      tex->SetStatus(ImTextureStatus_Destroyed);
    }
    return;
  }
  // 픽셀을 RGBA로 맞춘다(알파만 있는 아틀라스는 흰색 + 알파).
  const int w = tex->Width, h = tex->Height;
  std::vector<uint8_t> rgba;
  const uint8_t* src = static_cast<const uint8_t*>(tex->GetPixels());
  if (tex->Format == ImTextureFormat_Alpha8) {
    rgba.resize(size_t(w) * size_t(h) * 4);
    for (size_t i = 0, n = size_t(w) * size_t(h); i < n; ++i) {
      rgba[i * 4 + 0] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = 255;
      rgba[i * 4 + 3] = src[i];
    }
    src = rgba.data();
  }
  gpu::TextureHandle h_tex = from_imgui(tex->GetTexID());
  if (tex->Status == ImTextureStatus_WantCreate || !h_tex.id) {
    h_tex = device_->create_texture({uint32_t(w), uint32_t(h), gpu::Format::RGBA8Unorm});
    if (!h_tex.id) {
      error_ = "UI 텍스처: " + device_->last_error();
      return;
    }
    owned_.push_back(h_tex);
    tex->SetTexID(to_imgui(h_tex));
  }
  // 바뀐 부분만 올리는 대신 전체를 올린다(아틀라스가 자랄 때만 오고, 한 번에 수 MB 이하다).
  if (!device_->write_texture(h_tex, {src, size_t(w) * size_t(h) * 4})) {
    error_ = "UI 텍스처 올리기: " + device_->last_error();
    return;
  }
  tex->SetStatus(ImTextureStatus_OK);
}
#endif

bool ImGuiRenderer::ensure(gpu::BufferHandle& buffer, uint64_t& capacity, uint64_t need, uint32_t usage) {
  if (buffer.id && capacity >= need) return true;
  uint64_t size = capacity ? capacity : 64 * 1024;
  while (size < need) size *= 2;
  if (buffer.id) device_->destroy_buffer(buffer);
  buffer = device_->create_buffer({size, usage});
  capacity = buffer.id ? size : 0;
  if (!buffer.id) error_ = "UI 버퍼: " + device_->last_error();
  return buffer.id != 0;
}

bool ImGuiRenderer::render(ImDrawData* data, gpu::TextureHandle target, bool load, const float* clear) {
  last_draws_ = 0;
  if (!device_ || !pipeline_.id || !data) return false;
#if IMGUI_VERSION_NUM >= 19200
  if (data->Textures)
    for (ImTextureData* tex : *data->Textures)
      if (tex->Status != ImTextureStatus_OK) update_texture(tex);
#endif
  const float fb_w = data->DisplaySize.x * data->FramebufferScale.x;
  const float fb_h = data->DisplaySize.y * data->FramebufferScale.y;
  gpu::PassDesc pass;
  pass.color = target;
  pass.load = load;
  if (clear) std::memcpy(pass.clear, clear, sizeof pass.clear);
  if (fb_w <= 0 || fb_h <= 0) return true;

  // 정점·인덱스를 한 버퍼씩에 모은다. ImGui 인덱스(16비트일 수 있음)는 32비트로 넓힌다.
  vertex_bytes_.clear();
  index_words_.clear();
  vertex_bytes_.reserve(size_t(data->TotalVtxCount) * sizeof(ImDrawVert));
  index_words_.reserve(size_t(data->TotalIdxCount));
  for (int n = 0; n < data->CmdLists.Size; ++n) {
    const ImDrawList* list = data->CmdLists[n];
    const auto* vb = reinterpret_cast<const uint8_t*>(list->VtxBuffer.Data);
    vertex_bytes_.insert(vertex_bytes_.end(), vb, vb + size_t(list->VtxBuffer.Size) * sizeof(ImDrawVert));
    for (int i = 0; i < list->IdxBuffer.Size; ++i) index_words_.push_back(uint32_t(list->IdxBuffer.Data[i]));
  }

  draws_.clear();
  if (!vertex_bytes_.empty()) {
    if (!ensure(vertices_, vertex_capacity_, vertex_bytes_.size(), gpu::BufferUsage::Vertex)) return false;
    if (!ensure(indices_, index_capacity_, index_words_.size() * 4, gpu::BufferUsage::Index)) return false;
    device_->write_buffer(vertices_, 0, vertex_bytes_);
    device_->write_buffer(indices_, 0, gpu::as_bytes(std::span<const uint32_t>(index_words_)));

    // 화면 좌표 → NDC (y는 아래로 커진다)
    const float L = data->DisplayPos.x, T = data->DisplayPos.y;
    const float W = data->DisplaySize.x, H = data->DisplaySize.y;
    Uniforms u{{2.0f / W, -2.0f / H}, {-1.0f - 2.0f * L / W, 1.0f + 2.0f * T / H}};
    device_->write_buffer(uniforms_, 0, gpu::as_bytes(u));

    const ImVec2 off = data->DisplayPos, scale = data->FramebufferScale;
    uint32_t vtx_base = 0, idx_base = 0;
    for (int n = 0; n < data->CmdLists.Size; ++n) {
      const ImDrawList* list = data->CmdLists[n];
      for (int c = 0; c < list->CmdBuffer.Size; ++c) {
        const ImDrawCmd& cmd = list->CmdBuffer[c];
        if (cmd.UserCallback) {
          // 상태 되돌리기 신호(-8)는 부르지 않는다. 새 판은 이 이름을 옛 기능으로 숨긴다.
          if (reinterpret_cast<intptr_t>(cmd.UserCallback) != -8) cmd.UserCallback(list, &cmd);
          continue;
        }
        if (cmd.ElemCount == 0) continue;
        // 잘라내기 사각형(픽셀). 바깥으로 반올림하고, 타깃 밖은 RHI가 잘라 낸다.
        const int32_t x0 = int32_t(std::floor((cmd.ClipRect.x - off.x) * scale.x));
        const int32_t y0 = int32_t(std::floor((cmd.ClipRect.y - off.y) * scale.y));
        const int32_t x1 = int32_t(std::ceil((cmd.ClipRect.z - off.x) * scale.x));
        const int32_t y1 = int32_t(std::ceil((cmd.ClipRect.w - off.y) * scale.y));
        if (x1 <= x0 || y1 <= y0) continue;
        gpu::Draw d;
        d.pipeline = pipeline_;
        d.count = cmd.ElemCount;
        d.vertices = vertices_;
        d.indices = indices_;
        d.uniforms = uniforms_;
        d.texture = from_imgui(cmd.GetTexID());
        if (!d.texture.id) continue;
        d.first_index = idx_base + cmd.IdxOffset;
        d.base_vertex = int32_t(vtx_base + cmd.VtxOffset);
        d.clip = true;
        d.clip_rect = {x0, y0, uint32_t(x1 - x0), uint32_t(y1 - y0)};
        draws_.push_back(d);
      }
      vtx_base += uint32_t(list->VtxBuffer.Size);
      idx_base += uint32_t(list->IdxBuffer.Size);
    }
  }
  // 그릴 것이 없어도 패스는 돈다(load가 아니면 지우기라도 한다).
  if (draws_.empty() && load) return true;
  device_->render(pass, draws_);
  last_draws_ = uint32_t(draws_.size());
  return true;
}

void ImGuiRenderer::shutdown() {
  if (!device_) return;
#if IMGUI_VERSION_NUM >= 19200
  if (ImGui::GetCurrentContext()) {
    for (ImTextureData* tex : ImGui::GetPlatformIO().Textures) {
      if (tex->RefCount == 1) {
        tex->SetTexID(ImTextureID_Invalid);
        tex->SetStatus(ImTextureStatus_Destroyed);
      }
    }
  }
#endif
  for (gpu::TextureHandle t : owned_) device_->destroy_texture(t);
  owned_.clear();
  if (font_.id) device_->destroy_texture(font_);
  font_ = {};
  if (vertices_.id) device_->destroy_buffer(vertices_);
  if (indices_.id) device_->destroy_buffer(indices_);
  if (uniforms_.id) device_->destroy_buffer(uniforms_);
  vertices_ = indices_ = uniforms_ = {};
  vertex_capacity_ = index_capacity_ = 0;
  device_ = nullptr;
}

std::vector<std::string> default_font_paths() {
  std::vector<std::string> paths;
  if (const char* env = std::getenv("PRISM_FONT"); env && *env) paths.emplace_back(env);
#if defined(__EMSCRIPTEN__)
  paths.emplace_back("/fonts/ui.ttf");  // 웹 판은 빌드할 때 넣은 글꼴(있으면)
#elif defined(__APPLE__)
  paths.emplace_back("/System/Library/Fonts/AppleSDGothicNeo.ttc");
  paths.emplace_back("/System/Library/Fonts/Supplemental/AppleGothic.ttf");
#elif defined(_WIN32)
  paths.emplace_back("C:/Windows/Fonts/malgun.ttf");
  paths.emplace_back("C:/Windows/Fonts/gulim.ttc");
#else
  paths.emplace_back("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc");
  paths.emplace_back("/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc");
  paths.emplace_back("/usr/share/fonts/truetype/nanum/NanumGothic.ttf");
  paths.emplace_back("/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc");
#endif
  return paths;
}

std::string load_fonts(ImGuiIO& io, float size_px, const std::vector<std::string>& paths) {
  for (const std::string& path : paths) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) continue;
    std::fclose(f);
    ImFontConfig cfg;
    cfg.OversampleH = 2;
    cfg.OversampleV = 1;
#if IMGUI_VERSION_NUM >= 19200
    const ImWchar* ranges = nullptr;  // 1.92부터는 쓰는 글자만 그때그때 굽는다
#else
    const ImWchar* ranges = io.Fonts->GetGlyphRangesKorean();
#endif
    if (io.Fonts->AddFontFromFileTTF(path.c_str(), size_px, &cfg, ranges)) return path;
  }
  ImFontConfig cfg;
  cfg.SizePixels = size_px;
  add_default_font(io.Fonts, &cfg);
  return {};
}

std::string missing_glyphs(const ImFontAtlas& atlas) {
  std::string out;
#if IMGUI_VERSION_NUM >= 19200
  if (!atlas.Builder) return out;
  constexpr ImU16 kNotFound = ImU16(-2);  // imgui_draw.cpp의 IM_FONTGLYPH_INDEX_NOT_FOUND
  std::set<unsigned> codes;
  for (int b = 0; b < atlas.Builder->BakedPool.Size; ++b) {
    const ImFontBaked& baked = atlas.Builder->BakedPool[b];
    for (int c = 0; c < baked.IndexLookup.Size; ++c)
      if (baked.IndexLookup[c] == kNotFound && c >= 0x20) codes.insert(unsigned(c));
  }
  for (unsigned c : codes) {
    char utf8[5];
    ImTextCharToUtf8(utf8, c);
    out += utf8;
  }
#else
  (void)atlas;
#endif
  return out;
}

}  // namespace prism::ui
