#include "editor_view.hpp"

#include <imgui.h>

#include <algorithm>
#include <limits>
#include <optional>
#include <vector>

#include "image.hpp"
#include "prism/city/city_model.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/shaders/prism_shaders.hpp"

namespace prism::viewer {

EditorView::~EditorView() { shutdown(); }

bool EditorView::init(gpu::Device& device, editor::Editor& editor, ui::ViewCamera& camera, DVec3 origin,
                      scene::CityRenderer& city, std::string* error) {
  device_ = &device;
  editor_ = &editor;
  city_ = &city;
  IMGUI_CHECKVERSION();
  context_ = ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;  // 패널 배치 저장은 C1-7에서 에디터 설정으로
  io.LogFilename = nullptr;
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  // 맥의 Cmd는 앱이 Ctrl로 넣는다 (에디터 단축키가 "Ctrl+Z" 하나로 맞도록). ImGui가 다시 바꾸지 않게 끈다.
  io.ConfigMacOSXBehaviors = false;
  ImGui::StyleColorsDark();
  ImGuiStyle& style = ImGui::GetStyle();
  style.WindowRounding = 0.0f;
  style.FrameRounding = 3.0f;
  style.GrabRounding = 3.0f;
  style.WindowBorderSize = 1.0f;
  style.Colors[ImGuiCol_WindowBg].w = 0.96f;
  const double scale = std::clamp(editor.settings().num("ui_scale", 1.0), 0.5, 3.0);
  style.ScaleAllSizes(float(scale));
  font_ = ui::load_fonts(io, float(15.0 * scale), ui::default_font_paths());
  renderer_ = std::make_unique<ui::ImGuiRenderer>();
  if (!renderer_->init(device)) {
    error_ = "UI 그리개: " + renderer_->error();
    if (error) *error = error_;
    return false;
  }
  if (!nodes_.init(device, &error_)) {
    if (error) *error = error_;
    return false;
  }
  // 셰이더 고쳐 보기: 작업 폴더/shaders/mesh.wgsl을 고치면 다시 컴파일해 도시와 노드에 쓴다
  editor.shaders().add(shaders::mesh);
  editor.shaders().set_checker([this](const gpu::ShaderBlob& blob, editor::ShaderLive::Done done) {
    if (device_) device_->check_shader(blob, std::move(done));
    else done(true, {}, 0);
  });
  shader_rev_ = editor.shaders().revision("mesh");
  ui_ = std::make_unique<ui::EditorUi>(editor);
  viewport_ = std::make_unique<ui::Viewport>(editor, camera);
  viewport_->world_origin = origin;
  ui_->world_origin = origin;
  ui_->key_filter = [this](const std::string& key) { return viewport_->key_filter(key); };
  ui_->busy = [this] { return viewport_->busy(); };
  ui_->city_tool = [this] { return std::string(ui::Viewport::city_tool_name(viewport_->city_tool())); };
  ui_->surface_at = [this](float x, float y) -> std::optional<DVec3> {
    if (!viewport_->view().contains(x, y)) return std::nullopt;
    return viewport_->surface_at(x, y, {}).point;
  };
  ui_->project = [this](editor::NodeId id, float* sx, float* sy) {
    if (!editor_->scene().get(id)) return false;
    return viewport_->camera().project(editor::node_world(editor_->scene(), id).t, viewport_->view(), sx, sy);
  };
  // 땅 높이: 편집하는 도시의 지형 (도시 좌표 = 에디터 좌표)
  editor.ground_height = [this](double x, double z, double from_y) {
    const auto g = editor_->city_model().ground(x, z);
    if (!g) return 0.0;  // 지형 밖은 y = 0 평면
    return *g <= from_y ? *g : std::numeric_limits<double>::quiet_NaN();
  };
  viewport_->screenshot = [this](int w, int h, const std::string& path, std::string* err) {
    return screenshot(w, h, path, err);
  };
  return true;
}

void EditorView::drop_file(const std::string& path, float x, float y) {
  if (!ui_ || !viewport_) return;
  std::optional<DVec3> point;
  if (viewport_->view().contains(x, y)) point = viewport_->surface_at(x, y, {}).point;
  ui_->drop_file(path, point);
}

void EditorView::begin_frame(float width, float height, float pixel_ratio, float dt) {
  ImGui::SetCurrentContext(context_);
  width_ = width;
  height_ = height;
  ratio_ = pixel_ratio;
  ImGuiIO& io = ImGui::GetIO();
  io.DisplaySize = ImVec2(width, height);
  io.DisplayFramebufferScale = ImVec2(pixel_ratio, pixel_ratio);
  io.DeltaTime = dt > 0 ? dt : 1.0f / 60.0f;
  // 셰이더 파일은 0.5초마다 본다
  shader_poll_ -= double(io.DeltaTime);
  if (shader_poll_ <= 0) {
    shader_poll_ = 0.5;
    editor_->shaders().poll();
  }
  ImGui::NewFrame();
  ui_->draw();
  viewport_->update(ui_->view(), ui_->view_hovered(), width, height);
}

void EditorView::apply_shaders() {
  editor::ShaderLive& live = editor_->shaders();
  const uint64_t rev = live.revision("mesh");
  if (rev == shader_rev_) return;
  shader_rev_ = rev;
  const gpu::ShaderBlob* blob = live.get("mesh");
  if (!blob) return;
  std::string error;
  if (!city_->set_shader(*device_, *blob, &error) || !nodes_.set_shader(*device_, *blob, &error)) {
    // 장치가 받지 않았다: 앞의 좋은 판으로 (revision이 올라 다음 프레임에 다시 맞춘다)
    live.fail("mesh", "파이프라인을 만들지 못함: " + error);
  }
}

void EditorView::sync_city() {
  // 도시를 고치면(city.* 명령, 되돌리기, 씬 바꾸기) 바뀐 칸만 다시 올린다
  const city::CityModel& m = editor_->city_model();
  if (&m == city_model_ && m.revision() == city_rev_) return;
  city_model_ = &m;
  city_rev_ = m.revision();
  if (!m.ok()) return;  // 원본이 틀렸으면 앞의 그림을 둔다 (도시 패널이 오류를 보여 준다)
  city_->sync(*device_, m.cells());
}

void EditorView::draw_scene(scene::RenderTargets& targets) {
  apply_shaders();
  sync_city();
  const ui::ViewRect v = viewport_->view();
  const float k = float(targets.width) / std::max(1.0f, width_);
  gpu::Rect clip;
  clip.x = std::max(0, int(v.x * k));
  clip.y = std::max(0, int(v.y * k));
  clip.width = uint32_t(std::max(1.0f, v.w * k));
  clip.height = uint32_t(std::max(1.0f, v.h * k));
  const Camera cam = viewport_->render_camera();
  const float aspect = float(targets.width) / float(std::max<uint32_t>(targets.height, 1));
  NodeDrawOptions no;
  no.origin = viewport_->world_origin;
  no.mode = viewport_->render_mode();
  no.visible = [this](editor::NodeId id) { return viewport_->node_visible(id); };
  no.clip = true;
  no.clip_rect = clip;
  const std::vector<gpu::Draw> extra = nodes_.prepare(*device_, editor_->scene(), cam, aspect, no);
  scene::CityDrawOptions co;
  co.mode = no.mode;
  co.city = viewport_->city_visible();
  co.clip = true;
  co.clip_rect = clip;
  device_->reset_stats();
  city_->draw(*device_, targets.color, targets.depth, targets.width, targets.height, cam, co, extra);
  // 화면 통계 (3D 뷰 패스만, UI는 뺀다)
  editor::Editor::ViewStats& st = editor_->view();
  st.draw_calls = device_->stats().draws;
  st.vertices = device_->stats().vertices;
  st.visible_nodes = extra.size();
  st.extra_triangles = co.city ? city_->triangle_count() : 0;
  st.width = int(clip.width);
  st.height = int(clip.height);
}

bool EditorView::screenshot(int width, int height, const std::string& path, std::string* error) {
  if (shot_busy_) {
    if (error) *error = "앞의 화면 저장이 아직 끝나지 않음";
    return false;
  }
  if (!shot_.ensure(*device_, uint32_t(width), uint32_t(height))) {
    if (error) *error = "저장용 그림을 만들지 못함: " + device_->last_error();
    return false;
  }
  // 지금 카메라 그대로, 그림 전체를 3D 뷰로
  ui::ViewCamera cam = viewport_->camera();
  const ui::ViewRect full{0, 0, float(width), float(height)};
  const Camera c = cam.camera(viewport_->world_origin, full, float(width), float(height));
  const float aspect = float(width) / float(height);
  NodeDrawOptions no;
  no.origin = viewport_->world_origin;
  no.mode = viewport_->render_mode();
  no.visible = [this](editor::NodeId id) { return viewport_->node_visible(id); };
  const std::vector<gpu::Draw> extra = nodes_.prepare(*device_, editor_->scene(), c, aspect, no);
  scene::CityDrawOptions co;
  co.mode = no.mode;
  co.city = viewport_->city_visible();
  sync_city();
  city_->draw(*device_, shot_.color, shot_.depth, shot_.width, shot_.height, c, co, extra);
  shot_busy_ = true;
  const uint32_t w = shot_.width, h = shot_.height;
  device_->read_texture(shot_.color, [this, path, w, h](bool ok, std::span<const uint8_t> rgba) {
    shot_busy_ = false;
    if (!ok || !image::write_png(path, rgba, w, h)) {
      editor_->notify("error", "화면 저장 실패: " + path, "view");
      return;
    }
    if (on_saved) on_saved(path);
  });
  return true;
}

bool EditorView::render(gpu::TextureHandle target) {
  ImGui::Render();
  if (!renderer_->render(ImGui::GetDrawData(), target, true)) {
    error_ = renderer_->error();
    return false;
  }
  return true;
}

void EditorView::shutdown() {
  if (!context_) return;
  if (editor_) editor_->shaders().set_checker(nullptr);
  if (editor_) editor_->ground_height = nullptr;
  ImGui::SetCurrentContext(context_);
  viewport_.reset();
  ui_.reset();
  if (renderer_) renderer_->shutdown();
  renderer_.reset();
  if (device_) {
    nodes_.shutdown(*device_);
    if (shot_.color.id) device_->destroy_texture(shot_.color);
    if (shot_.depth.id) device_->destroy_texture(shot_.depth);
    shot_ = {};
  }
  ImGui::DestroyContext(context_);
  context_ = nullptr;
}

bool EditorView::wants_text() const { return context_ && ImGui::GetIO().WantTextInput; }

}  // namespace prism::viewer
