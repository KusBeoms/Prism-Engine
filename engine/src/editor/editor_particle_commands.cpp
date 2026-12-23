// 입자 명령 (자연현상 2단계): 사람(에디터 효과 창·인스펙터)과 AI(MCP)가 같은 명령을 부른다.
//   particles.info     씬의 방출기와 값, 풀 크기·GPU 메모리 어림
//   particles.presets  미리 설정 목록과 값 (연기, 불, 불꽃, 먼지, 김, 분수, 낙엽, 불티)
//   particles.preset   고른(또는 준) 노드의 particle_emitter를 미리 설정 값으로 (없으면 붙인다, 되돌리기 됨)
//   particles.burst    한꺼번에 더 내기 (다음 프레임, 기록 안 함)
//   particles.restart  산 입자를 지우고 처음부터 (기록 안 함)
// 방출기 값 하나하나는 scene.set particle_emitter로 바꾼다. 입자는 GPU에만 있어서 CPU는 자리를 모른다.
#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

#include "editor_impl.hpp"
#include "prism/editor/particles.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

Json ids_array(const std::vector<NodeId>& ids) {
  Json a = Json::array();
  for (NodeId id : ids) a.push(double(id));
  return a;
}

// 사람에게 보일 미리 설정 이름 (에디터 단추, MCP 결과)
const char* preset_title(std::string_view name) {
  static constexpr std::pair<std::string_view, const char*> kTitles[] = {
      {"smoke", "연기"}, {"fire", "불"},       {"sparks", "불꽃"}, {"dust", "먼지"},
      {"steam", "김"},   {"fountain", "분수"}, {"leaves", "낙엽"}, {"embers", "불티"}};
  for (const auto& [n, title] : kTitles)
    if (n == name) return title;
  return "";
}

constexpr const char* kPresetEnum =
    R"("enum":["smoke","fire","sparks","dust","steam","fountain","leaves","embers"])";

}  // namespace

void Editor::Impl::register_particle_commands() {
  Editor& E = ed;

  def("particles.info",
      "씬의 입자 방출기 목록: id, 이름, 미리 설정, 내는 중인지, 1초 수, 수명, 최대 수, 산 입자 어림(1초 수 × 수명, 최대 수까지), "
      "GPU 버퍼 크기(최대 수 × 48바이트)와 합계",
      R"J({"type":"object","title":"입자 정보","x-readonly":true,"x-group":"particles","additionalProperties":false,"properties":{},
          "x-result":{"type":"object","required":["emitters","count","particles_estimate","gpu_bytes"],"properties":{
            "count":{"type":"integer"},"particles_estimate":{"type":"integer","description":"산 입자 어림 합"},
            "gpu_bytes":{"type":"integer","description":"입자 버퍼 합 (바이트)"},
            "drawn":{"type":"object","description":"지난 프레임에 3D 뷰가 그린 값 (그리기가 없으면 0)","properties":{
              "emitters":{"type":"integer"},"capacity":{"type":"integer"},"bytes":{"type":"integer"},"spawned":{"type":"integer"},
              "colliding":{"type":"integer","title":"장면에 부딪히는 방출기 수"},
              "smoke_shadows":{"type":"integer","title":"그림자를 드리운 연기 방출기 수"}}},
            "emitters":{"type":"array","items":{"type":"object","properties":{
              "id":{"type":"integer"},"name":{"type":"string"},"preset":{"type":"string"},"emitting":{"type":"boolean"},
              "rate":{"type":"number"},"lifetime":{"type":"number"},"max_particles":{"type":"integer"},
              "estimate":{"type":"integer"},"blend":{"type":"string"},"position":{"type":"array","items":{"type":"number"}}}}}}}})J",
      [&E](const Json&) {
        Json list = Json::array();
        double total = 0, bytes = 0;
        for (const ParticleEmitter& e : particle_emitters(E.scene())) {
          const Node* n = E.scene().get(e.id);
          const gfx::ParticleParams& p = e.params;
          const double est = e.emitting ? std::min(double(p.max_particles), std::floor(p.rate * p.lifetime)) : 0.0;
          Json j = Json::object();
          j.set("id", double(e.id));
          j.set("name", n ? n->name : std::string());
          j.set("preset", n ? n->components["particle_emitter"].str("preset") : std::string());
          j.set("emitting", e.emitting);
          j.set("rate", p.rate);
          j.set("lifetime", p.lifetime);
          j.set("max_particles", p.max_particles);
          j.set("estimate", est);
          j.set("blend", std::string(gfx::kParticleBlendNames[size_t(p.blend)]));
          {
            const double pos[3] = {e.world.t.x, e.world.t.y, e.world.t.z};
            j.set("position", Json::numbers(pos, pos + 3));
          }
          list.push(std::move(j));
          total += est;
          bytes += double(p.max_particles) * sizeof(gfx::GpuParticle);
        }
        Json r = Json::object();
        r.set("count", double(list.size()));
        r.set("particles_estimate", total);
        r.set("gpu_bytes", bytes);
        r.set("emitters", std::move(list));
        const Editor::ViewStats& v = E.view();
        Json d = Json::object();
        d.set("emitters", v.particle_emitters);
        d.set("capacity", double(v.particle_capacity));
        d.set("bytes", double(v.particle_bytes));
        d.set("spawned", double(v.particle_spawned));
        d.set("colliding", v.particle_colliding);
        d.set("smoke_shadows", v.smoke_shadows);
        r.set("drawn", std::move(d));
        return ok(std::move(r));
      }, "prism.particles");

  def("particles.presets", "입자 미리 설정 목록과 각 값 (particle_emitter 컴포넌트 값 모양)",
      R"J({"type":"object","title":"입자 미리 설정 목록","x-readonly":true,"x-group":"particles","additionalProperties":false,"properties":{},
          "x-result":{"type":"object","required":["presets"],"properties":{"presets":{"type":"array","items":{"type":"object",
            "properties":{"name":{"type":"string"},"title":{"type":"string"},"value":{"type":"object"}}}}}}})J",
      [](const Json&) {
        Json list = Json::array();
        for (std::string_view n : gfx::particle_preset_names()) {
          gfx::ParticleParams p;
          gfx::particle_preset(n, p);
          Json j = Json::object();
          j.set("name", std::string(n));
          j.set("title", preset_title(n));
          j.set("value", particle_json(p, true, std::string(n)));
          list.push(std::move(j));
        }
        Json r = Json::object();
        r.set("presets", std::move(list));
        return ok(std::move(r));
      }, "prism.particles");

  def("particles.preset",
      "노드(ids, 없으면 고른 것)의 입자 방출기를 미리 설정 값으로 바꾼다. 방출기가 없으면 붙인다. "
      "smoke 연기, fire 불, sparks 불꽃(땅에 튐), dust 먼지(상자), steam 김, fountain 분수, leaves 낙엽, embers 불티. "
      "켜짐 여부는 그대로 둔다",
      (std::string(R"J({"type":"object","title":"입자 미리 설정","x-group":"particles","x-context":["node"],"x-when":{"has":["particle_emitter"]},"additionalProperties":false,
          "required":["name"],"properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
          "name":{"type":"string",)J") + kPresetEnum + R"J(,"title":"미리 설정"}},
          "x-result":{"type":"object","properties":{"ids":{"type":"array","items":{"type":"integer"}}}}})J")
          .c_str(),
      [this, &E](const Json& a) {
        gfx::ParticleParams p;
        if (!gfx::particle_preset(a.str("name"), p)) return err("없는 미리 설정: " + a.str("name"));
        const std::vector<NodeId> ids = ids_or_selection(a);
        if (ids.empty()) return err("바꿀 노드가 없음 (고른 것도 없음)");
        Scene& sc = E.scene();
        for (NodeId id : ids) {
          const Node* n = sc.get(id);
          if (!n) return err("없는 노드: " + std::to_string(id));
          const bool on = n->components["particle_emitter"].flag("enabled", true);
          sc.set_component(id, "particle_emitter", particle_json(p, on, a.str("name")));
        }
        E.set_label("입자 미리 설정: " + a.str("name"));
        Json r = Json::object();
        r.set("ids", ids_array(ids));
        return ok(std::move(r));
      }, "prism.particles");

  def("particles.burst", "방출기(ids, 없으면 고른 것)에서 다음 프레임에 입자를 한꺼번에 더 낸다 (최대 수까지). 되돌리기 기록에 남지 않는다",
      R"J({"type":"object","title":"입자 한꺼번에 내기","x-group":"particles","x-history":false,"x-context":["node"],"x-when":{"has":["particle_emitter"]},
          "additionalProperties":false,"properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
          "count":{"type":"integer","minimum":1,"maximum":65536,"default":100,"title":"수"}},
          "x-result":{"type":"object","properties":{"ids":{"type":"array","items":{"type":"integer"}}}}})J",
      [this, &E](const Json& a) {
        std::vector<NodeId> ids;
        for (NodeId id : ids_or_selection(a))
          if (const Node* n = E.scene().get(id); n && n->components["particle_emitter"].is_obj()) ids.push_back(id);
        if (ids.empty()) return err("입자 방출기가 없음");
        const uint32_t count = uint32_t(std::clamp(a.num("count", 100), 1.0, double(gfx::kMaxParticlesPerEmitter)));
        for (NodeId id : ids) {
          uint32_t& b = E.particle_runtime[id].burst;
          b = std::min<uint32_t>(uint32_t(gfx::kMaxParticlesPerEmitter), b + count);
        }
        Json r = Json::object();
        r.set("ids", ids_array(ids));
        return ok(std::move(r));
      }, "prism.particles");

  def("particles.restart", "방출기(ids, 없으면 씬의 모두)의 산 입자를 지우고 처음부터 낸다. 되돌리기 기록에 남지 않는다",
      R"J({"type":"object","title":"입자 처음부터","x-group":"particles","x-history":false,"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}}},
          "x-result":{"type":"object","properties":{"ids":{"type":"array","items":{"type":"integer"}}}}})J",
      [&E](const Json& a) {
        std::vector<NodeId> ids;
        if (const Json& want = a["ids"]; want.is_arr()) {
          for (const Json& v : want.arr())
            if (v.is_num()) ids.push_back(NodeId(v.as_num()));
        } else {
          for (const ParticleEmitter& e : particle_emitters(E.scene())) ids.push_back(e.id);
        }
        for (NodeId id : ids) ++E.particle_runtime[id].restart;
        Json r = Json::object();
        r.set("ids", ids_array(ids));
        return ok(std::move(r));
      }, "prism.particles");
}

}  // namespace prism::editor
