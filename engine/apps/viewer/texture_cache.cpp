#include "texture_cache.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <vector>

#include "prism/image/image.hpp"

namespace prism::viewer {
namespace {

int64_t stamp_of(const std::string& path) {
  std::error_code ec;
  const auto t = std::filesystem::last_write_time(path, ec);
  return ec ? 0 : int64_t(t.time_since_epoch().count());
}

std::array<std::string, 3> split_files(const std::string& files) {
  std::array<std::string, 3> out;
  size_t at = 0;
  for (std::string& f : out) {
    const size_t end = std::min(files.find('\n', at), files.size());
    f = files.substr(at, end - at);
    at = std::min(end + 1, files.size());
  }
  return out;
}

int64_t stamp_of(const std::string& path, TextureUse use) {
  if (use != TextureUse::Orm) return stamp_of(path);
  uint64_t sum = 0;
  for (const std::string& f : split_files(path)) sum = sum * 1000003u + uint64_t(f.empty() ? 0 : stamp_of(f));
  return int64_t(sum);
}

gpu::Format gpu_block(image::Block b) {
  switch (b) {
    case image::Block::BC1: return gpu::Format::BC1;
    case image::Block::BC3: return gpu::Format::BC3;
    case image::Block::BC5: return gpu::Format::BC5;
    case image::Block::BC7: return gpu::Format::BC7;
    default: return gpu::Format::Undefined;
  }
}

gpu::TextureHandle one_pixel(gpu::Device& device, uint8_t r, uint8_t g, uint8_t b) {
  const gpu::TextureHandle t = device.create_texture({1, 1, gpu::Format::RGBA8Unorm, 1});
  const uint8_t px[4] = {r, g, b, 255};
  if (t.id) device.write_texture(t, px);
  return t;
}

}  // namespace

std::string orm_files(const std::string& ao, const std::string& roughness, const std::string& metallic) {
  return ao.empty() && roughness.empty() && metallic.empty() ? std::string() : ao + "\n" + roughness + "\n" + metallic;
}

bool load_orm(const std::string& files, image::Image* out, std::string* error) {
  const std::array<std::string, 3> file = split_files(files);
  if (file[0] == file[1] && file[1] == file[2]) {
    if (!image::load(file[0], out, error)) return false;
    if (!out->hdr()) return true;
  }
  image::Image pic[3];
  int from[3] = {-1, -1, -1};  // 채널마다 읽을 그림
  uint32_t w = 0, h = 0;
  for (int c = 0; c < 3; ++c) {
    const std::string& f = file[size_t(c)];
    if (f.empty()) continue;
    for (int k = 0; k < c; ++k)
      if (file[size_t(k)] == f) from[c] = from[k];
    if (from[c] >= 0) continue;
    if (!image::load(f, &pic[c], error)) continue;
    if (pic[c].block != image::Block::None && !image::decompress_blocks(pic[c], error)) continue;
    if (pic[c].rgba8.empty() && !pic[c].hdr()) continue;
    from[c] = c;
    w = std::max(w, pic[c].width);
    h = std::max(h, pic[c].height);
  }
  if (!w || !h) return false;
  image::Image img;
  img.width = w;
  img.height = h;
  img.rgba8.assign(size_t(w) * h * 4, 255);
  for (int c = 0; c < 3; ++c) {
    if (from[c] < 0) continue;
    const image::Image& p = pic[from[c]];
    for (uint32_t y = 0; y < h; ++y)
      for (uint32_t x = 0; x < w; ++x) {
        const size_t at = (size_t(uint64_t(y) * p.height / h) * p.width + size_t(uint64_t(x) * p.width / w)) * 4 + size_t(c);
        img.rgba8[(size_t(y) * w + x) * 4 + size_t(c)] =
            p.hdr() ? uint8_t(std::clamp(p.rgbaf[at], 0.0f, 1.0f) * 255.0f + 0.5f) : p.rgba8[at];
      }
  }
  *out = std::move(img);
  return true;
}

gpu::TextureHandle TextureCache::white(gpu::Device& device) {
  if (!white_.id) white_ = one_pixel(device, 255, 255, 255);
  return white_;
}

gpu::TextureHandle TextureCache::flat_normal(gpu::Device& device) {
  if (!flat_.id) flat_ = one_pixel(device, 128, 128, 255);
  return flat_;
}

bool TextureCache::load(gpu::Device& device, const std::string& path, TextureUse use, Entry& e) {
  e.stamp = stamp_of(path, use);
  e.error.clear();
  image::Image img;
  std::string error;
  if (!(use == TextureUse::Orm ? load_orm(path, &img, &error) : image::load(path, &img, &error))) {
    e.error = error;
    return false;
  }
  // 이미 블록으로 든 KTX2: 장치가 그 꼴을 받으면 그대로, 아니면 푼다 (BC7은 못 푼다)
  if (img.block != image::Block::None) {
    const gpu::Format f = gpu_block(img.block);
    const bool aligned = img.width % 4 == 0 && img.height % 4 == 0;
    if (f != gpu::Format::Undefined && device.supports(f) && aligned && !force_rgba8) {
      const gpu::TextureHandle t = device.create_texture({img.width, img.height, f, 1});
      const std::span<const uint8_t> level0[1] = {img.blocks};
      if (!t.id || !device.upload_texture(t, level0)) {
        e.error = "GPU에 올리지 못함: " + device.last_error();
        if (t.id) device.destroy_texture(t);
        return false;
      }
      if (e.texture.id) device.destroy_texture(e.texture);
      e.texture = t;
      e.format = f;
      e.width = img.width;
      e.height = img.height;
      e.mips = 1;
      return true;
    }
    if (!image::decompress_blocks(img, &error)) {
      e.error = error;
      return false;
    }
  }
  if (img.hdr()) image::to_rgba8(img);
  const auto levels = image::mip_chain(img.rgba8, img.width, img.height,
                                       use == TextureUse::Normal ? image::MipKind::Normal
                                       : use == TextureUse::Orm  ? image::MipKind::Linear
                                                                 : image::MipKind::Srgb);
  if (levels.empty()) {
    e.error = "빈 그림";
    return false;
  }
  gpu::Format format = gpu::Format::RGBA8Unorm;
  image::Block block = image::Block::None;
  if (!force_rgba8 && img.width % 4 == 0 && img.height % 4 == 0) {
    block = use == TextureUse::Normal ? image::Block::BC5
            : use == TextureUse::Color && image::has_alpha(img.rgba8) ? image::Block::BC3
                                                                      : image::Block::BC1;
    format = gpu_block(block);
    if (!device.supports(format)) {
      format = gpu::Format::RGBA8Unorm;
      block = image::Block::None;
    }
  }
  std::vector<std::vector<uint8_t>> packed;
  packed.reserve(levels.size());  // span이 가리키는 곳이 옮겨지지 않게
  std::vector<std::span<const uint8_t>> spans;
  uint32_t w = img.width, h = img.height;
  for (const auto& lv : levels) {
    if (block != image::Block::None) {
      packed.push_back(image::encode_blocks(lv, w, h, block));
      spans.emplace_back(packed.back());
    } else {
      spans.emplace_back(lv);
    }
    w = std::max(1u, w / 2);
    h = std::max(1u, h / 2);
  }
  const gpu::TextureHandle t = device.create_texture({img.width, img.height, format, uint32_t(levels.size())});
  if (!t.id || !device.upload_texture(t, spans)) {
    e.error = "GPU에 올리지 못함: " + device.last_error();
    if (t.id) device.destroy_texture(t);
    return false;
  }
  if (e.texture.id) device.destroy_texture(e.texture);
  e.texture = t;
  e.format = format;
  e.width = img.width;
  e.height = img.height;
  e.mips = uint32_t(levels.size());
  return true;
}

gpu::TextureHandle TextureCache::get(gpu::Device& device, const std::string& path, TextureUse use) {
  if (path.empty()) return {};
  auto key = std::make_pair(path, use);
  auto it = entries_.find(key);
  if (it == entries_.end()) {
    Entry e;
    load(device, path, use, e);
    it = entries_.emplace(std::move(key), std::move(e)).first;
  }
  return it->second.texture;
}

int TextureCache::poll(gpu::Device& device, double now_s, double interval_s) {
  if (now_s - last_poll_ < interval_s) return 0;
  last_poll_ = now_s;
  int n = 0;
  for (auto& [key, e] : entries_) {
    const int64_t s = stamp_of(key.first, key.second);
    if (s == e.stamp) continue;
    load(device, key.first, key.second, e);
    ++n;
  }
  return n;
}

const TextureCache::Entry* TextureCache::entry(const std::string& path, TextureUse use) const {
  auto it = entries_.find(std::make_pair(path, use));
  return it == entries_.end() ? nullptr : &it->second;
}

uint64_t TextureCache::bytes() const {
  uint64_t total = 0;
  for (auto& [key, e] : entries_)
    for (uint32_t i = 0; i < e.mips; ++i) total += gpu::mip_bytes(e.format, e.width, e.height, i);
  return total;
}

void TextureCache::clear(gpu::Device& device) {
  for (auto& [key, e] : entries_)
    if (e.texture.id) device.destroy_texture(e.texture);
  entries_.clear();
  if (white_.id) device.destroy_texture(white_);
  if (flat_.id) device.destroy_texture(flat_);
  white_ = flat_ = {};
}

}  // namespace prism::viewer
