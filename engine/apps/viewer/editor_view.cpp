#include "editor_view.hpp"

#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <optional>
#include <vector>

#include "image.hpp"
#include "prism/editor/material.hpp"
#include "prism/editor/mirrors.hpp"
#include "prism/editor/post_volumes.hpp"
#include "prism/editor/probe_volumes.hpp"
#include "prism/image/image.hpp"
#include "prism/city/city_model.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/lights.hpp"
#include "prism/editor/fx.hpp"
#include "prism/editor/particles.hpp"
#include "prism/editor/water.hpp"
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
  if (!nodes_.init(device, &error_) || !preview_nodes_.init(device, &error_)) {
    if (error) *error = error_;
    return false;
  }
  if (!frame_.init(device, &error_) || !shot_frame_.init(device, &error_) || !preview_frame_.init(device, &error_)) {
    error_ = "그리기 경로: " + error_;
    if (error) *error = error_;
    return false;
  }
  // 셰이더 고쳐 보기: 작업 폴더/shaders/*.wgsl을 고치면 다시 컴파일해 그리개에 쓴다
  // mesh(예전 모습)는 도시와 노드, pbr은 도시, material은 노드(재질 그림), sky·post는 한 프레임 그리기, particles는 입자
  for (const gpu::ShaderBlob* b : {&shaders::mesh, &shaders::pbr, &shaders::material, &shaders::sky, &shaders::fog, &shaders::post,
                                    &shaders::raytrace, &shaders::particles, &shaders::smoke_shadow, &shaders::snow_tracks, &shaders::clouds,
                                    &shaders::clouds_noise, &shaders::precip, &shaders::lightning, &shaders::night_sky, &shaders::stars,
                                    &shaders::water, &shaders::ocean_fft, &shaders::ripples, &shaders::fx, &shaders::outline})
    editor.shaders().add(*b);
  editor.shaders().set_checker([this](const gpu::ShaderBlob& blob, editor::ShaderLive::Done done) {
    if (device_) device_->check_shader(blob, std::move(done));
    else done(true, {}, 0);
  });
  for (const char* n : {"mesh", "pbr", "material", "sky", "fog", "post", "raytrace", "particles", "smoke_shadow", "snow_tracks", "clouds", "clouds_noise", "precip", "lightning",
                        "night_sky", "stars", "water", "ocean_fft", "ripples", "fx", "outline"}) shader_revs_[n] = editor.shaders().revision(n);
  ui_ = std::make_unique<ui::EditorUi>(editor);
  viewport_ = std::make_unique<ui::Viewport>(editor, camera);
  viewport_->world_origin = origin;
  ui_->world_origin = origin;
  ui_->key_filter = [this](const std::string& key) { return viewport_->key_filter(key); };
  ui_->busy = [this] { return viewport_->busy(); };
  ui_->context_request = [this] { return viewport_->context_request(); };
  ui_->city_tool = [this] { return std::string(ui::Viewport::city_tool_name(viewport_->city_tool())); };
  ui_->ray_at = [this](float x, float y) -> std::optional<std::pair<DVec3, DVec3>> {
    if (!viewport_->view().contains(x, y)) return std::nullopt;
    const xf::Ray r = viewport_->camera().ray(x, y, viewport_->view());
    return std::make_pair(r.origin, r.dir);
  };
  ui_->material_preview = [this](const std::string& material, int shape) -> uint32_t {
    if (!preview_.ensure(*device_, 256, 256)) return 0;
    preview_material_ = material;
    preview_want_ = std::clamp(shape, 0, 2);
    return preview_.color.id;
  };
  ui_->image_thumb = [this](const std::string& path) -> uint32_t {
    return nodes_.textures().get(*device_, path, TextureUse::Color).id;
  };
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
  viewport_->screenshot = [this](int w, int h, int samples, const std::string& path, std::string* err) {
    return screenshot(w, h, samples, path, err);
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
  dt_ = io.DeltaTime;
  // 시간대가 흐르고 날씨가 바뀐다 (자연현상 1단계)
  editor_->environment_tick(double(dt_));
  // 셰이더 파일은 0.5초마다 본다
  shader_poll_ -= double(io.DeltaTime);
  if (shader_poll_ <= 0) {
    shader_poll_ = 0.5;
    editor_->shaders().poll();
    // 재질 파일(.pmat)과 그 그림이 바뀌었으면 다시 읽는다 (기능 202)
    editor::material_store().poll();
    poll_textures_ = true;
  }
  ImGui::NewFrame();
  ui_->draw();
  viewport_->update(ui_->view(), ui_->view_hovered(), width, height);
}

namespace {
// 프레임 그리개의 셰이더인가 (나머지는 노드·도시의 것)
bool frame_shader(const std::string& name) { return name != "material" && name != "skin" && name != "mesh" && name != "pbr"; }
}  // namespace

void EditorView::apply_shaders() {
  editor::ShaderLive& live = editor_->shaders();
  for (auto& [name, seen] : shader_revs_) {
    const uint64_t rev = live.revision(name);
    if (rev == seen) continue;
    seen = rev;
    const gpu::ShaderBlob* blob = live.get(name);
    if (!blob) continue;
    std::string error;
    bool ok = true;
    if (name == "material" || name == "skin") {
      ok = nodes_.set_shader(*device_, name, *blob, &error) && preview_nodes_.set_shader(*device_, name, *blob, &error);
    } else if (name == "mesh" || name == "pbr") {
      ok = city_->set_shader(*device_, name, *blob, &error) && nodes_.set_shader(*device_, name, *blob, &error) &&
           preview_nodes_.set_shader(*device_, name, *blob, &error);
    } else {
      ok = frame_.set_shader(*device_, name, *blob, &error) && shot_frame_.set_shader(*device_, name, *blob, &error);
      for (auto& f : split_)
        if (f) ok = ok && f->set_shader(*device_, name, *blob, &error);
    }
    // 장치가 받지 않았다: 앞의 좋은 판으로 (revision이 올라 다음 프레임에 다시 맞춘다)
    if (!ok) live.fail(name, "파이프라인을 만들지 못함: " + error);
  }
}

void EditorView::sync_city() {
  // 도시를 고치면(city.* 명령, 되돌리기, 씬 바꾸기) 바뀐 칸만 다시 올린다
  // 월드 셀을 올리고 내리면(C3c) 내린 셀의 칸은 GPU에서 내린다
  const city::CityModel& m = editor_->city_model();
  const editor::World& world = editor_->world();
  // 멀리 셀 합친 메시 (289)
  if (world.hlod_revision() != hlod_rev_) {
    hlod_rev_ = world.hlod_revision();
    std::map<std::pair<int64_t, int64_t>, scene::HlodSource> src;
    for (const auto& [k, h] : world.hlod()) src[k] = {&h.lod1, &h.lod2, h.serial};
    city_->sync_hlod(*device_, src);
  }
  if (&m == city_model_ && m.revision() + m.live_revision() == city_rev_ && world.revision() == world_rev_) return;
  city_model_ = &m;
  city_rev_ = m.revision() + m.live_revision();
  world_rev_ = world.revision();
  if (!m.ok() && !m.empty()) return;  // 원본이 틀렸으면 앞의 그림을 둔다 (도시 패널이 오류를 보여 준다)
  const double cs = m.cell_size();
  const auto t0 = std::chrono::steady_clock::now();
  const size_t n = city_->sync(*device_, m.cells(), [&](const city::CellKey& k) { return world.city_cell_loaded(k.first, k.second, cs); });
  if (n) {
    editor_->view().cells_uploaded += n;
    editor_->view().cells_upload_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  }
}

std::vector<gfx::Light> EditorView::scene_lights() {
  // 씬 광원 (숨긴 노드는 빼고) + 도시가 보이면 가로등
  std::vector<gfx::Light> out = editor::scene_lights(editor_->scene(), viewport_->world_origin,
                                                     [this](editor::NodeId id) { return viewport_->node_visible(id); });
  const gfx::RenderSettings rs = editor_->look_settings();  // 시간대가 밤이면 가로등을 켠다
  if (rs.street_lights && viewport_->city_visible()) {
    const city::CityModel& m = editor_->city_model();
    if (&m != lamps_model_ || m.revision() != lamps_rev_) {
      lamps_ = editor::street_lamps(m);
      lamps_model_ = &m;
      lamps_rev_ = m.revision();
    }
    std::vector<gfx::Light> street = editor::street_lights(lamps_, rs, viewport_->world_origin);
    out.insert(out.end(), street.begin(), street.end());
  }
  // 번개 (자연현상 5단계): 번쩍이는 동안 그 쪽에서 오는 푸르스름한 방향광 하나 (그림자 없음)
  if (rs.lightning > 0.001) {
    gfx::LightningFlash f;
    f.azimuth = rs.lightning_azimuth;
    f.elevation = rs.lightning_elevation;
    const auto d = gfx::lightning_direction(f);  // 천둥도 이쪽에서 난다
    gfx::Light l;
    l.type = gfx::LightType::Directional;
    l.forward = {-d[0], -d[1], -d[2]};
    l.color = {0.78, 0.84, 1.0};
    const double day = std::clamp((rs.sun_elevation + 6) / 26, 0.0, 1.0);  // 밤 노출에서는 약하게 (하얗게 날아가지 않게)
    l.candela = gfx::to_candela(gfx::LightType::Directional, (1.5 + 58.5 * day * day) * rs.lightning, gfx::LightUnit::Lux);
    l.cast_shadow = false;
    out.insert(out.begin(), l);  // 가장 앞에 (광원 수가 넘쳐도 빠지지 않게)
  }
  return out;
}

bool EditorView::node_drawn(editor::NodeId id) const {
  if (!viewport_->node_visible(id)) return false;
  if (viewport_->game_mode) {  // 카메라·광원·소리 노드의 모양은 편집할 때만 보인다
    const editor::Node* n = editor_->scene().get(id);
    if (n && !n->components["mesh"].is_obj() && !editor::node_shape(*n).empty()) return false;
  }
  // 합친 메시가 대신 그리는 셀의 메시 노드는 빼고 (고른 것은 그대로 보인다)
  const editor::World& world = editor_->world();
  if (!world.node_in_hlod(editor_->scene(), id)) return true;
  const auto& sel = editor_->selection();
  return std::find(sel.begin(), sel.end(), id) != sel.end();
}

void EditorView::batch_options(NodeDrawOptions& no) const {
  // 몇 개만 보기(고립)에서는 묶지 않는다
  no.batch = editor_->render_settings().auto_batch && viewport_->city_visible();
  no.batch_ok = [this](editor::NodeId id) { return !viewport_->node_hidden(id); };
  no.batch_visible = [this](editor::NodeId id) {
    const editor::World& world = editor_->world();
    return world.node_loaded(editor_->scene(), id) && !world.node_in_hlod(editor_->scene(), id);
  };
  no.pixel_height = view_pixels_;
}

scene::CityDrawOptions::Lod EditorView::city_lod() const {
  scene::CityDrawOptions::Lod lod;
  lod.colors = viewport_->lod_view();
  const editor::World& world = editor_->world();
  if (!world.active()) return lod;
  const city::CityModel& m = editor_->city_model();
  const double cs = m.ok() ? m.cell_size() : 64.0;
  const editor::World* w = &world;
  lod.city_cell = [w, cs](const city::CellKey& k) {
    const editor::World::Key wk = w->cell_of_local((double(k.first) + 0.5) * cs, (double(k.second) + 0.5) * cs);
    return w->hlod_level(wk) > 0 ? -1 : w->cell_lod(wk);
  };
  lod.hlod = [w](int64_t x, int64_t z) { return w->hlod_level({x, z}); };
  return lod;
}

namespace {

// 뒤가 보이는 재질(유리·반투명·오려 내기)을 입힌 노드: 뒤에 있는 것을 가려 뺄 수 없다
bool see_through(const editor::Node& node) {
  const editor::Json& slots = node.components["mesh"]["materials"];
  if (!slots.is_arr()) return false;
  for (size_t i = 0; i < slots.size(); ++i) {
    const editor::Material* m = slots[i].is_str() && !slots[i].as_str().empty() ? editor::material_store().resolve(slots[i].as_str()) : nullptr;
    if (m && (m->transmission > 0 || m->blended() || (m->cutout() && !m->base_map.empty()))) return true;
  }
  return false;
}

}  // namespace

void EditorView::build_culler(const Camera& camera, float aspect) {
  const editor::Json& st = editor_->settings();
  cull_show_ = st.flag("culling_show", false);
  if (!st.flag("culling", true)) {
    culler_.disable();
    return;
  }
  const std::optional<Camera>& frozen = viewport_->cull_frozen();
  culler_.begin(frozen ? *frozen : camera, aspect, st.flag("culling_occlusion", true));
  if (!culler_.occlusion()) return;
  // 건물: 도시가 바뀔 때만 상자를 다시 만든다 (90%로 줄여 가장자리에서 잘못 가리지 않게)
  const city::CityModel& m = editor_->city_model();
  if (boxes_rev_ != m.revision() || boxes_model_ != &m) {
    boxes_rev_ = m.revision();
    boxes_model_ = &m;
    building_boxes_.clear();
    if (m.ok()) {
      for (const city::BuildingBox& b : m.building_boxes()) {
        const double r = b.rot_deg * xf::kDeg, c = std::cos(r), sn = std::sin(r);
        const double hw = b.hw * 0.9, hd = b.hd * 0.9, y0 = b.y0, y1 = b.y0 + (b.y1 - b.y0) * 0.9;
        std::array<DVec3, 8> k;
        for (int i = 0; i < 8; ++i) {
          const double lx = (i & 1) ? hw : -hw, lz = (i & 4) ? hd : -hd;
          k[size_t(i)] = scene::kCityBase + DVec3{b.cx + lx * c + lz * sn, (i & 2) ? y1 : y0, b.cz - lx * sn + lz * c};
        }
        building_boxes_.push_back(k);
      }
    }
  }
  if (viewport_->city_visible()) {
    const DVec3 eye = culler_.eye();
    for (const std::array<DVec3, 8>& k : building_boxes_) {
      const DVec3 mid = (k[0] + k[7]) * 0.5;
      const double rad = xf::length(k[7] - k[0]) * 0.5;
      if (xf::length(mid - eye) - rad > 2000.0 || !culler_.frustum_visible(mid, rad)) continue;
      culler_.add_box(k);
    }
  }
  // 상자 노드 (한 변이 1 m 넘는 것)
  const editor::Scene& scene = editor_->scene();
  for (const editor::NodeId id : box_nodes_.update(scene)) {
    const editor::Node& node = *scene.get(id);
    if (!node_drawn(id) || see_through(node)) continue;
    const xf::Box lb = editor::node_local_bounds(node);
    if (lb.empty()) continue;
    const xf::Affine w = editor::node_world(scene, id);
    const DVec3 mid = (lb.lo + lb.hi) * 0.5, half = (lb.hi - lb.lo) * 0.5 * 0.95;
    std::array<DVec3, 8> k;
    double mn = 1e300;
    for (int a = 0; a < 3; ++a) mn = std::min(mn, xf::length(w.vector(xf::axis(a) * (xf::get(half, a) * 2.0))));
    if (mn < 1.0) continue;
    for (int i = 0; i < 8; ++i) {
      const DVec3 p{mid.x + ((i & 1) ? half.x : -half.x), mid.y + ((i & 2) ? half.y : -half.y),
                    mid.z + ((i & 4) ? half.z : -half.z)};
      k[size_t(i)] = viewport_->world_origin + w.point(p);
    }
    const DVec3 c = (k[0] + k[7]) * 0.5;
    if (!culler_.frustum_visible(c, xf::length(k[7] - k[0]) * 0.5)) continue;
    culler_.add_box(k);
  }
}

std::shared_ptr<const gfx::SkyImage> EditorView::sky_image() {
  const gfx::RenderSettings& s = editor_->render_settings();
  if (s.sky_mode != 2 || s.sky_image.empty()) return nullptr;
  if (s.sky_image == sky_image_path_) return sky_image_;
  sky_image_path_ = s.sky_image;
  sky_image_.reset();
  sky_image_error_.clear();
  image::Image img;
  std::string error;
  if (!image::load(s.sky_image, &img, &error)) {
    sky_image_error_ = error;
    return nullptr;
  }
  if (img.block != image::Block::None && !image::decompress_blocks(img, &error)) {
    sky_image_error_ = error;
    return nullptr;
  }
  if (!img.hdr()) image::to_rgbaf(img);
  auto out = std::make_shared<gfx::SkyImage>();
  out->width = int(img.width);
  out->height = int(img.height);
  out->rgb.resize(size_t(img.width) * img.height * 3);
  for (size_t i = 0; i < size_t(img.width) * img.height; ++i)
    for (size_t c = 0; c < 3; ++c) out->rgb[i * 3 + c] = img.rgbaf[i * 4 + c];
  sky_image_ = std::move(out);
  return sky_image_;
}

scene::WaterFrameInput EditorView::water_input() {
  // 물 (자연현상 7단계): 노드 월드 자리·축과 파도를 정하는 바람 (날씨 전체 값: water.height와 같은 식)
  scene::WaterFrameInput wi;
  const editor::Editor::EnvironmentRuntime& env = editor_->environment();
  wi.wind_speed = env.weather.current.wind_speed;
  wi.wind_direction = env.weather.current.wind_direction;
  wi.seed = editor_->environment_settings().seed;
  wi.time = env.seconds;
  const DVec3 o = viewport_->world_origin;
  wi.ripples = &editor_->fx.ripples.pushes();
  wi.ripple_origin = o;
  // 씬이 그대로면 앞에서 읽은 물을 다시 쓴다. 다른 노드만 바뀌었으면 띠는 앞의 것을 그대로 둔다 (격자와 BVH를 다시 만들지 않게)
  const editor::Scene& sc = editor_->scene();
  if (&sc != water_scene_ || sc.revision() != water_revision_) {
    std::vector<editor::WaterBody> next = editor::water_bodies(sc);
    for (editor::WaterBody& b : next)
      for (const editor::WaterBody& old : water_bodies_)
        if (b.strip && old.strip && old.id == b.id && *old.strip == *b.strip) b.strip = old.strip;
    water_bodies_ = std::move(next);
    water_scene_ = &sc;
    water_revision_ = sc.revision();
  }
  for (const editor::WaterBody& b : water_bodies_) {
    scene::WaterBodyInput wb;
    wb.id = b.id;
    wb.params = b.params;
    wb.strip = b.strip;
    wb.strip_origin = {o.x, o.y, o.z};
    const DVec3 p = b.world.t + o;
    const DVec3 ax = b.world.vector({1, 0, 0}), ay = b.world.vector({0, 1, 0}), az = b.world.vector({0, 0, 1});
    wb.position = {p.x, p.y, p.z};
    wb.axis_x = {ax.x, ax.y, ax.z};
    wb.axis_y = {ay.x, ay.y, ay.z};
    wb.axis_z = {az.x, az.y, az.z};
    wi.bodies.push_back(std::move(wb));
  }
  return wi;
}

scene::ParticleFrameInput EditorView::particle_input() {
  // 입자 방출기 (자연현상 2단계): 노드 월드 자리·축과 바람 (카메라 자리의 날씨)
  scene::ParticleFrameInput pi;
  const editor::Editor::EnvironmentRuntime& env = editor_->environment();
  pi.weather = editor_->weather_at(editor_->view_eye);
  pi.wind_seed = editor_->environment_settings().seed;
  pi.time = env.seconds;
  const DVec3 o = viewport_->world_origin;
  for (const editor::ParticleEmitter& e : editor::particle_emitters(editor_->scene())) {
    if (!node_drawn(e.id)) continue;
    scene::ParticleEmitterInput pe;
    pe.id = e.id;
    pe.params = e.params;
    pe.emitting = e.emitting;
    const DVec3 p = e.world.t + o;
    const DVec3 ax = e.world.vector({1, 0, 0}), ay = e.world.vector({0, 1, 0}), az = e.world.vector({0, 0, 1});
    pe.frame.position = {p.x, p.y, p.z};
    pe.frame.axis_x = {ax.x, ax.y, ax.z};
    pe.frame.axis_y = {ay.x, ay.y, ay.z};
    pe.frame.axis_z = {az.x, az.y, az.z};
    if (auto it = editor_->particle_runtime.find(e.id); it != editor_->particle_runtime.end()) {
      pe.restart = it->second.restart;
      pe.burst = it->second.burst;
    }
    pi.emitters.push_back(std::move(pe));
  }
  return pi;
}

namespace {

// 폭발·불 칸의 방출기 열쇠 (노드 id와 겹치지 않게 위 두 비트를 쓴다)
constexpr uint64_t kExplosionEmitter = 1ull << 63;
constexpr uint64_t kFireEmitter = 1ull << 62;

scene::ParticleEmitterInput fx_emitter(uint64_t id, const char* preset, DVec3 p) {
  scene::ParticleEmitterInput e;
  e.id = id;
  gfx::particle_preset(preset, e.params);
  e.frame.position = {p.x, p.y, p.z};
  return e;
}

}  // namespace

void EditorView::add_fx(scene::FrameInput& in) {
  const editor::FxRuntime& fx = editor_->fx;
  const gfx::RenderSettings rs = editor_->look_settings();
  const double t = editor_->environment().seconds;
  const DVec3 o = viewport_->world_origin;
  in.fx.time = t;
  in.fx.ground_haze = std::clamp(rs.heat_haze, 0.0, 1.0);
  // 폭발: 첫 프레임에 불덩이·연기·불꽃을 한꺼번에 내고, 번쩍이는 빛과 뜨거운 공이 잦아든다
  double shake = 0;
  for (const editor::FxExplosion& x : fx.explosions) {
    const double age = std::max(0.0, t - x.start), s = x.size;
    const DVec3 p = x.position + o;
    const bool first = !x.burst_sent;
    scene::ParticleEmitterInput fire = fx_emitter(kExplosionEmitter | (x.serial << 2), "fire", p);
    fire.params.shape = gfx::EmitShape::Sphere;
    fire.params.shape_size = {s * 0.6, s * 0.6, s * 0.6};
    fire.params.spread = 180, fire.params.speed = s * 1.4, fire.params.lifetime = 1.1, fire.params.drag = 2.5;
    fire.params.size_start = s * 0.7, fire.params.size_end = s * 0.25, fire.params.max_particles = 400;
    fire.emitting = false;
    fire.burst = first ? 300 : 0;
    scene::ParticleEmitterInput smoke = fx_emitter(kExplosionEmitter | (x.serial << 2) | 1, "smoke", p);
    smoke.params.shape = gfx::EmitShape::Sphere;
    smoke.params.shape_size = {s * 0.8, s * 0.8, s * 0.8};
    smoke.params.spread = 180, smoke.params.speed = s * 0.6, smoke.params.lifetime = 6.5, smoke.params.drag = 1.0;
    smoke.params.gravity = -0.12, smoke.params.size_start = s * 0.6, smoke.params.size_end = s * 1.6;
    smoke.params.color_start = {0.32, 0.3, 0.28, 0.55}, smoke.params.color_end = {0.45, 0.44, 0.43, 0};
    smoke.params.max_particles = 260;
    smoke.emitting = false;
    smoke.burst = !x.smoke_sent && age >= editor::kExplosionSmokeDelay ? 200 : 0;
    scene::ParticleEmitterInput sparks = fx_emitter(kExplosionEmitter | (x.serial << 2) | 2, "sparks", p);
    sparks.params.spread = 180, sparks.params.speed = 6 + s * 2.5, sparks.params.direction = {0, 1, 0};
    sparks.params.lifetime = 1.8, sparks.params.max_particles = 300;
    sparks.emitting = false;
    sparks.burst = first ? 240 : 0;
    in.particles.emitters.push_back(std::move(fire));
    in.particles.emitters.push_back(std::move(smoke));
    in.particles.emitters.push_back(std::move(sparks));
    // 빛: 처음 0.1초 가장 밝고 1.5초에 걸쳐 잦아든다
    const double flash = std::exp(-age * 2.5);
    if (flash > 0.01) {
      gfx::Light l;
      l.type = gfx::LightType::Point;
      l.position = {p.x, p.y + s * 0.3, p.z};
      l.color = {1.0, 0.55, 0.22};
      l.candela = gfx::to_candela(gfx::LightType::Point, 4.0e5 * s * flash, gfx::LightUnit::Lumen);
      l.range = s * 12;
      in.lights.insert(in.lights.begin(), l);
    }
    if (age < 3.0 && int(in.fx.hot.size()) < scene::kMaxHotSpheres)
      in.fx.hot.push_back({p.x, p.y + s * (0.5 + age), p.z, s * (1.2 + age * 0.6)});
    // 흔들림: 가까울수록, 클수록, 처음일수록 세다
    const double dist = xf::length(p - in.camera.eye);
    shake += s * 0.035 * std::exp(-age * 3.0) / (1.0 + dist / (s * 8.0));
  }
  // 겉면 불 (메시·건물): 타는 자리마다 불꽃 (모두 합쳐 64개쯤까지 물체끼리 고르게 나눈다), 물체마다 연기 하나와 깜박이는 빛 하나
  const auto lit_surfaces = std::count_if(fx.surfaces.begin(), fx.surfaces.end(),
                                          [](const auto& kv) { return kv.second.fire.count(gfx::FireGrid::kBurning) > 0; });
  const size_t flames = std::clamp<size_t>(64 / size_t(std::max<std::ptrdiff_t>(1, lit_surfaces)), 3, 20);
  for (const auto& [key, s] : fx.surfaces) {
    if (key < editor::kFireBuilding && !node_drawn(editor::NodeId(key))) continue;
    if (key >= editor::kFireBuilding && !viewport_->city_visible()) continue;
    const size_t burning = size_t(s.fire.count(gfx::FireGrid::kBurning));
    if (burning == 0) continue;
    const size_t step = (burning + flames - 1) / flames;
    const double k = s.fire.spacing() * std::sqrt(double(step));
    const uint64_t base = kFireEmitter | (1ull << 61) | (uint64_t(s.serial) << 20);
    DVec3 sum{0, 0, 0}, lo{1e300, 1e300, 1e300}, hi{-1e300, -1e300, -1e300};
    size_t seen = 0;
    for (size_t i = 0; i < s.fire.size(); ++i) {
      if (s.fire.state(i) != gfx::FireGrid::kBurning) continue;
      DVec3 n;
      const DVec3 q = editor::fire_point_now(s, i, &n) + o + n * (k * 0.12);
      sum = sum + q;
      lo = {std::min(lo.x, q.x), std::min(lo.y, q.y), std::min(lo.z, q.z)};
      hi = {std::max(hi.x, q.x), std::max(hi.y, q.y), std::max(hi.z, q.z)};
      if (seen++ % step) continue;
      scene::ParticleEmitterInput e = fx_emitter(base | uint64_t(i), "fire", q);
      // 불꽃은 면을 따라 퍼진다 (면 법선 쪽으로는 얇게)
      auto flat = [k](double c) { return std::max(0.03, k * 0.8 * (1 - std::abs(c))); };
      e.params.shape_size = {flat(n.x), flat(n.y), flat(n.z)};
      e.params.size_start = std::max(0.12, k * 0.55), e.params.size_end = std::max(0.05, k * 0.14);
      e.params.speed = 0.6 + k * 0.5, e.params.rate = 24 + 8 * k;
      e.params.max_particles = int(e.params.rate * 1.5) + 8;  // 산 것은 1초 어치 남짓이라 풀을 작게
      in.particles.emitters.push_back(std::move(e));
    }
    const DVec3 mid = sum * (1.0 / double(burning));
    const double extent = std::max({hi.x - lo.x, hi.z - lo.z, s.fire.spacing()});
    scene::ParticleEmitterInput smoke = fx_emitter(base | 0xFFFFF, "smoke", {mid.x, (mid.y + hi.y) / 2, mid.z});
    smoke.params.shape = gfx::EmitShape::Box;
    smoke.params.shape_size = {extent, std::max(0.2, (hi.y - lo.y) * 0.5), extent};
    smoke.params.rate = std::min(90.0, 5.0 + 0.6 * double(burning));
    smoke.params.size_start = std::max(0.3, k * 0.6), smoke.params.size_end = std::max(1.5, k * 3.0);
    smoke.params.color_start = {0.16, 0.15, 0.15, 0.6}, smoke.params.color_end = {0.3, 0.29, 0.29, 0};
    smoke.params.lifetime = 9, smoke.params.max_particles = 1000;
    in.particles.emitters.push_back(std::move(smoke));
    const double flicker = 0.8 + 0.2 * std::sin(t * 12.0 + double(s.serial)) * std::sin(t * 7.9);
    gfx::Light l;
    l.type = gfx::LightType::Point;
    l.position = {mid.x, mid.y + s.fire.spacing() * 0.5, mid.z};
    l.color = {1.0, 0.5, 0.18};
    l.candela = gfx::to_candela(gfx::LightType::Point, 5.0e3 * s.fire.spacing() * std::sqrt(double(burning)) * flicker, gfx::LightUnit::Lumen);
    l.range = extent + 12 + 6 * s.fire.spacing();
    in.lights.insert(in.lights.begin(), l);
    if (int(in.fx.hot.size()) < scene::kMaxHotSpheres) in.fx.hot.push_back({mid.x, hi.y, mid.z, extent * 0.5 + k});
  }
  // 불 영역: 타는 칸마다 불꽃 (영역당 32개까지 고르게), 영역마다 연기 하나와 깜박이는 빛 하나
  for (const editor::FireArea& a : editor::fire_areas(editor_->scene())) {
    if (!node_drawn(a.id)) continue;
    auto it = fx.fires.find(a.id);
    if (it == fx.fires.end()) continue;
    const gfx::FireGrid& g = it->second.grid;
    std::vector<int> burning;
    for (int z = 0; z < g.nz(); ++z)
      for (int x = 0; x < g.nx(); ++x)
        if (g.state(x, z) == gfx::FireGrid::kBurning) burning.push_back(z * g.nx() + x);
    if (burning.empty()) continue;
    const size_t step = (burning.size() + 31) / 32;
    DVec3 sum{0, 0, 0}, lo{1e300, 1e300, 1e300}, hi{-1e300, -1e300, -1e300};
    for (int c : burning) {
      const DVec3 q = editor::fire_cell_center(a, c % g.nx(), c / g.nx()) + o;
      sum = sum + q;
      lo = {std::min(lo.x, q.x), std::min(lo.y, q.y), std::min(lo.z, q.z)};
      hi = {std::max(hi.x, q.x), std::max(hi.y, q.y), std::max(hi.z, q.z)};
    }
    for (size_t i = 0; i < burning.size(); i += step) {
      const int c = burning[i];
      const DVec3 q = editor::fire_cell_center(a, c % g.nx(), c / g.nx()) + o;
      scene::ParticleEmitterInput e = fx_emitter(kFireEmitter | (uint64_t(a.id) << 20) | uint64_t(c), "fire", q);
      const double k = a.cell_size * std::sqrt(double(step));
      e.params.shape_size = {k * 0.7, 0.1, k * 0.7};
      e.params.size_start = std::max(0.3, k * 0.45), e.params.size_end = std::max(0.1, k * 0.12);
      e.params.speed = 1.2 + k * 0.4, e.params.rate = 30 + 10 * k;
      e.params.max_particles = std::min(1000, int(e.params.rate * 1.5) + 8);
      in.particles.emitters.push_back(std::move(e));
    }
    const DVec3 mid = sum * (1.0 / double(burning.size()));
    const double extent = std::max({hi.x - lo.x, hi.z - lo.z, a.cell_size});
    scene::ParticleEmitterInput smoke = fx_emitter(kFireEmitter | (uint64_t(a.id) << 20) | 0xFFFFF, "smoke", mid);
    smoke.params.shape = gfx::EmitShape::Disc;
    smoke.params.shape_size = {extent, 0.2, extent};
    smoke.params.rate = std::min(120.0, 6.0 + 2.0 * double(burning.size()));
    smoke.params.size_start = std::max(0.6, a.cell_size * 0.6), smoke.params.size_end = std::max(3.0, a.cell_size * 3.0);
    smoke.params.color_start = {0.2, 0.19, 0.18, 0.6}, smoke.params.color_end = {0.35, 0.34, 0.33, 0};
    smoke.params.lifetime = 9, smoke.params.max_particles = 1500;
    in.particles.emitters.push_back(std::move(smoke));
    const double flicker = 0.8 + 0.2 * std::sin(t * 13.0 + double(a.id)) * std::sin(t * 7.3);
    gfx::Light l;
    l.type = gfx::LightType::Point;
    l.position = {mid.x, mid.y + a.cell_size, mid.z};
    l.color = {1.0, 0.5, 0.18};
    l.candela = gfx::to_candela(gfx::LightType::Point, 2.0e4 * std::sqrt(double(burning.size())) * flicker, gfx::LightUnit::Lumen);
    l.range = extent + 25;
    in.lights.insert(in.lights.begin(), l);
    if (int(in.fx.hot.size()) < scene::kMaxHotSpheres)
      in.fx.hot.push_back({mid.x, mid.y + extent * 0.3, mid.z, extent * 0.6 + a.cell_size * 2});
  }
  // 자국: 가까운 것부터 그리개가 가린다. 사라지기 앞 마지막 5초 (또는 수명의 1/4)에 옅어진다
  in.fx.decals.reserve(fx.decals.size());
  for (const editor::FxDecal& d : fx.decals) {
    scene::FxDecalDraw dd;
    const DVec3 p = d.position + o;
    dd.position = {p.x, p.y, p.z};
    dd.normal = {d.normal.x, d.normal.y, d.normal.z};
    dd.size = d.size;
    dd.kind = int(d.kind);
    dd.angle = d.angle;
    if (d.lifetime > 0) {
      const double fade = std::min(5.0, d.lifetime * 0.25);
      dd.alpha = std::clamp((d.lifetime - (t - d.start)) / std::max(1e-3, fade), 0.0, 1.0);
    }
    if (dd.alpha > 0.002) in.fx.decals.push_back(dd);
  }
  // 화면 흔들림: 눈과 보는 곳을 같이 옮긴다 (시각으로 만든 잡음, TAA 기록은 그대로)
  if (rs.camera_shake && shake > 1e-4 && !in.camera.ortho) {
    const double a = std::min(shake, 0.6);
    const DVec3 off{a * std::sin(t * 41.0) * std::cos(t * 17.0), a * 0.7 * std::sin(t * 37.0 + 1.3),
                    a * std::sin(t * 29.0 + 2.1) * std::cos(t * 11.0)};
    in.camera.eye = in.camera.eye + off;
    in.camera.target = in.camera.target + off * 0.6;
  }
}

NodeDrawOptions EditorView::node_options(scene::DrawTarget target) const {
  NodeDrawOptions no;
  no.origin = viewport_->world_origin;
  if (culler_.active()) {
    no.cull = &culler_;
    no.cull_show = cull_show_;
  }
  no.mode = viewport_->render_mode();
  no.visible = [this](editor::NodeId id) { return node_drawn(id); };
  no.lod_colors = viewport_->lod_view();
  no.target = target;
  batch_options(no);
  return no;
}

void EditorView::add_outline(scene::FrameInput& in, float ratio) {
  if (!viewport_->overlays_on() || (editor_->selection().empty() && !viewport_->hovered())) return;
  scene::OutlineInput& o = in.outline;
  o.scale = ratio;
  o.moving = editor_->playing() && !editor_->play().paused;
  const std::array<ImU32, 3> colors = ui::Viewport::outline_colors();
  for (size_t i = 0; i < 3; ++i) {
    const ImVec4 c = ImGui::ColorConvertU32ToFloat4(colors[i]);
    o.colors[i] = {c.x, c.y, c.z, c.w};
  }
  // 고른 것이 그대로여도 가리는 것·모양이 바뀌면 다시 그린다
  uint64_t h = viewport_->outline_key();
  const city::CityModel& m = editor_->city_model();
  for (uint64_t v : {editor_->scene().revision(), uint64_t(reinterpret_cast<uintptr_t>(&editor_->scene())), m.revision(), m.live_revision(),
                     editor_->world().revision(), editor_->world().hlod_revision(), editor::mesh_store().revision(),
                     editor::material_store().revision(), uint64_t(viewport_->render_mode()), uint64_t(viewport_->lod_view()),
                     uint64_t(in.quality.pbr), uint64_t(in.look.mode), uint64_t(culler_.active()), uint64_t(cull_show_)})
    h = (h ^ v) * 1099511628211ull;
  o.key = h;
  o.parts = [this, h](const scene::OutlineView& view) {
    const NodeDrawOptions no = node_options(view.pbr ? scene::DrawTarget::HdrPbr : scene::DrawTarget::HdrClassic);
    return nodes_.outline_draws(*device_, editor_->scene(), view, h, [this](std::vector<OutlinePick>& picks) {
      viewport_->outlined(outlined_);
      picks.reserve(outlined_.size());
      for (const ui::Viewport::Outlined& p : outlined_) picks.push_back({p.id, scene::OutlineKind(p.kind)});
    }, no);
  };
}

scene::FrameInput EditorView::frame_input(const Camera& camera, gpu::TextureHandle output, uint32_t width,
                                          uint32_t height, gpu::Rect view, float dt) {
  scene::FrameInput in;
  in.camera = camera;
  in.output = output;
  in.output_width = width;
  in.output_height = height;
  view_pixels_ = std::max(1.0, double(view.height));
  in.view = view;
  in.dt = dt;
  // 후처리 구역 (221): 카메라 눈이 들어간 구역의 색 보정·블룸·노출·비네트를 섞는다
  // 그리기 설정 + 환경(시간대·날씨) + 후처리 구역
  in.look = editor::blend_post_volumes(editor_->look_settings(), editor_->scene(), camera.eye - viewport_->world_origin).settings;
  in.quality = editor_->render_quality();
  in.mode = viewport_->render_mode();
  in.city = viewport_->city_visible();
  in.city_cells = &editor_->city_model().cells();
  in.city_lod = city_lod();
  in.lights = scene_lights();
  in.sky_image = sky_image();
  in.particles = particle_input();
  in.water = water_input();
  add_fx(in);
  in.snow_tracks = &editor_->fx.snow.tracks();
  in.snow_origin = viewport_->world_origin;
  build_culler(camera, height > 0 ? float(width) / float(height) : 1.0f);
  if (culler_.active()) in.city_cull = {&culler_, cull_show_};
  in.extra = [this](const Camera& c, float aspect, scene::DrawTarget target, const scene::SceneLighting& light) {
    NodeDrawOptions no = node_options(target);
    no.depth_first = gfx::effective(editor_->render_settings(), editor_->render_quality()).mode == gfx::RenderMode::RayTraced;
    no.light = light;
    const bool city = viewport_->city_visible();
    no.decal_world = editor::editor_decal_world(*editor_, city);
    no.decal_world_revision = editor_->city_model().revision() * 2 + (city ? 1 : 0);
    no.late = true;
    if (editor_->render_settings().water && !water_bodies_.empty()) {
      const auto& env = editor_->environment();
      no.water_level = [this, &env, fft = editor_->ocean_fft()](const DVec3& p) -> std::optional<double> {
        const DVec3 at = p - viewport_->world_origin;
        const auto hit = editor::water_at(water_bodies_, at.x, at.z, env.seconds, env.weather.current.wind_speed, env.weather.current.wind_direction,
                                          editor_->environment_settings().seed, fft);
        return hit ? std::optional<double>(hit->height + viewport_->world_origin.y) : std::nullopt;
      };
      const std::optional<double> above = no.water_level(c.eye);
      no.under_water = above && *above > c.eye.y;
    }
    std::vector<gpu::Draw> draws = nodes_.prepare(*device_, editor_->scene(), c, aspect, no);
    last_nodes_ = draws.size() - nodes_.depth_draws();
    return draws;
  };
  in.glass_tail = [this] { return nodes_.glass_tail(); };
  in.blend_runs = [this] { return nodes_.blend_runs(); };
  // 프로브 GI (186): 켜진 볼륨 중 첫째. 굽기는 본 카메라 컬링 없이, 굽는 면의 절두체로만 노드를 뺀다
  if (const auto pv = editor::active_probe_volume(editor_->scene())) {
    const gfx::ProbeGrid g = editor::probe_grid(*pv);
    in.probes.on = true;
    in.probes.origin = DVec3{g.origin[0], g.origin[1], g.origin[2]} + viewport_->world_origin;
    in.probes.counts = g.counts;
    in.probes.spacing = g.spacing;
    in.probes.intensity = pv->intensity;
    in.probes.normal_bias = pv->normal_bias;
    in.probes.per_frame = pv->per_frame;
    in.probes.request = editor_->probe_bake_request;
    in.probe_extra = [this](const Camera& c, float aspect, scene::DrawTarget target, const scene::SceneLighting& light) {
      NodeDrawOptions no;
      no.origin = viewport_->world_origin;
      // 굽는 면(90도) 밖의 노드는 뺀다. 면마다 모든 노드를 그리면 유니폼이 커져 면마다 제출하고 기다린다
      probe_culler_.begin(c, aspect, false, 8, 8);
      no.cull = &probe_culler_;
      batch_options(no);
      no.mode = 0;
      no.visible = [this](editor::NodeId id) { return node_drawn(id); };
      no.target = target;
      no.light = light;
      const bool city = viewport_->city_visible();
      no.decal_world = editor::editor_decal_world(*editor_, city);
      no.decal_world_revision = editor_->city_model().revision() * 2 + (city ? 1 : 0);
      return nodes_.prepare(*device_, editor_->scene(), c, aspect, no);
    };
  }
  // 반사 (자연현상 4R): 판 거울들. 반사 카메라로 그릴 때는 보기 컬링 없이 노드를 그린다
  for (const editor::MirrorPlane& m : editor::scene_mirrors(editor_->scene(), viewport_->world_origin,
                                                            [this](editor::NodeId id) { return node_drawn(id); },
                                                            &mirror_nodes_.update(editor_->scene()))) {
    scene::PlanarMirror pm;
    pm.point = m.point;
    pm.normal = {float(m.normal.x), float(m.normal.y), float(m.normal.z)};
    pm.radius = float(m.radius);
    pm.half_u = to_float(m.half_u);
    pm.half_v = to_float(m.half_v);
    pm.id = int(m.id);
    in.mirrors.push_back(pm);
  }
  if (!in.mirrors.empty())
    in.reflect_extra = [this](const Camera& c, float aspect, scene::DrawTarget target, const scene::SceneLighting& light) {
      NodeDrawOptions no;
      no.origin = viewport_->world_origin;
      no.mode = 0;
      batch_options(no);
      no.visible = [this](editor::NodeId id) { return node_drawn(id); };
      no.target = target;
      no.light = light;
      const bool city = viewport_->city_visible();
      no.decal_world = editor::editor_decal_world(*editor_, city);
      no.decal_world_revision = editor_->city_model().revision() * 2 + (city ? 1 : 0);
      return nodes_.prepare(*device_, editor_->scene(), c, aspect, no);
    };
  in.casters = [this](const Camera& c, std::vector<scene::ShadowCaster>& out) {
    NodeDrawOptions no;
    no.origin = viewport_->world_origin;
    no.visible = [this](editor::NodeId id) { return node_drawn(id); };
    batch_options(no);
    nodes_.shadow_casters(*device_, editor_->scene(), c, no, out);
  };
  // 레이트레이싱 (C6): 그림자를 드리우는 메시 노드를 BVH에 넣는다
  in.rt_atlas = &nodes_.rt_atlas();
  in.rt_instances = [this](const Camera& c, std::vector<gfx::RtInstance>& out) {
    NodeDrawOptions no;
    no.origin = viewport_->world_origin;
    no.visible = [this](editor::NodeId id) { return node_drawn(id); };
    nodes_.rt_instances(editor_->scene(), c, no, out);
  };
  return in;
}

scene::FrameRenderer* EditorView::split_frame(int i) {
  std::unique_ptr<scene::FrameRenderer>& f = split_[size_t(i - 1)];
  if (f) return f.get();
  f = std::make_unique<scene::FrameRenderer>();
  std::string error;
  bool ok = f->init(*device_, &error);
  for (const auto& [name, rev] : shader_revs_)  // 고쳐 놓은 셰이더도 같게
    if (const gpu::ShaderBlob* blob = rev && frame_shader(name) ? editor_->shaders().get(name) : nullptr; ok && blob) f->set_shader(*device_, name, *blob, &error);
  if (!ok) {
    editor_->notify("error", "나눈 화면을 준비하지 못함: " + error, "play");
    f->shutdown(*device_);
    f.reset();
    return nullptr;
  }
  return f.get();
}

void EditorView::draw_scene(scene::RenderTargets& targets) {
  apply_shaders();
  sync_city();
  nodes_.soft_poses = &editor_->soft_poses();
  if (poll_textures_) {
    poll_textures_ = false;
    nodes_.textures().poll(*device_, 0, 0);
    preview_nodes_.textures().poll(*device_, 0, 0);
  }
  // 지난 프레임들의 GPU 패스 시간
  {
    std::vector<editor::Editor::GpuPass> passes;
    for (const gpu::PassTiming& t : device_->take_timings()) passes.push_back({t.label, t.ms});
    if (!passes.empty() || !device_->gpu_timers()) editor_->record_gpu(passes, device_->gpu_timers());
  }
  const float k = float(targets.width) / std::max(1.0f, width_);
  auto clip_of = [&](const ui::ViewRect& v) {
    gpu::Rect clip;
    clip.x = std::max(0, int(v.x * k));
    clip.y = std::max(0, int(v.y * k));
    clip.width = std::max(1u, std::min(uint32_t(std::max(1.0f, v.w * k)), targets.width - uint32_t(std::min(clip.x, int(targets.width) - 1))));
    clip.height = std::max(1u, std::min(uint32_t(std::max(1.0f, v.h * k)), targets.height - uint32_t(std::min(clip.y, int(targets.height) - 1))));
    return clip;
  };
  const int views = viewport_->split_views();
  const gpu::Rect clip = clip_of(viewport_->view());
  device_->reset_stats();
  last_nodes_ = 0;
  if (views < 2) {
    for (auto& f : split_)
      if (f) f->shutdown(*device_), f.reset();
    scene::FrameInput in = frame_input(viewport_->render_camera(), targets.color, targets.width, targets.height, clip, dt_);
    add_outline(in, k);
    frame_.render(*device_, *city_, in);
  } else {
    // 화면마다 제 카메라로 컬링하고 그린다. 노출·TAA 기록도 따로 가진다
    uint64_t nodes = 0;
    for (int i = 0; i < views; ++i) {
      scene::FrameRenderer* f = i ? split_frame(i) : &frame_;
      if (!f) continue;
      scene::FrameInput in = frame_input(viewport_->split_camera(i), targets.color, targets.width, targets.height, clip_of(viewport_->split_rect(i)), dt_);
      in.clear_output = i == 0;
      f->render(*device_, *city_, in);
      nodes += std::exchange(last_nodes_, 0);
    }
    last_nodes_ = nodes;
  }
  // 한꺼번에 내기(particles.burst)는 본 3D 뷰가 한 번 썼다
  for (auto& [id, rt] : editor_->particle_runtime) rt.burst = 0;
  for (editor::FxExplosion& x : editor_->fx.explosions) {
    x.burst_sent = true;
    if (editor_->environment().seconds - x.start >= editor::kExplosionSmokeDelay) x.smoke_sent = true;
  }
  // 화면 통계 (3D 뷰 패스만, UI는 뺀다)
  editor::Editor::ViewStats& st = editor_->view();
  st.draw_calls = device_->stats().draws;
  st.vertices = device_->stats().vertices;
  st.visible_nodes = last_nodes_;
  st.extra_triangles = viewport_->city_visible() ? city_->triangle_count() : 0;
  st.width = int(clip.width);
  st.height = int(clip.height);
  const scene::FrameInfo& fi = frame_.info();
  st.render_width = int(fi.width);
  st.render_height = int(fi.height);
  st.pbr = fi.pbr;
  st.taa = fi.taa;
  st.bloom_levels = fi.bloom_levels;
  st.env_bakes = fi.env_bakes;
  st.probes_total = fi.probes_total;
  st.probes_baked = fi.probes_baked;
  st.probes_active = fi.probes_active;
  st.particle_emitters = fi.particles.emitters;
  st.particle_capacity = fi.particles.capacity;
  st.particle_bytes = fi.particles.bytes;
  st.particle_colliding = fi.particles.colliding;
  st.smoke_shadows = fi.particles.smoke_shadows;
  st.particle_spawned = fi.particles.spawned;
  st.water_bodies = fi.water.bodies;
  st.water_vertices = fi.water.vertices;
  st.water_lods = fi.water.strip_lods;
  st.underwater = fi.water.underwater;
  st.water_ripples = fi.water.ripples;
  st.fx_decals = fi.fx_decals;
  st.heat_haze = fi.heat_haze;
  st.probe_bakes = fi.probe_bakes;
  st.probe_bake_ms = fi.probe_bake_ms;
  st.rt_active = fi.rt;
  st.path_trace = fi.path_trace;
  st.rt_triangles = fi.rt_triangles;
  st.rt_instances = fi.rt_instances;
  st.rt_meshes = fi.rt_meshes;
  st.rt_bytes = fi.rt_bytes;
  st.rt_build_ms = fi.rt_build_ms;
  st.rt_hardware = fi.rt_hardware;
  st.rt_hardware_supported = fi.rt_hardware_supported;
  st.path_samples = fi.path_samples;
  st.probes_rt = fi.probes_rt;
  st.pixel_gi = fi.pixel_gi;
  st.gi_width = fi.gi_width;
  st.gi_height = fi.gi_height;
  st.env_bake_ms = fi.env_bake_ms;
  st.lights = fi.lights;
  st.lights_total = fi.lights_total;
  st.shadow_cascades = fi.shadow_cascades;
  st.shadow_draws = fi.shadow_draws;
  st.batched_nodes = nodes_.batched_nodes();
  st.batch_draws = nodes_.batch_draws();
  st.local_shadows = fi.local_shadows;
  st.local_shadow_draws = fi.local_shadow_draws;
  st.shadow_from_light = fi.shadow_from_light;
  st.sky_mode = fi.sky_mode;
  st.atmo_ms = fi.atmo_ms;
  st.atmo_builds = fi.atmo_builds;
  st.clouds = fi.clouds;
  st.clouds_volumetric = fi.clouds_volumetric;
  st.cloud_shadow = fi.cloud_shadow;
  st.fog_volumetric = fi.fog_volumetric;
  st.precip_drops = fi.precip_drops;
  st.rain_cover = fi.rain_cover;
  st.rain_splashes = fi.rain_splashes;
  st.lightning = fi.lightning;
  st.bolt_segments = fi.bolt_segments;
  st.night_sky = fi.night.drawn;
  st.star_limit = fi.night.limiting_magnitude;
  st.stars_drawn = fi.night.stars;
  st.planets_drawn = fi.night.planets;
  st.rainbow = fi.night.rainbow;
  st.reflect_ssr = fi.ssr;
  st.planar_mirror = fi.planar_mirror;
  st.planar_width = fi.planar_width;
  st.planar_height = fi.planar_height;
  st.fog = fi.fog;
  st.aerial = fi.aerial;
  st.direct = fi.direct;
  st.sky_image_error = sky_image_error_;
  st.texture_count = nodes_.textures().size();
  st.texture_bytes = nodes_.textures().bytes();
  st.mesh_count = nodes_.mesh_count();
  st.mesh_bytes = nodes_.mesh_bytes();
  st.city_bytes = city_->city_bytes();
  st.hlod_bytes = city_->hlod_bytes();
  const gpu::MemoryStats& mem = device_->memory();
  st.device_buffer_bytes = mem.buffer_bytes;
  st.device_texture_bytes = mem.texture_bytes;
  st.device_buffers = mem.buffers;
  st.device_textures = mem.textures;
  {
    const scene::CullCount& a = nodes_.culled();
    const scene::CullCount& b = city_->culled();
    st.cull_tested = a.tested + b.tested;
    st.cull_frustum = a.frustum + b.frustum;
    st.cull_occluded = a.occluded + b.occluded;
    st.cull_occluders = uint64_t(culler_.active() ? culler_.occluders() : 0);
  }
  draw_material_preview();
}

void EditorView::draw_material_preview() {
  // 재질 패널이 이번 프레임에 그림을 달라고 했을 때만 (기능 201)
  const int want = std::exchange(preview_want_, -1);
  if (want < 0 || !preview_.color.id) return;
  if (want != preview_shape_ || !preview_scene_.get(preview_node_)) {
    if (preview_node_) preview_scene_.remove(preview_node_);
    static const char* kShapes[] = {"sphere", "box", "plane"};
    editor::Json mesh = editor::Json::object();
    mesh.set("shape", std::string(kShapes[want]));
    editor::Json comps = editor::Json::object();
    comps.set("mesh", std::move(mesh));
    preview_node_ = preview_scene_.create("미리보기", 0, std::move(comps));
    preview_shape_ = want;
  }
  if (const editor::Node* n = preview_scene_.get(preview_node_)) {
    editor::Json mesh = n->components["mesh"];
    editor::Json mats = editor::Json::array();
    mats.push(preview_material_);
    mesh.set("materials", std::move(mats));
    preview_scene_.set_component(preview_node_, "mesh", std::move(mesh));
  }
  Camera cam;
  cam.eye = want == 2 ? DVec3{0, 1.3, 1.3} : DVec3{1.5, 1.1, 1.9};
  cam.target = {0, 0, 0};
  cam.fov_y = 40.0f * kPi / 180.0f;
  cam.near_plane = 0.05f;
  scene::FrameInput in;
  in.camera = cam;
  in.output = preview_.color;
  in.output_width = preview_.width;
  in.output_height = preview_.height;
  in.view.width = preview_.width;
  in.view.height = preview_.height;
  in.dt = dt_;
  in.look = editor_->render_settings();
  in.quality = editor_->render_quality();
  in.quality.resolution_scale = 1.0;
  in.city = false;
  in.shadows = false;
  in.look.fog = false;  // 미리보기 공은 안개 없이
  in.look.clouds = false;
  in.look.vignette = 0;  // 작은 공에 가장자리 어둡게는 안 맞는다
  in.look.mode = gfx::RenderMode::Raster;  // 미리보기 공은 장면 BVH에 없다
  in.sky_image = sky_image();
  in.extra = [this](const Camera& c, float aspect, scene::DrawTarget target, const scene::SceneLighting& light) {
    NodeDrawOptions no;
    no.target = target;
    no.light = light;
    no.late = true;
    return preview_nodes_.prepare(*device_, preview_scene_, c, aspect, no);
  };
  in.glass_tail = [this] { return preview_nodes_.glass_tail(); };
  in.blend_runs = [this] { return preview_nodes_.blend_runs(); };
  preview_frame_.render(*device_, *city_, in);
}

bool EditorView::screenshot(int width, int height, int samples, const std::string& path, std::string* error) {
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
  sync_city();
  gpu::Rect all;
  all.width = shot_.width;
  all.height = shot_.height;
  shot_frame_.reset_history();
  // 같은 카메라로 여러 번 그려 쌓는다 (경로 추적 표본, TAA, 픽셀 GI 시간 누적)
  for (int i = 0; i < std::clamp(samples, 1, 4096); ++i)
    shot_frame_.render(*device_, *city_, frame_input(c, shot_.color, shot_.width, shot_.height, all, 1.0f / 60.0f));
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
    preview_nodes_.shutdown(*device_);
    frame_.shutdown(*device_);
    shot_frame_.shutdown(*device_);
    for (auto& f : split_)
      if (f) f->shutdown(*device_), f.reset();
    preview_frame_.shutdown(*device_);
    if (preview_.color.id) device_->destroy_texture(preview_.color);
    if (preview_.depth.id) device_->destroy_texture(preview_.depth);
    preview_ = {};
    if (shot_.color.id) device_->destroy_texture(shot_.color);
    if (shot_.depth.id) device_->destroy_texture(shot_.depth);
    shot_ = {};
  }
  ImGui::DestroyContext(context_);
  context_ = nullptr;
}

std::string EditorView::missing_glyphs() const {
  if (!context_) return {};
  ImGuiContext* before = ImGui::GetCurrentContext();
  ImGui::SetCurrentContext(context_);
  std::string out = ui::missing_glyphs(*ImGui::GetIO().Fonts);
  ImGui::SetCurrentContext(before);
  return out;
}

bool EditorView::wants_text() const { return context_ && ImGui::GetIO().WantTextInput; }

}  // namespace prism::viewer
