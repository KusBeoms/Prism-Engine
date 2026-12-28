// 성능과 셰이더 명령 (C1-8):
// perf.frames  최근 프레임 시간(ms)과 예산 선, 평균·최대·95%·예산 넘은 프레임
// perf.rate    지난 0.5초의 초당 프레임과 CPU·GPU 시간, 프레임 제한을 풀었는지
// perf.uncap   프레임 제한을 풀고 최대로 그리기 (최대 FPS 재기)
// perf.stats   화면 통계: 그리기 호출, 정점·삼각형, 보이는 노드, 뷰 크기
// perf.memory 재질 그림·메시·도시·합친 메시의 GPU 메모리와 예산, 메시 에셋(CPU), 셀마다 폴리곤·메모리 (424)
// perf.slow    오래 걸린 명령의 이름과 시간 (화면이 멈춘 까닭 찾기)
// shader.*     셰이더 목록·고칠 파일 만들기·원문·쓰기·다시 불러오기·되돌리기 (오류는 알림과 화면에)
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

#include "editor_impl.hpp"
#include "prism/editor/mesh.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

double round2(double v) { return std::round(v * 100.0) / 100.0; }
constexpr double kMB = 1024.0 * 1024.0;
double mb(uint64_t bytes) { return round2(double(bytes) / kMB); }

std::string with_commas(uint64_t v) {
  std::string s = std::to_string(v);
  for (int i = int(s.size()) - 3; i > 0; i -= 3) s.insert(size_t(i), ",");
  return s;
}

uint64_t asset_bytes(const MeshData& m) {
  return m.positions.size() * 12 + m.normals.size() * 12 + m.uvs.size() * 8 + m.colors.size() * 12 + m.indices.size() * 4;
}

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

uint64_t Editor::texture_budget_bytes() const { return uint64_t(settings_.num("memory_budget_textures_mb", 512) * kMB); }
uint64_t Editor::geometry_budget_bytes() const { return uint64_t(settings_.num("memory_budget_geometry_mb", 512) * kMB); }

int Editor::check_budgets() {
  const bool warn = settings_.flag("budget_warn", true);
  const double tris_budget = settings_.num("world_budget_triangles", 2000000);
  const double cell_mb = settings_.num("world_budget_mb", 256);
  int shown = 0, more = 0;
  std::set<World::Key> now;
  std::vector<const WorldCell*> fresh;
  for (const auto& [k, c] : world_.cells()) {
    if (!c.over_budget || c.state != WorldCell::State::Loaded) continue;
    now.insert(k);
    if (!budget_cells_.count(k) && warn) fresh.push_back(&c);
  }
  // 카메라에 가까운 셀부터 세 개까지 알리고 나머지는 한 줄로
  std::sort(fresh.begin(), fresh.end(), [](const WorldCell* x, const WorldCell* y) { return x->distance < y->distance; });
  for (const WorldCell* c : fresh) {
    if (shown >= 3) {
      ++more;
      continue;
    }
    char b[240];
    std::snprintf(b, sizeof b, "셀 (%lld, %lld)이 예산을 넘음: 삼각형 %s (예산 %s), 메모리 %.1f MB (예산 %.0f MB)",
                  static_cast<long long>(c->cx), static_cast<long long>(c->cz), with_commas(c->triangles()).c_str(),
                  with_commas(uint64_t(tris_budget)).c_str(), double(c->bytes()) / kMB, cell_mb);
    notify("warn", b, "world");
    ++shown;
  }
  if (more) notify("warn", "그 밖에 " + std::to_string(more) + "개 셀도 예산을 넘음 (월드 패널의 셀 표)", "world");
  budget_cells_ = warn ? std::move(now) : std::set<World::Key>{};
  int n = shown + more;
  auto gpu = [&](bool& flag, uint64_t bytes, uint64_t budget, const char* what) {
    const bool over = bytes > budget;
    if (over && !flag && warn) {
      char b[200];
      std::snprintf(b, sizeof b, "%s GPU 메모리가 예산을 넘음: %.1f MB (예산 %.0f MB)", what, double(bytes) / kMB, double(budget) / kMB);
      notify("warn", b, "perf");
      ++n;
    }
    flag = over && warn;
  };
  gpu(budget_textures_, view_.texture_bytes, texture_budget_bytes(), "재질 그림");
  gpu(budget_geometry_, view_.geometry_bytes(), geometry_budget_bytes(), "메시");
  return n;
}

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

  def("perf.rate",
      "지난 0.5초의 초당 프레임(엔진이 끝까지 그린 것만)과 프레임·CPU·GPU 시간. uncapped가 거짓이면 화면 주사율에 묶인 값이라 최대가 아니다. fps가 0이면 아직 재는 중",
      R"J({"type":"object","title":"초당 프레임","x-readonly":true,"x-group":"view","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) -> Out {
        const Editor::FrameRate& f = E.frame_rate();
        double gpu = 0;
        for (const auto& p : E.gpu_passes()) gpu += p.ms;
        Json r = Json::object();
        r.set("fps", std::round(f.fps * 10.0) / 10.0);
        r.set("frame_ms", round2(f.frame_ms));
        r.set("cpu_ms", round2(f.cpu_ms));
        r.set("gpu_ms", round2(gpu));
        r.set("gpu_supported", E.gpu_timing());
        r.set("uncapped", E.uncapped());
        r.set("can_uncap", E.can_uncap);
        return ok(std::move(r));
      });

  def("perf.uncap",
      "최대 FPS 재기: 켜면 화면 주사율을 기다리지 않고 쉬지 않고 그린다. 게임 빠르기는 그대로다. 전기와 열이 늘어 이번 실행에만 켜지고 저장하지 않는다. "
      "잰 값은 perf.rate. 제한을 풀 수 없는 실행(창 없는 MCP, prism_viewer 창)에서는 켜지지 않고 까닭을 알린다",
      R"J({"type":"object","title":"프레임 제한 풀기","x-history":false,"x-group":"view","additionalProperties":false,"required":["on"],
          "properties":{"on":{"type":"boolean","title":"제한 풀기"}}})J",
      [&E](const Json& a) -> Out {
        if (!E.set_uncapped(a.flag("on", false))) return err("이 실행은 화면 주사율에 맞춰 그려 프레임 제한을 풀 수 없음");
        Json r = Json::object();
        r.set("uncapped", E.uncapped());
        return ok(std::move(r));
      });

  def("perf.stats", "화면 통계: 프레임 시간, 그리기 호출, 정점·삼각형, 노드(보이는 것·모두), 컬링, 셀 스트리밍(올라온·기다리는 셀, 올린 도시 칸 수와 시간), 3D 뷰 크기",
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
        {
          Json c = Json::object();
          c.set("enabled", E.settings().flag("culling", true));
          c.set("tested", double(v.cull_tested));
          c.set("frustum", double(v.cull_frustum));
          c.set("occluded", double(v.cull_occluded));
          c.set("occluders", double(v.cull_occluders));
          r.set("culling", std::move(c));
        }
        {
          // 셀 스트리밍: 지금 상태마다 셀 수와 켠 뒤로 올린 도시 칸
          int loaded = 0, queued = 0;
          for (const auto& [k, c] : E.world().cells()) {
            loaded += c.state == WorldCell::State::Loaded;
            queued += c.state == WorldCell::State::Queued;
          }
          Json c = Json::object();
          c.set("cells", double(E.world().cells().size()));
          c.set("loaded", loaded);
          c.set("queued", queued);
          c.set("uploaded", double(v.cells_uploaded));
          c.set("upload_ms", round2(v.cells_upload_ms));
          r.set("streaming", std::move(c));
        }
        Json size = Json::array();
        size.push(double(v.width));
        size.push(double(v.height));
        r.set("view", std::move(size));
        r.set("scene", E.active_scene());
        return ok(std::move(r));
      });

  def("perf.slow", "화면을 오래(500 ms 이상) 막은 명령: 이름, 걸린 시간(ms), 몇 초 전. 최근 64개까지, 새것부터",
      R"J({"type":"object","title":"느린 명령","x-readonly":true,"x-group":"view","additionalProperties":false,"properties":{}})J",
      [this](const Json&) {
        const auto now = std::chrono::steady_clock::now();
        const Commands& c = ed.kernel().commands();
        Json list = Json::array();
        for (auto it = c.slow().rbegin(); it != c.slow().rend(); ++it) {
          Json s = Json::object();
          s.set("name", it->name);
          s.set("ms", round2(it->ms));
          s.set("ago_s", round2(std::chrono::duration<double>(now - it->ended).count()));
          list.push(std::move(s));
        }
        Json j = Json::object();
        j.set("threshold_ms", c.slow_ms());
        j.set("commands", std::move(list));
        return ok(std::move(j));
      });
  def("perf.memory",
      "메모리와 예산: GPU에 올린 재질 그림·노드 메시·도시 칸·합친 메시(바이트, MB), 장치에 잡힌 모두(device: 화면 그림·그림자 지도까지), 메시 에셋(CPU), "
      "셀마다 삼각형·메모리·예산 넘음 (메모리 큰 순, sort=triangles면 삼각형 순). GPU 값은 지난 프레임 것 (머리 없는 실행은 0)",
      R"J({"type":"object","title":"메모리와 예산","x-readonly":true,"x-group":"view","additionalProperties":false,
          "properties":{"limit":{"type":"integer","minimum":1,"maximum":10000,"default":20,"title":"셀 몇 개까지"},
                        "sort":{"type":"string","enum":["bytes","triangles"],"default":"bytes","title":"셀 순서"}}})J",
      [&E](const Json& a) -> Out {
        const auto& v = E.view();
        auto part = [](uint64_t bytes, double count = -1) {
          Json j = Json::object();
          j.set("bytes", double(bytes));
          j.set("mb", mb(bytes));
          if (count >= 0) j.set("count", count);
          return j;
        };
        Json gpu = Json::object();
        gpu.set("textures", part(v.texture_bytes, double(v.texture_count)));
        gpu.set("meshes", part(v.mesh_bytes, double(v.mesh_count)));
        gpu.set("city", part(v.city_bytes));
        gpu.set("hlod", part(v.hlod_bytes));
        gpu.set("geometry", part(v.geometry_bytes()));
        gpu.set("total_mb", mb(v.texture_bytes + v.geometry_bytes()));
        Json dev = Json::object();
        dev.set("buffers", part(v.device_buffer_bytes, double(v.device_buffers)));
        dev.set("textures", part(v.device_texture_bytes, double(v.device_textures)));
        dev.set("mb", mb(v.device_buffer_bytes + v.device_texture_bytes));
        gpu.set("device", std::move(dev));
        Json budgets = Json::object();
        budgets.set("textures_mb", mb(E.texture_budget_bytes()));
        budgets.set("geometry_mb", mb(E.geometry_budget_bytes()));
        budgets.set("cell_triangles", E.settings().num("world_budget_triangles", 2000000));
        budgets.set("cell_mb", E.settings().num("world_budget_mb", 256));
        Json over = Json::object();
        over.set("textures", v.texture_bytes > E.texture_budget_bytes());
        over.set("geometry", v.geometry_bytes() > E.geometry_budget_bytes());
        // 메시 에셋 (CPU 창고)
        uint64_t abytes = 0;
        size_t acount = 0;
        for (const std::string& id : mesh_store().ids())
          if (const MeshAsset* m = mesh_store().get(id)) {
            abytes += asset_bytes(m->data);
            ++acount;
          }
        // 셀
        E.world().refresh(E.scene(), &E.city_model());
        std::vector<const WorldCell*> cells;
        size_t over_cells = 0;
        uint64_t cell_total = 0;
        for (const auto& [k, c] : E.world().cells()) {
          if (!c.triangles() && !c.nodes) continue;
          cells.push_back(&c);
          cell_total += c.bytes();
          if (c.over_budget) ++over_cells;
        }
        const bool by_tris = a.str("sort", "bytes") == "triangles";
        std::sort(cells.begin(), cells.end(), [by_tris](const WorldCell* x, const WorldCell* y) {
          const uint64_t xa = by_tris ? x->triangles() : x->bytes(), ya = by_tris ? y->triangles() : y->bytes();
          return xa != ya ? xa > ya : std::make_pair(x->cx, x->cz) < std::make_pair(y->cx, y->cz);
        });
        const size_t limit = size_t(a.num("limit", 20));
        Json list = Json::array();
        for (size_t i = 0; i < cells.size() && i < limit; ++i) {
          const WorldCell& c = *cells[i];
          Json j = Json::object();
          Json key = Json::array();
          key.push(double(c.cx));
          key.push(double(c.cz));
          j.set("cell", std::move(key));
          j.set("state", state_name(c.state));
          j.set("triangles", double(c.triangles()));
          j.set("mb", mb(c.bytes()));
          j.set("city_mb", mb(c.city_bytes));
          j.set("nodes_mb", mb(c.node_bytes));
          j.set("nodes", double(c.nodes));
          j.set("over_budget", c.over_budget);
          list.push(std::move(j));
        }
        Json r = Json::object();
        r.set("gpu", std::move(gpu));
        r.set("budgets", std::move(budgets));
        r.set("over", std::move(over));
        Json assets = part(abytes, double(acount));
        r.set("mesh_assets", std::move(assets));
        r.set("cells", std::move(list));
        r.set("cells_total", double(cells.size()));
        r.set("cells_over", double(over_cells));
        r.set("cells_mb", mb(cell_total));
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
