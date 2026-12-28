// 에디터 장면 노드(상자·구·원기둥… 메시, 광원·카메라 표시)를 도시와 같은 패스에 그린다.
// 도형마다 정점 버퍼 하나를 GPU에 올려 두고, 그리기마다 유니폼 칸(256바이트) 하나를 쓴다.
// 재질(C2b): 노드 mesh.materials[슬롯]에 재질 에셋이 있으면 그 값과 그림으로 슬롯마다 따로 그린다(인덱스 범위).
// PBR 경로는 material 셰이더(바탕색·법선 그림, UV), 예전 경로(classic)는 재질 값만 쓰고 그림은 쓰지 않는다.
// 위치는 카메라 상대(model_relative)라 도시가 원점에서 수천 km 떨어져 있어도 떨리지 않는다.
#pragma once

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "city_renderer.hpp"
#include "frame.hpp"
#include "outline.hpp"
#include "texture_cache.hpp"
#include "prism/editor/soft.hpp"
#include "prism/editor/anim.hpp"
#include "prism/editor/decal.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/gpu/device.hpp"

namespace prism::viewer {

struct NodeDrawOptions {
  DVec3 origin{0, 0, 0};  // 에디터 좌표 (0,0,0)의 월드 자리
  int mode = 0;           // 0 빛, 1 빛 없이, 2 선, 3 법선
  std::function<bool(editor::NodeId)> visible;  // 비면 모두
  bool clip = false;
  gpu::Rect clip_rect;
  scene::DrawTarget target = scene::DrawTarget::Ldr;  // HDR이면 HDR 장면 타깃용 파이프라인
  scene::SceneLighting light;                         // 해·환경광 (PBR이면 env·dfg 텍스처도)
  // 데칼(204)이 놓일 바깥 표면 (도시·땅). 비면 메시 노드에만 놓는다.
  editor::DecalWorld decal_world;
  uint64_t decal_world_revision = 0;  // 바깥 표면이 바뀌면 바꾼다 (데칼 조각을 다시 만든다)
  // LOD 보기(427): 메시 노드를 지금 그리는 LOD 단계 색으로 (0 초록, 1 노랑, 2 주황, 3 이상 빨강)
  bool lod_colors = false;
  // 컬링 (429): 메시 노드를 감싸는 구로 시험한다. cull_show면 빼지 않고 색으로 (빨강 시야 밖, 파랑 가려짐)
  const gfx::Culler* cull = nullptr;
  bool cull_show = false;
  // 깊이를 먼저 그리고 보이는 화소만 셰이딩한다. 화소마다 광선을 쏘는 레이트레이싱에서 가려질 면의 광선을 아낀다
  bool depth_first = false;
  // 자동 묶기 (node_batches.cpp): 가만히 있는 메시 노드를 모아 적은 명령으로 그린다. 꺼짐이면 노드마다 그린다
  bool batch = false;
  std::function<bool(editor::NodeId)> batch_ok;       // 묶어도 되는 노드인가 (숨기지 않음). 씬이 바뀔 때만 묻는다
  std::function<bool(editor::NodeId)> batch_visible;  // 이 노드가 든 월드 셀을 지금 그리는가. 묶음마다 프레임에 한 번 묻는다
  // 본 화면: 반투명 재질이 보이면 반투명과 유리를 blend_runs로 나눠 준다 (안개까지 그린 뒤에 먼 것부터). 거짓이면 한 목록에 거리순으로
  bool late = false;
  // 월드 점을 덮는 물의 수면 높이 (월드 y, 없으면 nullopt)와 눈이 물속인가. 비면 물이 없다
  std::function<std::optional<double>(const DVec3&)> water_level;
  bool under_water = false;
  double pixel_height = 720;                          // 세로 화소 수 (묶음의 LOD는 한 화소보다 작게 어긋날 때만 줄인다)
};

// 선택 테두리를 두를 노드 하나 (id 차례로 겹치지 않게)
struct OutlinePick {
  editor::NodeId id = 0;
  scene::OutlineKind kind = scene::OutlineKind::Picked;
};

// LOD 보기 색 (도시 칸과 노드가 같이 쓴다)
Vec4 lod_color(int level);

class NodeRenderer {
public:
  bool init(gpu::Device& device, std::string* error = nullptr);
  void shutdown(gpu::Device& device);
  // 노드 그리기 목록을 만들고 유니폼을 올린다. 돌려준 목록은 CityRenderer::draw의 extra로 넘긴다.
  std::vector<gpu::Draw> prepare(gpu::Device& device, const editor::Scene& scene, const Camera& camera, float aspect,
                                 const NodeDrawOptions& options);
  // 셰이더를 바꾼다 (셰이더 고쳐 보기). name은 "mesh"(classic) 또는 "material"(PBR 경로의 노드). "pbr"은 도시만 쓴다.
  // 파이프라인을 못 만들면 앞의 것을 두고 false와 이유.
  bool set_shader(gpu::Device& device, const std::string& name, const gpu::ShaderBlob& shader, std::string* error);

  // 그림자를 드리우는 메시 노드 (mesh.cast_shadow가 거짓이 아닌 것, 광원·카메라 표시는 빼고)
  void shadow_casters(gpu::Device& device, const editor::Scene& scene, const Camera& camera,
                      const NodeDrawOptions& options, std::vector<scene::ShadowCaster>& out);
  // 레이트레이싱 인스턴스 (C6, 카메라 상대): 그림자를 드리우는 메시 노드마다 하나. BVH는 (모양, 재질)마다 한 번 짓는다.
  // 바탕색은 삼각형마다 하나 (정점색·재질 색). 재질 그림은 광선 아틀라스 칸과 꼭짓점 UV로 (칸이 모자라면 가운데 색).
  // 뼈대 메시는 지금 자세로 본다 (나무는 묶음 자세로 한 번 짓고, 자세가 바뀌면 상자만 다시 맞춘다).
  void rt_instances(const editor::Scene& scene, const Camera& camera, const NodeDrawOptions& options,
                    std::vector<gfx::RtInstance>& out);
  // 선택 테두리의 가면에 그릴 것 (node_outline.cpp). key가 그대로면 collect를 부르지 않고 앞의 목록을 쓴다.
  // options는 방금 prepare에 준 것과 같아야 한다 (묶음·LOD·컬링이 화면과 같게)
  scene::OutlineDraws outline_draws(gpu::Device& device, const editor::Scene& scene, const scene::OutlineView& view, uint64_t key,
                                    const std::function<void(std::vector<OutlinePick>&)>& collect, const NodeDrawOptions& options);
  size_t rt_mesh_count() const { return rt_meshes_.size(); }
  const gfx::RtAtlas& rt_atlas() const { return rt_atlas_; }
  // 재질 그림 (바뀐 파일은 poll로 다시 올린다)
  TextureCache& textures() { return textures_; }
  // 마지막 prepare에서 그린 데칼 수와 그 삼각형 수 (시험·통계)
  size_t decal_count() const { return decal_draws_; }
  size_t decal_triangles() const { return decal_triangles_; }
  // 마지막 prepare에서 깊이만 먼저 그린 수 (돌려준 목록의 앞쪽)
  size_t depth_draws() const { return depth_draws_; }
  // 마지막 prepare 목록의 뒤쪽 몇 개가 장면을 복사한 다음 그려야 하는 유리인가
  size_t glass_tail() const { return glass_tail_; }
  // 마지막 prepare 목록 뒤쪽의 반투명·유리 (late이고 반투명이 보일 때만). FrameInput::blend_runs로 넘긴다
  std::span<const scene::BlendRun> blend_runs() const { return blend_runs_; }
  // 마지막 prepare에서 LOD 단계마다 그린 메시 노드 수 (0은 원래 메시)
  const std::array<size_t, 5>& lod_draws() const { return lod_draws_; }
  // 마지막 prepare의 컬링 수 (메시 노드)
  const scene::CullCount& culled() const { return culled_; }
  // 자동 묶기: 묶어 그리는 노드 수, 마지막 prepare가 낸 묶음 그리기 수
  size_t batched_nodes() const { return batched_nodes_; }
  size_t batch_draws() const { return batch_draws_; }
  // GPU에 올린 메시 모양 수와 그 바이트 (정점·인덱스·데칼 조각, 424)
  size_t mesh_count() const;
  uint64_t mesh_bytes() const;

  // 플레이 중인 천·밧줄의 모습 (Editor::soft_poses). 비면 처음 모습으로 그린다
  const std::map<editor::NodeId, editor::SoftPose>* soft_poses = nullptr;

private:
  struct Range {
    uint32_t first = 0, count = 0;  // 인덱스 범위
    uint32_t slot = 0;              // 메시 재질 번호
  };
  struct Shape {
    gpu::BufferHandle vertices;
    gpu::BufferHandle indices;  // 0,1,2,… (슬롯 범위로 나눠 그릴 때). 뼈대 메시는 같은 정점을 합친 번호 (늘 있다)
    uint32_t count = 0;         // 그릴 꼭짓점 수 (삼각형 × 3)
    uint32_t verts = 0;         // 버퍼에 든 정점 수
    bool vertex_colors = false;  // 메시 에셋: 재질·정점색을 쓴다
    std::vector<Range> ranges;   // 슬롯마다 (같은 슬롯 범위는 하나로 붙지 않을 수 있다)
    DVec3 center;                // 감싸는 구 (모양 기준)
    double radius = 0;
    DVec3 size;                  // 감싸는 상자의 세 변 (모양 기준)
    std::shared_ptr<const std::vector<uint32_t>> corners;  // 정점을 합친 모양의 인덱스 사본 (반투명 삼각형 차례를 다시 쓸 때)
  };
  const Shape* shape(gpu::Device& device, const std::string& name);
  // corners(꼭짓점마다 메시 정점 번호)를 주면 같은 정점을 하나로 합치고, 합친 정점마다의 메시 정점 번호를 kept에 담는다
  Shape build_shape(gpu::Device& device, const editor::Primitive& p, uint32_t usage = 0, const std::vector<uint32_t>* corners = nullptr,
                    std::vector<uint32_t>* kept = nullptr, std::vector<float>* copy = nullptr);
  // ---- 자동 묶기 (node_batches.cpp)
  static constexpr int kBatchLods = 3;
  static constexpr double kBatchCells[kBatchLods] = {0.1, 0.4, 1.6};  // LOD 단계의 칸 (m)
  struct Look {  // 재질 하나로 그리는 값
    std::string material;  // 재질 에셋 id. 비면 노드 값
    Vec4 tint, params_material, emissive;
    bool vertex_colors = false;
    bool cast = true;
    std::string key() const;
  };
  struct BatchMesh {  // 원래 모양과 줄인 것들. 줄인 것은 처음 쓸 때 만든다
    Shape lod[kBatchLods];
    int state[kBatchLods] = {};  // 0 아직, 1 있음, 2 앞 단계와 같음
    std::vector<uint32_t> from[kBatchLods];  // 합친 묶음: 줄인 삼각형 → 원래 삼각형 (선택 테두리)
  };
  struct BatchPiece {
    editor::NodeId id = 0;
    const editor::Primitive* src = nullptr;  // 합친 묶음: 원래 모양과 그 범위
    uint32_t first = 0, count = 0;
    uint32_t at = 0;                         // 합친 묶음: 첫 정점, 인스턴스 묶음: 인스턴스 번호
    xf::Affine rel;                          // 묶음 원점 기준
  };
  struct BatchGroup {  // 여러 번 되풀이되는 모양 하나 (묶음들이 같이 쓴다)
    std::string shape;
    const editor::Primitive* src = nullptr;
    std::vector<Look> looks;  // 슬롯마다
    double scale = 1;         // 가장 큰 크기 배율
    BatchMesh mesh;
  };
  struct Batch {
    DVec3 origin;              // 씬 좌표
    DVec3 center;              // 감싸는 구 (origin 기준)
    double radius = 0;
    editor::NodeId probe = 0;  // 이 묶음이 든 셀을 대신 묻는 노드
    uint32_t nodes = 0;
    int group = -1;            // 0 이상이면 인스턴스 묶음
    gpu::BufferHandle instances;
    Look look;                 // 합친 묶음
    Shape merged;
    BatchMesh mesh;
    bool damaged = false;      // 조각을 뺐다: 줄인 것은 쓰지 않는다
    std::vector<BatchPiece> pieces;
  };
  struct BatchRef {
    editor::NodeId id;
    uint32_t batch, piece;
  };
  bool update_batches(gpu::Device& device, const editor::Scene& scene, const NodeDrawOptions& options);
  void build_batches(gpu::Device& device, const editor::Scene& scene, const NodeDrawOptions& options);
  void clear_batches(gpu::Device& device);
  void unbatch(gpu::Device& device, editor::NodeId id);
  editor::Primitive batch_primitive(const Batch& b) const;
  // 카메라에서 어긋남이 pixels 화소보다 작은 가장 거친 모양과 그 단계 (0 원래)
  const Shape* batch_shape(gpu::Device& device, Batch& b, const Camera& camera, const NodeDrawOptions& options, double pixels, int* level);
  // 묶어 그리는 때인가: PBR 빛 보기에서만 (선·법선·LOD 색·컬링 보기는 노드마다 그린다)
  bool can_batch(const NodeDrawOptions& options) const {
    return options.target == scene::DrawTarget::HdrPbr && options.mode == 0 && !options.lod_colors && !options.cull_show && inst_pbr_.id &&
           inst_depth_pbr_.id && inst_visible_pbr_.id;
  }
  // 묶지 않은 노드를 지금 그리는 모양 (LOD 단계, 뼈대·천이면 굽은 모양)과 자리. 그릴 것이 없으면 거짓
  struct Drawn {
    const Shape* shape = nullptr;
    std::string name;
    xf::Affine world;
    int level = 0;
    bool skinned = false;
  };
  bool drawn_shape(gpu::Device& device, const editor::Scene& scene, const editor::Node& node, const Camera& camera,
                   const NodeDrawOptions& options, Drawn& out);
  static double max_scale(const xf::Affine& w);
  // ---- 선택 테두리 (node_outline.cpp)
  struct OutlineBatch {
    uint32_t batch = 0;
    std::vector<std::pair<uint32_t, uint32_t>> pieces;  // 조각 번호, 부품 번호·갈래
    xf::Box box;                                        // 고른 조각들을 감싼 것 (묶음 원점 기준)
    std::array<uint32_t, kBatchLods + 1> base{~0u, ~0u, ~0u, ~0u};  // 단계마다 번호 목록의 시작 (~0 아직)
  };
  uint32_t outline_codes(const OutlineBatch& o, int level);
  void clear_outline(gpu::Device& device);
  std::vector<OutlinePick> outline_picks_;
  std::vector<OutlineBatch> outline_batches_;
  std::vector<std::pair<editor::NodeId, uint32_t>> outline_loose_;  // 묶이지 않은 것
  std::vector<uint32_t> outline_codes_, outline_scratch_;
  std::optional<std::array<uint64_t, 3>> outline_key_;
  bool outline_dirty_ = false;
  gpu::BufferHandle outline_ids_, outline_uniforms_;
  size_t outline_ids_size_ = 0, outline_capacity_ = 0;
  uint64_t batch_builds_ = 0;  // 묶음을 버리거나 새로 지을 때마다 오른다
  bool sways_ = false;         // 마지막 prepare에서 바람에 흔들리는 노드를 그렸다
  // 그릴 노드들: 묶기를 쓰면 묶이지 않은 것만
  std::vector<const editor::Node*> draw_list(const editor::Scene& scene, bool batched) const;
  // ---- 반투명 차례 (node_blend.cpp)
  struct BlendPart {  // 노드의 재질 범위 하나
    const editor::Node* node = nullptr;
    const Shape* shape = nullptr;
    std::string name;
    xf::Affine world;
    bool skinned = false;
    uint32_t first = 0, count = 0;
  };
  struct BlendRest {  // 모양마다: 기본자세의 삼각형 가운데
    std::vector<std::array<float, 3>> centers;
    std::vector<uint16_t> bones;                       // 삼각형마다 가장 무거운 뼈
    std::vector<std::pair<uint32_t, xf::Box>> boxes;   // 재질 범위의 시작 → 상자
  };
  struct BlendSlot {
    gpu::BufferHandle indices;
    uint32_t count = 0;
    DVec3 eye;                 // 이 차례를 정한 눈 (모양 기준)
    uint64_t pose = ~0ull;
    uint32_t vertices = 0;
    uint64_t seen = 0;
  };
  const BlendRest& blend_rest(const editor::Node& node, const std::string& name, bool skinned);
  void blend_box(const BlendPart& part, DVec3* center, DVec3* size);
  // 눈(모양 기준)에서 먼 삼각형부터 늘어놓은 인덱스. 못 만들면 빈 것 (원래 차례로 그린다)
  gpu::BufferHandle blend_indices(gpu::Device& device, const BlendPart& part, const DVec3& eye);
  void drop_blend_slots(gpu::Device& device, bool all);
  std::map<std::string, BlendRest> blend_rest_;
  std::map<std::pair<editor::NodeId, uint32_t>, BlendSlot> blend_slots_;
  uint64_t blend_calls_ = 0;
  std::vector<uint32_t> blend_order_, blend_index_;
  std::vector<scene::BlendRun> blend_runs_;
  gpu::PipelineHandle blend_pbr_;  // fs_blend. 반투명이 처음 나올 때 만든다

  std::vector<Batch> batches_;
  std::vector<BatchGroup> groups_;
  std::vector<BatchRef> batch_refs_;            // id 차례
  std::set<editor::NodeId> loose_;              // 묶이지 않은 노드 (모양이 있는 것)
  std::map<editor::NodeId, size_t> parents_;    // 묶인 노드의 조상 → 자리·숨김 값의 해시
  std::map<std::string, int> batch_materials_;  // 쓰는 재질 → 상태 (0 없음, 1 묶을 수 있음, 2 못 묶음)
  uintptr_t batch_scene_ = 0;
  uint64_t batch_seen_ = 0, batch_mat_rev_ = 0;
  size_t batch_scene_size_ = 0;
  int batch_quiet_ = 0, batch_budget_ = 0;
  size_t batch_waiting_ = 0;                    // 묶음에서 빠져 다시 묶이기를 기다리는 노드
  size_t batched_nodes_ = 0, batch_draws_ = 0;
  gpu::PipelineHandle inst_pbr_, inst_depth_pbr_, inst_visible_pbr_;

  // 뼈대 메시: 정점은 기본자세로 한 번만 올리고, 계산 셰이더(skin.wgsl)가 뼈 행렬로 구운 정점을 노드마다의 버퍼에 쓴다.
  // 그 셰이더를 못 만들면(고친 셰이더 등) CPU에서 구워 버퍼를 다시 만든다.
  const Shape* skin_shape(gpu::Device& device, const editor::Scene& scene, editor::NodeId id);
  // 천·밧줄: 노드마다 정점 버퍼 하나를 두고 모습이 바뀐 때만 자리와 법선을 다시 올린다
  struct SoftSlot {
    std::string name;            // 모양 (크기·칸 수)
    Shape shape;
    std::vector<float> rows;     // 올린 정점의 사본
    std::vector<uint32_t> from;  // 올린 정점 → 모습의 정점
    uint64_t serial = 0;         // 0이면 처음 모습
    std::shared_ptr<gfx::RtMesh> rt[2];
    int rt_now = -1;
    uint64_t rt_serial = 0;
    const gfx::RtMesh* rt_rest = nullptr;
  };
  std::map<editor::NodeId, SoftSlot> softs_;
  const Shape* soft_shape(gpu::Device& device, const editor::Node& node, const std::string& name);
  const editor::SoftPose* soft_pose(const editor::Node& node) const;
  // 노드의 모양을 놓는 자리. 움직이는 천·밧줄은 점들이 이미 월드 자리라 옮기기만 한다
  xf::Affine place(const editor::Scene& scene, const editor::Node& node) const;
  struct SkinMesh {  // 메시 에셋마다 하나
    Shape rest;
    gpu::BufferHandle bones;
    // 표정(모프)이 있는 메시: 올린 정점 그대로의 사본과, 메시 정점마다 올린 정점 번호
    std::vector<float> base;
    std::vector<std::vector<uint32_t>> users;
    const editor::MeshAsset* asset = nullptr;
    std::vector<xf::Box> reach;  // 뼈마다 그 뼈를 따르는 정점의 상자 (기본자세). 마지막은 무게 없는 정점
  };
  struct SkinSlot {
    Shape shape;
    const SkinMesh* mesh = nullptr;  // 있으면 GPU가 굽는다
    editor::anim::SkinRig rig;
    std::vector<xf::Affine> mats, last;
    uint64_t bakes = 0;  // 구울 때마다 오른다
    // 표정: 무게가 있는 노드만 제 기본자세 버퍼를 하나 갖고, 바뀐 때 움직이는 정점만 다시 올린다
    gpu::BufferHandle face;
    std::vector<float> morph, morph_last;
    uint64_t revision = ~0ull;
    uintptr_t scene = 0;
    editor::Primitive pose;  // 굽은 삼각형 (그리기와 광선이 같이 쓴다)
    uint64_t pose_revision = ~0ull;
    uintptr_t pose_scene = 0;
    // 광선: 자세마다 번갈아 쓰는 메시 둘 (앞 프레임 것은 RtScene이 잡고 있다)
    std::shared_ptr<gfx::RtMesh> rt[2];
    int rt_now = -1;
    uint64_t rt_revision = ~0ull;
    const gfx::RtMesh* rt_rest = nullptr;
    std::vector<float> rt_morph, rt_morph_last;
    std::vector<xf::Affine> rt_mats, rt_last;  // 광선 메시에 든 자세 (다른 노드만 고쳤으면 다시 맞추지 않는다)
  };
  // 지금 자세의 삼각형 (씬이 바뀔 때만 다시 굽는다). 뼈대가 없으면 nullptr
  const editor::Primitive* skin_pose(const editor::Scene& scene, editor::NodeId id);
  std::map<editor::NodeId, SkinSlot> skins_;
  const SkinMesh* skin_mesh(gpu::Device& device, const std::string& asset);
  // 자세가 바뀐 뼈대 메시를 모아 한 번에 굽는다 (이미 그려 본 노드들). 씬이 그대로면 아무것도 안 한다
  void update_skins(gpu::Device& device, const editor::Scene& scene);
  void write_face(gpu::Device& device, SkinSlot& s);
  void run_skins(gpu::Device& device, std::span<SkinSlot* const> slots);
  std::map<std::string, SkinMesh> skin_meshes_;
  gpu::PipelineHandle skin_pipeline_;
  gpu::BufferHandle skin_palette_, skin_uniforms_;
  size_t skin_palette_size_ = 0, skin_uniform_size_ = 0;
  uint64_t skins_seen_ = ~0ull;
  uintptr_t skins_scene_ = 0;
  std::vector<float> skin_rows_;
  std::vector<uint8_t> skin_blocks_;
  std::vector<SkinSlot*> skin_work_;
  std::vector<gpu::Dispatch> skin_runs_;
  std::vector<std::array<float, 3>> rt_corners_;  // 굽은 꼭짓점 (다시 쓰는 자리)
  struct Decal {
    gpu::BufferHandle vertices;
    uint32_t count = 0;
    DVec3 origin;  // 정점은 이 자리 기준 (float 정밀도)
  };
  void rebuild_decals(gpu::Device& device, const editor::Scene& scene, const NodeDrawOptions& options);
  void clear_decals(gpu::Device& device);

  gpu::PipelineHandle pipeline_;     // RGBA8, mesh
  gpu::PipelineHandle hdr_classic_;  // RGBA16F, mesh
  gpu::PipelineHandle hdr_pbr_;      // RGBA16F, material (재질 그림·UV)
  size_t depth_draws_ = 0;
  size_t glass_tail_ = 0;
  // 광선 코드를 뺀 판(material_raster): SceneLighting::rays가 거짓인 화면에 hdr_pbr_·inst_pbr_·refract_pbr_·blend_pbr_·glass_pbr_ 대신 쓴다. 그림은 같다.
  // opaque는 오려 낼 것도 자를 것도 없는 면에 (fs_opaque: discard가 없다)
  struct RasterPipelines {
    gpu::PipelineHandle main, opaque, inst, inst_opaque, glass;
    gpu::PipelineHandle refract, blend;  // 처음 나올 때 만든다
  } raster_;
  bool make_raster(gpu::Device& device, const gpu::ShaderBlob* shader);
  gpu::PipelineHandle depth_pbr_, visible_pbr_;  // 깊이만 먼저(fs_depth), 그 깊이와 같은 화소만 (둘 다 있어야 쓴다)
  // 눈 깊이가 있는 프레임(SceneLighting::snow_relief)에 hdr_pbr_·visible_pbr_·decal_pbr_·glass_pbr_·inst_* 대신 쓴다. 처음 쓸 때 만든다
  struct SnowPipelines {
    gpu::PipelineHandle main, visible, decal, glass, inst, inst_visible;
    gpu::PipelineHandle refract;  // 굴절하는 유리가 처음 나올 때 만든다
    gpu::PipelineHandle blend;    // 반투명이 처음 나올 때 만든다
  } snow_;
  void make_snow(gpu::Device& device, const gpu::ShaderBlob* shader);
  gpu::PipelineHandle decal_ldr_, decal_classic_, decal_pbr_, glass_pbr_, tint_pbr_, refract_pbr_;  // 데칼: 깊이 쓰기 없이 Over 섞기 (fs_decal)
  std::map<editor::NodeId, Decal> decals_;
  uint64_t decal_key_[3] = {~0ull, ~0ull, ~0ull};  // 씬 revision, 바깥 표면 revision, 씬 주소
  size_t decal_draws_ = 0, decal_triangles_ = 0;
  std::array<size_t, 5> lod_draws_{};
  scene::CullCount culled_;
  gpu::BufferHandle uniforms_;
  size_t capacity_ = 0;  // 유니폼 칸 수
  std::map<std::string, Shape> shapes_;
  std::map<std::string, std::shared_ptr<const gfx::RtMesh>> rt_meshes_;  // (모양, 재질) 열쇠마다 BVH
  struct RtThumb {  // 레이트레이싱 바탕색을 읽는 작은 그림 (선형 RGB와 덮임 알파, 64×64 이하)
    uint32_t w = 0, h = 0;
    std::vector<float> rgb;
    std::vector<float> alpha;
    std::array<float, 3> average{1, 1, 1};
  };
  std::map<std::string, RtThumb> rt_thumbs_;
  gfx::RtAtlas rt_atlas_;  // 광선 그림 아틀라스 (경로 추적·GI가 닿은 곳 그림 색)
  // orm이면 path는 orm_files 열쇠이고 값을 선형 그대로 읽는다
  const RtThumb& rt_thumb(const std::string& path, bool orm = false);
  std::vector<uint8_t> staging_;
  TextureCache textures_;
};

}  // namespace prism::viewer
