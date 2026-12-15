// 월드 셀 명령 (C3c-1, 285~288):
// world.cells       셀 표: 상태(불러옴·기다림·내림), LOD, 거리, 폴리곤·노드·메모리, 예산 넘음
// world.cell.load   사람이 내린 셀을 다시 올린다
// world.cell.unload 셀을 내린다 (그리지도 고르지도 않는다. 씬 자료는 그대로)
// world.focus       일하는 셀만 올린다 (셀 열쇠, 또는 고른 것 둘레)
// world.focus.clear 일하는 셀을 풀어 반경 규칙으로 돌아간다
// world.origin      지금 원점(카메라가 든 셀)과 옮긴 횟수, 정밀도
// 셀은 보기 상태라 되돌리기 기록에 남지 않는다.
#include <cmath>
#include <cstdio>
#include <set>

#include "editor_impl.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/simplify.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

double round2(double v) { return std::round(v * 100.0) / 100.0; }

Json key_json(const World::Key& k) {
  Json a = Json::array();
  a.push(double(k.first));
  a.push(double(k.second));
  return a;
}

// "cx,cz" 셀 열쇠들. 틀리면 이유
bool parse_keys(const Json& list, std::vector<World::Key>& out, std::string* why) {
  if (!list.is_arr()) {
    *why = "셀 열쇠 목록이 필요";
    return false;
  }
  for (size_t i = 0; i < list.size(); ++i) {
    const std::string s = list[i].as_str();
    long long cx = 0, cz = 0;
    char tail = 0;
    if (std::sscanf(s.c_str(), "%lld,%lld%c", &cx, &cz, &tail) != 2) {
      *why = "셀 열쇠는 \"x,z\" 꼴: " + s;
      return false;
    }
    out.push_back({int64_t(cx), int64_t(cz)});
  }
  return true;
}

Json cell_json(const World& w, const WorldCell& c) {
  Json j = Json::object();
  j.set("key", cell_key(c.cx, c.cz));
  j.set("cell", key_json({c.cx, c.cz}));
  j.set("state", state_name(c.state));
  j.set("lod", c.lod);
  j.set("distance", round2(c.distance));
  j.set("city_triangles", double(c.city_triangles));
  j.set("node_triangles", double(c.node_triangles));
  j.set("triangles", double(c.triangles()));
  j.set("nodes", c.nodes);
  j.set("bytes", double(c.bytes()));
  j.set("over_budget", c.over_budget);
  j.set("user_unloaded", c.user_unloaded);
  j.set("focus", c.focus);
  auto h = w.hlod().find({c.cx, c.cz});
  if (h != w.hlod().end()) {
    Json hj = Json::object();
    hj.set("source_triangles", double(h->second.source_triangles));
    hj.set("lod1_triangles", double(h->second.lod1.size() / 3));
    hj.set("lod2_triangles", double(h->second.lod2.size() / 3));
    hj.set("stale", w.hlod_stale({c.cx, c.cz}));
    hj.set("drawn", w.hlod_level({c.cx, c.cz}));
    j.set("hlod", std::move(hj));
  }
  return j;
}

}  // namespace

void Editor::Impl::register_world_commands() {
  Editor& E = ed;
  auto refresh = [&E] { E.world().refresh(E.scene(), &E.city_model()); };
  auto origin_json = [&E] {
    const World& w = E.world();
    Json o = Json::object();
    o.set("cell", key_json(w.origin()));
    o.set("key", cell_key(w.origin().first, w.origin().second));
    const DVec3 c = w.camera_world();
    Json cam = Json::array();
    cam.push(round2(c.x));
    cam.push(round2(c.y));
    cam.push(round2(c.z));
    o.set("camera", std::move(cam));
    o.set("moves", double(w.origin_moves()));
    o.set("farthest_m", round2(w.farthest()));
    o.set("precision_mm", std::round(w.precision_mm() * 1000.0) / 1000.0);
    o.set("precision_warn", w.precision_mm() > World::kPrecisionWarnMm);
    o.set("active", w.active());
    return o;
  };

  def("world.cells",
      "월드 셀 표(256 m): 상태 loaded·queued·unloaded, LOD(0 가까움·1 중간·2 멀리), 카메라에서의 거리, 도시·노드 폴리곤, 노드 수, "
      "메모리(바이트), 예산 넘음, 사람이 내림, 일하는 셀. state로 거른다",
      R"J({"type":"object","title":"월드 셀","x-readonly":true,"x-group":"world","additionalProperties":false,
          "properties":{"state":{"type":"string","enum":["loaded","queued","unloaded"],"title":"이 상태만"}}})J",
      [&E, refresh, origin_json](const Json& a) -> Out {
        refresh();
        const World& w = E.world();
        const std::string only = a.str("state", "");
        Json list = Json::array();
        int loaded = 0;
        uint64_t tris = 0, bytes = 0;
        for (const auto& [k, c] : w.cells()) {
          if (c.state == WorldCell::State::Loaded) {
            ++loaded;
            tris += c.triangles();
            bytes += c.bytes();
          }
          if (!only.empty() && only != state_name(c.state)) continue;
          list.push(cell_json(w, c));
        }
        Json focus = Json::array();
        for (const auto& k : w.focus()) focus.push(cell_key(k.first, k.second));
        Json r = Json::object();
        r.set("origin", origin_json());
        r.set("streaming", w.streaming());
        r.set("radius", E.settings().num("world_load_radius", 2048));
        r.set("focus", std::move(focus));
        r.set("total", double(w.cells().size()));
        r.set("loaded", loaded);
        r.set("loaded_triangles", double(tris));
        r.set("loaded_bytes", double(bytes));
        r.set("cells", std::move(list));
        return ok(std::move(r));
      });

  auto load_cmd = [&E, refresh](bool unload) {
    return [&E, refresh, unload](const Json& a) -> Out {
      std::vector<World::Key> keys;
      std::string why;
      if (!parse_keys(a["cells"], keys, &why)) return err(why);
      refresh();
      const int n = E.world().set_user_unloaded(keys, unload);
      Json r = Json::object();
      r.set("changed", n);
      return ok(std::move(r));
    };
  };
  def("world.cell.load", "사람이 내린 셀을 다시 올린다 (반경 밖이면 스트리밍이 다시 내릴 수 있다). cells는 \"x,z\" 셀 열쇠",
      R"J({"type":"object","title":"셀 올리기","x-history":false,"x-group":"world","additionalProperties":false,"required":["cells"],
          "properties":{"cells":{"type":"array","maxItems":4096,"items":{"type":"string","maxLength":40},"title":"셀 열쇠"}}})J",
      load_cmd(false));
  def("world.cell.unload", "셀을 내린다: 그 셀의 노드와 도시를 그리지도 고르지도 않는다 (씬 자료는 그대로). cells는 \"x,z\" 셀 열쇠",
      R"J({"type":"object","title":"셀 내리기","x-history":false,"x-group":"world","additionalProperties":false,"required":["cells"],
          "properties":{"cells":{"type":"array","maxItems":4096,"items":{"type":"string","maxLength":40},"title":"셀 열쇠"}}})J",
      load_cmd(true));

  def("world.focus",
      "일하는 셀만 올린다: cells(\"x,z\")나 selection(고른 것이 든 셀). margin은 둘레 몇 셀을 더할지. 나머지 셀은 내려간다",
      R"J({"type":"object","title":"일하는 셀만","x-history":false,"x-group":"world","additionalProperties":false,
          "properties":{"cells":{"type":"array","maxItems":4096,"items":{"type":"string","maxLength":40},"title":"셀 열쇠"},
                        "selection":{"type":"boolean","default":false,"title":"고른 것이 든 셀"},
                        "margin":{"type":"integer","minimum":0,"maximum":8,"default":0,"title":"둘레 셀"}}})J",
      [&E, refresh](const Json& a) -> Out {
        std::vector<World::Key> keys;
        std::string why;
        if (a.has("cells") && !parse_keys(a["cells"], keys, &why)) return err(why);
        if (a.flag("selection", false)) {
          if (E.selection().empty()) return err("고른 것이 없음");
          for (NodeId id : E.selection()) {
            const DVec3 t = node_world(E.scene(), id).t;
            keys.push_back(E.world().cell_of_local(t.x, t.z));
          }
        }
        if (keys.empty()) return err("일할 셀이 없음 (cells나 selection)");
        const int m = int(a.num("margin", 0));
        std::set<World::Key> set;
        for (const auto& k : keys)
          for (int dx = -m; dx <= m; ++dx)
            for (int dz = -m; dz <= m; ++dz) set.insert({k.first + dx, k.second + dz});
        refresh();
        E.world().set_focus(set);
        Json list = Json::array();
        for (const auto& k : set) list.push(cell_key(k.first, k.second));
        Json r = Json::object();
        r.set("focus", std::move(list));
        return ok(std::move(r));
      });
  def("world.focus.clear", "일하는 셀을 풀어 카메라 둘레 반경 규칙으로 돌아간다",
      R"J({"type":"object","title":"일하는 셀 풀기","x-history":false,"x-group":"world","additionalProperties":false,"properties":{}})J",
      [&E, refresh](const Json&) -> Out {
        refresh();
        E.world().set_focus({});
        return ok();
      });

  def("world.hlod.build",
      "멀리 보이는 셀의 합친 메시를 만든다: LOD 1은 셀의 도시와 메시 노드를 한데 모아 줄인 것(모으기 칸 cluster m), "
      "LOD 2는 2.5D 기둥 임포스터(grid×grid). cells가 비면 내용이 있는 모든 셀. 셀 내용이 바뀌면 낡음(stale)이 되어 원래 메시로 그린다",
      R"J({"type":"object","title":"셀 합친 메시 만들기","x-history":false,"x-group":"world","additionalProperties":false,
          "properties":{"cells":{"type":"array","maxItems":4096,"items":{"type":"string","maxLength":40},"title":"셀 열쇠"},
                        "cluster":{"type":"number","minimum":0.25,"maximum":64,"title":"LOD 1 모으기 칸(m)"},
                        "grid":{"type":"integer","minimum":2,"maximum":64,"title":"LOD 2 기둥 수(한 변)"}}})J",
      [&E](const Json& a) -> Out {
        std::vector<World::Key> keys;
        std::string why;
        if (a.has("cells") && !parse_keys(a["cells"], keys, &why)) return err(why);
        const double cluster = a.num("cluster", E.settings().num("world_hlod_cluster", 4));
        const int grid = int(a.num("grid", E.settings().num("world_hlod_grid", 16)));
        World& w = E.world();
        const int n = w.build_hlod(E.scene(), &E.city_model(), keys, cluster, grid);
        Json cells = Json::array();
        uint64_t src = 0, l1 = 0, l2 = 0;
        for (const auto& [k, h] : w.hlod()) {
          src += h.source_triangles;
          l1 += h.lod1.size() / 3;
          l2 += h.lod2.size() / 3;
          Json c = Json::object();
          c.set("key", cell_key(k.first, k.second));
          c.set("source_triangles", double(h.source_triangles));
          c.set("lod1_triangles", double(h.lod1.size() / 3));
          c.set("lod2_triangles", double(h.lod2.size() / 3));
          cells.push(std::move(c));
        }
        Json r = Json::object();
        r.set("built", n);
        r.set("source_triangles", double(src));
        r.set("lod1_triangles", double(l1));
        r.set("lod2_triangles", double(l2));
        r.set("cells", std::move(cells));
        return ok(std::move(r));
      });
  def("world.hlod.clear", "셀 합친 메시를 모두 지운다 (멀리 있는 셀도 원래 메시로 그린다)",
      R"J({"type":"object","title":"셀 합친 메시 지우기","x-history":false,"x-group":"world","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) -> Out {
        E.world().clear_hlod();
        return ok();
      });

  def("world.origin",
      "지금 원점(카메라가 든 셀)과 카메라 월드 좌표, 원점을 옮긴 횟수, 편집 원점에서 가장 먼 내용까지 거리와 float 정밀도(mm). "
      "정밀도가 1mm보다 거칠면 precision_warn",
      R"J({"type":"object","title":"원점","x-readonly":true,"x-group":"world","additionalProperties":false,"properties":{}})J",
      [refresh, origin_json](const Json&) -> Out {
        refresh();
        return ok(origin_json());
      });
}

}  // namespace prism::editor
