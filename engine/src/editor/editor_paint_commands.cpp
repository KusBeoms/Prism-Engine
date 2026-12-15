// 칠해 놓기 (C3b 144): 나무·덤불·바위·상자나 고른 노드를 붓으로 땅 위에 밀도대로 놓고, 지우개로 걷는다.
// 놓인 것은 맨 위 "칠해 놓은 것" 묶음(paint_layer 컴포넌트) 아래 보통 노드가 되고, painted 컴포넌트에
// 어떤 붓으로 놓았는지 적는다. 자리는 세상에 고정된 흔들린 격자라 같은 곳을 다시 칠해도 겹치지 않는다.
// 씬만 바꾸므로 되돌리기는 기본 씬 기록이 맡는다.
//
// place.paint  붓 한 획으로 놓기 / 지우기
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

#include "editor_impl.hpp"
#include "prism/city/city_model.hpp"
#include "prism/city/terrain.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/schema.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

struct Pt {
  double x, z;
};

double seg_dist(const std::vector<Pt>& pts, double x, double z) {
  if (pts.size() == 1) return std::hypot(x - pts[0].x, z - pts[0].z);
  double best = 1e300;
  for (std::size_t k = 1; k < pts.size(); ++k) {
    const double ax = pts[k - 1].x, az = pts[k - 1].z, dx = pts[k].x - ax, dz = pts[k].z - az;
    const double l2 = dx * dx + dz * dz;
    const double f = l2 > 0 ? std::clamp(((x - ax) * dx + (z - az) * dz) / l2, 0.0, 1.0) : 0.0;
    best = std::min(best, std::hypot(x - ax - dx * f, z - az - dz * f));
  }
  return best;
}

uint32_t hash3(int64_t a, int64_t b, uint32_t c) {
  uint32_t h = 2166136261u;
  for (uint32_t v : {uint32_t(a), uint32_t(b), c}) {
    h = (h ^ v) * 16777619u;
    h ^= h >> 15;
    h *= 2246822519u;
    h ^= h >> 13;
  }
  return h;
}
double unit(uint32_t h) { return double(h & 0xffffffu) / double(0x1000000u); }

Json vec3(double x, double y, double z) {
  const double v[3] = {x, y, z};
  return Json::numbers(std::begin(v), std::end(v));
}
double r3(double v) { return std::round(v * 1000.0) / 1000.0; }

}  // namespace

void Editor::Impl::register_paint_commands() {
  Editor& E = ed;

  // 맨 위 "칠해 놓은 것" 묶음 (없으면 만든다)
  auto layer_node = [&E](bool make) -> NodeId {
    for (NodeId r : E.scene().roots())
      if (const Node* n = E.scene().get(r); n && n->components.has("paint_layer")) return r;
    if (!make) return 0;
    Json comps = Json::object();
    comps.set("transform", schema_defaults(E.component_types_.at("transform").schema));
    comps.set("paint_layer", Json::object());
    return E.scene().create("칠해 놓은 것", 0, std::move(comps));
  };
  auto ground = [&E](double x, double z) {
    if (E.ground_height) return E.ground_height(x, z, 1e4);
    if (const auto* res = E.city_model().result()) {
      const auto& t = res->base.debug.terrainFinal;
      if (t.cols > 1 && t.rows > 1 && x >= t.x0 && z >= t.z0 && x <= t.x0 + (t.cols - 1) * t.cell && z <= t.z0 + (t.rows - 1) * t.cell)
        return city::sample_bilinear(t, x, z);
    }
    return 0.0;
  };
  auto mesh = [&E](const char* shape, std::array<double, 3> size, std::array<double, 3> offset, std::array<double, 3> color) {
    Json m = schema_defaults(E.component_types_.at("mesh").schema);
    m.set("shape", shape);
    m.set("size", vec3(size[0], size[1], size[2]));
    m.set("offset", vec3(offset[0], offset[1], offset[2]));
    m.set("color", vec3(color[0], color[1], color[2]));
    return m;
  };

  def("place.paint",
      "붓 한 획으로 나무(tree)·덤불(bush)·바위(rock)·상자(box)나 고른 노드(node)를 땅 위에 밀도대로 놓는다. "
      "자리는 세상에 고정된 흔들린 격자라 같은 곳을 다시 칠하면 빈자리만 채운다. erase는 획 반경 안의 "
      "칠해 놓은 것(같은 붓만, all이면 모두)을 지운다",
      R"J({"type":"object","title":"칠해 놓기","x-group":"terrain","additionalProperties":false,"required":["pts"],
          "properties":{
            "pts":{"type":"array","minItems":1,"maxItems":500,"title":"점 [x, z]",
              "items":{"type":"array","items":{"type":"number"},"minItems":2,"maxItems":2}},
            "radius":{"type":"number","minimum":0.5,"maximum":200,"default":8,"title":"반경(m)"},
            "density":{"type":"number","minimum":0.01,"maximum":100,"default":4,"title":"밀도 (100m²마다 개수)"},
            "source":{"type":"string","enum":["tree","bush","rock","box","node"],"default":"tree","title":"놓을 것"},
            "node":{"type":"integer","minimum":0,"default":0,"title":"놓을 노드 id (source가 node일 때)"},
            "erase":{"type":"boolean","default":false,"title":"지우개"},
            "all":{"type":"boolean","default":false,"title":"지우개가 붓 종류를 가리지 않는다"},
            "seed":{"type":"integer","minimum":0,"maximum":2147483647,"default":1,"title":"씨앗"},
            "scale_jitter":{"type":"number","minimum":0,"maximum":0.9,"default":0.25,"title":"크기 흔들기"},
            "rotate":{"type":"boolean","default":true,"title":"제자리에서 아무렇게나 돌리기"}}})J",
      [&E, layer_node, ground, mesh](const Json& a) {
        std::vector<Pt> pts;
        if (a["pts"].is_arr())
          for (const auto& p : a["pts"].arr())
            if (p.is_arr() && p.size() >= 2 && p[0].is_num() && p[1].is_num()) pts.push_back({p[0].as_num(), p[1].as_num()});
        if (pts.empty()) return err("점 [x, z]가 하나 이상 있어야 한다");
        const double radius = a.num("radius", 8);
        const std::string source = a.str("source", "tree");
        const NodeId src = NodeId(a.num("node", 0));
        if (source == "node" && !E.scene().has(src)) return err("놓을 노드가 없다: " + std::to_string(src));
        const std::string brush = source == "node" ? "node:" + std::to_string(src) : source;
        double x0 = 1e300, z0 = 1e300, x1 = -1e300, z1 = -1e300;
        for (const Pt& p : pts) x0 = std::min(x0, p.x), z0 = std::min(z0, p.z), x1 = std::max(x1, p.x), z1 = std::max(z1, p.z);
        x0 -= radius, z0 -= radius, x1 += radius, z1 += radius;

        if (a.flag("erase", false)) {
          const bool all = a.flag("all", false);
          std::vector<NodeId> gone;
          if (NodeId layer = layer_node(false)) {
            const Node* ln = E.scene().get(layer);
            for (NodeId c : ln->children) {
              const Node* n = E.scene().get(c);
              if (!n || !n->components.has("painted")) continue;
              if (!all && n->components["painted"].str("brush") != brush) continue;
              const auto w = node_world(E.scene(), c).t;
              if (w.x >= x0 && w.x <= x1 && w.z >= z0 && w.z <= z1 && seg_dist(pts, w.x, w.z) < radius) gone.push_back(c);
            }
          }
          for (NodeId id : gone) E.scene().remove(id);
          E.set_label("칠해 놓기: 지우기 " + std::to_string(gone.size()) + "개");
          Json r = Json::object();
          r.set("removed", double(gone.size()));
          return ok(std::move(r));
        }

        const double density = std::clamp(a.num("density", 4), 0.01, 100.0);
        const double spacing = 10.0 / std::sqrt(density);
        const uint32_t seed = uint32_t(a.num("seed", 1));
        const double jitter = a.num("scale_jitter", 0.25);
        const bool rotate = a.flag("rotate", true);
        // 이미 같은 붓으로 놓인 자리
        const NodeId layer = layer_node(true);
        std::vector<Pt> taken;
        for (NodeId c : E.scene().get(layer)->children) {
          const Node* n = E.scene().get(c);
          if (!n || n->components["painted"].str("brush") != brush) continue;
          const auto w = node_world(E.scene(), c).t;
          taken.push_back({w.x, w.z});
        }
        Json tree_json;
        if (source == "node") tree_json = E.scene().export_subtree(src);
        constexpr std::size_t kMaxPerStroke = 5000;
        std::vector<NodeId> made;
        const int64_t i0 = int64_t(std::floor(x0 / spacing)), i1 = int64_t(std::floor(x1 / spacing));
        const int64_t j0 = int64_t(std::floor(z0 / spacing)), j1 = int64_t(std::floor(z1 / spacing));
        if ((i1 - i0 + 1) * (j1 - j0 + 1) > 4000000) return err("획이 너무 넓다 (밀도를 낮추거나 반경을 줄이면 된다)");
        bool capped = false;
        for (int64_t j = j0; j <= j1 && !capped; ++j)
          for (int64_t i = i0; i <= i1; ++i) {
            const uint32_t h = hash3(i, j, seed * 2654435761u + 1u);
            const double x = (double(i) + 0.15 + 0.7 * unit(h)) * spacing;
            const double z = (double(j) + 0.15 + 0.7 * unit(hash3(j, i, h))) * spacing;
            if (seg_dist(pts, x, z) >= radius) continue;
            bool near = false;
            for (const Pt& p : taken)
              if (std::hypot(p.x - x, p.z - z) < spacing * 0.5) {
                near = true;
                break;
              }
            if (near) continue;
            if (made.size() >= kMaxPerStroke) {
              capped = true;
              break;
            }
            const uint32_t h2 = hash3(i ^ 0x5bd1e995, j, h);
            const double s = 1.0 + jitter * (2 * unit(h2) - 1);
            const double yaw = rotate ? r3(unit(h2 >> 7) * 360.0) : 0.0;
            const double y = ground(x, z);
            Json tr = schema_defaults(E.component_types_.at("transform").schema);
            tr.set("position", vec3(r3(x), r3(y), r3(z)));
            tr.set("rotation", vec3(0, yaw, 0));
            tr.set("scale", vec3(r3(s), r3(s), r3(s)));
            Json painted = Json::object();
            painted.set("brush", brush);
            NodeId id = 0;
            if (source == "node") {
              id = E.scene().import_subtree(tree_json, layer);
              if (!id) continue;
              Json t2 = tr;
              if (const Json& old = E.scene().get(id)->components["transform"]; old.is_obj() && old["scale"].is_arr()) {
                const auto& os = old["scale"].arr();
                if (os.size() == 3) t2.set("scale", vec3(r3(os[0].as_num() * s), r3(os[1].as_num() * s), r3(os[2].as_num() * s)));
              }
              E.scene().set_component(id, "transform", std::move(t2));
              E.scene().set_component(id, "painted", std::move(painted));
            } else {
              Json comps = Json::object();
              comps.set("transform", std::move(tr));
              comps.set("painted", std::move(painted));
              static const std::map<std::string, std::string> kNames = {
                  {"tree", "나무"}, {"bush", "덤불"}, {"rock", "바위"}, {"box", "상자"}};
              if (source == "tree") comps.set("mesh", mesh("cylinder", {0.35, 2.2, 0.35}, {0, 1.1, 0}, {0.36, 0.26, 0.18}));
              else if (source == "bush") comps.set("mesh", mesh("sphere", {1.6, 1.1, 1.6}, {0, 0.5, 0}, {0.22, 0.46, 0.2}));
              else if (source == "rock") comps.set("mesh", mesh("sphere", {1.3, 0.7, 1.0}, {0, 0.25, 0}, {0.5, 0.49, 0.47}));
              else comps.set("mesh", mesh("box", {1, 1, 1}, {0, 0.5, 0}, {0.7, 0.6, 0.45}));
              id = E.scene().create(kNames.at(source), layer, std::move(comps));
              if (id && source == "tree") {
                Json cc = Json::object();
                Json ctr = schema_defaults(E.component_types_.at("transform").schema);
                cc.set("transform", std::move(ctr));
                cc.set("mesh", mesh("cone", {2.4, 3.4, 2.4}, {0, 3.6, 0}, {0.18, 0.44, 0.2}));
                E.scene().create("잎", id, std::move(cc));
              }
            }
            if (!id) continue;
            made.push_back(id);
            taken.push_back({x, z});
          }
        E.set_label("칠해 놓기: " + std::to_string(made.size()) + "개");
        Json r = Json::object();
        Json ids = Json::array();
        for (NodeId id : made) ids.push(double(id));
        r.set("ids", std::move(ids));
        r.set("placed", double(made.size()));
        r.set("layer", double(layer));
        if (capped) r.set("capped", true);
        return ok(std::move(r));
      });
}

}  // namespace prism::editor
