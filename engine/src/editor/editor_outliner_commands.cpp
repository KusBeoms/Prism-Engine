// 아웃라이너 명령 (C1-7): 숨기기(H)·잠그기·클릭 안 되게, 그룹(Ctrl+G)·그룹 풀기(Ctrl+Shift+G), 레이어, 찾기.
// 아웃라이너의 눈·자물쇠 단추와 MCP가 같은 명령을 부른다. 노드 상태는 state 컴포넌트에, 레이어 표는 씬에 있다.
#include <algorithm>
#include <cmath>
#include <set>

#include "editor_impl.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/state.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

Json ids_json(const std::vector<NodeId>& ids) {
  Json a = Json::array();
  for (NodeId id : ids) a.push(double(id));
  return a;
}

// state 컴포넌트의 칸 하나를 바꾼다. 모두 기본값이 되면 컴포넌트를 뗀다 (파일을 깨끗하게).
void set_state(Scene& sc, NodeId id, const char* key, Json value) {
  const Node* n = sc.get(id);
  if (!n) return;
  Json s = n->components["state"].is_obj() ? n->components["state"] : Json::object();
  s.set(key, std::move(value));
  const bool plain = !s.flag("hidden", false) && !s.flag("locked", false) && !s.flag("unpickable", false) &&
                     s.str("layer").empty();
  if (plain) {
    if (n->components.has("state")) sc.remove_component(id, "state");
  } else {
    sc.set_component(id, "state", std::move(s));
  }
}

// 켜기/끄기: value가 있으면 그것, 없으면 첫 노드의 반대
bool toggle_value(const Json& a, const char* key, bool first_now) {
  if (a[key].is_bool()) return a[key].as_bool();
  return !first_now;
}

Json layer_json(std::string name, bool visible, bool locked, const Json& color) {
  Json l = Json::object();
  l.set("name", std::move(name));
  l.set("visible", visible);
  l.set("locked", locked);
  if (color.is_arr()) l.set("color", color);
  return l;
}

bool layer_name_ok(const std::string& s) { return !s.empty() && s.size() <= 60; }

}  // namespace

bool Editor::Impl::reparent_keep_world(Scene& sc, NodeId id, NodeId parent, int index) {
  const Node* n = sc.get(id);
  if (!n) return false;
  if (parent && (!sc.has(parent) || sc.is_ancestor(id, parent))) return false;
  const xf::Affine world = node_world(sc, id);
  const xf::Affine parent_world = parent ? node_world(sc, parent) : xf::Affine{};
  const xf::Trs local = xf::decompose(xf::inverse(parent_world) * world);
  Json tr = n->components["transform"].is_obj() ? n->components["transform"] : Json::object();
  set_trs(tr, local);
  if (!sc.reparent(id, parent, index)) return false;
  sc.set_component(id, "transform", std::move(tr));
  return true;
}

void Editor::Impl::register_outliner_commands() {
  Editor& E = ed;

  ed.add_component_type({"state", "편집 상태",
                         "숨김(눈), 잠금(자물쇠), 3D 뷰 클릭 안 됨, 레이어. 아래 노드에 물려준다",
                         Json::parse(R"J({
    "type":"object","additionalProperties":false,
    "properties":{
      "hidden":{"type":"boolean","default":false,"title":"숨김"},
      "locked":{"type":"boolean","default":false,"title":"잠금"},
      "unpickable":{"type":"boolean","default":false,"title":"3D 뷰에서 클릭 안 됨"},
      "layer":{"type":"string","maxLength":60,"default":"","title":"레이어"}
    }})J"),
                         "prism.editor"});

  // ---------------- 숨기기·잠그기·클릭 ----------------
  def("node.hide", "노드를 숨기거나 다시 보인다 (H). hidden이 없으면 첫 노드의 반대로. 숨긴 노드는 고르기에서도 빠진다",
      R"J({"type":"object","title":"숨기기","x-context":["node"],"x-group":"outliner","additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "hidden":{"type":"boolean","title":"숨김"}}})J",
      [this, &E](const Json& a) {
        auto ids = ids_or_selection(a);
        if (ids.empty()) return err("숨길 노드가 없음 (고른 것도 없음)");
        Scene& sc = E.scene();
        const bool v = toggle_value(a, "hidden", own_flags(*sc.get(ids[0])).hidden);
        for (NodeId id : ids) set_state(sc, id, "hidden", v);
        if (v) {
          std::vector<NodeId> keep;
          for (NodeId s : E.selection())
            if (!effective_flags(sc, s).hidden) keep.push_back(s);
          E.set_selection(keep);
        }
        E.set_label(std::string(v ? "숨기기: " : "보이기: ") +
                    (ids.size() == 1 ? sc.get(ids[0])->name : "노드 " + std::to_string(ids.size()) + "개"));
        Json r = Json::object();
        r.set("hidden", v);
        r.set("ids", ids_json(ids));
        return ok(std::move(r));
      });
  def("node.unhide.all", "지금 씬에서 숨긴 노드를 모두 다시 보인다 (Alt+H)",
      R"J({"type":"object","title":"모두 보이기","x-group":"outliner","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        Scene& sc = E.scene();
        std::vector<NodeId> ids;
        for (auto& [id, n] : sc.nodes())
          if (own_flags(n).hidden) ids.push_back(id);
        for (NodeId id : ids) set_state(sc, id, "hidden", false);
        E.set_label("모두 보이기");
        Json r = Json::object();
        r.set("ids", ids_json(ids));
        return ok(std::move(r));
      });
  def("node.lock", "노드를 잠그거나 푼다. 잠긴 노드는 골라지지만 옮기거나 지울 수 없다. locked가 없으면 첫 노드의 반대로",
      R"J({"type":"object","title":"잠그기","x-context":["node"],"x-group":"outliner","additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "locked":{"type":"boolean","title":"잠금"}}})J",
      [this, &E](const Json& a) {
        auto ids = ids_or_selection(a);
        if (ids.empty()) return err("잠글 노드가 없음 (고른 것도 없음)");
        Scene& sc = E.scene();
        const bool v = toggle_value(a, "locked", own_flags(*sc.get(ids[0])).locked);
        for (NodeId id : ids) set_state(sc, id, "locked", v);
        E.set_label(std::string(v ? "잠그기: " : "잠금 풀기: ") +
                    (ids.size() == 1 ? sc.get(ids[0])->name : "노드 " + std::to_string(ids.size()) + "개"));
        Json r = Json::object();
        r.set("locked", v);
        r.set("ids", ids_json(ids));
        return ok(std::move(r));
      });
  def("node.pickable", "3D 뷰에서 클릭으로 골라지게 하거나 안 되게 한다 (보이기는 그대로, 아웃라이너에서는 골라짐)",
      R"J({"type":"object","title":"클릭으로 고르기","x-context":["node"],"x-group":"outliner","additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "pickable":{"type":"boolean","title":"클릭으로 골라짐"}}})J",
      [this, &E](const Json& a) {
        auto ids = ids_or_selection(a);
        if (ids.empty()) return err("바꿀 노드가 없음 (고른 것도 없음)");
        Scene& sc = E.scene();
        const bool now_pickable = !own_flags(*sc.get(ids[0])).unpickable;
        const bool v = a["pickable"].is_bool() ? a["pickable"].as_bool() : !now_pickable;
        for (NodeId id : ids) set_state(sc, id, "unpickable", !v);
        E.set_label(std::string(v ? "클릭되게: " : "클릭 안 되게: ") +
                    (ids.size() == 1 ? sc.get(ids[0])->name : "노드 " + std::to_string(ids.size()) + "개"));
        Json r = Json::object();
        r.set("pickable", v);
        r.set("ids", ids_json(ids));
        return ok(std::move(r));
      });
  def("node.state", "노드의 숨김·잠금·클릭·레이어 상태 (조상과 레이어까지 따진 것과 자기 것)",
      R"J({"type":"object","title":"편집 상태 보기","x-readonly":true,"x-group":"outliner","additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}}}})J",
      [this, &E](const Json& a) {
        Scene& sc = E.scene();
        Json list = Json::array();
        for (NodeId id : ids_or_selection(a)) {
          const NodeFlags own = own_flags(*sc.get(id));
          const NodeFlags eff = effective_flags(sc, id);
          Json o = Json::object();
          o.set("id", double(id));
          o.set("hidden", eff.hidden);
          o.set("locked", eff.locked);
          o.set("unpickable", eff.unpickable);
          o.set("layer", eff.layer);
          Json mine = Json::object();
          mine.set("hidden", own.hidden);
          mine.set("locked", own.locked);
          mine.set("unpickable", own.unpickable);
          mine.set("layer", own.layer);
          o.set("own", std::move(mine));
          list.push(std::move(o));
        }
        Json r = Json::object();
        r.set("nodes", std::move(list));
        return ok(std::move(r));
      });

  // ---------------- 그룹 ----------------
  def("scene.group",
      "고른 노드를 새 그룹(빈 노드) 아래로 묶는다 (Ctrl+G). 그룹의 피벗은 묶은 것의 바닥 가운데, 월드 자리는 그대로",
      R"J({"type":"object","title":"그룹 만들기","x-context":["node"],"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "name":{"type":"string","minLength":1,"maxLength":200,"default":"그룹","title":"이름"}}})J",
      [this, &E](const Json& a) {
        Scene& sc = E.scene();
        auto ids = sc.top_level(ids_or_selection(a));
        if (ids.empty()) return err("묶을 노드가 없음 (고른 것도 없음)");
        // 형제 순서대로 (아웃라이너에서 보이는 순서)
        const NodeId first_parent = sc.get(ids[0])->parent;
        bool same_parent = true;
        for (NodeId id : ids) same_parent = same_parent && sc.get(id)->parent == first_parent;
        const NodeId parent = same_parent ? first_parent : 0;
        std::sort(ids.begin(), ids.end(), [&](NodeId x, NodeId y) {
          const Node* nx = sc.get(x);
          const Node* ny = sc.get(y);
          if (nx->parent != ny->parent) return x < y;
          return sc.index_in_parent(x) < sc.index_in_parent(y);
        });
        int index = same_parent ? sc.index_in_parent(ids[0]) : -1;
        xf::Box box;
        for (NodeId id : ids)
          for (NodeId s : sc.subtree(id)) {
            if (node_shape(*sc.get(s)).empty()) continue;  // 빈 노드(폴더·그룹)는 크기가 없다
            const xf::Box b = node_world_bounds(sc, s);
            if (b.empty()) continue;
            box.add(b.lo);
            box.add(b.hi);
          }
        DVec3 pivot = box.empty() ? node_world(sc, ids[0]).t : DVec3{box.center().x, box.lo.y, box.center().z};
        const xf::Affine pw = parent ? node_world(sc, parent) : xf::Affine{};
        xf::Trs t;
        t.position = xf::inverse(pw).point(pivot);
        Json tr = Json::object();
        set_trs(tr, t);
        Json comps = Json::object();
        comps.set("transform", std::move(tr));
        const NodeId g = sc.create(a.str("name", "그룹"), parent, std::move(comps), index);
        if (!g) return err("그룹을 만들지 못함");
        for (NodeId id : ids)
          if (!reparent_keep_world(sc, id, g)) return err("묶지 못함: " + sc.get(id)->name);
        E.set_selection({g});
        E.set_label("그룹 만들기: 노드 " + std::to_string(ids.size()) + "개");
        Json r = Json::object();
        r.set("id", double(g));
        r.set("children", ids_json(ids));
        return ok(std::move(r));
      });
  def("scene.ungroup",
      "그룹을 푼다 (Ctrl+Shift+G): 자식을 그룹의 부모로 옮기고(월드 자리 그대로), 모양 없는 빈 그룹은 지운다",
      R"J({"type":"object","title":"그룹 풀기","x-context":["node"],"x-when":{"children":true},"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "keep_group":{"type":"boolean","default":false,"title":"빈 그룹 남기기"}}})J",
      [this, &E](const Json& a) {
        Scene& sc = E.scene();
        auto ids = sc.top_level(ids_or_selection(a));
        if (ids.empty()) return err("풀 그룹이 없음 (고른 것도 없음)");
        std::vector<NodeId> freed;
        size_t groups = 0;
        for (NodeId g : ids) {
          const Node* gn = sc.get(g);
          if (!gn || gn->children.empty()) continue;
          ++groups;
          const NodeId parent = gn->parent;
          int index = sc.index_in_parent(g) + 1;
          const std::vector<NodeId> kids = gn->children;
          for (NodeId k : kids) {
            if (!reparent_keep_world(sc, k, parent, index)) return err("풀지 못함: " + sc.get(k)->name);
            ++index;
            freed.push_back(k);
          }
          gn = sc.get(g);
          bool empty = true;
          for (auto& [c, v] : gn->components.obj())
            if (c != "transform" && c != "state" && c != "tag") empty = false;
          if (empty && !a.flag("keep_group", false)) sc.remove(g);
        }
        if (!groups) return err("자식이 있는 그룹이 없음");
        E.set_selection(freed);
        E.prune_selection();
        E.set_label("그룹 풀기: 노드 " + std::to_string(freed.size()) + "개");
        Json r = Json::object();
        r.set("ids", ids_json(freed));
        return ok(std::move(r));
      });

  // ---------------- 찾기 ----------------
  def("scene.find",
      "노드를 찾는다. 낱말은 이름, t:종류(mesh·light·camera·decal·folder), tag:태그, mat:재질 이름이나 기본 도형 색(#rrggbb), layer:레이어, comp:컴포넌트(예: comp:script). "
      "select면 찾은 것을 고른다",
      R"J({"type":"object","title":"노드 찾기","x-history":false,"x-group":"outliner","additionalProperties":false,"required":["query"],
          "properties":{"query":{"type":"string","maxLength":400,"title":"찾을 말"},
                        "select":{"type":"boolean","default":false,"title":"찾은 것 고르기"},
                        "limit":{"type":"integer","minimum":1,"maximum":1000000,"default":1000}}})J",
      [&E](const Json& a) {
        Scene& sc = E.scene();
        const NodeQuery q = parse_query(a.str("query"));
        std::vector<NodeId> found;
        for (auto& [id, n] : sc.nodes())
          if (!q.empty() && node_matches(n, q)) found.push_back(id);
        if (a.flag("select", false)) E.set_selection(found);
        const size_t limit = size_t(a.num("limit", 1000));
        Json list = Json::array();
        for (size_t i = 0; i < found.size() && i < limit; ++i) {
          const Node* n = sc.get(found[i]);
          Json o = Json::object();
          o.set("id", double(n->id));
          o.set("name", n->name);
          o.set("kind", node_kind(*n));
          list.push(std::move(o));
        }
        Json r = Json::object();
        r.set("count", double(found.size()));
        r.set("nodes", std::move(list));
        return ok(std::move(r));
      });

  // ---------------- 레이어 ----------------
  // 레이어 표 되돌리기: 앞뒤를 layer.get으로 읽어 layer.put으로 쓴다
  def("layer.get", "지금 씬의 레이어 표 (되돌리기용 날것)",
      R"J({"type":"object","title":"레이어 표 읽기","x-readonly":true,"x-group":"layer","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        Json r = Json::object();
        r.set("scene", E.active_scene());
        r.set("layers", E.scene().layers());
        return ok(std::move(r));
      });
  def("layer.put", "씬의 레이어 표를 통째로 쓴다 (되돌리기용 날것, 기록 안 함)",
      R"J({"type":"object","title":"레이어 표 쓰기","x-ui":"none","x-ui-why":"되돌리기 기록이 쓰는 날것 명령","x-history":false,"x-group":"layer","additionalProperties":false,
          "required":["scene","layers"],
          "properties":{"scene":{"type":"string"},"layers":{"type":"array","items":{"type":"object"}}}})J",
      [&E](const Json& a) {
        Scene* sc = E.scene(a.str("scene"));
        if (!sc) return err("없는 씬: " + a.str("scene"));
        sc->raw_set_layers(a["layers"]);
        return ok();
      });
  const char* undo = R"("x-undo":{"read":"layer.get","write":"layer.put"})";
  auto schema = [undo](const char* title, const char* rest) {
    return std::string(R"J({"type":"object","title":")J") + title + R"J(","x-group":"layer",)J" + undo +
           R"J(,"additionalProperties":false,)J" + rest + "}";
  };
  static const std::string add_schema = schema("레이어 만들기",
      R"J("required":["name"],"properties":{"name":{"type":"string","minLength":1,"maxLength":60,"title":"이름"},
          "color":{"type":"array","items":{"type":"number","minimum":0,"maximum":1},"minItems":3,"maxItems":3,"title":"색","x-widget":"color"},
          "assign":{"type":"boolean","default":false,"title":"고른 것을 넣기"}})J");
  def("layer.add", "레이어를 만든다. assign이면 고른 노드를 넣는다", add_schema.c_str(), [this, &E](const Json& a) {
    Scene& sc = E.scene();
    const std::string name = a.str("name");
    if (!layer_name_ok(name)) return err("레이어 이름은 1~60자");
    if (find_layer(sc, name)) return err("이미 있는 레이어: " + name);
    Json layers = sc.layers();
    layers.push(layer_json(name, true, false, a["color"]));
    sc.raw_set_layers(std::move(layers));
    if (a.flag("assign", false))
      for (NodeId id : ids_or_selection(a)) set_state(sc, id, "layer", name);
    E.set_label("레이어 만들기: " + name);
    Json r = Json::object();
    r.set("name", name);
    return ok(std::move(r));
  });
  static const std::string set_schema = schema("레이어 바꾸기",
      R"J("required":["name"],"properties":{"name":{"type":"string","minLength":1,"title":"레이어"},
          "visible":{"type":"boolean","title":"보이기"},"locked":{"type":"boolean","title":"잠금"},
          "color":{"type":"array","items":{"type":"number","minimum":0,"maximum":1},"minItems":3,"maxItems":3,"title":"색","x-widget":"color"},
          "rename":{"type":"string","minLength":1,"maxLength":60,"title":"새 이름"}})J");
  def("layer.set", "레이어를 한꺼번에 보이거나 숨기고, 잠그고, 색·이름을 바꾼다", set_schema.c_str(), [&E](const Json& a) {
    Scene& sc = E.scene();
    const std::string name = a.str("name");
    if (!find_layer(sc, name)) return err("없는 레이어: " + name);
    const std::string rename = a.str("rename");
    if (!rename.empty() && rename != name && find_layer(sc, rename)) return err("이미 있는 레이어: " + rename);
    Json layers = Json::array();
    for (auto& l : sc.layers().arr()) {
      Json c = l;
      if (l.str("name") == name) {
        if (a["visible"].is_bool()) c.set("visible", a["visible"].as_bool());
        if (a["locked"].is_bool()) c.set("locked", a["locked"].as_bool());
        if (a["color"].is_arr()) c.set("color", a["color"]);
        if (!rename.empty()) c.set("name", rename);
      }
      layers.push(std::move(c));
    }
    sc.raw_set_layers(std::move(layers));
    if (!rename.empty() && rename != name) {
      std::vector<NodeId> on;
      for (auto& [id, n] : sc.nodes())
        if (own_flags(n).layer == name) on.push_back(id);
      for (NodeId id : on) set_state(sc, id, "layer", rename);
    }
    std::string what = a["visible"].is_bool() ? (a["visible"].as_bool() ? "보이기" : "숨기기")
                       : a["locked"].is_bool() ? (a["locked"].as_bool() ? "잠그기" : "잠금 풀기")
                       : !rename.empty()      ? "이름 바꾸기"
                                              : "바꾸기";
    E.set_label("레이어 " + what + ": " + name);
    return ok();
  });
  static const std::string assign_schema = schema("레이어에 넣기",
      R"J("x-context":["node"],"required":["layer"],"properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
          "layer":{"type":"string","maxLength":60,"title":"레이어 (비면 기본)"}})J");
  def("layer.assign", "노드를 레이어에 넣는다 (빈 이름이면 기본 레이어로)", assign_schema.c_str(), [this, &E](const Json& a) {
    Scene& sc = E.scene();
    const std::string layer = a.str("layer");
    if (!layer.empty() && !find_layer(sc, layer)) return err("없는 레이어: " + layer + " (layer.add로 만든다)");
    auto ids = ids_or_selection(a);
    if (ids.empty()) return err("넣을 노드가 없음 (고른 것도 없음)");
    for (NodeId id : ids) set_state(sc, id, "layer", layer);
    E.set_label("레이어에 넣기: " + (layer.empty() ? std::string("기본") : layer));
    return ok();
  });
  static const std::string remove_schema = schema("레이어 지우기",
      R"J("required":["name"],"properties":{"name":{"type":"string","minLength":1,"title":"레이어"}})J");
  def("layer.remove", "레이어를 지운다. 그 안의 노드는 기본 레이어로 간다 (노드는 지우지 않음)", remove_schema.c_str(),
      [&E](const Json& a) {
        Scene& sc = E.scene();
        const std::string name = a.str("name");
        if (!find_layer(sc, name)) return err("없는 레이어: " + name);
        Json layers = Json::array();
        for (auto& l : sc.layers().arr())
          if (l.str("name") != name) layers.push(l);
        std::vector<NodeId> on;
        for (auto& [id, n] : sc.nodes())
          if (own_flags(n).layer == name) on.push_back(id);
        for (NodeId id : on) set_state(sc, id, "layer", "");
        sc.raw_set_layers(std::move(layers));
        E.set_label("레이어 지우기: " + name);
        Json r = Json::object();
        r.set("moved", double(on.size()));
        return ok(std::move(r));
      });
  def("layer.list", "레이어 목록: 이름, 보이기, 잠금, 색, 노드 수 (기본 레이어 포함)",
      R"J({"type":"object","title":"레이어 목록","x-readonly":true,"x-group":"layer","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        Scene& sc = E.scene();
        std::map<std::string, size_t> counts;
        for (auto& [id, n] : sc.nodes()) ++counts[own_flags(n).layer];
        Json list = Json::array();
        Json def_l = layer_json("", true, false, nullptr);
        def_l.set("count", double(counts[""]));
        list.push(std::move(def_l));
        for (auto& l : sc.layers().arr()) {
          Json c = l;
          c.set("count", double(counts[l.str("name")]));
          list.push(std::move(c));
        }
        Json r = Json::object();
        r.set("layers", std::move(list));
        return ok(std::move(r));
      });

  default_keys["node.hide"] = {"H"};
  default_keys["node.unhide.all"] = {"Alt+H"};
  default_keys["scene.group"] = {"Ctrl+G"};
  default_keys["scene.ungroup"] = {"Ctrl+Shift+G"};
}

}  // namespace prism::editor
