// ZIP (APPNOTE 6.3.x): 그대로 담기와 deflate, UTF-8 이름, ZIP64. 암호·나눈 파일은 받지 않는다.
#include "prism/image/zip.hpp"

#include <algorithm>
#include <array>
#include <set>

#include "prism/image/image.hpp"

namespace prism::image {
namespace fs = std::filesystem;
namespace {
constexpr size_t kChunk = size_t(1) << 20;
constexpr uint64_t kMax32 = 0xffffffffull;

const std::array<std::array<uint32_t, 256>, 8>& crc_tables() {
  static const auto t = [] {
    std::array<std::array<uint32_t, 256>, 8> r{};
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (c & 1u ? 0xEDB88320u : 0u);
      r[0][i] = c;
    }
    for (size_t k = 1; k < 8; ++k)
      for (size_t i = 0; i < 256; ++i) r[k][i] = (r[k - 1][i] >> 8) ^ r[0][r[k - 1][i] & 0xff];
    return r;
  }();
  return t;
}

void w16(std::vector<uint8_t>& o, uint32_t v) {
  o.push_back(uint8_t(v));
  o.push_back(uint8_t(v >> 8));
}
void w32(std::vector<uint8_t>& o, uint64_t v) {
  for (int i = 0; i < 4; ++i) o.push_back(uint8_t(v >> (i * 8)));
}
void w64(std::vector<uint8_t>& o, uint64_t v) {
  for (int i = 0; i < 8; ++i) o.push_back(uint8_t(v >> (i * 8)));
}
uint64_t rd(const uint8_t* p, int n) {
  uint64_t v = 0;
  for (int i = 0; i < n; ++i) v |= uint64_t(p[i]) << (i * 8);
  return v;
}

bool fail(std::string* error, std::string why) {
  if (error) *error = std::move(why);
  return false;
}

// 이미 압축된 꼴
bool packed_ext(std::string_view name) {
  const size_t dot = name.rfind('.');
  if (dot == std::string_view::npos) return false;
  std::string e(name.substr(dot + 1));
  for (char& c : e) c = char(std::tolower(static_cast<unsigned char>(c)));
  for (const char* k : {"png", "jpg", "jpeg", "webp", "ktx2", "exr", "ogg", "mp3", "flac", "zip", "usdz"})
    if (e == k) return true;
  return false;
}
}  // namespace

uint32_t crc32(std::span<const uint8_t> d, uint32_t crc) {
  const auto& t = crc_tables();
  crc = ~crc;
  size_t i = 0;
  for (; i + 8 <= d.size(); i += 8) {
    const uint32_t a = crc ^ uint32_t(rd(&d[i], 4)), b = uint32_t(rd(&d[i + 4], 4));
    crc = t[7][a & 0xff] ^ t[6][(a >> 8) & 0xff] ^ t[5][(a >> 16) & 0xff] ^ t[4][a >> 24] ^ t[3][b & 0xff] ^
          t[2][(b >> 8) & 0xff] ^ t[1][(b >> 16) & 0xff] ^ t[0][b >> 24];
  }
  for (; i < d.size(); ++i) crc = (crc >> 8) ^ t[0][(crc ^ d[i]) & 0xff];
  return ~crc;
}

bool zip_safe_name(std::string_view name) {
  if (name.empty() || name.size() > 512) return false;
  for (char c : name)
    if (static_cast<unsigned char>(c) < 32 || c == 127 || std::string_view("\\:*?\"<>|").find(c) != std::string_view::npos) return false;
  size_t start = 0;
  while (start <= name.size()) {
    const size_t end = std::min(name.find('/', start), name.size());
    const std::string_view part = name.substr(start, end - start);
    // 빈 칸은 맨 앞의 /이거나 //이다. 점·빈칸으로 끝나면 윈도우가 다른 이름으로 바꾼다 (.과 ..도 여기 걸린다)
    if (part.empty() || part.back() == '.' || part.back() == ' ') return false;
    std::string stem(part.substr(0, part.find('.')));
    for (char& c : stem) c = char(std::toupper(static_cast<unsigned char>(c)));
    if (stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL") return false;
    if (stem.size() == 4 && (stem.starts_with("COM") || stem.starts_with("LPT")) && stem[3] >= '0' && stem[3] <= '9') return false;
    start = end + 1;
  }
  return true;
}

// ---------------------------------------------------------------- 읽기

const ZipEntry* ZipReader::find(std::string_view name) const {
  auto it = std::lower_bound(entries_.begin(), entries_.end(), name, [](const ZipEntry& e, std::string_view n) { return e.name < n; });
  return it != entries_.end() && it->name == name ? &*it : nullptr;
}

bool ZipReader::open(const fs::path& path, std::string* error, const ZipLimits& lim) {
  entries_.clear();
  total_ = 0;
  in_.close();
  in_.clear();
  in_.open(path, std::ios::binary);
  if (!in_) return fail(error, "파일을 열 수 없음");
  in_.seekg(0, std::ios::end);
  const uint64_t size = uint64_t(std::max<std::streamoff>(0, in_.tellg()));
  auto get = [&](uint64_t at, uint8_t* to, size_t n) {
    if (at > size || n > size - at) return false;
    in_.clear();
    in_.seekg(std::streamoff(at));
    in_.read(reinterpret_cast<char*>(to), std::streamsize(n));
    return size_t(in_.gcount()) == n;
  };
  // 끝 표시 찾기 (뒤에 설명글이 최대 64KB)
  std::vector<uint8_t> tail(size_t(std::min<uint64_t>(size, 65535 + 22)));
  if (size < 22 || !get(size - tail.size(), tail.data(), tail.size())) return fail(error, "ZIP 파일이 아님 (너무 짧음)");
  size_t e = std::string::npos;
  for (size_t i = tail.size() - 22 + 1; i-- > 0;)
    if (rd(&tail[i], 4) == 0x06054b50 && i + 22 + rd(&tail[i + 20], 2) == tail.size()) {
      e = i;
      break;
    }
  if (e == std::string::npos) return fail(error, "ZIP 파일이 아니거나 끝이 잘림");
  const uint64_t eocd = size - tail.size() + e;
  uint64_t count = rd(&tail[e + 10], 2), dir_size = rd(&tail[e + 12], 4), dir_at = rd(&tail[e + 16], 4), dir_end = eocd;
  if (rd(&tail[e + 4], 2) != 0 && rd(&tail[e + 4], 2) != 0xffff) return fail(error, "여러 파일로 나눈 ZIP은 열 수 없음");
  uint8_t loc[20], z[56];
  if (eocd >= 20 && get(eocd - 20, loc, 20) && rd(loc, 4) == 0x07064b50) {
    const uint64_t at = rd(loc + 8, 8);
    if (!get(at, z, 56) || rd(z, 4) != 0x06064b50) return fail(error, "ZIP64 끝 표시가 깨짐");
    count = rd(z + 32, 8);
    dir_size = rd(z + 40, 8);
    dir_at = rd(z + 48, 8);
    dir_end = at;
  }
  if (count > lim.entries) return fail(error, "항목이 너무 많음 (" + std::to_string(count) + "개, 최대 " + std::to_string(lim.entries) + "개)");
  if (dir_at > dir_end || dir_size > dir_end - dir_at) return fail(error, "ZIP 항목 표 자리가 틀림");
  if (dir_size > count * (46 + 3 * 65535ull) || dir_size > (uint64_t(1) << 28)) return fail(error, "ZIP 항목 표가 너무 큼");
  std::vector<uint8_t> dir(static_cast<size_t>(dir_size));
  if (!get(dir_at, dir.data(), dir.size())) return fail(error, "ZIP 항목 표를 읽지 못함");
  std::set<std::string> seen;
  size_t p = 0;
  for (uint64_t i = 0; i < count; ++i) {
    if (dir.size() - p < 46 || rd(&dir[p], 4) != 0x02014b50) return fail(error, "ZIP 항목 표가 깨짐");
    const uint8_t* h = &dir[p];
    const size_t nn = size_t(rd(h + 28, 2)), xn = size_t(rd(h + 30, 2)), cn = size_t(rd(h + 32, 2));
    if (dir.size() - p - 46 < nn + xn + cn) return fail(error, "ZIP 항목 표가 깨짐");
    ZipEntry en;
    en.name.assign(reinterpret_cast<const char*>(h + 46), nn);
    en.method = uint16_t(rd(h + 10, 2));
    en.crc = uint32_t(rd(h + 16, 4));
    en.packed = rd(h + 20, 4);
    en.size = rd(h + 24, 4);
    en.offset = rd(h + 42, 4);
    for (const uint8_t *x = h + 46 + nn, *xe = x + xn; xe - x >= 4;) {
      const size_t id = size_t(rd(x, 2)), n = size_t(rd(x + 2, 2));
      x += 4;
      if (size_t(xe - x) < n) break;
      if (id == 1) {
        size_t at = 0;
        for (uint64_t* v : {&en.size, &en.packed, &en.offset})
          if (*v == kMax32) {
            if (at + 8 > n) return fail(error, "ZIP64 크기가 없음: " + en.name);
            *v = rd(x + at, 8);
            at += 8;
          }
      }
      x += n;
    }
    const uint32_t flags = uint32_t(rd(h + 8, 2)), attr = uint32_t(rd(h + 38, 4)), kind = (attr >> 16) & 0170000;
    p += 46 + nn + xn + cn;
    if (!en.name.empty() && en.name.back() == '/') {
      en.folder = true;
      en.name.pop_back();
    }
    if (!zip_safe_name(en.name)) return fail(error, "폴더 밖을 가리키거나 쓸 수 없는 이름: " + en.name.substr(0, 200));
    if (kind != 0 && kind != 0100000 && kind != 0040000) return fail(error, "심볼릭 링크나 특수 파일은 열지 않음: " + en.name);
    if (flags & (1u | 64u)) return fail(error, "암호가 걸린 ZIP은 열 수 없음");
    if (en.method != 0 && en.method != 8) return fail(error, "모르는 압축 방식: " + en.name);
    if (en.method == 0 && en.packed != en.size) return fail(error, "크기가 맞지 않음: " + en.name);
    std::string key = en.name;
    for (char& c : key) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (!seen.insert(key).second) return fail(error, "이름이 겹침: " + en.name);
    if (en.folder) continue;
    if (en.size > lim.total - total_) return fail(error, "풀면 너무 큼 (최대 " + std::to_string(lim.total >> 20) + "MB)");
    total_ += en.size;
    entries_.push_back(std::move(en));
  }
  if (total_ > lim.free_ratio && total_ / lim.ratio > size) return fail(error, "압축률이 말이 안 됨 (풀면 " + std::to_string(total_ >> 20) + "MB)");
  // 자료 자리: 서로 겹치면 거절 (작은 파일 하나를 여러 번 가리키는 압축 폭탄)
  std::vector<ZipEntry*> order;
  for (ZipEntry& en : entries_) order.push_back(&en);
  std::sort(order.begin(), order.end(), [](auto* a, auto* b) { return a->offset < b->offset; });
  uint64_t end = 0;
  for (ZipEntry* en : order) {
    uint8_t h[30];
    if (en->offset < end || !get(en->offset, h, 30) || rd(h, 4) != 0x04034b50) return fail(error, "ZIP 자료 자리가 틀림: " + en->name);
    std::string name(size_t(rd(h + 26, 2)), '\0');
    if (!get(en->offset + 30, reinterpret_cast<uint8_t*>(name.data()), name.size()) || name != en->name)
      return fail(error, "ZIP 머리와 항목 표의 이름이 다름: " + en->name);
    en->data = en->offset + 30 + name.size() + rd(h + 28, 2);
    if (en->data > dir_at || en->packed > dir_at - en->data) return fail(error, "ZIP 자료가 잘림: " + en->name);
    end = en->data + en->packed;
  }
  std::sort(entries_.begin(), entries_.end(), [](const ZipEntry& a, const ZipEntry& b) { return a.name < b.name; });
  return true;
}

bool ZipReader::raw(const ZipEntry& e, const std::function<bool(std::span<const uint8_t>)>& sink, std::string* error) {
  std::vector<uint8_t> buf(size_t(std::min<uint64_t>(kChunk, e.packed)));
  in_.clear();
  in_.seekg(std::streamoff(e.data));
  for (uint64_t left = e.packed; left;) {
    const size_t n = size_t(std::min<uint64_t>(left, buf.size()));
    in_.read(reinterpret_cast<char*>(buf.data()), std::streamsize(n));
    if (size_t(in_.gcount()) != n) return fail(error, "읽다가 끊김: " + e.name);
    if (!sink({buf.data(), n})) return fail(error, "쓰지 못함: " + e.name);
    left -= n;
  }
  return true;
}

bool ZipReader::read(const ZipEntry& e, const std::function<bool(std::span<const uint8_t>)>& sink, std::string* error) {
  uint32_t crc = 0;
  uint64_t got = 0;
  bool sink_ok = true;
  auto take = [&](std::span<const uint8_t> b) {
    crc = crc32(b, crc);
    got += b.size();
    return sink_ok = sink(b);
  };
  std::string why;
  if (e.method == 0) {
    if (!raw(e, take, &why)) return fail(error, why);
  } else {
    std::vector<uint8_t> buf(size_t(std::min<uint64_t>(kChunk, e.packed)));
    uint64_t left = e.packed;
    in_.clear();
    in_.seekg(std::streamoff(e.data));
    const InflateSource next = [&]() -> std::span<const uint8_t> {
      const size_t n = size_t(std::min<uint64_t>(left, buf.size()));
      if (!n) return {};
      in_.read(reinterpret_cast<char*>(buf.data()), std::streamsize(n));
      left -= n;
      return {buf.data(), size_t(in_.gcount())};
    };
    if (!inflate_stream(next, take, e.size, &why)) return fail(error, (sink_ok ? "깨진 항목 " : "쓰지 못함 ") + e.name + ": " + why);
  }
  if (got != e.size || crc != e.crc) return fail(error, "내용이 깨짐: " + e.name);
  return true;
}

bool ZipReader::read_text(const ZipEntry& e, uint64_t max_size, std::string* out, std::string* error) {
  if (e.size > max_size) return fail(error, "너무 큼: " + e.name);
  out->clear();
  return read(e, [&](std::span<const uint8_t> b) {
    out->append(reinterpret_cast<const char*>(b.data()), b.size());
    return true;
  }, error);
}

bool ZipReader::extract(const ZipEntry& e, const fs::path& to, std::string* error) {
  std::error_code ec;
  fs::create_directories(to.parent_path(), ec);
  fs::path tmp = to;
  tmp += ".part";
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) return fail(error, "쓸 수 없음: " + to.string());
    const bool good = read(e, [&](std::span<const uint8_t> b) {
      out.write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
      return bool(out);
    }, error);
    out.close();
    if (!good || !out) {
      fs::remove(tmp, ec);
      return good ? fail(error, "다 쓰지 못함: " + to.string()) : false;
    }
  }
  fs::rename(tmp, to, ec);
  return ec ? fail(error, "바꿔 넣지 못함: " + to.string()) : true;
}

// ---------------------------------------------------------------- 쓰기

bool ZipWriter::open(const fs::path& path, std::string* error) {
  path_ = path;
  entries_.clear();
  at_ = 0;
  out_.open(path, std::ios::binary | std::ios::trunc);
  return out_ ? true : fail(error, "파일을 쓸 수 없음: " + path.string());
}

void ZipWriter::head(const ZipEntry& e, bool wide) {
  std::vector<uint8_t> h;
  w32(h, 0x04034b50);
  w16(h, wide ? 45 : 20);
  w16(h, 0x0800);  // 이름은 UTF-8
  w16(h, e.method);
  w16(h, 0);
  w16(h, 0x21);  // 1980-01-01: 같은 내용이면 같은 파일
  w32(h, e.crc);
  w32(h, wide ? kMax32 : e.packed);
  w32(h, wide ? kMax32 : e.size);
  w16(h, uint32_t(e.name.size()));
  w16(h, wide ? 20 : 0);
  h.insert(h.end(), e.name.begin(), e.name.end());
  if (wide) {
    w16(h, 1);
    w16(h, 16);
    w64(h, e.size);
    w64(h, e.packed);
  }
  put(h);
}

bool ZipWriter::stream(const std::string& name, uint64_t size, const Next& next, std::string* error) {
  if (!zip_safe_name(name)) return fail(error, "담을 수 없는 이름: " + name);
  ZipEntry e;
  e.name = name;
  e.size = size;
  e.offset = at_;
  const bool wide = force64_ || size > 0xf0000000ull;  // 줄지 않으면 조금 늘 수 있어 넉넉히 앞에서 바꾼다
  std::span<const uint8_t> chunk = next();
  std::vector<uint8_t> packed;
  DeflateWriter z(4);
  uint64_t got = chunk.size();
  if (size && !packed_ext(name)) {
    // 첫 조각이 거의 안 줄면 그대로 담는다 (압축된 텍스처 등)
    z.write(chunk, got >= size, &packed);
    if (packed.size() + packed.size() / 16 < chunk.size()) e.method = 8;
  }
  head(e, wide);
  e.data = at_;
  for (;;) {
    e.crc = crc32(chunk, e.crc);
    if (e.method == 8) {
      put(packed);
      packed.clear();
    } else if (!chunk.empty()) {
      out_.write(reinterpret_cast<const char*>(chunk.data()), std::streamsize(chunk.size()));
      at_ += chunk.size();
    }
    if (got >= size) break;
    chunk = next();
    if (chunk.empty()) break;
    got += chunk.size();
    if (e.method == 8) z.write(chunk, got >= size, &packed);
    if (!out_) break;
  }
  if (got != size) return fail(error, "담는 동안 파일이 바뀜: " + name);
  e.packed = at_ - e.data;
  const uint64_t end = at_;
  out_.seekp(std::streamoff(e.offset));
  head(e, wide);
  out_.seekp(std::streamoff(end));
  at_ = end;
  if (!out_) return fail(error, "파일을 다 쓰지 못함 (디스크가 찼을 수 있음)");
  entries_.push_back(std::move(e));
  return true;
}

bool ZipWriter::add(const std::string& name, std::string_view bytes, std::string* error) {
  size_t at = 0;
  return stream(name, bytes.size(), [&]() -> std::span<const uint8_t> {
    const size_t n = std::min(kChunk, bytes.size() - at);
    const auto* p = reinterpret_cast<const uint8_t*>(bytes.data()) + at;
    at += n;
    return {p, n};
  }, error);
}

bool ZipWriter::add_file(const std::string& name, const fs::path& from, std::string* error) {
  std::ifstream in(from, std::ios::binary);
  std::error_code ec;
  const uint64_t size = fs::file_size(from, ec);
  if (!in || ec) return fail(error, "파일을 읽을 수 없음: " + from.string());
  std::vector<uint8_t> buf(size_t(std::min<uint64_t>(kChunk, std::max<uint64_t>(size, 1))));
  return stream(name, size, [&]() -> std::span<const uint8_t> {
    in.read(reinterpret_cast<char*>(buf.data()), std::streamsize(buf.size()));
    return {buf.data(), size_t(in.gcount())};
  }, error);
}

bool ZipWriter::add_raw(const ZipEntry& src, ZipReader& from, std::string* error) {
  ZipEntry e = src;
  e.offset = at_;
  head(e, force64_ || e.size >= kMax32 || e.packed >= kMax32);
  e.data = at_;
  if (!from.raw(src, [&](std::span<const uint8_t> b) {
        out_.write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
        at_ += b.size();
        return bool(out_);
      }, error)) return false;
  entries_.push_back(std::move(e));
  return true;
}

bool ZipWriter::finish(std::string* error) {
  const uint64_t start = at_;
  for (const ZipEntry& e : entries_) {
    std::vector<uint8_t> x, h;
    for (const uint64_t v : {e.size, e.packed, e.offset})
      if (force64_ || v >= kMax32) w64(x, v);
    auto low = [&](uint64_t v) { return force64_ || v >= kMax32 ? kMax32 : v; };
    w32(h, 0x02014b50);
    w16(h, (3 << 8) | 45);  // 유닉스 권한을 적는다 (보통 파일 0644)
    w16(h, x.empty() ? 20 : 45);
    w16(h, 0x0800);
    w16(h, e.method);
    w16(h, 0);
    w16(h, 0x21);
    w32(h, e.crc);
    w32(h, low(e.packed));
    w32(h, low(e.size));
    w16(h, uint32_t(e.name.size()));
    w16(h, x.empty() ? 0 : uint32_t(x.size() + 4));
    w16(h, 0);
    w16(h, 0);
    w16(h, 0);
    w32(h, uint64_t(0100644) << 16);
    w32(h, low(e.offset));
    h.insert(h.end(), e.name.begin(), e.name.end());
    if (!x.empty()) {
      w16(h, 1);
      w16(h, uint32_t(x.size()));
      h.insert(h.end(), x.begin(), x.end());
    }
    put(h);
  }
  const uint64_t size = at_ - start, n = entries_.size();
  std::vector<uint8_t> t;
  if (force64_ || n >= 0xffff || size >= kMax32 || start >= kMax32) {
    const uint64_t at = at_;
    w32(t, 0x06064b50);
    w64(t, 44);
    w16(t, (3 << 8) | 45);
    w16(t, 45);
    w32(t, 0);
    w32(t, 0);
    w64(t, n);
    w64(t, n);
    w64(t, size);
    w64(t, start);
    w32(t, 0x07064b50);
    w32(t, 0);
    w64(t, at);
    w32(t, 1);
  }
  const bool wide = !t.empty();
  w32(t, 0x06054b50);
  w16(t, 0);
  w16(t, 0);
  w16(t, wide ? 0xffff : uint32_t(n));
  w16(t, wide ? 0xffff : uint32_t(n));
  w32(t, wide ? kMax32 : size);
  w32(t, wide ? kMax32 : start);
  w16(t, 0);
  put(t);
  out_.close();
  return out_ ? true : fail(error, "파일을 다 쓰지 못함 (디스크가 찼을 수 있음)");
}

}  // namespace prism::image
