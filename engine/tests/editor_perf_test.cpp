// C1-8: 프레임 시간 기록과 예산(perf.frames), 화면 통계(perf.stats),
// 셰이더 고쳐 보기(파일 만들기·컴파일 오류와 줄·앞의 판 유지·바깥 수정 다시 읽기·되돌리기·장치 검사).
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/shader_live.hpp"
#include "prism/kernel/kernel.hpp"

using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::ShaderLive;
namespace fs = std::filesystem;

namespace {

fs::path temp_dir(const char* tag) {
  const auto n = std::chrono::steady_clock::now().time_since_epoch().count();
  fs::path p = fs::temp_directory_path() / (std::string("prism_") + tag + "_" + std::to_string(n));
  fs::remove_all(p);
  fs::create_directories(p);
  return p;
}

const char kGood[] = R"(struct U { tint: vec4<f32> }
@group(0) @binding(0) var<uniform> u: U;
@vertex fn vs_main(@location(0) p: vec3<f32>) -> @builtin(position) vec4<f32> { return vec4<f32>(p, 1.0); }
@fragment fn fs_main() -> @location(0) vec4<f32> { return u.tint; }
)";
const uint32_t kFakeSpirv[5] = {0x07230203u, 0x00010000u, 0, 1, 0};
const prism::gpu::ShaderBlob kBlob{"testmesh", kGood, sizeof(kGood) - 1, kFakeSpirv, 5};

struct Fx {
  Kernel kernel;
  Editor ed{kernel};
  fs::path dir;
  explicit Fx(const char* tag) : dir(temp_dir(tag)) {
    kernel.log().set_sink([](const prism::LogRecord&) {});
    std::string error;
    kernel.plugins().add_builtin(&error);
    kernel.plugins().start(&error);
    ed.use_data_dir((dir / "data").string());
  }
  Json run(const std::string& name, const std::string& args = "{}") {
    std::string error;
    Json r = ed.run(name, Json::parse(args), "editor", &error);
    last_error = error;
    return r;
  }
  bool logged(const std::string& level, const std::string& part) const {
    for (auto& e : ed.log())
      if (e.level == level && e.source == "shader" && e.message.find(part) != std::string::npos) return true;
    return false;
  }
  std::string last_error;
};

std::string json_str(const std::string& s) {
  Json j = Json::object();
  j.set("s", s);
  const std::string t = j.stringify();
  return t.substr(5, t.size() - 6);  // {"s":...}
}

}  // namespace

TEST_CASE("프레임 시간: 최근 240개만 남기고, 평균·최대·예산을 넘은 수를 낸다") {
  Fx f("perf_frames");
  for (int i = 0; i < 300; ++i) f.ed.record_frame(i % 10 == 0 ? 40.0 : 10.0);
  CHECK(f.ed.frames().size() == Editor::kFrameHistory);
  CHECK(f.ed.view().frame_ms == 10.0);
  f.ed.record_frame(-1);  // 이상한 값은 버린다
  CHECK(f.ed.frames().size() == Editor::kFrameHistory);
  Json r = f.run("perf.frames");
  CHECK(r["frames"].size() == 240);
  CHECK(r.num("budget_ms", -1) > 16.6 && r.num("budget_ms", -1) < 16.8);
  CHECK(r.num("max_ms", -1) == 40.0);
  CHECK(r.num("over", -1) == 24);
  CHECK(r.num("avg_ms", -1) == 13.0);
  CHECK(r.num("p95_ms", -1) == 40.0);
  // 예산을 바꾸면 기준선도 바뀐다
  f.run("settings.set", R"({"frame_budget_ms": 50})");
  r = f.run("perf.frames", R"({"count": 10})");
  CHECK(r["frames"].size() == 10);
  CHECK(r.num("over", -1) == 0);
  CHECK(r.num("budget_ms", -1) == 50);
}

TEST_CASE("화면 통계: 앱이 채운 그리기 호출·정점·보이는 노드·뷰 크기를 돌려준다") {
  Fx f("perf_stats");
  f.run("scene.create", R"({"shape":"box"})");
  f.run("scene.create", R"({"shape":"sphere"})");
  auto& v = f.ed.view();
  v.draw_calls = 3;
  v.vertices = 1234;
  v.visible_nodes = 2;
  v.width = 800;
  v.height = 600;
  v.extra_triangles = 100;
  f.ed.record_frame(8.0);
  const Json r = f.run("perf.stats");
  CHECK(r.num("draw_calls", -1) == 3);
  CHECK(r.num("vertices", -1) == 1234);
  CHECK(r.num("visible_nodes", -1) == 2);
  CHECK(r.num("nodes", -1) == 2);
  CHECK(r.num("triangles", -1) == 100 + 12 + 768);
  CHECK(r["view"][0].as_num() == 800 && r["view"][1].as_num() == 600);
  CHECK(r.num("fps", -1) == 125);
  CHECK(f.ed.status().num("draws", -1) == 3);
  CHECK(f.ed.settings().flag("stats_overlay", true) == false);
}

TEST_CASE("naga 오류 글에서 메시지와 줄·칸을 뽑는다") {
  const std::string log =
      "Could not parse WGSL:\nerror: expected `:`, found \";\"\n   \xE2\x94\x8C\xE2\x94\x80 a.wgsl:20:39\n   \xE2\x94\x82\n";
  std::string msg;
  uint32_t line = 0, col = 0;
  ShaderLive::parse_naga(log, &msg, &line, &col);
  CHECK(msg == "expected `:`, found \";\"");
  CHECK(line == 20);
  CHECK(col == 39);
  ShaderLive::parse_naga("something bad\n", &msg, &line, &col);
  CHECK(msg == "something bad");
  CHECK(line == 0);
}

TEST_CASE("셰이더 고쳐 보기: 파일을 만들고, 틀리면 오류 줄과 함께 앞의 판을 쓰고, 고치면 다시 불러온다") {
  Fx f("shader_live");
  ShaderLive& live = f.ed.shaders();
  live.add(kBlob);
  CHECK(live.get("testmesh") == &kBlob);
  Json list = f.run("shader.list");
  CHECK(list["shaders"].size() == 1);
  CHECK(list["shaders"][0].str("status") == "builtin");
  CHECK(list["shaders"][0].str("path").find("shaders") != std::string::npos);

  // 고칠 파일: 빌드 판을 복사한다
  Json e = f.run("shader.edit", R"({"name":"testmesh"})");
  const std::string path = e.str("path");
  CHECK(fs::exists(path));
  CHECK(f.run("shader.source", R"({"name":"testmesh"})").str("source") == kGood);
  live.poll();  // 처음 보는 파일: 컴파일해 쓴다
  CHECK(live.state("testmesh").status == "ok");
  CHECK(live.get("testmesh") != &kBlob);
  // 웹에는 naga가 없다. 그곳의 검사는 WebGPU가 한다 (아래 비동기 검사 시험이 같은 길을 본다)
  if (live.compiler().empty()) return;
  CHECK(live.get("testmesh")->spirv && live.get("testmesh")->spirv[0] == 0x07230203u);
  const uint64_t rev = live.revision("testmesh");
  const prism::gpu::ShaderBlob* good = live.get("testmesh");

  // 틀린 원문: 오류와 줄, 앞의 판 그대로, 알림
  std::string bad = kGood;
  bad.replace(bad.find("return u.tint;"), 14, "return u.tint");
  Json w = f.run("shader.write", "{\"name\":\"testmesh\",\"source\":" + json_str(bad) + "}");
  CHECK(w.flag("compiled", true) == false);
  CHECK(w.str("status") == "error");
  CHECK(w.num("line", -1) == 4);
  CHECK(!w.str("error").empty());
  CHECK(live.get("testmesh") == good);
  CHECK(live.revision("testmesh") == rev);
  CHECK(f.logged("error", "testmesh"));
  CHECK(f.ed.status().flag("shader_errors", false));

  // 바깥 편집기로 고쳐 저장: poll이 알아채고 다시 불러온다
  std::string fixed = kGood;
  fixed.replace(fixed.find("return u.tint;"), 14, "return u.tint * 0.5;");
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << fixed;
  }
  live.poll();
  CHECK(live.state("testmesh").status == "ok");
  CHECK(live.revision("testmesh") == rev + 1);
  CHECK(std::string(live.get("testmesh")->wgsl_text()) == fixed);
  CHECK(f.logged("info", "다시 불러옴"));
  CHECK(!f.ed.status().flag("shader_errors", true));

  // 되돌리기: 파일을 지우고 빌드 판으로
  Json rv = f.run("shader.revert", R"({"name":"testmesh"})");
  CHECK(rv.str("status") == "builtin");
  CHECK(!fs::exists(path));
  CHECK(live.get("testmesh") == &kBlob);
  CHECK(!f.run("shader.edit", R"({"name":"nope"})").is_obj());
}

TEST_CASE("셰이더 고쳐 보기: 장치 검사(웹)가 나중에 답하고, 장치가 받지 않으면 앞의 판으로") {
  Fx f("shader_check");
  ShaderLive& live = f.ed.shaders();
  live.set_compiler("");  // 웹처럼 WGSL만
  live.add(kBlob);
  std::vector<ShaderLive::Done> waiting;
  live.set_checker([&](const prism::gpu::ShaderBlob& b, ShaderLive::Done done) {
    CHECK(b.spirv == nullptr);
    waiting.push_back(std::move(done));
  });
  std::string error;
  std::string text = kGood;
  CHECK(live.write("testmesh", text, &error));
  CHECK(live.state("testmesh").status == "checking");
  CHECK(live.get("testmesh") == &kBlob);
  CHECK(waiting.size() == 1);
  waiting[0](true, {}, 0);
  CHECK(live.state("testmesh").status == "ok");
  const prism::gpu::ShaderBlob* v1 = live.get("testmesh");
  CHECK(v1 != &kBlob);

  // 장치가 틀렸다고 답한다
  CHECK(live.write("testmesh", text + "\n// 2", &error));
  waiting[1](false, "unresolved identifier", 7);
  CHECK(live.state("testmesh").status == "error");
  CHECK(live.state("testmesh").line == 7);
  CHECK(live.get("testmesh") == v1);

  // 늦게 온 앞의 답은 버린다
  CHECK(live.write("testmesh", text + "\n// 3", &error));
  CHECK(live.write("testmesh", text + "\n// 4", &error));
  waiting[2](true, {}, 0);
  CHECK(live.state("testmesh").status == "checking");
  waiting[3](true, {}, 0);
  CHECK(live.state("testmesh").status == "ok");
  CHECK(std::string(live.get("testmesh")->wgsl_text()) == text + "\n// 4");

  // 파이프라인을 못 만들었다: 앞의 좋은 판(v1 다음의 // 4 앞 = v1)으로
  const uint64_t rev = live.revision("testmesh");
  live.fail("testmesh", "pipeline");
  CHECK(live.state("testmesh").status == "error");
  CHECK(live.get("testmesh") == v1);
  CHECK(live.revision("testmesh") == rev + 1);
}
