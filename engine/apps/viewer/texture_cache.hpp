// 재질 그림을 GPU 텍스처로 (C2, 기능 7·8). 파일 경로와 쓰임(색·법선)마다 하나를 올려 두고 같이 쓴다.
// 올릴 때: 밉 사슬을 만들고, 장치가 블록 압축(BC)을 받으면 색은 BC1(알파 있으면 BC3), 법선은 BC5로 줄인다.
//          거칠기·AO·금속도는 세 파일을 한 장(R 가림, G 거칠기, B 금속도)으로 묶어 BC1로.
//          받지 않으면(또는 크기가 4의 배수가 아니면) RGBA8 밉으로. KTX2에 든 BC 블록은 풀지 않고 그대로 올린다.
// 파일이 바뀌면(바뀐 시각) poll이 다시 올린다 → 실행 중에 그림을 고쳐도 바로 보인다(기능 202).
// 못 읽은 그림은 빈 핸들(0)을 주고 이유를 기억한다. 그리개는 대신 흰색·평평한 법선을 쓴다.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <utility>

#include "prism/gpu/device.hpp"
#include "prism/image/image.hpp"

namespace prism::viewer {

enum class TextureUse { Color, Normal, Orm };

// 가림(R)·거칠기(G)·금속도(B) 그림 파일을 한 장으로 묶는다. files는 orm_files가 만든 열쇠 (빈 줄은 1로 채운다).
// 셋이 같은 파일이면 그대로 읽는다. 하나라도 읽으면 true, 못 읽은 파일의 까닭은 error에.
std::string orm_files(const std::string& ao, const std::string& roughness, const std::string& metallic);  // 셋 다 비면 빈 글
bool load_orm(const std::string& files, image::Image* out, std::string* error);

class TextureCache {
public:
  // 읽어 올린 텍스처 (못 읽으면 0). 처음 부를 때 파일을 읽는다. Orm의 path는 orm_files 열쇠.
  gpu::TextureHandle get(gpu::Device& device, const std::string& path, TextureUse use);
  // 바뀐 파일을 다시 올린다. 다시 올린 수. 너무 자주 보지 않게 interval_s마다만 파일 시각을 본다.
  int poll(gpu::Device& device, double now_s, double interval_s = 0.5);
  // 흰 1×1과 평평한 법선 1×1 (그림이 없을 때 묶는다)
  gpu::TextureHandle white(gpu::Device& device);
  gpu::TextureHandle flat_normal(gpu::Device& device);
  void clear(gpu::Device& device);

  struct Entry {
    gpu::TextureHandle texture;
    int64_t stamp = 0;  // 파일 바뀐 시각
    gpu::Format format = gpu::Format::Undefined;
    uint32_t width = 0, height = 0, mips = 0;
    std::string error;
  };
  const Entry* entry(const std::string& path, TextureUse use) const;
  // 올린 텍스처 수, 그 GPU 바이트 (통계)
  size_t size() const { return entries_.size(); }
  uint64_t bytes() const;
  // 장치가 BC를 받아도 RGBA8로 올린다 (비교·시험용)
  bool force_rgba8 = false;

private:
  bool load(gpu::Device& device, const std::string& path, TextureUse use, Entry& e);
  std::map<std::pair<std::string, TextureUse>, Entry> entries_;
  gpu::TextureHandle white_, flat_;
  double last_poll_ = -1e9;
};

}  // namespace prism::viewer
