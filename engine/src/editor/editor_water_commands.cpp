// 물 명령 (자연현상 7단계): 사람(에디터 물 묶음·인스펙터)과 AI(MCP)가 같은 명령을 부른다.
//   water.info     씬의 물(바다·호수·강·폭포)과 값, 바람이 정한 유의 파고
//   water.presets  미리 설정 목록과 값 (ocean, lake, river, waterfall)
//   water.preset   고른(또는 준) 노드의 water 컴포넌트를 미리 설정 값으로 (없으면 붙인다, 되돌리기 됨)
//   water.river    월드 점들을 잇는 곡선 강을 만들거나, 있는 판 물을 곡선 강으로 바꾼다 (점은 curve.point로 고친다)
//   water.height   점 (x, z)의 수면 높이: GPU 수면과 같은 파도 식을 CPU에서 (부력·배·게임 코드용)
// 물 값 하나하나는 scene.set water로 바꾼다.
#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <utility>

#include "editor_impl.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/water.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

// 사람에게 보일 미리 설정 이름 (에디터 단추, MCP 결과)
const char* preset_title(std::string_view name) {
  static constexpr std::pair<std::string_view, const char*> kTitles[] = {
      {"ocean", "바다"}, {"lake", "호수"}, {"river", "강"}, {"waterfall", "폭포"}};
  for (const auto& [n, title] : kTitles)
    if (n == name) return title;
  return "";
}

}  // namespace

void Editor::Impl::register_water_commands() {
  Editor& E = ed;

  def("water.info",
      "씬의 물 목록: id, 이름, 종류(ocean 바다, lake 호수, river 강, waterfall 폭포), 수면 높이(파도 없는 높이), "
      "크기 [폭, 길이](바다는 없음), 곡선을 따라 흐르는지, 바람이 정한 유의 파고(m)와 지금 바람. 바다는 씬에 하나만 그린다 (여럿이면 첫째)",
      R"J({"type":"object","title":"물 정보","x-readonly":true,"x-group":"water","additionalProperties":false,"properties":{},
          "x-result":{"type":"object","required":["bodies","count"],"properties":{
            "count":{"type":"integer"},"ocean":{"type":"boolean","description":"바다가 있다"},
            "wind":{"type":"object","properties":{"speed":{"type":"number"},"direction":{"type":"number"}}},
            "drawn":{"type":"object","description":"지난 프레임에 3D 뷰가 그린 값","properties":{
              "bodies":{"type":"integer"},"vertices":{"type":"integer"},"underwater":{"type":"boolean"},"ripples":{"type":"boolean","title":"물결","description":"배·사람이 만든 물결을 풀고 있다"},
              "river_lods":{"type":"array","items":{"type":"integer"},"title":"강 LOD","description":"LOD 단계(0 가까이 .. 3 멀리)마다 그린 곡선 강 토막 수"}}},
            "bodies":{"type":"array","items":{"type":"object","properties":{
              "id":{"type":"integer"},"name":{"type":"string"},"kind":{"type":"string"},"preset":{"type":"string"},
              "level":{"type":"number"},"size":{"type":"array","items":{"type":"number"}},
              "curved":{"type":"boolean","description":"곡선을 따라 흐르는 강"},
              "wave_height":{"type":"number","description":"유의 파고 (m)"},"flow_speed":{"type":"number"}}}}}}})J",
      [&E](const Json&) {
        const gfx::WeatherState& w = E.environment().weather.current;
        const uint32_t seed = E.environment_settings().seed;
        Json list = Json::array();
        bool ocean = false;
        for (const WaterBody& b : water_bodies(E.scene())) {
          const Node* n = E.scene().get(b.id);
          Json j = Json::object();
          j.set("id", double(b.id));
          j.set("name", n ? n->name : std::string());
          j.set("kind", std::string(gfx::kWaterKindNames[size_t(b.params.kind)]));
          j.set("preset", n ? n->components["water"].str("preset") : std::string());
          j.set("level", b.strip ? b.strip->rows.front().p[1] : b.world.t.y);
          j.set("curved", b.strip != nullptr);
          if (b.strip) {
            const double size[2] = {b.strip->width, b.strip->length};
            j.set("size", Json::numbers(size, size + 2));
          } else if (b.params.kind != gfx::WaterKind::Ocean) {
            const double size[2] = {xf::length(b.world.vector({1, 0, 0})), xf::length(b.world.vector({0, 0, 1}))};
            j.set("size", Json::numbers(size, size + 2));
          } else {
            ocean = true;
          }
          j.set("wave_height", gfx::water_waves(b.params, w.wind_speed, w.wind_direction, seed).significant_height);
          j.set("flow_speed", b.params.flow_speed);
          list.push(std::move(j));
        }
        Json r = Json::object();
        r.set("count", double(list.size()));
        r.set("ocean", ocean);
        Json wind = Json::object();
        wind.set("speed", w.wind_speed);
        wind.set("direction", w.wind_direction);
        r.set("wind", std::move(wind));
        r.set("bodies", std::move(list));
        const Editor::ViewStats& v = E.view();
        Json d = Json::object();
        d.set("bodies", v.water_bodies);
        d.set("vertices", double(v.water_vertices));
        d.set("river_lods", Json::numbers(v.water_lods.begin(), v.water_lods.end()));
        d.set("underwater", v.underwater);
        d.set("ripples", v.water_ripples);
        r.set("drawn", std::move(d));
        return ok(std::move(r));
      }, "prism.water");

  def("water.presets", "물 미리 설정 목록과 각 값 (water 컴포넌트 값 모양)",
      R"J({"type":"object","title":"물 미리 설정 목록","x-readonly":true,"x-group":"water","additionalProperties":false,"properties":{},
          "x-result":{"type":"object","required":["presets"],"properties":{"presets":{"type":"array","items":{"type":"object",
            "properties":{"name":{"type":"string"},"title":{"type":"string"},"value":{"type":"object"}}}}}}})J",
      [](const Json&) {
        Json list = Json::array();
        for (std::string_view n : gfx::water_preset_names()) {
          gfx::WaterParams p;
          gfx::water_preset(n, p);
          Json j = Json::object();
          j.set("name", std::string(n));
          j.set("title", preset_title(n));
          j.set("value", water_json(p, true, std::string(n)));
          list.push(std::move(j));
        }
        Json r = Json::object();
        r.set("presets", std::move(list));
        return ok(std::move(r));
      }, "prism.water");

  def("water.preset",
      "노드(ids, 없으면 고른 것)의 물을 미리 설정 값으로 바꾼다. 물이 없으면 붙인다. "
      "ocean 맑은 바다(끝없는 수면), lake 녹색 호수, river 흙탕 강(흐름 1.5 m/s), waterfall 폭포(흰 물살, 흐름 6 m/s). "
      "켜짐 여부는 그대로 둔다",
      R"J({"type":"object","title":"물 미리 설정","x-group":"water","x-context":["node"],"x-when":{"has":["water"]},"additionalProperties":false,
          "required":["name"],"properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
          "name":{"type":"string","enum":["ocean","lake","river","waterfall"],"title":"미리 설정"}},
          "x-result":{"type":"object","properties":{"ids":{"type":"array","items":{"type":"integer"}}}}})J",
      [this, &E](const Json& a) {
        gfx::WaterParams p;
        if (!gfx::water_preset(a.str("name"), p)) return err("없는 미리 설정: " + a.str("name"));
        const std::vector<NodeId> ids = ids_or_selection(a);
        if (ids.empty()) return err("바꿀 노드가 없음 (고른 것도 없음)");
        Scene& sc = E.scene();
        for (NodeId id : ids)
          if (!sc.get(id)) return err("없는 노드: " + std::to_string(id));
        Json out = Json::array();
        for (NodeId id : ids) {
          const Json& old = sc.get(id)->components["water"];
          Json value = water_json(p, old.flag("enabled", true), a.str("name"));
          if (old["width"].is_num()) value.set("width", old["width"].as_num());
          sc.set_component(id, "water", std::move(value));
          out.push(double(id));
        }
        E.set_label("물 미리 설정: " + a.str("name"));
        Json r = Json::object();
        r.set("ids", std::move(out));
        return ok(std::move(r));
      }, "prism.water");

  def("water.river",
      "곡선을 따라 흐르는 강. points(월드 좌표 [x, y, z], 둘 이상, 물은 첫 점에서 끝 점으로 흐른다)로 새 강 노드를 만들고 고른다. "
      "id를 주면 그 물 노드를 곡선 강으로 바꾼다: points가 없으면 지금 판의 폭·길이·흐름 쪽을 그대로 옮긴다. "
      "점은 curve.point로, 폭은 scene.set water width로 고친다",
      R"J({"type":"object","title":"곡선 강","x-group":"water","additionalProperties":false,
          "properties":{"id":{"type":"integer","minimum":1,"title":"바꿀 물 노드 id"},
            "points":{"type":"array","minItems":2,"maxItems":10000,"title":"점 (월드 좌표)","x-unit":"length",
              "items":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3}},
            "width":{"type":"number","minimum":0.2,"maximum":2000,"title":"폭 (m)","x-unit":"length"},
            "name":{"type":"string","minLength":1,"maxLength":120,"title":"이름 (새 강)"}},
          "x-result":{"type":"object","properties":{"id":{"type":"integer"},"width":{"type":"number"},
            "length":{"type":"number","description":"가운데 선 길이 (m)"},"points":{"type":"integer","description":"점 수"}}}})J",
      [&E](const Json& a) {
        Scene& sc = E.scene();
        NodeId id = NodeId(a.num("id", 0));
        std::vector<DVec3> pts;
        for (const Json& q : a["points"].is_arr() ? a["points"].arr() : Json::Array{})
          pts.push_back({q[0].as_num(), q[1].as_num(), q[2].as_num()});
        double width = a.num("width", 8);
        gfx::WaterParams river;
        gfx::water_preset("river", river);
        Json water;
        if (id) {
          const Node* n = sc.get(id);
          if (!n) return err("없는 노드: " + std::to_string(id));
          water = n->components["water"];
          if (!water.is_obj()) return err("물 노드가 아님: " + n->name);
          const std::string kind = water.str("kind", "lake");
          const xf::Affine world = node_world(sc, id);
          if (!a["width"].is_num())
            width = n->components["curve"].is_obj() ? water.num("width", 8) : kind == "ocean" ? 8 : xf::length(world.vector({1, 0, 0}));
          if (pts.empty()) {
            if (n->components["curve"].is_obj()) return err("이미 곡선 강임. 점은 curve.point로 고친다");
            if (kind == "ocean") return err("바다는 판이 없어 points가 필요하다");
            for (double z : {0.5, 0.0, -0.5}) pts.push_back(world.point({0, 0, z}));  // 판은 로컬 -Z로 흐른다
          }
          if (kind != "river" && kind != "waterfall") water = water_json(river, water.flag("enabled", true), "river");
        } else {
          if (pts.empty()) return err("points나 id가 필요하다");
          water = water_json(river, true, "river");
        }
        width = std::clamp(width, 0.2, 2000.0);
        std::vector<std::array<double, 3>> line;
        for (const DVec3& p : pts) line.push_back({p.x, p.y, p.z});
        if (!gfx::water_strip(line, width, false)) return err("서로 다른 점이 둘 이상 필요하다");
        water.set("width", width);
        if (!id) {
          Json comps = Json::object();
          Json t = schema_defaults(E.component_types_.at("transform").schema);
          t.set("position", Json::numbers(line[0].begin(), line[0].end()));
          comps.set("transform", std::move(t));
          id = sc.create(a.str("name", "강"), 0, std::move(comps));
          if (!id) return err("노드를 만들지 못함");
          E.set_selection({id});
        } else {
          // 판 크기로 쓰던 배율을 1로 (곡선 점이 늘어나지 않게)
          Json t = sc.get(id)->components["transform"];
          static constexpr double kOne[3] = {1, 1, 1};
          if (t.is_obj()) {
            t.set("scale", Json::numbers(std::begin(kOne), std::end(kOne)));
            sc.set_component(id, "transform", std::move(t));
          }
        }
        const xf::Affine inv = xf::inverse(node_world(sc, id));
        Json local = Json::array();
        for (const DVec3& p : pts) {
          const DVec3 q = inv.point(p);
          const double v[3] = {q.x, q.y, q.z};
          local.push(Json::numbers(v, v + 3));
        }
        Json curve = schema_defaults(E.component_types_.at("curve").schema);
        curve.set("points", std::move(local));
        sc.set_component(id, "curve", std::move(curve));
        sc.set_component(id, "water", std::move(water));
        E.set_label("곡선 강: " + sc.get(id)->name);
        const auto strip = water_node_strip(*sc.get(id), node_world(sc, id));
        Json r = Json::object();
        r.set("id", double(id));
        r.set("width", width);
        r.set("length", strip ? strip->length : 0.0);
        r.set("points", double(pts.size()));
        return ok(std::move(r));
      }, "prism.water");

  def("water.splash",
      "점 (x, z)(에디터 좌표, m)의 수면을 눌렀다 놓아 물결 고리와 물에 빠지는 소리를 일으킨다 (돌·물고기·총알이 물에 떨어진 자리). "
      "노드가 지나며 저절로 물결을 남기려면 wake 컴포넌트를 붙인다. 씬에 남지 않는다. 물이 없으면 실패한다",
      R"J({"type":"object","title":"물결 일으키기","x-group":"water","x-history":false,"additionalProperties":false,
          "required":["x","z"],"properties":{"x":{"type":"number","title":"x (m)"},"z":{"type":"number","title":"z (m)"},
          "radius":{"type":"number","minimum":0.05,"maximum":20,"default":0.6,"title":"반지름 (m)","x-unit":"length"},
          "height":{"type":"number","minimum":0.01,"maximum":2,"default":0.4,"title":"누르는 깊이 (m)","x-unit":"length"}},
          "x-result":{"type":"object","properties":{"id":{"type":"integer","description":"그 자리의 물 노드"},
            "position":{"type":"array","items":{"type":"number"},"description":"물결이 인 자리"}}}})J",
      [&E](const Json& a) {
        const gfx::WeatherState& w = E.environment().weather.current;
        const double x = a.num("x", 0), z = a.num("z", 0), t = E.environment().seconds;
        const auto hit = water_at(water_bodies(E.scene()), x, z, t, w.wind_speed, w.wind_direction, E.environment_settings().seed, E.ocean_fft());
        if (!hit) return err("그 자리에 물이 없음");
        E.fx.ripples.splash({x, hit->height, z}, a.num("radius", 0.6), a.num("height", 0.4), t);
        E.splash_sound({x, hit->height, z}, a.num("radius", 0.6), 10 * a.num("height", 0.4));
        const double p[3] = {x, hit->height, z};
        Json r = Json::object();
        r.set("id", double(hit->id));
        r.set("position", Json::numbers(p, p + 3));
        return ok(std::move(r));
      }, "prism.water");

  def("water.height",
      "점 (x, z)(에디터 좌표, m)의 수면 높이. 3D 뷰가 그리는 수면과 같은 파도 식(바람·시각)을 CPU에서 푼다. "
      "time을 주지 않으면 지금 장면 시각. 물이 덮지 않으면 found가 거짓",
      R"J({"type":"object","title":"수면 높이","x-readonly":true,"x-group":"water","additionalProperties":false,
          "required":["x","z"],"properties":{"x":{"type":"number","title":"x (m)"},"z":{"type":"number","title":"z (m)"},
          "time":{"type":"number","minimum":0,"title":"장면 시각 (초, 없으면 지금)"}},
          "x-result":{"type":"object","required":["found"],"properties":{"found":{"type":"boolean"},
            "id":{"type":"integer","description":"덮는 물 노드"},"height":{"type":"number","description":"수면 높이 (m)"},
            "level":{"type":"number","description":"파도 없는 수면 높이 (m)"},"time":{"type":"number"}}}})J",
      [&E](const Json& a) {
        const gfx::WeatherState& w = E.environment().weather.current;
        const double t = a.num("time", E.environment().seconds);
        const auto hit = water_at(water_bodies(E.scene()), a.num("x", 0), a.num("z", 0), t, w.wind_speed, w.wind_direction,
                                  E.environment_settings().seed, E.ocean_fft());
        Json r = Json::object();
        r.set("found", bool(hit));
        r.set("time", t);
        if (hit) {
          r.set("id", double(hit->id));
          r.set("height", hit->height);
          r.set("level", hit->level);
        }
        return ok(std::move(r));
      }, "prism.water");
}

}  // namespace prism::editor
