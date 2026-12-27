// 그리기 설정: 장면에 저장하는 겉모습(톤매핑·노출·블룸·TAA·FXAA·경로·해·환경광)과
// 에디터 설정에 저장하는 품질 단계(low·medium·high·web). 실제로 쓰는 값은 둘을 합친 것이다(effective).
// TS gfx/post/hdr-post.ts의 기본값을 그대로 따른다(자동 노출만 기본으로 켠다: 에디터에서 어떤 장면이든 알맞게 보이도록).
#pragma once

#include <array>
#include <string>
#include <string_view>

#include "prism/gfx/tonemap.hpp"

namespace prism::gfx {

enum class RenderPath { Classic = 0, Pbr = 1 };
inline constexpr std::array<std::string_view, 2> kRenderPathNames{"classic", "pbr"};
// 후처리 보기: 최종, HDR 그대로, 블룸만, 휘도 열지도 (TS POST_VIEWS)
inline constexpr std::array<std::string_view, 4> kPostViewNames{"final", "hdr", "bloom", "luminance"};
inline constexpr std::array<std::string_view, 4> kQualityNames{"low", "medium", "high", "web"};
inline constexpr std::array<std::string_view, 3> kSkyModeNames{"simple", "physical", "image"};
// 구름 종류 (자연현상 3단계): 적운, 층적운, 층운, 적란운, 고적운, 권운. 날씨(WeatherState::cloud_type)와 같은 번호
inline constexpr std::array<std::string_view, 6> kCloudTypeNames{"cumulus",      "stratocumulus", "stratus",
                                                                 "cumulonimbus", "altocumulus",   "cirrus"};

/// 그리기 방식. 게임 코드가 고르는 세 가지다 (공개 API: 명령 `render.mode`, 또는 `render.settings`의 `mode`).
/// - Raster: 래스터만. 그림자 지도·프로브 GI·환경 지도. 가장 빠르고 모든 품질 단계에서 쓴다.
/// - RayTraced: 레이트레이싱. 화소마다 간접광 광선(픽셀 GI) + 광선 그림자·반사·가림. 품질 high·medium에서만 켜진다.
/// - PathTraced: 경로 추적 레퍼런스. 카메라가 멈춰 있으면 표본이 쌓여 정답 그림에 다가간다. 실시간 게임용이 아니다.
/// PBR 경로(RenderPath::Pbr)에서만 Raster가 아닌 방식이 돈다. 품질 단계가 막으면 effective()가 Raster로 내린다.
enum class RenderMode { Raster = 0, RayTraced = 1, PathTraced = 2 };
/// RenderMode의 JSON·명령 이름 (번호 순서와 같다)
inline constexpr std::array<std::string_view, 3> kRenderModeNames{"raster", "raytracing", "path_tracing"};
/// RenderMode → 이름 ("raster", "raytracing", "path_tracing")
constexpr std::string_view render_mode_name(RenderMode m) { return kRenderModeNames[size_t(m)]; }
/// 이름 → RenderMode. 모르는 이름이면 false를 돌려주고 out은 그대로 둔다.
constexpr bool parse_render_mode(std::string_view name, RenderMode& out) {
  for (size_t i = 0; i < kRenderModeNames.size(); ++i)
    if (kRenderModeNames[i] == name) {
      out = RenderMode(i);
      return true;
    }
  return false;
}

struct RenderSettings {
  RenderPath path = RenderPath::Pbr;
  ToneMap tonemap = ToneMap::Aces;
  double exposure_ev = 0;    // 노출 보정(EV). 자동이면 자동 노출 결과에 더한다
  bool auto_exposure = true;
  double auto_key = 0.18;    // 평균 휘도를 맞출 중간 회색
  double auto_min_ev = -4;   // 자동 노출 범위(노출 배율의 log2)
  double auto_max_ev = 6;
  double night_key = 0.3;    // 밤 (평균 휘도가 박명보다 어두울 때) 맞출 회색 배율 (자연현상 8단계, 1이면 낮과 같다)
  double adapt_up = 3;       // 눈 적응 속도(초당): 밝아질 때
  double adapt_down = 1;     //                     어두워질 때
  double bloom = 0.04;       // 블룸 세기(0 끔)
  double bloom_radius = 0.85;
  bool fxaa = true;
  bool taa = false;
  double taa_feedback = 0.9;
  int view = 0;              // kPostViewNames 번호
  double sun_elevation = 53;  // 해 높이(도)
  double sun_azimuth = 59;    // 해 방위(도, +z에서 +x 쪽으로)
  double sun_intensity = 3;   // 해 직사광 세기 (PBR 경로)
  double env_intensity = 1;   // 하늘 환경광 세기
  // 도시 가로등 (C3a 185): lamp 소품마다 아래를 비추는 스포트. 한꺼번에 켜고 밝기·색온도를 바꾼다
  bool street_lights = false;
  double street_light_lm = 6000;
  double street_light_kelvin = 4000;
  // 해 그림자 (C3a 183·223): 단계 그림자. 방향 광원 노드가 그림자를 드리우면 그 광원이 대신 쓴다
  bool sun_shadows = true;
  int shadow_resolution = 1024;  // 아틀라스 한 칸 (px, 아틀라스는 2×2 칸). 품질 단계의 최대를 넘지 않는다
  double shadow_distance = 250;  // m
  int shadow_cascades = 4;       // 1..4
  double shadow_split = 0.75;    // 0 고르게 .. 1 로그 (가까이 촘촘)
  double shadow_strength = 1;    // 0..1
  // 점·스포트·면광 그림자: 그림자를 드리우는 광원(light.cast_shadow) 가운데 화면에 닿는, 가깝고 센 것부터 이만큼.
  // 래스터는 그림자 지도, 레이트레이싱은 그림자 광선. 경로 추적은 모든 광원을 늘 가린다
  // 자동 묶기: 가만히 있는 메시 노드가 많으면 같은 모양은 인스턴스로, 나머지는 재질별로 모아 그린다 (씬은 그대로)
  bool auto_batch = true;
  int local_shadows = 8;         // 0..8 (0 끔). 품질 단계의 최대를 넘지 않는다
  // 하늘 (C4a 218): 0 간단(해석적 색 섞기), 1 물리(대기 산란 LUT, 해 원반), 2 HDR 그림(등장방형 HDR·EXR 파일)
  int sky_mode = 0;
  double atmo_rayleigh = 1;  // 물리 하늘: 레일리 배율 (파란 정도)
  double atmo_mie = 1;       // 물리 하늘: 미 배율 (뿌연 정도·해 둘레 빛무리)
  double atmo_aerial = 10;   // 물리 하늘: 공기 원근 (실제 공기의 몇 배, 0 끔)
  std::string sky_image;     // HDR 그림 하늘 파일 (.hdr·.exr, 등장방형)
  double sky_image_rotation = 0;   // 도
  double sky_image_intensity = 1;  // 휘도 배율
  // 구름 (218): 정한 높이의 구름 층. 하늘 배경에만 그린다 (환경광·그림자에는 넣지 않는다)
  bool clouds = false;
  double cloud_cover = 0.5;     // 0 맑음 .. 1 흐림
  double cloud_height = 1500;   // m
  double cloud_density = 0.8;   // 0..1 짙기
  double cloud_scale = 2;       // 구름 덩어리 크기 (km)
  double cloud_speed = 10;      // 바람 (m/s)
  double cloud_wind = 45;       // 바람 방향 (도, +z에서 +x 쪽으로)
  // 볼륨 구름 (자연현상 3단계): PBR·원근에서 구름 층(밑 cloud_height, 두께 cloud_thickness)을 광선으로 진행한다.
  // 끄거나 품질 단계가 막으면(low) 예전 판 구름. 해가 구름 속을 비추고, 구름 가장자리가 밝게 빛난다
  bool cloud_volumetric = true;
  double cloud_thickness = 1500; // m
  int cloud_type = 0;            // kCloudTypeNames 번호
  double cloud_detail = 0.35;    // 가장자리 침식 세기 0..1
  double cloud_shadow = 1;       // 땅과 안개에 지는 구름 그림자 0..1 (0이면 구름 양만큼 고르게 어둡게)
  int cloud_steps = 64;          // 시선 걸음 수 (16..128, 품질 단계의 최대를 넘지 않는다)
  // 안개 (C4a 219): 거리 안개(시작 거리부터 고르게)와 높이 안개(기준 높이에서 위로 옅어짐)
  bool fog = false;
  double fog_distance_density = 0.05; // 거리 안개 소광 (1/km)
  double fog_start = 0;               // m
  double fog_height_density = 1;      // 높이 안개 소광 (기준 높이에서, 1/km)
  double fog_height = 0;              // 기준 높이 (m)
  double fog_height_falloff = 100;    // 높이 안개가 1/e로 옅어지는 높이 (m)
  std::array<double, 3> fog_color{0.75, 0.8, 0.85};  // 안개 알베도 (하늘·해빛을 받아 내는 색)
  double fog_sun_scatter = 0.6;       // 해 쪽으로 몰리는 정도 (HG g, 0 고르게)
  double fog_max = 1;                 // 가장 짙어도 이만큼만 가린다 (0..1)
  // 볼륨 안개 (자연현상 4단계): 안개 속을 걸으며 해 그림자 지도를 읽어 빛줄기(건물 사이로 든 햇살)를 만들고,
  // 가로등·스포트 같은 광원도 안개에 빛 원뿔을 남긴다. 덩어리 잡음이 바람에 흐른다.
  // 끄거나 품질 단계가 막으면(low) 예전 닫힌 식 안개
  bool fog_volumetric = true;
  int fog_steps = 24;                 // 시선 걸음 수 (8..64, 품질 단계의 최대를 넘지 않는다)
  double fog_vol_distance = 400;      // 걸으며 그림자를 보는 거리 (m). 그 뒤는 닫힌 식
  double fog_noise = 0.35;            // 덩어리 세기 (0 고르게 .. 1)
  double fog_noise_size = 40;         // 덩어리 크기 (m)
  bool fog_lights = true;             // 광원(점·스포트·면광)이 안개에 빛을 남긴다
  // 비·젖음·번개 (자연현상 5단계). 날씨를 켜면 날씨가 젖음·웅덩이·비 세기·번개를 덮는다 (손 값보다 큰 쪽)
  double surface_wetness = 0;         // 면이 젖은 정도 0..1 (어둡고 매끈해진다)
  double puddles = 0;                 // 웅덩이 물 높이 0..1 (평평한 위 면에 고여 거울처럼 비춘다)
  double puddle_size = 3;             // 웅덩이 크기 (m)
  double rain = 0;                    // 내리는 것 세기 0..1 (빗줄기·눈송이와 웅덩이 물결)
  int precip_kind = 3;                // 0 비, 1 진눈깨비, 2 눈, 3 기온으로 (gfx::kPrecipKindNames)
  double air_temperature = 20;        // °C, 내리는 것을 정한다 (날씨의 기온이 매 프레임 정한다, 저장하지 않음)
  double precip_snow = -1;            // 날씨가 섞는 중인 눈의 몫 (음수면 기온으로, 저장하지 않음)
  bool rain_streaks = true;           // 빗줄기·눈송이를 그린다
  bool rain_cover = true;             // 지붕·차양 밑에는 비·눈이 내리지 않고 젖지 않는다
  bool rain_splashes = true;          // 비가 떨어진 자리에 튀는 물방울
  // 눈·바람 (자연현상 6단계)
  double snow_cover = 0;              // 눈 덮임 0..1 (위를 보는 면부터 하얗게, 날씨가 더 크면 날씨 값)
  double snow_depth = 0.12;           // 눈 덮임 1일 때 쌓인 깊이 (m, 0이면 깊이와 자국을 끈다)
  bool vegetation_wind = true;        // 메시의 wind_sway만큼 바람에 흔들린다
  // 해·달 원반: 진짜 지름(약 0.53도)의 몇 배로 그리나. 화면은 눈보다 넓게 보아 진짜 크기(1)로는 점처럼 작다
  double sun_size = 4;                // 0.5..10
  double moon_size = 5;               // 0.5..10
  // 밤하늘·무지개·오로라 (자연현상 8단계)
  bool planets = true;                // 맨눈 행성 여섯 (시간대가 켜져 있을 때)
  bool stars = true;                  // 별·은하수·달 위상을 그린다
  double star_brightness = 1;         // 별 밝기 배율 (0..4)
  double light_pollution = 0.3;       // 도시 빛 공해 0..1 (흐린 별부터 사라진다)
  double milky_way = 1;               // 은하수 세기 (0..2)
  double rainbow = 0;                 // 무지개 0..1 (날씨가 더 크면 날씨 값: 해가 낮고 비가 오며 하늘이 열렸을 때)
  double aurora = 0;                  // 오로라 0..1
  // 시간대가 매 프레임 정하는 값 (저장하지 않음): 지방 항성시·위도·북쪽, 진짜 달 자리·위상
  double sky_lst = 0, sky_latitude = 37.5665, sky_north = 0;
  double sky_day = 0;                 // 지금 장면의 율리우스일 (0이면 시간대가 꺼져 행성을 그리지 않는다)
  bool moon_real = false;             // 참이면 아래 달 자리를 쓴다 (거짓이면 달은 해 반대쪽, 보름)
  double moon_elevation = 0, moon_azimuth = 0, moon_phase = 0.5;
  // 렌즈·열 아지랑이·흔들림 (자연현상 9단계)
  double lens_flare = 0.6;            // 해 렌즈 플레어 (0..2)
  double lens_starburst = 0.8;        // 해에서 뻗는 빛 갈래 (조리개 회절, 0..2)
  int lens_blades = 6;                // 조리개 날 수 5..9 (짝수면 갈래가 그만큼, 홀수면 두 배)
  double lens_dirt = 0.3;             // 렌즈 먼지 (밝은 빛에 뜬다, 0..2)
  double chromatic_aberration = 0;    // 색수차 (화면 가장자리 색 번짐, 0..1)
  bool lens_rain = true;              // 비가 오면 렌즈에 빗방울
  double heat_haze = 0;               // 먼 땅 위 열 아지랑이 (0..1, 불·폭발 둘레는 따로 저절로)
  bool camera_shake = true;           // 가까운 폭발에 화면이 흔들린다
  bool particle_collision = true;     // 부딪히는 입자가 건물·지형·메시에 튄다 (끄면 월드 y = 0 땅만)
  bool smoke_shadows = true;          // 연기·먼지 입자가 해를 가려 땅에 그림자를 드리운다
  // 물 (자연현상 7단계)
  bool water = true;                  // 물(water 컴포넌트)을 그린다
  bool water_ripples = true;          // 배·사람이 지나며 만드는 물결 (wake 컴포넌트, water.splash)
  bool water_fft = true;              // 바다 파도를 FFT 스펙트럼으로 (거짓이면 Gerstner 12개)
  bool water_caustics = true;         // 바다 밑 면에 물빛 무늬
  bool underwater = true;             // 카메라가 바다 밑이면 물 색 안개
  bool lightning_bolts = true;        // 번개 줄기 (구름 밑에서 땅까지)
  double lightning = 0;               // 지금 번개 밝기 0..1 (날씨가 매 프레임 정한다, 저장하지 않음)
  double lightning_azimuth = 0, lightning_elevation = 30;  // 지금 번개 쪽 (도)
  double lightning_distance = 3000, lightning_started = -1;  // 지금 번개까지 거리(m)와 친 시각(초): 줄기 자리와 모양
  double fog_light_scatter = 3;       // 광원 빛 세기 배율 (0..10, 1이 물리 값. 기본은 빛 원뿔이 잘 보이게 3)
  // 색 보정·비네트 (C4b 221): 장면 전체 기본값. 후처리 구역(post_volume 노드) 안에서는 구역 값으로 바뀐다
  double grade_saturation = 1;   // 채도 (0 흑백, 1 그대로, 2 두 배)
  double grade_contrast = 1;     // 대비 (중간 회색 0.18 둘레로, 1 그대로)
  double grade_temperature = 0;  // 색온도 (−1 차갑게 .. 1 따뜻하게)
  std::array<double, 3> grade_tint{1, 1, 1};  // 색 곱하기
  double vignette = 0;           // 비네트 (가장자리 어둡게, 0 끔 .. 1)
  // 그리기 방식 (C6): 래스터·레이트레이싱·경로 추적. 레이트레이싱은 장면 BVH를 광선으로 추적한다
  // (Vulkan·WebGPU 같은 셰이더). 아래 rt_* 값은 레이트레이싱 방식의 세부 조절이다
  RenderMode mode = RenderMode::Raster;
  // 장치가 하드웨어 광선 질의(VK_KHR_ray_query)를 받으면 그것으로 추적한다. 못 받으면 켜도 소프트웨어 BVH
  bool rt_hardware = true;
  double rt_sun_angle = 0.5;            // 해 원반 지름(도): 그림자 가장자리가 흐려지는 정도 (TAA가 섞는다)
  bool rt_reflections = true;           // 반사: 거칠기 한계 아래 면은 환경 지도 대신 광선이 닿은 곳을 비춘다
  double rt_reflection_roughness = 0.5; // 반사하는 거칠기 한계 (0..1)
  double rt_reflection_distance = 500;  // 반사 광선 최대 거리 (m)
  bool rt_ao = true;                    // 가림: 구석·틈이 어두워진다 (짧은 광선)
  double rt_ao_radius = 2;              // m
  int rt_ao_rays = 2;                   // 화소마다 광선 수 (1..16)
  bool rt_gi = true;                    // 프로브 GI를 광선으로 굽는다 (여러 번 튕김, 해가 움직이면 다시)
  // 픽셀 GI (C6b): 화소마다 간접광 광선 + 시간·공간 잡티 제거. 레이트레이싱 방식은 늘 이것을 쓰고,
  // 해 그림자도 광선으로 한다 (그림자 지도 칸에 GI 그림을 묶는다)
  double rt_gi_resolution = 0.5;        // 장면 해상도 대비 (0.25..1)
  int rt_gi_history = 32;               // 시간으로 쌓는 프레임 수 상한 (1..128)
  int path_bounces = 3;                 // 경로 추적 튕김 수 (1..8)
  bool path_denoise = true;             // 경로 추적 잡티 거르기 (표본이 쌓일수록 저절로 약해진다)
  // 반사 (자연현상 4R). 래스터: 화면 반사(매끈한 면이 화면에 보이는 것을 비춘다)와 평면 반사(거울 노드 하나를 장면 다시 그려서).
  // 레이트레이싱: 매끈한 금속(거울)에 닿으면 반사를 이어서 따라간다 (마주 보는 거울은 겹겹이 비친다).
  // 경로 추적: 거울 튕김은 path_bounces와 따로 센다
  bool ssr = true;                      // 화면 반사
  int ssr_steps = 24;                   // 걸음 수 (8..64)
  double ssr_roughness = 0.35;          // 화면 반사를 하는 거칠기 한계 (0..1)
  bool planar_reflections = true;       // 거울 노드(mesh.mirror) 하나를 평면 반사로
  double planar_resolution = 0.5;       // 평면 반사 그림 해상도 (장면 대비 0.25..1)
  int rt_reflection_bounces = 4;        // 레이트레이싱 반사를 이어 가는 수 (1..16)
  int path_mirror_bounces = 16;         // 경로 추적 거울 튕김 수 (0..32)
  bool operator==(const RenderSettings&) const = default;
};

struct QualityProfile {
  std::string name = "high";
  double resolution_scale = 1.0;  // 3D 뷰 내부 해상도 배율
  int bloom_levels = 6;           // 0이면 블룸 끔
  bool taa = true;                // 거짓이면 설정과 상관없이 TAA를 끈다
  bool fxaa = true;               // 거짓이면 FXAA를 끈다
  bool auto_exposure = true;      // 거짓이면 수동 노출만
  bool pbr = true;                // 거짓이면 classic 경로로 그린다
  int shadow_max = 2048;          // 그림자 아틀라스 한 칸의 최대 (px)
  bool raytracing = true;         // 거짓이면 그리기 방식을 Raster로 내린다 (레이트레이싱·경로 추적 끔)
  int cloud_steps_max = 96;       // 볼륨 구름 시선 걸음 최대 (0이면 판 구름만)
  int fog_steps_max = 48;         // 볼륨 안개 걸음 최대 (0이면 닫힌 식 안개만)
  int precip_max = 16000;         // 빗줄기·눈송이 최대 수
  bool snow_relief = true;        // 거짓이면 눈 깊이·자국을 그리지 않는다
  bool smoke_shadows = true;      // 거짓이면 연기 그림자를 그리지 않는다
  bool particle_collision = true; // 거짓이면 입자는 월드 y = 0 땅에만 부딪힌다
  int bolt_detail = 7;            // 번개 줄기를 반씩 꺾는 횟수 (4 이하면 가지 없음, 0이면 줄기 없음)
  int water_rings = 192;          // 바다 수면 고리 수 (호수·강 판은 한 변 칸 수 최대)
  int water_fft_size = 128;       // FFT 바다 조각 한 변의 칸 수 (64, 128. 0이면 Gerstner 파도)
  int water_ripple_size = 256;    // 물결 격자 한 변의 칸 수 (256이면 64 m, 128이면 51 m. 0이면 물결 없음)
  int ssr_steps_max = 48;         // 화면 반사 걸음 최대 (0이면 화면 반사 끔)
  bool planar = true;             // 거짓이면 평면 반사를 끈다
  int local_shadow_max = 8;       // 그림자를 드리우는 점·스포트·면광 최대 수
};

/// 레이트레이싱 광선을 쓰는가 (RayTraced와 PathTraced)
constexpr bool uses_rays(const RenderSettings& s) { return s.mode != RenderMode::Raster; }

// 이름으로 품질 단계 (모르는 이름은 high)
QualityProfile quality_profile(std::string_view name);
bool is_quality_name(std::string_view name);
// 설정과 품질을 합친 실제 값
RenderSettings effective(const RenderSettings& look, const QualityProfile& quality);

}  // namespace prism::gfx
