// 메시 나누기·합치기·요소 편집 명령 (C1-8):
// mesh.separate(떨어진 덩어리·재질 슬롯마다), mesh.detach(고른 면 떼기), mesh.merge(재질은 슬롯으로), mesh.unmerge(원래 조각으로),
// mesh.batch(같은 셀·같은 재질끼리 묶어 그리기 줄이기), mesh.flip(법선 뒤집기), mesh.info, mesh.edit.elements, mesh.edit.move(점·선·면 옮기기).
// 메시 에셋은 바꾸지 않으므로 결과는 늘 새 에셋이고, 되돌리기는 노드의 mesh.asset만 되돌린다.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>

#include "editor_impl.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/simplify.hpp"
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

Json affine_json(const xf::Affine& a) {
  Json j = Json::array();
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) j.push(a.l.m[r][c]);
  j.push(a.t.x);
  j.push(a.t.y);
  j.push(a.t.z);
  return j;
}

xf::Affine affine_of(const Json& j) {
  xf::Affine a;
  if (!j.is_arr() || j.size() != 12) return a;
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) a.l.m[r][c] = j[size_t(r * 3 + c)].as_num();
  a.t = {j[9].as_num(), j[10].as_num(), j[11].as_num()};
  return a;
}

xf::Affine translate(DVec3 t) {
  xf::Affine a;
  a.t = t;
  return a;
}

DVec3 vec_of(const Json& j) { return {j[0].as_num(), j[1].as_num(), j[2].as_num()}; }

// 바닥 가운데 (그룹 만들기와 같은 피벗)
DVec3 bottom_center(const xf::Box& b) { return {b.center().x, b.lo.y, b.center().z}; }

std::string color_key(const MeshMaterial& m) {
  char buf[64];
  std::snprintf(buf, sizeof buf, "%.3f,%.3f,%.3f", double(m.color[0]), double(m.color[1]), double(m.color[2]));
  return std::string(buf) + "|" + m.texture;
}

// 노드의 슬롯마다 붙은 재질 에셋 id (없는 칸은 빈 글)
std::vector<std::string> slot_materials(const Node& n) {
  std::vector<std::string> out;
  if (const Json& list = n.components["mesh"]["materials"]; list.is_arr())
    for (const Json& j : list.arr()) out.push_back(j.is_str() ? j.as_str() : std::string());
  return out;
}

}  // namespace

bool Editor::Impl::edit_mesh(const Node& node, MeshData* out) const { return node_edit_mesh(node, out); }

Json Editor::Impl::mesh_component(const Node* like, const std::string& asset) const {
  Json m = like && like->components["mesh"].is_obj() ? like->components["mesh"] : schema_defaults(ed.component_types_.at("mesh").schema);
  static constexpr double kOne[3] = {1, 1, 1}, kZero[3] = {0, 0, 0};
  m.set("asset", asset);
  m.set("size", Json::numbers(std::begin(kOne), std::end(kOne)));
  m.set("offset", Json::numbers(std::begin(kZero), std::end(kZero)));
  if (!like) m.set("color", Json::numbers(std::begin(kOne), std::end(kOne)));
  return m;
}

NodeId Editor::Impl::merge_nodes(const std::vector<NodeId>& tops, const std::string& name, NodeId parent, int index, std::string* error) {
  Scene& sc = ed.scene();
  std::vector<NodeId> meshes;
  for (NodeId t : tops)
    for (NodeId id : sc.subtree(t)) {
      const Node* n = sc.get(id);
      if (n->components["light"].is_obj() || n->components["camera"].is_obj()) {
        *error = "광원·카메라가 들어 있어 합칠 수 없음: " + n->name;
        return 0;
      }
      if (n->components["mesh"].is_obj()) meshes.push_back(id);
    }
  if (meshes.size() < 2) {
    *error = "합칠 메시가 둘 이상 있어야 함";
    return 0;
  }
  xf::Box box;
  for (NodeId id : meshes) {
    const xf::Box b = node_world_bounds(sc, id);
    if (b.empty()) continue;
    box.add(b.lo);
    box.add(b.hi);
  }
  const xf::Affine w_new = translate(box.empty() ? node_world(sc, meshes[0]).t : bottom_center(box));
  const xf::Affine inv_new = xf::inverse(w_new);
  MeshAsset merged;
  merged.name = name;
  Json parts = Json::array();
  std::vector<std::string> tags;  // 합친 메시의 슬롯마다 붙을 재질 에셋
  for (NodeId id : meshes) {
    const Node* n = sc.get(id);
    MeshData d;
    if (!node_mesh(*n, &d)) {
      *error = "메시 에셋을 찾지 못함: " + n->name;
      return 0;
    }
    const xf::Affine rel = inv_new * node_world(sc, id);
    const std::vector<std::string> own = slot_materials(*n);
    const auto [first, count] = merged.data.append(d, rel, &own, &tags);
    Json p = Json::object();
    p.set("name", n->name);
    p.set("components", n->components);
    p.set("parent", double(n->parent));
    p.set("rel", affine_json(rel));
    p.set("first", double(first));
    p.set("count", double(count));
    parts.push(std::move(p));
  }
  while (!tags.empty() && tags.back().empty()) tags.pop_back();
  if (tags.size() > 256) {  // mesh.materials의 maxItems
    *error = "재질이 256가지를 넘어 합칠 수 없음 (" + std::to_string(tags.size()) + "가지). 나누어 합치면 됨";
    return 0;
  }
  merged.parts = std::move(parts);
  const std::string asset = add_asset(std::move(merged));
  for (NodeId t : tops) sc.remove(t);
  if (parent && !sc.has(parent)) parent = 0;
  const xf::Affine pw = parent ? node_world(sc, parent) : xf::Affine{};
  Json comps = Json::object();
  Json tr = schema_defaults(ed.component_types_.at("transform").schema);
  set_trs(tr, xf::decompose(xf::inverse(pw) * w_new));
  comps.set("transform", std::move(tr));
  Json mesh = mesh_component(nullptr, asset);
  if (!tags.empty()) {
    Json list = Json::array();
    for (std::string& t : tags) list.push(std::move(t));
    mesh.set("materials", std::move(list));
  }
  comps.set("mesh", std::move(mesh));
  const NodeId id = sc.create(name, parent, std::move(comps), index);
  if (!id) *error = "합친 노드를 만들지 못함";
  return id;
}

void Editor::Impl::register_mesh_commands() {
  Editor& E = ed;

  // 메시 노드만 (잠긴 것은 오류)
  auto mesh_nodes = [this, &E](const Json& a, std::string* error) {
    std::vector<NodeId> out;
    for (NodeId id : ids_or_selection(a))
      if (E.scene().get(id)->components["mesh"].is_obj()) out.push_back(id);
    if (out.empty()) *error = "메시 노드가 없음 (고른 것도 없음)";
    else if (auto name = first_locked(E.scene(), out); !name.empty()) {
      *error = "잠긴 노드는 바꿀 수 없음: " + name + " (자물쇠를 풀면 됨)";
      out.clear();
    }
    return out;
  };

  def("mesh.info", "메시 노드의 정점·삼각형·재질 슬롯·떨어진 덩어리 수, 합친 메시면 원래 조각 수",
      R"J({"type":"object","title":"메시 정보","x-readonly":true,"x-group":"mesh","x-context":["node"],"x-when":{"has":["mesh"]},"additionalProperties":false,
          "properties":{"id":{"type":"integer","minimum":1,"title":"노드 id (없으면 고른 것)"}}})J",
      [this, &E](const Json& a) -> Out {
        const NodeId id = a.has("id") ? NodeId(a.num("id", 0)) : (E.selection().empty() ? 0 : E.selection()[0]);
        const Node* n = E.scene().get(id);
        if (!n || !n->components["mesh"].is_obj()) return err("메시 노드가 아님");
        MeshData d;
        if (!edit_mesh(*n, &d)) return err("메시 에셋을 찾지 못함");
        d.normalize_subs();
        Json r = Json::object();
        r.set("vertices", double(d.positions.size()));
        r.set("triangles", double(d.triangles()));
        Json mats = Json::array();
        for (auto& m : d.materials) mats.push(m.name);
        r.set("materials", mats);
        r.set("slots", double(d.subs.size()));
        r.set("loose_parts", double(d.loose_parts().size()));
        const std::string asset = n->components["mesh"].str("asset");
        const MeshAsset* ma = asset.empty() ? nullptr : mesh_store().resolve(asset);
        r.set("asset", asset);
        r.set("merged_parts", double(ma && ma->parts.is_arr() ? ma->parts.size() : 0));
        return ok(std::move(r));
      });

  def("mesh.separate", "메시를 떨어진 덩어리마다(loose) 또는 재질 슬롯마다(material) 따로 노드로 나눈다. 첫 조각은 원래 노드에 남는다",
      R"J({"type":"object","title":"메시 나누기","x-group":"mesh","x-context":["node"],"x-when":{"has":["mesh"]},"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "by":{"type":"string","enum":["loose","material"],"default":"loose","title":"무엇으로 (떨어진 덩어리·재질)"},
                        "weld":{"type":"number","minimum":0,"maximum":1,"default":0.00001,"title":"같은 점으로 볼 거리(m)"}}})J",
      [this, &E, mesh_nodes](const Json& a) -> Out {
        std::string error;
        const auto ids = mesh_nodes(a, &error);
        if (ids.empty()) return err(error);
        Scene& sc = E.scene();
        const bool by_material = a.str("by", "loose") == "material";
        std::vector<NodeId> made;
        size_t pieces = 0, unchanged = 0;
        for (NodeId id : ids) {
          const Node* n = sc.get(id);
          MeshData d;
          if (!edit_mesh(*n, &d)) return err("메시 에셋을 찾지 못함: " + n->name);
          std::vector<std::vector<uint32_t>> parts;
          if (by_material)
            for (auto& [slot, tris] : d.material_parts()) parts.push_back(std::move(tris));
          else
            parts = d.loose_parts(a.num("weld", 1e-5));
          if (parts.size() < 2) {
            ++unchanged;
            continue;
          }
          const std::string base = n->name;
          const xf::Affine local = node_trs(*n).affine();
          const NodeId parent = n->parent;
          int index = sc.index_in_parent(id);
          for (size_t i = 0; i < parts.size(); ++i) {
            MeshData piece = d.subset(parts[i]);
            const DVec3 c = bottom_center(piece.bounds());
            piece.transform(translate(-c));
            MeshAsset ma;
            ma.name = base + (by_material && !piece.materials.empty() ? " " + piece.materials[0].name : "." + std::to_string(i + 1));
            ma.data = std::move(piece);
            const std::string asset_name = ma.name;
            const std::string asset = add_asset(std::move(ma));
            const Node* cur = sc.get(id);
            Json tr = cur->components["transform"];
            set_trs(tr, xf::decompose(local * translate(c)));
            if (i == 0) {
              sc.set_component(id, "transform", std::move(tr));
              sc.set_component(id, "mesh", mesh_component(sc.get(id), asset));
              continue;
            }
            Json comps = cur->components;
            comps.set("transform", std::move(tr));
            comps.set("mesh", mesh_component(cur, asset));
            const NodeId m = sc.create(asset_name, parent, std::move(comps), ++index);
            if (!m) return err("조각 노드를 만들지 못함");
            made.push_back(m);
          }
          pieces += parts.size();
        }
        if (!pieces) return err(by_material ? "재질 슬롯이 하나뿐이라 나눌 것이 없음" : "떨어진 덩어리가 하나뿐이라 나눌 것이 없음");
        std::vector<NodeId> sel = ids;
        sel.insert(sel.end(), made.begin(), made.end());
        E.set_selection(sel);
        E.set_label(std::string(by_material ? "재질별로 나누기: " : "덩어리별로 나누기: ") + std::to_string(pieces) + "조각");
        Json r = Json::object();
        r.set("pieces", double(pieces));
        r.set("made", ids_json(made));
        r.set("unchanged", double(unchanged));
        return ok(std::move(r));
      });

  def("mesh.detach", "메시에서 고른 면(삼각형 번호)만 떼어 새 노드로 만든다. 나머지는 원래 노드에 남는다",
      R"J({"type":"object","title":"면 떼어 내기","x-group":"mesh","x-context":["node"],"x-when":{"has":["mesh"]},"additionalProperties":false,"required":["faces"],
          "properties":{"id":{"type":"integer","minimum":1,"title":"노드 id (없으면 고른 것)"},
                        "faces":{"type":"array","items":{"type":"integer","minimum":0},"minItems":1,"title":"면(삼각형) 번호"},
                        "name":{"type":"string","maxLength":120,"title":"새 노드 이름"}}})J",
      [this, &E](const Json& a) -> Out {
        Scene& sc = E.scene();
        const NodeId id = a.has("id") ? NodeId(a.num("id", 0)) : (E.selection().empty() ? 0 : E.selection()[0]);
        const Node* n = sc.get(id);
        if (!n || !n->components["mesh"].is_obj()) return err("메시 노드가 아님");
        if (auto name = first_locked(sc, {id}); !name.empty()) return err("잠긴 노드는 바꿀 수 없음: " + name);
        MeshData d;
        if (!edit_mesh(*n, &d)) return err("메시 에셋을 찾지 못함");
        std::set<uint32_t> pick;
        for (size_t i = 0; i < a["faces"].size(); ++i) {
          const double f = a["faces"][i].as_num();
          if (f < 0 || f >= double(d.triangles())) return err("없는 면 번호: " + std::to_string(int64_t(f)));
          pick.insert(uint32_t(f));
        }
        std::vector<uint32_t> keep, take(pick.begin(), pick.end());
        for (uint32_t t = 0; t < d.triangles(); ++t)
          if (!pick.count(t)) keep.push_back(t);
        if (keep.empty()) return err("모든 면을 고르면 뗄 것이 없음 (노드를 복제하면 됨)");
        const xf::Affine local = node_trs(*n).affine();
        const std::string name = a.str("name", n->name + " 조각");
        // 남는 것
        MeshAsset rest;
        rest.name = n->name;
        rest.data = d.subset(keep);
        sc.set_component(id, "mesh", mesh_component(n, add_asset(std::move(rest))));
        // 뗀 것: 피벗을 바닥 가운데로
        MeshData piece = d.subset(take);
        const DVec3 c = bottom_center(piece.bounds());
        piece.transform(translate(-c));
        MeshAsset ma;
        ma.name = name;
        ma.data = std::move(piece);
        const Node* cur = sc.get(id);
        Json comps = cur->components;
        Json tr = cur->components["transform"];
        set_trs(tr, xf::decompose(local * translate(c)));
        comps.set("transform", std::move(tr));
        comps.set("mesh", mesh_component(cur, add_asset(std::move(ma))));
        const NodeId m = sc.create(name, cur->parent, std::move(comps), sc.index_in_parent(id) + 1);
        if (!m) return err("새 노드를 만들지 못함");
        E.set_selection({m});
        E.set_label("면 떼어 내기: " + std::to_string(take.size()) + "면");
        Json r = Json::object();
        r.set("id", double(m));
        r.set("faces", double(take.size()));
        r.set("left", double(keep.size()));
        return ok(std::move(r));
      });

  def("mesh.merge", "고른 메시 노드(아래 포함)를 메시 하나로 합친다. 재질은 슬롯으로 남고, 원래 조각 정보를 남겨 mesh.unmerge로 되돌린다",
      R"J({"type":"object","title":"메시 합치기","x-group":"mesh","x-context":["node"],"x-when":{"has":["mesh"],"in":"down","min":2},"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "name":{"type":"string","minLength":1,"maxLength":120,"title":"합친 노드 이름"}}})J",
      [this, &E](const Json& a) -> Out {
        Scene& sc = E.scene();
        auto tops = sc.top_level(ids_or_selection(a));
        if (tops.size() < 1) return err("합칠 노드가 없음 (고른 것도 없음)");
        std::vector<NodeId> all;
        for (NodeId t : tops)
          for (NodeId s : sc.subtree(t)) all.push_back(s);
        if (auto name = first_locked(sc, all); !name.empty()) return err("잠긴 노드는 합칠 수 없음: " + name);
        std::sort(tops.begin(), tops.end(), [&](NodeId x, NodeId y) {
          const Node* nx = sc.get(x);
          const Node* ny = sc.get(y);
          if (nx->parent != ny->parent) return x < y;
          return sc.index_in_parent(x) < sc.index_in_parent(y);
        });
        const NodeId parent = sc.get(tops[0])->parent;
        bool same = true;
        for (NodeId t : tops) same = same && sc.get(t)->parent == parent;
        const int index = same ? sc.index_in_parent(tops[0]) : -1;
        const std::string name = a.str("name", sc.get(tops[0])->name + " 합침");
        std::string error;
        const NodeId id = merge_nodes(tops, name, same ? parent : 0, index, &error);
        if (!id) return err(error);
        E.prune_selection();
        E.set_selection({id});
        const MeshAsset* ma = mesh_store().get(sc.get(id)->components["mesh"].str("asset"));
        E.set_label("메시 합치기: " + std::to_string(ma->parts.size()) + "개");
        Json r = Json::object();
        r.set("id", double(id));
        r.set("parts", double(ma->parts.size()));
        r.set("slots", double(ma->data.subs.size()));
        r.set("triangles", double(ma->data.triangles()));
        return ok(std::move(r));
      });

  def("mesh.unmerge", "합친 메시를 합치기 전의 노드들로 되돌린다 (합친 뒤 옮긴 만큼 같이 옮긴다)",
      R"J({"type":"object","title":"합친 것 풀기","x-group":"mesh","x-context":["node"],"x-when":{"merged":true},"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}}}})J",
      [this, &E](const Json& a) -> Out {
        Scene& sc = E.scene();
        std::vector<NodeId> made;
        size_t done = 0;
        for (NodeId id : sc.top_level(ids_or_selection(a))) {
          const Node* n = sc.get(id);
          const std::string asset = n->components["mesh"].str("asset");
          const MeshAsset* ma = asset.empty() ? nullptr : mesh_store().resolve(asset);
          if (!ma || !ma->parts.is_arr() || ma->parts.size() == 0) continue;
          if (auto name = first_locked(sc, sc.subtree(id)); !name.empty()) return err("잠긴 노드는 풀 수 없음: " + name);
          const xf::Affine w = node_world(sc, id);
          const NodeId own_parent = n->parent;
          int index = sc.index_in_parent(id);
          const Json parts = ma->parts;  // 지우기 전에 복사
          sc.remove(id);
          for (size_t i = 0; i < parts.size(); ++i) {
            const Json& p = parts[i];
            NodeId parent = NodeId(p.num("parent", 0));
            if (parent && !sc.has(parent)) parent = own_parent;
            const xf::Affine pw = parent ? node_world(sc, parent) : xf::Affine{};
            Json comps = p["components"].is_obj() ? p["components"] : Json::object();
            Json tr = comps["transform"].is_obj() ? comps["transform"] : schema_defaults(E.component_types_.at("transform").schema);
            set_trs(tr, xf::decompose(xf::inverse(pw) * w * affine_of(p["rel"])));
            comps.set("transform", std::move(tr));
            const NodeId m = sc.create(p.str("name", "조각"), parent, std::move(comps), parent == own_parent ? index++ : -1);
            if (!m) return err("조각을 만들지 못함");
            made.push_back(m);
          }
          ++done;
        }
        if (!done) return err("합친 메시가 아님 (mesh.merge로 만든 노드만 풀 수 있음)");
        E.prune_selection();
        E.set_selection(made);
        E.set_label("합친 것 풀기: " + std::to_string(made.size()) + "개");
        Json r = Json::object();
        r.set("made", ids_json(made));
        return ok(std::move(r));
      });

  def("mesh.batch",
      "같은 셀·같은 재질(색·그림)의 메시를 하나로 합쳐 그리기 횟수를 줄인다. 자식 없는 보이는 메시만, 원래 조각은 mesh.unmerge로 되돌린다. dry_run이면 계획만",
      R"J({"type":"object","title":"셀·재질로 묶기","x-group":"mesh","additionalProperties":false,
          "properties":{"scope":{"type":"string","enum":["scene","selection","cell"],"default":"scene","title":"어디서"},
                        "cell":{"type":"string","pattern":"^-?[0-9]+_-?[0-9]+$","title":"셀 (scope가 cell일 때)"},
                        "min":{"type":"integer","minimum":2,"default":2,"title":"이만큼 모여야 묶기"},
                        "dry_run":{"type":"boolean","default":false,"title":"계획만 보기"}}})J",
      [this, &E](const Json& a) -> Out {
        Scene& sc = E.scene();
        const std::string scope = a.str("scope", "scene");
        std::set<NodeId> within;
        if (scope == "selection") {
          for (NodeId t : sc.top_level(E.selection()))
            for (NodeId s : sc.subtree(t)) within.insert(s);
          if (within.empty()) return err("고른 것이 없음");
        }
        const std::string only_cell = a.str("cell");
        if (scope == "cell" && only_cell.empty()) return err("셀을 정해야 함 (예: 0_0)");
        // 그리기 횟수: 보이는 메시 노드의 재질 슬롯 수
        auto draw_calls = [&sc]() {
          size_t n = 0;
          for (auto& [id, node] : sc.nodes()) {
            if (!node.components["mesh"].is_obj() || (effective_flags(sc, id).hidden)) continue;
            const std::string asset = node.components["mesh"].str("asset");
            const MeshAsset* ma = asset.empty() ? nullptr : mesh_store().resolve(asset);
            n += ma ? std::max<size_t>(1, ma->data.subs.size()) : 1;
          }
          return n;
        };
        std::map<std::string, std::vector<NodeId>> groups;
        std::map<std::string, std::string> group_name;
        for (auto& [id, node] : sc.nodes()) {
          if (!node.components["mesh"].is_obj() || !node.children.empty()) continue;
          if (scope == "selection" && !within.count(id)) continue;
          const NodeFlags f = effective_flags(sc, id);
          if (f.hidden || f.locked) continue;
          MeshData d;
          if (!node_mesh(node, &d)) continue;
          d.normalize_subs();
          if (d.materials.size() != 1) continue;  // 여러 재질은 이미 슬롯으로 한 번에 그린다
          const std::string cell = node_cell(sc, id, E.world_origin).str();
          if (scope == "cell" && cell != only_cell) continue;
          const std::vector<std::string> own = slot_materials(node);
          const std::string key = cell + "#" + color_key(d.materials[0]) + "#" + (own.empty() ? std::string() : own[0]);
          groups[key].push_back(id);
          if (!group_name.count(key)) group_name[key] = "묶음 " + cell + " " + d.materials[0].name;
        }
        const size_t min_count = size_t(a.num("min", 2));
        const size_t before = draw_calls();
        Json plan = Json::array();
        size_t merged_nodes = 0, merged_groups = 0;
        for (auto& [key, ids] : groups) {
          if (ids.size() < min_count) continue;
          Json g = Json::object();
          g.set("name", group_name[key]);
          g.set("nodes", double(ids.size()));
          merged_nodes += ids.size();
          ++merged_groups;
          if (!a.flag("dry_run", false)) {
            std::string error;
            const NodeId id = merge_nodes(ids, group_name[key], 0, -1, &error);
            if (!id) return err(error);
            g.set("id", double(id));
          }
          plan.push(std::move(g));
        }
        Json r = Json::object();
        r.set("groups", plan);
        r.set("draw_calls_before", double(before));
        if (a.flag("dry_run", false)) {
          r.set("draw_calls_after", double(before - merged_nodes + merged_groups));
          return ok(std::move(r));
        }
        if (!merged_groups) return err("같은 셀·같은 재질로 묶을 메시가 없음");
        E.prune_selection();
        r.set("draw_calls_after", double(draw_calls()));
        E.set_label("셀·재질로 묶기: " + std::to_string(merged_nodes) + "개 → " + std::to_string(merged_groups) + "개");
        return ok(std::move(r));
      });

  def("mesh.lod.generate", "메시를 줄인 LOD 단계를 만들고 바꿀 거리를 정한다 (노드 lod 성분). 단계마다 남는 삼각형 수를 돌려준다",
      R"J({"type":"object","title":"LOD 단계 만들기","x-group":"mesh","x-context":["node"],"x-when":{"has":["mesh"]},"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}},
                        "levels":{"type":"array","minItems":1,"maxItems":4,"title":"단계",
                          "default":[{"ratio":0.5,"distance":30},{"ratio":0.25,"distance":80}],
                          "items":{"type":"object","additionalProperties":false,"required":["ratio","distance"],
                            "properties":{"ratio":{"type":"number","minimum":0.001,"maximum":1,"title":"삼각형 비율"},
                                          "distance":{"type":"number","minimum":0,"maximum":100000,"title":"거리(m)"}}}},
                        "remove":{"type":"boolean","default":false,"title":"LOD 단계 지우기"}}})J",
      [&E, mesh_nodes](const Json& a) -> Out {
        std::string error;
        const auto ids = mesh_nodes(a, &error);
        if (ids.empty()) return err(error);
        Scene& sc = E.scene();
        Json levels = Json::array();
        if (a.has("levels")) {
          // 거리 순으로 (가까운 단계부터)
          std::vector<std::pair<double, double>> v;
          for (size_t i = 0; i < a["levels"].size(); ++i) v.push_back({a["levels"][i].num("distance", 0), a["levels"][i].num("ratio", 1)});
          std::stable_sort(v.begin(), v.end());
          for (auto& [d, r] : v) {
            Json l = Json::object();
            l.set("ratio", r);
            l.set("distance", d);
            levels.push(l);
          }
        } else {
          for (auto [r, d] : {std::pair{0.5, 30.0}, std::pair{0.25, 80.0}}) {
            Json l = Json::object();
            l.set("ratio", r);
            l.set("distance", d);
            levels.push(l);
          }
        }
        const bool remove = a.flag("remove", false);
        Json out = Json::array();
        for (NodeId id : ids) {
          const Node* n = sc.get(id);
          const std::string shape = node_shape(*n);
          if (remove) {
            if (n->components["lod"].is_obj()) sc.remove_component(id, "lod");
            continue;
          }
          Json comp = Json::object();
          comp.set("levels", levels);
          sc.set_component(id, "lod", comp);
          Json r = Json::object();
          r.set("id", double(id));
          Json tris = Json::array();
          tris.push(double(primitive(shape).positions.size() / 3));
          for (size_t i = 0; i < levels.size(); ++i)
            tris.push(double(lod_primitive(shape, levels[i].num("ratio", 1)).positions.size() / 3));
          r.set("triangles", tris);
          out.push(r);
        }
        E.set_label(remove ? "LOD 단계 지우기" : "LOD 단계 만들기: " + std::to_string(ids.size()) + "개");
        Json r = Json::object();
        r.set("nodes", out);
        r.set("levels", levels);
        return ok(std::move(r));
      });

  def("mesh.flip", "메시의 면 방향(법선)을 뒤집는다",
      R"J({"type":"object","title":"법선 뒤집기","x-group":"mesh","x-context":["node"],"x-when":{"has":["mesh"]},"additionalProperties":false,
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1}}}})J",
      [this, &E, mesh_nodes](const Json& a) -> Out {
        std::string error;
        const auto ids = mesh_nodes(a, &error);
        if (ids.empty()) return err(error);
        Scene& sc = E.scene();
        for (NodeId id : ids) {
          const Node* n = sc.get(id);
          MeshAsset ma;
          if (!edit_mesh(*n, &ma.data)) return err("메시 에셋을 찾지 못함: " + n->name);
          ma.data.flip();
          ma.name = n->name;
          sc.set_component(id, "mesh", mesh_component(n, add_asset(std::move(ma))));
        }
        E.set_label("법선 뒤집기: " + std::to_string(ids.size()) + "개");
        Json r = Json::object();
        r.set("ids", ids_json(ids));
        return ok(std::move(r));
      });

  def("mesh.edit.elements", "요소 편집용 점·선·면 목록 (월드 좌표). 같은 자리 정점은 점 하나다. 번호는 mesh.edit.move·mesh.detach가 쓴다",
      R"J({"type":"object","title":"메시 요소","x-readonly":true,"x-group":"mesh","additionalProperties":false,
          "properties":{"id":{"type":"integer","minimum":1,"title":"노드 id (없으면 고른 것)"},
                        "limit":{"type":"integer","minimum":1,"maximum":200000,"default":20000,"title":"최대 개수"}}})J",
      [this, &E](const Json& a) -> Out {
        const NodeId id = a.has("id") ? NodeId(a.num("id", 0)) : (E.selection().empty() ? 0 : E.selection()[0]);
        const Node* n = E.scene().get(id);
        if (!n || !n->components["mesh"].is_obj()) return err("메시 노드가 아님");
        MeshData d;
        if (!edit_mesh(*n, &d)) return err("메시 에셋을 찾지 못함");
        const MeshTopology t = mesh_topology(d);
        const size_t limit = size_t(a.num("limit", 20000));
        const xf::Affine w = node_world(E.scene(), id);
        Json verts = Json::array(), edges = Json::array(), faces = Json::array();
        for (size_t i = 0; i < t.verts.size() && i < limit; ++i) {
          const DVec3 p = w.point(t.verts[i]);
          const double xyz[3] = {p.x, p.y, p.z};
          verts.push(Json::numbers(std::begin(xyz), std::end(xyz)));
        }
        for (size_t i = 0; i < t.edges.size() && i < limit; ++i) {
          const double e[2] = {double(t.edges[i][0]), double(t.edges[i][1])};
          edges.push(Json::numbers(std::begin(e), std::end(e)));
        }
        for (size_t i = 0; i < t.faces.size() && i < limit; ++i) {
          const double f[3] = {double(t.faces[i][0]), double(t.faces[i][1]), double(t.faces[i][2])};
          faces.push(Json::numbers(std::begin(f), std::end(f)));
        }
        Json r = Json::object();
        r.set("vertices", verts);
        r.set("edges", edges);
        r.set("faces", faces);
        r.set("truncated", t.verts.size() > limit || t.edges.size() > limit || t.faces.size() > limit);
        return ok(std::move(r));
      });

  def("mesh.edit.move", "메시의 점·선·면(mesh.edit.elements 번호)을 offset(월드 m)만큼 옮긴다. 같은 자리 정점은 같이 움직인다",
      R"J({"type":"object","title":"요소 옮기기","x-group":"mesh","additionalProperties":false,"required":["mode","elements","offset"],
          "properties":{"id":{"type":"integer","minimum":1,"title":"노드 id (없으면 고른 것)"},
                        "mode":{"type":"string","enum":["vertex","edge","face"],"title":"요소 (점·선·면)"},
                        "elements":{"type":"array","items":{"type":"integer","minimum":0},"minItems":1,"title":"번호"},
                        "offset":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"옮길 거리(월드, m)","x-unit":"length"}}})J",
      [this, &E](const Json& a) -> Out {
        Scene& sc = E.scene();
        const NodeId id = a.has("id") ? NodeId(a.num("id", 0)) : (E.selection().empty() ? 0 : E.selection()[0]);
        const Node* n = sc.get(id);
        if (!n || !n->components["mesh"].is_obj()) return err("메시 노드가 아님");
        if (auto name = first_locked(sc, {id}); !name.empty()) return err("잠긴 노드는 바꿀 수 없음: " + name);
        MeshAsset ma;
        if (!edit_mesh(*n, &ma.data)) return err("메시 에셋을 찾지 못함");
        const MeshTopology t = mesh_topology(ma.data);
        const std::string mode = a.str("mode");
        const size_t count = mode == "vertex" ? t.verts.size() : mode == "edge" ? t.edges.size() : t.faces.size();
        std::vector<uint32_t> elems;
        for (size_t i = 0; i < a["elements"].size(); ++i) {
          const double e = a["elements"][i].as_num();
          if (e < 0 || e >= double(count)) return err("없는 번호: " + std::to_string(int64_t(e)));
          elems.push_back(uint32_t(e));
        }
        const auto points = t.points_of(mode, elems);
        const std::set<uint32_t> moving(points.begin(), points.end());
        const DVec3 d = xf::inverse(node_world(sc, id)).vector(vec_of(a["offset"]));
        for (size_t i = 0; i < ma.data.positions.size(); ++i) {
          if (!moving.count(t.vert_of[i])) continue;
          auto& p = ma.data.positions[i];
          p = {float(double(p[0]) + d.x), float(double(p[1]) + d.y), float(double(p[2]) + d.z)};
        }
        ma.data.compute_normals();
        ma.name = n->name;
        sc.set_component(id, "mesh", mesh_component(n, add_asset(std::move(ma))));
        static const std::map<std::string, std::string> kWords = {{"vertex", "점"}, {"edge", "선"}, {"face", "면"}};
        E.set_label(kWords.at(mode) + " " + std::to_string(elems.size()) + "개 옮기기");
        Json r = Json::object();
        r.set("points", double(points.size()));
        return ok(std::move(r));
      });
}

}  // namespace prism::editor
