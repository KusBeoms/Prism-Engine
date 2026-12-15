// 성능과 셰이더 명령 (C1-8):
// perf.frames  최근 프레임 시간(ms)과 예산 선, 평균·최대·95%·예산 넘은 프레임
// perf.stats   화면 통계: 그리기 호출, 정점·삼각형, 보이는 노드, 뷰 크기
// shader.*     셰이더 목록·고칠 파일 만들기·원문·쓰기·다시 불러오기·되돌리기 (오류는 알림과 화면에)
#include <algorithm>
#include <cmath>

#include "editor_impl.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

double round2(double v) { return std::round(v * 100.0) / 100.0; }

Json shader_json(const ShaderState& st) {
  Json j = Json::object();
  j.set("name", st.name);
  j.set("status", st.status);
  j.set("file", st.file);
  j.set("path", st.path);
  j.set("error", st.error);
  j.set("line", double(st.line));
  j.set("column", double(st.column));
  j.set("revision", double(st.revision));
  return j;
}

}  // namespace

void Editor::Impl::register_perf_commands() {
  Editor& E = ed;

  def("perf.frames", "최근 프레임 시간(ms)과 예산: 평균·최대·95%·예산을 넘은 프레임 수. count는 최근 몇 개(기본 모두)",
      R"J({"type":"object","title":"프레임 시간","x-readonly":true,"x-group":"view","additionalProperties":false,
          "properties":{"count":{"type":"integer","minimum":1,"maximum":240,"title":"최근 몇 개"}}})J",
      [&E](const Json& a) -> Out {
        const auto& f = E.frames();
        const size_t n = a.has("count") ? std::min(f.size(), size_t(a.num("count", 240))) : f.size();
        std::vector<double> v(f.end() - std::ptrdiff_t(n), f.end());
        const double budget = E.frame_budget_ms();
        Json frames = Json::array();
        double sum = 0, mx = 0;
        size_t over = 0;
        for (double ms : v) {
          frames.push(round2(ms));
          sum += ms;
          mx = std::max(mx, ms);
          if (ms > budget) ++over;
        }
        std::vector<double> sorted = v;
        std::sort(sorted.begin(), sorted.end());
        const double avg = v.empty() ? 0.0 : sum / double(v.size());
        const double p95 = sorted.empty() ? 0.0 : sorted[std::min(sorted.size() - 1, size_t(double(sorted.size()) * 0.95))];
        Json r = Json::object();
        r.set("frames", std::move(frames));
        r.set("budget_ms", round2(budget));
        r.set("avg_ms", round2(avg));
        r.set("max_ms", round2(mx));
        r.set("p95_ms", round2(p95));
        r.set("over", double(over));
        r.set("fps", avg > 0 ? std::round(1000.0 / avg) : 0.0);
        return ok(std::move(r));
      });

  def("perf.stats", "화면 통계: 프레임 시간, 그리기 호출, 정점·삼각형, 노드(보이는 것·모두), 3D 뷰 크기",
      R"J({"type":"object","title":"화면 통계","x-readonly":true,"x-group":"view","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) -> Out {
        const Json s = E.status();
        const auto& v = E.view();
        Json r = Json::object();
        r.set("frame_ms", s["frame_ms"]);
        r.set("fps", s["fps"]);
        r.set("draw_calls", double(v.draw_calls));
        r.set("vertices", double(v.vertices));
        r.set("triangles", s["triangles"]);
        r.set("nodes", s["nodes"]);
        r.set("visible_nodes", double(v.visible_nodes));
        Json size = Json::array();
        size.push(double(v.width));
        size.push(double(v.height));
        r.set("view", std::move(size));
        r.set("scene", E.active_scene());
        return ok(std::move(r));
      });

  // ---------------- 셰이더 ----------------
  def("shader.list", "셰이더 목록: 상태(builtin 빌드 판, ok 고친 파일 판, error, checking), 고칠 파일 자리, 마지막 오류와 줄",
      R"J({"type":"object","title":"셰이더 목록","x-readonly":true,"x-group":"shader","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) -> Out {
        Json list = Json::array();
        for (const ShaderState& st : E.shaders().list()) list.push(shader_json(st));
        Json r = Json::object();
        r.set("shaders", std::move(list));
        r.set("dir", E.shaders().dir());
        r.set("compiler", E.shaders().compiler().empty() ? "WGSL 그대로 (웹)" : E.shaders().compiler());
        return ok(std::move(r));
      });

  static const char* kName = R"J({"type":"string","minLength":1,"maxLength":64,"title":"셰이더 이름"})J";
  const std::string name_only = std::string(R"J({"type":"object","additionalProperties":false,"required":["name"],
      "x-history":false,"x-group":"shader","properties":{"name":)J") + kName + "}}";

  def("shader.source", "셰이더 원문(WGSL): 고친 파일이 있으면 그것, 없으면 빌드에 넣은 판",
      (R"J({"type":"object","title":"셰이더 원문","x-readonly":true,"x-group":"shader","additionalProperties":false,
          "required":["name"],"properties":{"name":)J" + std::string(kName) +
       R"J(,"builtin":{"type":"boolean","default":false,"title":"빌드 판을 보기"}}})J").c_str(),
      [&E](const Json& a) -> Out {
        const std::string name = a.str("name");
        if (!E.shaders().has(name)) return err("없는 셰이더: " + name);
        Json r = shader_json(E.shaders().state(name));
        r.set("source", a.flag("builtin", false) ? E.shaders().builtin_source(name) : E.shaders().source(name));
        return ok(std::move(r));
      });

  def("shader.edit", "셰이더를 고칠 파일을 만든다 (작업 폴더/shaders/<이름>.wgsl, 없으면 빌드 판을 복사). 고치고 저장하면 바로 다시 불러온다",
      ("{\"title\":\"셰이더 고칠 파일 만들기\"," + name_only.substr(1)).c_str(),
      [&E](const Json& a) -> Out {
        std::string path, error;
        if (!E.shaders().edit(a.str("name"), &path, &error)) return err(error);
        Json r = shader_json(E.shaders().state(a.str("name")));
        r.set("path", path);
        return ok(std::move(r));
      });

  def("shader.write", "셰이더 파일에 원문을 쓰고 다시 불러온다. 컴파일이 안 되면 오류와 줄을 돌려주고 앞의 판을 계속 쓴다",
      (R"J({"type":"object","title":"셰이더 쓰기","x-history":false,"x-group":"shader","additionalProperties":false,
          "required":["name","source"],"properties":{"name":)J" + std::string(kName) +
       R"J(,"source":{"type":"string","maxLength":1000000,"title":"WGSL 원문","x-widget":"code"}}})J").c_str(),
      [&E](const Json& a) -> Out {
        const std::string name = a.str("name");
        if (!E.shaders().has(name)) return err("없는 셰이더: " + name);
        std::string error;
        const bool good = E.shaders().write(name, a.str("source"), &error);
        Json r = shader_json(E.shaders().state(name));
        r.set("compiled", good);
        return ok(std::move(r));
      });

  def("shader.reload", "셰이더 파일을 다시 읽어 컴파일한다 (이름이 없으면 모두)",
      R"J({"type":"object","title":"셰이더 다시 불러오기","x-history":false,"x-group":"shader","additionalProperties":false,
          "properties":{"name":{"type":"string","maxLength":64,"title":"셰이더 이름 (비면 모두)"}}})J",
      [&E](const Json& a) -> Out {
        std::vector<std::string> names;
        if (a.str("name").empty()) names = E.shaders().names();
        else names.push_back(a.str("name"));
        Json list = Json::array();
        bool all = true;
        for (auto& n : names) {
          if (!E.shaders().has(n)) return err("없는 셰이더: " + n);
          std::string error;
          all = E.shaders().reload(n, &error) && all;
          list.push(shader_json(E.shaders().state(n)));
        }
        Json r = Json::object();
        r.set("shaders", std::move(list));
        r.set("compiled", all);
        return ok(std::move(r));
      });

  def("shader.revert", "고친 셰이더 파일을 지우고 빌드에 넣은 판으로 돌아간다",
      ("{\"title\":\"셰이더 되돌리기\"," + name_only.substr(1)).c_str(),
      [&E](const Json& a) -> Out {
        const std::string name = a.str("name");
        if (!E.shaders().has(name)) return err("없는 셰이더: " + name);
        std::string error;
        if (!E.shaders().revert(name, &error)) return err(error);
        return ok(shader_json(E.shaders().state(name)));
      });
}

}  // namespace prism::editor
