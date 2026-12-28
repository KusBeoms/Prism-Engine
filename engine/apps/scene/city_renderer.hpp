// 도시 그리기: 표본 도시를 GPU에 한 번 올려 두고, 카메라가 바뀔 때마다 다시 그린다.
// 장면 검사(C1-3)와 뷰어 창·캔버스(C1-4)가 같이 쓴다. 그래서 창과 캔버스에 같은 그림이 나온다.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "city_view.hpp"
#include "prism/gfx/culling.hpp"
#include "prism/gfx/lights.hpp"
#include "prism/gfx/local_shadows.hpp"
#include "prism/gfx/raytrace.hpp"
#include "prism/gpu/device.hpp"
#include "prism/math.hpp"
#include "prism/world/camera.hpp"

namespace prism::scene {

// shaders/pbr.wgsl의 Uniforms와 같은 배치(224바이트). 앞 176바이트는 shaders/mesh.wgsl과 같다(mesh는 뒤를 읽지 않는다).
struct MeshUniforms {
  Mat4 view_proj;
  Mat4 model;
  Vec4 sun_dir;    // xyz 방향, w 세기 (classic)
  Vec4 tint;       // xyz 곱할 색, w 하늘빛 세기 (classic)
  Vec4 params;     // x 보기 방식(0 빛, 1 빛 없이, 2 선, 3 법선), y 1이면 정점색 대신 tint만
  Vec4 sun_color{3, 2.9f, 2.7f, 1};  // PBR: rgb 해 복사 휘도, w 환경광 세기
  Vec4 material{0.8f, 0, 0.5f, 0};   // PBR: x 거칠기, y 금속도, z 비금속 반사율(0.5 → f0 0.04)
  Vec4 emissive{0, 0, 0, 0};         // PBR: rgb 스스로 내는 빛(선형)
};
static_assert(sizeof(MeshUniforms) == 224 && sizeof(MeshUniforms) <= gpu::kUniformAlign);

// 어디에 어떻게 그리나: 예전 RGBA8 화면(classic, 셰이더 그대로), HDR 장면 타깃(RGBA16F)에 classic 셰이더, HDR에 PBR
enum class DrawTarget { Ldr = 0, HdrClassic = 1, HdrPbr = 2 };

// 위치·법선·색(float 3개씩) 정점을 쓰는 메시 파이프라인(뒷면 컬링, reverse-Z 깊이)
// shader가 nullptr이면 빌드에 넣은 셰이더(Ldr·HdrClassic은 mesh, HdrPbr는 pbr)
gpu::PipelineDesc mesh_pipeline_desc(const gpu::ShaderBlob* shader = nullptr, DrawTarget target = DrawTarget::Ldr);

// 도시가 놓이는 월드 위치. 원점에서 4000 km 떨어져 있다(카메라 상대 렌더링 검사).
inline const DVec3 kCityBase{4'000'000.0, 0.0, -4'000'000.0};
inline constexpr float kSkyClear[4] = {0.45f, 0.60f, 0.85f, 1.0f};

// 도시 주위를 도는 카메라. 각도는 도, 거리는 미터. 목표점은 kCityBase에서 잰 오프셋.
struct OrbitCamera {
  double yaw = 40.2;     // +z에서 +x 쪽으로 돈 각도
  double pitch = 29.3;   // 땅에서 올려다본 각도(위에서 내려다봄)
  double distance = 337.6;
  DVec3 target{-15, 0, -10};
  float fov_deg = 55.0f;

  Camera camera() const;
  // 마우스 끌기(픽셀)와 휠(눈금)로 움직인다. 각도와 거리는 알맞은 범위로 묶는다.
  void orbit(double dx_px, double dy_px);
  void zoom(double wheel_steps);
  void pan(double dx_px, double dy_px, double viewport_height_px);
};

// 도시와 에디터 노드가 같이 쓰는 해 방향(xyz)과 세기(w) (classic)
inline constexpr Vec4 kCitySun{0.45f, 0.80f, 0.40f, 0.9f};

// 프레임 빛 블록 (PBR 셰이더 binding 8, pbr.wgsl·material.wgsl의 Frame과 같은 배치):
// 광원(가까우면서 센 것부터 gfx::kMaxFrameLights개), 하늘 광원 색, 해 그림자 단계(C3a 183·223)
struct FrameLightBlock {
  float info[4]{0, 0, 0, 0};    // x 광원 수, y 그림자 단계 수(0 끔), z 그림자 세기(0..1), w 아틀라스 한 칸 크기(px)
  float splits[4]{0, 0, 0, 0};  // 단계마다 끝 거리(m, 카메라에서)
  float texel[4]{0, 0, 0, 0};   // 단계마다 그림자 텍셀 하나의 월드 크기(m) (법선 쪽으로 밀어 여드름을 막는다)
  float sky[4]{1, 1, 1, 0};     // rgb 하늘 환경광에 곱하는 색 (하늘 광원), w 1이면 해가 그림자 단계를 쓴다
  // 프로브 GI (C4 186): 0 xyz 첫 프로브(카메라 상대), w 켬 / 1 xyz 축마다 수, w 세기 / 2 xyz 간격(m), w 법선 밀기(m)
  float probe0[4]{0, 0, 0, 0};
  float probe1[4]{2, 2, 2, 1};
  float probe2[4]{1, 1, 1, 0};
  // 레이트레이싱 (C6): 0 x 켬 비트(1 해 그림자, 2 반사, 4 가림, 8 픽셀 GI, 16 광원 그림자), y 반사 거리(m), z 해 원반 반각(rad), w 프레임 번호(잡음)
  //                   1 x 가림 반지름(m), y 가림 광선 수, z 반사하는 거칠기 한계
  float rt0[4]{0, 0, 0, 0};
  float rt1[4]{2, 2, 0.5f, 0};
  Mat4 cascades[4];             // 카메라 상대 위치 → (아틀라스 x·y 픽셀, 깊이 0..1 해에 가까울수록 큼)
  gfx::PackedLight lights[gfx::kMaxFrameLights];
  // 반사 (자연현상 4R)
  Mat4 refl_view_proj;               // 카메라 상대 지금 자리 → 앞 프레임 장면 클립 (화면 반사)
  float refl0[4]{0, 24, 0.35f, 0.5f};  // x 화면 반사 켬, y 걸음 수, z 거칠기 한계, w 걸음 길이에 더하는 두께 비율
  float refl1[4]{0, 0, 0, 0};        // xy 장면 크기(px), z 평면 반사 켬
  float refl2[4]{0, 0, 0, 0};        // xyz 눈 이동 (지금 눈 - 앞 눈)
  float clip[4]{0, 0, 0, 0};         // 반사 그리기에서 버릴 면 (xyz 0이면 끔)
  float refl3[4]{0, 0, 0, 0};        // x 화면 반사 잡음 씨앗
  // 젖음 (자연현상 5단계)
  float wet[4]{0, 0, 0.33f, 0};      // x 젖음, y 웅덩이 물 높이, z 1/웅덩이 크기(1/m), w 내리는 것 세기 (물결)
  float wet2[4]{0, 0, 0, 0};         // xz 눈 자리 (웅덩이 되풀이 길이로 접음, m), w 시각 (초, 물결)
  // 눈·바람 (자연현상 6단계)
  float snow[4]{0, 0, 0, 0};         // x 눈 덮임, yz 연기 그림자 지도 밀기(m), w 1/그 지도 한 변(0이면 끔)
  float wind[4]{0, 0, 0, 0};         // xyz 땅 가까운 바람 (m/s), w 시각 (초, 흔들림)
  // 물 (자연현상 7단계): 바다 밑 면의 물빛 무늬
  float water[4]{0, 0, 0, 0};        // x 바다 수면 높이 (카메라 상대, m), y 바다 있음, z 시각 (초), w 물빛 무늬 세기
  float water2[4]{0, 0, 0, 0};       // xy 눈 xz (1024 m로 접음), z 해빛이 1 m에 줄어드는 정도
  // 구름 그림자 (gfx/cloud_shadow.hpp): 지도 값은 이미 고르게 줄인 해빛에 곱할 비율이다
  float cloud0[4]{0, 0, 0, 1};       // xy 해 xz / 해 y, z 1/지도 한 변(1/m, 0이면 끔), w 구름 위의 비율
  float cloud1[4]{0, 0, 0, 0};       // xy 칸 맞춤 밀기(m), z 구름 밑면 (카메라 상대, m), w 1/구름 두께(1/m)
  // 비 가림 (gfx/rain_cover.hpp): 떨어지는 쪽으로 기울인 위에서 본 깊이 지도
  float rain0[4]{0, 0, 0, 0};        // xy 높이 1 m에 밀리는 길이, z 1/지도 한 변(1/m, 0이면 끔), w 깊이 1까지의 높이(m)
  float rain1[4]{0, 0, 0, 0};        // xy 칸 맞춤 밀기(m), z 깊이 0의 높이 (카메라 상대, m)
  // 점·스포트·면광 그림자 칸 (gfx/local_shadows.hpp): 광원의 shape[3]번부터 큐브 면 여섯.
  // xy 아틀라스 자리(px), z 크기(px, 0이면 그 면은 없음), w cot(반각)
  float local_tiles[gfx::kMaxLocalShadows * gfx::kLocalShadowFaces][4]{};
  float snow2[4]{0, 0, 0, 0};        // 눈 위 자국: xy 자국 지도 밀기(m), z 1/그 지도 한 변(0이면 끔), w 눈 깊이(m)
  // 안개 (안개 패스와 같은 값): 안개 뒤에 그리는 반투명·유리가 제 거리만큼 스스로 섞는다 (material.wgsl의 fog_part)
  float fog_sun[4]{0, 0, 0, 0};      // rgb 해 직사광, w 가장 짙은 가림
  float fog_ambient[4]{0, 0, 0, 0};  // rgb 하늘빛 평균 휘도, w 거리 안개 시작(m)
  float fog_albedo[4]{0, 0, 0, 0};   // rgb 안개 색, w 안개 켜짐
  float fog_dens[4]{0, 0, 0, 1};     // x 거리 소광, y 높이 소광(1/m), z 눈 높이 - 기준 높이(m), w 높이 눈금(m)
  float fog_aerial[4]{0, 0, 0, 0};   // rgb 공기 소광(1/m), w HG g
};
static_assert(sizeof(FrameLightBlock) <= gpu::kMaxFrameUniform);

// 장면 빛: 해 방향과 PBR 해 휘도·환경광. 도시와 노드가 같이 쓴다. PBR일 때 env·dfg·shadow 텍스처와 frame 블록이 있어야 한다.
struct SceneLighting {
  Vec4 sun_dir = kCitySun;
  Vec4 sun_color{3, 2.9f, 2.7f, 1};  // rgb 해 복사 휘도, w 환경광 세기
  gpu::TextureHandle env;            // 하늘 환경 텍스처 (gfx::kEnvSize × kEnvHeight, RGBA16F)
  gpu::TextureHandle dfg;            // DFG LUT (RGBA16F)
  gpu::TextureHandle shadow;         // 해 그림자 아틀라스 (RGBA16F, r+g/1024 = 깊이). 그림자를 끄면 1×1
  gpu::BufferHandle frame;           // FrameLightBlock
  gpu::TextureHandle probes;         // 프로브 조도 SH (RGBA16F, 가로 9·nx, 세로 ny·nz). 끄면 1×1 (C4 186)
  gpu::BufferHandle rt[gpu::kStorageBuffers];  // 레이트레이싱 BVH (C6): 마디·삼각형·위층. 끄면 빈 BVH
  gpu::AccelHandle accel;            // 하드웨어 광선 질의의 위층 (RtAccel). 비면 셰이더가 BVH를 직접 돈다
  gpu::TextureHandle prev_scene;     // 앞 프레임 HDR 장면 (화면 반사). 끄면 1×1
  gpu::TextureHandle planar;         // 평면 반사 그림 (거울 하나). 끄면 1×1
  gpu::TextureHandle clouds;         // 구름 그림자 지도. 끄면 1×1 (frame.cloud0.z = 0이라 읽지 않는다)
  gpu::TextureHandle rain;           // 비 가림 깊이 지도 (r+g/1024). 끄면 1×1 (frame.rain0.z = 0이라 읽지 않는다)
  gpu::TextureHandle atlas;          // 광선 그림 아틀라스 (gfx::RtAtlas): 광선이 잎 그림의 빈 곳을 지나간다. 끄면 1×1
  gpu::TextureHandle behind;         // 유리 뒤 장면 복사본 (굴절). 없으면 유리는 꺾지 않고 섞는다
  bool rays = false;                 // 이 프레임에 광선을 쏜다 (frame.rt0.x > 0). 아니면 광선 코드를 뺀 셰이더(<이름>_raster)로 그린다
  bool clip = false;                 // 자르는 면이 있다 (frame.clip, 평면 반사). 아니면 discard가 없는 fs_opaque로 그린다
  bool snow_relief = false;          // 이 프레임에 눈 깊이가 있다 (frame.snow2.w > 0): 눈용 파이프라인(fs_*snow)으로 그린다
  // PBR 그리기 하나에 프레임 블록과 BVH를 묶는다
  void bind(gpu::Draw& d) const {
    d.frame_uniforms = frame;
    for (uint32_t i = 0; i < gpu::kStorageBuffers; ++i) d.storage[i] = rt[i];
    d.accel = accel;
  }
};

// 인스턴스마다 3×4 행렬(행 우선)을 location 5~7에: material.wgsl·shadow.wgsl의 vs_instanced
inline gpu::InstanceLayout instance_layout() {
  gpu::InstanceLayout l;
  l.stride = 48;
  l.attribute_count = 3;
  for (uint32_t i = 0; i < 3; ++i) l.attributes[i] = {5 + i, gpu::VertexFormat::Float32x4, i * 16};
  return l;
}

// 그림자를 드리우는 것 하나 (C3a 183): 정점 버퍼의 위치(location 0, 앞 12바이트)만 쓴다.
struct ShadowCaster {
  gpu::BufferHandle vertices;
  gpu::BufferHandle indices;  // 없으면 정점 순서대로
  uint32_t count = 0;         // 정점 수, 또는 인덱스 수
  uint32_t first = 0;         // 인덱스 시작
  uint32_t stride = 36;       // 36 (도시) 또는 44 (노드, UV 포함)
  Mat4 model;                 // 카메라 상대 모델 행렬
  Vec3 center;                // 감싸는 구 (카메라 상대)
  float radius = 0;
  // 오려 낸 재질(잎·철망)이면 바탕색 그림. 알파가 cutoff보다 작은 곳은 그림자를 드리우지 않는다 (stride 44만)
  gpu::TextureHandle cutout;
  float cutoff = 0;
  float uv_scale[2]{1, 1};
  // 색유리면 빛에 곱할 색 (w 1이면 유리. cutout은 그 바탕색 그림이나 흰 그림)
  Vec4 glass{0, 0, 0, 0};
  // 반투명(섞기)이면 불투명도 (0이면 유리). glass 대신 그림 알파 × 이 값만큼 빛을 줄인다
  float opacity = 0;
  // 같은 메시를 여러 곳에 (자동 묶기): 인스턴스마다 3×4 행렬 (48바이트, stride 44만). 없으면 한 번
  gpu::BufferHandle instance_data;
  uint32_t instances = 1;
};

// 도시 그리기 방식: 에디터 보기(빛·빛 없이·선·법선)와 도시를 숨길지
struct CityDrawOptions {
  int mode = 0;         // 0 빛, 1 빛 없이, 2 선, 3 법선
  bool city = true;     // 거짓이면 하늘만 (선택만 보기)
  bool clip = false;    // 참이면 clip_rect(픽셀) 밖은 그리지 않는다 (3D 뷰 자리)
  gpu::Rect clip_rect;
  DrawTarget target = DrawTarget::Ldr;
  SceneLighting light;
  bool load = false;    // 참이면 색을 지우지 않는다 (하늘을 먼저 그린 HDR 장면)
  float clear_alpha = 1;   // 지울 때 알파 (HDR 장면은 하늘까지의 거리)
  bool keep_depth = true;  // 거짓이면 이 패스 뒤에 깊이를 읽지 않는다 (반사·프로브)
  const char* label = "prism.city/cells";  // 하늘·노드와 한 패스로 그리면 그 이름으로 (정적 문자열)
  // 월드 셀 LOD (C3c-2, 289·427)
  struct Lod {
    bool colors = false;  // 참이면 칸을 LOD 색으로 빛 없이 (0 초록, 1 노랑, 2 주황)
    // 도시 칸의 LOD: -1이면 그리지 않는다(합친 메시가 대신 그린다). 비면 모두 0.
    std::function<int(const city::CellKey&)> city_cell;
    // 합친 메시 셀(월드 셀 x·z)을 그릴 단계: 0 아니오, 1 LOD 1, 2 LOD 2. 비면 그리지 않는다.
    std::function<int(int64_t, int64_t)> hlod;
  } lod;
  // 컬링 (C3c-3 429): culler가 있으면 시야 밖·가려진 칸을 뺀다. show면 빼지 않고 색으로 그린다 (빨강 시야 밖, 파랑 가려짐).
  struct Cull {
    const gfx::Culler* culler = nullptr;
    bool show = false;
  } cull;
};

// 컬링 수 (지난 그리기)
struct CullCount {
  uint32_t tested = 0, frustum = 0, occluded = 0;
};
// 컬링 보기 색 (빛 없이): 시야 밖, 가려짐
inline constexpr Vec4 kCullFrustumColor{0.95f, 0.2f, 0.2f, 0.6f};
inline constexpr Vec4 kCullOccludedColor{0.25f, 0.45f, 1.0f, 0.6f};

// 월드 셀 하나의 합친 메시 (편집 좌표 정점). serial이 바뀌면 다시 올린다.
struct HlodSource {
  const std::vector<city::PreviewVertex>* lod1 = nullptr;
  const std::vector<city::PreviewVertex>* lod2 = nullptr;
  uint64_t serial = 0;
};

class CityRenderer {
public:
  // 도시를 짓고 GPU에 올린다. 실패하면 false와 이유.
  bool init(gpu::Device& device, std::string* error);
  // color(RGBA8)·depth(Depth32Float) 타깃에 그린다. 둘은 크기가 같아야 한다.
  // extra: 같은 패스(같은 깊이)에 이어 그릴 것(에디터 노드), before: 먼저 그릴 것(하늘). 유니폼은 그리는 쪽이 채운다.
  void draw(gpu::Device& device, gpu::TextureHandle color, gpu::TextureHandle depth, uint32_t width, uint32_t height,
            const Camera& camera, const CityDrawOptions& options = {}, std::span<const gpu::Draw> extra = {},
            std::span<const gpu::Draw> before = {});
  const CityMesh& mesh() const { return mesh_; }
  // 편집하는 도시로 바꾼다: 칸(셀)마다 해시를 비교해 바뀌었거나 새로 생긴 칸만 GPU에 다시 올리고, 사라진 칸은 지운다.
  // 한 번 부르면 그다음부터는 처음 지은 표본 메시 대신 칸들을 그린다. 다시 올린 칸 수를 돌려준다.
  // keep이 있으면 거짓인 칸(내린 월드 셀)은 GPU에서 내린다. 다시 참이 되면 올린다.
  size_t sync(gpu::Device& device, const std::map<city::CellKey, city::PreviewCell>& cells,
              const std::function<bool(const city::CellKey&)>& keep = {});
  bool synced() const { return synced_; }
  // 합친 메시(HLOD)를 맞춘다: 없어진 셀은 내리고, serial이 바뀐 셀은 다시 올린다. 다시 올린 셀 수.
  size_t sync_hlod(gpu::Device& device, const std::map<std::pair<int64_t, int64_t>, HlodSource>& cells);
  size_t hlod_count() const { return hlod_.size(); }
  // 마지막 draw에서 합친 메시로 그린 셀 수와 건너뛴 도시 칸 수
  size_t hlod_drawn() const { return hlod_drawn_; }
  size_t cells_skipped() const { return cells_skipped_; }
  // 마지막 draw의 컬링 수 (도시 칸·합친 메시)
  const CullCount& culled() const { return culled_; }
  // 그림자를 드리우는 칸들 (카메라 상대). 표본 메시면 하나.
  void shadow_casters(const Camera& camera, std::vector<ShadowCaster>& out) const;
  // 레이트레이싱 인스턴스 (C6, 카메라 상대): 칸마다 BVH 하나. 처음 쓸 때 칸 BVH를 짓고, 그 뒤에는 바뀐 칸만 다시 짓는다
  // (래스터만 쓰면 짓지도 들고 있지도 않는다). cells는 sync에 준 칸들이고, 해시가 다른 칸은 건너뛴다.
  void rt_instances(const Camera& camera, const std::map<city::CellKey, city::PreviewCell>* cells,
                    std::vector<gfx::RtInstance>& out);
  size_t cell_count() const { return cells_.size(); }
  size_t triangle_count() const;  // 지금 그리는 삼각형 수
  // GPU에 올린 정점 바이트 (424): 도시 칸(처음 표본 메시 포함), 합친 메시
  uint64_t city_bytes() const;
  uint64_t hlod_bytes() const;
  // 셰이더를 바꾼다 (셰이더 고쳐 보기). name은 "mesh"(classic) 또는 "pbr".
  // 파이프라인을 못 만들면 앞의 것을 두고 false와 이유.
  bool set_shader(gpu::Device& device, const std::string& name, const gpu::ShaderBlob& shader, std::string* error);

private:
  struct GpuCell {
    uint64_t hash = 0;
    gpu::BufferHandle vertices;
    uint32_t count = 0;
    bool ready = false;
    DVec3 center;  // 감싸는 구 (kCityBase 기준)
    double radius = 0;
    std::shared_ptr<const gfx::RtMesh> rt;  // 레이트레이싱 BVH (kCityBase 기준)
  };
  CityMesh mesh_;
  std::shared_ptr<const gfx::RtMesh> rt_mesh_;  // 표본 메시의 BVH (처음 부를 때 짓는다)
  DVec3 mesh_center_;  // 표본 메시를 감싸는 구
  double mesh_radius_ = 0;
  std::map<city::CellKey, GpuCell> cells_;
  struct GpuHlod {
    uint64_t serial = 0;
    gpu::BufferHandle lod[2];
    uint32_t count[2]{0, 0};
    DVec3 center;  // 감싸는 구 (kCityBase 기준)
    double radius = 0;
  };
  std::map<std::pair<int64_t, int64_t>, GpuHlod> hlod_;
  size_t hlod_drawn_ = 0, cells_skipped_ = 0;
  CullCount culled_;
  bool synced_ = false;
  gpu::PipelineHandle pipeline_;      // RGBA8, mesh
  gpu::PipelineHandle hdr_classic_;   // RGBA16F, mesh
  gpu::PipelineHandle hdr_pbr_;       // RGBA16F, pbr
  gpu::PipelineHandle opaque_pbr_;    // 같은 그림을 내는 래스터 판의 fs_opaque: 광선도 자르는 면도 없는 화면
  gpu::PipelineHandle snow_pbr_;      // 같은 것에 눈 깊이·자국 (fs_snow). 눈 깊이를 처음 쓸 때 만든다
  gpu::BufferHandle vertices_;
  gpu::BufferHandle uniforms_;
};

// 하늘(kSkyClear)이 아닌 픽셀 비율(0~100). 뷰어 검사가 도시가 그려졌는지 본다.
int covered_percent(std::span<const uint8_t> rgba);

// 창이나 캔버스 크기에 맞춰 색·깊이 타깃을 다시 만든다.
struct RenderTargets {
  gpu::TextureHandle color, depth;
  uint32_t width = 0, height = 0;
  // 크기가 그대로면 아무것도 안 한다. 실패하면 false.
  bool ensure(gpu::Device& device, uint32_t w, uint32_t h);
};

}  // namespace prism::scene
