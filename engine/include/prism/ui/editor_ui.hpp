// 에디터 화면: Dear ImGui로 그린 패널들. 모든 버튼·메뉴·단축키는 에디터 명령(Editor::run)을 부른다.
// 그래서 사람이 누른 것과 MCP로 AI가 부른 것이 같은 명령, 같은 기록, 같은 검사를 지난다.
//
// 패널: 메뉴 막대, 아웃라이너(노드 나무), 인스펙터(컴포넌트·스키마 칸), 기록, 알림, MCP, 플러그인,
//       도움말, 설정(단축키 포함), 상태 막대, 명령 팔레트(Ctrl+K), 오른쪽 클릭 메뉴, 확인 창, 잠깐 뜨는 알림.
// 판: 네이티브(Vulkan)와 웹(WebGPU) 모두 같은 코드다. 앱은 ImGui 입력만 채우고 draw()를 부른다.
#pragma once

#include <imgui.h>

#include <cstdint>
#include <functional>
#include <initializer_list>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "prism/editor/editor.hpp"
#include "prism/editor/prefab.hpp"
#include "prism/ui/view_camera.hpp"

namespace prism::ui {

// 서 있는 판 거울 만들기 (scene.create 입력): 노드 +Y가 비추는 쪽이라 X로 90도 세운다 (자연현상 4R)
inline constexpr const char* kMirrorCreate =
    R"({"name":"거울","shape":"plane","components":{"transform":{"rotation":[90,0,0],"scale":[2,1,3]},"mesh":{"shape":"plane","mirror":true}}})";

using editor::Json;
using editor::NodeId;

// 스키마로 입력 칸 하나를 그린다. 값이 바뀐 프레임에 true.
// active: 끌기처럼 이어지는 입력이 시작/끝난 때를 알린다 (기록 하나로 묶을 때 쓴다).
struct FieldEvents {
  bool changed = false;
  bool activated = false;    // 이 프레임에 입력을 잡기 시작함
  bool deactivated = false;  // 이 프레임에 입력을 놓음
};
FieldEvents schema_field(const char* label, const Json& schema, Json& value, bool mixed = false);
// 파일 고르기 창: 앱이 채운다 (네이티브는 SDL 창, 웹은 <input type=file>로 받아 메모리 파일에 둔다).
// save가 참이면 저장할 이름을 고른다. done(경로)은 나중에, 다른 스레드에서 불려도 된다. 고르지 않으면 빈 글.
// 스키마에서 "x-widget":"file"인 글 칸 옆에 "찾기" 단추가 생긴다 ("x-save":true면 저장 창).
using FileDialog = std::function<void(bool save, const std::string& current, std::function<void(std::string)> done)>;
void set_file_dialog(FileDialog dialog);
bool has_file_dialog();
// 객체 스키마의 모든 칸 (명령 인자 폼, 설정)
bool schema_form(const Json& schema, Json& value, std::map<std::string, std::vector<editor::SchemaIssue>>* issues = nullptr);

class EditorUi {
public:
  explicit EditorUi(editor::Editor& editor);
  ~EditorUi();
  EditorUi(const EditorUi&) = delete;
  EditorUi& operator=(const EditorUi&) = delete;

  // ImGui::NewFrame()과 ImGui::Render() 사이에 부른다. 화면 크기는 io.DisplaySize.
  void draw();
  // 바깥 에디터(Electron·브라우저의 HTML 창)가 메뉴·패널·상태 줄을 그릴 때 켠다.
  // 켜면 캔버스 전체가 3D 뷰이고, 뷰 위 손잡이·오버레이·오른쪽 메뉴·입력 창만 그린다.
  bool host_mode = false;
  // 내보낸 게임: 3D 뷰만 그린다. 편집 단축키·메뉴·알림·자동 저장이 없다 (host_mode와 같이 켠다)
  bool game_mode = false;
  // 런타임 디버그 화면만 (에디터 재구성 5단계): 편집 패널은 끄고 3D 뷰 위에 성능·알림 창만 띄운다.
  // 편집은 새 에디터(editor-app)가 한다. 독립 실행 뷰어가 켜고, --edit-panels면 예전 ImGui 편집 화면.
  bool debug_only = false;
  // 패널이 덮지 않은 가운데 3D 뷰 자리 (draw 뒤에 맞는 값)
  ViewRect view() const { return view_; }
  // 3D 뷰의 오른쪽 클릭·끌기를 UI가 쓰지 않을 때 true (앱이 카메라를 돌려도 됨)
  bool view_hovered() const { return view_hovered_; }

  // 노드의 세계 위치를 화면 좌표로 (AI 표시를 뷰포트에 그릴 때). 없으면 목록으로만 보인다.
  std::function<bool(NodeId, float* sx, float* sy)> project;
  // 단축키를 명령으로 보내기 전에 3D 뷰에 묻는다 (참이면 뷰가 썼다)
  std::function<bool(const std::string& key)> key_filter;
  // 3D 뷰가 오른쪽 버튼을 쓰는 중이면 참 (오른쪽 클릭 메뉴를 열지 않는다)
  std::function<bool()> busy;
  // 3D 뷰 오른쪽 클릭: 뷰가 마우스 아래 노드를 고른다. true면 메뉴는 바깥 HTML 에디터가 그린다 (view.state의 menu)
  std::function<bool()> context_request;
  // 3D 뷰의 도시 도구 이름 (off road paint parcels building snap). 앱이 채운다 (없으면 view.city 명령으로 묻는다).
  std::function<std::string()> city_tool;
  // 화면 점 아래의 3D 점 (에셋을 3D 뷰에 끌어 놓을 때). 앱이 채운다.
  std::function<std::optional<DVec3>(float sx, float sy)> surface_at;
  // 화면 점에서 나가는 에디터 좌표 광선 (시작, 방향). 재질을 3D 뷰에 끌어 놓을 때. 앱이 채운다.
  std::function<std::optional<std::pair<DVec3, DVec3>>(float sx, float sy)> ray_at;
  // 재질 미리보기 그림 (shape 0 구, 1 상자, 2 평면). 앱이 이번 프레임에 그려 GPU 텍스처 번호를 준다 (없으면 0).
  std::function<uint32_t(const std::string& material, int shape)> material_preview;
  // 그림 파일을 작은 그림으로 보여 줄 GPU 텍스처 번호 (재질 라이브러리 미리보기). 앱이 채운다 (없으면 0).
  std::function<uint32_t(const std::string& path)> image_thumb;
  // 에디터 좌표 (0,0,0)의 월드 자리: 인스펙터의 셀 번호·월드 좌표 줄에 쓴다
  DVec3 world_origin{0, 0, 0};

  // --- 앱·테스트가 부르는 동작 (화면에서 누르는 것과 같은 길) ---
  // 단축키 하나 ("Ctrl+Z" 꼴). 명령이 있으면 돌리고 true.
  bool press_key(std::string_view key);
  // 명령을 부른다: 인자가 필요하면 폼을 열고, 되돌리기 어려우면 확인 창을 연다.
  // 바로 돌았으면 결과, 아니면 null.
  Json invoke(std::string_view command, const Json& args = Json::object());
  void open_palette(std::string query = {});
  void close_popups();
  void open_help(std::string command = {});
  // 패널 하나의 도움말 (? 단추): 그 패널이 쓰는 명령 묶음, 플러그인 패널이면 그 플러그인 명령
  void open_panel_help(std::string_view id);
  // name: 패널 id. "bottom"은 아래 자리의 모든 패널, "status"는 상태 막대
  void show_panel(std::string_view name, bool shown);
  bool panel_shown(std::string_view name) const;

  // --- 패널과 배치 (editor_ui_layout.cpp) ---
  // 패널: 왼쪽·오른쪽·아래 자리에 탭으로 쌓이거나 떠 있다. 탭을 끌어 다른 자리나 3D 뷰 가운데(띄우기)에 놓는다.
  struct Panel {
    std::string id, title;
    std::vector<std::string> groups;  // ? 단추가 여는 명령 묶음 (x-group)
    std::string plugin;               // 플러그인 패널이면 그 플러그인 (? 단추가 그 플러그인 도움말)
    std::string command;              // 명령 패널이면 그 명령 (스키마에 x-panel)
    std::function<void()> draw;       // 비면 명령 패널: 인자 칸, 실행 단추, 결과
  };
  // 패널을 더한다 (같은 id면 바꾼다). 처음엔 숨겨 두고 보기 메뉴에 나온다.
  void add_panel(Panel panel);
  std::vector<std::string> panel_ids() const;
  const Panel* panel(std::string_view id) const;
  // "left", "right", "bottom", "float". 숨겼으면 ""
  std::string panel_region(std::string_view id) const;
  // 패널을 다른 자리로 (보이게 하고 그 탭을 고른다). index가 음수면 끝에.
  bool move_panel(std::string_view id, std::string_view region, int index = -1);
  // 키보드: 패널에 초점 (그 탭을 고르고 창에 초점). F6이 다음 패널, Shift+F6이 앞 패널. "view"는 3D 뷰.
  void focus_panel(std::string_view id);
  void focus_next(bool back = false);
  const std::string& focused_panel() const { return focused_; }
  // 배치: {"left":[id..],"right":[..],"bottom":[..],"float":[..],"hidden":[..],"left_w","right_w","bottom_h"}
  Json layout_json() const;
  bool apply_layout(const Json& layout, std::string* error = nullptr);
  // 이름 있는 배치: 기본은 편집·도시·조명. 저장한 것은 설정 layouts에, 지금 것은 설정 layout에 남는다.
  bool load_layout(std::string_view name, std::string* error = nullptr);
  bool save_layout(std::string_view name, std::string* error = nullptr);
  std::vector<std::string> layout_names() const;
  static Json builtin_layout(std::string_view name);
  // 화면 말: 설정 language가 en이면 영어 (명령 이름은 그대로)
  const char* tr(const char* ko) const;

  // --- 애니메이션 패널 (editor_ui_anim.cpp) ---
  // 패널이 다루는 애니메이터: 고른 노드를 품은 것, 없으면 마지막에 다룬 것
  NodeId anim_root() const;
  bool anim_playing() const { return anim_playing_; }
  void set_anim_playing(bool on) { anim_playing_ = on; }
  // 지난 프레임에 그린 클립 목록 줄 가운데, 타임라인 보기의 트랙 줄에서 시각 t 자리 (시험·끌어 놓기용)
  std::optional<ImVec2> anim_clip_screen(int clip) const;
  std::optional<ImVec2> anim_track_screen(int track, double t) const;

  // --- 아웃라이너 (editor_ui_outliner.cpp) ---
  // 찾기: 이름, t:종류, tag:태그, mat:재질 (scene.find와 같은 말)
  void set_outliner_query(std::string query);
  const std::string& outliner_query() const { return outliner_query_; }
  // 지금 펼쳐 보이는 줄 (수십만 개도 보이는 줄만 그린다)
  const std::vector<NodeId>& outliner_rows();
  void set_outliner_open(NodeId id, bool open);
  void set_outliner_by_cell(bool by_cell);
  // 이름 바꾸기 (F2, 두 번 누르기): 시작하고, 빈 글이면 그만둔다
  void start_rename(NodeId id);
  NodeId renaming() const { return rename_id_; }
  bool finish_rename(const std::string& name);
  // 아웃라이너에서 끌어 놓기와 같은 길: ids를 parent 아래로 (0이면 맨 위), 월드 자리는 그대로
  bool drop_nodes(const std::vector<NodeId>& ids, NodeId parent);

  // --- 파일 ---
  // 지난번에 저장하지 않고 끝난 작업이 있어 묻는 창이 떠 있는가. 답: 0 복구, 1 버리기, 2 나중에
  bool recovery_prompt() const { return recovery_prompt_; }
  // 저장 폴더가 늦게 열렸을 때(웹의 IndexedDB): 설정의 배치를 다시 읽고 복구할 작업을 다시 묻는다.
  void storage_ready();
  // 명령 인자 폼을 연다 (args로 칸을 미리 채운다)
  void open_form(const std::string& command, const Json& args);
  // 파일을 화면에 끌어 놓았다: 모델이면 가져오기(설정의 import_ask면 폼을 먼저), 씬 파일이면 열기.
  // point는 놓은 자리의 3D 점(3D 뷰 밖이면 없음).
  void drop_file(const std::string& path, const std::optional<DVec3>& point);
  void answer_recovery(int choice);

  // --- 에셋 브라우저 (editor_ui_assets.cpp) ---
  // 에셋을 3D 뷰에 끌어 놓은 것과 같은 길: point가 있으면 그 자리 바닥에 놓는다
  bool drop_asset(const std::string& id, const std::optional<DVec3>& point);
  // 지금 보이는 목록 (asset.list 결과: items, folders, root). 바뀐 것이 있으면 다시 읽는다.
  const Json& asset_items();
  void refresh_assets();
  void set_asset_query(std::string q) { asset_query_ = std::move(q); assets_dirty_ = true; }
  void set_asset_folder(std::string f) { asset_folder_ = std::move(f); assets_dirty_ = true; }  // "*"는 모두
  size_t asset_thumbs() const { return asset_thumbs_.size(); }
  // 재질을 화면 점(sx, sy)에 끌어 놓는다: 맞은 노드에 입힌다. face면 맞은 면의 슬롯만 (Alt를 누르고 놓을 때)
  bool drop_material(const std::string& id, float sx, float sy, bool face);
  // 데칼(204): 화면 자리 표면에 재질을 데칼로 붙인다 (decal.place)
  bool drop_decal(const std::string& id, float sx, float sy);
  // 재질 패널에서 보는 재질
  const std::string& material_selected() const { return material_sel_; }
  // 광원 패널의 하늘 판 (지난 프레임): 가운데와 반지름. 그리지 않았으면 반지름 0
  ImVec2 sun_dial_center() const { return dial_center_; }
  float sun_dial_radius() const { return dial_radius_; }
  void select_material(std::string id) { material_sel_ = std::move(id); }
  // 에셋 타일을 끌고 있다 (놓으면 3D 뷰 위일 때 그 자리에 놓는다)
  void begin_asset_drag(std::string id) { asset_drag_ = std::move(id); }
  // 3D 뷰 구석 통계 (설정 stats_overlay가 켜졌을 때 지난 프레임에 그린 줄)
  const std::vector<std::string>& overlay_lines() const { return overlay_lines_; }
  // 셰이더 패널에서 고른 셰이더와 고치는 원문
  const std::string& shader_selected() const { return shader_sel_; }
  void select_shader(const std::string& name);
  std::string& shader_text() { return shader_buf_; }

  // 테스트가 보는 상태
  bool palette_open() const { return palette_open_; }
  const std::string& form_command() const { return form_cmd_; }
  const std::string& confirm_command() const { return confirm_cmd_; }
  bool confirm(bool yes);  // 확인 창의 "실행"/"취소"
  bool submit_form();      // 인자 폼의 "실행"
  Json& form_args() { return form_args_; }
  const std::string& form_error() const { return form_error_; }
  size_t toasts() const { return toasts_.size(); }
  const std::string& help_command() const { return help_cmd_; }

  // 키 이름 만들기: ImGui 키 + 수정키 → "Ctrl+Shift+D" (못 만들면 빈 문자열)
  static std::string key_name(ImGuiKey key, bool ctrl, bool shift, bool alt);

private:
  void register_commands();
  void register_panels();
  void apply_style();
  static void apply_prism_colors(ImGuiStyle& s);
  void draw_panels(float top, float bottom);
  void draw_region(const std::string& region, ImVec2 pos, ImVec2 size);
  void draw_panel_body(const Panel& p);
  void draw_panel_header(const Panel& p);
  void draw_command_panel(const Panel& p);
  void draw_drop_zones();
  void draw_file_menu();
  void draw_recovery();
  void draw_layers();
  void sync_plugin_panels();
  void store_layout();
  bool shown_in(const std::string& region) const;
  void rebuild_outliner_rows();
  void draw_outliner_row(NodeId id, int depth);
  void handle_shortcuts();
  void draw_menu();
  void draw_outliner();
  void draw_inspector();
  void draw_transform_extras(const Json& info);
  void draw_history();
  void draw_log();
  void draw_mcp();
  void draw_plugins();
  void draw_help();
  void draw_settings();
  void draw_status();
  void draw_palette();
  void draw_form();
  void draw_confirm();
  void draw_context_menu();
  void open_view_menu();  // 3D 뷰 오른쪽 클릭
  void draw_toasts();
  void draw_debug();  // debug_only일 때 성능·알림 창
  void draw_ai_overlay();
  void draw_assets();
  void draw_material();  // editor_ui_material.cpp
  void draw_texlib();    // editor_ui_texlib.cpp
  void draw_light();     // editor_ui_light.cpp
  void draw_physics();   // editor_ui_physics.cpp
  void draw_audio();     // editor_ui_audio.cpp
  void draw_nav();       // editor_ui_nav.cpp
  void draw_anim();      // editor_ui_anim.cpp
  void draw_key_button(const Json& info, const std::string& key);
  void anim_tick(float dt);
  void draw_perf();
  void draw_perf_memory();
  void draw_perf_flythrough();
  int fly_path_ = 0;
  float fly_seconds_ = 20.0f;
  void draw_render();  // editor_ui_render.cpp
  void draw_environment();  // editor_ui_environment.cpp: 환경·날씨, 입자 (그리기 패널 안)
  void draw_city();
  void draw_world();  // editor_ui_world.cpp
  void draw_frame_graph(float height);
  void draw_shaders();
  void draw_view_overlay();
  void finish_asset_drag();
  const editor::Thumb* asset_thumb(const std::string& id, const std::string& kind, int* budget);
  bool command_item(const std::string& name, const char* label = nullptr, bool menu = true);
  void tooltip_for(const std::string& command);
  void select_node(NodeId id, bool add = false);
  void pump_log();
  Json run(std::string_view name, const Json& args = Json::object());

  editor::Editor& ed_;
  ViewRect view_;
  bool view_hovered_ = false;
  std::map<std::string, bool, std::less<>> panels_;  // 보이기
  std::vector<Panel> panel_list_;
  std::map<std::string, std::vector<std::string>> regions_;  // left/right/bottom/float → 패널 id 순서
  float left_w_ = 250, right_w_ = 330, bottom_h_ = 230;
  std::map<std::string, std::string> region_tab_;  // 자리마다 고른 탭
  std::set<std::string> select_tab_;               // 다음 프레임에 고를 탭
  std::string focused_;                            // 초점 있는 패널
  std::string focus_request_;
  std::map<std::string, Json> command_panel_args_, command_panel_result_;
  uint64_t plugin_panels_seen_ = ~uint64_t(0);
  bool layout_ready_ = false;  // 처음 배치를 읽기 전에는 설정에 쓰지 않는다
  std::string bottom_tab_ = "history";  // 예전 이름: 아래 자리에서 고른 탭
  // 도시 패널 (editor_ui_city.cpp): 도시 모델 판이 바뀔 때만 요약·검사·손 고침 목록을 다시 묻는다
  struct CityPanel {
    const void* model = nullptr;
    uint64_t revision = ~uint64_t(0);
    Json info, issues, edits, terrain;  // terrain: terrain.edits 결과
    std::string heightmap_path;
    int heightmap_fit = 0;
    double heightmap_lo = 0, heightmap_hi = 100;
    std::string level = "all";
    std::string import_path;
    int import_mode = 0;
    std::string zone;
    int prop_kind = 0, prop_class = 4, prop_side = 0;
    double prop_spacing = 25;
  } city_;
  // 모양
  std::string style_theme_;
  double style_scale_ = -1, base_scale_ = 1;
  ImGuiStyle base_style_;
  bool style_ready_ = false;
  bool english_ = false;
  // 아웃라이너
  std::string outliner_query_;
  std::set<NodeId> outliner_closed_;
  std::vector<NodeId> outliner_rows_;
  std::vector<int> outliner_depth_;
  std::vector<std::string> outliner_headers_;  // 셀로 묶을 때 줄마다 셀 머리 (비면 노드 줄)
  bool outliner_by_cell_ = false;
  bool outliner_dirty_ = true;
  const void* outliner_scene_ = nullptr;
  uint64_t outliner_revision_ = ~uint64_t(0);
  std::string outliner_active_;
  NodeId outliner_anchor_ = 0;  // Shift로 이어 고르기의 시작
  NodeId rename_id_ = 0;
  std::string rename_buf_;
  bool rename_focus_ = false;
  NodeId scroll_to_ = 0;
  std::string new_layer_;
  Json layers_cache_;
  const void* layers_scene_ = nullptr;
  uint64_t layers_rev_ = ~uint64_t(0);
  // 에셋 브라우저
  Json assets_;
  bool assets_dirty_ = true;
  uint64_t assets_rev_ = ~uint64_t(0);
  std::string asset_query_, asset_folder_ = "*", new_folder_;
  int asset_kind_ = 0;  // 0 모두, 1 메시, 2 프리팹, 3 재질
  std::string material_sel_;   // 재질 패널에서 보는 재질
  int material_shape_ = 0;     // 미리보기 모양 (0 구, 1 상자, 2 평면)
  bool material_editing_ = false;
  // 재질 라이브러리 (texlib)
  Json texlib_;
  bool texlib_dirty_ = true;
  double texlib_asked_ = -1;
  std::string texlib_query_, texlib_category_, texlib_sel_;
  int texlib_page_ = 0;
  void settings_rows(std::initializer_list<const char*> keys, const Json& cur, const char* label);
  void sun_dial(double elevation, double azimuth);
  ImVec2 dial_center_{0, 0};
  float dial_radius_ = 0;
  bool nav_editing_ = false;      // 길 찾기 설정을 끄는 중 (기록 하나)
  int nav_people_ = 100, nav_cars_ = 40;
  Json nav_area_, nav_lanes_;  // 길 찾기 패널: 3D 커서 자리의 칸과 가까운 차로
  uint32_t nav_seed_ = 0;
  bool audio_editing_ = false;    // 소리 패널에서 값을 끄는 중 (기록 하나)
  bool physics_editing_ = false;  // 물리 패널에서 값을 끄는 중 (기록 하나)
  // 애니메이션 패널
  bool anim_playing_ = false;
  NodeId anim_last_root_ = 0;
  float anim_px_per_s_ = 80.0f;
  int anim_drag_track_ = -1, anim_drag_index_ = -1;
  float anim_drag_x0_ = 0;
  double anim_drag_start0_ = 0;
  int anim_rename_clip_ = -1;
  std::string anim_rename_;
  std::vector<ImVec2> anim_clip_pos_;
  float anim_x0_ = 0, anim_rows_y_ = -1;
  bool light_editing_ = false;  // 광원 패널에서 값을 끄는 중 (기록 하나)
  // 성능·셰이더
  std::vector<std::string> overlay_lines_;
  std::string shader_sel_, shader_buf_;
  uint64_t shader_buf_rev_ = ~uint64_t(0);
  bool shader_dirty_ = false;
  std::map<std::string, editor::Thumb> asset_thumbs_;
  std::string asset_drag_;
  std::string asset_rename_id_, asset_rename_;
  Json asset_usages_;
  bool asset_usages_open_ = false;
  // 파일
  bool recovery_prompt_ = false, recovery_checked_ = false;

  bool palette_open_ = false, palette_focus_ = false;
  std::string palette_query_;
  int palette_cursor_ = 0;

  std::string form_cmd_;
  Json form_args_;
  std::string form_error_;
  bool form_open_ = false;

  std::string confirm_cmd_;
  Json confirm_args_;
  std::string confirm_reason_;
  bool confirm_open_ = false;

  bool context_open_ = false;
  Json context_cmds_;

  std::string help_cmd_;
  std::string help_text_;
  std::string help_panel_;  // ? 단추로 연 도움말이면 그 패널

  std::string add_component_query_;
  std::string keymap_capture_;  // 키를 받는 중인 명령
  std::string keymap_message_;
  bool editing_ = false;          // 인스펙터 끌기 중 (기록 하나로 묶는 중)

  struct Toast {
    std::string level, message;
    NodeId node = 0;
    double until = 0;
  };
  std::vector<Toast> toasts_;
  uint64_t log_seen_ = 0;
  double time_ = 0;
};

}  // namespace prism::ui
