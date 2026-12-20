// 메시 소켓 명령 (플러그인 prism.sockets, sockets.hpp).
//  - socket.add: 노드 메시 겉면의 한 점(월드 좌표, 없으면 3D 커서)이나 정점에 이름 붙은 소켓을 둔다.
//  - socket.remove·socket.list: 지우기와 목록(월드 자리·법선·붙은 노드).
//  - attach.set: 노드를 다른 노드의 소켓에 붙인다 (그 노드의 자식이 되고 겉면을 따라간다. 뼈대 메시면 포즈도).
//  - attach.clear: 떼어 낸다 (기본은 월드 자리를 두고 소켓 노드의 부모 아래로 옮긴다).
// 모두 되돌리기 기록에 남는다. 매 프레임 따라가기는 Editor::sockets_tick (기록에 남지 않는다).
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "editor_impl.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/sockets.hpp"
#include "prism/editor/state.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

constexpr const char* kPlugin = "prism.sockets";

std::string schema(const char* title, const char* props, const char* extra = "") {
  return std::string(R"J({"type":"object","title":")J") + title + R"J(","x-group":"sockets","additionalProperties":false,)J" +
         extra + R"J("properties":{)J" + props + "}}";
}

double r4(double v) { return std::round(v * 10000.0) / 10000.0; }
Json vec(DVec3 v) {
  Json a = Json::array();
  a.push(r4(v.x));
  a.push(r4(v.y));
  a.push(r4(v.z));
  return a;
}
DVec3 vec_of(const Json& j, DVec3 d) {
  if (!j.is_arr() || j.size() != 3 || !j[0].is_num() || !j[1].is_num() || !j[2].is_num()) return d;
  return {j[0].as_num(), j[1].as_num(), j[2].as_num()};
}

// 소켓 하나의 결과 꼴 (socket.add·socket.list)
Json socket_json(const sockets::Socket& s, const sockets::WorldSocket* w, const Json& attached) {
  Json j = Json::object();
  j.set("name", s.name);
  j.set("triangle", double(s.triangle));
  j.set("bary", vec(s.bary));
  j.set("offset", s.offset);
  j.set("align", s.align);
  j.set("valid", w && w->valid);
  if (w && w->valid) {
    j.set("point", vec(w->point));
    j.set("normal", vec(w->normal));
  }
  j.set("attached", attached);
  return j;
}

// parent 아래에서 socket에 붙은 노드들
Json attached_to(const Scene& sc, NodeId parent, const std::string& socket) {
  Json a = Json::array();
  const Node* p = sc.get(parent);
  if (!p) return a;
  for (NodeId c : p->children)
    if (const Node* n = sc.get(c); n && n->components["attach"].is_obj() && n->components["attach"].str("socket") == socket)
      a.push(double(c));
  return a;
}

constexpr const char* kSocketResult = R"J({"type":"object","title":"소켓","properties":{
  "name":{"type":"string","title":"이름"},
  "triangle":{"type":"integer","title":"삼각형"},
  "bary":{"type":"array","items":{"type":"number"},"title":"무게중심 좌표"},
  "offset":{"type":"number","title":"띄움(m)"},
  "align":{"type":"boolean","title":"겉면 따라 돌리기"},
  "valid":{"type":"boolean","title":"메시 위에 있음"},
  "point":{"type":"array","items":{"type":"number"},"title":"월드 자리"},
  "normal":{"type":"array","items":{"type":"number"},"title":"법선"},
  "attached":{"type":"array","items":{"type":"integer"},"title":"붙은 노드"}}})J";

}  // namespace

void Editor::sockets_tick() {
  Scene& sc = scene();
  if (&sc == sockets_scene_ && sc.revision() == sockets_revision_) return;
  sockets::update_attached(sc);  // 기록 칸 밖이라 남지 않는다
  sockets_scene_ = &sc;
  sockets_revision_ = sc.revision();
}

void Editor::Impl::register_socket_commands() {
  Editor& E = ed;

  E.add_component_type({"sockets", "메시 소켓",
                        "메시 겉면의 이름 붙은 자리. 다른 노드를 attach.set으로 붙인다. 뼈대 메시면 포즈를 따라간다. "
                        "socket.add·socket.remove로 고친다",
                        Json::parse(R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "list":{"type":"array","default":[],"title":"소켓","items":{"type":"object","additionalProperties":false,"required":["name"],"properties":{
        "name":{"type":"string","minLength":1,"maxLength":64,"title":"이름"},
        "triangle":{"type":"integer","minimum":0,"default":0,"title":"삼각형"},
        "bary":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"default":[1,0,0],"title":"무게중심 좌표"},
        "offset":{"type":"number","minimum":-100,"maximum":100,"default":0,"title":"띄움(m)","x-unit":"length"},
        "align":{"type":"boolean","default":true,"title":"겉면 따라 돌리기"}}}}
    }})J"),
                        kPlugin});
  E.add_component_type({"attach", "소켓에 붙음",
                        "부모 노드의 소켓 자리를 따라간다. 변형은 소켓 자리 × 덧붙인 위치·회전으로 정해진다 (크기는 그대로). "
                        "attach.set·attach.clear로 고친다",
                        Json::parse(R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "socket":{"type":"string","maxLength":64,"default":"","title":"소켓 이름"},
      "position":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"default":[0,0,0],"title":"덧붙인 위치","x-unit":"length"},
      "rotation":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"default":[0,0,0],"title":"덧붙인 회전(도)"}
    }})J"),
                        kPlugin});

  // id가 없으면 처음 고른 노드
  auto target = [&E](const Json& a, std::string* why) -> NodeId {
    NodeId id = NodeId(a.num("id", 0));
    if (!id && !E.selection().empty()) id = E.selection().front();
    if (!id) {
      *why = "소켓 노드가 없음 (id를 주거나 노드를 고른다)";
      return 0;
    }
    if (!E.scene().has(id)) {
      *why = "없는 노드: " + std::to_string(id);
      return 0;
    }
    return id;
  };

  std::string list_result = std::string(R"J("x-readonly":true,"x-panel":"소켓","x-result":{"type":"object","properties":{
      "nodes":{"type":"array","title":"소켓 노드","items":{"type":"object","properties":{
        "id":{"type":"integer","title":"노드"},"name":{"type":"string","title":"이름"},
        "sockets":{"type":"array","title":"소켓","items":)J") + kSocketResult + "}}}}}},";
  def("socket.list", "소켓 목록. id를 주면 그 노드만, 없으면 씬에서 소켓이 있는 모든 노드. 소켓마다 월드 자리·법선·붙은 노드",
      schema("소켓 목록", R"J("id":{"type":"integer","minimum":1,"title":"노드"})J", list_result.c_str()).c_str(),
      [&E](const Json& a) -> Out {
        const Scene& sc = E.scene();
        std::vector<NodeId> ids;
        if (const NodeId id = NodeId(a.num("id", 0))) {
          if (!sc.has(id)) return err("없는 노드: " + std::to_string(id));
          ids.push_back(id);
        } else {
          for (const auto& [nid, n] : sc.nodes())
            if (n.components["sockets"].is_obj()) ids.push_back(nid);
        }
        Json nodes = Json::array();
        for (NodeId id : ids) {
          const Node* n = sc.get(id);
          const auto list = sockets::parse(n->components["sockets"]);
          const auto world = sockets::world_sockets(sc, id);
          Json arr = Json::array();
          for (size_t i = 0; i < list.size(); ++i)
            arr.push(socket_json(list[i], i < world.size() ? &world[i] : nullptr, attached_to(sc, id, list[i].name)));
          Json j = Json::object();
          j.set("id", double(id));
          j.set("name", n->name);
          j.set("sockets", std::move(arr));
          nodes.push(std::move(j));
        }
        Json r = Json::object();
        r.set("nodes", std::move(nodes));
        return ok(std::move(r));
      },
      kPlugin);

  std::string add_extra = std::string(R"J("required":["name"],"x-panel":"소켓 두기","x-result":)J") + kSocketResult + ",";
  def("socket.add", "노드 메시 겉면에 소켓을 둔다. point(월드, 없으면 3D 커서)에 가장 가까운 겉면 점이나 vertex(정점 번호)에. "
      "같은 이름이 있으면 바꾼다. 뼈대 메시면 지금 포즈에서 찾고, 그 뒤로 포즈를 따라간다",
      schema("소켓 두기",
             R"J("id":{"type":"integer","minimum":1,"title":"노드 (없으면 고른 것)"},
                "name":{"type":"string","minLength":1,"maxLength":64,"title":"이름"},
                "point":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"월드 자리 (없으면 3D 커서)","x-unit":"length"},
                "vertex":{"type":"integer","minimum":0,"title":"정점 번호 (point 대신)"},
                "offset":{"type":"number","minimum":-100,"maximum":100,"default":0,"title":"띄움(m)","x-unit":"length"},
                "align":{"type":"boolean","default":true,"title":"겉면 따라 돌리기"})J",
             add_extra.c_str())
          .c_str(),
      [&E, target](const Json& a) -> Out {
        std::string why;
        const NodeId id = target(a, &why);
        if (!id) return err(why);
        Scene& sc = E.scene();
        if (auto l = first_locked(sc, {id}); !l.empty()) return err("잠긴 노드: " + l);
        MeshData m;
        if (!sockets::posed_mesh(sc, id, &m) || m.indices.size() < 3) return err("메시가 없는 노드 (소켓은 메시 겉면에 둔다)");
        sockets::Closest c;
        if (a["vertex"].is_num()) {
          const uint32_t v = uint32_t(a.num("vertex", 0));
          if (v >= m.positions.size()) return err("정점 번호가 메시 밖: " + std::to_string(v) + " (정점 " + std::to_string(m.positions.size()) + "개)");
          if (!sockets::at_vertex(m, v, &c)) return err("그 정점을 쓰는 삼각형이 없음");
        } else {
          const DVec3 world = vec_of(a["point"], E.cursor);
          const DVec3 local = xf::inverse(node_world(sc, id)).point(world);
          if (!sockets::closest(m, local, &c)) return err("메시에 삼각형이 없음");
        }
        sockets::Socket s;
        s.name = a.str("name");
        s.triangle = c.triangle;
        s.bary = c.bary;
        s.offset = a.num("offset", 0);
        s.align = a.flag("align", true);
        auto list = sockets::parse(sc.get(id)->components["sockets"]);
        bool replaced = false;
        for (auto& x : list)
          if (x.name == s.name) {
            x = s;
            replaced = true;
          }
        if (!replaced) list.push_back(s);
        sc.set_component(id, "sockets", sockets::to_json(list));
        // 이 소켓에 이미 붙은 노드는 새 자리로
        const Json already = attached_to(sc, id, s.name);  // arr()는 이 값 안을 가리키므로 값을 붙잡아 둔다
        for (const Json& c2 : already.arr()) sockets::update_attached(sc, NodeId(c2.as_num()));
        E.set_label("소켓 " + s.name);
        const auto world = sockets::world_sockets(sc, id);
        const sockets::WorldSocket* w = nullptr;
        for (const auto& x : world)
          if (x.name == s.name) w = &x;
        Json r = socket_json(s, w, attached_to(sc, id, s.name));
        r.set("id", double(id));
        r.set("distance", r4(c.distance));
        return ok(std::move(r));
      },
      kPlugin);

  def("socket.remove", "노드의 소켓을 지운다. 거기 붙은 노드는 그 자리에 남고 attach가 떨어진다",
      schema("소켓 지우기",
             R"J("id":{"type":"integer","minimum":1,"title":"노드 (없으면 고른 것)"},
                "name":{"type":"string","minLength":1,"maxLength":64,"title":"이름"})J",
             R"J("required":["name"],"x-panel":"소켓 지우기",)J")
          .c_str(),
      [&E, target](const Json& a) -> Out {
        std::string why;
        const NodeId id = target(a, &why);
        if (!id) return err(why);
        Scene& sc = E.scene();
        if (auto l = first_locked(sc, {id}); !l.empty()) return err("잠긴 노드: " + l);
        const std::string name = a.str("name");
        auto list = sockets::parse(sc.get(id)->components["sockets"]);
        const size_t before = list.size();
        std::erase_if(list, [&](const sockets::Socket& s) { return s.name == name; });
        if (list.size() == before) return err("없는 소켓: " + name);
        const Json loose = attached_to(sc, id, name);
        for (const Json& c : loose.arr()) sc.remove_component(NodeId(c.as_num()), "attach");
        if (list.empty()) sc.remove_component(id, "sockets");
        else sc.set_component(id, "sockets", sockets::to_json(list));
        E.set_label("소켓 지우기 " + name);
        Json r = Json::object();
        r.set("id", double(id));
        r.set("detached", loose);
        return ok(std::move(r));
      },
      kPlugin);

  def("attach.set", "노드를 다른 노드(target)의 소켓에 붙인다. 붙은 노드는 target의 자식이 되고 소켓 자리(겉면)를 따라간다. "
      "position·rotation은 소켓 자리에서 덧붙인 위치(m)·회전(도). ids가 없으면 고른 노드 (target은 뺀다)",
      schema("소켓에 붙이기",
             R"J("ids":{"type":"array","items":{"type":"integer","minimum":1},"title":"붙일 노드"},
                "target":{"type":"integer","minimum":1,"title":"소켓 노드"},
                "socket":{"type":"string","minLength":1,"maxLength":64,"title":"소켓 이름"},
                "position":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"default":[0,0,0],"title":"덧붙인 위치","x-unit":"length"},
                "rotation":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"default":[0,0,0],"title":"덧붙인 회전(도)"})J",
             R"J("required":["target","socket"],"x-panel":"소켓에 붙이기","x-result":{"type":"object","properties":{"ids":{"type":"array","items":{"type":"integer"},"title":"붙인 노드"}}},)J")
          .c_str(),
      [this, &E](const Json& a) -> Out {
        Scene& sc = E.scene();
        const NodeId tgt = NodeId(a.num("target", 0));
        if (!sc.has(tgt)) return err("없는 소켓 노드: " + std::to_string(tgt));
        const std::string name = a.str("socket");
        if (!sockets::find(sockets::parse(sc.get(tgt)->components["sockets"]), name))
          return err("소켓이 없음: " + name + " (socket.add로 둔다, socket.list로 찾는다)");
        std::vector<NodeId> ids = ids_or_selection(a, "ids");
        std::erase(ids, tgt);
        if (ids.empty()) return err("붙일 노드가 없음 (ids를 주거나 노드를 고른다)");
        for (NodeId id : ids)
          if (sc.is_ancestor(id, tgt)) return err("자기 아래 노드에는 붙일 수 없음: " + sc.get(id)->name);
        if (auto l = first_locked(sc, ids); !l.empty()) return err("잠긴 노드: " + l);
        Json at = Json::object();
        at.set("socket", name);
        at.set("position", vec(vec_of(a["position"], {0, 0, 0})));
        at.set("rotation", vec(vec_of(a["rotation"], {0, 0, 0})));
        Json done = Json::array();
        for (NodeId id : sc.top_level(ids)) {
          if (sc.get(id)->parent != tgt && !sc.reparent(id, tgt)) return err("부모를 바꿀 수 없음: " + sc.get(id)->name);
          sc.set_component(id, "attach", at);
          sockets::update_attached(sc, id);
          done.push(double(id));
        }
        E.set_label("소켓에 붙이기 " + name);
        Json r = Json::object();
        r.set("ids", std::move(done));
        return ok(std::move(r));
      },
      kPlugin);

  def("attach.clear", "소켓에서 떼어 낸다. 기본은 월드 자리를 두고 소켓 노드의 부모 아래로 옮긴다. keep_parent면 자식으로 둔 채 따라가기만 멈춘다",
      schema("소켓에서 떼기",
             R"J("ids":{"type":"array","items":{"type":"integer","minimum":1},"title":"뗄 노드"},
                "keep_parent":{"type":"boolean","default":false,"title":"부모 그대로 두기"})J",
             R"J("x-panel":"소켓에서 떼기",)J")
          .c_str(),
      [this, &E](const Json& a) -> Out {
        Scene& sc = E.scene();
        std::vector<NodeId> ids;
        for (NodeId id : ids_or_selection(a, "ids"))
          if (sc.get(id)->components["attach"].is_obj()) ids.push_back(id);
        if (ids.empty()) return err("소켓에 붙은 노드가 없음");
        if (auto l = first_locked(sc, ids); !l.empty()) return err("잠긴 노드: " + l);
        const bool keep = a.flag("keep_parent", false);
        Json done = Json::array();
        for (NodeId id : ids) {
          sc.remove_component(id, "attach");
          if (!keep) {
            const NodeId p = sc.get(id)->parent;
            const NodeId up = p ? sc.get(p)->parent : 0;
            reparent_keep_world(sc, id, up, p ? sc.index_in_parent(p) + 1 : -1);
          }
          done.push(double(id));
        }
        E.set_label("소켓에서 떼기");
        Json r = Json::object();
        r.set("ids", std::move(done));
        return ok(std::move(r));
      },
      kPlugin);
}

}  // namespace prism::editor
