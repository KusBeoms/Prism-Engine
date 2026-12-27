// 표정(모프) 명령: 메시 에셋에 든 표정을 노드마다 얼마나 섞을지 정하고, 클립에 키로 찍는다.
#include <algorithm>
#include <string>

#include "editor_impl.hpp"
#include "prism/editor/mesh.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }
constexpr const char* kPlugin = "prism.anim";
constexpr const char* kIdProp = R"J("id":{"type":"integer","minimum":1,"title":"표정이 있는 메시 노드나 그 위 (없으면 고른 노드)"})J";

const MeshAsset* face_of(const Node& n) {
  const std::string asset = n.components["mesh"].str("asset");
  const MeshAsset* a = asset.empty() ? nullptr : mesh_store().resolve(asset);
  return a && !a->data.morphs.empty() ? a : nullptr;
}

}  // namespace

void Editor::Impl::register_morph_commands() {
  Editor& E = ed;
  ed.add_component_type({"morph", "표정",
                         "메시 에셋에 든 표정(모프)을 얼마나 섞는지. weights의 이름마다 0이면 그대로, 1이면 다 바뀐 모양이다. "
                         "표정 창과 morph.set으로 고치고, 클립의 키와 스크립트의 node.morph('이름', 값)으로도 움직인다",
                         Json::parse(R"J({"type":"object","additionalProperties":false,"properties":{
                           "weights":{"type":"object","default":{},"title":"표정마다 무게","x-hidden":true,
                             "additionalProperties":{"type":"number","minimum":-4,"maximum":4}}}})J"),
                         "prism.editor"});

  auto target = [&E](const Json& a, std::string* why) -> NodeId {
    const Scene& sc = E.scene();
    std::vector<NodeId> from = E.selection();
    if (a.has("id")) {
      from = {NodeId(a.num("id", 0))};
      if (!sc.has(from[0])) {
        *why = "없는 노드: " + std::to_string(from[0]);
        return 0;
      }
    }
    for (NodeId s : from)
      for (NodeId k : sc.subtree(s))
        if (face_of(*sc.get(k))) return k;
    *why = "표정이 든 메시를 찾지 못함 (glTF의 모프 타깃이 있는 모델을 가져온다)";
    return 0;
  };
  auto unknown = [](const MeshAsset& m, const std::string& name) {
    std::string s = "없는 표정: " + name + " (있는 것:";
    for (size_t i = 0; i < m.data.morphs.size() && i < 12; ++i) s += " " + m.data.morphs[i].name;
    return s + ")";
  };

  def("morph.info", "메시에 든 표정의 이름과 지금 무게 (게임 중이면 게임이 정한 값)",
      (std::string(R"J({"type":"object","title":"표정 보기","x-group":"anim","x-readonly":true,"additionalProperties":false,"properties":{)J") + kIdProp + "}}").c_str(),
      [&E, target](const Json& a) -> Out {
        std::string why;
        const NodeId id = target(a, &why);
        if (!id) return err(why);
        const Node& n = *E.scene().get(id);
        const MeshAsset& m = *face_of(n);
        std::vector<float> now;
        anim::morph_amounts(n, m.data, &now);
        Json r = Json::object(), list = Json::array();
        r.set("id", double(id));
        for (size_t i = 0; i < m.data.morphs.size(); ++i) {
          Json j = Json::object();
          j.set("name", m.data.morphs[i].name);
          j.set("value", i < now.size() ? std::round(double(now[i]) * 1e4) / 1e4 : 0.0);
          j.set("vertices", double(m.data.morphs[i].verts.size()));
          list.push(std::move(j));
        }
        r.set("morphs", std::move(list));
        const NodeId root = anim::animator_of(E.scene(), id);
        r.set("animator", double(root));
        return ok(std::move(r));
      },
      kPlugin);

  def("morph.set", "표정의 무게를 정한다. 0이면 그대로, 1이면 다 바뀐 모양. weights로 여럿을 한 번에 바꾼다. reset을 켜면 적지 않은 것은 0이 된다",
      (std::string(R"J({"type":"object","title":"표정 정하기","x-group":"anim","x-panel":"표정","additionalProperties":false,"required":["weights"],"properties":{)J") + kIdProp +
       R"J(,"weights":{"type":"object","title":"이름마다 무게","additionalProperties":{"type":"number","minimum":-4,"maximum":4}},
            "reset":{"type":"boolean","default":false,"title":"나머지는 0으로"}}})J")
          .c_str(),
      [&E, target, unknown](const Json& a) -> Out {
        std::string why;
        const NodeId id = target(a, &why);
        if (!id) return err(why);
        Scene& sc = E.scene();
        const MeshAsset& m = *face_of(*sc.get(id));
        Json c = sc.get(id)->components["morph"];
        if (!c.is_obj()) c = Json::object();
        Json w = c["weights"].is_obj() && !a.flag("reset", false) ? c["weights"] : Json::object();
        for (const auto& [name, v] : a["weights"].obj()) {
          if (m.data.morph(name) < 0) return err(unknown(m, name));
          w.set(name, v.as_num());
        }
        c.set("weights", std::move(w));
        sc.set_component(id, "morph", std::move(c));
        E.set_label("표정 정함: " + sc.get(id)->name);
        return ok();
      },
      kPlugin);

  def("morph.key", "지금 표정을 키로 찍는다. 키를 찍는 클립의 재생 헤드 자리에 들어간다. names가 없으면 지금 0이 아니거나 클립에 이미 있는 표정 모두",
      (std::string(R"J({"type":"object","title":"표정 키 찍기","x-group":"anim","x-panel":"표정","additionalProperties":false,"properties":{)J") + kIdProp +
       R"J(,"names":{"type":"array","maxItems":256,"items":{"type":"string","maxLength":200},"title":"표정 이름"},
            "interp":{"type":"string","enum":["ease","linear"],"default":"ease","title":"이 키에서 다음 키까지"}}})J")
          .c_str(),
      [&E, target, unknown](const Json& a) -> Out {
        std::string why;
        const NodeId id = target(a, &why);
        if (!id) return err(why);
        Scene& sc = E.scene();
        const NodeId root = anim::animator_of(sc, id);
        if (!root) return err("애니메이터가 없음 (anim.setup으로 만든다)");
        anim::Animator an = anim::parse(sc.get(root)->components["animator"]);
        const anim::KeyTarget kt = anim::key_target(an);
        if (kt.clip < 0) return err("키를 찍을 클립이 없음");
        const MeshAsset& m = *face_of(*sc.get(id));
        const std::string path = anim::path_of(sc, root, id);
        anim::Clip& clip = an.clips[size_t(kt.clip)];
        clip.length = std::max(clip.length, kt.t);
        auto channel = [&](const std::string& name) {
          return std::find_if(clip.channels.begin(), clip.channels.end(), [&](const anim::Channel& c) { return c.prop == anim::Prop::Morph && c.path == path && c.morph == name; });
        };
        const Json& w = sc.get(id)->components["morph"]["weights"];
        std::vector<std::string> names;
        if (a["names"].is_arr()) {
          for (const Json& n : a["names"].arr()) {
            if (m.data.morph(n.as_str()) < 0) return err(unknown(m, n.as_str()));
            names.push_back(n.as_str());
          }
        } else {
          for (const MeshData::Morph& mo : m.data.morphs)
            if ((w.is_obj() && w.num(mo.name, 0) != 0) || channel(mo.name) != clip.channels.end()) names.push_back(mo.name);
        }
        if (names.empty()) return err("찍을 표정이 없음 (morph.set으로 먼저 바꾼다)");
        for (const std::string& name : names) {
          auto c = channel(name);
          if (c == clip.channels.end()) {
            clip.channels.push_back({path, anim::Prop::Morph, name, {}});
            c = clip.channels.end() - 1;
          }
          std::erase_if(c->keys, [&](const anim::Key& k) { return std::abs(k.t - kt.t) < 1e-4; });
          c->keys.push_back({kt.t, {w.is_obj() ? w.num(name, 0) : 0.0, 0, 0}, a.str("interp", "ease") == "linear"});
          std::sort(c->keys.begin(), c->keys.end(), [](const anim::Key& x, const anim::Key& y) { return x.t < y.t; });
        }
        sc.set_component(root, "animator", anim::to_json(an));
        E.set_label("표정 키 찍음: " + sc.get(id)->name);
        Json r = Json::object();
        r.set("clip", double(kt.clip));
        r.set("time", std::round(kt.t * 1e4) / 1e4);
        r.set("keys", double(names.size()));
        return ok(std::move(r));
      },
      kPlugin);
}

}  // namespace prism::editor
