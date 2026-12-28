// 에디터 3D 뷰: 고르기(클릭·사각형·필터·그룹), 기즈모(이동·회전·크기), G/R/S 키 변형, 끌어 바닥·표면 위로 옮기기,
// 붙이기(격자·점·표면), 거리 재기, 치수·셀 경계 표시, 카메라(궤도·날기·평면도·책갈피·이동), 보기 방식, 선택만 보기, 화면 저장.
//
// 마우스·키는 ImGuiIO에서 읽는다(네이티브 SDL3와 웹 캔버스가 같은 코드). 그림 위 표시(기즈모, 치수, 격자 글자)는
// ImGui 뒷면 그리기 목록에 그려 패널 아래·3D 그림 위에 놓인다. 고른 것의 테두리는 그리개가 두른다 (outlined, scene::OutlineRenderer). 장면을 바꾸는 일은 모두 에디터 명령으로 한다
// (transform.set, selection.set …). 그래서 끌기 한 번이 되돌리기 기록 하나가 되고, MCP와 같은 길을 지난다.
#pragma once

#include <imgui.h>

#include <array>
#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "prism/editor/lights.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/ui/scroll_input.hpp"
#include "prism/ui/view_camera.hpp"

namespace prism::ui {

using editor::Json;
using editor::NodeId;

class Viewport {
public:
  Viewport(editor::Editor& editor, ViewCamera& camera);
  ~Viewport();
  Viewport(const Viewport&) = delete;
  Viewport& operator=(const Viewport&) = delete;

  // 에디터 좌표 (0,0,0)의 월드 자리 (도시 기준점). 셀 번호와 월드 좌표 표시에 쓴다.
  DVec3 world_origin{0, 0, 0};

  // ImGui::NewFrame() 뒤, EditorUi::draw() 다음에 부른다. view는 3D 뷰 자리, hovered는 마우스가 패널 밖 뷰 위에 있는지.
  // display는 그림 전체 크기(논리 픽셀).
  void update(ViewRect view, bool hovered, float display_w, float display_h);
  // 바깥 HTML 에디터가 3D 뷰 도구 줄·플레이 막대·좌표를 그릴 때 켠다 (EditorUi::host_mode와 같이).
  // 켜면 ImGui 도구 줄과 플레이 막대, 오른쪽 아래 좌표를 그리지 않는다. 요소 편집 중에는 그 도구 창만 작게 띄운다.
  bool html_chrome = false;
  // 내보낸 게임: 고르기·손잡이·오버레이·편집 카메라 없이 플레이만 돈다 (EditorUi::game_mode와 같이)
  bool game_mode = false;
  // 휠·트랙패드 사건 (웹 캔버스와 네이티브 호스트가 부른다). 트랙패드면 다음 update에서 카메라를 움직이고,
  // 마우스 휠이거나 뷰 밖(ImGui 창 위)이면 ImGui 휠로 넘긴다.
  void scroll(const ScrollEvent& e);
  // 둘러보는 동안 마우스를 제자리에 잡아 둔 앱이 마우스 자리 대신 움직인 양(픽셀)을 넣는다
  void look_motion(double dx, double dy) {
    look_x_ += dx;
    look_y_ += dy;
  }
  // EditorUi가 단축키를 명령으로 보내기 전에 묻는다. 참이면 뷰가 그 키를 썼다(G/R/S 중 X·숫자, 날기 WASD, 책갈피 1~9).
  bool key_filter(const std::string& key);
  // 오른쪽 클릭 메뉴를 막을 때 (G/R/S 취소, 날기, 3D 커서 놓기)
  bool busy() const;
  // 오른쪽 클릭 메뉴를 열 차례 (EditorUi::context_request)
  bool context_request();

  // 그리기: 3D 뷰에 맞춘 카메라, 보기 방식(0 빛, 1 빛 없이, 2 선, 3 법선), 도시를 그릴지, 노드를 그릴지
  Camera render_camera() const { return camera_.camera(world_origin, view_, display_w_, display_h_); }
  int render_mode() const;
  // 게임이 화면을 나눴을 때 (플레이 중이고 멈추지 않았을 때만 2~4). i번째 화면의 자리(논리 픽셀)와 카메라
  int split_views() const;
  ViewRect split_rect(int i) const;
  Camera split_camera(int i) const;
  // LOD 보기 (427): 도시 칸·합친 메시·메시 노드를 LOD 단계 색으로
  bool lod_view() const;
  // 컬링 (429): 얼린 컬링 카메라. 있으면 컬링은 그 자리에서 한 것을 쓴다 (카메라를 옮겨 뺀 것을 본다)
  const std::optional<Camera>& cull_frozen() const { return cull_frozen_; }
  void set_cull_frozen(bool on) { cull_frozen_ = on ? std::optional<Camera>(render_camera()) : std::nullopt; }
  bool city_visible() const { return isolated_.empty(); }
  // 선택만 보기와 숨김(눈, 레이어)을 따진다
  bool node_visible(NodeId id) const;
  bool node_hidden(NodeId id) const { return (flags_of(id) & 1) != 0; }  // 숨긴 것 (셀·고립은 보지 않는다)
  // 그룹 안으로 들어가 고르기 (더블클릭). 0이면 맨 위에서 고른다.
  NodeId entered_group() const { return entered_; }
  void enter_group(NodeId id) { entered_ = id; }
  NodeId hovered() const { return hovered_; }
  // 선택 테두리 (그리개가 화면에 보이는 모양대로 두른다): 두를 노드와 갈래 (1 가리킴, 2 고름, 3 마지막에 고름).
  // 고른 노드의 자식까지 저마다 하나씩, id 차례로. 테두리를 그리지 않을 때(게임 중 등)는 비어 있다.
  struct Outlined {
    NodeId id = 0;
    int kind = 0;
  };
  bool overlays_on() const;
  void outlined(std::vector<Outlined>& out) const;
  // 고른 것·가리킨 것·숨김·고립이 바뀌면 바뀌는 값
  uint64_t outline_key() const;
  static std::array<ImU32, 3> outline_colors();
  ViewRect view() const { return view_; }
  ViewCamera& camera() { return camera_; }

  // 화면 저장: 앱이 채운다. 주어진 크기로 지금 카메라 그림을 그려 PNG로 남기고 경로(웹은 내려받은 이름)를 돌려준다.
  // samples: 같은 카메라로 그려 쌓을 프레임 수 (경로 추적 표본·TAA·픽셀 GI가 모인다)
  std::function<bool(int width, int height, int samples, const std::string& path, std::string* error)> screenshot;

  // 시험용: 지금 하는 일
  enum class Tool { Select, Measure, PivotPick };
  enum class GizmoMode { Move, Rotate, Scale };
  enum class Modal { None, Grab, Rotate, Scale };
  Tool tool() const { return tool_; }
  GizmoMode gizmo_mode() const { return gizmo_mode_; }
  Modal modal() const { return modal_; }
  void set_gizmo_mode(GizmoMode m) { gizmo_mode_ = m; }
  void start_modal(Modal m);  // G/R/S
  // 거리 재기 결과 (두 점이 있으면)
  std::optional<double> measured() const;

  // 책갈피 (1~9)
  void save_bookmark(int slot);
  bool go_bookmark(int slot);

  // 비행 기록 (430, viewport_fly.cpp): 책갈피·점·한 바퀴 길을 따라 카메라를 정한 시간 동안 움직이며 프레임마다
  // 프레임 시간과 GPU 메모리를 남긴다. 명령 perf.flythrough.start·stop·result. 도는 동안 카메라 조작은 멈추고 Esc로 멈춘다.
  std::string start_flythrough(const Json& args);  // 못 하면 이유
  void stop_flythrough(bool finished);
  bool flying() const { return fly_.active; }
  double fly_progress() const { return fly_.seconds > 0 ? std::min(1.0, fly_.elapsed / fly_.seconds) : 0.0; }
  const Json& fly_result() const { return fly_result_; }

  // 플레이 (C3d 410·411·412, viewport_play.cpp): 아래 가운데 플레이 막대(시작·멈춤·한 프레임·끝), 걷기·날기 때는
  // 1인칭 카메라로 WASD·스페이스·Shift·E/Q와 끌기로 둘러보기. Esc로 끝내면 설정 play_keep(ask·all·none)에 따라
  // 바뀐 값을 남길지 묻는 창을 띄우거나 바로 끝낸다. 끝나면 시작 전 카메라로 돌아간다.
  void request_play_stop();
  bool play_stop_asking() const { return play_ui_.asking; }
  // 묻는 창의 단추와 같다: keep "all"·"ids"(창에서 고른 것)·"none". "continue"면 창만 닫고 계속한다.
  void finish_play_stop(const std::string& keep);
  void set_play_pick(NodeId id, bool keep);

  // 마우스 아래 표면 점 (고른 것은 건너뛸 수 있다). 없으면 땅(y=0 또는 ground_height).
  struct SurfacePoint {
    DVec3 point;
    DVec3 normal{0, 1, 0};
    NodeId id = 0;
  };
  SurfacePoint surface_at(float sx, float sy, const std::set<NodeId>& skip) const;

  // 요소 편집 (Tab): 고른 메시 노드의 점·선·면을 골라 끌거나 G·X/Y/Z·숫자로 옮긴다. 바꾸기는 mesh.edit.move 명령으로 한다.
  enum class ElemMode { Off, Vertex, Edge, Face };
  ElemMode elem_mode() const { return elem_mode_; }
  NodeId elem_node() const { return elem_node_; }
  const std::set<uint32_t>& elem_selection() const { return elem_sel_; }
  // 켜기·바꾸기 (Off면 끈다). 메시 노드가 아니면 오류 글
  std::string set_elem_mode(ElemMode mode);
  bool elem_grabbing() const { return elem_grab_; }

  // 도시 편집 도구 (viewport_city.cpp): 도로 긋기, 구역 칠하기, 블록을 필지로 나누기, 건물 고르기·옮기기, 도로에 붙이기.
  // 도시를 바꾸는 일은 모두 city.* 명령으로 한다 (되돌리기 하나씩, MCP와 같은 길). 도구 설정은 에디터 설정에 남는다:
  // city_road_profile, city_paint_use, city_paint_radius, city_parcel_width, city_snap_mode,
  // 지형(C3b): terrain_mode(raise·lower·flatten·smooth·path), terrain_radius, terrain_strength, terrain_width, terrain_cut, terrain_fill
  enum class CityTool { Off, Road, Paint, Parcels, Building, Snap, Terrain, RoadEdit };
  CityTool city_tool() const { return city_tool_; }
  void set_city_tool(CityTool tool);
  static const char* city_tool_name(CityTool tool);
  static CityTool city_tool_from(std::string_view name);
  const std::vector<DVec3>& city_draft() const { return city_pts_; }  // 긋는 중인 도로 점
  const std::string& city_building() const { return city_pick_; }     // 고른 건물
  const std::string& city_road() const { return city_road_pick_; }    // 도로 고치기에서 고른 도로
  int city_road_point() const { return city_road_point_; }            // 고른 도로 점 (-1 없음)
  std::optional<DVec3> city_snap_marker() const { return city_snap_; }

  struct Cmd;  // 명령 손잡이 (cpp 안)

  // 고른 광원 하나의 손잡이 화면 자리 (1 범위, 2 원뿔, 3 방향). 그 광원에 없는 손잡이면 없음
  std::optional<ImVec2> light_handle_screen(int handle) const;
  // 충돌체 손잡이 (1..6 상자 면, 7 구 반지름)의 화면 자리; 없으면 비어 있다
  std::optional<ImVec2> collider_handle_screen(int handle) const;
  // 고른 소리 하나의 거리 손잡이 (1 가까운 거리, 2 먼 거리)의 화면 자리; 없으면 비어 있다
  std::optional<ImVec2> sound_handle_screen(int handle) const;
  std::optional<ImVec2> curve_point_screen(int index) const;  // 고른 곡선의 점이 화면 어디에 있나
  // 차로 노드·연결 가운데의 화면 자리 (차로 고치기, viewport_nav.cpp); 없으면 비어 있다
  std::optional<ImVec2> lane_node_screen(int node) const;
  std::optional<ImVec2> lane_edge_screen(int edge) const;

private:
  void look_through_camera_node();
  std::string game_scene_;  // game_mode: 카메라를 맞춘 씬
  struct Start {
    NodeId id = 0;
    xf::Affine world;   // 처음 월드 변형
    xf::Affine parent;  // 부모 월드 변형
    xf::Trs trs;        // 처음 지역 값
  };
  enum class Drag { None, Pending, Orbit, Pan, Zoom, Look, Pan2, Marquee, Gizmo, Surface, Light, Collider, Bone, Sound, Lane, Curve };
  enum Handle { kNone = 0, kAxisX, kAxisY, kAxisZ, kPlaneX, kPlaneY, kPlaneZ, kCenter, kViewRing };

  void register_commands();
  bool accept(const editor::Node& node) const;
  NodeId pick_at(float sx, float sy, editor::Hit* hit = nullptr) const;
  NodeId selectable(NodeId leaf) const;  // 그룹 고르기면 들어간 그룹 바로 아래 노드
  // 노드 편집 상태 (조상·레이어까지): 씬이 바뀔 때만 다시 잰다
  uint8_t flags_of(NodeId id) const;  // 1 숨김, 2 잠금, 4 클릭 안 됨
  bool selection_locked() const;
  void click_select(NodeId id, bool add, bool toggle);
  void marquee_select(ImVec2 a, ImVec2 b, bool add, bool remove);
  std::vector<NodeId> moving_roots() const;
  void begin_edit(const std::string& label);
  void end_edit(bool cancel);
  void apply_affine(const std::function<xf::Affine(const Start&)>& next);
  bool snapping() const;
  DVec3 pivot_point() const;  // 기즈모 가운데
  xf::M3 gizmo_axes() const;  // 열 = 축 (월드 또는 고른 것의 축)
  double gizmo_world_size() const;
  int gizmo_hit(ImVec2 mouse) const;
  void gizmo_begin(int handle, ImVec2 mouse);
  void gizmo_drag(ImVec2 mouse);
  void surface_begin(ImVec2 mouse);
  void surface_drag(ImVec2 mouse);
  void modal_update(ImVec2 mouse);
  void modal_finish(bool cancel);
  std::optional<DVec3> snap_point_near(ImVec2 mouse, const std::set<NodeId>& skip, ImVec2* screen = nullptr) const;
  void camera_input(bool hovered);
  void zoom_at_mouse(double steps);
  void look_by(double dx_px, double dy_px);  // 눈은 제자리에 두고 시점만 돌린다
  void handle_mouse(bool hovered);
  void draw_overlays();
  void draw_toolbar();
  void draw_elem_window();  // html_chrome일 때: 요소 편집 중에만 그 도구 창
  void draw_goto_popup();
  void draw_line(ImDrawList* dl, DVec3 a, DVec3 b, ImU32 color, float thickness) const;
  bool to_screen(DVec3 p, ImVec2* out) const;
  std::set<NodeId> selected_subtrees() const;
  xf::Box selection_bounds() const;

  // 요소 편집 (viewport_elements.cpp)
  struct ElemCache {
    std::string key;              // mesh 컴포넌트 글 (바뀌면 다시 읽는다)
    editor::MeshTopology topo;    // 메시 좌표
    std::vector<DVec3> world;     // 점의 월드 자리
    xf::Affine to_world;
  };
  bool elem_sync();                   // 노드 메시가 바뀌었으면 다시 읽는다. 노드가 없으면 끈다
  int elem_hit(ImVec2 m) const;       // 마우스 아래 요소 번호 (-1 없음)
  DVec3 elem_center() const;          // 고른 요소 가운데 (월드)
  DVec3 elem_offset(ImVec2 m) const;  // 끌기·G 중 옮긴 거리 (월드)
  void elem_mouse(bool hovered);
  bool elem_key(const std::string& key);
  void elem_apply(DVec3 offset);
  void elem_draw(ImDrawList* dl);
  void elem_toolbar();
  void elem_finish_grab(bool cancel);
  // 광원 표시와 손잡이 (viewport_lights.cpp)
  enum { kLightRange = 1, kLightCone = 2, kLightAim = 3 };
  struct LightFrame {
    NodeId id = 0;
    editor::LightSettings s;
    DVec3 pos, forward, right;  // 에디터 좌표
  };
  std::optional<LightFrame> light_frame(NodeId id) const;
  std::optional<LightFrame> light_selected() const;
  DVec3 light_handle_point(const LightFrame& f, int handle) const;
  bool light_has_handle(const LightFrame& f, int handle) const;
  int light_hit(ImVec2 m) const;
  void light_begin(int handle, ImVec2 m);
  void light_drag(ImVec2 m);
  void light_end(bool cancel);
  void light_draw(ImDrawList* dl);
  // 구역 표시 (viewport_volumes.cpp, C4b 221·C4c 186)
  void volume_draw(ImDrawList* dl);
  void draw_box_lines(ImDrawList* dl, const xf::Affine& world, DVec3 half, ImU32 color, float thickness) const;
  NodeId light_drag_node_ = 0;
  int light_handle_ = 0, light_hover_ = 0;
  // 충돌체 선과 손잡이 (viewport_physics.cpp, C5-1 315·317): 1..6 상자 면(축·쪽), 7 구 반지름
  bool collider_handles_on() const;
  int collider_hit(ImVec2 m) const;
  void collider_begin(int handle);
  void collider_drag(ImVec2 m);
  void collider_end(bool cancel);
  void collider_draw(ImDrawList* dl);
  void joint_draw(ImDrawList* dl);    // 관절·바퀴·래그돌 (viewport_joints.cpp)
  std::vector<std::pair<DVec3, DVec3>> ragdoll_lines_;
  uint64_t ragdoll_rev_ = ~0ull;
  NodeId ragdoll_node_ = 0;
  // 소리 범위 (viewport_audio.cpp)
  bool sound_handles_on() const;
  NodeId sound_selected() const;
  int sound_hit(ImVec2 m) const;
  void sound_begin(int handle);
  void sound_drag(ImVec2 m);
  void sound_end(bool cancel);
  void sound_draw(ImDrawList* dl);
  // 곡선 점 끌기 (viewport_curve.cpp): 고른 곡선 노드의 점을 수평으로, Shift면 위아래로 (curve.point)
  NodeId curve_selected() const;
  std::vector<DVec3> curve_control_points(NodeId id) const;  // 월드 자리
  int curve_hit(ImVec2 m) const;                             // 점 번호, 없으면 -1
  void curve_begin(int index);
  void curve_drag(ImVec2 m, bool vertical);
  void curve_end(bool cancel);
  void curve_draw(ImDrawList* dl);
  NodeId curve_node_ = 0;
  int curve_point_ = -1, curve_hover_ = -1;
  NodeId sound_node_ = 0;
  bool lane_edit_on() const;
  void lane_hit(ImVec2 m);
  void lane_begin(ImVec2 m);
  void lane_end(ImVec2 m, bool cancel);
  void nav_draw(ImDrawList* dl);
  int lane_node_hover_ = -1, lane_edge_hover_ = -1, lane_from_node_ = -1, lane_from_edge_ = -1;
  ImVec2 lane_press_{0, 0};
  int sound_handle_ = 0, sound_hover_ = 0;
  NodeId collider_node_ = 0;
  int collider_handle_ = 0, collider_hover_ = 0;
  DVec3 collider_center0_, collider_size0_;
  double collider_radius0_ = 0.5;
  std::string collider_shape0_;
  // 뼈대 (viewport_anim.cpp)
  NodeId bone_root() const;
  bool bone_ik_on(NodeId root) const;
  NodeId bone_hit(ImVec2 m) const;
  void bone_begin(NodeId id);
  void bone_drag(ImVec2 m);
  void bone_end(bool cancel);
  void bone_draw(ImDrawList* dl);
  NodeId bone_node_ = 0, bone_root_ = 0, bone_hover_ = 0;
  DVec3 bone_plane_{0, 0, 0};
  // 도시 편집 (viewport_city.cpp)
  void city_mouse(bool hovered);
  bool city_key(const std::string& key);
  void city_draw(ImDrawList* dl);
  void city_toolbar();
  void city_finish_road();
  void city_finish_path();  // 지형 길 모드: 찍은 점으로 terrain.path
  bool city_run(const char* command, Json args);
  bool city_hit(ImVec2 m) const;   // 마우스 아래에 도시(땅·건물)가 있는가
  xf::Box city_bounds() const;     // 도시 전체 상자 (없으면 빈 상자)
  // 끄는 동안의 미리보기: 명령을 기록 없이 화면에만 (같은 인자면 다시 하지 않는다)
  void city_show(const char* command, Json args);
  void city_hide();
  // 누르고 있는 붓 한 획: 시작, 프레임마다, 끝(확정 또는 취소)
  void city_stroke_begin(const std::string& mode);
  void city_stroke_step(double dt);
  void city_stroke_end(bool cancel);
  Json city_stroke_args() const;
  Json city_draft_json(bool to_mouse) const;
  Json city_path_args(Json pts) const;
  bool city_cancel();  // 붓이나 점 끌기를 그만두고 처음으로. 하던 것이 없으면 거짓
  std::optional<DVec3> city_ground(ImVec2 m) const;  // 마우스 아래 땅 점 (도시 좌표 = 에디터 좌표)
  std::optional<DVec3> city_snap_at(DVec3 p, std::string_view mode, double radius) const;
  CityTool city_tool_ = CityTool::Off;
  std::vector<DVec3> city_pts_;     // 도로 점 / 칠하기 자국
  std::optional<DVec3> city_hover_;  // 마우스 아래 땅 (붙인 뒤)
  std::optional<DVec3> city_snap_;   // 붙인 자리 표시
  std::string city_pick_, city_hover_building_;
  bool city_painting_ = false;
  std::vector<double> city_times_;      // 점마다 머문 시간(초) (올리기·내리기·평평하게·부드럽게)
  std::string city_stroke_command_;     // 획이 부를 명령과 점을 뺀 인자 (획 중에 설정이 바뀌어도 그대로)
  Json city_stroke_base_;
  double city_stroke_radius_ = 1;
  float city_stroke_mx_ = 0, city_stroke_my_ = 0;  // 앞 프레임의 마우스
  bool city_stroke_group_ = false;      // 칠해 놓기: 조금씩 놓은 것을 되돌리기 하나로 묶는 중
  std::string city_show_command_;       // 지금 미리 보는 명령
  Json city_show_args_;
  bool city_moving_ = false;         // 고른 건물을 끄는 중
  DVec3 city_move0_, city_move_at_;  // 끌기 처음 땅 점, 지금 건물 가운데
  // 도로 고치기: 고른 도로와 점, 마우스 아래 도로와 점, 점 끌기
  std::string city_road_pick_, city_road_hover_;
  int city_road_point_ = -1, city_road_hover_point_ = -1;
  bool city_road_dragging_ = false;
  DVec3 city_road_drag_at_;
  struct RoadPointHit {
    std::string road;
    int index = -1;
    DVec3 at;
  };
  std::optional<RoadPointHit> city_road_point_at(DVec3 p, double radius) const;  // 가까운 도로 점
  std::vector<DVec3> city_road_points(const std::string& road) const;             // 그 도로의 점 (땅 높이)
  ElemMode elem_mode_ = ElemMode::Off;
  NodeId elem_node_ = 0;
  std::set<uint32_t> elem_sel_;
  std::vector<std::string> shots_;  // view.screenshot이 남긴 그림 (view.screenshot.get이 이것만 읽는다)
  std::unique_ptr<ElemCache> elem_;
  int elem_hover_ = -1;
  bool elem_grab_ = false;           // G 또는 끌기로 옮기는 중
  bool elem_dragging_ = false;       // 마우스 끌기 (놓으면 확정)
  ImVec2 elem_mouse0_{0, 0};
  DVec3 elem_plane_p_, elem_plane_n_;  // 끌기 평면
  int elem_axis_ = -1;
  std::string elem_typed_;
  float elem_move_[3] = {0, 0, 0};    // 도구 막대의 숫자 옮기기

  editor::Editor& ed_;
  ViewCamera& camera_;
  ViewRect view_;
  float display_w_ = 1, display_h_ = 1;
  bool hovered_view_ = false;
  // 트랙패드: 다음 프레임까지 모은 손가락 움직임 (픽셀)과 당기기 (휠 눈금)
  struct PadMotion {
    double look_x = 0, look_y = 0, pan_x = 0, pan_y = 0, zoom = 0;
  };
  PadMotion pad_;
  double look_x_ = 0, look_y_ = 0;  // 잡아 둔 마우스가 움직인 양 (다음 프레임까지)
  ScrollClassifier scroll_kind_;

  NodeId hovered_ = 0;
  mutable editor::PickBoxes pick_boxes_;  // 마우스 아래 노드를 찾을 때 (노드마다 월드 상자)
  // selection_bounds의 앞 값 (씬 주소·판, 메시 창고 판, 고른 것이 같을 때만 쓴다)
  mutable std::array<uint64_t, 3> bounds_key_{~0ull, ~0ull, ~0ull};
  mutable std::vector<NodeId> bounds_ids_;
  mutable xf::Box bounds_;
  NodeId hover_shown() const;  // 테두리를 둘러 보일 가리킨 노드 (고른 것이거나 끄는 중이면 0)
  uint32_t menu_seq_ = 0;  // 오른쪽 클릭 메뉴를 연 횟수
  Tool tool_ = Tool::Select;
  GizmoMode gizmo_mode_ = GizmoMode::Move;
  Drag drag_ = Drag::None;
  ImVec2 press_{0, 0};
  NodeId press_node_ = 0;
  bool press_shift_ = false, press_ctrl_ = false, press_double_ = false;
  int gizmo_hover_ = kNone, gizmo_active_ = kNone;

  // 끌기·G/R/S 공통
  std::vector<Start> starts_;
  DVec3 drag_pivot_;
  xf::M3 drag_axes_;
  DVec3 drag_origin_;  // 축 끌기: 처음 축 위 거리(x), 평면 끌기: 처음 맞은 점
  double drag_s0_ = 0;
  double drag_angle_ = 0;
  double drag_scale_ = 1;
  bool editing_ = false;
  bool changed_ = false;
  std::optional<DVec3> snapped_marker_;
  // 표면 끌기
  DVec3 surface_p0_;
  double surface_bottom0_ = 0;

  // G/R/S
  Modal modal_ = Modal::None;
  ImVec2 modal_mouse0_{0, 0};
  int modal_axis_ = -1;       // -1 없음, 0~2
  bool modal_local_ = false;  // 같은 축을 두 번 누르면 고른 것의 축
  std::string modal_typed_;
  std::string modal_text_;

  // 날기
  bool rmb_used_ = false;
  bool look_active_ = false;

  // 거리 재기
  std::vector<DVec3> measure_;
  // 선택만 보기
  std::set<NodeId> isolated_;
  // 그룹 안으로 들어간 곳 (더블클릭)
  NodeId entered_ = 0;
  // 편집 상태 캐시
  mutable std::map<NodeId, uint8_t> flag_cache_;
  mutable uint64_t flag_rev_ = ~0ull;
  mutable const void* flag_scene_ = nullptr;
  // 책갈피
  std::map<int, ViewCamera> bookmarks_;
  // 이동 창
  bool goto_open_ = false;
  char goto_text_[128] = {};
  int goto_kind_ = 0;  // 0 월드 좌표, 1 셀

  std::vector<std::unique_ptr<Cmd>> commands_;
  // 화면 저장 창
  bool shot_open_ = false;
  uint64_t origin_moves_seen_ = 0;  // 월드 원점을 옮긴 횟수 (알린 것까지)
  bool precision_warned_ = false;
  int shot_w_ = 1920, shot_h_ = 1080;
  void draw_shot_popup();

  std::optional<Camera> cull_frozen_;
  void draw_cull_frustum(ImDrawList* dl) const;

  // 플레이 화면
  struct PlayUi {
    bool was_active = false;
    ViewCamera saved;
    bool asking = false;
    std::vector<editor::PlayChange> changes;
    std::map<NodeId, bool> pick;
  } play_ui_;
  void play_frame(bool hovered);
  void draw_play_bar();
  void draw_play_stop_window();

  // 비행 기록
  struct FlyKey {
    DVec3 target;
    double yaw = 0, pitch = 0, distance = 0;
  };
  struct Fly {
    bool active = false;
    std::vector<FlyKey> keys;
    double seconds = 20, elapsed = 0;
    bool restore = true;
    std::string path;
    ViewCamera saved;
    std::vector<std::array<double, 5>> samples;  // 시각, ms, MB, 목표 x, z
    int skip = 0;                                // 처음 몇 프레임은 재지 않는다 (카메라를 옮긴 프레임)
  } fly_;
  Json fly_result_ = Json(nullptr);
  void fly_step(double dt);
  FlyKey fly_key_at(double u) const;
};

}  // namespace prism::ui
