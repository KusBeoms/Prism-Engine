// 에디터 코어: 사람(에디터 화면)과 에이전트(MCP)가 같은 명령으로 씬을 고친다.
//
// Kernel::call의 라우터로 끼워져서, 모든 명령 호출이 여기를 지난다.
//  - 인자를 명령의 JSON Schema로 검사한다(오류 이유가 사람과 MCP에 똑같이 간다).
//  - 상태를 바꾼 명령은 실행 취소 기록 하나가 된다. 씬 변경은 노드 단위로, 씬 밖 상태는
//    스키마의 "x-undo": {"read","write"}로 되돌린다. 묶음(끌기 한 번, AI 요청 한 번)은 기록 하나다.
//  - MCP에서 온 호출은 켜짐·읽기 전용·사람 확인 규칙을 따른다.
//  - 되돌리기 어려운 명령("x-irreversible")은 confirm: true 없이는 돌지 않는다.
//
// 명령 스키마에서 읽는 표시:
//   title           팔레트·메뉴·툴팁에 보이는 짧은 이름
//   x-readonly      상태를 바꾸지 않는다 (MCP 읽기 전용 모드에서도 돈다)
//   x-undo          {"read": 명령, "write": 명령} 씬 밖 상태 되돌리기
//   x-history       false면 기록에 남기지 않는다 (선택, 창 상태 같은 것)
//   x-merge         true면 같은 칸을 이어서 바꾼 것을 기록 한 줄로 묶는다 (막대를 여러 번 움직인 설정. x-undo와 같이 쓴다)
//   x-context       ["node"] 노드에 대고, ["scene"] 빈 곳에 대고 오른쪽 클릭하면 보인다
//   x-when          노드 메뉴에 보일 조건: {"has": [컴포넌트들 중 하나], "in": "self"(고른 노드, 기본)·"up"(그 노드나 부모들)·
//                   "down"(그 노드와 아래), "min": 맞는 노드 수(기본 1), "children": true(자식이 있는 노드), "merged": true(합친 메시)}
//   x-irreversible  "이유" — 돌리기 전에 알리고 confirm: true를 받는다
//   x-human-only    true면 MCP에서 부를 수 없다 (MCP 설정, 승인 같은 것)
//   x-group         팔레트·도움말의 묶음 이름
//   x-preview       true면 Editor::preview로 끄는 동안 미리 볼 수 있다 (도시 원본을 고치는 붓·도로 명령)
//   x-result        결과의 JSON Schema (문서와 TS 결과 타입이 된다, tools/gen-api.mjs)
#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "prism/editor/audio.hpp"
#include "prism/editor/audio_space.hpp"
#include "prism/editor/particles.hpp"
#include "prism/editor/water.hpp"
#include "prism/editor/fx.hpp"
#include "prism/editor/nav.hpp"
#include "prism/editor/game_input.hpp"
#include "prism/editor/game_save.hpp"
#include "prism/editor/play.hpp"
#include "prism/editor/scene.hpp"
#include "prism/gfx/environment.hpp"
#include "prism/gfx/render_settings.hpp"
#include "prism/math.hpp"
#include "prism/editor/schema.hpp"
#include "prism/editor/shader_live.hpp"
#include "prism/editor/soft.hpp"
#include "prism/editor/world.hpp"
#include "prism/kernel/kernel.hpp"

namespace prism::city {
class CityModel;
}

namespace prism::editor {

struct CommandMeta {
  std::string name;
  std::string title;
  std::string description;
  std::string plugin;
  std::string group;
  Json schema;
  bool readonly = false;
  bool history = true;
  bool merge = false;
  bool human_only = false;
  std::string irreversible;  // 비어 있으면 아님
  std::string undo_read, undo_write;
  std::vector<std::string> context;
};

struct SceneDelta {
  std::string scene;
  std::map<NodeId, Json> before, after;  // null이면 그때 없었음
  bool roots = false;
  std::vector<NodeId> roots_before, roots_after;
  Json whole_before, whole_after;  // 씬 자체를 만들거나 지웠을 때 (null이면 없었음)
  bool whole = false;
};

struct StateDelta {
  std::string write;  // 되돌릴 때 부를 명령
  Json before, after;
};

struct HistoryEntry {
  uint64_t seq = 0;
  std::string label;
  std::string command;
  std::string origin;  // "editor", "mcp", "script", "api"
  double time = 0;     // 초 (Editor::now 기준)
  std::vector<SceneDelta> scenes;
  std::vector<StateDelta> states;
  std::vector<NodeId> nodes;  // 바뀐 노드 (활성 씬 기준)
  std::string merge_key;      // 이 기록이 바꾼 설정 (명령과 칸 이름). 비면 앞 기록과 묶지 않는다
  size_t merge_calls = 0;
  bool empty() const;
};

struct LogEntry {
  uint64_t seq = 0;
  double time = 0;
  std::string level;  // "info", "warn", "error"
  std::string message;
  std::string source;  // 명령 이름이나 플러그인
  NodeId node = 0;     // 누르면 갈 오브젝트
  std::string scene;
};

struct ComponentType {
  std::string name;
  std::string title;
  std::string description;
  Json schema;  // type: object, properties에 default
  std::string plugin;
};

struct PendingCall {
  uint64_t id = 0;
  std::string command;
  std::string args;
  double time = 0;
};

struct GameAnim;

// 플레이 중 길을 따라 걷는 노드 하나 (보기용)
struct AgentInfo {
  NodeId id = 0;
  const char* state = "";
  DVec3 feet, goal;
  NodeId target = 0;
  double speed = 0;
  std::vector<DVec3> path;  // 남은 길
};
struct GameNav;
namespace phys { struct World; }
struct GameAgent;

class Editor {
public:
  explicit Editor(Kernel& kernel);
  ~Editor();
  Editor(const Editor&) = delete;
  Editor& operator=(const Editor&) = delete;

  Kernel& kernel() { return kernel_; }

  // 모든 명령 호출의 입구 (Kernel::call도 여기로 온다)
  CommandResult call(std::string_view name, std::string_view args_json, std::string_view origin = "editor");
  // 편하게: 결과 JSON을 돌려주고, 실패면 null과 error
  Json run(std::string_view name, const Json& args = Json::object(), std::string_view origin = "editor",
           std::string* error = nullptr);

  // 끄는 동안의 미리보기: 명령을 돌리되 씬과 기록은 그대로 두고 도시 화면만 바꾼다 (스키마에 "x-preview": true인 명령).
  // 손을 떼면 preview_end() 뒤에 같은 인자로 run()을 부른다.
  bool preview(std::string_view name, const Json& args, std::string* error = nullptr);
  void preview_end();
  bool previewing() const { return previewing_; }  // 지금 도는 명령이 미리보기인가 (명령 안에서 본다)

  // --- 명령 정보 ---
  std::optional<CommandMeta> meta(std::string_view name) const;
  std::vector<CommandMeta> commands() const;

  // --- 씬 ---
  Scene& scene();  // 활성 씬
  Scene* scene(std::string_view name);
  const std::vector<std::string>& scene_order() const { return scene_order_; }
  const std::string& active_scene() const { return active_; }

  const std::vector<NodeId>& selection() const { return selection_; }
  void set_selection(std::vector<NodeId> ids);  // 도시 고르기도 푼다
  // 도시를 통째로 골랐는가 (city.select). 노드와 같이 고르지 않는다
  bool city_selected();
  void select_city(bool on);

  // --- 기록 ---
  const std::vector<HistoryEntry>& history() const { return history_; }
  // 에셋 목록(asset.list)이 달라졌을 수 있을 때마다 는다: 창고에 넣기·지우기·이름과 자리 바꾸기(되돌리기 포함)와 새 폴더.
  // 노드를 옮기는 것처럼 에셋과 상관없는 편집에는 그대로다. 에셋 창이 다시 읽을 때를 안다
  uint64_t asset_revision() const;
  // 되돌리기 기록에 남지 않는 에셋 바꾸기(재질 만들기, 새 폴더, 재질 내려받기)의 수
  uint64_t asset_changes() const { return asset_changes_; }
  void touch_assets() { ++asset_changes_; }
  size_t history_pos() const { return pos_; }  // 이 앞까지가 적용된 기록
  bool undo();
  bool redo();
  bool jump(long index);  // index번 기록까지 적용된 상태로 (-1이면 처음)
  void group_begin(std::string label, std::string origin = "editor");
  void group_end();
  void group_cancel();  // 묶음이 바꾼 것을 되돌리고 기록에 남기지 않는다
  bool in_group() const { return group_depth_ > 0; }
  bool dirty() const;
  void mark_saved();

  // --- 기록 표시용 ---
  void set_label(std::string label) { pending_label_ = std::move(label); }  // 지금 도는 명령의 기록 이름

  // --- 알림·로그 ---
  void notify(std::string level, std::string message, std::string source = {}, NodeId node = 0);
  const std::deque<LogEntry>& log() const { return log_; }
  void clear_log() { log_.clear(); }

  // --- 컴포넌트 ---
  bool add_component_type(ComponentType type);
  const std::map<std::string, ComponentType, std::less<>>& component_types() const { return component_types_; }

  // --- 단축키 ---
  // 명령 → 키들 ("Ctrl+Z" 꼴. 맥에서는 Ctrl이 Cmd)
  std::map<std::string, std::vector<std::string>> keymap() const;
  std::vector<std::string> keys_for(std::string_view command) const;
  // 키 → 명령 (없으면 빈 문자열)
  std::string command_for_key(std::string_view key) const;
  static std::string normalize_key(std::string_view key);  // 잘못된 꼴이면 빈 문자열
  // 플러그인·앱 명령의 기본 키 (사용자 키맵이 덮어쓴다)
  void set_default_keys(std::string command, std::vector<std::string> keys);

  // --- 뷰포트가 채우는 도우미 ---
  // (x, z)에서 from_y 아래로 처음 닿는 땅 높이. NaN이면 없음. 기본은 y = 0 평면. 노드는 따로 잰다.
  std::function<double(double x, double z, double from_y)> ground_height;
  // 에디터 좌표 (0,0,0)의 월드 자리 (셀 번호, 셀별 저장)
  DVec3 world_origin{0, 0, 0};
  // 3D 뷰 카메라 눈 자리 (에디터 좌표). 뷰포트가 매 프레임 넣는다 (플레이를 여기서 시작)
  // 입자 방출기의 프레임 일 (자연현상 2단계, 저장 안 함): particles.burst·restart가 적고 앱이 그리기에 넘긴다.
  // 앱은 burst를 넘긴 뒤 0으로 한다
  struct ParticleRuntime {
    uint64_t restart = 0;
    uint32_t burst = 0;
  };
  std::map<NodeId, ParticleRuntime> particle_runtime;
  // 불·폭발·자국 (자연현상 9단계, 저장 안 함): fx.*·fire.* 명령이 적고 environment_tick이 진행하며 앱이 그린다
  FxRuntime fx;
  DVec3 view_eye{0, 10, 10};
  DVec3 view_right{1, 0, 0};  // 소리 좌우 (듣는 자리의 오른쪽)
  DVec3 view_forward{0, 0, -1};  // 소리 앞뒤 (머리 전달 함수가 앞·뒤·위·아래를 가른다)
  // 프로브 다시 굽기 요청 (C4c 186): probe.bake가 올리고, 그리기가 바뀐 것을 보면 다시 굽는다
  uint64_t probe_bake_request = 0;

  // --- 파일 (editor_file_commands.cpp) ---
  // 사용자 자료 폴더: 자동 저장·복구 파일을 둔다. 비면 자동 저장을 하지 않는다. 지난번 복구 파일이 있으면 알린다.
  void set_data_dir(std::string dir);
  const std::string& data_dir() const;
  // 사용자 자료 폴더의 기본 자리: PRISM_HOME, 맥 ~/Library/Application Support/Prism,
  // 윈도 %APPDATA%/Prism, 리눅스 $XDG_CONFIG_HOME/prism 또는 ~/.config/prism, 웹 /prism (IndexedDB)
  static std::string default_data_dir();
  // 그 폴더를 쓴다: settings.json을 읽고(바꾸면 거기 저장), 자동 저장·복구 파일을 둔다
  void use_data_dir(const std::string& dir);
  // 자동 저장과 복구를 쓸지 (기본 켬). 내보낸 게임은 저장할 작업이 없으므로 use_data_dir 전에 끈다
  void set_recovery(bool on);
  // 매 프레임: 자동 저장 간격(autosave_minutes)이 지났고 저장 안 된 것이 있으면 복구 파일을 쓴다. 썼으면 true.
  bool autosave_tick();
  // 온라인 재질 라이브러리(texlib.*): 끝난 내려받기를 처리한다 (에디터 화면이 매 프레임 부른다. 명령도 스스로 부른다)
  void texlib_tick();
  bool autosave_now(std::string* error = nullptr);
  // 갑자기 끝날 때를 위한 적어 두기 (prism_editor_host --journal): 열린 씬 모두와 쓰는 재질·프리팹, 2D 화면을 path에 쓴다.
  // 자동 저장·복구 파일과는 따로다. 큰 에셋은 자료실과 프로젝트를 푼 자리에 이미 있어 담지 않는다
  bool write_work(const std::string& path, std::string* error);
  // write_work가 쓴 것을 읽어 프로젝트 파일 하나로 만든다 (새로 띄운 화면 없는 호스트가 부른다)
  bool rescue_work(const std::string& path, const std::string& project, std::string* error);
  // 지난번에 저장하지 않고 끝난 작업(복구 파일)이 있는가
  bool recovery_available() const;
  // 씬의 파일 경로(없으면 빈 문자열)와, 저장한 내용과 다른지
  std::string scene_path(std::string_view scene) const;
  bool scene_dirty(std::string_view scene);
  // 3D 커서 (피벗 옮기기, 거리 재기의 기준점)
  DVec3 cursor{0, 0, 0};

  // --- MCP ---
  struct McpState {
    bool enabled = true;
    bool readonly = false;
    bool approval = false;  // 상태를 바꾸는 호출은 사람이 확인한 뒤 적용
    std::string transport = "none";  // "stdio", "web-bridge", "none"
    std::string client;              // 연결한 클라이언트 이름
    uint64_t calls = 0;
  };
  McpState& mcp() { return mcp_; }
  const std::vector<PendingCall>& pending() const { return pending_; }
  CommandResult approve(uint64_t id);
  bool reject(uint64_t id);
  // AI가 최근(seconds 안에) 바꾼 노드
  std::vector<std::pair<NodeId, double>> ai_activity(double seconds = 10.0) const;

  // --- 앱이 채우는 상태 표시 값 ---
  struct ViewStats {
    double frame_ms = 0;
    uint64_t extra_triangles = 0;  // 도시처럼 씬 노드가 아닌 것
    int cell_x = 0, cell_z = 0;
    // 3D 뷰를 그린 값 (지난 프레임). draws·vertices는 3D 뷰 패스만 (UI 제외)
    uint64_t draw_calls = 0;
    uint64_t vertices = 0;
    uint64_t visible_nodes = 0;  // 그린 씬 노드
    int width = 0, height = 0;   // 3D 뷰 크기(픽셀)
    // 그리기 경로가 채우는 값 (C2)
    int render_width = 0, render_height = 0;  // 내부(장면) 해상도
    bool pbr = false, taa = false;
    int bloom_levels = 0;
    uint64_t env_bakes = 0;  // 환경광을 구운 횟수
    double env_bake_ms = 0;
    int lights = 0;        // 이번 프레임에 셰이딩한 광원 수 (가장 가깝고 밝은 것부터)
    int lights_total = 0;  // 켜진 광원 전체 (가로등 포함)
    int shadow_cascades = 0;  // 그림자 단계 수 (0 없음)
    int shadow_draws = 0;     // 그림자 지도에 그린 수
    size_t batched_nodes = 0, batch_draws = 0;  // 자동 묶기: 묶인 메시 노드 수와 그 그리기 수
    int local_shadows = 0, local_shadow_draws = 0;  // 그림자를 드리운 점·스포트·면광 수와 그 지도에 그린 수
    bool shadow_from_light = false;  // 방향 광원 노드가 그림자를 드리움 (아니면 해)
    // 하늘·안개 (C4a 218·219)
    int sky_mode = 0;              // 실제로 그린 하늘 (0 간단, 1 물리, 2 그림)
    double atmo_ms = 0;            // 마지막 물리 하늘 LUT 만들기 시간
    uint64_t atmo_builds = 0;
    bool clouds = false, fog = false, aerial = false;
    bool clouds_volumetric = false;  // 볼륨 구름을 그렸는가 (자연현상 3단계)
    bool cloud_shadow = false;       // 구름 그림자 지도를 썼는가
    bool fog_volumetric = false;     // 볼륨 안개로 그렸는가 (자연현상 4단계)
    uint32_t precip_drops = 0;       // 그린 빗줄기·눈송이 수 (5단계)
    bool rain_cover = false;         // 비 가림 지도를 썼는가
    uint32_t rain_splashes = 0;      // 그린 튀는 물방울 수
    double lightning = 0;            // 번개 밝기 (5단계)
    uint32_t bolt_segments = 0;      // 그린 번개 줄기 토막 수
    bool night_sky = false;          // 밤하늘 패스를 그렸는가 (8단계)
    uint32_t stars_drawn = 0, planets_drawn = 0;  // 그린 별·행성 수
    double star_limit = 0;           // 보이는 가장 흐린 별 등급 (별을 안 그리면 0)
    double rainbow = 0;              // 무지개 세기
    // 반사 (자연현상 4R)
    bool reflect_ssr = false;        // 화면 반사를 했는가
    int64_t planar_mirror = -1;      // 평면 반사로 그린 거울 노드 id (없으면 -1)
    uint32_t planar_width = 0, planar_height = 0;
    std::array<double, 3> direct{0, 0, 0};  // 직사광 색 × 세기
    std::string sky_image_error;   // HDR 하늘 그림을 못 읽은 까닭
    // GPU 메모리 (424): 재질 그림, 노드 메시(모양·데칼), 도시 칸, 합친 메시 (바이트)
    uint64_t texture_count = 0, texture_bytes = 0;
    uint64_t mesh_count = 0, mesh_bytes = 0;
    uint64_t city_bytes = 0, hlod_bytes = 0;
    // 셀 올리기: 켠 뒤로 올린 도시 칸 수와 걸린 시간 합 (정점 버퍼, 레이트레이싱 BVH)
    uint64_t cells_uploaded = 0;
    double cells_upload_ms = 0;
    // 장치에 잡힌 모든 메모리 (화면 그림·그림자 지도까지)와 버퍼·텍스처 수
    uint64_t device_buffer_bytes = 0, device_texture_bytes = 0;
    uint32_t device_buffers = 0, device_textures = 0;
    uint64_t geometry_bytes() const { return mesh_bytes + city_bytes + hlod_bytes; }
    // 컬링 (429): 시험한 것(메시 노드·도시 칸·합친 메시), 시야 밖으로 뺀 것, 가려서 뺀 것, 가리개 수
    uint64_t cull_tested = 0, cull_frustum = 0, cull_occluded = 0, cull_occluders = 0;
    // 프로브 GI (C4c 186): 굽는 격자의 프로브 수, 이번 굽기에서 받은 수, 셰이더가 쓰는지, 다 구운 횟수·시간
    int probes_total = 0, probes_baked = 0;
    bool probes_active = false;
    // GPU 입자 (자연현상 2단계): 그린 방출기 수, 풀 칸 합, 버퍼 바이트, 지난 프레임에 낸 수
    int particle_emitters = 0, particle_colliding = 0, smoke_shadows = 0;
    uint64_t particle_capacity = 0, particle_bytes = 0, particle_spawned = 0;
    // 물 (자연현상 7단계): 그린 물 수, 수면 정점 수, 카메라가 바다 밑인지
    int water_bodies = 0;
    uint64_t water_vertices = 0;
    std::array<int, 4> water_lods{};  // LOD 단계마다 그린 곡선 강 토막 수
    bool underwater = false;
    bool water_ripples = false;  // 물결 격자를 풀었는지
    // 불·폭발·자국 (자연현상 9단계): 그린 자국 수, 열 아지랑이를 그렸는지
    int fx_decals = 0;
    bool heat_haze = false;
    uint64_t probe_bakes = 0;
    double probe_bake_ms = 0;
    // 레이트레이싱 (C6): 켰는지, BVH에 든 삼각형·인스턴스·메시, GPU 바이트, 위층 짓기 시간, 경로 추적 표본 수
    bool rt_active = false, path_trace = false, probes_rt = false;
    uint64_t rt_triangles = 0, rt_instances = 0, rt_meshes = 0, rt_bytes = 0;
    double rt_build_ms = 0;
    bool rt_hardware = false, rt_hardware_supported = false;  // 하드웨어 광선 질의를 쓰는 중, 장치가 받음
    uint64_t path_samples = 0;
    bool pixel_gi = false;  // 픽셀 GI (C6b)
    uint64_t gi_width = 0, gi_height = 0;
  };
  ViewStats& view() { return view_; }
  const ViewStats& view() const { return view_; }
  Json status() const;
  // 프레임 시간을 남긴다 (최근 kFrameHistory개). view().frame_ms도 바꾼다.
  static constexpr size_t kFrameHistory = 240;
  void record_frame(double ms);
  const std::deque<double>& frames() const { return frames_; }
  // 프레임 하나를 준비하는 데 쓴 CPU 시간 (명령 적기까지, GPU 기다림 빼고)
  void record_cpu(double ms);
  // 지난 0.5초의 평균. 막 켰거나 제한을 바꾼 직후에는 모두 0 (아직 못 잼)
  struct FrameRate {
    double fps = 0, frame_ms = 0, cpu_ms = 0;
  };
  const FrameRate& frame_rate() const { return rate_; }
  // 최대 FPS 재기 (perf.uncap): 켜 둔 동안 앱은 화면 주사율을 기다리지 않고 이어 그린다. 이번 실행에만 남는다.
  // 앱이 그렇게 그릴 수 있을 때만 can_uncap을 켠다. 아니면 켜기를 거절한다.
  bool can_uncap = false;
  bool uncapped() const { return uncapped_; }
  bool set_uncapped(bool on);
  // 프레임 예산(ms, 설정 frame_budget_ms)
  double frame_budget_ms() const;

  // --- 그리기 (editor_render_commands.cpp) ---
  // 지금 씬의 그리기 설정 (씬에 없는 값은 기본값)
  gfx::RenderSettings render_settings() const;
  // 설정 render_profile의 품질 단계
  gfx::QualityProfile render_quality() const;
  // 패스 하나의 GPU 시간 (부드럽게 한 값, ms). 이름의 '/' 앞이 플러그인.
  struct GpuPass {
    std::string name;
    double ms = 0;
  };
  // 앱이 매 프레임 장치에서 읽은 GPU 시간을 넣는다. supported가 거짓이면 장치가 못 잰다.
  void record_gpu(const std::vector<GpuPass>& passes, bool supported);
  const std::vector<GpuPass>& gpu_passes() const { return gpu_passes_; }
  bool gpu_timing() const { return gpu_timing_; }

  // --- 환경: 시간대·날씨·바람 (editor_environment_commands.cpp, 명령 time.*·weather.*·wind.*·environment.*) ---
  // 씬에 저장한 설정 (씬에 없는 값은 기본값)
  gfx::EnvironmentSettings environment_settings() const;
  // 지금 상태: 흐르는 장면 시각과 날씨(바꾸는 중이면 섞는 중, 쌓인 젖음·눈). 씬 설정이 바뀌었으면 먼저 맞춘다.
  struct EnvironmentRuntime {
    gfx::TimeOfDay now;
    gfx::WeatherSim weather;
    double seconds = 0;  // 흐른 실제 시간 (바람 돌풍 잡음의 시각)
    gfx::LightningFlash strike;  // weather.strike로 친 번개 (started가 음수면 없음)
  };
  const EnvironmentRuntime& environment();
  // 앱이 매 프레임 부른다: 시간이 흐르면(running) 장면 시각을 넘기고, 날씨 바뀜과 쌓이는 값을 dt만큼 진행한다
  void environment_tick(double dt);
  // 번개 한 번을 지금 친다: 화면 번쩍임·줄기와 거리만큼 늦은 천둥 (weather.strike, 씬에 남지 않는다)
  void strike_lightning(double azimuth, double elevation, double distance);
  // 불 번짐을 dt초 걷고 끝난 폭발·자국을 버린다 (environment_tick이 부른다, editor_fx_commands.cpp)
  void fx_tick(double dt);
  // 눈 위 자국 (fx_tick이 부른다)
  void snow_tick(double dt);
  void ripple_tick(double dt);
  // 메시·건물 겉면의 불 (fx_tick이 부른다)
  void fx_surface_tick(double dt, const std::vector<FireArea>& areas);
  // 점 p(에디터 좌표)의 날씨: 전체 날씨 위에 날씨 구역(weather_zone 컴포넌트)을 섞는다
  gfx::WeatherState weather_at(DVec3 p);
  // 그리기가 쓰는 값: 그리기 설정에 시간대(해 자리·가로등)와 view_eye의 날씨(구름·안개·해 세기)를 덮는다
  gfx::RenderSettings look_settings();
  // 바다를 FFT 스펙트럼으로 그리는가 (설정과 품질 단계를 합친 값). 수면 높이도 같은 바다를 쓴다
  bool ocean_fft() const;
  // weather.preset·weather.set이 다음 날씨 바뀜에 쓸 시간(초). 명령 구현만 쓴다
  double environment_transition_seconds = 0;

  // --- 도시 (editor_city_commands.cpp) ---
  // 씬의 도시 원본에서 만든 모델. 씬에 도시가 없으면 빈 모델 (model.empty()).
  // 원본이 바뀌었을 때만 다시 만든다. scene이 비면 지금 씬.
  city::CityModel& city_model(std::string_view scene = {});
  static const Json& city_sample();
  // 평평한 빈 땅 (한 변 size m). 도시 없는 씬에 도로·지형을 처음 만들 때 여기서 시작한다
  static Json city_blank(double size = 400);

  // --- 월드 셀 (world.hpp): 셀마다 올라와 있는지·LOD·통계, 원점. 앱이 매 프레임 world().update를 부른다 ---
  World& world() { return world_; }
  const World& world() const { return world_; }

  // --- 예산 (424·425): 설정 memory_budget_textures_mb·memory_budget_geometry_mb (GPU), world_budget_* (셀) ---
  uint64_t texture_budget_bytes() const;
  uint64_t geometry_budget_bytes() const;
  // 예산을 넘은 셀(올라온 것)·GPU 메모리가 새로 생기면 경고 알림을 한 번 낸다 (넘는 동안 다시 내지 않는다).
  // 설정 budget_warn이 꺼지면 알리지 않는다. 앱이 world().update 뒤 매 프레임 부른다. 새로 알린 수.
  int check_budgets();

  // --- 플레이 (410·411·412, editor_play.cpp). 명령: play.start·stop·pause·step·state·changes ---
  const PlayInfo& play() const { return play_info_; }
  // 게임 입력: 창이 키·마우스·패드를 넣고 게임 스크립트가 읽는다
  // 플레이 중인 천·밧줄의 지금 모습 (그리개가 읽는다. 없으면 처음 모습)
  const std::map<NodeId, SoftPose>& soft_poses() const { return soft_poses_; }
  GameInput& game_input() { return game_input_; }
  // 게임이 저장했다: 웹은 이때 IndexedDB에 옮겨 적는다. 물으면 지워진다
  bool take_storage_dirty() { return std::exchange(storage_dirty_, false); }
  bool playing() const { return play_info_.active; }
  // 앱이 매 프레임 부른다: 멈춘 동안은 시간이 가지 않는다. input이 없으면 플레이어는 서 있다.
  void play_tick(double dt, const PlayInput* input = nullptr);
  std::vector<PlayChange> play_changes() const;

  // --- 셰이더 고쳐 보기 (shader_live.hpp). 앱이 빌드 셰이더를 넣고, 작업 폴더/shaders의 파일을 본다 ---
  ShaderLive& shaders() { return *shaders_; }

  // --- 소리 (audio.hpp, 명령 audio.*). 앱이 장치에서 mix()로 당겨 가고, 3D 뷰가 매 프레임 듣는 자리를 넣는다 ---
  audio::Mixer& audio() { return *audio_; }
  const audio::Mixer& audio() const { return *audio_; }
  // 듣는 자리(view_eye·view_right)로 소리 크기·좌우를 맞춘다
  void audio_tick();
  // 공간 음향: 필요하면 상자를 다시 모으고(0.5초에 한 번까지), 듣는 자리를 살펴(초당 10번) 잔향·반사·벽 너머를 넣는다
  void audio_space_tick(bool force);
  // 폭발 소리 (fx.explode): 거리만큼 늦게 그 자리에서 난다
  void sound_explosion(DVec3 at, double size);
  // 들리는 물·불을 다시 고른다 (audio_space_tick이 초당 10번쯤 부르고, audio.ambience.info가 바로 부른다)
  void nature_tick();
  // 물에 빠지는 소리 하나 (반지름 m, 수면에 닿은 빠르기 m/s)
  void splash_sound(const DVec3& at, double radius, double speed);
  const audio::Space& audio_space() const { return *space_; }
  // 비·바람 바탕 소리의 날씨 고리 (소리 개편 4단계): 자연현상(날씨)이 매 프레임 듣는 자리 날씨를 넣는다.
  // 씬 소리 설정의 ambience.follow_weather가 켜져 있으면(기본) 바탕 소리가 이 값을 따른다
  void set_weather_sound(const audio::WeatherSound& w) {
    weather_sound_ = w;
    weather_sound_set_ = true;
  }
  void clear_weather_sound() { weather_sound_set_ = false; }
  bool weather_sound_active() const { return weather_sound_set_; }

  // --- 길 찾기·차로·군중 (nav.hpp, 명령 nav.*). 3D 뷰가 매 프레임 nav_tick으로 미리보기를 돌린다 ---
  nav::Runtime& nav() { return *nav_; }
  const nav::Runtime& nav() const { return *nav_; }
  // 씬·도시가 바뀌었으면 고친 타일만 다시 만들고(표시를 켰거나 돌려 보는 중일 때) 군중을 dt만큼 움직인다
  void nav_tick(double dt);
  // 3D 뷰에 보일 칸: 게임이 길을 찾고 있으면 그 칸, 아니면 편집용
  const nav::NavMesh& shown_nav() const;
  // 플레이 중 길을 따라 걷는 노드
  std::vector<AgentInfo> nav_agents() const;
  // 지금 씬의 길 찾기 설정 노드 (없으면 0)
  NodeId nav_node();

  // --- 메시 소켓 (sockets.hpp, 명령 socket.*·attach.*). 3D 뷰가 매 프레임 부른다 ---
  // 씬이 바뀌었으면(뼈대 포즈 포함) 소켓에 붙은 노드를 겉면 자리로 옮긴다. 되돌리기 기록에 남지 않는다
  void sockets_tick();
  // 칸·차로를 지금 씬·도시에 맞춘다 (force면 모든 타일을 다시 잰다)
  const nav::BuildStats& nav_refresh(bool force = false);

  // --- 설정 ---
  const Json& settings() const { return settings_; }
  static const Json& settings_schema();
  // 고친 뒤 파일 경로가 있으면 저장한다
  void set_settings_path(std::string path);
  bool save_settings(std::string* error = nullptr) const;

  // 플러그인 틀(plugin.scaffold)이 있는 곳
  void set_template_dir(std::string dir) { template_dir_ = std::move(dir); }
  const std::string& template_dir() const { return template_dir_; }

  // 시계 (테스트가 바꿀 수 있다)
  double now() const;
  void set_clock(double (*clock)()) { clock_ = clock; }

  // 노드의 삼각형 수 추정 (mesh 컴포넌트에서)
  static uint64_t triangles_of(const Json& components);

  // 명령 구현이 쓰는 내부 도우미
  struct Impl;
  Impl& impl() { return *impl_; }

private:
  friend struct Impl;
  CommandResult call_gated(std::string_view name, std::string_view args, std::string_view origin, bool gate);
  CommandResult execute(const CommandMeta& meta, std::string_view args, std::string_view origin);
  void begin_txn(std::string_view command, std::string_view origin);
  void end_txn(bool ok);
  void finalize(HistoryEntry entry);
  bool merge_into_last(HistoryEntry& e);
  void apply(const HistoryEntry& e, bool forward);
  void prune_selection();
  void load_settings_file();
  // 플레이 (editor_play.cpp)
  void play_step_once(const PlayInput* input);
  void play_walk(const PlayInput* input, double dt);
  void play_join();
  void play_vehicles_bind();
  void play_softs_bind();
  void play_softs(double dt);
  void play_softs_pose();
  std::map<NodeId, SoftPose> soft_poses_;
  void play_vehicles(double dt);
  void play_vehicles_pose();
  int play_ragdoll(NodeId id, std::string* error);  // 몸체가 된 뼈의 수. 못 하면 -1 (editor_game_ragdoll.cpp)
  void play_ragdoll_stop(NodeId id, double fade);
  void play_ragdolls_bind();
  void play_ragdolls_pose();
  void play_ragdolls_settle();
  void play_bodies(double dt);
  bool play_sync_world();  // 물리 월드를 씬에 맞춘다 (바뀐 것이 있을 때만 다시 만든다)
  // editor_game.cpp: 게임 방식 (캐릭터 이동, 접촉 알림, 프레임 묶음)
  void play_characters(double dt);
  bool play_character_step(NodeId id, double dt, bool replay);
  void play_place_character(NodeId id);
  void play_contacts();
  void play_pose_nodes(NodeId id);  // 노드를 옮긴 뒤 그 아래 몸체 자리를 맞춘다
  void play_default_camera();
  void play_game_frame(int steps, double dt);  // 고정 단계 steps번과 update 한 번
  // 게임 중 애니메이션 (editor_game_anim.cpp)
  GameAnim* play_animator(NodeId id);  // 이 노드나 그 아래의 애니메이터. 없으면 nullptr
  void play_autoplay(NodeId under);    // autoplay 클립을 튼다 (0이면 씬 전체)
  void play_anim_step(double dt);
  void play_anim_pose(double dt);
  void play_anim_clear();
  std::vector<float>* play_face(NodeId id);
  void play_root_motion(GameAnim& g, DVec3 went);
  void play_move_node(NodeId id, DVec3 by);  // 부모 좌표로 by만큼
  // 실행 중 IK (editor_game_ik.cpp): 포즈를 쓴 뒤에 발·머리·손을 맞춘다. 움직인 노드가 있으면 참
  bool play_ik(GameAnim& g, double dt);
  bool play_ground_under(DVec3 from, double reach, NodeId own, DVec3* point, DVec3* normal);
  void play_ik_setup(GameAnim& g, const Json& j);
  NodeId play_part(GameAnim& g, const std::string& name);  // 뼈대 안의 노드 (이름이나 경로). 없으면 0
  void play_flush_nodes();                     // 스크립트가 옮긴 노드를 씬과 물리 월드에 쓴다
  friend struct GameHost;
  void play_contact_sounds();  // editor_audio.cpp: 물리 접촉 → 부딪힘·긁힘·굴림 소리 사건
  void play_refresh_obstacles();
  double play_support(DVec3 p, double radius, double below, NodeId skip) const;
  Json play_stop(const std::string& keep, const std::vector<NodeId>& ids);
  struct PlayData;
  // 길 찾기와 에이전트 (editor_game_nav.cpp). city_same이면 도시에서 온 것은 그대로 둔다
  void nav_inputs(const nav::Settings& s, nav::Inputs* out, phys::World* solids, bool city_same = false);
  GameNav* play_nav(DVec3 near);
  void play_nav_update();
  void play_nav_search();
  uint32_t play_nav_ask(NodeId agent, DVec3 from, DVec3 to, bool avoid_road, bool partial);
  int play_agent_go(NodeId id, const DVec3* to, NodeId target, double reach, bool keep);
  bool play_agent_target(GameAgent& a);
  void play_agent_route(GameAgent& a, DVec3 feet);
  void play_agents(double dt);
  std::unique_ptr<PlayData> play_data_;
  PlayInfo play_info_;
  GameInput game_input_;
  GameSaves game_saves_;
  bool storage_dirty_ = false;

  Kernel& kernel_;
  std::unique_ptr<Impl> impl_;
  std::map<std::string, std::unique_ptr<Scene>, std::less<>> scenes_;
  std::vector<std::string> scene_order_;
  std::string active_;
  std::vector<NodeId> selection_;
  bool city_selected_ = false;

  std::vector<HistoryEntry> history_;
  size_t pos_ = 0;
  uint64_t asset_changes_ = 0;
  uint64_t seq_ = 0;
  uint64_t saved_seq_ = 0;

  // 지금 열린 기록 (명령 실행 중이나 묶음 중)
  std::optional<HistoryEntry> txn_;
  int depth_ = 0;
  int group_depth_ = 0;
  std::string pending_label_;
  bool previewing_ = false;  // Editor::preview가 부른 명령을 도는 중
  bool applying_ = false;  // 되돌리는 중에는 기록하지 않는다

  std::deque<LogEntry> log_;
  uint64_t log_seq_ = 0;

  std::map<std::string, ComponentType, std::less<>> component_types_;
  McpState mcp_;
  std::vector<PendingCall> pending_;
  uint64_t pending_seq_ = 0;
  std::map<NodeId, std::pair<double, std::string>> ai_touched_;  // 노드 → (시각, 씬)

  ViewStats view_;
  World world_;
  std::set<World::Key> budget_cells_;  // 넘었다고 알린 셀
  bool budget_textures_ = false, budget_geometry_ = false;
  std::deque<double> frames_;
  FrameRate rate_, rate_sum_;  // rate_sum_: 모으는 중 (fps는 프레임 수, 시간은 합)
  bool uncapped_ = false;
  std::vector<GpuPass> gpu_passes_;
  bool gpu_timing_ = false;
  std::unique_ptr<ShaderLive> shaders_;
  std::unique_ptr<audio::Mixer> audio_ = std::make_unique<audio::Mixer>();
  // 공간 음향 (3단계): 씬 상자·건물·땅으로 만든 살피기 자료와 마지막으로 살핀 때
  std::unique_ptr<audio::Space> space_ = std::make_unique<audio::Space>();
  uint64_t space_scene_rev_ = ~0ull, space_mat_rev_ = ~0ull, space_city_rev_ = ~0ull;
  std::string space_scene_, space_ground_;
  double space_built_at_ = -1e9, space_probed_at_ = -1e9, space_changed_at_ = -1e9;
  uint64_t space_scene_seen_ = ~0ull;
  DVec3 space_probed_eye_{1e30, 1e30, 1e30};
  bool space_built_ = false;
  audio::WeatherSound weather_sound_;
  bool weather_sound_set_ = false;
  // audio_tick이 씬이 바뀌었을 때만 다시 읽는 소리 설정
  std::string audio_cfg_scene_;
  uint64_t audio_cfg_rev_ = ~0ull;
  audio::WeatherSound amb_manual_;
  bool amb_follow_ = true, amb_water_ = false;
  float amb_gain_ = 1, amb_hardness_ = 0.5f;
  // 물·불 소리: 물 목록은 씬이 바뀌었을 때만 다시 만든다. 크기 배율은 audio.ambience.set
  float amb_water_gain_ = 1, amb_fire_gain_ = 1, amb_explosion_gain_ = 1;
  std::vector<WaterBody> nature_water_;
  std::vector<ParticleEmitter> nature_flames_;
  std::string nature_scene_;
  uint64_t nature_rev_ = ~0ull;
  void thunder(const gfx::LightningFlash& f);
  std::vector<gfx::LightningFlash> strikes_;  // 이번 걸음에 친 번개 (다시 쓴다)
  uint64_t sockets_revision_ = ~0ull;  // sockets_tick이 마지막으로 본 씬 수정 번호
  const Scene* sockets_scene_ = nullptr;
  std::unique_ptr<nav::Runtime> nav_ = std::make_unique<nav::Runtime>();
  Json settings_;
  std::string settings_path_;
  std::string template_dir_;
  double (*clock_)() = nullptr;
  // 환경 (editor_environment_commands.cpp)
  void environment_sync();
  EnvironmentRuntime env_;
  gfx::EnvironmentSettings env_synced_;
  std::string env_scene_;
  bool env_init_ = false;
};

// 명령 하나의 사람용 도움말(마크다운)과 전체 문서. 에디터 도움말과 MCP 도구 문서가 같은 글을 쓴다.
std::string command_help_markdown(const Editor& editor, const CommandMeta& meta);
std::string commands_markdown(const Editor& editor, std::string_view plugin = {}, const std::vector<std::string>& groups = {});
/// 기계가 읽는 공개 API 정의: 모든 명령의 이름·MCP 도구 이름·설명·묶음·입력 스키마(그리고 있으면 x-result 결과 스키마).
/// {"format":1,"engine_api":N,"commands":[...]} 이름순. tools/gen-api.mjs가 이것으로 docs/api와 TS 타입(.d.ts)을 만든다.
std::string commands_api_json(const Editor& editor);

}  // namespace prism::editor
