// 물 명령 (자연현상 7단계): 사람(에디터 물 묶음·인스펙터)과 AI(MCP)가 같은 명령을 부른다.
//   water.info     씬의 물(바다·호수·강·폭포)과 값, 바람이 정한 유의 파고
//   water.presets  미리 설정 목록과 값 (ocean, lake, river, waterfall)
//   water.preset   고른(또는 준) 노드의 water 컴포넌트를 미리 설정 값으로 (없으면 붙인다, 되돌리기 됨)
//   water.height   점 (x, z)의 수면 높이: GPU 수면과 같은 파도 식을 CPU에서 (부력·배·게임 코드용)
// 물 값 하나하나는 scene.set water로 바꾼다.
#include <cmath>
#include <string>
#include <string_view>
#include <utility>

#include "editor_impl.hpp"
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
      "판 크기(바다는 없음), 바람이 정한 유의 파고(m)와 지금 바람. 바다는 씬에 하나만 그린다 (여럿이면 첫째)",
      R"J({"type":"object","title":"물 정보","x-readonly":true,"x-group":"water","additionalProperties":false,"properties":{},
          "x-result":{"type":"object","required":["bodies","count"],"properties":{
            "count":{"type":"integer"},"ocean":{"type":"boolean","description":"바다가 있다"},
            "wind":{"type":"object","properties":{"speed":{"type":"number"},"direction":{"type":"number"}}},
            "drawn":{"type":"object","description":"지난 프레임에 3D 뷰가 그린 값","properties":{
              "bodies":{"type":"integer"},"vertices":{"type":"integer"},"underwater":{"type":"boolean"}}},
            "bodies":{"type":"array","items":{"type":"object","properties":{
              "id":{"type":"integer"},"name":{"type":"string"},"kind":{"type":"string"},"preset":{"type":"string"},
              "level":{"type":"number"},"size":{"type":"array","items":{"type":"number"}},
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
          j.set("level", b.world.t.y);
          if (b.params.kind != gfx::WaterKind::Ocean) {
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
        d.set("underwater", v.underwater);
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
      R"J({"type":"object","title":"물 미리 설정","x-group":"water","x-context":["node"],"additionalProperties":false,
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
          const bool on = sc.get(id)->components["water"].flag("enabled", true);
          sc.set_component(id, "water", water_json(p, on, a.str("name")));
          out.push(double(id));
        }
        E.set_label("물 미리 설정: " + a.str("name"));
        Json r = Json::object();
        r.set("ids", std::move(out));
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
                                  E.environment_settings().seed);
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
