// RHI: 엔진이 GPU를 다루는 얇은 층. 백엔드는 Vulkan(네이티브), Metal(macOS에서 고를 때), WebGPU(웹)다.
// 지금 담은 것: 오프스크린 색·깊이 타깃, 정점·인덱스·유니폼 버퍼, 그래픽 파이프라인, 패스 하나 그리기, 픽셀 읽기,
// 색 텍스처를 셰이더에서 읽기(에디터 UI 글꼴, 뷰포트 그림), 알파 섞기, 그리기마다 잘라내기 사각형.
// 원칙: 이 헤더에는 Vulkan이나 WebGPU 타입이 나오지 않는다. 핸들은 정수다(0은 없음).
//
// 깊이는 reverse-Z로 쓴다: 가까울수록 1, 먼 곳이 0. 깊이를 0으로 지우고 Greater로 비교한다.
// 유니폼은 group(0) binding(0) 하나이고 동적 오프셋으로 고른다(WebGPU에 push constant가 없어서).
// 텍스처를 쓰는 파이프라인은 group(0) binding(1)에 texture_2d<f32>, binding(2)에 sampler(선형, 가장자리 고정)를 둔다.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "prism/gpu/shader_blob.hpp"

namespace prism::gpu {

enum class Backend { Vulkan, WebGPU, Metal };
// BC1·BC3·BC5·BC7은 블록 압축(4×4 화소 묶음) 그림 꼴이다: 셰이더에서 읽기만 하고 그리기 대상은 안 된다.
// 장치가 받는지는 Device::supports로 묻는다 (Apple Silicon·데스크톱 GPU·데스크톱 크롬은 받는다).
// R16Float·RG16Float·R32Float·RGBA32Float는 날씨·물·입자 계산용이다 (C7 0단계).
// R32Float·RGBA32Float는 거르지 않는(unfilterable) 꼴이라 샘플러로 읽지 않는다: 계산 셰이더의 저장 텍스처나 읽어 오기용.
enum class Format { Undefined, RGBA8Unorm, Depth32Float, RGBA16Float, BC1, BC3, BC5, BC7, R16Float, RG16Float, R32Float,
                    RGBA32Float };

// 화소 하나의 바이트 수 (깊이는 4). 블록 압축 꼴은 0 (block_bytes를 쓴다).
inline constexpr uint32_t bytes_per_pixel(Format f) {
  switch (f) {
    case Format::RGBA8Unorm:
    case Format::Depth32Float:
    case Format::RG16Float:
    case Format::R32Float: return 4;
    case Format::RGBA16Float: return 8;
    case Format::R16Float: return 2;
    case Format::RGBA32Float: return 16;
    default: return 0;
  }
}
// 샘플러로 걸러 읽을 수 있는 꼴인가 (R32Float·RGBA32Float는 아니다)
inline constexpr bool is_filterable(Format f) { return f != Format::R32Float && f != Format::RGBA32Float; }
// 계산 셰이더가 저장 텍스처로 쓸 수 있는 꼴 (WebGPU 기본 저장 꼴과 같다)
inline constexpr bool is_storage_format(Format f) {
  return f == Format::RGBA8Unorm || f == Format::RGBA16Float || f == Format::R32Float || f == Format::RGBA32Float;
}
inline constexpr bool is_block_compressed(Format f) {
  return f == Format::BC1 || f == Format::BC3 || f == Format::BC5 || f == Format::BC7;
}
// 4×4 블록 하나의 바이트 수 (압축 꼴이 아니면 0)
inline constexpr uint32_t block_bytes(Format f) { return f == Format::BC1 ? 8 : is_block_compressed(f) ? 16 : 0; }
// 밉 단계 level의 크기 (1 아래로는 안 내려간다)
inline constexpr uint32_t mip_size(uint32_t base, uint32_t level) { return base >> level ? base >> level : 1; }
// 밉 단계 level의 자료 바이트 수 (압축 꼴은 블록 단위로 올림)
inline constexpr uint64_t mip_bytes(Format f, uint32_t width, uint32_t height, uint32_t level) {
  const uint64_t w = mip_size(width, level), h = mip_size(height, level);
  return is_block_compressed(f) ? ((w + 3) / 4) * ((h + 3) / 4) * block_bytes(f) : w * h * bytes_per_pixel(f);
}

struct TextureHandle { uint32_t id = 0; };
struct PipelineHandle { uint32_t id = 0; };
struct BufferHandle { uint32_t id = 0; };
struct AccelHandle { uint32_t id = 0; };  // 하드웨어 광선 추적 가속 구조 (아래층 또는 위층)

// 유니폼 동적 오프셋은 이 값의 배수여야 한다 (두 백엔드 공통 하한).
inline constexpr uint32_t kUniformAlign = 256;
// 파이프라인 하나가 쓰는 텍스처 수 상한, 프레임 유니폼 블록 크기 상한
inline constexpr uint32_t kMaxTextures = 12;
// 그리기 파이프라인의 i번째 텍스처 binding: 첫째 1, 둘째~여섯째 3~7, 일곱째~열두째 12~17
// (2는 샘플러, 8은 프레임 유니폼, 9~11은 저장 버퍼). 일곱째·여덟째는 반사(자연현상 4R단계), 아홉째는 구름 그림자, 열째는 비 가림, 열한째는 광선 그림 아틀라스, 열두째는 유리 뒤 장면이 쓴다.
// 정점 셰이더에서는 샘플러 없이 textureLoad로만 읽는다.
constexpr uint32_t texture_binding(uint32_t i) { return i == 0 ? 1 : i < 6 ? 2 + i : 6 + i; }
inline constexpr uint32_t kMaxFrameUniform = 16384;
// 파이프라인 하나가 읽는 저장 버퍼 수 (binding 9, 10, 11)
inline constexpr uint32_t kStorageBuffers = 3;
// 계산 파이프라인 하나가 쓰는 것의 상한: 샘플러로 읽는 텍스처, 읽고 쓰는 저장 버퍼, 쓰는 저장 텍스처
inline constexpr uint32_t kComputeTextures = 4;
inline constexpr uint32_t kComputeBuffers = 4;
inline constexpr uint32_t kComputeImages = 2;

// 창(또는 캔버스)에 보여 줄 때 쓴다. 비워 두면 오프스크린 장치다.
struct SurfaceDesc {
  // Vulkan: 창 시스템이 요구하는 인스턴스 확장(SDL_Vulkan_GetInstanceExtensions가 주는 것).
  std::vector<const char*> instance_extensions;
  // Vulkan: 만든 인스턴스(VkInstance)를 받아 VkSurfaceKHR를 정수로 돌려준다. 0이면 실패.
  // 장치가 표면을 가져가 지울 때 함께 지운다.
  std::function<uint64_t(void* vk_instance)> create_surface;
  // Metal: 그릴 CAMetalLayer를 돌려준다. nullptr이면 실패.
  std::function<void*()> metal_layer;
  // WebGPU: 그릴 캔버스의 CSS 선택자(예: "#canvas").
  std::string canvas_selector;
};

struct DeviceDesc {
  bool validation = true;  // Vulkan 검증 레이어 (있으면 켠다)
  // 검증 오류를 여기에도 센다. 장치를 지울 때(안 지운 객체) 나는 오류까지 보려면 장치보다 오래 사는 변수를 준다.
  uint32_t* validation_error_sink = nullptr;
  // 있으면 present로 창에 보여 줄 수 있다.
  const SurfaceDesc* surface = nullptr;
};

struct DeviceInfo {
  Backend backend;
  std::string adapter;  // 장치 이름 (llvmpipe, SwiftShader 같은)
  std::string driver;
  bool validation = false;  // 검증 레이어가 실제로 켜졌는가
};

struct TextureDesc {
  uint32_t width = 0;
  uint32_t height = 0;
  Format format = Format::RGBA8Unorm;  // Depth32Float이면 깊이 타깃(읽기 안 됨)
  // 색 텍스처(RGBA8, RGBA16Float)는 늘 그리기 대상이면서 셰이더에서 읽을 수 있고 write_texture로 채울 수 있다.
  // RGBA16Float는 HDR 장면·후처리용이다(half float, 선형 필터 가능).
  // 블록 압축 꼴(BC*)은 읽기 전용이고 upload_texture로만 채운다. 웹(WebGPU)에서는 가로·세로가 4의 배수여야 한다.
  uint32_t mips = 1;  // 밉 단계 수 (1이면 밉 없음). 샘플러는 단계 사이를 선형으로 섞는다.
  // 1보다 크면 3D 텍스처(가로 × 세로 × 깊이). 3D 텍스처는 그리기 대상이 될 수 없고, 계산 셰이더만 읽고 쓴다
  // (구름 잡음, 볼륨 안개, 바람 격자). write_texture로 채울 때는 깊이 순서로 판을 이어 준다. 밉은 하나만.
  uint32_t depth = 1;
  // 참이면 계산 셰이더의 저장 텍스처(texture_storage_2d/3d, 쓰기 전용)로도 쓸 수 있다. is_storage_format인 꼴만.
  bool storage = false;
};

namespace BufferUsage {
inline constexpr uint32_t Vertex = 1;
inline constexpr uint32_t Index = 2;  // 인덱스는 uint32
inline constexpr uint32_t Uniform = 4;
// 저장 버퍼: 그리기 파이프라인은 읽기만 하고(정점·조각 셰이더, binding 9~11), 계산 파이프라인은 읽고 쓴다.
inline constexpr uint32_t Storage = 8;
// 간접 그리기·디스패치의 인자 버퍼 (Draw::indirect, Dispatch::indirect)
inline constexpr uint32_t Indirect = 16;
}  // namespace BufferUsage

struct BufferDesc {
  uint64_t size = 0;
  uint32_t usage = 0;  // BufferUsage 비트
};

enum class VertexFormat { Float32x2, Float32x3, Float32x4, Unorm8x4 };

struct VertexAttribute {
  uint32_t location = 0;
  VertexFormat format = VertexFormat::Float32x3;
  uint32_t offset = 0;
};

// 정점 버퍼 하나(slot 0)의 배치. stride가 0이면 정점 버퍼 없이 그린다.
struct VertexLayout {
  uint32_t stride = 0;
  uint32_t attribute_count = 0;
  VertexAttribute attributes[4]{};
};
// 인스턴스마다 한 번 읽는 버퍼(slot 1)의 배치: 같은 메시를 한 번에 여러 곳에 그릴 때의 자리 값. stride가 0이면 안 쓴다.
// 정점 버퍼(slot 0)가 있는 파이프라인에서만 쓴다.
using InstanceLayout = VertexLayout;

enum class CullMode { None, Back };
// 섞기: Alpha = src*a + dst*(1-a) (알파도 같은 식), Add = src + dst (블룸 합치기),
// Over = 색은 Alpha처럼 섞고 대상의 알파는 그대로 둔다(HDR 장면의 알파 칸에 든 거리를 지키는 데칼).
// Multiply = src * dst, 대상의 알파는 그대로 (색유리).
enum class Blend { Off, Alpha, Add, Over, Multiply };
enum class CompareOp { Always, Greater, GreaterEqual };

struct PipelineDesc {
  const ShaderBlob* shader = nullptr;
  const char* vertex_entry = "vs_main";
  const char* fragment_entry = "fs_main";
  Format color_format = Format::RGBA8Unorm;
  VertexLayout vertex;
  InstanceLayout instance;
  // 앞면은 반시계(CCW, y 위쪽 NDC 기준). Back이면 시계 방향 면을 버린다.
  CullMode cull = CullMode::None;
  Format depth_format = Format::Undefined;  // Undefined면 깊이 없음
  CompareOp depth_compare = CompareOp::Greater;
  bool depth_write = true;
  // group(0) binding(0) 유니폼 블록 크기(바이트). 0이면 유니폼을 쓰지 않는다.
  uint32_t uniform_size = 0;
  // group(0) binding(1) 텍스처와 binding(2) 샘플러를 쓴다. 유니폼도 있어야 한다(uniform_size > 0).
  bool texture = false;
  // 텍스처를 여럿 쓸 때 그 수(1~12). binding(1)이 첫째, binding(3)~(7)이 둘째~여섯째, (12)~(17)이 일곱째~열두째,
  // 샘플러는 binding(2) 하나 (texture_binding).
  // 0이면 texture가 참일 때 1이다.
  uint32_t textures = 0;
  // group(0) binding(8) 프레임 유니폼 블록(바이트, 동적 오프셋 없음): 그리기마다 같은 큰 자료(광원 목록·그림자 행렬).
  // 텍스처를 쓰는 파이프라인에서만 (0이면 없음). 16 KiB 이하.
  uint32_t frame_uniform_size = 0;
  // 참이면 group(0) binding(9)·(10)·(11)에 읽기 전용 저장 버퍼 셋(var<storage, read>, 정점·조각 셰이더)을 둔다.
  // 레이트레이싱 BVH(마디·삼각형·위층)나 계산 셰이더가 만든 입자 목록을 읽는 데 쓴다. frame_uniform_size도 있어야 한다.
  bool storage = false;
  // 샘플러가 가장자리에서 되풀이한다(재질 그림). 거짓이면 가장자리 고정(후처리).
  bool repeat = false;
  // 알파 섞기(곧은 알파): 색 = src*a + dst*(1-a), 알파 = src + dst*(1-a). blend_mode가 Off가 아니면 그것을 쓴다.
  bool blend = false;
  Blend blend_mode = Blend::Off;
  uint8_t write_mask = 15;  // 쓰는 칸: 1 r, 2 g, 4 b, 8 a

  uint32_t texture_count() const { return textures ? textures : texture ? 1u : 0u; }
  Blend effective_blend() const { return blend_mode != Blend::Off ? blend_mode : blend ? Blend::Alpha : Blend::Off; }
};

// 그리기를 이 사각형 안으로 자른다(픽셀, 왼쪽 위 원점).
struct Rect {
  int32_t x = 0;
  int32_t y = 0;
  uint32_t width = 0;
  uint32_t height = 0;
};

struct Draw {
  PipelineHandle pipeline;
  uint32_t count = 0;          // 정점 수, 또는 indices가 있으면 인덱스 수
  BufferHandle vertices;       // 파이프라인에 정점 배치가 있으면 필요
  BufferHandle indices;        // 없으면 인덱스 없이 그린다
  BufferHandle uniforms;       // 파이프라인이 유니폼을 쓰면 필요
  uint32_t uniform_offset = 0;  // kUniformAlign의 배수
  uint32_t instances = 1;
  BufferHandle instance_data;    // 파이프라인에 인스턴스 배치가 있으면 필요 (BufferUsage::Vertex)
  uint64_t instance_offset = 0;  // 첫 인스턴스가 있는 바이트 (4의 배수)
  TextureHandle texture;       // 파이프라인이 텍스처를 쓰면 필요 (색 텍스처, 이 패스의 색 타깃이면 안 됨)
  TextureHandle more[kMaxTextures - 1];  // 파이프라인이 텍스처를 둘 이상 쓰면 둘째~열두째 (binding 3~7, 12~17)
  BufferHandle frame_uniforms;  // 파이프라인에 frame_uniform_size가 있으면 필요 (binding 8, 앞에서부터)
  BufferHandle storage[kStorageBuffers];  // 파이프라인이 storage를 쓰면 필요 (binding 9~11, BufferUsage::Storage, 통째로)
  // 있으면 셰이더의 하드웨어 광선 질의 판(ShaderBlob::spirv_rq)으로 그린다: binding 18에 이 위층 가속 구조를 묶는다.
  // 없거나 그 판이 없는 셰이더면 소프트웨어 판으로 그린다. Device::ray_query()가 참일 때만 만들 수 있다.
  AccelHandle accel;
  uint32_t first_index = 0;    // indices가 있을 때 시작 인덱스
  int32_t base_vertex = 0;     // indices가 있을 때 인덱스에 더하는 값
  // 있으면 간접 그리기: 그릴 수를 GPU가 버퍼에 적어 둔다 (BufferUsage::Indirect).
  // indices가 없으면 indirect_offset에서 u32 넷 (정점 수, 인스턴스 수, 첫 정점, 첫 인스턴스),
  // 있으면 다섯 (인덱스 수, 인스턴스 수, 첫 인덱스, 정점 더하기, 첫 인스턴스). count와 instances는 무시한다.
  BufferHandle indirect;
  uint64_t indirect_offset = 0;  // 4의 배수
  bool clip = false;           // 참이면 clip_rect 밖은 그리지 않는다(타깃 밖은 잘라 낸다)
  Rect clip_rect;
};

// 하드웨어 광선 추적의 아래층: 삼각형 목록 하나 (물체 공간). 짓는 동안만 읽는다.
struct MeshAccelDesc {
  std::span<const float> positions;  // 삼각형마다 꼭짓점 셋 × xyz (float 9개)
  bool opaque = true;     // 거짓이면 닿은 삼각형마다 셰이더가 고른다 (오려 내기, 물, 유리)
  bool fast_build = false;  // 프레임마다 다시 짓는 메시 (뼈대): 짓는 시간을 줄인다
};
// 위층의 인스턴스 하나
struct AccelInstance {
  AccelHandle mesh;
  float transform[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};  // 물체 → 광선 공간 3×4, 행 우선
  uint32_t custom_index = 0;  // 셰이더의 instance_custom_data (24비트)
};

// 계산 파이프라인 (C7 0단계). 바인딩은 group(0) 하나에 이 순서로 둔다 (두 백엔드 같은 규칙):
//   binding(0)  유니폼 블록 (uniform_size > 0일 때, 동적 오프셋)
//   binding(1)  샘플러 (선형, 가장자리 되풀이 repeat 또는 고정)
//   binding(2)~(5)   샘플러로 읽는 텍스처 (textures개, texture_3d[i]면 texture_3d<f32>, 아니면 texture_2d<f32>)
//   binding(6)~(9)   읽고 쓰는 저장 버퍼 (buffers개, var<storage, read_write>)
//   binding(10)~(11) 쓰기 전용 저장 텍스처 (images개, texture_storage_2d/3d<image_format[i], write>)
// 셰이더의 진입점은 cs_main이 기본이다.
struct ComputePipelineDesc {
  const ShaderBlob* shader = nullptr;
  const char* entry = "cs_main";
  uint32_t uniform_size = 0;
  uint32_t textures = 0;                        // 0..kComputeTextures
  bool texture_3d[kComputeTextures] = {};       // 그 칸이 3D 텍스처인가
  bool repeat = false;                          // 샘플러가 가장자리에서 되풀이 (잡음 볼륨)
  uint32_t buffers = 0;                         // 0..kComputeBuffers
  uint32_t images = 0;                          // 0..kComputeImages
  Format image_format[kComputeImages] = {Format::RGBA16Float, Format::RGBA16Float};
  bool image_3d[kComputeImages] = {};
};

// 계산 셰이더 한 번 부르기: 일 묶음 x × y × z개 (indirect가 있으면 GPU가 그 버퍼에 적은 u32 셋)
struct Dispatch {
  PipelineHandle pipeline;
  uint32_t x = 1, y = 1, z = 1;
  BufferHandle uniforms;
  uint32_t uniform_offset = 0;  // kUniformAlign의 배수
  TextureHandle textures[kComputeTextures];
  BufferHandle buffers[kComputeBuffers];   // BufferUsage::Storage
  TextureHandle images[kComputeImages];    // TextureDesc::storage
  BufferHandle indirect;                   // BufferUsage::Indirect
  uint64_t indirect_offset = 0;
};

struct PassDesc {
  TextureHandle color;
  TextureHandle depth;  // 없으면 깊이 없이 그린다
  float clear[4] = {0, 0, 0, 1};
  float clear_depth = 0.0f;  // reverse-Z: 먼 곳
  bool load = false;         // 참이면 색을 지우지 않고 이전 내용 위에 그린다
  bool load_depth = false;   // 참이면 깊이도 지우지 않는다(앞 패스의 깊이 위에 이어 그린다)
  bool keep_depth = true;    // 거짓이면 이 패스가 끝난 뒤 깊이를 아무도 읽지 않는다: 메모리에 적지 않고 버린다
  const char* label = nullptr;  // GPU 시간을 잴 때 패스 이름 (없으면 "pass")
};

// 패스 하나가 GPU에서 걸린 시간
struct PassTiming {
  std::string label;
  double ms = 0;
};

// 읽은 픽셀: 위에서 아래로, 줄마다 width*4 바이트 (패딩 없음).
using ReadCallback = std::function<void(bool ok, std::span<const uint8_t> rgba)>;
// 셰이더 검사 결과: ok가 거짓이면 message와 줄(1부터, 모르면 0)
using ShaderCheckCallback = std::function<void(bool ok, std::string message, uint32_t line)>;

// render가 센 값 (reset_stats부터). 화면 통계가 읽는다.
struct RenderStats {
  uint64_t passes = 0;
  uint64_t draws = 0;
  uint64_t vertices = 0;  // 그린 정점(인덱스) 수 × 인스턴스 (간접 그리기는 세지 않는다)
  uint64_t dispatches = 0;  // 계산 셰이더 부르기 수
};

// 장치에 잡혀 있는 메모리 (화면 그림, 그림자 지도, 정점, 유니폼 모두). 잠깐 쓰는 올리기 버퍼는 세지 않는다.
// Vulkan은 드라이버가 말한 할당 크기, WebGPU는 크기와 꼴로 계산한 값.
struct MemoryStats {
  uint64_t buffer_bytes = 0, texture_bytes = 0;
  uint32_t buffers = 0, textures = 0;
  uint64_t bytes() const { return buffer_bytes + texture_bytes; }
};

class Device {
public:
  virtual ~Device() = default;
  virtual DeviceInfo info() const = 0;

  virtual TextureHandle create_texture(const TextureDesc& desc) = 0;
  // 텍스처를 지운다(창 크기가 바뀌어 타깃을 다시 만들 때). 핸들은 다시 쓰지 않는다.
  virtual void destroy_texture(TextureHandle texture) = 0;
  virtual PipelineHandle create_pipeline(const PipelineDesc& desc) = 0;
  // initial이 있으면 그 내용으로 채운다(앞부분만이어도 된다). 크기는 4의 배수로 올려 잡는다.
  virtual BufferHandle create_buffer(const BufferDesc& desc, std::span<const uint8_t> initial = {}) = 0;
  // 버퍼를 지운다(크기를 늘려 다시 만들 때). 핸들은 다시 쓰지 않는다.
  virtual void destroy_buffer(BufferHandle buffer) = 0;
  // 버퍼 일부를 바꾼다. offset과 크기는 4의 배수. 다음 render부터 보인다.
  virtual void write_buffer(BufferHandle buffer, uint64_t offset, std::span<const uint8_t> bytes) = 0;
  // 색 텍스처 전체를 채운다. 줄마다 width*bytes_per_pixel 바이트, 위에서 아래로(패딩 없음). 다음 render부터 보인다.
  // RGBA16Float는 화소마다 half 넷(8바이트).
  virtual bool write_texture(TextureHandle texture, std::span<const uint8_t> rgba) = 0;
  // 모든 밉 단계를 한 번에 채운다 (levels[i]는 mip_bytes(꼴, 가로, 세로, i) 바이트). 블록 압축 꼴도 이것으로.
  virtual bool upload_texture(TextureHandle texture, std::span<const std::span<const uint8_t>> levels) = 0;
  // 이 꼴의 텍스처를 만들 수 있는가 (블록 압축 꼴은 장치 기능에 달렸다)
  virtual bool supports(Format format) const = 0;

  // 패스 하나를 기록해 바로 제출한다. 프레임 그래프는 뒤 단계에서 이 위에 얹는다.
  virtual void render(const PassDesc& pass, std::span<const Draw> draws) = 0;

  // 계산 파이프라인을 만든다. 실패하면 id 0 (last_error에 이유).
  virtual PipelineHandle create_compute_pipeline(const ComputePipelineDesc& desc) = 0;
  // 계산 셰이더들을 차례로 부르고 바로 제출한다. 앞 디스패치가 쓴 것을 뒤 디스패치가 읽을 수 있다(사이에 장벽).
  // 다음 render·compute는 여기서 쓴 버퍼·텍스처를 읽을 수 있다. label은 GPU 타이머에 보이는 이름.
  virtual void compute(std::span<const Dispatch> dispatches, const char* label = nullptr) = 0;
  // 버퍼 내용을 읽는다 (시험·입자 부딪힘 사건). Vulkan은 이 안에서, WebGPU는 나중에 콜백을 부른다.
  virtual void read_buffer(BufferHandle buffer, uint64_t offset, uint64_t size, ReadCallback done) = 0;

  // 색 텍스처를 읽는다. Vulkan은 이 안에서 콜백을 부르고, WebGPU는 나중에(다음 이벤트 루프) 부른다.
  // RGBA16Float는 화소마다 half 넷(8바이트)이 그대로 온다.
  virtual void read_texture(TextureHandle texture, ReadCallback done) = 0;
  // 기다리지 않는 읽기 (한 번에 하나): start_read가 여태 기록한 것을 제출하고 바로 돌아온다. read_ready가 참이 되면
  // finish_read가 막지 않고 콜백을 부른다 (그 앞에 부르면 기다린다). 그 사이 이 장치에 다른 일을 시켜도 된다:
  // 제출한 것이 끝나기를 기다린 뒤 하므로 결과는 같다. 따로 만들지 않은 백엔드는 finish_read가 read_texture를 부른다.
  virtual bool start_read(TextureHandle texture) {
    pending_read_ = texture;
    return true;
  }
  virtual bool read_ready() { return true; }
  virtual void finish_read(ReadCallback done) { read_texture(std::exchange(pending_read_, {}), std::move(done)); }

  // 여태 낸 일을 GPU가 끝내면 done(user)을 부른다. 기다리지 않는 백엔드(WebGPU)는 나중에 부르고,
  // 이 함수를 따로 만들지 않은 네이티브는 바로 부른다 (끝난 것은 start_read·read_ready로 안다).
  virtual void when_done(void (*done)(void* user), void* user) { done(user); }

  // 색 텍스처를 창(캔버스)에 보여 준다. width·height는 창의 픽셀 크기이고, 바뀌면 스왑체인을 다시 만든다.
  // 텍스처 크기가 창과 다르면 늘이거나 줄여 채운다. 표면이 없거나 실패하면 false.
  virtual bool present(TextureHandle color, uint32_t width, uint32_t height) = 0;

  // WGSL 셰이더를 장치에서 검사한다 (웹은 WebGPU 컴파일 정보, 나중에 부를 수 있다).
  // 네이티브는 빌드·셰이더 고쳐 보기가 naga로 이미 검사한 SPIR-V를 쓰므로 바로 ok.
  virtual void check_shader(const ShaderBlob& shader, ShaderCheckCallback done) {
    (void)shader;
    done(true, {}, 0);
  }

  // 하드웨어 광선 추적 (Vulkan의 VK_KHR_ray_query). 못 하는 장치와 웹은 거짓이고, 아래 함수는 모두 실패를 돌려준다.
  virtual bool ray_query() const { return false; }
  // 아래층들을 한 번에 짓는다. accels[i]가 비었으면 새로 만들고, 있으면 그 자리에 다시 짓는다 (삼각형 수가 같아야 한다).
  // 하나라도 못 지으면 거짓 (그것의 핸들은 비어 있다).
  virtual bool build_mesh_accels(std::span<const MeshAccelDesc> meshes, std::span<AccelHandle> accels) {
    (void)meshes, (void)accels;
    return false;
  }
  // 위층을 (다시) 짓는다. 인스턴스가 담을 수 있는 수를 넘으면 더 크게 새로 만들고 accel을 바꾼다. 다음 render부터 보인다.
  virtual bool build_scene_accel(AccelHandle& accel, std::span<const AccelInstance> instances) {
    (void)accel, (void)instances;
    return false;
  }
  virtual void destroy_accels(std::span<const AccelHandle> accels) { (void)accels; }

  // GPU 타이머: 패스마다 걸린 시간을 잰다. 장치가 못 재면(웹에서 timestamp-query가 없을 때) false.
  virtual bool gpu_timers() const { return false; }
  // 지난번 부른 뒤로 끝난 패스들의 시간. WebGPU는 몇 프레임 늦게 온다. 못 재면 빈 목록.
  virtual std::vector<PassTiming> take_timings() { return {}; }

  const RenderStats& stats() const { return stats_; }
  void reset_stats() { stats_ = {}; }
  const MemoryStats& memory() const { return memory_; }

  // 검증 레이어가 보고한 오류 수 (Vulkan). 테스트는 0이어야 통과한다.
  virtual uint32_t validation_errors() const { return 0; }
  // 마지막 오류 설명 (만들기 실패 등)
  virtual std::string last_error() const = 0;

protected:
  // 백엔드의 render가 부른다
  void count(std::span<const Draw> draws) {
    ++stats_.passes;
    for (const Draw& d : draws) {
      ++stats_.draws;
      if (!d.indirect.id) stats_.vertices += uint64_t(d.count) * (d.instances ? d.instances : 1);
    }
  }
  void count(std::span<const Dispatch> dispatches) { stats_.dispatches += dispatches.size(); }

  // 백엔드가 만들고 지울 때 부른다
  void track_buffer(uint64_t bytes, bool add) {
    memory_.buffer_bytes += add ? bytes : 0 - bytes;
    memory_.buffers += add ? 1u : ~0u;
  }
  void track_texture(uint64_t bytes, bool add) {
    memory_.texture_bytes += add ? bytes : 0 - bytes;
    memory_.textures += add ? 1u : ~0u;
  }

private:
  RenderStats stats_;
  MemoryStats memory_;

protected:
  TextureHandle pending_read_;  // start_read로 읽는 중인 것
};

// 바이트로 보기: create_buffer/write_buffer에 구조체 배열을 넘길 때 쓴다.
template <class T>
std::span<const uint8_t> as_bytes(std::span<const T> items) {
  return {reinterpret_cast<const uint8_t*>(items.data()), items.size_bytes()};
}
template <class T>
std::span<const uint8_t> as_bytes(const T& item) {
  return {reinterpret_cast<const uint8_t*>(&item), sizeof(T)};
}

#if defined(__EMSCRIPTEN__)
// 브라우저의 WebGPU는 비동기라서 장치가 준비되면 ready를 부른다. 실패하면 장치는 nullptr, 이유는 error.
using DeviceReadyFn = std::function<void(std::unique_ptr<Device> device, std::string error)>;
void create_webgpu_device(const DeviceDesc& desc, DeviceReadyFn ready);
#else
// 장치가 없으면 nullptr를 돌려주고 이유를 error에 적는다.
std::unique_ptr<Device> create_vulkan_device(const DeviceDesc& desc, std::string* error);
#if defined(__APPLE__)
std::unique_ptr<Device> create_metal_device(const DeviceDesc& desc, std::string* error);
#endif
// 이 기계에서 create_native_device가 쓸 백엔드: macOS는 Metal, 그 밖은 Vulkan. 환경 변수 PRISM_GPU=vulkan|metal이 앞선다.
Backend native_backend();
std::unique_ptr<Device> create_native_device(const DeviceDesc& desc, std::string* error);
#endif

}  // namespace prism::gpu
