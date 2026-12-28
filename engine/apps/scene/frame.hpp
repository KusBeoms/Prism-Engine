// 한 프레임 그리기 (C2 렌더 경로): 3D 뷰를 HDR 장면 타깃에 그리고 후처리해 화면 그림의 뷰 자리에 낸다.
//   1. 하늘 → 도시 칸들 → 불투명한 에디터 노드를 한 패스로 (HDR 타깃, 깊이 지움)        prism.render/scene
//      하늘은 PBR 경로면 환경광과 같은 하늘(간단·물리·그림) + 구름, classic이면 예전 하늘색으로 지우기.
//      밤하늘·무지개·오로라가 보이면 하늘과 그것만 따로 먼저 그린다                      prism.render/sky, night_sky
//   2½. 평면 반사 (켜면): 거울 하나를 반사 카메라로 하늘·도시·노드를 먼저 그린다           prism.render/reflections
//   3⅑. 선택 테두리의 가면 (고른 것이 있으면): 고른 부품을 번호로                        prism.editor/outline
//   3¼. 입자 (계산으로 움직이고 네모로 그린다)                                        prism.fx/particles
//   3⅕. 화면 반사용으로 장면을 남긴다 (다음 프레임이 읽는다): 뒤에 더 그릴 것이 없으면
//       그림 둘을 맞바꾸고, 비·번개·반투명이 이 장면 위에 더 그리면 복사한다              prism.render/reflections
//   3¼'. 비·진눈깨비·눈 (내리는 것 세기 > 0)                                          prism.render/precip
//   3⅓. 볼륨 구름 (켜면, PBR·원근·빛 보기만): 반 해상도 진행 → 장면에 합치기         prism.render/clouds
//   3½. 안개·공기 원근 (켜면, PBR·원근·빛 보기만)                                        prism.render/fog
//   3¾'. 반투명 재질과 유리 (반투명이 있을 때만): 먼 것부터 섞는다. 안개는 셰이더가 제 거리만큼    prism.render/blend
//   4. TAA (켜면, 원근만)                                                                prism.post/taa
//   5. 블룸 다운·업 사슬                                                                 prism.post/bloom
//   6. 자동 노출 (log 휘도 64×64 → 1×1, 적응)                                           prism.post/exposure
//   7. 합치기: 블룸 → 노출 → 톤매핑 → sRGB                                              prism.post/composite
//   8. FXAA (켜면) → 화면 그림의 뷰 자리                                                 prism.post/fxaa
//   9. 선택 테두리 (고른 것이 있으면): 다 그린 그림 위에 선만                             prism.editor/outline
// 패스 이름의 '/' 앞이 그 일을 맡은 플러그인 이름이다(플러그인별 GPU 시간이 이것으로 묶는다).
// classic 경로(품질 low)는 예전 화면과 같은 그림을 낸다: 톤매핑·sRGB 없이 선형 값을 그대로.
#pragma once

#include <array>
#include <chrono>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "city_renderer.hpp"
#include "clouds.hpp"
#include "particles.hpp"
#include "lightning.hpp"
#include "prism/gfx/snow_tracks.hpp"
#include "precip.hpp"
#include "rt_accel.hpp"
#include "fx.hpp"
#include "night_sky.hpp"
#include "outline.hpp"
#include "water.hpp"
#include "prism/gfx/atmosphere.hpp"
#include "prism/gfx/probes.hpp"
#include "prism/gfx/raytrace.hpp"
#include "prism/gfx/render_settings.hpp"
#include "prism/gfx/sky.hpp"
#include "prism/gpu/device.hpp"
#include "prism/world/camera.hpp"

namespace prism::scene {

// 반투명 재질이 있는 프레임의 뒤쪽 그리기 하나 (노드의 재질 범위 하나, 먼 것부터)
struct BlendRun {
  uint32_t first = 0, count = 0;  // extra가 돌려준 목록에서
  float dist = 0;                 // 눈에서 가운데까지 (m): 입자와 차례를 맞춘다
  bool copy = false;              // 뒤 장면 복사본을 읽는 유리
  bool under = false;             // 물 밑
};

// 에디터 노드 같은 덧그림: 카메라·비율·타깃·빛을 받아 그리기 목록을 만든다(유니폼도 올린다).
using ExtraDraws = std::function<std::vector<gpu::Draw>(const Camera& camera, float aspect, DrawTarget target,
                                                         const SceneLighting& light)>;

// 프로브 GI 볼륨 (C4 186): 켜면 격자 점마다 큐브 면 6장을 그려 조도 SH로 굽는다 (프레임마다 몇 개씩).
// 다 구우면 셰이더가 볼륨 안에서 하늘 조도 대신 쓴다. 굽는 동안에는 앞에 구운 것을 그대로 쓴다.
struct ProbeVolumeInput {
  bool on = false;
  DVec3 origin;                            // 첫 프로브 (월드, camera.eye와 같은 공간)
  std::array<int, 3> counts{2, 2, 2};      // 축마다 프로브 수 (2..32)
  std::array<double, 3> spacing{1, 1, 1};  // 간격 (m)
  double intensity = 1;                    // 조도에 곱한다
  double normal_bias = 0.5;                // 법선 쪽으로 밀어 읽는 거리 (m, 벽 뒤 프로브가 새는 것을 줄인다)
  int per_frame = 4;                       // 한 프레임에 굽는 프로브 수 (1..8)
  uint64_t request = 0;                    // 바뀌면 다시 굽는다 (다시 굽기 명령)
};

// 평면 반사 거울 하나 (자연현상 4R): 월드 자리. 노드 그리기가 material.w = id + 1로 이 거울임을 알린다.
struct PlanarMirror {
  DVec3 point;          // 거울 면 위 한 점 (가운데)
  Vec3 normal{0, 0, 1};  // 비추는 쪽 (정규화)
  float radius = 1;     // 감싸는 구 반지름 (m)
  Vec3 half_u, half_v;  // 판의 반 가로·반 세로 (월드, m). 0이면 radius로 어림한다
  int id = 0;           // 노드 id (그리기의 material.w = id + 1)
};

struct FrameInput {
  // 3D 뷰 카메라. NDC 옮기기(ndc_*)는 무시한다: 뷰 크기 내부 타깃에 그린 뒤 뷰 자리에 낸다.
  Camera camera;
  gpu::TextureHandle output;    // 화면 그림 (RGBA8)
  uint32_t output_width = 0, output_height = 0;
  gpu::Rect view;               // 화면 그림 안 3D 뷰 자리(픽셀)
  bool clear_output = true;     // 참이면 뷰 밖을 예전 하늘색으로 지운다
  float dt = 1.0f / 60.0f;      // 지난 프레임부터 흐른 초 (자동 노출 적응)
  gfx::RenderSettings look;     // 장면의 그리기 설정
  gfx::QualityProfile quality;  // 품질 단계 (look과 합쳐 쓴다)
  int mode = 0;                 // 에디터 보기 (0 빛, 1 빛 없이, 2 선, 3 법선)
  bool city = true;             // 도시를 그릴지
  const std::map<city::CellKey, city::PreviewCell>* city_cells = nullptr;  // 도시 칸 원본 (레이트레이싱 BVH를 처음 지을 때 읽는다)
  CityDrawOptions::Lod city_lod;  // 월드 셀 LOD (합친 메시·LOD 보기)
  CityDrawOptions::Cull city_cull;  // 컬링 (429)
  ExtraDraws extra;             // 노드
  // 방금 extra가 돌려준 목록의 뒤쪽 몇 개가 뒤 장면을 읽는 유리인가 (그 앞까지 그린 장면을 복사해 두고 그린다). 비면 없음
  std::function<size_t()> glass_tail;
  // 방금 extra가 돌려준 목록 뒤쪽의 반투명·유리 (BlendRun). 물 밑 것은 물보다 먼저, 나머지는 안개까지 그린 다음에 그린다. 비었으면 앞의 방식대로
  std::function<std::span<const BlendRun>()> blend_runs;
  // 0 이상이면 하늘과 환경광이 모든 방향에서 이 휘도다 (흰 노 시험: 에너지가 보존되면 흰 금속 공이 배경과 같아진다)
  double uniform_sky = -1;
  // 광원 (월드 자리, PBR 경로만). 하늘 광원은 환경광 색·세기를 바꾸고, 나머지는 가깝고 센 것부터 gfx::kMaxFrameLights개
  std::vector<gfx::Light> lights;
  // 그림자를 드리우는 것 (도시 칸 말고, 예를 들어 에디터 메시 노드). 비면 도시만.
  std::function<void(const Camera& camera, std::vector<ShadowCaster>& out)> casters;
  bool shadows = true;  // 거짓이면 그림자 패스를 건너뛴다 (재질 미리보기)
  // HDR 그림 하늘 (look.sky_mode가 그림일 때). 포인터가 바뀌면 다시 올리고 환경광을 다시 굽는다.
  std::shared_ptr<const gfx::SkyImage> sky_image;
  // 프로브 GI (C4 186). probe_extra는 굽기에서 그릴 노드 (본 카메라 컬링 없이, 굽는 면의 절두체로만). 비면 extra를 쓴다.
  ProbeVolumeInput probes;
  ExtraDraws probe_extra;
  // 레이트레이싱 (C6): 도시 칸 말고 BVH에 넣을 것 (에디터 메시 노드, 카메라 상대). 비면 도시만.
  std::function<void(const Camera& camera, std::vector<gfx::RtInstance>& out)> rt_instances;
  // 광선 그림 아틀라스 (rt_instances가 칸을 채운다). 없으면 그림 없이 삼각형 색만
  const gfx::RtAtlas* rt_atlas = nullptr;
  // GPU 입자 (자연현상 2단계): 방출기와 바람. 이번 프레임에 없는 방출기의 입자는 버린다
  ParticleFrameInput particles;
  // 반사 (자연현상 4R): 평면 반사를 할 수 있는 거울들 (가깝고 이쪽을 보는 하나를 그린다)과
  // 반사 카메라로 그릴 노드 (보기 컬링 없이). reflect_extra가 비면 노드는 반사에 안 나온다
  std::vector<PlanarMirror> mirrors;
  ExtraDraws reflect_extra;
  // 물 (자연현상 7단계): 바다·호수·강·폭포와 파도를 정하는 바람·시각
  WaterFrameInput water;
  // 자국·열 아지랑이 (자연현상 9단계)
  FxFrameInput fx;
  // 눈 위 자국 (에디터 좌표 + snow_origin = 월드). 없으면 비운다
  const std::deque<gfx::SnowTrack>* snow_tracks = nullptr;
  DVec3 snow_origin{};
  // 선택 테두리 (에디터 본 화면만. 화면 저장·미리보기에는 넣지 않는다)
  OutlineInput outline;
};

struct FrameInfo {
  uint32_t width = 0, height = 0;  // 내부(장면) 해상도
  int bloom_levels = 0;
  bool taa = false;
  bool pbr = false;
  double env_bake_ms = 0;          // 마지막 환경광 굽기 시간
  uint64_t env_bakes = 0;          // 환경광을 구운 횟수 (해 방향이 바뀌면 다시 굽는다)
  int lights = 0;                  // 이번 프레임에 셰이더로 보낸 광원 수
  int lights_total = 0;            // 받은 광원 수 (하늘 광원 빼고)
  int shadow_cascades = 0;         // 이번 프레임 그림자 단계 수 (0이면 그림자 없음)
  int shadow_tile = 0;             // 단계 한 칸 크기 (px)
  int shadow_draws = 0;            // 그림자 지도에 그린 수 (단계마다 따로 셈)
  bool shadow_from_light = false;  // 방향 광원 노드가 그림자를 드리웠으면 참 (아니면 해)
  int local_shadows = 0;           // 그림자를 드리운 점·스포트·면광 수 (지도나 광선)
  int local_shadow_draws = 0;      // 그 그림자 지도에 그린 수
  int sky_mode = 0;                // 실제로 그린 하늘 (0 간단, 1 물리, 2 그림. 그림이 없으면 간단)
  double atmo_ms = 0;              // 마지막 물리 하늘 LUT 만들기 시간
  uint64_t atmo_builds = 0;        // 물리 하늘 LUT를 만든 횟수
  bool clouds = false, fog = false, aerial = false;
  bool cloud_shadow = false;       // 구름 그림자 지도를 썼는가
  bool fog_volumetric = false;     // 볼륨 안개로 그렸는가 (자연현상 4단계)
  uint32_t precip_drops = 0;       // 그린 빗줄기·눈송이 수 (5단계)
  bool rain_cover = false;         // 비 가림 지도를 썼는가
  uint32_t snow_tracks = 0;        // 그린 눈 위 자국 수
  uint32_t rain_splashes = 0;      // 그린 튀는 물방울 수
  double lightning = 0;            // 이번 프레임 번개 밝기 (5단계)
  uint32_t bolt_segments = 0;      // 그린 번개 줄기 토막 수
  bool clouds_volumetric = false;  // 볼륨 구름을 그렸는가 (자연현상 3단계)
  std::array<double, 3> direct{0, 0, 0};  // 직사광 색 × 세기 (구름 가림 포함)
  // 프로브 GI (C4 186)
  int probes_total = 0;            // 굽는(구운) 격자의 프로브 수 (끄면 0)
  int probes_baked = 0;            // 이번 굽기에서 받은 프로브 수
  bool probes_active = false;      // 셰이더가 프로브 조도를 쓰는가 (한 번 다 구운 뒤)
  uint64_t probe_bakes = 0;        // 다 구운 횟수
  double probe_bake_ms = 0;        // 마지막으로 다 구울 때까지 걸린 시간 (첫 프로브부터 마지막 것을 받을 때까지)
  // 레이트레이싱 (C6)
  bool rt = false;                 // 이번 프레임에 광선을 추적했는가
  bool path_trace = false;         // 경로 추적 레퍼런스로 그렸는가
  uint64_t rt_triangles = 0, rt_instances = 0, rt_meshes = 0, rt_bytes = 0;
  bool rt_hardware = false, rt_hardware_supported = false;  // 하드웨어 광선 질의로 추적했는가, 장치가 할 수 있는가
  double rt_build_ms = 0;          // 인스턴스를 묶고 위층 BVH를 지은 시간 (CPU)
  uint64_t path_samples = 0;       // 경로 추적이 쌓은 표본 수
  bool probes_rt = false;          // 프로브 GI를 광선으로 굽는가
  bool pixel_gi = false;           // 픽셀 GI를 썼는가 (C6b)
  uint32_t gi_width = 0, gi_height = 0;
  // GPU 입자 (자연현상 2단계)
  ParticleStats particles;
  // 반사 (자연현상 4R)
  bool ssr = false;                // 화면 반사를 했는가
  int planar_mirror = -1;          // 평면 반사로 그린 거울 id (없으면 -1)
  uint32_t planar_width = 0, planar_height = 0;
  // 물 (자연현상 7단계)
  WaterStats water;
  // 밤하늘·무지개·오로라 (자연현상 8단계)
  NightSkyStats night;
  // 자국·열 아지랑이·렌즈 (자연현상 9단계)
  int fx_decals = 0;
  bool heat_haze = false;
  int blend_draws = 0;             // 먼 것부터 섞어 그린 반투명·유리 수 (물 밑 포함)
};

class FrameRenderer {
public:
  bool init(gpu::Device& device, std::string* error);
  void shutdown(gpu::Device& device);
  void render(gpu::Device& device, CityRenderer& city, const FrameInput& in);
  // TAA 기록을 버린다 (장면이 확 바뀌었을 때)
  void reset_history() { history_valid_ = false; }
  // 셰이더 고쳐 보기: "sky" 또는 "post". 못 만들면 앞의 것을 두고 false.
  bool set_shader(gpu::Device& device, const std::string& name, const gpu::ShaderBlob& shader, std::string* error);

  const FrameInfo& info() const { return info_; }
  ParticleRenderer& particles() { return particles_; }
  const OutlineRenderer& outline() const { return outline_; }
  gpu::TextureHandle hdr() const { return hdr_kept_ ? prev_scene_ : hdr_; }  // 마지막 HDR 장면(TAA 전)
  gpu::TextureHandle env() const { return env_; }
  const FrameLightBlock& light_block() const { return block_; }
  gpu::TextureHandle dfg() const { return dfg_; }
  // 지금 빛 (도시·노드가 쓴다)
  SceneLighting lighting(const gfx::RenderSettings& s) const;

private:
  struct Target {
    gpu::TextureHandle tex;
    uint32_t w = 0, h = 0;
  };
  bool ensure(gpu::Device& device, uint32_t w, uint32_t h, int bloom_levels, bool taa);
  void release(gpu::Device& device);
  void bake_env(gpu::Device& device, const gfx::RenderSettings& s, double uniform_sky, bool thick_clouds);
  bool make_post_pipelines(gpu::Device& device, const gpu::ShaderBlob& post, std::string* error);
  void upload_sky_image(gpu::Device& device, const std::shared_ptr<const gfx::SkyImage>& img);
  // 하늘 패스 유니폼 (본 화면과 프로브 굽기가 같이 쓴다). 반환은 SkyUniforms 바이트.
  std::vector<uint8_t> sky_uniform_bytes(const gfx::RenderSettings& s, const Mat4& inv_view_proj, Vec4 rect,
                                         const DVec3& eye, bool sun_disc = true) const;
  // 프로브 굽기 (C4 186): 상태를 맞추고, 굽는 중이면 이번 프레임 몫을 그려 읽기를 건다
  void update_probes(gpu::Device& device, CityRenderer& city, const FrameInput& in, const gfx::RenderSettings& s,
                     const SceneLighting& light);
  void release_probes(gpu::Device& device);
  // 레이트레이싱 (C6): BVH를 묶어 올리고 프레임 블록의 rt 칸을 채운다
  void update_rt(gpu::Device& device, CityRenderer& city, const FrameInput& in, const gfx::RenderSettings& s, bool on);
  // 프로브 GI 굽기 한 묶음을 광선으로 (아틀라스에 큐브 면을 그린다)
  void trace_probes(gpu::Device& device, const FrameInput& in, const gfx::RenderSettings& s, int k);
  // 본 화면 블록에 다 구운 프로브 격자를 적는다 (카메라 상대)
  void write_probe_fields(FrameLightBlock& b, const FrameInput& in) const;
  // 다른 눈에서 본 프레임 블록: 광원·그림자 단계·프로브를 그 눈 상대로 옮기고 광선·반사는 끈다 (반사 그리기)
  FrameLightBlock shifted_block(const FrameInput& in, const DVec3& eye) const;
  // 지금 눈·바람·해로 본 구름 자리 (진행과 그림자 지도가 같이 쓴다)
  CloudFrame cloud_frame(const gfx::RenderSettings& s, const DVec3& eye) const;
  // 젖음 칸의 눈 자리·시각 (웅덩이 잡음 되풀이 길이로 접는다)
  void write_wet_eye(FrameLightBlock& b, const DVec3& eye, const gfx::RenderSettings& s) const;
  // 평면 반사할 거울을 고르고 반사 카메라를 만든다 (없으면 -1)
  int pick_mirror(const FrameInput& in, const gfx::RenderSettings& s, Camera& reflected, Vec4& plane) const;

  // 파이프라인
  gpu::PipelineHandle sky_scene_;  // 하늘: 장면 패스에서 맨 먼저 그린다 (깊이는 보지도 쓰지도 않는다)
  gpu::PipelineHandle sky_, fog_, taa_, down_karis_, down_, up_, lum_first_, lum_pass_, adapt_, composite_, fxaa_;
  // 타깃
  Target hdr_t_, ldr_, history_[2];
  gpu::TextureHandle hdr_, depth_, fog_tex_;
  std::vector<Target> bloom_;
  std::vector<Target> lum_;
  std::array<gpu::TextureHandle, 2> expo_{};
  gpu::TextureHandle env_, dfg_;
  gpu::BufferHandle uniforms_;
  // 광원·그림자 (C3a)
  gpu::BufferHandle frame_block_;
  gpu::TextureHandle no_shadow_;  // 1×1, 깊이 0 (그림자 없음)
  FrameLightBlock block_;
  void fill_lights(const FrameInput& in, bool pbr);
  void render_shadows(gpu::Device& device, CityRenderer& city, const FrameInput& in, const gfx::RenderSettings& s,
                      const Camera& cam);
  // 고른 광원을 다른 눈 상대로 다시 담는다 (그림자 칸 번호는 그대로)
  void repack_lights(FrameLightBlock& b, const FrameInput& in, const DVec3& eye) const;
  std::vector<size_t> pick_;  // 셰이더로 보낸 광원 (in.lights 번호)
  // 해 그림자 아틀라스 (2×2 칸) — 그림자를 쓰는 프레임에만 만든다
  // 그림자·비 가림이 같이 쓰는 깊이 그리기 하나
  struct CasterItem {
    const ShadowCaster* caster;
    Mat4 clip;
    gpu::Rect rect;
    float inv_range = 0;  // 점·스포트·면광 칸이면 1/닿는 거리 (shadow.wgsl params.x)
  };
  // 이 프레임에 그림자를 드리우는 것들 (한 번만 모은다)
  const std::vector<ShadowCaster>& frame_casters(CityRenderer& city, const FrameInput& in, const Camera& cam);
  bool caster_draws(gpu::Device& device, std::span<const CasterItem> items, gpu::BufferHandle& uniforms, uint32_t& capacity,
                    std::vector<gpu::Draw>& draws);
  // 카메라 둘레 128 m를 위에서 본 깊이 지도: 비 가림(비가 떨어지는 쪽으로 기울임)과 입자의 땅(똑바로)
  struct TopMap {
    gpu::TextureHandle color, depth;
    gpu::BufferHandle uniforms;
    uint32_t n = 0, capacity = 0;
    gfx::RainCover at;
  };
  bool render_top_map(gpu::Device& device, CityRenderer& city, const FrameInput& in, const Camera& cam, TopMap& map,
                      const Vec3& fall, uint32_t n, const char* label);
  void release_top_map(gpu::Device& device, TopMap& map);
  double sky_luminance(const gfx::RenderSettings& s) const;  // 하늘 환경광의 평균 휘도
  double flash_light(const gfx::RenderSettings& s) const;    // 번개가 구름·안개·비에 더하는 빛
  static Vec3 ground_wind(const gfx::RenderSettings& s);
  std::vector<ShadowCaster> casters_;
  bool casters_ready_ = false;
  TopMap rain_, part_map_;
  // 눈 위 자국: 비 가림 지도의 b 채널에 더한다 (패스 prism.fx/snow_tracks). 그린 자국 수
  uint32_t draw_snow_tracks(gpu::Device& device, const FrameInput& in);
  bool make_snow_pipeline(gpu::Device& device, const gpu::ShaderBlob& shader, std::string* error);
  struct SnowVertex {
    float at[4], look[2];
  };
  gpu::PipelineHandle snow_p_;
  gpu::BufferHandle snow_vertices_;
  std::vector<SnowVertex> snow_v_;
  gpu::TextureHandle shadow_atlas_, shadow_depth_;
  uint32_t shadow_w_ = 0, shadow_h_ = 0;  // 위 2×2 칸은 해 단계, 그 아래는 점·스포트·면광 칸
  gpu::PipelineHandle shadow_city_, shadow_node_;  // 정점 stride 36, 44
  gpu::PipelineHandle shadow_inst_;                // stride 44, 인스턴스마다 행렬
  gpu::PipelineHandle shadow_glass_;               // stride 44, 색유리 (b·a 칸)
  gpu::PipelineHandle shadow_cutout_;              // stride 44, 바탕색 그림의 빈 곳을 버린다
  gpu::BufferHandle shadow_uniforms_;
  uint32_t shadow_capacity_ = 0;  // 유니폼 칸 수
  bool shadow_active_ = false;
  uint32_t width_ = 0, height_ = 0;
  int bloom_levels_ = -1;
  bool history_targets_ = false;
  // 상태
  int expo_ping_ = 0;
  bool expo_valid_ = false;
  int history_ping_ = 0;
  bool history_valid_ = false;
  uint32_t taa_frame_ = 0;
  Mat4 prev_view_proj_;
  DVec3 prev_eye_;
  gfx::SkyParams sky_params_;
  bool env_baked_ = false;
  // 하늘 (C4a 218)
  std::string env_key_;          // 지금 구운 환경광의 열쇠 (방식·해·값)
  gfx::SH9 env_sh_{};            // 지금 환경광의 조도 SH
  int sky_mode_ = 0;             // 지금 구운 하늘 방식
  gfx::Atmosphere atmo_;         // 물리 하늘 (LUT)
  std::string atmo_key_;
  gpu::TextureHandle atmo_lut_;  // 하늘 보기 LUT (64×64 half RGBA)
  gpu::TextureHandle sky_tex_;   // HDR 하늘 그림 (가로 4096 이하)
  std::shared_ptr<const gfx::SkyImage> sky_src_;  // 올린 그림
  gfx::SkyImage sky_bake_;       // 굽기용으로 줄인 그림 (가로 256 이하)
  gfx::V3 light_dir_{0, 1, 0};   // 해(달) 쪽
  gfx::V3 direct_{0, 0, 0};      // 직사광 (구름 가림 빼고)
  gfx::V3 ground_{0, 0, 0};      // 물리 하늘의 땅 휘도
  gfx::SH9 clear_sh_{};           // 구름을 뺀 하늘의 조도 SH: 구름에 닿는 하늘빛 (env_sh_는 구름이 덮인 하늘)
  double cloud_dim_ = 1;         // 구름이 해를 가리는 정도 (직사광에 곱한다)
  double wind_off_[2] = {0, 0};  // 바람에 흘러간 구름 (m)
  double fog_wind_[2] = {0, 0};  // 바람에 흘러간 안개 덩어리 (m)
  double precip_time_ = 0;       // 비·물결 시각 (초)
  // 프로브 GI (C4 186)
  struct ProbeBake {  // 읽기 콜백(웹은 나중에 부른다)과 나눠 쓴다
    uint64_t gen = 0;
    std::vector<gfx::SH9> sh;
    int received = 0;
    bool failed = false;
    bool uploaded = false;
  };
  std::shared_ptr<ProbeBake> probe_bake_ = std::make_shared<ProbeBake>();
  std::string probe_key_;           // 지금 굽는 격자·요청
  gfx::ProbeGrid probe_grid_;       // 지금 굽는 격자 (월드)
  int probe_next_ = 0;              // 다음에 그릴 프로브
  std::chrono::steady_clock::time_point probe_start_;
  gfx::ProbeGrid probe_tex_grid_;   // probe_tex_에 든 격자 (월드)
  bool probe_ready_ = false;        // probe_tex_를 쓸 수 있다
  gpu::TextureHandle probe_tex_, probe_face_, probe_face_depth_, probe_atlas_;
  gfx::Culler probe_cull_;  // 굽는 면의 절두체
  gpu::BufferHandle probe_uniforms_, probe_frame_;
  gpu::PipelineHandle copy_;
  uint32_t probe_tex_w_ = 0, probe_tex_h_ = 0;
  // 레이트레이싱 (C6)
  gfx::RtScene rt_;
  RtAccel rt_accel_;  // 하드웨어 광선 질의를 받는 장치의 가속 구조
  gpu::TextureHandle rt_atlas_tex_;  // 광선 그림 아틀라스 (gfx::RtAtlas, 밉 7단)
  uint64_t rt_atlas_version_ = 0;
  gpu::BufferHandle rt_buf_[gpu::kStorageBuffers];
  uint64_t rt_cap_[gpu::kStorageBuffers] = {0, 0, 0};
  uint64_t rt_uploaded_ = 0;      // 올린 아래층 묶음 판
  uint32_t rt_frame_ = 0;         // 잡음 씨앗
  bool rt_on_ = false, rt_gi_ = false;
  int rt_bounce_ = 0;             // 광선 프로브 굽기를 몇 번 이어 했는가 (튕김 수)
  std::string probe_base_key_;    // 튕김 수를 빼고 본 굽기 열쇠 (바뀌면 튕김을 처음부터)
  gpu::PipelineHandle rt_probe_, rt_path_, rt_resolve_;
  gpu::BufferHandle rt_uniforms_;  // RtPass 칸 셋 (경로, 풀기, 프로브)
  Target pt_[2], pt_raw_;         // 경로 추적 평균 (번갈아), 이번 표본
  // 잡티 거르기: 밝기 모멘트(번갈아), 길잡이(법선·거리, 바탕색), 거르기(번갈아)
  Target pt_mom_[2], pt_gbuf_, pt_albedo_[2], pt_filt_[2];
  std::array<Target*, 10> pt_targets() {
    return {&pt_[0], &pt_[1], &pt_raw_, &pt_mom_[0], &pt_mom_[1], &pt_gbuf_, &pt_albedo_[0], &pt_albedo_[1],
            &pt_filt_[0], &pt_filt_[1]};
  }
  std::array<gpu::PipelineHandle, 6> pt_pipes_;  // fs_pt_accum, moments, gbuf, albedo, variance, filter
  // 픽셀 GI (C6b): G-버퍼(법선·거리, 번갈아), 표본, 시간 쌓기(번갈아), 공간 필터(번갈아)
  Target gi_gbuf_[2], gi_raw_, gi_hist_[2], gi_filt_[2];
  int gi_ping_ = 0;
  bool gi_valid_ = false;
  DVec3 gi_prev_eye_;
  Mat4 gi_prev_view_proj_;
  gpu::PipelineHandle gi_gbuf_p_, gi_trace_p_, gi_temporal_p_, gi_filter_p_;
  // 픽셀 GI를 그리고 다 거른 그림을 돌려준다 (실패하면 0)
  gpu::TextureHandle render_gi(gpu::Device& device, const gfx::RenderSettings& s, const SceneLighting& light,
                               const Mat4& view_proj, const DVec3& eye, uint32_t w, uint32_t h);
  int pt_ping_ = 0;
  uint64_t pt_samples_ = 0;
  std::string pt_key_;
  ParticleRenderer particles_;
  CloudRenderer clouds_;
  PrecipRenderer precip_;
  LightningRenderer lightning_;
  std::array<gpu::TextureHandle, 2> lens_wet_{};  // 렌즈 젖음 (1×1, 번갈이)
  gpu::PipelineHandle lens_wet_p_;
  int lens_wet_ping_ = 0;
  bool lens_wet_valid_ = false;
  WaterRenderer water_;
  NightSkyRenderer night_;
  FxRenderer fx_;
  OutlineRenderer outline_;
  bool light_is_moon_ = false;  // 직사광이 달빛인가 (밤하늘이 달 원반을 그리면 하늘 패스는 그리지 않는다)
  gpu::TextureHandle cloud_tex_;  // 구름을 합친 HDR 장면 (장면 크기)
  bool clouds_prev_ = false;      // 앞 프레임에 볼륨 구름을 그렸는가
  // 반사 (자연현상 4R)
  gpu::TextureHandle glass_tex_;     // 유리 뒤 장면 (굴절하는 유리가 보일 때 처음 만든다)
  gpu::TextureHandle prev_scene_;    // 앞 프레임 HDR 장면 (화면 반사, 장면 크기)
  bool hdr_kept_ = false;  // 지난 프레임의 장면을 복사하지 않고 prev_scene_와 맞바꿨다
  bool prev_scene_valid_ = false;
  gpu::TextureHandle planar_tex_, planar_depth_;
  uint32_t planar_w_ = 0, planar_h_ = 0;
  gpu::BufferHandle planar_frame_;   // 반사 카메라에서 본 FrameLightBlock
  FrameInfo info_;
};

// TAA 흔들림 (화소 단위, -0.5..0.5): 길이 8의 Halton(2,3)
std::array<float, 2> taa_jitter(uint32_t frame);

}  // namespace prism::scene
