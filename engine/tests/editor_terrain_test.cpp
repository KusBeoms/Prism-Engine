// C3b 지형: 붓(올리기·내리기·평평하게·부드럽게), 길 따라 깎고 메우기, PNG·EXR·RAW 높이 지도, 목록·지우기·되돌리기.
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "prism/city/city_model.hpp"
#include "prism/editor/editor.hpp"
#include "prism/kernel/kernel.hpp"

using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
namespace fs = std::filesystem;

namespace {

fs::path temp_dir(const char* tag) {
  const auto n = std::chrono::steady_clock::now().time_since_epoch().count();
  fs::path p = fs::temp_directory_path() / (std::string("prism_") + tag + "_" + std::to_string(n));
  fs::remove_all(p);
  fs::create_directories(p);
  return p;
}

struct Fx {
  Kernel kernel;
  Editor ed{kernel};
  Fx() { run("city.new", R"({"from":"empty","size":200})"); }  // 가운데가 0인 200m 평지 (격자 41×41)
  Json run(const char* name, const std::string& args = "{}") {
    std::string error;
    Json r = ed.run(name, Json::parse(args), "editor", &error);
    if (!error.empty()) std::fprintf(stderr, "  %s: %s\n", name, error.c_str());
    return r;
  }
  bool fails(const char* name, const std::string& args) {
    std::string error;
    ed.run(name, Json::parse(args), "editor", &error);
    return !error.empty();
  }
  double y(double x, double z) {
    return run("terrain.height", R"({"x":)" + std::to_string(x) + R"(,"z":)" + std::to_string(z) + "}").num("y", -999);
  }
};

void write_bytes(const fs::path& p, const std::vector<uint8_t>& b) {
  std::ofstream f(p, std::ios::binary);
  f.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
}
void put32be(std::vector<uint8_t>& b, uint32_t v) {
  for (int s = 24; s >= 0; s -= 8) b.push_back(uint8_t(v >> s));
}
void put32le(std::vector<uint8_t>& b, uint32_t v) {
  for (int s = 0; s < 32; s += 8) b.push_back(uint8_t(v >> s));
}

// 16비트 회색 PNG (줄 필터 없음, 압축 없는 deflate 블록)
std::vector<uint8_t> png16(int w, int h, const std::vector<uint16_t>& v) {
  std::vector<uint8_t> raw;
  for (int y = 0; y < h; ++y) {
    raw.push_back(0);
    for (int x = 0; x < w; ++x) {
      const uint16_t s = v[size_t(y) * size_t(w) + size_t(x)];
      raw.push_back(uint8_t(s >> 8));
      raw.push_back(uint8_t(s));
    }
  }
  std::vector<uint8_t> z = {0x78, 0x01, 0x01, uint8_t(raw.size()), uint8_t(raw.size() >> 8), uint8_t(~raw.size()),
                            uint8_t(~raw.size() >> 8)};
  z.insert(z.end(), raw.begin(), raw.end());
  uint32_t a = 1, b = 0;
  for (uint8_t c : raw) a = (a + c) % 65521, b = (b + a) % 65521;
  put32be(z, (b << 16) | a);
  std::vector<uint8_t> f = {137, 80, 78, 71, 13, 10, 26, 10};
  auto chunk = [&](const char* type, const std::vector<uint8_t>& body) {
    put32be(f, uint32_t(body.size()));
    f.insert(f.end(), type, type + 4);
    f.insert(f.end(), body.begin(), body.end());
    put32be(f, 0);  // CRC (읽는 쪽이 보지 않는다)
  };
  std::vector<uint8_t> ihdr;
  put32be(ihdr, uint32_t(w));
  put32be(ihdr, uint32_t(h));
  ihdr.insert(ihdr.end(), {16, 0, 0, 0, 0});
  chunk("IHDR", ihdr);
  chunk("IDAT", z);
  chunk("IEND", {});
  return f;
}

// float 하나(Y) 채널, 압축 없는 줄 EXR
std::vector<uint8_t> exr_y(int w, int h, const std::vector<float>& v) {
  std::vector<uint8_t> f;
  put32le(f, 20000630u);
  put32le(f, 2);
  auto attr = [&](const char* name, const char* type, const std::vector<uint8_t>& val) {
    f.insert(f.end(), name, name + std::strlen(name) + 1);
    f.insert(f.end(), type, type + std::strlen(type) + 1);
    put32le(f, uint32_t(val.size()));
    f.insert(f.end(), val.begin(), val.end());
  };
  std::vector<uint8_t> ch = {'Y', 0};
  put32le(ch, 2);  // FLOAT
  ch.insert(ch.end(), {0, 0, 0, 0});
  put32le(ch, 1);
  put32le(ch, 1);
  ch.push_back(0);
  attr("channels", "chlist", ch);
  attr("compression", "compression", {0});
  std::vector<uint8_t> box;
  put32le(box, 0);
  put32le(box, 0);
  put32le(box, uint32_t(w - 1));
  put32le(box, uint32_t(h - 1));
  attr("dataWindow", "box2i", box);
  attr("displayWindow", "box2i", box);
  f.push_back(0);
  const size_t table = f.size();
  f.resize(f.size() + size_t(h) * 8);
  for (int y = 0; y < h; ++y) {
    const uint64_t off = f.size();
    for (int k = 0; k < 8; ++k) f[table + size_t(y) * 8 + size_t(k)] = uint8_t(off >> (8 * k));
    put32le(f, uint32_t(y));
    put32le(f, uint32_t(w * 4));
    for (int x = 0; x < w; ++x) {
      uint32_t b;
      std::memcpy(&b, &v[size_t(y) * size_t(w) + size_t(x)], 4);
      put32le(f, b);
    }
  }
  return f;
}

}  // namespace

TEST_CASE("terrain: 붓 올리기·내리기·평평하게·부드럽게와 되돌리기") {
  Fx f;
  CHECK(std::fabs(f.y(0, 0)) < 1e-6);
  Json r = f.run("terrain.brush", R"({"mode":"raise","pts":[[0,0]],"radius":20,"strength":5})");
  CHECK_EQ(r.str("id"), std::string("t-b-1"));
  CHECK(std::fabs(f.y(0, 0) - 5) < 0.02);   // 가운데는 세기만큼
  CHECK(f.y(10, 0) > 0.5 && f.y(10, 0) < 5);  // 둘레로 갈수록 줄어든다
  CHECK(std::fabs(f.y(30, 0)) < 1e-6);         // 반경 밖은 그대로
  f.run("terrain.brush", R"({"mode":"lower","pts":[[50,0]],"radius":15,"strength":3})");
  CHECK(std::fabs(f.y(50, 0) + 3) < 0.02);
  // 평평하게: 획이 지난 곳의 평균 높이로 (가운데 언덕을 깎는다)
  const double before = f.y(0, 0);
  f.run("terrain.brush", R"({"mode":"flatten","pts":[[-15,0],[15,0]],"radius":25,"strength":1})");
  CHECK(f.y(0, 0) < before - 0.5);
  // 부드럽게: 패인 곳이 둘레 쪽으로 메워진다
  const double pit = f.y(50, 0);
  f.run("terrain.brush", R"({"mode":"smooth","pts":[[50,0]],"radius":20,"strength":1})");
  CHECK(f.y(50, 0) > pit + 0.1);
  CHECK_EQ(f.run("terrain.edits")["edits"].size(), size_t(4));
  // 한 번 되돌리면 한 획만 사라진다
  CHECK(f.ed.undo());
  CHECK(std::fabs(f.y(50, 0) - pit) < 1e-6);
  CHECK(f.ed.undo());
  CHECK(f.ed.undo());
  CHECK(f.ed.undo());
  CHECK(std::fabs(f.y(0, 0)) < 1e-6);
  // 세기·반경·붓 꼴은 스키마가 막는다
  CHECK(f.fails("terrain.brush", R"({"mode":"dig","pts":[[0,0]]})"));
  CHECK(f.fails("terrain.brush", R"({"pts":[[0,0]],"strength":80})"));
  CHECK(f.fails("terrain.brush", R"({"pts":[]})"));
}

TEST_CASE("terrain: 길 따라 깎고 메우기") {
  Fx f;
  // 가운데 언덕과 오른쪽 구덩이
  f.run("terrain.brush", R"({"mode":"raise","pts":[[0,0]],"radius":60,"strength":10})");
  f.run("terrain.brush", R"({"mode":"lower","pts":[[70,0]],"radius":25,"strength":6})");
  const double hill = f.y(0, 0), side = f.y(0, 40);
  CHECK(hill > 9.9);
  Json r = f.run("terrain.path", R"({"pts":[[-90,0],[90,0]],"width":10,"cut":2,"fill":2,"y0":0,"y1":4})");
  CHECK_EQ(r.str("id"), std::string("t-p-1"));
  // 길 위는 시작 0 m에서 끝 4 m로 곧게 (언덕은 깎이고 구덩이는 메워진다)
  CHECK(std::fabs(f.y(0, 0) - 2) < 0.05);
  CHECK(std::fabs(f.y(70, 0) - (2 + 4 * 70.0 / 180)) < 0.05);
  CHECK(std::fabs(f.y(0, 3) - 2) < 0.05);
  // 길 밖은 비탈로 이어지고, 멀리는 그대로
  CHECK(f.y(0, 10) > 2.5 && f.y(0, 10) < hill);
  CHECK(std::fabs(f.y(0, 40) - side) < 1e-6);
  CHECK(!f.fails("terrain.edit.remove", R"({"id":"t-p-1"})"));
  CHECK(std::fabs(f.y(0, 0) - hill) < 1e-6);
  CHECK(f.ed.undo());
  CHECK(std::fabs(f.y(0, 0) - 2) < 0.05);
  CHECK(f.fails("terrain.path", R"({"pts":[[0,0]]})"));
  CHECK(f.fails("terrain.path", R"({"pts":[[0,0],[10,0]],"width":0.2})"));
  CHECK(f.fails("terrain.edit.remove", R"({"id":"없음"})"));
  // 도로 깎기·평지도 목록에 보이고 지울 수 있다 (예시 도시)
  f.run("city.new", R"({"from":"sample"})");
  Json list = f.run("terrain.edits")["edits"];
  CHECK_EQ(list.size(), size_t(6));
  CHECK_EQ(list[0].str("kind"), std::string("pad"));
}

TEST_CASE("terrain: PNG·EXR·RAW 높이 지도 가져오기") {
  Fx f;
  const fs::path dir = temp_dir("terrain");
  // 16비트 PNG 3×3: 왼쪽 위 0, 오른쪽 아래 65535 (그림의 오른쪽이 +x, 아래가 +z)
  write_bytes(dir / "h.png", png16(3, 3, {0, 0, 0, 0, 32768, 0, 0, 0, 65535}));
  Json r = f.run("terrain.import", R"({"path":")" + (dir / "h.png").generic_string() + R"(","min_height":10,"max_height":110})");
  CHECK_EQ(r.str("format"), std::string("png16"));
  CHECK_EQ(r.num("cols", 0), 41.0);  // 지금 땅 넓이에 맞춘다
  CHECK(std::fabs(r.num("min", 0) - 10) < 0.01);
  CHECK(std::fabs(r.num("max", 0) - 110) < 0.01);
  CHECK(std::fabs(f.y(-100, -100) - 10) < 0.01);
  CHECK(std::fabs(f.y(100, 100) - 110) < 0.01);
  CHECK(std::fabs(f.y(0, 0) - (10 + 100 * 32768.0 / 65535)) < 0.01);
  CHECK(std::fabs(f.y(100, -100) - 10) < 0.01);
  CHECK(f.ed.undo());
  CHECK(std::fabs(f.y(0, 0)) < 1e-6);

  // EXR는 값이 곧 미터
  write_bytes(dir / "h.exr", exr_y(2, 2, {-5.0f, 5.0f, 15.0f, 25.0f}));
  r = f.run("terrain.import", R"({"path":")" + (dir / "h.exr").generic_string() + R"("})");
  CHECK_EQ(r.str("format"), std::string("exr"));
  CHECK(std::fabs(f.y(-100, -100) + 5) < 0.01);
  CHECK(std::fabs(f.y(100, 100) - 25) < 0.01);

  // RAW 16비트 4×4 (크기는 정사각형으로 짐작), 화소 하나가 칸 하나
  std::vector<uint8_t> raw;
  for (int i = 0; i < 16; ++i) {
    const auto v = uint16_t(i * 4369);  // 0..65535
    raw.push_back(uint8_t(v));
    raw.push_back(uint8_t(v >> 8));
  }
  write_bytes(dir / "h.r16", raw);
  r = f.run("terrain.import", R"({"path":")" + (dir / "h.r16").generic_string() + R"(","fit":"image","max_height":15})");
  CHECK_EQ(r.num("cols", 0), 4.0);
  CHECK_EQ(r.num("rows", 0), 4.0);
  Json e = f.run("terrain.edits");
  CHECK_EQ(e["cell"].as_num(), 5.0);
  const double x0 = e["origin"][0].as_num(), z0 = e["origin"][1].as_num();
  CHECK(std::fabs(f.y(x0 + 5, z0) - 1) < 0.01);   // 두 번째 화소 = 1/15 × 15 m
  CHECK(std::fabs(f.y(x0, z0 + 5) - 4) < 0.01);   // 둘째 줄 첫 화소 = 4/15 × 15 m
  // 크기를 모르는 RAW와 없는 파일은 거절
  write_bytes(dir / "bad.raw", std::vector<uint8_t>(6, 0));
  CHECK(f.fails("terrain.import", R"({"path":")" + (dir / "bad.raw").generic_string() + R"("})"));
  CHECK(f.fails("terrain.import", R"({"path":")" + (dir / "missing.png").generic_string() + R"("})"));
  fs::remove_all(dir);
}

namespace {
// 도시 칸에서 (x, z)에 가장 가까운 지형 꼭짓점의 색 (칸마다 지형 삼각형이 맨 앞에 온다)
std::array<float, 3> ground_color(Editor& ed, double x, double z) {
  double best = 1e30;
  std::array<float, 3> c{0, 0, 0};
  for (const auto& [k, cell] : ed.city_model().cells())
    for (const auto& v : cell.triangles) {
      if (std::fabs(v.ny) < 0.9) continue;
      const double d = std::hypot(v.px - x, v.pz - z);
      if (d < best) best = d, c = {v.r, v.g, v.b};
      if (d < 1e-3) break;
    }
  return c;
}
}  // namespace

TEST_CASE("terrain: 흙·풀·바위 층 칠하기와 지우기 (281)") {
  Fx f;
  const auto base = ground_color(f.ed, 0, 0);
  Json r = f.run("terrain.paint", R"({"layer":"dirt","pts":[[0,0]],"radius":20,"strength":1})");
  CHECK_EQ(r.str("id"), std::string("t-l-1"));
  auto c = ground_color(f.ed, 0, 0);
  CHECK(std::fabs(c[0] - 0.42f) < 0.01f && std::fabs(c[1] - 0.32f) < 0.01f && std::fabs(c[2] - 0.22f) < 0.01f);
  // 반경 밖은 그대로
  auto out = ground_color(f.ed, 60, 0);
  CHECK(std::fabs(out[1] - base[1]) < 0.01f);
  f.run("terrain.paint", R"({"layer":"rock","pts":[[0,0]],"radius":20,"strength":1})");
  c = ground_color(f.ed, 0, 0);
  CHECK(std::fabs(c[0] - 0.5f) < 0.01f && std::fabs(c[2] - 0.5f) < 0.01f);
  f.run("terrain.paint", R"({"layer":"clear","pts":[[0,0]],"radius":20,"strength":1})");
  c = ground_color(f.ed, 0, 0);
  CHECK(std::fabs(c[1] - base[1]) < 0.01f);
  // 목록에 paint로 나오고, 지우기·되돌리기가 된다
  Json list = f.run("terrain.edits")["edits"];
  CHECK_EQ(list.size(), size_t(3));
  CHECK_EQ(list[0].str("kind"), std::string("paint"));
  CHECK_EQ(list[0].str("layer"), std::string("dirt"));
  f.run("terrain.edit.remove", R"({"id":"t-l-3"})");
  c = ground_color(f.ed, 0, 0);
  CHECK(std::fabs(c[0] - 0.5f) < 0.01f);
  CHECK(f.ed.undo());
  CHECK(std::fabs(ground_color(f.ed, 0, 0)[1] - base[1]) < 0.01f);
  CHECK(f.fails("terrain.paint", R"({"layer":"lava","pts":[[0,0]]})"));
  CHECK(f.fails("terrain.paint", R"({"pts":[[0,0]],"strength":2})"));
}

TEST_CASE("terrain: 풀·나무 밀도 칠하기, 지우개, 같은 곳 다시 칠하기 (283)") {
  Fx f;
  f.run("terrain.foliage", R"({"kind":"grass","pts":[[0,0]],"radius":20,"density":50})");
  Json e = f.run("terrain.edits");
  const double grass = e.num("grass", 0);
  CHECK(grass > 450 && grass < 800);  // 1257m² × 0.5 ≈ 630
  CHECK_EQ(e["edits"][0].str("kind"), std::string("foliage"));
  CHECK_EQ(e["edits"][0].str("plant"), std::string("grass"));
  // 같은 곳을 같은 밀도로 다시 칠해도 그대로
  f.run("terrain.foliage", R"({"kind":"grass","pts":[[0,0]],"radius":20,"density":50})");
  CHECK_EQ(f.run("terrain.edits").num("grass", 0), grass);
  // 지우개는 가운데를 비운다
  f.run("terrain.foliage", R"({"kind":"grass","pts":[[0,0]],"radius":10,"erase":true})");
  const double after = f.run("terrain.edits").num("grass", 0);
  CHECK(after < grass - 100);  // 314m² × 0.5 ≈ 157 빠진다
  CHECK(after > 200);
  // 나무는 4m 칸에 하나까지
  f.run("terrain.foliage", R"({"kind":"tree","pts":[[-60,-60],[60,60]],"radius":10,"density":100})");
  const double trees = f.run("terrain.edits").num("trees", 0);
  CHECK(trees > 100 && trees < 300);
  CHECK_EQ(double(f.ed.city_model().mesh().painted_trees), trees);
  // 되돌리면 나무가 사라지고 풀은 그대로
  CHECK(f.ed.undo());
  CHECK_EQ(f.run("terrain.edits").num("trees", 0), 0.0);
  CHECK_EQ(f.run("terrain.edits").num("grass", 0), after);
  CHECK(f.fails("terrain.foliage", R"({"kind":"cactus","pts":[[0,0]]})"));
  CHECK(f.fails("terrain.foliage", R"({"pts":[[0,0]],"density":500})"));
}

TEST_CASE("place: 칠해 놓기와 지우개, 겹치지 않기, 노드 놓기 (144)") {
  Fx f;
  f.run("terrain.brush", R"({"mode":"raise","pts":[[0,0]],"radius":60,"strength":4})");
  Json r = f.run("place.paint", R"({"pts":[[0,0]],"radius":15,"density":4,"source":"tree"})");
  const double placed = r.num("placed", 0);
  CHECK(placed > 15 && placed < 45);  // 707m² / 25m²
  const auto layer = prism::editor::NodeId(r.num("layer", 0));
  const auto* ln = f.ed.scene().get(layer);
  CHECK(ln != nullptr);
  CHECK_EQ(double(ln->children.size()), placed);
  // 나무는 줄기 + 잎, 땅 높이에 선다
  const auto* t0 = f.ed.scene().get(ln->children[0]);
  CHECK_EQ(t0->children.size(), size_t(1));
  CHECK_EQ(t0->components["painted"].str("brush"), std::string("tree"));
  const auto& pos = t0->components["transform"]["position"];
  CHECK(std::fabs(pos[1].as_num() - f.y(pos[0].as_num(), pos[2].as_num())) < 0.01);
  CHECK(pos[1].as_num() > 1);
  // 같은 곳을 다시 칠하면 빈자리가 없어 놓지 않는다
  CHECK_EQ(f.run("place.paint", R"({"pts":[[0,0]],"radius":15,"density":4,"source":"tree"})").num("placed", -1), 0.0);
  // 덤불은 다른 붓이라 따로 놓인다
  const double bushes = f.run("place.paint", R"({"pts":[[0,0]],"radius":15,"density":4,"source":"bush"})").num("placed", 0);
  CHECK(bushes > 15);
  // 나무 지우개는 나무만 걷는다
  const double gone = f.run("place.paint", R"({"pts":[[0,0]],"radius":8,"source":"tree","erase":true})").num("removed", 0);
  CHECK(gone > 2);
  CHECK_EQ(double(f.ed.scene().get(layer)->children.size()), placed + bushes - gone);
  CHECK(f.ed.undo());
  CHECK_EQ(double(f.ed.scene().get(layer)->children.size()), placed + bushes);
  // 고른 노드를 놓으면 아래까지 복사된다
  Json box = f.run("scene.create", R"({"shape":"box","name":"기둥"})");
  const auto bid = prism::editor::NodeId(box.num("id", 0));
  f.run("scene.create", R"({"shape":"sphere","parent":)" + std::to_string(bid) + "}");
  Json n = f.run("place.paint", R"({"pts":[[60,60]],"radius":10,"density":2,"source":"node","node":)" + std::to_string(bid) + "}");
  CHECK(n.num("placed", 0) >= 3);
  const auto* copy = f.ed.scene().get(prism::editor::NodeId(n["ids"][0].as_num()));
  CHECK_EQ(copy->name, std::string("기둥"));
  CHECK_EQ(copy->children.size(), size_t(1));
  CHECK_EQ(copy->components["painted"].str("brush"), "node:" + std::to_string(bid));
  CHECK(f.fails("place.paint", R"({"pts":[[0,0]],"source":"node","node":99999})"));
}
