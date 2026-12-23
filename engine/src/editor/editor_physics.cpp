// 물리 명령 (C5-1 315–319): 충돌체를 메시에 맞추기, 몸체·충돌체 상태 읽기.
// 몸체 값(종류·무게·마찰·튀기)은 scene.set body, 충돌체 값은 scene.set collider, 돌려 보기는 play.start mode none.
// 충돌체 선 보이기는 설정 show_colliders.
#include <algorithm>
#include <cmath>
#include <string>

#include "editor_impl.hpp"
#include "prism/editor/colliders.hpp"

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
        return ok(std::move(r));
      });
}

}  // namespace prism::editor
