// 재질 명령 (C2b, 199·200·202·203): 재질 에셋 만들기·읽기·고치기(되돌리기 됨), 노드·면에 입히기, 메시 슬롯 목록.
// 재질은 작업 폴더의 assets에 .pmat으로 남는다. 노드는 mesh.materials[슬롯]에 재질 id를 적는다.
// 고치면 창고 revision이 늘어 그리개가 다음 프레임에 바로 다시 그린다. 밖에서 파일을 고치면 material.poll이 다시 읽는다.
#include <algorithm>
#include <cmath>
#include <set>

#include "editor_impl.hpp"
#include "prism/editor/acoustics.hpp"
#include "prism/editor/decal.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/material.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/state.hpp"

namespace prism::editor {
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

// 재질 칸 스키마 (만들기·고치기가 같이 쓴다)
constexpr const char* kMaterialProps = R"J(
  "name":{"type":"string","minLength":1,"maxLength":120,"title":"이름"},
  "base_color":{"type":"array","items":{"type":"number","minimum":0,"maximum":1},"minItems":3,"maxItems":3,"title":"바탕색","x-widget":"color"},
  "roughness":{"type":"number","minimum":0,"maximum":1,"title":"거칠기 (그림이 있으면 그 값에 곱함)"},
  "metallic":{"type":"number","minimum":0,"maximum":1,"title":"금속도 (그림이 있으면 그 값에 곱함)"},
  "emissive":{"type":"array","items":{"type":"number","minimum":0,"maximum":1},"minItems":3,"maxItems":3,"title":"빛 색","x-widget":"color"},
  "emissive_strength":{"type":"number","minimum":0,"maximum":100000,"title":"빛 세기"},
  "base_map":{"type":"string","maxLength":1000,"title":"바탕색 그림 파일","x-widget":"file"},
  "normal_map":{"type":"string","maxLength":1000,"title":"법선 그림 파일","x-widget":"file"},
  "normal_strength":{"type":"number","minimum":0,"maximum":4,"title":"법선 세기"},
  "roughness_map":{"type":"string","maxLength":1000,"title":"거칠기 그림 파일 (G 채널. glTF ORM·ARM처럼 묶은 그림이면 세 칸에 같은 파일)","x-widget":"file"},
  "metallic_map":{"type":"string","maxLength":1000,"title":"금속도 그림 파일 (B 채널)","x-widget":"file"},
  "ao_map":{"type":"string","maxLength":1000,"title":"가림(AO) 그림 파일 (R 채널. 둘레 빛에만 곱함)","x-widget":"file"},
  "ao_strength":{"type":"number","minimum":0,"maximum":1,"title":"가림 그림 세기"},
  "uv_scale":{"type":"array","items":{"type":"number","exclusiveMinimum":0,"maximum":1000},"minItems":2,"maxItems":2,"title":"되풀이 (가로·세로)"},
  "alpha_mode":{"type":"string","enum":["opaque","cutout","blend"],"title":"비침 (불투명, 오려 내기, 반투명)"},
  "opacity":{"type":"number","minimum":0,"maximum":1,"title":"불투명도 (반투명일 때 바탕색 그림 알파에 곱함. 불투명한 재질을 1보다 낮추면 반투명이 됨)"},
  "alpha_cutoff":{"type":"number","minimum":0,"maximum":1,"title":"오려 내기 문턱 (바탕색 그림 알파가 이보다 작으면 안 그림, 0 끔)"},
  "transmission":{"type":"number","minimum":0,"maximum":1,"title":"빛 투과 (유리: 0 불투명, 1 맑음. 지나간 빛에 바탕색을 곱함)"},
  "ior":{"type":"number","minimum":1,"maximum":2.5,"title":"굴절률 (유리 1.5, 물 1.33)"},
  "thin":{"type":"boolean","title":"얇은 유리 (창유리처럼 안 꺾임. 끄면 속이 찬 덩어리로 굴절)"})J";

// 노드 메시의 슬롯 수와 이름 (기본 도형은 슬롯 하나)
std::vector<std::pair<std::string, uint32_t>> slot_names(const Node& n) {
  std::vector<std::pair<std::string, uint32_t>> out;  // 이름, 삼각형 수
  const std::string asset = n.components["mesh"].str("asset");
  if (const MeshAsset* a = asset.empty() ? nullptr : mesh_store().resolve(asset)) {
    MeshData d = a->data;
    d.normalize_subs();
    out.resize(std::max<size_t>(d.materials.size(), 1));
    for (size_t i = 0; i < d.materials.size(); ++i) out[i].first = d.materials[i].name;
    for (const MeshData::Sub& s : d.subs)
      if (s.material < out.size()) out[s.material].second += s.count / 3;
    for (size_t i = 0; i < out.size(); ++i)
      if (out[i].first.empty()) out[i].first = "슬롯 " + std::to_string(i);
    return out;
  }
  out.push_back({n.components["mesh"].str("shape", "box"), uint32_t(primitive(node_shape(n)).positions.size() / 3)});
  return out;
}

}  // namespace

void Editor::Impl::register_material_commands() {
  Editor& E = ed;

  auto save = [this, &E](const Material& m) {
    const std::string dir = library_dir();
    if (dir.empty()) return;
    std::string error;
    if (!material_store().save(m, dir, &error)) E.notify("warn", "재질을 저장하지 못함: " + error, "material");
  };

  // ---------------- 되돌리기용 날것 ----------------
  def("material.state", "모든 재질 값 (되돌리기용 날것). 폴더의 재질을 모두 읽어 둔다",
      R"J({"type":"object","title":"재질 상태 읽기","x-readonly":true,"x-group":"material","additionalProperties":false,"properties":{}})J",
      [this](const Json&) -> Out {
        library_dir();
        for (auto& [id, path] : std::map<std::string, std::string, std::less<>>(material_store().files()))
          material_store().resolve(id);
        Json all = Json::object();
        for (const std::string& id : material_store().ids())
          if (const Material* m = material_store().get(id)) {
            Json j = material_json(*m);
            j.erase("version");
            all.set(id, std::move(j));
          }
        Json r = Json::object();
        r.set("materials", std::move(all));
        return ok(std::move(r));
      });
  def("material.restore", "재질 값을 통째로 쓴다 (되돌리기용 날것, 기록 안 함). 준 재질만 바꾼다",
      R"J({"type":"object","title":"재질 상태 쓰기","x-ui":"none","x-ui-why":"되돌리기 기록이 쓰는 날것 명령","x-history":false,"x-group":"material","additionalProperties":false,
          "required":["materials"],"properties":{"materials":{"type":"object"}}})J",
      [save](const Json& a) -> Out {
        for (auto& [id, j] : a["materials"].obj()) {
          Material m;
          if (const Material* cur = material_store().resolve(id)) m = *cur;
          m.id = id;
          apply_material_json(m, j);
          save(*material_store().put(std::move(m)));
        }
        return ok();
      });

  // ---------------- 만들기·읽기·고치기 ----------------
  def("material.create",
      "새 재질 에셋을 만든다 (작업 폴더 assets에 .pmat). from을 주면 그 재질을 복사하고, 준 칸으로 바꾼다. node를 주면 그 노드 메시 색·거칠기·금속도에서 시작한다",
      (std::string(R"J({"type":"object","title":"새 재질","x-history":false,"x-group":"material","additionalProperties":false,"properties":{
          "from":{"type":"string","maxLength":64,"title":"복사할 재질","x-asset":"material"},
          "node":{"type":"integer","minimum":1,"title":"값을 가져올 노드"},)J") +
       kMaterialProps + ",\"acoustic\":" + acoustics::overrides_schema() + "}}")
          .c_str(),
      [&E, save](const Json& a) -> Out {
        Material m;
        if (a.has("from")) {
          const Material* src = material_store().resolve(a.str("from"));
          if (!src) return err("없는 재질: " + a.str("from"));
          m = *src;
          m.id.clear();
          m.version = 1;
          m.name += " 복사";
        } else if (a.has("node")) {
          const Node* n = E.scene().get(NodeId(a.num("node", 0)));
          if (!n || !n->components["mesh"].is_obj()) return err("메시 노드가 아님");
          Json j = n->components["mesh"];
          j.set("base_color", j["color"]);
          apply_material_json(m, j);
          m.name = n->name + " 재질";
        }
        if (m.name.empty()) m.name = "새 재질";
        apply_material_json(m, a);
        const Material* put = material_store().put(std::move(m));
        save(*put);
        Json r = material_json(*put);
        r.set("path", material_store().path_of(put->id));
        return ok(std::move(r));
      });

  def("material.get", "재질 값 하나 (그림 파일의 실제 경로와 쓰는 노드 수도)",
      R"J({"type":"object","title":"재질 보기","x-readonly":true,"x-group":"material","additionalProperties":false,"required":["id"],
          "properties":{"id":{"type":"string","minLength":1,"maxLength":64,"title":"재질","x-asset":"material"}}})J",
      [&E](const Json& a) -> Out {
        const Material* m = material_store().resolve(a.str("id"));
        if (!m) return err("없는 재질: " + a.str("id"));
        Json r = material_json(*m);
        r.set("path", material_store().path_of(m->id));
        Material copy = *m;
        for (size_t i = 0; i < Material::kMapKeys.size(); ++i)
          r.set(std::string(Material::kMapKeys[i]) + "_file", material_store().resolve_map(*m, *copy.maps()[i]));
        size_t uses = 0;
        for (auto& [id, n] : E.scene().nodes()) {
          if (n.components["decal"].str("material") == m->id) {
            ++uses;
            continue;
          }
          const Json& mats = n.components["mesh"]["materials"];
          if (mats.is_arr())
            for (auto& x : mats.arr())
              if (x.is_str() && x.as_str() == m->id) {
                ++uses;
                break;
              }
        }
        r.set("nodes", double(uses));
        return ok(std::move(r));
      });

  def("material.set", "재질 값을 바꾼다 (준 칸만). 그 재질을 쓰는 모든 곳이 바로 바뀐다. 되돌릴 수 있다",
      (std::string(R"J({"type":"object","title":"재질 바꾸기","x-group":"material","x-undo":{"read":"material.state","write":"material.restore"},
          "additionalProperties":false,"required":["id"],"properties":{
          "id":{"type":"string","minLength":1,"maxLength":64,"title":"재질","x-asset":"material"},)J") +
       kMaterialProps + ",\"acoustic\":" + acoustics::overrides_schema() + "}}")
          .c_str(),
      [&E, save](const Json& a) -> Out {
        const Material* cur = material_store().resolve(a.str("id"));
        if (!cur) return err("없는 재질: " + a.str("id"));
        Material m = *cur;
        apply_material_json(m, a, true);
        const Material* put = material_store().put(std::move(m));
        save(*put);
        E.set_label("재질 바꾸기: " + put->name);
        return ok(material_json(*put));
      });

  def("material.poll", "밖에서 고친 재질 파일을 다시 읽는다 (그리개가 자주 부른다). 다시 읽은 재질 id",
      R"J({"type":"object","title":"재질 파일 다시 읽기","x-readonly":true,"x-group":"material","additionalProperties":false,"properties":{}})J",
      [](const Json&) -> Out {
        Json ids = Json::array();
        for (const std::string& id : material_store().poll()) ids.push(id);
        Json r = Json::object();
        r.set("reloaded", std::move(ids));
        return ok(std::move(r));
      });

  // ---------------- 입히기와 슬롯 ----------------
  def("material.assign",
      "재질을 노드에 입힌다. slot을 주면 그 슬롯만(면 하나에 놓으면 그 면의 슬롯), 없으면 모든 슬롯. material이 빈 글이면 메시 자체 색으로 되돌린다",
      R"J({"type":"object","title":"재질 입히기","x-group":"material","x-context":["node"],"x-when":{"has":["mesh"]},"additionalProperties":false,"required":["material"],
          "properties":{"ids":{"type":"array","items":{"type":"integer","minimum":1},"title":"노드 (없으면 고른 것)"},
                        "material":{"type":"string","maxLength":64,"title":"재질 (빈 글은 빼기)","x-asset":"material"},
                        "slot":{"type":"integer","minimum":0,"maximum":255,"title":"슬롯 (없으면 모두)"}}})J",
      [this, &E](const Json& a) -> Out {
        const std::string mat = a.str("material");
        const Material* m = mat.empty() ? nullptr : material_store().resolve(mat);
        if (!mat.empty() && !m) return err("없는 재질: " + mat);
        std::vector<NodeId> ids;
        for (NodeId id : ids_or_selection(a))
          if (E.scene().get(id)->components["mesh"].is_obj()) ids.push_back(id);
        if (ids.empty()) return err("메시 노드가 없음 (고른 것도 없음)");
        if (auto name = first_locked(E.scene(), ids); !name.empty()) return err("잠긴 노드는 바꿀 수 없음: " + name);
        Scene& sc = E.scene();
        for (NodeId id : ids) {
          const Node* n = sc.get(id);
          const size_t slots = slot_names(*n).size();
          Json mesh = n->components["mesh"];
          Json list = mesh["materials"].is_arr() ? mesh["materials"] : Json::array();
          std::vector<std::string> v;
          for (auto& x : list.arr()) v.push_back(x.is_str() ? x.as_str() : std::string());
          if (a.has("slot")) {
            const size_t s = size_t(a.num("slot", 0));
            if (s >= slots) return err(n->name + ": 슬롯 " + std::to_string(s) + "이 없음 (슬롯 " + std::to_string(slots) + "개)");
            if (v.size() <= s) v.resize(s + 1);
            v[s] = mat;
          } else {
            v.assign(slots, mat);
          }
          while (!v.empty() && v.back().empty()) v.pop_back();
          Json out = Json::array();
          for (auto& x : v) out.push(x);
          mesh.set("materials", std::move(out));
          sc.set_component(id, "mesh", std::move(mesh));
        }
        E.set_label(m ? "재질 입히기: " + m->name : std::string("재질 빼기"));
        Json r = Json::object();
        r.set("nodes", double(ids.size()));
        return ok(std::move(r));
      });

  def("material.slots", "메시 노드의 재질 슬롯 목록: 슬롯마다 이름, 삼각형 수, 입힌 재질 (없으면 메시 자체 색)",
      R"J({"type":"object","title":"재질 슬롯","x-readonly":true,"x-group":"material","x-context":["node"],"x-when":{"has":["mesh"]},"additionalProperties":false,
          "properties":{"id":{"type":"integer","minimum":1,"title":"노드 id (없으면 고른 것)"}}})J",
      [&E](const Json& a) -> Out {
        const NodeId id = a.has("id") ? NodeId(a.num("id", 0)) : (E.selection().empty() ? 0 : E.selection()[0]);
        const Node* n = E.scene().get(id);
        if (!n || !n->components["mesh"].is_obj()) return err("메시 노드가 아님");
        Json list = Json::array();
        const auto names = slot_names(*n);
        for (size_t i = 0; i < names.size(); ++i) {
          Json s = Json::object();
          s.set("slot", double(i));
          s.set("name", names[i].first);
          s.set("triangles", double(names[i].second));
          const std::string mid = slot_material(n->components["mesh"], uint32_t(i));
          s.set("material", mid);
          const Material* m = mid.empty() ? nullptr : material_store().resolve(mid);
          s.set("material_name", m ? m->name : std::string());
          if (!mid.empty() && !m) s.set("missing", true);
          list.push(std::move(s));
        }
        Json r = Json::object();
        r.set("id", double(id));
        r.set("slots", std::move(list));
        return ok(std::move(r));
      });

  def("material.drop",
      "화면에서 재질을 끌어 놓은 자리의 노드에 입힌다. face가 참이면 맞은 면의 슬롯만, 아니면 노드 전체. origin·direction은 월드 광선",
      R"J({"type":"object","title":"재질 끌어 놓기","x-group":"material","additionalProperties":false,"required":["material","origin","direction"],
          "properties":{"material":{"type":"string","minLength":1,"maxLength":64,"title":"재질","x-asset":"material"},
                        "origin":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"광선 시작"},
                        "direction":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"광선 방향"},
                        "face":{"type":"boolean","default":false,"title":"면 하나만"}}})J",
      [&E](const Json& a) -> Out {
        xf::Ray ray;
        ray.origin = {a["origin"][0].as_num(), a["origin"][1].as_num(), a["origin"][2].as_num()};
        ray.dir = xf::normalize(DVec3{a["direction"][0].as_num(), a["direction"][1].as_num(), a["direction"][2].as_num()});
        const Hit h = pick(E.scene(), ray, [&](const Node& n) { return n.components["mesh"].is_obj() && !effective_flags(E.scene(), n.id).hidden; });
        if (!h.id) return err("놓은 자리에 메시가 없음");
        Json args = Json::object();
        Json ids = Json::array();
        ids.push(double(h.id));
        args.set("ids", std::move(ids));
        args.set("material", a.str("material"));
        if (a.flag("face", false)) args.set("slot", double(h.slot));
        std::string error;
        Json r = E.run("material.assign", args, "", &error);
        if (!error.empty()) return err(error);
        r.set("node", double(h.id));
        r.set("slot", double(h.slot));
        return ok(std::move(r));
      });

  // 데칼 (204): 광선이 맞은 표면(메시, 없으면 땅)이나 주어진 자리에 데칼 노드를 만든다.
  def("decal.place",
      "낙서·얼룩·도로 표시(데칼)를 표면에 놓는다. origin·direction 광선이 처음 맞은 메시나 땅, 또는 position·normal 자리. "
      "데칼의 위(+y)를 면의 법선에, 그림 위쪽을 광선이 가는 쪽에 맞춘다",
      R"J({"type":"object","title":"데칼 놓기","x-group":"material","additionalProperties":false,
          "properties":{"material":{"type":"string","maxLength":64,"default":"","title":"재질","x-asset":"material"},
                        "origin":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"광선 시작"},
                        "direction":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"광선 방향"},
                        "position":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"자리","x-unit":"length"},
                        "normal":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"면 법선"},
                        "size":{"type":"array","items":{"type":"number","exclusiveMinimum":0,"maximum":100000},"minItems":2,"maxItems":2,"title":"가로·세로(m)"},
                        "color":{"type":"array","items":{"type":"number","minimum":0,"maximum":1},"minItems":3,"maxItems":3,"title":"색","x-widget":"color"},
                        "opacity":{"type":"number","minimum":0,"maximum":1,"title":"불투명도"},
                        "name":{"type":"string","minLength":1,"maxLength":120,"title":"이름"},
                        "select":{"type":"boolean","default":true,"title":"만든 뒤 고르기"}}})J",
      [&E](const Json& a) -> Out {
        const std::string mid = a.str("material");
        if (!mid.empty() && !material_store().resolve(mid)) return err("없는 재질: " + mid);
        auto vec = [](const Json& j) { return DVec3{j[0].as_num(), j[1].as_num(), j[2].as_num()}; };
        DVec3 point, normal{0, 1, 0}, forward{0, 0, -1};
        NodeId on = 0;
        if (a["position"].is_arr()) {
          point = vec(a["position"]);
          if (a["normal"].is_arr()) normal = xf::normalize(vec(a["normal"]));
          if (xf::length(normal) < 0.5) return err("법선이 0");
        } else if (a["origin"].is_arr() && a["direction"].is_arr()) {
          xf::Ray ray;
          ray.origin = vec(a["origin"]);
          ray.dir = xf::normalize(vec(a["direction"]));
          if (xf::length(ray.dir) < 0.5) return err("광선 방향이 0");
          forward = ray.dir;
          const Hit h = pick(E.scene(), ray, [&](const Node& n) {
            return n.components["mesh"].is_obj() && !effective_flags(E.scene(), n.id).hidden;
          });
          // 땅: y=0 평면을 땅 높이로 한 번 고친다 (뷰포트 표면 찾기와 같다)
          double ground_t = -1;
          if (std::abs(ray.dir.y) > 1e-9) {
            ground_t = -ray.origin.y / ray.dir.y;
            if (ground_t > 0 && E.ground_height) {
              const DVec3 p = ray.at(ground_t);
              const double g = E.ground_height(p.x, p.z, p.y + 1e4);
              if (!std::isnan(g)) ground_t = (g - ray.origin.y) / ray.dir.y;
            }
          }
          if (h.id && (ground_t <= 0 || h.t < ground_t)) {
            point = h.point;
            normal = h.normal;
            on = h.id;
          } else if (ground_t > 0) {
            point = ray.at(ground_t);
          } else {
            return err("놓을 표면이 없음 (광선이 메시나 땅에 닿지 않음)");
          }
        } else {
          return err("origin·direction 광선이나 position이 있어야 함");
        }
        Json decal = Json::object();
        decal.set("material", mid);
        for (const char* k : {"size", "color", "opacity"})
          if (a.has(k)) decal.set(k, a[k]);
        Json tr = Json::object();
        const DVec3 rot = decal_rotation(normal, forward);
        const double p3[3] = {point.x, point.y, point.z}, r3[3] = {rot.x, rot.y, rot.z};
        tr.set("position", Json::numbers(std::begin(p3), std::end(p3)));
        tr.set("rotation", Json::numbers(std::begin(r3), std::end(r3)));
        Json comps = Json::object();
        comps.set("transform", std::move(tr));
        comps.set("decal", std::move(decal));
        Json args = Json::object();
        args.set("shape", "decal");
        std::string name = a.str("name");
        if (name.empty()) {
          const Material* m = mid.empty() ? nullptr : material_store().resolve(mid);
          name = m ? "데칼: " + m->name : "데칼";
        }
        args.set("name", name);
        args.set("components", std::move(comps));
        args.set("select", a.flag("select", true));
        std::string error;
        Json r = E.run("scene.create", args, "", &error);
        if (!error.empty()) return err(error);
        E.set_label("데칼 놓기: " + name);
        r.set("on", double(on));
        const double n3[3] = {normal.x, normal.y, normal.z};
        r.set("normal", Json::numbers(std::begin(n3), std::end(n3)));
        r.set("position", Json::numbers(std::begin(p3), std::end(p3)));
        return ok(std::move(r));
      });
}

}  // namespace prism::editor
