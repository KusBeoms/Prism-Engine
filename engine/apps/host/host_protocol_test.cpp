// 네이티브 호스트의 말: 명령·목록·변경 묶음 전달, 프레임 요청에 입력을 넣고 그림 파일을 쓴다, 장치가 없을 때, 그만.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "check.hpp"
#include "host_protocol.hpp"

using prism::host::Host;
using prism::host::Json;

namespace {

struct FakeRenderer : prism::host::Renderer {
  std::vector<std::string> inputs;
  float last_w = 0, last_ratio = 0;
  void input(const Json& e) override { inputs.push_back(e.str("t")); }
  bool frame(float w, float h, float ratio, float, std::vector<uint8_t>* out, uint32_t* pw, uint32_t* ph, std::string*) override {
    last_w = w;
    last_ratio = ratio;
    *pw = uint32_t(w * ratio);
    *ph = uint32_t(h * ratio);
    out->assign(size_t(*pw) * *ph * 4, 0);
    (*out)[0] = 255;  // 첫 화소 빨강
    return true;
  }
};

Host::Engine fake_engine(std::vector<std::string>* calls, int* ticks) {
  return {.call = [calls](const std::string& n, const std::string& a, const std::string& o) {
            calls->push_back(n + " " + a + " " + o);
            return std::string(R"({"ok":true,"result":{"id":7}})");
          },
          .list = [] { return std::string(R"([{"name":"scene.create"}])"); },
          .changes = [] { return std::string(); },
          .tick = [ticks] { ++*ticks; }};
}

}  // namespace

TEST_CASE("host: 명령·목록·변경 묶음을 그대로 넘긴다") {
  std::vector<std::string> calls;
  int ticks = 0;
  FakeRenderer r;
  Host h(fake_engine(&calls, &ticks), &r, "");
  Json a = Json::parse(h.handle(R"({"id":1,"call":"scene.create","args":{"shape":"box"},"origin":"mcp"})"));
  CHECK_EQ(a["id"].as_num(), 1.0);
  CHECK(a["reply"]["ok"].as_bool());
  CHECK_EQ(a["reply"]["result"]["id"].as_num(), 7.0);
  CHECK_EQ(calls[0], std::string(R"(scene.create {"shape":"box"} mcp)"));
  CHECK_EQ(Json::parse(h.handle(R"({"id":2,"list":true})"))["reply"][0].str("name"), std::string("scene.create"));
  CHECK(Json::parse(h.handle(R"({"id":3,"changes":true})"))["reply"].is_null());
  // 망가진 줄·모르는 요청은 까닭과 함께
  CHECK(!Json::parse(h.handle("{나쁨"))["reply"]["ok"].as_bool());
  CHECK(!Json::parse(h.handle(R"({"id":4,"what":1})"))["reply"]["ok"].as_bool());
}

TEST_CASE("host: 프레임 요청은 입력을 넣고 그림 파일을 쓴다") {
  namespace fs = std::filesystem;
  const fs::path file = fs::temp_directory_path() / "prism_host_frame_test.bin";
  std::vector<std::string> calls;
  int ticks = 0;
  FakeRenderer r;
  Host h(fake_engine(&calls, &ticks), &r, file.string());
  Json a = Json::parse(h.handle(
      R"({"id":5,"frame":{"width":4,"height":2,"ratio":2},"input":[{"t":"move","x":1,"y":1},{"t":"button","b":0,"down":true}]})"));
  CHECK(a["reply"]["ok"].as_bool());
  CHECK_EQ(a["reply"]["seq"].as_num(), 1.0);
  CHECK_EQ(a["reply"]["width"].as_num(), 8.0);
  CHECK_EQ(a["reply"]["height"].as_num(), 4.0);
  CHECK_EQ(r.inputs.size(), size_t(2));
  CHECK_EQ(ticks, 1);
  std::vector<unsigned char> bytes;
  {
    std::ifstream in(file, std::ios::binary);  // 지우기 전에 닫는다 (윈도는 열린 파일을 못 지운다)
    bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  }
  CHECK_EQ(bytes.size(), size_t(16 + 8 * 4 * 4));
  CHECK(bytes[0] == 'P' && bytes[1] == 'R' && bytes[2] == 'F' && bytes[3] == 'M');
  CHECK_EQ(int(bytes[4]), 1);   // 차례
  CHECK_EQ(int(bytes[8]), 8);   // 가로
  CHECK_EQ(int(bytes[12]), 4);  // 세로
  CHECK_EQ(int(bytes[16]), 255);
  CHECK(!Json::parse(h.handle(R"({"id":6,"frame":{"width":0,"height":2}})"))["reply"]["ok"].as_bool());
  std::error_code ec;
  fs::remove(file, ec);
}

TEST_CASE("host: 답은 한 줄이다 (스키마 글에 줄바꿈이 있어도)") {
  std::vector<std::string> calls;
  int ticks = 0;
  auto e = fake_engine(&calls, &ticks);
  e.list = [] { return std::string("[{\"name\":\"a.b\",\n  \"schema\":{\"type\":\"object\",\n\"title\":\"줄\\n바꿈\"}}]"); };
  FakeRenderer r;
  Host h(e, &r, "");
  const std::string out = h.handle(R"({"id":2,"list":true})");
  CHECK(out.find('\n') == std::string::npos);
  CHECK_EQ(Json::parse(out)["reply"][0]["schema"].str("title"), std::string("줄\n바꿈"));
}

TEST_CASE("host: 장치가 없으면 프레임은 까닭을, 명령은 그대로. quit로 끝") {
  std::vector<std::string> calls;
  int ticks = 0;
  Host h(fake_engine(&calls, &ticks), nullptr, "");
  Json a = Json::parse(h.handle(R"({"id":1,"frame":{"width":10,"height":10}})"));
  CHECK(!a["reply"]["ok"].as_bool());
  CHECK(a["reply"].str("error").find("장치") != std::string::npos);
  CHECK_EQ(ticks, 1);  // 장치가 없어도 버스는 돈다
  CHECK(Json::parse(h.handle(R"({"id":2,"call":"edit.undo"})"))["reply"]["ok"].as_bool());
  CHECK(!h.done());
  h.handle(R"({"id":3,"quit":true})");
  CHECK(h.done());
}
