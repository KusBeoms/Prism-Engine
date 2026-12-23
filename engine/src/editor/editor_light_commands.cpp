// 광원 명령 (C3a 177~185):
// light.list   씬의 광원 모두 (종류·색·세기·거리·각·그림자)와 도시 가로등 수·켜짐
// light.unit   세기 단위를 바꾼다 (lm·cd·lux). 기본은 밝기를 그대로 두고 숫자를 바꾼다
// light.aim    광원이 한 점이나 한 방향을 비추도록 돌린다
// 값 바꾸기는 scene.set(component "light"), 가로등은 render.settings(street_lights·street_light_lm·street_light_kelvin)
#include <cmath>

#include "editor_impl.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/lights.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

Json vec_json(DVec3 v) {
  const double a[3] = {v.x, v.y, v.z};
  return Json::numbers(std::begin(a), std::end(a));
}

DVec3 vec_of(const Json& j) { return {j[0].as_num(), j[1].as_num(), j[2].as_num()}; }

}  // namespace

void Editor::Impl::register_light_commands() {
  Editor& E = ed;

  def("light.list", "씬의 광원 모두: 종류, 색(색온도를 곱한 실제 색), 세기와 단위, 닿는 거리, 스포트 각, 그림자, 월드 자리와 비추는 쪽. "
      "도시 가로등 수와 켜짐·밝기도 준다",
      R"J({"type":"object","title":"광원 목록","x-readonly":true,"x-group":"light","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        const Scene& sc = E.scene();
        Json list = Json::array();
        for (auto& [id, node] : sc.nodes()) {
          if (!node.components["light"].is_obj()) continue;
          const LightSettings s = light_settings(node.components["light"]);
          const xf::Affine w = node_world(sc, id);
          Json j = Json::object();
          j.set("id", double(id));
          j.set("name", node.name);
          j.set("type", std::string(gfx::kLightTypeNames[size_t(s.type)]));
          j.set("enabled", s.enabled);
          j.set("color", vec_json(light_color(s)));
          j.set("intensity", s.intensity);
          j.set("unit", std::string(gfx::kLightUnitNames[size_t(s.unit)]));
          j.set("candela", gfx::to_candela(s.type, s.intensity, s.unit));
          j.set("range", s.range);
          j.set("cone_deg", s.cone_deg);
          j.set("inner_deg", std::min(s.inner_deg, s.cone_deg));
          j.set("cast_shadow", s.cast_shadow);
          j.set("position", vec_json(w.t));
          j.set("direction", vec_json(xf::normalize(w.vector({0, -1, 0}))));
          list.push(std::move(j));
        }
        const gfx::RenderSettings rs = E.render_settings();
        Json street = Json::object();
        street.set("lamps", double(street_lamps(E.city_model()).size()));
        street.set("on", rs.street_lights);
        street.set("lumens", rs.street_light_lm);
        street.set("kelvin", rs.street_light_kelvin);
        Json r = Json::object();
        r.set("lights", std::move(list));
        r.set("street", std::move(street));
        r.set("max_per_frame", double(gfx::kMaxFrameLights));
        return ok(std::move(r));
      });

  def("light.unit", "광원 세기 단위를 바꾼다: lm(루멘), cd(칸델라), lux(럭스). keep이 참이면(기본) 밝기는 그대로 두고 숫자만 바꾼다",
      R"J({"type":"object","title":"광원 단위 바꾸기","x-context":["node"],"x-when":{"has":["light"]},"x-group":"light","additionalProperties":false,"required":["unit"],
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "unit":{"type":"string","enum":["lm","cd","lux"],"title":"단위"},
                        "keep":{"type":"boolean","default":true,"title":"밝기 그대로"}}})J",
      [this, &E](const Json& a) {
        Scene& sc = E.scene();
        std::vector<NodeId> ids;
        for (NodeId id : ids_or_selection(a))
          if (sc.get(id)->components["light"].is_obj()) ids.push_back(id);
        if (ids.empty()) return err("바꿀 광원이 없음 (고른 것에 광원이 없음)");
        const gfx::LightUnit unit = gfx::light_unit(a.str("unit"));
        const bool keep = a.flag("keep", true);
        Json changed = Json::array();
        for (NodeId id : ids) {
          Json l = sc.get(id)->components["light"];
          const LightSettings s = light_settings(l);
          double v = s.intensity;
          if (keep) v = gfx::from_candela(s.type, gfx::to_candela(s.type, s.intensity, s.unit), unit);
          v = std::round(std::min(v, 1e6) * 1e6) / 1e6;  // 왔다 갔다 해도 처음 숫자로 돌아오게 잘게
          l.set("unit", std::string(gfx::kLightUnitNames[size_t(unit)]));
          l.set("intensity", v);
          sc.set_component(id, "light", std::move(l));
          Json c = Json::object();
          c.set("id", double(id));
          c.set("intensity", v);
          changed.push(std::move(c));
        }
        E.set_label("광원 단위 " + a.str("unit"));
        Json r = Json::object();
        r.set("lights", std::move(changed));
        return ok(std::move(r));
      });

  def("light.aim", "광원이 target(월드 점) 쪽이나 direction 쪽을 비추게 돌린다 (노드의 -Y를 그쪽으로)",
      R"J({"type":"object","title":"광원 비추기","x-context":["node"],"x-when":{"has":["light"]},"x-group":"light","additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "target":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"비출 점","x-unit":"length"},
                        "direction":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"비출 쪽"}}})J",
      [this, &E](const Json& a) {
        Scene& sc = E.scene();
        const auto ids = ids_or_selection(a);
        if (ids.empty()) return err("돌릴 노드가 없음 (고른 것도 없음)");
        if (!a["target"].is_arr() && !a["direction"].is_arr()) return err("target이나 direction이 있어야 함");
        for (NodeId id : ids) {
          const DVec3 dir = a["direction"].is_arr() ? vec_of(a["direction"]) : vec_of(a["target"]) - node_world(sc, id).t;
          if (xf::length(dir) < 1e-9) return err("비출 쪽이 0 (광원과 target이 같은 자리)");
        }
        for (NodeId id : ids) {
          const DVec3 dir = a["direction"].is_arr() ? vec_of(a["direction"]) : vec_of(a["target"]) - node_world(sc, id).t;
          xf::Trs t = node_trs(*sc.get(id));
          t.rotation = light_aim_rotation(sc, id, dir);
          Json tr = sc.get(id)->components["transform"].is_obj() ? sc.get(id)->components["transform"] : Json::object();
          set_trs(tr, t);
          sc.set_component(id, "transform", std::move(tr));
        }
        E.set_label(ids.size() == 1 ? sc.get(ids[0])->name + " 비추기" : "광원 " + std::to_string(ids.size()) + "개 비추기");
        Json r = Json::object();
        Json out = Json::array();
        for (NodeId id : ids) out.push(double(id));
        r.set("ids", std::move(out));
        return ok(std::move(r));
      });
}

}  // namespace prism::editor
