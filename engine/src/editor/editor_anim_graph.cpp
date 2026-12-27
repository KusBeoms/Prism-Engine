// 상태 기계(animgraph)와 실행 중 IK 설정(animik) 컴포넌트, 그리고 anim.graph.* 명령.
#include <algorithm>
#include <string>

#include "editor_impl.hpp"
#include "prism/editor/anim_graph.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }
constexpr const char* kPlugin = "prism.anim";

const char* graph_schema() {
  return R"J({"type":"object","additionalProperties":false,"title":"상태 기계","required":["layers"],"properties":{
    "params":{"type":"array","maxItems":64,"title":"값","items":{"type":"object","additionalProperties":false,"required":["name"],"properties":{
      "name":{"type":"string","minLength":1,"maxLength":40,"title":"이름"},
      "type":{"type":"string","enum":["number","flag","trigger"],"default":"number","title":"종류 (숫자, 켜기, 방아쇠)"},
      "value":{"type":["number","boolean"],"title":"처음 값"}}}},
    "layers":{"type":"array","minItems":1,"maxItems":4,"title":"층 (0번이 온몸, 그 위는 덮는 동작)","items":{"type":"object","additionalProperties":false,"required":["states"],"properties":{
      "name":{"type":"string","maxLength":40,"title":"이름"},
      "mask":{"type":"string","maxLength":200,"title":"이 관절 아래만 움직인다 (위층)"},
      "start":{"type":"string","maxLength":40,"title":"시작 상태 (없으면 첫 상태)"},
      "states":{"type":"array","minItems":1,"maxItems":64,"title":"상태","items":{"type":"object","additionalProperties":false,"required":["name"],"properties":{
        "name":{"type":"string","minLength":1,"maxLength":40,"title":"이름"},
        "clip":{"type":"string","maxLength":80,"title":"클립 (위층에서 비우면 아래층이 보인다)"},
        "blend":{"type":"array","maxItems":8,"title":"값으로 섞을 클립 줄","items":{"type":"object","additionalProperties":false,"required":["at","clip"],"properties":{
          "at":{"type":"number","title":"값"},"clip":{"type":"string","maxLength":80,"title":"클립"}}}},
        "by":{"type":"string","maxLength":40,"title":"줄의 자리를 정하는 값"},
        "speed":{"type":"number","minimum":-100,"maximum":100,"default":1,"title":"빠르기"},
        "speed_by":{"type":"string","maxLength":40,"title":"빠르기에 곱할 값"},
        "loop":{"type":"boolean","default":true,"title":"되풀이"},
        "x":{"type":"number","title":"그림에서 가로 자리"},"y":{"type":"number","title":"그림에서 세로 자리"}}}},
      "transitions":{"type":"array","maxItems":256,"title":"전환 (앞에 있는 것이 먼저)","items":{"type":"object","additionalProperties":false,"required":["to"],"properties":{
        "from":{"type":"string","maxLength":40,"default":"*","title":"떠나는 상태 (*이면 어디서나)"},
        "to":{"type":"string","maxLength":40,"title":"가는 상태"},
        "when":{"type":"array","maxItems":8,"title":"조건 (모두 맞아야 한다)","items":{"type":"object","additionalProperties":false,"required":["param"],"properties":{
          "param":{"type":"string","maxLength":40,"title":"값"},
          "op":{"type":"string","enum":[">","<",">=","<=","==","!="],"default":">","title":"견주기 (숫자)"},
          "value":{"type":"number","default":0,"title":"견줄 수"},
          "is":{"type":"boolean","default":true,"title":"켜져 있는가 (켜기)"}}}},
        "exit":{"type":"number","minimum":0,"maximum":1,"title":"클립의 이만큼이 지난 뒤에 (1이면 끝난 뒤)"},
        "fade":{"type":"number","minimum":0,"maximum":10,"default":0.2,"title":"스며드는 시간 (초)"}}}}}}}}})J";
}

const char* ik_schema() {
  return R"J({"type":"object","additionalProperties":false,"properties":{
    "feet":{"type":"array","maxItems":8,"items":{"type":"string","maxLength":200},"title":"땅에 맞출 발목 관절 (비우면 안 한다)"},
    "hips":{"type":"string","maxLength":200,"title":"골반 관절 (한 발이 낮으면 함께 내려간다)"},
    "lift":{"type":"number","minimum":0,"maximum":5,"default":0.4,"title":"발이 오르내리는 가장 큰 높이 (m)","x-unit":"length"},
    "align":{"type":"boolean","default":true,"title":"발바닥을 땅의 기울기에 맞추기"},
    "head":{"type":"string","maxLength":200,"title":"목표를 보는 머리 관절"},
    "look_limit":{"type":"number","minimum":0,"maximum":180,"default":70,"title":"고개를 돌리는 가장 큰 각 (도)"},
    "forward":{"type":"string","enum":["-z","+z"],"default":"-z","title":"몸의 앞쪽 (캐릭터는 -Z, 그대로 놓은 glTF 모델은 +Z)"},
    "enabled":{"type":"boolean","default":true,"title":"켜기"}}})J";
}

}  // namespace

void Editor::Impl::register_anim_graph_commands() {
  Editor& E = ed;
  ed.add_component_type({"animgraph", "애니메이션 상태 기계",
                         "애니메이터 노드에 붙인다. 상태마다 클립이 있고 값과 조건으로 상태를 옮긴다. 게임이 시작되면 저절로 돌고 스크립트는 "
                         "node.animator.set('speed', 3)처럼 값만 넣는다. 고치는 길은 상태 기계 창과 anim.graph.set이다",
                         Json::parse(graph_schema()), "prism.editor"});
  ed.add_component_type({"animik", "실행 중 IK",
                         "애니메이터 노드에 붙인다. 게임 중에 발을 땅의 높이와 기울기에 맞추고, 스크립트의 node.animator.look(목표)로 고개를 돌린다. "
                         "발과 손은 부모와 그 부모까지 두 뼈를 굽힌다",
                         Json::parse(ik_schema()), "prism.editor"});

  auto target = [&E](const Json& a, std::string* why) -> NodeId {
    const Scene& sc = E.scene();
    if (a.has("id")) {
      const NodeId id = NodeId(a.num("id", 0));
      if (!sc.has(id)) {
        *why = "없는 노드: " + std::to_string(id);
        return 0;
      }
      const NodeId r = anim::animator_of(sc, id);
      if (!r) *why = "애니메이터가 없음 (anim.setup으로 만든다)";
      return r;
    }
    for (NodeId s : E.selection())
      if (const NodeId r = anim::animator_of(sc, s)) return r;
    *why = "애니메이터를 찾지 못함 (id를 주거나 애니메이터 아래 노드를 고른다)";
    return 0;
  };
  const std::string id_prop = R"J("id":{"type":"integer","minimum":1,"title":"애니메이터 노드 (없으면 고른 노드의 애니메이터)"})J";

  def("anim.graph.set",
      "애니메이터의 상태 기계를 통째로 바꾼다 (없으면 만든다). 먼저 anim.graph.info로 읽어 고친 것을 넣는다. 클립·값·상태 이름이 맞는지 검사하고, "
      "틀리면 아무것도 바꾸지 않는다. graph 없이 copy에 다른 애니메이터 노드를 주면 그 상태 기계를 복사한다. 둘 다 없으면 지금 클립으로 처음 것을 만든다",
      (R"J({"type":"object","title":"상태 기계 바꾸기","x-group":"anim","x-panel":"상태 기계","additionalProperties":false,"properties":{)J" + id_prop + R"J(,
          "graph":)J" + graph_schema() + R"J(,"copy":{"type":"integer","minimum":1,"title":"복사해 올 애니메이터 노드"},
          "remove":{"type":"boolean","default":false,"title":"상태 기계를 뗀다"}}})J").c_str(),
      [&E, target](const Json& a) -> Out {
        std::string why;
        const NodeId root = target(a, &why);
        if (!root) return err(why);
        Scene& sc = E.scene();
        const std::string name = sc.get(root)->name;
        if (a.flag("remove", false)) {
          if (!sc.get(root)->components["animgraph"].is_obj()) return err("상태 기계가 없음");
          sc.set_component(root, "animgraph", nullptr);
          E.set_label("상태 기계 뗌: " + name);
          return ok();
        }
        const anim::Animator an = anim::parse(sc.get(root)->components["animator"]);
        Json g = a["graph"];
        if (!g.is_obj() && a.has("copy")) {
          const NodeId from = NodeId(a.num("copy", 0));
          if (!sc.has(from) || !sc.get(from)->components["animgraph"].is_obj()) return err("복사할 상태 기계가 없음: " + std::to_string(from));
          g = sc.get(from)->components["animgraph"];
        }
        if (!g.is_obj()) {
          if (an.clips.empty()) return err("클립이 없음");
          if (sc.get(root)->components["animgraph"].is_obj()) return err("이미 상태 기계가 있음 (graph를 준다)");
          const std::string clip = an.autoplay.empty() ? an.clips.front().name : an.autoplay;
          Json s = Json::object(), l = Json::object(), states = Json::array(), layers = Json::array();
          s.set("name", clip.size() > 40 ? "처음" : clip);
          s.set("clip", clip);
          states.push(std::move(s));
          l.set("name", "온몸");
          l.set("states", std::move(states));
          l.set("transitions", Json::array());
          layers.push(std::move(l));
          g = Json::object();
          g.set("params", Json::array());
          g.set("layers", std::move(layers));
        }
        if (!compile_graph(g, GameAnimator(compile_anim(an)), &why)) return err(why);
        sc.set_component(root, "animgraph", g);
        E.set_label("상태 기계 고침: " + name);
        Json r = Json::object();
        r.set("id", double(root));
        return ok(std::move(r));
      },
      kPlugin);

  def("anim.graph.info",
      "상태 기계를 읽는다: 원본(graph), 쓸 수 없으면 까닭(error), 고를 수 있는 클립. 게임이 도는 중이면 층마다 지금 상태(now)와 값(live)도 준다",
      (R"J({"type":"object","title":"상태 기계 보기","x-group":"anim","x-readonly":true,"additionalProperties":false,"properties":{)J" + id_prop + "}}").c_str(),
      [&E, target](const Json& a) -> Out {
        std::string why;
        const NodeId root = target(a, &why);
        if (!root) return err(why);
        const Scene& sc = E.scene();
        const Json& g = sc.get(root)->components["animgraph"];
        const GameAnimator player(compile_anim(anim::parse(sc.get(root)->components["animator"])));
        Json r = Json::object(), clips = Json::array(), joints = Json::array();
        r.set("id", double(root));
        for (const AnimSet::Clip& c : player.set().clips) clips.push(c.name);
        for (const std::string& p : player.set().paths)
          if (!p.empty() && p.find('\x01') == std::string::npos) joints.push(p);  // 표정 채널은 관절이 아니다
        r.set("clips", std::move(clips));
        r.set("joints", std::move(joints));
        r.set("graph", g);
        why.clear();
        if (g.is_obj()) compile_graph(g, player, &why);
        r.set("error", why);
        Json now = Json::array(), live = Json::object();
        if (E.play_info_.active && E.play_info_.mode == "game" && E.play_data_)
          if (auto it = E.play_data_->anims.find(root); it != E.play_data_->anims.end() && it->second->graph) {
            const GraphRun& run = *it->second->graph;
            for (size_t i = 0; i < run.graph().layers.size(); ++i) {
              const int s = run.state(int(i));
              now.push(s < 0 ? std::string() : run.graph().layers[i].states[size_t(s)].name);
            }
            for (size_t i = 0; i < run.graph().params.size(); ++i) live.set(run.graph().params[i].name, run.get(int(i)));
          }
        r.set("now", std::move(now));
        r.set("live", std::move(live));
        return ok(std::move(r));
      },
      kPlugin);

  def("anim.graph.drive",
      "게임이 도는 중에 상태 기계의 값 하나를 넣어 본다 (켜기와 방아쇠는 0이나 1). 스크립트 없이 전환을 시험할 때 쓴다. 게임을 멈추면 사라지고 되돌리기 기록에 남지 않는다",
      (R"J({"type":"object","title":"상태 기계 값 넣어 보기","x-group":"anim","x-panel":"상태 기계","x-history":false,"additionalProperties":false,"required":["name","value"],"properties":{)J" + id_prop +
          R"J(,"name":{"type":"string","maxLength":40,"title":"값 이름"},"value":{"type":"number","title":"값"}}})J").c_str(),
      [&E, target](const Json& a) -> Out {
        std::string why;
        const NodeId root = target(a, &why);
        if (!root) return err(why);
        if (!E.play_info_.active || E.play_info_.mode != "game" || !E.play_data_) return err("게임이 도는 중이 아님");
        GameAnim* g = E.play_animator(root);
        if (!g || !g->graph) return err("도는 상태 기계가 없음");
        const int p = g->graph->graph().param(a.str("name"));
        if (p < 0) return err("없는 값: " + a.str("name"));
        g->graph->set(p, a.num("value", 0));
        return ok();
      },
      kPlugin);
}

}  // namespace prism::editor
