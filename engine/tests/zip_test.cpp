// ZIP: 쓰고 읽으면 같은가(그대로·deflate·ZIP64·항목 65,535개 넘게), 나쁜 파일을 까닭과 함께 거절하는가.
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "check.hpp"
#include "prism/image/image.hpp"
#include "prism/image/zip.hpp"

using namespace prism::image;
namespace fs = std::filesystem;

namespace {
fs::path temp(const char* name) {
  const fs::path d = fs::temp_directory_path() / ("prism_zip_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  fs::create_directories(d);
  return d / name;
}
std::string slurp(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}
void spit(const fs::path& p, const std::string& b) { std::ofstream(p, std::ios::binary | std::ios::trunc) << b; }
std::string noise(size_t n) {
  std::string s(n, 0);
  uint32_t x = 12345;
  for (char& c : s) c = char((x = x * 1664525u + 1013904223u) >> 24);
  return s;
}
std::string words(size_t n) {
  std::string s;
  for (size_t i = 0; s.size() < n; ++i) s += "\"node\":" + std::to_string(i * 7919 % 1000) + ",";
  return s;
}
void replace_all(std::string& s, const std::string& a, const std::string& b) {
  for (size_t p = 0; (p = s.find(a, p)) != std::string::npos; p += b.size()) s.replace(p, a.size(), b);
}
}  // namespace

TEST_CASE("ZIP: 쓰고 읽으면 같다 (그대로, deflate, ZIP64)") {
  for (const bool wide : {false, true}) {
    const fs::path p = temp("a.zip");
    const std::string text = words(3'500'000), rnd = noise(2'300'001);
    std::string e;
    ZipWriter w(wide);
    CHECK(w.open(p, &e));
    CHECK(w.add("project.json", "{}", &e));
    CHECK(w.add("scenes/씬 1.pscene", text, &e));
    CHECK(w.add("assets/x.bin", rnd, &e));
    CHECK(w.add("assets/y.png", text, &e));
    CHECK(w.add("empty.txt", "", &e));
    CHECK(!w.add("../x", "a", &e));
    e.clear();
    CHECK(w.finish(&e));
    CHECK(w.entries()[1].method == 8);
    CHECK(w.entries()[1].packed < text.size() / 3);
    CHECK(w.entries()[2].method == 0);
    CHECK(w.entries()[3].method == 0);  // 이미 압축된 꼴은 그대로
    ZipReader r;
    CHECK(r.open(p, &e));
    CHECK(e == "");
    CHECK(r.entries().size() == 5);
    std::string back;
    CHECK(r.read_text(*r.find("scenes/씬 1.pscene"), 1 << 30, &back, &e));
    CHECK(back == text);
    CHECK(r.read_text(*r.find("assets/x.bin"), 1 << 30, &back, &e));
    CHECK(back == rnd);
    CHECK(r.read_text(*r.find("empty.txt"), 0, &back, &e));
    CHECK(back.empty());
    CHECK(r.extract(*r.find("assets/y.png"), p.parent_path() / "out" / "y.png", &e));
    CHECK(slurp(p.parent_path() / "out" / "y.png") == text);
    CHECK(r.find("없음") == nullptr);
    // 압축된 채 옮기기, 파일에서 담기
    const fs::path p2 = p.parent_path() / "b.zip";
    ZipWriter w2;
    CHECK(w2.open(p2, &e));
    CHECK(w2.add_raw(*r.find("scenes/씬 1.pscene"), r, &e));
    CHECK(w2.add_file("f.txt", p.parent_path() / "out" / "y.png", &e));
    CHECK(w2.finish(&e));
    ZipReader r2;
    CHECK(r2.open(p2, &e));
    for (const char* n : {"scenes/씬 1.pscene", "f.txt"}) {
      CHECK(r2.read_text(*r2.find(n), 1 << 30, &back, &e));
      CHECK(back == text);
    }
    r.close();  // 윈도우는 연 파일을 지우지 못한다
    r2.close();
    fs::remove_all(p.parent_path());
  }
}

TEST_CASE("ZIP: 항목 65,535개가 넘으면 ZIP64") {
  const fs::path p = temp("many.zip");
  std::string e;
  ZipWriter w;
  CHECK(w.open(p, &e));
  bool good = true;
  for (int i = 0; i < 70000; ++i) good = good && w.add("a/" + std::to_string(i), "x", &e);
  CHECK(good);
  CHECK(w.finish(&e));
  ZipReader r;
  CHECK(r.open(p, &e));
  CHECK(r.entries().size() == 70000);
  ZipLimits few;
  few.entries = 1000;
  CHECK(!r.open(p, &e, few));
  CHECK(e.find("너무 많음") != std::string::npos);
  r.close();
  fs::remove_all(p.parent_path());
}

TEST_CASE("ZIP: 나쁜 이름") {
  for (const char* n : {"", "/a", "a//b", "../a", "a/../b", "a/..", ".", "a/./b", "a\\b", "C:/x", "a/", "a\nb", "NUL", "x/con.txt", "lpt1", "a.", "a "})
    CHECK(!zip_safe_name(n));
  for (const char* n : {"a", "a/b.c", "씬/가 나.png", ".gitignore", "console", "a..b"}) CHECK(zip_safe_name(n));
}

TEST_CASE("ZIP: 나쁜 파일은 까닭을 알리고 거절한다") {
  const fs::path p = temp("bad.zip");
  std::string e;
  ZipWriter w;
  CHECK(w.open(p, &e));
  CHECK(w.add("aa/bb.txt", words(200000), &e));
  CHECK(w.add("aa/cc.txt", "hello", &e));
  CHECK(w.finish(&e));
  const std::string good = slurp(p);
  const auto refuse = [&](std::string bytes, const char* why) {
    spit(p, bytes);
    ZipReader r;
    std::string error;
    const bool opened = r.open(p, &error);
    if (opened || error.find(why) == std::string::npos) std::printf("  기대: %s, 받음: %s\n", why, opened ? "(열림)" : error.c_str());
    CHECK(!opened);
    CHECK(error.find(why) != std::string::npos);
  };
  const auto renamed = [&](const char* to) {
    std::string b = good;
    replace_all(b, "aa/bb.txt", to);
    return b;
  };
  refuse(renamed("../bb.txt"), "폴더 밖");
  refuse(renamed("/a/bb.txt"), "폴더 밖");
  refuse(renamed("C:/bb.txt"), "폴더 밖");
  refuse(renamed("aa\\bb.txt"), "폴더 밖");
  refuse(renamed("AA/cc.TXT"), "겹침");
  refuse("", "너무 짧음");
  refuse("hello, this is not a zip file at all", "ZIP 파일이 아니거나");
  refuse(good.substr(0, good.size() / 2), "ZIP 파일이 아니거나");
  refuse(good.substr(100), "틀림");  // 앞이 잘림
  const size_t dir = good.find("PK\x01\x02");
  {
    std::string b = good;  // 심볼릭 링크 (0120777)
    b[dir + 41] = '\xa1';
    refuse(b, "심볼릭 링크");
  }
  {
    std::string b = good;  // 암호
    b[dir + 8] = 1;
    refuse(b, "암호");
  }
  {
    std::string b = good;  // 두 항목이 같은 자료를 가리킴
    const size_t second = good.find("PK\x01\x02", dir + 4);
    for (int i = 0; i < 4; ++i) b[second + 42 + size_t(i)] = b[dir + 42 + size_t(i)];
    refuse(b, "자료 자리가 틀림");
  }
  {
    std::string b = good;  // 표에는 작게, 실제로는 크게: 푸는 동안 멈춘다
    b[dir + 24] = 10;
    b[dir + 25] = b[dir + 26] = 0;
    spit(p, b);
    ZipReader r;
    CHECK(r.open(p, &e));
    std::string out;
    CHECK(!r.read_text(*r.find("aa/bb.txt"), 1000, &out, &e));
    CHECK(out.size() <= 10);
  }
  {
    std::string b = good;  // 내용 한 바이트가 바뀜
    b[good.find("hello")] = 'j';
    spit(p, b);
    ZipReader r;
    CHECK(r.open(p, &e));
    std::string out;
    CHECK(!r.read_text(*r.find("aa/cc.txt"), 1000, &out, &e));
    CHECK(e.find("깨짐") != std::string::npos);
  }
  // 압축 폭탄: 크기 상한과 비율
  {
    ZipWriter z;
    CHECK(z.open(p, &e));
    CHECK(z.add("zero", std::string(size_t(40) << 20, '\0'), &e));
    CHECK(z.finish(&e));
    ZipLimits lim;
    lim.free_ratio = 1 << 20;
    ZipReader r;
    CHECK(!r.open(p, &e, lim));
    CHECK(e.find("압축률") != std::string::npos);
    lim.total = 1 << 20;
    CHECK(!r.open(p, &e, lim));
    CHECK(e.find("너무 큼") != std::string::npos);
  }
  // 아무 바이트나 바꿔도 멈추거나 죽지 않는다
  uint32_t x = 7;
  for (int k = 0; k < 400; ++k) {
    std::string b = good;
    for (int i = 0; i < 3; ++i) {
      x = x * 1664525u + 1013904223u;
      b[(k % 2 ? dir : 0) + x % (good.size() - (k % 2 ? dir : 0))] = char(x >> 24);
    }
    spit(p, b);
    ZipReader r;
    std::string out;
    if (r.open(p, &e))
      for (const auto& en : r.entries()) r.read_text(en, 1 << 24, &out, &e);
  }
  fs::remove_all(p.parent_path());
}
