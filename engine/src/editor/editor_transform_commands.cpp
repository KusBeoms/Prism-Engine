// 에디터 코어 명령 (C1-6): 고르기 넓히기, 변형 한꺼번에 바꾸기, 기본값으로, 피벗 옮기기, 바닥에 떨어뜨리기, 3D 커서.
// 뷰포트(기즈모·끌기·G/R/S)와 MCP가 같은 명령을 부른다.
#include <algorithm>
#include <cmath>
#include <limits>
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

Json vec_json(DVec3 v) {
  Json a = Json::array();
  a.push(v.x);
  a.push(v.y);
  a.push(v.z);
  return a;
}

bool vec_of(const Json& j, DVec3* out) {
  if (!j.is_arr() || j.size() != 3) return false;
  for (size_t i = 0; i < 3; ++i)
    if (!j[i].is_num() || !std::isfinite(j[i].as_num())) return false;
  *out = {j[0].as_num(), j[1].as_num(), j[2].as_num()};
  return true;
}

// 같은 것 고르기의 열쇠
std::string similar_key(const Node& n, const std::string& by) {
  const Json& c = n.components;
  if (by == "mesh") return c["mesh"].is_obj() ? c["mesh"].str("shape", "box") : std::string{};
  if (by == "material") {
    if (c["material"].is_obj()) return c["material"].stringify();
    return c["mesh"].is_obj() ? c["mesh"]["color"].stringify() : std::string{};
  }
  if (by == "prefab") return c["prefab"].is_obj() ? c["prefab"].str("source") : std::string{};
  return {};
}

}  // namespace

void Editor::Impl::register_transform_commands() {
  Editor& E = ed;

  // ---------------- 거리 재기 (3D 뷰의 M 도구와 같은 값) ----------------
  def("measure.distance",
      "두 자리 사이 거리를 잰다 (3D 뷰 거리 재기 M과 같다). 끝마다 월드 점(from·to) 또는 노드(from_id·to_id)를 준다. "
      "노드는 at이 origin이면 피벗, center면 상자 가운데, bottom이면 바닥 가운데. 거리와 축마다 차이(m)",
      R"J({"type":"object","title":"거리 재기","x-readonly":true,"x-group":"view","additionalProperties":false,
          "properties":{"from":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"시작 점 (월드)"},
                        "from_id":{"type":"integer","minimum":1,"title":"시작 노드"},
                        "to":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"끝 점 (월드)"},
                        "to_id":{"type":"integer","minimum":1,"title":"끝 노드"},
                        "at":{"type":"string","enum":["origin","center","bottom"],"default":"origin","title":"노드의 어느 자리"}}})J",
      [&E](const Json& a) {
        const std::string at = a.str("at", "origin");
        DVec3 p[2];
        const char* keys[2] = {"from", "to"};
        for (int i = 0; i < 2; ++i) {
          const Json& v = a[keys[i]];
          if (v.is_arr()) {
            p[i] = {v[0].as_num(), v[1].as_num(), v[2].as_num()};
            continue;
          }
          const Json& nid = a[std::string(keys[i]) + "_id"];
          if (!nid.is_num()) return err(std::string(keys[i]) + " 점이나 " + keys[i] + "_id 노드가 필요함");
          const NodeId id = NodeId(nid.as_num());
          if (!E.scene().has(id)) return err(std::string(keys[i]) + ": 없는 노드 " + std::to_string(id));
          if (at == "origin") {
            p[i] = node_world(E.scene(), id).point({0, 0, 0});
          } else {
            const xf::Box b = node_world_bounds(E.scene(), id);
            p[i] = {(b.lo.x + b.hi.x) * 0.5, at == "bottom" ? b.lo.y : (b.lo.y + b.hi.y) * 0.5, (b.lo.z + b.hi.z) * 0.5};
          }
        }
        const DVec3 d = p[1] - p[0];
        Json r = Json::object();
        r.set("distance", xf::length(d));
        r.set("horizontal", std::sqrt(d.x * d.x + d.z * d.z));
        r.set("delta", vec_json(d));
        r.set("from", vec_json(p[0]));
        r.set("to", vec_json(p[1]));
        return ok(std::move(r));
      });

  // ---------------- 고르기 넓히기 ----------------
  def("selection.all", "지금 씬의 노드를 모두 고른다",
      R"J({"type":"object","title":"모두 고르기","x-history":false,"additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        std::vector<NodeId> ids;
        for (auto& [id, n] : E.scene().nodes()) ids.push_back(id);
        E.set_selection(ids);
        Json r = Json::object();
        r.set("ids", ids_json(E.selection()));
        return ok(std::move(r));
      });
  def("selection.invert", "고른 것과 안 고른 것을 뒤바꾼다",
      R"J({"type":"object","title":"선택 뒤집기","x-history":false,"additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        std::set<NodeId> cur(E.selection().begin(), E.selection().end());
        std::vector<NodeId> ids;
        for (auto& [id, n] : E.scene().nodes())
          if (!cur.count(id)) ids.push_back(id);
        E.set_selection(ids);
        Json r = Json::object();
        r.set("ids", ids_json(E.selection()));
        return ok(std::move(r));
      });
  def("selection.similar",
      "고른 것과 같은 메시(도형)·재질(색)·프리팹·태그를 가진 노드를 모두 고른다. id가 없으면 지금 고른 것을 기준으로",
      R"J({"type":"object","title":"같은 것 모두 고르기","x-history":false,"x-context":["node"],"additionalProperties":false,
          "required":["by"],
          "properties":{"by":{"type":"string","enum":["mesh","material","prefab","tag"],"title":"기준"},
                        "id":{"type":"integer","minimum":1,"title":"기준 노드"},
                        "add":{"type":"boolean","default":false,"title":"지금 선택에 더하기"}}})J",
      [this, &E](const Json& a) {
        const std::string by = a.str("by");
        std::vector<NodeId> base;
        if (a["id"].is_num()) base.push_back(NodeId(a["id"].as_num()));
        else base = ids_or_selection(Json::object());
        Scene& sc = E.scene();
        std::set<std::string> keys;
        for (NodeId id : base) {
          const Node* n = sc.get(id);
          if (!n) continue;
          if (by == "tag") {
            const Json& tags = n->components["tag"]["tags"];
            if (tags.is_arr())
              for (auto& t : tags.arr())
                if (t.is_str()) keys.insert(t.as_str());
          } else if (auto k = similar_key(*n, by); !k.empty()) {
            keys.insert(k);
          }
        }
        if (keys.empty()) return err("기준이 되는 " + by + " 값이 없음 (고른 노드에 그 컴포넌트가 없음)");
        std::vector<NodeId> ids = a.flag("add", false) ? E.selection() : std::vector<NodeId>{};
        for (auto& [id, n] : sc.nodes()) {
          bool match = false;
          if (by == "tag") {
            const Json& tags = n.components["tag"]["tags"];
            if (tags.is_arr())
              for (auto& t : tags.arr()) match = match || (t.is_str() && keys.count(t.as_str()));
          } else {
            match = keys.count(similar_key(n, by)) > 0;
          }
          if (match) ids.push_back(id);
        }
        E.set_selection(ids);
        Json r = Json::object();
        r.set("ids", ids_json(E.selection()));
        return ok(std::move(r));
      });

  // ---------------- 변형 ----------------
  def("transform.set",
      "노드마다 위치·회전(도)·크기를 준다 (준 칸만 바뀜). 기즈모 끌기와 G/R/S가 쓴다. 한 번 부른 것이 기록 하나",
      R"J({"type":"object","title":"변형 바꾸기","additionalProperties":false,"required":["items"],
          "properties":{"label":{"type":"string","maxLength":120},
                        "items":{"type":"array","minItems":1,"maxItems":100000,
                                 "items":{"type":"object","required":["id"],"additionalProperties":false,
                                          "properties":{"id":{"type":"integer","minimum":1},
                                                        "position":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3},
                                                        "rotation":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3},
                                                        "scale":{"type":"array","items":{"type":"number","exclusiveMinimum":0},"minItems":3,"maxItems":3}}}}}})J",
      [&E](const Json& a) {
        Scene& sc = E.scene();
        std::vector<std::pair<NodeId, Json>> next;
        for (auto& it : a["items"].arr()) {
          const NodeId id = NodeId(it["id"].as_num());
          const Node* n = sc.get(id);
          if (!n) return err("없는 노드: " + std::to_string(id));
          if (effective_flags(sc, id).locked) return err("잠긴 노드는 옮길 수 없음: " + n->name + " (자물쇠를 풀면 됨)");
          xf::Trs t = node_trs(*n);
          DVec3 v;
          if (it.has("position")) {
            if (!vec_of(it["position"], &v)) return err("position은 수 3개");
            t.position = v;
          }
          if (it.has("rotation")) {
            if (!vec_of(it["rotation"], &v)) return err("rotation은 수 3개");
            t.rotation = v;
          }
          if (it.has("scale")) {
            if (!vec_of(it["scale"], &v) || v.x <= 0 || v.y <= 0 || v.z <= 0) return err("scale은 0보다 큰 수 3개");
            t.scale = v;
          }
          Json tr = n->components["transform"].is_obj() ? n->components["transform"] : Json::object();
          set_trs(tr, t);
          next.push_back({id, std::move(tr)});
        }
        std::vector<NodeId> ids;
        for (auto& [id, tr] : next) {
          sc.set_component(id, "transform", std::move(tr));
          ids.push_back(id);
        }
        const std::string label = a.str("label");
        E.set_label(!label.empty() ? label
                    : ids.size() == 1 ? sc.get(ids[0])->name + " 변형"
                                      : "노드 " + std::to_string(ids.size()) + "개 변형");
        Json r = Json::object();
        r.set("ids", ids_json(ids));
        return ok(std::move(r));
      });

  def("transform.reset", "위치·회전·크기를 기본값(0, 0, 1)으로 되돌린다. parts로 하나씩 고른다",
      R"J({"type":"object","title":"변형 기본값으로","x-context":["node"],"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "parts":{"type":"array","items":{"type":"string","enum":["position","rotation","scale"]},
                                 "default":["position","rotation","scale"],"title":"되돌릴 것"}}})J",
      [this, &E](const Json& a) {
        auto ids = ids_or_selection(a);
        if (ids.empty()) return err("되돌릴 노드가 없음 (고른 것도 없음)");
        if (auto name = first_locked(E.scene(), ids); !name.empty()) return err("잠긴 노드는 옮길 수 없음: " + name + " (자물쇠를 풀면 됨)");
        std::set<std::string> parts;
        if (a["parts"].is_arr())
          for (auto& p : a["parts"].arr()) parts.insert(p.as_str());
        if (parts.empty()) parts = {"position", "rotation", "scale"};
        Scene& sc = E.scene();
        for (NodeId id : ids) {
          xf::Trs t = node_trs(*sc.get(id));
          if (parts.count("position")) t.position = {0, 0, 0};
          if (parts.count("rotation")) t.rotation = {0, 0, 0};
          if (parts.count("scale")) t.scale = {1, 1, 1};
          Json tr = sc.get(id)->components["transform"].is_obj() ? sc.get(id)->components["transform"] : Json::object();
          set_trs(tr, t);
          sc.set_component(id, "transform", std::move(tr));
        }
        static const std::map<std::string, std::string> kName = {
            {"position", "위치"}, {"rotation", "회전"}, {"scale", "크기"}};
        std::string what;
        for (auto& p : parts) what += (what.empty() ? "" : "·") + kName.at(p);
        E.set_label(what + " 기본값으로" + (ids.size() > 1 ? " (노드 " + std::to_string(ids.size()) + "개)" : ""));
        Json r = Json::object();
        r.set("ids", ids_json(ids));
        return ok(std::move(r));
      });

  def("transform.pivot",
      "피벗(노드 원점)을 옮긴다. 모양과 자식은 제자리에 있다. mode: center(가운데), bottom(바닥 가운데), "
      "corner(상자 모서리, corner 0~7), cursor(3D 커서), point(월드 점, 꼭짓점 붙이기에 씀)",
      R"J({"type":"object","title":"피벗 옮기기","x-context":["node"],"additionalProperties":false,"required":["mode"],
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "mode":{"type":"string","enum":["center","bottom","corner","cursor","point"],"title":"어디로"},
                        "corner":{"type":"integer","minimum":0,"maximum":7,"default":0,"title":"모서리 번호(x·y·z 비트)"},
                        "point":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"월드 점"}}})J",
      [this, &E](const Json& a) {
        auto ids = ids_or_selection(a);
        if (ids.empty()) return err("피벗을 옮길 노드가 없음 (고른 것도 없음)");
        if (auto name = first_locked(E.scene(), ids); !name.empty()) return err("잠긴 노드는 옮길 수 없음: " + name + " (자물쇠를 풀면 됨)");
        const std::string mode = a.str("mode");
        DVec3 point = E.cursor;
        if (mode == "point" && !vec_of(a["point"], &point)) return err("mode가 point면 point(수 3개)가 필요");
        Scene& sc = E.scene();
        for (NodeId id : ids) {
          const Node* n = sc.get(id);
          const xf::Box b = node_local_bounds(*n);
          // 노드 안 좌표의 새 원점 q
          DVec3 q{0, 0, 0};
          if (mode == "center") q = b.center();
          else if (mode == "bottom") q = {b.center().x, b.lo.y, b.center().z};
          else if (mode == "corner") q = b.corners()[size_t(a.num("corner", 0))];
          else q = xf::inverse(node_world(sc, id)).point(point);
          if (xf::length(q) < 1e-12) continue;
          xf::Trs t = node_trs(*n);
          const xf::Affine local = t.affine();
          t.position = local.point(q);  // 부모 좌표의 새 원점
          Json tr = n->components["transform"].is_obj() ? n->components["transform"] : Json::object();
          set_trs(tr, t);
          const std::vector<NodeId> children = n->children;
          if (n->components["mesh"].is_obj()) {
            Json m = n->components["mesh"];
            DVec3 off{0, 0, 0};
            vec_of(m["offset"], &off);
            m.set("offset", vec_json(off - q));
            sc.set_component(id, "mesh", std::move(m));
          }
          sc.set_component(id, "transform", std::move(tr));
          for (NodeId c : children) {  // 자식은 월드에서 그대로
            xf::Trs ct = node_trs(*sc.get(c));
            ct.position = ct.position - q;
            Json ctr = sc.get(c)->components["transform"].is_obj() ? sc.get(c)->components["transform"] : Json::object();
            set_trs(ctr, ct);
            sc.set_component(c, "transform", std::move(ctr));
          }
        }
        E.set_label("피벗 옮기기" + (ids.size() > 1 ? " (노드 " + std::to_string(ids.size()) + "개)" : ""));
        Json r = Json::object();
        r.set("ids", ids_json(ids));
        return ok(std::move(r));
      });

  def("transform.drop", "고른 것을 바로 아래 바닥·지형·다른 물체 위까지 떨어뜨린다 (모양의 바닥이 닿게)",
      R"J({"type":"object","title":"바닥에 떨어뜨리기","x-context":["node"],"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}}}})J",
      [this, &E](const Json& a) {
        Scene& sc = E.scene();
        auto ids = sc.top_level(ids_or_selection(a));
        if (ids.empty()) return err("떨어뜨릴 노드가 없음 (고른 것도 없음)");
        if (auto name = first_locked(E.scene(), ids); !name.empty()) return err("잠긴 노드는 옮길 수 없음: " + name + " (자물쇠를 풀면 됨)");
        std::set<NodeId> moving;
        for (NodeId id : ids)
          for (NodeId s : sc.subtree(id)) moving.insert(s);
        size_t moved = 0;
        for (NodeId id : ids) {
          // 아래 모두의 상자
          xf::Box box;
          for (NodeId s : sc.subtree(id))
            if (auto b = node_world_bounds(sc, s); !b.empty()) {
              box.add(b.lo);
              box.add(b.hi);
            }
          if (box.empty()) continue;
          const DVec3 c = box.center();
          double ground = std::numeric_limits<double>::lowest();
          // 상자 바닥의 가운데와 네 귀퉁이 근처에서 아래로 쏜다
          const double ix = (box.hi.x - box.lo.x) * 0.45, iz = (box.hi.z - box.lo.z) * 0.45;
          const DVec3 probes[5] = {{c.x, 0, c.z}, {c.x - ix, 0, c.z - iz}, {c.x + ix, 0, c.z - iz},
                                   {c.x - ix, 0, c.z + iz}, {c.x + ix, 0, c.z + iz}};
          for (const DVec3& p : probes) {
            const xf::Ray down{{p.x, box.lo.y + 1e-4, p.z}, {0, -1, 0}};
            const Hit h = pick(sc, down, [&](const Node& n) { return !moving.count(n.id); });
            if (h.id) ground = std::max(ground, h.point.y);
            const double g = E.ground_height ? E.ground_height(p.x, p.z, box.lo.y + 1e-4) : 0.0;
            if (!std::isnan(g) && g <= box.lo.y + 1e-4) ground = std::max(ground, g);
          }
          if (ground == std::numeric_limits<double>::lowest()) continue;
          const double dy = ground - box.lo.y;
          if (std::abs(dy) < 1e-9) continue;
          const Node* n = sc.get(id);
          xf::Trs t = node_trs(*n);
          const xf::Affine parent = n->parent ? node_world(sc, n->parent) : xf::Affine{};
          t.position = t.position + xf::inverse(parent.l) * DVec3{0, dy, 0};
          Json tr = n->components["transform"].is_obj() ? n->components["transform"] : Json::object();
          set_trs(tr, t);
          sc.set_component(id, "transform", std::move(tr));
          ++moved;
        }
        E.set_label("바닥에 떨어뜨리기" + (ids.size() > 1 ? " (노드 " + std::to_string(ids.size()) + "개)" : ""));
        Json r = Json::object();
        r.set("moved", double(moved));
        return ok(std::move(r));
      });

  // ---------------- 3D 커서 ----------------
  def("cursor.set", "3D 커서를 옮긴다 (피벗 옮기기·거리 재기의 기준점)",
      R"J({"type":"object","title":"3D 커서 옮기기","x-history":false,"additionalProperties":false,"required":["position"],
          "properties":{"position":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3}}})J",
      [&E](const Json& a) {
        DVec3 p;
        if (!vec_of(a["position"], &p)) return err("position은 수 3개");
        E.cursor = p;
        Json r = Json::object();
        r.set("position", vec_json(E.cursor));
        return ok(std::move(r));
      });
  def("cursor.get", "3D 커서 자리",
      R"J({"type":"object","title":"3D 커서","x-readonly":true,"additionalProperties":false,"properties":{}})J",
      [&E](const Json&) {
        Json r = Json::object();
        r.set("position", vec_json(E.cursor));
        return ok(std::move(r));
      });
}

}  // namespace prism::editor
