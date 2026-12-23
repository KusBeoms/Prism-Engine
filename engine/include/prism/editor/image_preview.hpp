// 그림 파일의 작은 미리보기: 에셋 창이 재질의 바탕색 그림을 보여 줄 때 쓴다 (asset.preview 명령).
// 큰 그림(2K PNG 한 장에 수십 ms)을 푸는 일이 화면을 막지 않게 네이티브는 일꾼 스레드에서 한다.
// 웹은 스레드가 없어 get()을 한 번 부를 때 한 장까지만 바로 푼다. 만든 것은 파일의 바뀐 시각과 함께 기억한다.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>

namespace prism::editor {

class ImagePreviewer {
public:
  ImagePreviewer();
  ~ImagePreviewer();
  ImagePreviewer(const ImagePreviewer&) = delete;
  ImagePreviewer& operator=(const ImagePreviewer&) = delete;

  enum class State { Ready, Pending, Failed };
  struct Want {
    std::string path;                    // 그림 파일
    std::array<float, 3> tint{1, 1, 1};  // 곱할 색 (선형)
    bool alpha = false;                  // 그림의 투명한 곳을 투명하게 둘까 (잎·철망)
    uint32_t size = 128;                 // 정사각형 한 변 (화소)
  };
  // 다 됐으면 url에 "data:image/png;base64,…"를 준다. 아니면 만들기를 시작한다
  State get(const Want& want, std::string* url);
  // 이번 명령에서 바로 풀 수 있는 장 수를 새로 센다 (웹). 명령마다 한 번 부른다
  void begin() { budget_ = 1; }

  struct Shared;

private:
  std::shared_ptr<Shared> shared_;
  int budget_ = 1;
};

// 그림 하나를 줄여 PNG로 (못 읽으면 빈 글). 선형 빛으로 평균한다. 정사각형이 아니면 가운데를 쓴다
std::string make_image_preview(const ImagePreviewer::Want& want);

}  // namespace prism::editor
