// Editor의 안쪽: 기록기, 명령 등록, 기본 단축키. editor.cpp와 editor_commands.cpp만 쓴다.
#pragma once

#include <functional>
#include <cstdint>
#include <map>
#include <optional>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "prism/game_abi.h"
#include "game_nav.hpp"
#include "prism/editor/game_anim.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/image_preview.hpp"
#include "prism/editor/colliders.hpp"
#include "prism/city/city_model.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/xform.hpp"
#include "prism/editor/ragdoll.hpp"
#include "prism/editor/soft.hpp"
#include "prism/editor/vehicle.hpp"

namespace prism::editor {

// result_schemas.cpp: 읽는 명령의 스키마에 결과 모양과 칸 이름(x-result)을 채운다. 고칠 것이 없으면 그대로 돌려준다.
std::string with_result_schema(const char* name, const char* schema);
// editor_render_commands.cpp: 그리기 설정 칸 정의 (JSON 객체)
std::string render_settings_properties();

struct Editor::Impl {
  explicit Impl(Editor& e) : ed(e), recorder(e) {}

  struct Recorder : Scene::Recorder {
    explicit Recorder(Editor& e) : ed(e) {}
    void touch_node(Scene& scene, NodeId id) override;
    void touch_roots(Scene& scene) override;
    Editor& ed;
  };

  struct Out {
    bool ok = true;
    Json value;
    std::string error;
  };
  using Fn = std::function<Out(const Json& args)>;
  struct Handler {
    Editor* ed;
    Fn fn;
  };

  Editor& ed;
  Recorder recorder;
  std::vector<std::unique_ptr<Handler>> handlers;
  std::map<std::string, std::vector<std::string>> default_keys;
  Json clipboard;  // export_subtree 배열

  SceneDelta& delta_for(const std::string& scene);
  void close(HistoryEntry& e);
  // 씬을 JSON으로 바꾸거나(null이면 지운다) 새로 만든다. 기록과 상관없이 바로 한다.
  void replace_scene(const std::string& name, const Json& j);
  // 씬 만들기·지우기를 기록에 남기며 한다
  bool create_scene(const std::string& name);
  bool remove_scene(const std::string& name);

  void def(const char* name, const char* description, const char* schema, Fn fn, const char* plugin = "prism.editor");
  void register_builtin_components();
  void register_commands();
  void register_transform_commands();  // editor_transform_commands.cpp: 고르기 넓히기, 변형, 피벗, 바닥
  void register_file_commands();       // editor_file_commands.cpp: 저장·열기·자동 저장·복구·씬 복제
  void register_outliner_commands();   // editor_outliner_commands.cpp: 숨김·잠금·그룹·레이어·찾기
  void register_asset_commands();      // editor_asset_commands.cpp: 모델 가져오기·내보내기, 메시 에셋
  void register_mesh_commands();       // editor_mesh_commands.cpp: 나누기·합치기·묶기·요소 편집
  void register_layout_commands();     // editor_layout_commands.cpp: 오토 레이아웃·배열·맞추기·거울·교체
  void register_library_commands();    // editor_library_commands.cpp: 에셋 목록·프리팹
  void register_perf_commands();       // editor_perf_commands.cpp: 프레임 시간·화면 통계·셰이더
  void register_environment_commands();  // editor_environment_commands.cpp: 시간대·날씨·바람 (자연현상 1단계)
  void register_fx_commands();           // editor_fx_commands.cpp: 불·폭발·자국 (자연현상 9단계)
  void register_water_commands();        // editor_water_commands.cpp: 물 (자연현상 7단계)
  void register_particle_commands();     // editor_particle_commands.cpp: GPU 입자 방출기 (자연현상 2단계)
  void register_render_commands();     // editor_render_commands.cpp: 그리기 설정·품질·GPU 패스 시간·플러그인별 시간
  void register_material_commands();   // editor_material_commands.cpp: 재질 에셋·입히기·슬롯
  void register_texlib_commands();     // editor_texlib_commands.cpp: prism.texlib — 온라인 재질 라이브러리 (Hugging Face)
  struct Texlib;
  std::shared_ptr<Texlib> texlib;
  ImagePreviewer previews;  // asset.preview: 재질의 작은 그림
  void register_light_commands();      // editor_light_commands.cpp: 광원 목록·단위 바꾸기·비추기
  void register_terrain_commands();    // editor_terrain_commands.cpp: 지형 붓·길 깎기·높이 지도 (C3b)
  void register_paint_commands();      // editor_paint_commands.cpp: 칠해 놓기 (C3b 144)
  void register_world_commands();      // editor_world_commands.cpp: 월드 셀·원점·일하는 셀 (C3c)
  void register_morph_commands();       // editor_morph.cpp: 표정
  void register_anim_graph_commands();  // editor_anim_graph.cpp: 상태 기계와 실행 중 IK 설정
  void register_anim_commands();       // editor_anim.cpp: prism.anim 플러그인 — 키·클립·타임라인·포즈·IK·내보내기 (C5-1 327–329, 486–491)
  void register_nav_commands();        // editor_nav.cpp: prism.nav 플러그인 — 걸을 수 있는 곳·차로·군중 (C5-1 300–303)
  void register_audio_commands();      // editor_audio.cpp: prism.audio 플러그인 — 소리 놓기·재생·멈춤 (C5-1 343·344)
  void register_socket_commands();     // editor_socket_commands.cpp: 메시 소켓·붙이기 (socket.*, attach.*)
  void register_physics_commands();    // editor_physics.cpp: 충돌체 맞추기·물리 상태 (C5-1 315–319)
  void register_play_commands();
  void register_game_commands();       // editor_play.cpp: 플레이·멈춤·한 단계·남길 값 (C3d)
  void register_city_commands();       // editor_city_commands.cpp: 도시 편집 (도로·구역·필지·소품·가져오기·손으로 고친 것)
  struct CitySlot {
    std::unique_ptr<city::CityModel> model;
    uint64_t key = 0;
    bool seen = false;
  };
  std::map<std::string, CitySlot, std::less<>> city_models;
  std::string library_dir();
  void sync_instance(Scene& sc, NodeId inst, const Json& old_tree, const Json& new_tree);

  // 배치 규칙 (editor_layout_commands.cpp). 명령이 씬을 바꾼 뒤 같은 기록 칸 안에서 부른다.
  void run_rules();
  void anim_auto_key();  // editor_anim.cpp: 자동 키가 켜진 애니메이터 아래 노드가 움직이면 키를 찍는다
  bool run_layout(Scene& sc, NodeId id);              // 바꿨으면 참
  bool run_array(Scene& sc, NodeId id, bool force);   // 바꿨으면 참
  bool rules_running = false;

  // 메시 에셋 (editor_asset_commands.cpp)
  std::string asset_dir() const;  // <작업 폴더>/assets (작업 폴더가 없으면 빈 글)
  // 창고에 넣고 에셋 폴더에 쓴다. id를 돌려준다.
  std::string add_asset(MeshAsset asset);
  std::set<std::string> scene_assets(const Scene& sc) const;
  // 씬 파일 옆 에셋 폴더에 쓴 에셋을 둔다 / 그 폴더를 찾을 곳에 넣는다
  void store_assets_near(const std::string& scene, const std::string& path);
  void use_assets_near(const std::string& path);
  // 노드의 메시를 노드 안 좌표로 (도형 크기·offset·색을 구움). 메시가 없거나 에셋을 못 찾으면 거짓
  bool node_mesh(const Node& node, MeshData* out) const;
  // 노드의 메시를 노드 안 좌표로, 색은 굽지 않고 (요소 편집·나누기). 기본 도형은 흰 재질 하나
  bool edit_mesh(const Node& node, MeshData* out) const;
  // like의 mesh 컴포넌트(없으면 흰 기본값)에 에셋을 넣고 크기 1·offset 0으로 (모양은 에셋에 구웠다)
  Json mesh_component(const Node* like, const std::string& asset) const;
  // tops 아래 메시를 하나로 합쳐 새 노드(피벗은 바닥 가운데)를 만들고 tops를 지운다. 0이면 실패
  NodeId merge_nodes(const std::vector<NodeId>& tops, const std::string& name, NodeId parent, int index, std::string* error);

  // 파일 상태
  struct SceneFile {
    std::string path;            // 비면 아직 저장 안 함
    uint64_t saved_hash = 0;     // 저장·연 때의 내용
    bool saved = false;          // saved_hash가 뜻이 있는가
    std::map<std::string, uint64_t> cells;  // 셀 폴더 저장: 셀 이름 → 마지막으로 쓴 내용
    uint64_t saved_extra = 0;    // 프로젝트: 저장할 때의 재질·화면 (project_extra)
  };
  // 프로젝트 파일 .prism (project_file.cpp)
  struct Project {
    std::string id;       // project.json의 id. 푼 자리의 이름
    std::string dir;      // <작업 폴더>/projects/<id>: assets/, ui/
    int64_t stamp = 0;    // 마지막으로 읽거나 쓴 파일의 시각 (그대로면 에셋을 압축된 채 옮긴다)
    uint64_t ui_hash = 0;
    Json game;            // 게임 설정 (game 플러그인). 다른 프로젝트를 연 동안 이 프로젝트의 것을 지킨다
    std::string ui_dir() const { return dir + "/ui"; }
    uint64_t scripts_hash = 0;
    std::string scripts_dir() const { return dir + "/scripts"; }
  };
  struct FileHash {
    uint64_t size = 0;
    int64_t stamp = 0;
    std::string hash;
  };
  std::map<std::string, Project> projects;        // 파일 경로 → 연 프로젝트
  std::map<std::string, FileHash> file_hashes;    // 에셋 파일 → 내용 해시
  std::string projects_dir() const;
  void prune_projects();
  uint64_t project_extra(const std::string& name);
  bool project_changed(const std::string& name);
  std::string save_project(const std::string& scene, const std::string& path, Json* result);  // 실패하면 까닭
  // 열린 씬 모두를 사본 하나로 쓴다. 연 파일과의 이음, 저장 안 됨 표시, 2D 화면 폴더는 그대로 둔다
  std::string save_copy(const std::string& path, Json* result);
  std::string open_project(const std::string& path, Json* result);
  // 다른 플러그인의 명령 (기록 없이). 없거나 실패하면 null
  Json plugin_call(const std::string& name, const Json& args = Json::object());
  std::map<std::string, SceneFile, std::less<>> files;
  std::string data_dir;
  double last_autosave = -1;
  bool recovery = false;
  bool recovery_on = true;  // 내보낸 게임은 끈다
  // 내용 해시 캐시 (기록이 바뀌었을 때만 다시 잰다)
  struct HashCache {
    uint64_t key = ~0ull;
    uint64_t hash = 0;
    uint64_t extra_key = 0, extra = 0;
  };
  std::map<std::string, HashCache, std::less<>> hash_cache;
  uint64_t scene_hash(const std::string& name);
  void on_exit();
  std::string saves_dir();  // 지금 게임의 저장 폴더 (작업 폴더가 없으면 빈 글)

  // 월드 자리를 그대로 두고 부모를 바꾼다 (그룹 만들기·풀기, 아웃라이너 끌어 놓기)
  bool reparent_keep_world(Scene& sc, NodeId id, NodeId parent, int index = -1);

  // 인자의 ids가 없으면 선택을 쓴다. 없는 노드는 뺀다.
  std::vector<NodeId> ids_or_selection(const Json& a, const char* key = "ids") const;
};

// 플레이 중 상태 (editor_play.cpp)
struct Editor::PlayData {
  Scene snapshot{""};      // 시작할 때 활성 씬
  uint64_t start_seq = 0;  // 이 번호 뒤 기록은 플레이 중 고친 것
  size_t start_pos = 0;
  std::vector<NodeId> selection;
  std::set<NodeId> sim_nodes;            // 시뮬레이션이 옮긴 노드
  std::map<NodeId, DVec3> velocity;      // dynamic 몸체 속도
  double acc = 0;                        // 고정 단계에 못 미친 시간
  struct Obstacle {
    NodeId id = 0;
    xf::Box box;
  };
  std::vector<Obstacle> obstacles;       // 메시 노드 상자 (dynamic 몸체는 뺀다)
  uint64_t obstacles_rev = ~0ull;
  std::vector<city::BuildingBox> buildings;
  uint64_t buildings_rev = ~0ull;
  const void* buildings_model = nullptr;
  // 물리 (C5-1 318): 씬 몸체·건물 상자로 만든 월드. 씬을 고치면 다시 만들고 속도는 이어 받는다
  phys::World world;
  std::vector<NodeBody> world_nodes;  // world.bodies와 같은 순서 (건물은 id 0)
  bool world_built = false;
  uint64_t world_rev = ~0ull, world_buildings_rev = ~0ull;
  // 관절 (joint 컴포넌트): 월드를 다시 만들어도 처음 잡은 자리와 스크립트가 바꾼 값을 이어 간다
  struct Joined {
    Json comp;
    NodeId a = 0, b = 0;
    phys::Joint joint;  // 월드를 다시 만드는 동안만 여기로 옮겨 둔다
    int index = -1;     // world.joints 안의 자리
  };
  std::map<NodeId, Joined> joints;
  struct Car {
    Vehicle v;
    std::vector<xf::Affine> rest;  // 바퀴마다 처음 모습 (몸체 가운데 기준)
  };
  std::map<NodeId, Car> cars;  // editor_game_vehicle.cpp
  struct Soft {  // 천과 밧줄 (editor_game_soft.cpp)
    SoftBody body;
    Json comp;
    bool on = true, hidden = false;
    bool warp = false;  // 이번 단계에 통째로 옮긴다
  };
  std::map<NodeId, Soft> softs;
  // 래그돌 (editor_game_ragdoll.cpp). 멈춘 것도 다시 쓰려고 남긴다
  struct Doll {
    Ragdoll rag;
    NodeId top = 0;         // 이 뼈대를 옮기는 노드 (캐릭터, 없으면 애니메이터)
    bool active = false;
    int first = -1;         // world.bodies에서 첫 몸체 (없으면 -1)
    std::vector<std::pair<NodeId, xf::Trs>> from;  // 애니메이션으로 돌아가는 중: 놓을 때의 모습
    double start = 0, fade = 0;  // 쓰러지거나 놓은 시각, 스며드는 시간
  };
  std::map<NodeId, Doll> dolls;  // 애니메이터 노드 → 래그돌
  bool limp(NodeId root) const {
    const auto it = dolls.find(root);
    return it != dolls.end() && it->second.active;
  }
  // 접촉 소리 (소리 개편 2단계): 몸체마다 소리 재질·모드·녹음 (world.bodies와 같은 순서, 다시 만들 때 같이)
  struct BodySound {
    acoustics::Acoustic values;
    audio::ModeSet modes;
    std::vector<std::shared_ptr<const audio::Pcm>> impact_clips;
    std::shared_ptr<const audio::Pcm> scrape_clip, roll_clip;
    uint32_t next_clip = 0;
  };
  std::vector<BodySound> world_sounds;
  BodySound ground_sound;
  std::string ground_preset;
  uint64_t sounds_rev = ~0ull;  // 재질 창고 revision
  audio::ContactSettings contact_cfg;  // 플레이 씬 소리 설정 (씬 revision이 바뀔 때만 다시 읽는다)
  uint64_t contact_cfg_rev = ~0ull;
  struct PairAgg {
    uint64_t key = 0;
    int a = -1, b = -1;
    DVec3 point{0, 0, 0};
    double impulse = 0, approach = 0, slip = 0, roll = 0;
    int n = 0;
  };
  std::vector<PairAgg> pair_agg;              // 매 단계 다시 쓴다 (자리는 남긴다)
  std::map<uint64_t, double> pair_touch;       // 쌍 → 마지막으로 닿은 시각
  // 게임 방식 (editor_game.cpp)
  struct Character {
    NodeId id = 0;
    double radius = 0.3, height = 1.8, step = 0.4, gravity = 1;
    double origin = 0;  // 노드 원점이 발에서 솟은 높이
    DVec3 feet{0, 0, 0}, vel{0, 0, 0}, wish{0, 0, 0};
    DVec3 root{0, 0, 0};  // 클립이 옮기는 양 (루트 모션, 다음 단계에 쓴다)
    double jump = 0;  // 다음 단계에 뛸 빠르기 (0이면 안 뜀)
    bool ground = false;
    bool limp = false;          // 래그돌이 되어 쉬는 중
    bool puppet = false;        // 온라인: character_step으로만 걷는다
    std::optional<double> yaw;  // 에이전트가 보는 쪽 (도)
  };
  std::map<NodeId, Character> characters;
  std::set<NodeId> puppets;                // 온라인: 물리가 옮기지 않는 노드 (다른 컴퓨터의 값으로 움직인다)
  std::unique_ptr<GameNav> nav;            // 처음 쓸 때 만든다 (editor_game_nav.cpp)
  bool nav_dirty = false;                  // 멈춘 물체가 바뀌었다
  std::vector<NodeId> body_owner;          // world.bodies와 같은 순서: 이 몸체가 든 캐릭터 (없으면 0)
  std::vector<NodeBody> triggers;          // 막지 않는 충돌체
  std::unordered_map<NodeId, std::pair<bool, size_t>> body_of;  // 노드 → (triggers인가, 번호)
  struct Live {
    xf::Trs trs;
    bool dirty = false;
  };
  std::unordered_map<NodeId, Live> live;   // 스크립트가 만지는 노드의 변형 (JSON을 거치지 않게)
  uint64_t live_rev = ~0ull;
  bool live_dirty = false;
  std::vector<NodeId> live_moved;          // dirty인 것 (live를 다 훑지 않게)
  PrismGameHostV1 host_table{};                    // 스크립트 실행기에 준 함수 표
  const PrismGameRunnerV1* runner = nullptr;
  bool runner_tried = false;
  bool restart = false;
  bool stopping = false;                   // play_stop이 플레이 중 기록을 되돌리는 중
  std::string restart_scene;
  std::string text;                        // 실행기에 넘긴 글
  std::vector<PrismGameContact> game_contacts;
  struct Touch {
    double last = 0;
    bool trigger = false;
  };
  std::map<std::pair<NodeId, NodeId>, Touch> touches;  // 지금 닿아 있는 쌍 (작은 id, 큰 id)
  struct TouchEvent {
    NodeId a = 0, b = 0;
    DVec3 point, normal;  // normal은 b에서 a
    double speed = 0;
    bool trigger = false, begin = true;
  };
  std::vector<TouchEvent> touch_events;    // 이번 단계에 새로 닿거나 떨어진 쌍
  std::vector<phys::Contact> char_contacts;  // 이번 단계 캐릭터가 닿은 것 (a = 캐릭터 노드 id, b = 몸체 번호)
  std::vector<NodeId> char_contact_nodes;  // char_contacts와 같은 순서
  // 이름·태그 → 노드. 이름표가 바뀐 때(Scene::label_revision)만, 바뀐 노드만 고친다
  struct Labels {
    struct Entry {
      std::string name;
      std::vector<std::string> tags;
    };
    std::unordered_map<NodeId, Entry> of;
    std::unordered_map<std::string, std::set<NodeId>> name, tag;
    uint64_t revision = ~0ull, change = 0;
  } labels;
  std::set<NodeId> off;                    // 스크립트가 치워 둔 노드 (끝날 때 푼다)
  bool camera_set = false;                 // 스크립트가 카메라를 정했다
  NodeId camera_node = 0;                  // 아니면 씬의 첫 카메라
  struct Face {
    const MeshAsset* mesh = nullptr;
    std::vector<float> amount, base;  // 지금 무게, 게임이 시작될 때의 무게
  };
  std::map<NodeId, Face> faces;  // 게임 중 표정을 고친 노드
  std::map<NodeId, std::unique_ptr<GameAnim>> anims;  // 재생한 애니메이터 (editor_game_anim.cpp)
  std::vector<std::pair<Json, std::shared_ptr<const AnimSet>>> anim_sets;  // 풀어 둔 클립 (같은 모델끼리 같이)
  std::vector<AnimEvent> anim_step;
  std::vector<std::pair<NodeId, AnimEvent>> anim_events;  // 스크립트에 알릴 것
  std::vector<PrismGameAnimEvent> anim_rows;
  std::map<uint64_t, double> pair_impact;      // 쌍 → 마지막 부딪힘 소리 시각
};

}  // namespace prism::editor
