// 뷰어의 에디터 화면 층: ImGui 컨텍스트, 글꼴, RHI 그리개, EditorUi(패널), Viewport(3D 뷰 조작), 노드 그리기를 묶는다.
// 네이티브(SDL3)와 웹(캔버스)이 같은 코드를 쓴다. 앱은 입력만 ImGuiIO에 넣고
// begin_frame → draw_scene → render 순서로 부른다. 카메라 조작도 모두 이 안(Viewport)에서 한다.
#pragma once

#include "prism/editor/water.hpp"
#include "prism/gfx/culling.hpp"

#include "prism/gfx/lights.hpp"

#include <functional>
#include <map>
#include <memory>
#include <string>

#include "city_renderer.hpp"
#include "frame.hpp"
#include "node_renderer.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/mirrors.hpp"
#include "prism/gpu/device.hpp"
#include "prism/ui/editor_ui.hpp"
#include "prism/ui/imgui_renderer.hpp"
#include "prism/ui/view_camera.hpp"
#include "prism/ui/viewport.hpp"

namespace prism::viewer {

class EditorView {
public:
  EditorView() = default;
  ~EditorView();
  EditorView(const EditorView&) = delete;
  EditorView& operator=(const EditorView&) = delete;

  // ImGui 컨텍스트를 만들고 글꼴·그리개를 준비한다. camera는 3D 뷰 카메라(앱의 뷰어 명령과 같이 쓴다),
  // origin은 에디터 좌표 (0,0,0)의 월드 자리, city는 도시 그리개(화면 저장에도 쓴다).
  bool init(gpu::Device& device, editor::Editor& editor, ui::ViewCamera& camera, DVec3 origin,
            scene::CityRenderer& city, std::string* error = nullptr);
  // 창의 논리 크기, 픽셀 비율, 지난 프레임부터 흐른 시간(초). 이 안에서 NewFrame, 패널, 3D 뷰 입력을 한다.
  void begin_frame(float width, float height, float pixel_ratio, float dt);
  // 도시와 노드를 3D 뷰 자리에 맞춰 targets에 그린다 (뷰 밖은 하늘).
  void draw_scene(scene::RenderTargets& targets);
  // UI를 target 위에 겹쳐 그린다 (target 크기는 width×pixel_ratio).
  bool render(gpu::TextureHandle target);
  void shutdown();

  // 창에 파일을 끌어 놓았다 (x, y: 논리 픽셀). 3D 뷰 위면 그 자리 표면에 놓는다.
  void drop_file(const std::string& path, float x, float y);

  ui::EditorUi& ui() { return *ui_; }
  NodeRenderer& nodes() { return nodes_; }
  gpu::TextureHandle preview_texture() const { return preview_.color; }
  const scene::FrameInfo& frame_info() const { return frame_.info(); }
  const scene::FrameRenderer& frame() const { return frame_; }
  ui::Viewport& viewport() { return *viewport_; }
  bool wants_text() const;
  const std::string& font() const { return font_; }
  std::string missing_glyphs() const;  // 쓰려고 했지만 글꼴에 없는 글자
  const std::string& error() const { return error_; }

  // 화면 저장 PNG를 다 쓴 뒤 부른다 (웹은 여기서 내려받기를 띄운다)
  std::function<void(const std::string& path)> on_saved;

private:
  bool node_drawn(editor::NodeId id) const;   // 보이고, 합친 메시가 대신 그리지 않는 노드
  void batch_options(NodeDrawOptions& no) const;  // 자동 묶기 칸을 채운다
  double view_pixels_ = 720;                      // 3D 뷰의 세로 화소 수
  scene::CityDrawOptions::Lod city_lod() const;
  bool screenshot(int width, int height, int samples, const std::string& path, std::string* error);
  void apply_shaders();
  scene::ParticleFrameInput particle_input();
  scene::WaterFrameInput water_input();
  std::vector<editor::WaterBody> water_bodies_;  // 씬 판이 바뀔 때만 다시 읽는다
  const editor::Scene* water_scene_ = nullptr;
  uint64_t water_revision_ = 0;
  // 불·폭발·자국 (자연현상 9단계): 폭발·타는 칸의 입자 방출기와 빛, 자국, 뜨거운 공, 화면 흔들림
  void add_fx(scene::FrameInput& in);
  // 본 화면의 선택 테두리: 노드 options는 extra가 그린 것과 같다. ratio는 논리 픽셀 하나의 화소 수
  void add_outline(scene::FrameInput& in, float ratio);
  NodeDrawOptions node_options(scene::DrawTarget target) const;
  std::vector<ui::Viewport::Outlined> outlined_;
  scene::FrameInput frame_input(const Camera& camera, gpu::TextureHandle output, uint32_t width, uint32_t height,
                                gpu::Rect view, float dt);
  void sync_city();
  void draw_material_preview();
  // 컬링 (429): 이번 프레임 컬링 카메라로 가리개(건물·큰 상자 노드)를 그린다. 꺼져 있으면 culler_가 쉰다.
  void build_culler(const Camera& camera, float aspect);
  // 온 씬에서 드문 것을 프레임마다 찾지 않게 들고 있는 목록: 가리개가 될 상자, 판 거울
  editor::NodeFilter box_nodes_{[](const editor::Node& n) { return editor::node_shape(n) == "box"; }};
  editor::NodeFilter mirror_nodes_{editor::is_mirror_plane};
  // HDR 그림 하늘 (C4a 218): 설정의 파일을 읽어 둔다 (바뀔 때만). 못 읽으면 nullptr과 까닭.
  std::shared_ptr<const gfx::SkyImage> sky_image();
  std::string sky_image_path_;
  std::shared_ptr<const gfx::SkyImage> sky_image_;
  std::string sky_image_error_;

  gpu::Device* device_ = nullptr;
  editor::Editor* editor_ = nullptr;
  scene::CityRenderer* city_ = nullptr;
  uint64_t world_rev_ = 0;          // 마지막으로 맞춘 월드 셀 판
  uint64_t hlod_rev_ = 0;           // 마지막으로 올린 합친 메시 판
  uint64_t city_rev_ = 0;           // 마지막으로 올린 도시 모델 판
  const void* city_model_ = nullptr;  // 그 판의 모델 (씬을 바꾸면 달라진다)
  ImGuiContext* context_ = nullptr;
  std::unique_ptr<ui::ImGuiRenderer> renderer_;
  std::unique_ptr<ui::EditorUi> ui_;
  std::unique_ptr<ui::Viewport> viewport_;
  NodeRenderer nodes_;
  scene::FrameRenderer frame_;       // 3D 뷰 한 프레임 (HDR → 후처리)
  std::array<std::unique_ptr<scene::FrameRenderer>, editor::kPlayViews - 1> split_;  // 나눈 화면의 둘째부터. 나누는 동안만 있다
  scene::FrameRenderer* split_frame(int i);
  scene::FrameRenderer shot_frame_;  // 화면 저장용 (TAA·노출 기록을 3D 뷰와 나누지 않는다)
  std::map<std::string, uint64_t> shader_revs_;  // 그리개가 쓰는 셰이더 판 (mesh·pbr·sky·post)
  float dt_ = 1.0f / 60.0f;
  uint64_t last_nodes_ = 0;  // 지난 3D 뷰에서 그린 노드 수
  // 도시 가로등 자리 (도시가 바뀔 때만 다시 구한다)
  std::vector<DVec3> lamps_;
  uint64_t lamps_rev_ = ~0ull;
  const void* lamps_model_ = nullptr;
  std::vector<gfx::Light> scene_lights();
  bool poll_textures_ = false;
  gfx::Culler culler_;
  gfx::Culler probe_culler_;  // 프로브 굽기 면의 절두체
  bool cull_show_ = false;
  std::vector<std::array<DVec3, 8>> building_boxes_;  // 건물 가리개 (월드, 조금 줄인 것)
  uint64_t boxes_rev_ = ~0ull;
  const void* boxes_model_ = nullptr;
  double shader_poll_ = 0;    // 셰이더 파일을 다음에 볼 때까지 남은 초
  scene::RenderTargets shot_;
  bool shot_busy_ = false;
  // 재질 미리보기 (재질 패널이 보일 때만 그린다): 노드 하나만 있는 작은 씬
  editor::Scene preview_scene_{"재질 미리보기"};
  NodeRenderer preview_nodes_;
  scene::FrameRenderer preview_frame_;
  scene::RenderTargets preview_;
  std::string preview_material_;
  int preview_shape_ = -1;  // 씬에 만든 모양 (-1 아직 없음)
  int preview_want_ = -1;   // 이번 프레임에 그릴 모양
  editor::NodeId preview_node_ = 0;
  float width_ = 1, height_ = 1, ratio_ = 1;
  std::string font_;
  std::string error_;
};

}  // namespace prism::viewer
