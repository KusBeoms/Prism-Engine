// 그림 파일 읽기 (C2, 기능 7): PNG, JPG, TGA, HDR(Radiance), EXR, KTX2, WebP를 RGBA로 푼다.
// 바깥 라이브러리 없이 직접 짠 디코더다. 8비트 그림은 rgba8, HDR·EXR·16비트 float은 rgbaf(선형)로 준다.
// KTX2의 BC 압축 블록은 풀지 않고 그대로 blocks에 담는다 (압축 텍스처로 바로 올린다, 기능 8).
#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace prism::image {

// 블록 압축 꼴 (4×4 화소 블록)
enum class Block { None, BC1, BC3, BC4, BC5, BC7 };
inline constexpr uint32_t block_bytes(Block b) { return b == Block::BC1 || b == Block::BC4 ? 8u : 16u; }

struct Image {
  uint32_t width = 0;
  uint32_t height = 0;
  std::vector<uint8_t> rgba8;  // 8비트 RGBA (위에서 아래로)
  std::vector<float> rgbaf;    // 또는 float RGBA (HDR, 선형)
  std::vector<uint16_t> gray16;  // 16비트 PNG면 첫 채널(회색이나 빨강)의 16비트 값도 (높이 지도용), 아니면 빈다
  Block block = Block::None;   // 압축 블록이면 blocks에 담는다 (rgba8·rgbaf는 비었다)
  std::vector<uint8_t> blocks;
  bool srgb = true;            // 8비트 색이 sRGB인가 (KTX2가 알려 준다, 나머지는 참)
  std::string format;          // "png" "jpg" …

  bool hdr() const { return !rgbaf.empty(); }
  bool empty() const { return width == 0 || height == 0; }
};

// 파일 머리로 꼴을 알아내 푼다
bool decode(std::span<const uint8_t> bytes, Image* out, std::string* error);
bool load(const std::string& path, Image* out, std::string* error);
// 읽을 수 있는 확장자 (점 없이 작은 글자)
const std::vector<std::string>& extensions();
bool is_image_path(std::string_view path);

// 꼴마다
bool decode_png(std::span<const uint8_t> bytes, Image* out, std::string* error);
bool decode_jpeg(std::span<const uint8_t> bytes, Image* out, std::string* error);
bool decode_tga(std::span<const uint8_t> bytes, Image* out, std::string* error);
bool decode_hdr(std::span<const uint8_t> bytes, Image* out, std::string* error);
bool decode_exr(std::span<const uint8_t> bytes, Image* out, std::string* error);
bool decode_ktx2(std::span<const uint8_t> bytes, Image* out, std::string* error);
bool decode_webp(std::span<const uint8_t> bytes, Image* out, std::string* error);

// zlib(머리·adler32 있음)과 날 deflate 풀기. PNG, EXR(ZIP), FBX가 쓴다.
bool inflate_zlib(std::span<const uint8_t> in, std::vector<uint8_t>* out, std::string* error);
bool inflate_raw(std::span<const uint8_t> in, std::vector<uint8_t>* out, std::string* error, size_t* used = nullptr);
// zlib으로 줄인다 (FBX·PNG 쓰기). level 0이면 줄이지 않는 블록만.
std::vector<uint8_t> deflate_zlib(std::span<const uint8_t> in, int level = 6);

// 날 deflate를 조각으로 푼다 (큰 파일을 통째로 올리지 않게). source는 다음 조각(끝이면 빈 것), sink는 푼 조각을 받는다
// (거짓이면 멈춤). 푼 크기가 max_out을 넘으면 실패한다.
using InflateSource = std::function<std::span<const uint8_t>()>;
using InflateSink = std::function<bool(std::span<const uint8_t>)>;
bool inflate_stream(const InflateSource& source, const InflateSink& sink, uint64_t max_out, std::string* error);
// 날 deflate를 조각으로 쓴다. 조각마다 한 블록이라 쓰는 메모리는 조각 크기에 비례한다.
class DeflateWriter {
public:
  explicit DeflateWriter(int level = 6) : level_(level) {}
  void write(std::span<const uint8_t> chunk, bool last, std::vector<uint8_t>* out);  // out 뒤에 붙인다

private:
  int level_;
  uint64_t bits_ = 0;
  int count_ = 0;
};

// RGBA8을 PNG 파일 내용으로 (작은 미리보기를 글·파일로 넘길 때)
std::vector<uint8_t> encode_png(std::span<const uint8_t> rgba, uint32_t width, uint32_t height);

// HDR → 8비트 (보기용: 노출 1, 감마 2.2 sRGB)
void to_rgba8(Image& img);
// 8비트 → float (sRGB면 선형으로)
void to_rgbaf(Image& img);
// 블록 압축을 풀어 rgba8로 (BC1·3·4·5·7)
bool decompress_blocks(Image& img, std::string* error);

// ---------------- GPU에 올리기 (기능 8) ----------------
// 밉 사슬을 만들 때 값의 뜻: sRGB 색(선형으로 풀어 평균), 그냥 값(거칠기·마스크), 탄젠트 공간 법선(xy를 벡터로 평균)
enum class MipKind { Srgb, Linear, Normal };
// rgba8에서 1×1까지의 밉 사슬 (0단계는 원본 복사)
std::vector<std::vector<uint8_t>> mip_chain(std::span<const uint8_t> rgba, uint32_t width, uint32_t height,
                                            MipKind kind);
// RGBA8을 블록으로 줄인다: BC1(색, 알파 없음), BC3(색+알파), BC4(R), BC5(R·G: 법선). 가장자리 블록은 마지막 화소를 되풀이.
// 다른 꼴(BC7, None)은 빈 것을 준다.
std::vector<uint8_t> encode_blocks(std::span<const uint8_t> rgba, uint32_t width, uint32_t height, Block block);
// 알파가 255가 아닌 화소가 있는가
bool has_alpha(std::span<const uint8_t> rgba);

}  // namespace prism::image
