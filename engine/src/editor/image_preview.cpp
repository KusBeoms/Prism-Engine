// 그림 미리보기 (image_preview.hpp 설명 참고).
#include "prism/editor/image_preview.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <mutex>
#include <vector>

#include "prism/editor/mesh.hpp"
#include "prism/image/image.hpp"

#if !defined(__EMSCRIPTEN__)
#include <condition_variable>
#include <thread>
#endif

namespace prism::editor {
namespace fs = std::filesystem;

namespace {

constexpr size_t kKeep = 2000;  // 기억할 미리보기 수 (한 장에 수십 KB)

float to_linear(float s) { return s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f); }
uint8_t to_srgb8(float l) {
  l = std::clamp(l, 0.0f, 1.0f);
  const float s = l <= 0.0031308f ? l * 12.92f : 1.055f * std::pow(l, 1.0f / 2.4f) - 0.055f;
  return uint8_t(std::lround(s * 255.0f));
}

std::string key_of(const ImagePreviewer::Want& w, int64_t stamp) {
  char b[128];
  std::snprintf(b, sizeof b, "|%lld|%.4f,%.4f,%.4f|%d|%u", static_cast<long long>(stamp), double(w.tint[0]), double(w.tint[1]),
                double(w.tint[2]), int(w.alpha), unsigned(w.size));
  return w.path + b;
}

}  // namespace

std::string make_image_preview(const ImagePreviewer::Want& want) {
  image::Image img;
  std::string error;
  if (!image::load(want.path, &img, &error)) return {};
  if (img.block != image::Block::None && !image::decompress_blocks(img, &error)) return {};
  if (img.hdr()) image::to_rgba8(img);
  if (img.empty() || img.rgba8.size() < size_t(img.width) * img.height * 4) return {};
  static const std::array<float, 256> lut = [] {
    std::array<float, 256> t{};
    for (size_t i = 0; i < 256; ++i) t[i] = to_linear(float(i) / 255.0f);
    return t;
  }();
  const uint32_t side = std::min(img.width, img.height);
  const uint32_t x0 = (img.width - side) / 2, y0 = (img.height - side) / 2;
  const uint32_t n = std::clamp(want.size, 1u, 512u);
  std::vector<uint8_t> out(size_t(n) * n * 4);
  for (uint32_t y = 0; y < n; ++y)
    for (uint32_t x = 0; x < n; ++x) {
      const uint32_t ax = x0 + uint32_t(uint64_t(x) * side / n), bx = std::max(ax + 1, x0 + uint32_t(uint64_t(x + 1) * side / n));
      const uint32_t ay = y0 + uint32_t(uint64_t(y) * side / n), by = std::max(ay + 1, y0 + uint32_t(uint64_t(y + 1) * side / n));
      double c[3] = {0, 0, 0}, a = 0, flat[3] = {0, 0, 0};
      for (uint32_t v = ay; v < by; ++v)
        for (uint32_t u = ax; u < bx; ++u) {
          const uint8_t* p = &img.rgba8[(size_t(v) * img.width + u) * 4];
          const double w = want.alpha ? p[3] / 255.0 : 1.0;
          for (int k = 0; k < 3; ++k) {
            c[k] += double(lut[p[k]]) * w;
            flat[k] += double(lut[p[k]]);
          }
          a += w;
        }
      const double count = double(bx - ax) * double(by - ay);
      uint8_t* o = &out[(size_t(y) * n + x) * 4];
      for (int k = 0; k < 3; ++k) o[k] = to_srgb8(float(a > 0 ? c[k] / a : flat[k] / count) * want.tint[size_t(k)]);
      o[3] = uint8_t(std::lround(a / count * 255.0));
    }
  const std::vector<uint8_t> png = image::encode_png(out, n, n);
  return "data:image/png;base64," + base64_encode({reinterpret_cast<const char*>(png.data()), png.size()});
}

struct ImagePreviewer::Shared {
  std::mutex mu;
  std::map<std::string, std::string> done;  // 열쇠 → 주소 (빈 글이면 못 읽음)
#if !defined(__EMSCRIPTEN__)
  std::map<std::string, bool> queued;
  std::vector<std::pair<std::string, Want>> jobs;
  std::condition_variable cv;
  bool stop = false;
  std::thread worker;

  void loop() {
    std::unique_lock lock(mu);
    for (;;) {
      cv.wait(lock, [&] { return stop || !jobs.empty(); });
      if (stop) return;
      // 마지막에 물은 것부터: 큰 목록을 빨리 넘기면 지나간 타일보다 지금 보이는 타일이 먼저다
      auto [key, want] = std::move(jobs.back());
      jobs.pop_back();
      lock.unlock();
      std::string url = make_image_preview(want);
      lock.lock();
      queued.erase(key);
      keep(key, std::move(url));
    }
  }
#endif
  void keep(const std::string& key, std::string url) {
    if (done.size() >= kKeep) done.clear();
    done[key] = std::move(url);
  }
};

ImagePreviewer::ImagePreviewer() : shared_(std::make_shared<Shared>()) {}

ImagePreviewer::~ImagePreviewer() {
#if !defined(__EMSCRIPTEN__)
  {
    std::lock_guard lock(shared_->mu);
    shared_->stop = true;
  }
  shared_->cv.notify_all();
  if (shared_->worker.joinable()) shared_->worker.join();
#endif
}

ImagePreviewer::State ImagePreviewer::get(const Want& want, std::string* url) {
  std::error_code ec;
  const auto t = fs::last_write_time(fs::path(std::u8string(want.path.begin(), want.path.end())), ec);
  if (ec) return State::Failed;
  const std::string key = key_of(want, int64_t(t.time_since_epoch().count()));
  Shared& s = *shared_;
  std::lock_guard lock(s.mu);
  if (auto it = s.done.find(key); it != s.done.end()) {
    *url = it->second;
    return url->empty() ? State::Failed : State::Ready;
  }
#if defined(__EMSCRIPTEN__)
  if (budget_ <= 0) return State::Pending;
  --budget_;
  *url = make_image_preview(want);
  s.keep(key, *url);
  return url->empty() ? State::Failed : State::Ready;
#else
  if (s.queued.emplace(key, true).second) {
    s.jobs.emplace_back(key, want);
    if (!s.worker.joinable()) s.worker = std::thread([&s] { s.loop(); });
    s.cv.notify_one();
  }
  return State::Pending;
#endif
}

}  // namespace prism::editor
