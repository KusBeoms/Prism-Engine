// 물리 명령 (C5-1 315–319): 충돌체를 메시에 맞추기, 몸체·충돌체 상태 읽기.
// 몸체 값(종류·무게·마찰·튀기)은 scene.set body, 충돌체 값은 scene.set collider, 돌려 보기는 play.start mode none.
// 충돌체 선 보이기는 설정 show_colliders.
#include <algorithm>
#include <cmath>
#include <string>

#include "editor_impl.hpp"
#include "prism/editor/colliders.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/joints.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

double r3(double v) { return std::round(v * 1000.0) / 1000.0; }
Json vec_json(DVec3 v) {
  const double xyz[3] = {r3(v.x), r3(v.y), r3(v.z)};
  return Json::numbers(std::begin(xyz), std::end(xyz));
}

const char* shape_name(phys::Shape s) {
  switch (s) {
    case phys::Shape::Sphere: return "sphere";
    case phys::Shape::Convex: return "convex";
    case phys::Shape::Mesh: return "mesh";
    default: return "box";
  }
}

Json body_json(const Scene& sc, const NodeBody& nb, const phys::Body& b) {
  Json j = Json::object();
  j.set("id", double(nb.id));
  const Node* n = sc.get(nb.id);
  j.set("name", n ? n->name : std::string());
  j.set("kind", body_kind_name(nb.kind));
  j.set("shape", shape_name(b.col.shape));
  j.set("asked_shape", nb.spec.shape);
  j.set("fitted", nb.spec.fitted);
  j.set("center", vec_json(b.pos));
  if (b.col.shape == phys::Shape::Box) j.set("half", vec_json(b.col.half));
  if (b.col.shape == phys::Shape::Sphere) j.set("radius", r3(b.col.radius));
  if (b.col.shape == phys::Shape::Convex && b.col.hull) {
    j.set("points", double(b.col.hull->points.size()));
    j.set("faces", double(b.col.hull->faces.size()));
  }
  if (b.col.shape == phys::Shape::Mesh && b.col.mesh) j.set("triangles", double(b.col.mesh->idx.size() / 3));
  const xf::Box wb = phys::world_bounds(b);
  if (!wb.empty()) {
    j.set("bounds_lo", vec_json(wb.lo));
    j.set("bounds_hi", vec_json(wb.hi));
  }
  j.set("mass", r3(b.mass));
  j.set("friction", r3(b.friction));
  j.set("bounce", r3(b.restitution));
  if (nb.kind != BodyKind::Static) {
    j.set("velocity", vec_json(b.vel));
    j.set("sleeping", b.sleeping);
  }
  return j;
}

}  // namespace

void Editor::Impl::register_physics_commands() {
  Editor& E = ed;

  def("physics.collider.fit",
      "고른 노드의 충돌체를 메시에 맞춘다 (316): box는 감싸는 상자, sphere는 감싸는 구, convex는 메시 점의 볼록 껍질, "
      "mesh는 삼각형 그대로(움직이지 않는 몸체만, 움직이면 볼록). collider 컴포넌트를 새로 채운다 (가운데·크기는 노드 안 좌표)",
      R"J({"type":"object","title":"충돌체 맞추기","x-context":["node"],"x-when":{"has":["mesh"]},"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "shape":{"type":"string","enum":["box","sphere","convex","mesh"],"default":"box","title":"모양"}}})J",
      [this, &E](const Json& a) -> Out {
        Scene& sc = E.scene();
        const auto ids = ids_or_selection(a);
        if (ids.empty()) return err("맞출 노드가 없음 (고른 것도 없음)");
        const std::string shape = a.str("shape", "box");
        Json list = Json::array();
        size_t fitted = 0;
        for (NodeId id : ids) {
          const Node* n = sc.get(id);
          if (!n) continue;
          if (!n->components["mesh"].is_obj() && shape != "box" && shape != "sphere") continue;
          const ColliderSpec s = fit_collider(*n, shape);
          const bool enabled = n->components["collider"].is_obj() ? n->components["collider"].flag("enabled", true) : true;
          sc.set_component(id, "collider", collider_json(s, enabled));
          Json j = Json::object();
          j.set("id", double(id));
          j.set("shape", s.shape);
          j.set("center", vec_json(s.center));
          j.set("size", vec_json(s.size));
          if (s.shape == "sphere") j.set("radius", r3(s.radius));
          list.push(std::move(j));
          ++fitted;
        }
        if (!fitted) return err("충돌체를 맞출 메시 노드가 없음");
        const char* what = shape == "sphere" ? "구" : shape == "convex" ? "볼록" : shape == "mesh" ? "메시" : "상자";
        E.set_label(std::string("충돌체를 ") + what + "로 맞춤" + (fitted > 1 ? " (노드 " + std::to_string(fitted) + "개)" : ""));
        Json r = Json::object();
        r.set("fitted", double(fitted));
        r.set("colliders", std::move(list));
        return ok(std::move(r));
      });

  def("physics.joint.connect",
      "고른 두 몸체 사이에 관절을 놓는다. 첫 노드 아래에 빈 노드 '관절'을 만들고 joint 컴포넌트를 붙인다. 하나만 고르면 월드에 맨다. "
      "자리는 at(월드), 없으면 둘의 가운데(하나면 그 노드의 자리). 자세한 값은 joint 컴포넌트에서 고친다",
      R"J({"type":"object","title":"관절로 잇기","x-context":["node"],"x-when":{"has":["body"]},"additionalProperties":false,
          "properties":{"ids":{"type":"array","minItems":1,"maxItems":2,"items":{"type":"integer","minimum":1},"title":"이을 노드 (하나나 둘)"},
                        "type":{"type":"string","enum":["hinge","ball","fixed","slider","spring"],"default":"hinge","title":"종류 (경첩·공·고정·미끄럼·스프링)"},
                        "axis":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"default":[0,1,0],"title":"축 (월드)"},
                        "at":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"자리 (월드, m)","x-unit":"length"}},
          "x-result":{"type":"object","properties":{"id":{"type":"integer","title":"만든 관절 노드"},"a":{"type":"integer","title":"매인 몸체"},"b":{"type":"integer","title":"상대 몸체 (0이면 월드)"}}}})J",
      [this, &E](const Json& a) -> Out {
        Scene& sc = E.scene();
        const auto ids = ids_or_selection(a);
        if (ids.empty() || ids.size() > 2) return err("이을 노드를 하나나 둘 고른다");
        const auto body = [&](NodeId id) { return node_body(sc, id); };
        const auto first = body(ids[0]), second = ids.size() > 1 ? body(ids[1]) : std::nullopt;
        if (!first || (ids.size() > 1 && !second)) return err("몸체가 아닌 노드가 있음 (물리 몸체나 메시가 있어야 한다)");
        if (first->kind != BodyKind::Dynamic && (!second || second->kind != BodyKind::Dynamic)) return err("둘 가운데 하나는 움직이는 몸체여야 함");
        const bool spring = a.str("type", "hinge") == "spring";
        DVec3 at = second && !spring ? (first->body.pos + second->body.pos) * 0.5 : node_world(sc, ids[0]).t;
        if (a["at"].is_arr()) at = {a["at"][0].as_num(), a["at"][1].as_num(), a["at"][2].as_num()};
        const xf::Affine to_local = xf::inverse(node_world(sc, ids[0]));
        const DVec3 axis = a["axis"].is_arr() ? DVec3{a["axis"][0].as_num(), a["axis"][1].as_num(), a["axis"][2].as_num()} : DVec3{0, 1, 0};
        if (xf::length(axis) < 1e-9) return err("축의 길이가 0임");
        const Node* other = second ? sc.get(ids[1]) : nullptr;
        if (other && find_near(sc, ids[0], other->name) != ids[1]) return err("이름이 같은 노드가 더 가까이 있음: '" + other->name + "'의 이름을 다르게 바꾼 뒤 잇는다");
        const auto num3 = [](DVec3 v) {
          const double x[3] = {v.x, v.y, v.z};
          return Json::numbers(std::begin(x), std::end(x));
        };
        Json joint = Json::object();
        joint.set("type", a.str("type", "hinge"));
        joint.set("to", other ? other->name : std::string());
        joint.set("axis", num3(xf::normalize(to_local.vector(xf::normalize(axis)))));
        if (spring && !other) joint.set("to_anchor", num3({0, 1, 0}));
        Json trs = Json::object();
        trs.set("position", num3(to_local.point(at)));
        Json comps = Json::object();
        comps.set("transform", std::move(trs));
        comps.set("joint", std::move(joint));
        Json make = Json::object();
        make.set("name", "관절");
        make.set("shape", "empty");
        make.set("parent", double(ids[0]));
        make.set("components", std::move(comps));
        std::string error;
        const Json made = E.run("scene.create", make, "", &error);
        if (!error.empty()) return err(error);
        E.set_label("관절로 이음: " + sc.get(ids[0])->name + (other ? " · " + other->name : " · 월드"));
        Json r = Json::object();
        r.set("id", made.num("id", 0));
        r.set("a", double(ids[0]));
        r.set("b", double(other ? ids[1] : 0));
        return ok(std::move(r));
      });

  def("physics.get", "지금 씬의 물리 설정 원본 (되돌리기용 날것). 없으면 physics는 null",
      R"J({"type":"object","title":"물리 설정 원본 읽기","x-readonly":true,"x-group":"physics","additionalProperties":false,"properties":{}})J",
      [&E](const Json&) -> Out {
        Json r = Json::object();
        r.set("scene", E.active_scene());
        r.set("physics", E.scene().physics());
        return ok(std::move(r));
      });
  def("physics.put", "씬의 물리 설정 원본을 통째로 쓴다 (되돌리기용 날것, 기록 안 함). physics가 null이면 기본값으로",
      R"J({"type":"object","title":"물리 설정 원본 쓰기","x-ui":"none","x-ui-why":"되돌리기 기록이 쓰는 날것 명령","x-history":false,"x-group":"physics","additionalProperties":false,
          "required":["scene","physics"],"properties":{"scene":{"type":"string"},"physics":{}}})J",
      [&E](const Json& a) -> Out {
        Scene* sc = E.scene(a.str("scene"));
        if (!sc) return err("없는 씬: " + a.str("scene"));
        sc->raw_set_physics(a["physics"].is_obj() ? a["physics"] : Json());
        return ok();
      });
  // 층 표를 고쳐 쓴다
  auto layers_result = [&E] {
    const Scene& sc = E.scene();
    Json names = Json::array();
    names.push(kDefaultLayer);
    if (sc.physics()["layers"].is_arr())
      for (const Json& n : sc.physics()["layers"].arr()) names.push(n);
    Json r = Json::object();
    r.set("layers", std::move(names));
    r.set("off", sc.physics()["off"].is_arr() ? sc.physics()["off"] : Json::array());
    return r;
  };
#define LAYER_RESULT R"J("x-result":{"type":"object","properties":{"layers":{"type":"array","items":{"type":"string"},"title":"층 이름 (맨 앞은 늘 있는 기본)"},"off":{"type":"array","title":"부딪히지 않는 짝","items":{"type":"array","items":{"type":"string"}}}}})J"
#define LAYER_UNDO R"J("x-group":"physics","x-panel":"충돌 층","x-undo":{"read":"physics.get","write":"physics.put"},"additionalProperties":false,)J"
  def("physics.layer.list", "충돌 층의 이름과 서로 부딪히지 않는 짝",
      R"J({"type":"object","title":"충돌 층 목록","x-readonly":true,"x-group":"physics","additionalProperties":false,"properties":{},)J" LAYER_RESULT "}",
      [layers_result](const Json&) -> Out { return ok(layers_result()); });
  def("physics.layer.add", "충돌 층을 더한다 (31개까지). 노드의 collider.layer에 이름을 적으면 그 층이 된다. 새 층은 모두와 부딪힌다",
      R"J({"type":"object","title":"충돌 층 더하기",)J" LAYER_UNDO R"J("required":["name"],"properties":{"name":{"type":"string","minLength":1,"maxLength":40,"title":"이름"}},)J" LAYER_RESULT "}",
      [&E, layers_result](const Json& a) -> Out {
        const std::string name = a.str("name");
        if (layer_index(E.scene(), name) >= 0) return err("이미 있는 층: " + name);
        Json p = E.scene().physics().is_obj() ? E.scene().physics() : Json::object();
        Json l = p["layers"].is_arr() ? p["layers"] : Json::array();
        if (l.size() >= 31) return err("층은 31개까지");
        l.push(name);
        p.set("layers", std::move(l));
        E.scene().raw_set_physics(std::move(p));
        E.set_label("충돌 층 더함: " + name);
        return ok(layers_result());
      });
  def("physics.layer.remove", "충돌 층을 없앤다. 그 층이던 노드는 기본 층으로 다룬다",
      R"J({"type":"object","title":"충돌 층 없애기",)J" LAYER_UNDO R"J("required":["name"],"properties":{"name":{"type":"string","title":"이름"}},)J" LAYER_RESULT "}",
      [&E, layers_result](const Json& a) -> Out {
        const std::string name = a.str("name");
        if (layer_index(E.scene(), name) <= 0) return err("없앨 수 없는 층: " + name);
        Json p = E.scene().physics();
        Json l = Json::array(), off = Json::array();
        for (const Json& n : p["layers"].arr())
          if (n.as_str() != name) l.push(n);
        if (p["off"].is_arr())
          for (const Json& k : p["off"].arr())
            if (k[0].as_str() != name && k[1].as_str() != name) off.push(k);
        p.set("layers", std::move(l));
        p.set("off", std::move(off));
        E.scene().raw_set_physics(std::move(p));
        E.set_label("충돌 층 없앰: " + name);
        return ok(layers_result());
      });
  def("physics.layer.pair", "두 충돌 층이 서로 부딪힐지 정한다 (같은 층끼리도 된다). 광선과 모양 질의는 층을 직접 고르므로 바뀌지 않는다",
      R"J({"type":"object","title":"충돌 층 짝",)J" LAYER_UNDO R"J("required":["a","b","collide"],"properties":{"a":{"type":"string","default":"기본","title":"층"},"b":{"type":"string","default":"기본","title":"다른 층"},"collide":{"type":"boolean","default":true,"title":"부딪힘"}},)J" LAYER_RESULT "}",
      [&E, layers_result](const Json& a) -> Out {
        const std::string x = a.str("a"), y = a.str("b");
        for (const std::string& n : {x, y})
          if (layer_index(E.scene(), n) < 0) return err("없는 충돌 층: " + n);
        Json p = E.scene().physics().is_obj() ? E.scene().physics() : Json::object();
        Json off = Json::array();
        if (p["off"].is_arr())
          for (const Json& k : p["off"].arr())
            if (!((k[0].as_str() == x && k[1].as_str() == y) || (k[0].as_str() == y && k[1].as_str() == x))) off.push(k);
        if (!a.flag("collide", true)) {
          Json k = Json::array();
          k.push(x);
          k.push(y);
          off.push(std::move(k));
        }
        p.set("off", std::move(off));
        E.scene().raw_set_physics(std::move(p));
        E.set_label("충돌 층 짝: " + x + " · " + y);
        return ok(layers_result());
      });
#undef LAYER_RESULT
#undef LAYER_UNDO

  def("physics.info",
      "물리 몸체 상태 (315·319): ids를 주면 그 노드, 없으면 고른 것(없으면 모두, 200개까지). 몸체마다 종류(dynamic·kinematic·static), "
      "실제 모양과 월드 가운데·반 크기·반지름·껍질 점 수, 무게·마찰·튀기, 플레이 중이면 속도·잠. 씬 전체 몸체 수, 플레이 중이면 접촉 수",
      R"J({"type":"object","title":"물리 상태","x-readonly":true,"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}}}})J",
      [this, &E](const Json& a) -> Out {
        const Scene& sc = E.scene();
        std::vector<NodeId> ids = ids_or_selection(a);
        const bool playing = E.play_info_.active && E.play_data_ && E.play_data_->world_built && E.play_info_.scene == sc.name();
        Json list = Json::array();
        size_t counts[4] = {0, 0, 0, 0};
        size_t awake = 0, sleeping = 0;
        auto want = [&](NodeId id) { return ids.empty() || std::find(ids.begin(), ids.end(), id) != ids.end(); };
        if (playing) {
          const auto& pd = *E.play_data_;
          for (size_t i = 0; i < pd.world_nodes.size(); ++i) {
            const NodeBody& nb = pd.world_nodes[i];
            const phys::Body& b = pd.world.bodies[i];
            ++counts[int(nb.kind)];
            if (nb.kind == BodyKind::Dynamic) ++(b.sleeping ? sleeping : awake);
            if (nb.id && want(nb.id) && list.size() < 200) list.push(body_json(sc, nb, b));
          }
        } else {
          for (const NodeBody& nb : scene_bodies(sc)) {
            ++counts[int(nb.kind)];
            if (want(nb.id) && list.size() < 200) list.push(body_json(sc, nb, nb.body));
          }
        }
        Json r = Json::object();
        r.set("playing", playing);
        r.set("static", double(counts[int(BodyKind::Static)]));
        r.set("dynamic", double(counts[int(BodyKind::Dynamic)]));
        r.set("kinematic", double(counts[int(BodyKind::Kinematic)]));
        if (playing) {
          r.set("awake", double(awake));
          r.set("sleeping", double(sleeping));
          r.set("contacts", double(E.play_data_->world.contacts.size()));
        }
        r.set("show_colliders", E.settings().flag("show_colliders", false));
        r.set("bodies", std::move(list));
        Json joints = Json::array();
        for (const auto& [id, n] : sc.nodes()) {
          if (!n.components["joint"].is_obj() || joints.size() >= 200) continue;
          const JointEnds e = joint_ends(sc, id);
          if (!want(id) && !want(e.a) && !want(e.b)) continue;
          Json j = Json::object();
          j.set("id", double(id));
          j.set("name", n.name);
          j.set("type", n.components["joint"].str("type", "hinge"));
          j.set("a", double(e.a));
          j.set("b", double(e.b));
          j.set("ok", e.a && !e.missing);
          if (playing) {
            const auto it = E.play_data_->joints.find(id);
            if (it != E.play_data_->joints.end() && it->second.index >= 0) {
              const phys::Joint& k = E.play_data_->world.joints[size_t(it->second.index)];
              const double unit = k.type == phys::JointType::Hinge || k.type == phys::JointType::Ball ? 1 / xf::kDeg : 1;
              j.set("value", r3(k.value * unit));
              j.set("force", r3(k.force));
              j.set("broken", k.broken);
            }
          }
          joints.push(std::move(j));
        }
        r.set("joints", std::move(joints));
        return ok(std::move(r));
      });
}

}  // namespace prism::editor
