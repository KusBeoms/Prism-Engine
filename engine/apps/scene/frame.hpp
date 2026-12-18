// 한 프레임 그리기 (C2 렌더 경로): 3D 뷰를 HDR 장면 타깃에 그리고 후처리해 화면 그림의 뷰 자리에 낸다.
//   1. 하늘 (PBR 경로: 환경광과 같은 하늘(간단·물리·그림) + 구름 / classic: 예전 하늘색)  prism.render/sky
//   2. 도시 칸들 (HDR 타깃, 깊이 지움)                                                   prism.city/cells
//   3. 에디터 노드 (같은 색·깊이에 이어서)                                               prism.editor/nodes
//   3½. 안개·공기 원근 (켜면, PBR·원근·빛 보기만)                                        prism.render/fog
//   4. TAA (켜면, 원근만)                                                                prism.post/taa
//   5. 블룸 다운·업 사슬                                                                 prism.post/bloom
//   6. 자동 노출 (log 휘도 64×64 → 1×1, 적응)                                           prism.post/exposure
//   7. 합치기: 블룸 → 노출 → 톤매핑 → sRGB                                              prism.post/composite
//   8. FXAA (켜면) → 화면 그림의 뷰 자리                                                 prism.post/fxaa
// 패스 이름의 '/' 앞이 그 일을 맡은 플러그인 이름이다(플러그인별 GPU 시간이 이것으로 묶는다).
// classic 경로(품질 low)는 예전 화면과 같은 그림을 낸다: 톤매핑·sRGB 없이 선형 값을 그대로.
#pragma once

#include <array>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "city_renderer.hpp"
#include "prism/gfx/atmosphere.hpp"
#include "prism/gfx/render_settings.hpp"
#include "prism/gfx/sky.hpp"
#include "prism/gpu/device.hpp"
#include "prism/world/camera.hpp"

namespace prism::scene {

// 에디터 노드 같은 덧그림: 카메라·비율·타깃·빛을 받아 그리기 목록을 만든다(유니폼도 올린다).
using ExtraDraws = std::function<std::vector<gpu::Draw>(const Camera& camera, float aspect, DrawTarget target,
                                                         const SceneLighting& light)>;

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
  CityDrawOptions::Lod city_lod;  // 월드 셀 LOD (합친 메시·LOD 보기)
  CityDrawOptions::Cull city_cull;  // 컬링 (429)
  ExtraDraws extra;             // 노드
  // 0 이상이면 하늘과 환경광이 모든 방향에서 이 휘도다 (흰 노 시험: 에너지가 보존되면 흰 금속 공이 배경과 같아진다)
  double uniform_sky = -1;
  // 광원 (월드 자리, PBR 경로만). 하늘 광원은 환경광 색·세기를 바꾸고, 나머지는 가깝고 센 것부터 gfx::kMaxFrameLights개
  std::vector<gfx::Light> lights;
  // 그림자를 드리우는 것 (도시 칸 말고, 예를 들어 에디터 메시 노드). 비면 도시만.
  std::function<void(const Camera& camera, std::vector<ShadowCaster>& out)> casters;
  bool shadows = true;  // 거짓이면 그림자 패스를 건너뛴다 (재질 미리보기)
  // HDR 그림 하늘 (look.sky_mode가 그림일 때). 포인터가 바뀌면 다시 올리고 환경광을 다시 굽는다.
  std::shared_ptr<const gfx::SkyImage> sky_image;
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
  int sky_mode = 0;                // 실제로 그린 하늘 (0 간단, 1 물리, 2 그림. 그림이 없으면 간단)
  double atmo_ms = 0;              // 마지막 물리 하늘 LUT 만들기 시간
  uint64_t atmo_builds = 0;        // 물리 하늘 LUT를 만든 횟수
  bool clouds = false, fog = false, aerial = false;
  std::array<double, 3> direct{0, 0, 0};  // 직사광 색 × 세기 (구름 가림 포함)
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
  gpu::TextureHandle hdr() const { return hdr_; }  // 마지막 HDR 장면(TAA 전)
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
  void bake_env(gpu::Device& device, const gfx::RenderSettings& s, double uniform_sky);
  bool make_post_pipelines(gpu::Device& device, const gpu::ShaderBlob& post, std::string* error);
  void upload_sky_image(gpu::Device& device, const std::shared_ptr<const gfx::SkyImage>& img);

  // 파이프라인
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
  std::vector<size_t> pick_;  // 셰이더로 보낸 광원 (in.lights 번호)
  // 해 그림자 아틀라스 (2×2 칸) — 그림자를 쓰는 프레임에만 만든다
  gpu::TextureHandle shadow_atlas_, shadow_depth_;
  uint32_t shadow_tile_ = 0;
  gpu::PipelineHandle shadow_city_, shadow_node_;  // 정점 stride 36, 44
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
  double cloud_dim_ = 1;         // 구름이 해를 가리는 정도 (직사광에 곱한다)
  double wind_off_[2] = {0, 0};  // 바람에 흘러간 구름 (m)
  FrameInfo info_;
};

// TAA 흔들림 (화소 단위, -0.5..0.5): 길이 8의 Halton(2,3)
std::array<float, 2> taa_jitter(uint32_t frame);

}  // namespace prism::scene
