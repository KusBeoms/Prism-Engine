// ZIP 읽기·쓰기 (프로젝트 파일 .prism이 쓴다). 4GB·항목 65,535개가 넘으면 ZIP64.
// 자료는 조각으로 흘려 읽고 쓴다: 큰 그림이 많아도 메모리는 항목 표만큼만 쓴다.
// 읽는 쪽은 받은 파일을 믿지 않는다: 폴더 밖을 가리키는 이름, 심볼릭 링크, 겹친 자료, 너무 큰 파일을 여는 자리에서 거절한다.
#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace prism::image {

uint32_t crc32(std::span<const uint8_t> bytes, uint32_t crc = 0);  // 이어서 재려면 앞 값을 준다

struct ZipEntry {
  std::string name;  // "/"로 나눈 상대 경로
  uint64_t size = 0, packed = 0;
  uint64_t offset = 0;  // 파일 안 머리 자리
  uint64_t data = 0;    // 자료 자리 (읽을 때)
  uint32_t crc = 0;
  uint16_t method = 0;  // 0 그대로, 8 deflate
  bool folder = false;
};

struct ZipLimits {
  size_t entries = 100000;
  uint64_t total = uint64_t(64) << 30;    // 다 푼 크기
  uint64_t free_ratio = uint64_t(256) << 20;  // 이보다 크게 풀리면 비율도 본다
  uint32_t ratio = 100;                   // 풀린 크기 / 파일 크기
};

// 폴더 안에 머무는 상대 경로인가 (모든 운영체제에서 쓸 수 있는 이름만)
bool zip_safe_name(std::string_view name);

class ZipReader {
public:
  bool open(const std::filesystem::path& path, std::string* error, const ZipLimits& limits = {});
  void close() { in_.close(); }
  const std::vector<ZipEntry>& entries() const { return entries_; }
  const ZipEntry* find(std::string_view name) const;
  uint64_t total() const { return total_; }
  // 풀어서 넘긴다. 크기와 CRC가 다르면 실패
  bool read(const ZipEntry& e, const std::function<bool(std::span<const uint8_t>)>& sink, std::string* error);
  bool read_text(const ZipEntry& e, uint64_t max_size, std::string* out, std::string* error);
  bool extract(const ZipEntry& e, const std::filesystem::path& to, std::string* error);  // 다 쓴 뒤 바꿔 넣는다
  // 줄인 자료 그대로 (다른 ZIP에 옮길 때)
  bool raw(const ZipEntry& e, const std::function<bool(std::span<const uint8_t>)>& sink, std::string* error);

private:
  std::ifstream in_;
  std::vector<ZipEntry> entries_;
  uint64_t total_ = 0;
};

class ZipWriter {
public:
  explicit ZipWriter(bool force_zip64 = false) : force64_(force_zip64) {}  // force는 시험용
  bool open(const std::filesystem::path& path, std::string* error);
  bool add(const std::string& name, std::string_view bytes, std::string* error);
  bool add_file(const std::string& name, const std::filesystem::path& from, std::string* error);
  bool add_raw(const ZipEntry& e, ZipReader& from, std::string* error);
  bool finish(std::string* error);  // 항목 표를 쓰고 닫는다
  const std::vector<ZipEntry>& entries() const { return entries_; }

private:
  using Next = std::function<std::span<const uint8_t>()>;
  bool stream(const std::string& name, uint64_t size, const Next& next, std::string* error);
  void head(const ZipEntry& e, bool wide);
  void put(const std::vector<uint8_t>& b) { out_.write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size())); at_ += b.size(); }
  std::filesystem::path path_;
  std::ofstream out_;
  std::vector<ZipEntry> entries_;
  uint64_t at_ = 0;
  bool force64_ = false;
};

}  // namespace prism::image
