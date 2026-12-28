// 모델 가져오기·내보내기 명령 (C1-8): file.import, file.export, file.formats, 그리고 메시 에셋 폴더.
// 가져온 메시는 메시 에셋이 되어 <작업 폴더>/assets에 .pmesh로 남고, 노드는 mesh.asset으로 가리킨다.
// 씬을 저장하면 쓴 에셋을 씬 옆 "<씬>.assets" 폴더에 같이 둬서 다른 컴퓨터에서도 열린다.
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>

#include "editor_impl.hpp"
#include "prism/editor/anim.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/material.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/mesh_io.hpp"
#include "prism/editor/state.hpp"

namespace prism::editor {
namespace fs = std::filesystem;
namespace {

using Out = Editor::Impl::Out;
Out ok(Json v = Json::object()) { return {true, std::move(v), {}}; }
Out err(std::string why) { return {false, nullptr, std::move(why)}; }

Json strings(const std::vector<std::string>& v) {
  Json a = Json::array();
  for (auto& s : v) a.push(s);
  return a;
}

Json report_json(const ImportReport& r) {
  Json j = Json::object();
  j.set("format", r.format);
  j.set("unit", r.unit);
  j.set("up", r.up);
  j.set("meters_per_unit", r.meters_per_unit);
  j.set("triangles", double(r.triangles));
  j.set("missing_textures", strings(r.missing_textures));
  j.set("flipped", strings(r.flipped));
  Json heavy = Json::array();
  for (auto& [name, n] : r.heavy) {
    Json h = Json::object();
    h.set("name", name);
    h.set("triangles", double(n));
    heavy.push(h);
  }
  j.set("heavy", heavy);
  j.set("warnings", strings(r.warnings));
  return j;
}

// 씬 파일 옆 에셋 폴더: a/b.pscene → a/b.assets, a/b.pworld(폴더) → a/b.pworld/assets
fs::path assets_near(const std::string& scene_path) {
  const fs::path p(scene_path);
  std::error_code ec;
  if (p.extension() == ".pworld" || fs::is_directory(p, ec)) return p / "assets";
  fs::path a = p;
  a.replace_extension(".assets");
  return a;
}

}  // namespace

std::string Editor::Impl::asset_dir() const {
  return data_dir.empty() ? std::string{} : (fs::path(data_dir) / "assets").string();
}

std::string Editor::Impl::add_asset(MeshAsset asset) {
  const MeshAsset* a = mesh_store().put(std::move(asset));
  if (const std::string dir = asset_dir(); !dir.empty()) {
    std::string error;
    if (!mesh_store().save(*a, dir, &error)) ed.notify("warn", "에셋을 저장하지 못함: " + error, "asset");
  }
  return a->id;
}

std::set<std::string> Editor::Impl::scene_assets(const Scene& sc) const {
  std::set<std::string> ids;
  for (auto& [id, n] : sc.nodes()) {
    const std::string a = n.components["mesh"].str("asset");
    if (!a.empty()) ids.insert(a);
  }
  return ids;
}

void Editor::Impl::store_assets_near(const std::string& scene, const std::string& path) {
  const Scene* sc = ed.scene(scene);
  if (!sc) return;
  const auto ids = scene_assets(*sc);
  const std::string dir = assets_near(path).string();
  std::set<std::string> mats;
  for (auto& [id, n] : sc->nodes()) {
    if (const Json& list = n.components["mesh"]["materials"]; list.is_arr())
      for (const Json& m : list.arr()) mats.insert(m.as_str());
    mats.insert(n.components["decal"].str("material"));
  }
  mats.erase(std::string{});
  size_t lost = 0;
  for (const std::string& id : mats) {
    const Material* m = material_store().resolve(id);
    std::string error;
    if (!m) ++lost;
    else if (!material_store().save_copy(*m, dir, &error)) ed.notify("warn", "재질을 씬 옆에 쓰지 못함: " + error, "file.save");
  }
  if (lost) ed.notify("warn", std::to_string(lost) + "개 재질을 찾지 못해 씬 옆에 두지 못함", "file.save");
  size_t missing = 0;
  for (const std::string& id : ids) {
    const MeshAsset* a = mesh_store().resolve(id);
    std::string error;
    if (!a) ++missing;
    else if (!mesh_store().save(*a, dir, &error)) ed.notify("warn", "에셋을 씬 옆에 쓰지 못함: " + error, "file.save");
  }
  if (missing) ed.notify("warn", std::to_string(missing) + "개 메시 에셋을 찾지 못해 씬 옆에 두지 못함", "file.save");
}

void Editor::Impl::use_assets_near(const std::string& path) { mesh_store().add_folder(assets_near(path).string()); }

bool Editor::Impl::node_mesh(const Node& node, MeshData* out) const {
  const Json& m = node.components["mesh"];
  if (!m.is_obj()) return false;
  std::array<float, 3> tint{0.8f, 0.8f, 0.8f};
  if (m["color"].is_arr() && m["color"].size() == 3)
    for (size_t i = 0; i < 3; ++i) tint[i] = float(m["color"][i].as_num());
  const std::string asset = m.str("asset");
  if (!asset.empty()) {
    const MeshAsset* a = mesh_store().resolve(asset);
    if (!a) return false;
    *out = a->data;
    for (MeshMaterial& mt : out->materials)
      for (size_t i = 0; i < 3; ++i) mt.color[i] *= tint[i];
  } else {
    *out = MeshData::from_primitive(m.str("shape", "box"), tint);
  }
  out->transform(shape_local(node));
  return true;
}

void Editor::Impl::register_asset_commands() {
  Editor& E = ed;

  def("file.formats", "가져오고 내보낼 수 있는 모델 형식",
      R"J({"type":"object","title":"모델 형식","x-readonly":true,"x-group":"file","additionalProperties":false,"properties":{}})J",
      [](const Json&) {
        Json r = Json::object();
        r.set("import", strings(import_formats()));
        r.set("export", strings(export_formats()));
        r.set("later", strings({"fbx", "usd", "usdz", "dae", "3ds"}));
        return ok(std::move(r));
      });

  def("file.import", "모델 파일(glTF·GLB·FBX·OBJ·USD/USDA/USDZ·STL·PLY·DAE·3DS)을 지금 씬에 가져온다. 단위·위쪽 축은 파일에서 읽거나 고르고, 빠진 그림·뒤집힌 법선·많은 삼각형을 알린다. 파일 재질은 재질 에셋으로 만들어 슬롯에 입힌다(glTF는 바탕색·법선 그림, 거칠기·금속도·가림(AO) 그림, 빛, 오려 내기, 반투명)",
      R"J({"type":"object","title":"파일에서 가져오기","x-group":"file","additionalProperties":false,"required":["path"],
          "properties":{
            "path":{"type":"string","minLength":1,"title":"파일 경로","x-widget":"file"},
            "unit":{"type":"string","enum":["auto","m","cm","mm","in","ft"],"default":"auto","title":"단위 (auto: 파일에서)"},
            "up":{"type":"string","enum":["auto","y","z"],"default":"auto","title":"위쪽 축 (auto: 파일에서)"},
            "scale":{"type":"number","exclusiveMinimum":0,"maximum":100000,"default":1,"title":"크기 배율"},
            "recompute_normals":{"type":"boolean","default":false,"title":"법선 다시 계산"},
            "flip_flipped":{"type":"boolean","default":false,"title":"뒤집힌 법선 바로잡기"},
            "materials":{"type":"boolean","default":true,"title":"파일 재질을 재질 에셋(.pmat)으로 만들기 (그림·거칠기·금속도·빛·오려 내기·반투명)"},
            "position":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3,"title":"놓을 자리"},
            "parent":{"type":"integer","minimum":0,"title":"부모 id(0이면 맨 위)"},
            "select":{"type":"boolean","default":true,"title":"가져온 뒤 고르기"}}})J",
      [this, &E](const Json& a) -> Out {
        const std::string path = a.str("path");
        ImportOptions o;
        o.unit = a.str("unit", "auto");
        o.up = a.str("up", "auto");
        o.scale = a.num("scale", 1);
        o.recompute_normals = a.flag("recompute_normals", false);
        ImportResult res;
        std::string error;
        if (!import_model(path, o, &res, &error)) return err(error);
        const NodeId parent = NodeId(a.num("parent", 0));
        if (parent && !E.scene().has(parent)) return err("없는 부모: " + std::to_string(parent));
        // 메시 에셋
        std::vector<std::string> ids;
        std::set<std::string> fixed(res.report.flipped.begin(), res.report.flipped.end());
        std::vector<std::vector<std::string>> face_names;  // 메시마다 표정 이름 (메시는 창고로 옮긴다)
        for (MeshAsset& m : res.meshes) {
          face_names.emplace_back();
          for (const MeshData::Morph& mo : m.data.morphs) face_names.back().push_back(mo.name);
          m.source = fs::path(path).filename().string();
          if (a.flag("flip_flipped", false) && fixed.count(m.name)) m.data.flip();
          ids.push_back(add_asset(std::move(m)));
        }
        // 재질 에셋: 슬롯이 쓰는 파일 재질마다 .pmat 하나. 파일 안 그림은 에셋 폴더의 <이름>_textures/로 꺼낸다
        std::vector<std::string> mat_ids(res.materials.size());
        size_t made_mats = 0;
        if (a.flag("materials", true) && !res.materials.empty()) {
          const std::string lib = library_dir();
          std::vector<bool> used(res.materials.size(), false);
          for (const auto& slots : res.mesh_materials)
            for (int k : slots)
              if (k >= 0 && size_t(k) < used.size()) used[size_t(k)] = true;
          std::vector<std::string> image_paths(res.images.size());
          auto map_path = [&](std::string ref) -> std::string {
            if (ref.rfind("embedded:", 0) == 0) {
              const size_t k = size_t(std::atoi(ref.c_str() + 9));
              if (k >= res.images.size()) return {};
              if (image_paths[k].empty()) {
                const fs::path dir = fs::path(lib.empty() ? fs::path(path).parent_path().string() : lib) /
                                     (fs::path(path).stem().string() + "_textures");
                std::error_code ec;
                fs::create_directories(dir, ec);
                const fs::path file = dir / res.images[k].name;
                std::ofstream f(file, std::ios::binary);
                if (!f.write(res.images[k].bytes.data(), std::streamsize(res.images[k].bytes.size()))) return {};
                image_paths[k] = file.string();
              }
              ref = image_paths[k];
            }
            if (ref.empty() || lib.empty()) return ref;
            std::error_code ec;
            const fs::path rel = fs::relative(ref, lib, ec);  // 에셋 폴더 안이면 상대 경로 (폴더째 옮겨도 남는다)
            if (!ec && !rel.empty() && rel.generic_string().rfind("..", 0) != 0) return rel.generic_string();
            return ref;
          };
          for (size_t i = 0; i < res.materials.size(); ++i) {
            if (!used[i]) continue;
            const ImportedMaterial& im = res.materials[i];
            Material m;
            m.name = im.name.empty() ? "재질 " + std::to_string(i) : im.name;
            m.base_color = im.base_color;
            m.roughness = im.roughness;
            m.metallic = im.metallic;
            m.emissive = im.emissive;
            m.emissive_strength = im.emissive_strength;
            m.base_map = map_path(im.base_map);
            m.normal_map = map_path(im.normal_map);
            m.normal_strength = im.normal_strength;
            m.roughness_map = map_path(im.roughness_map);
            m.metallic_map = map_path(im.metallic_map);
            m.ao_map = map_path(im.ao_map);
            m.ao_strength = im.ao_strength;
            m.uv_scale = im.uv_scale;
            m.alpha_cutoff = im.alpha_cutoff;
            m.blend = im.blend;
            m.opacity = im.opacity;
            m.transmission = im.transmission;
            m.ior = im.ior;
            m.thin = im.thin;
            const Material* put = material_store().put(std::move(m));
            std::string why;
            if (!lib.empty() && !material_store().save(*put, lib, &why)) E.notify("warn", "재질을 저장하지 못함: " + why, "file.import");
            mat_ids[i] = put->id;
            ++made_mats;
          }
        }
        // 노드: 뿌리가 여럿이면 파일 이름의 그룹 아래로
        Scene& sc = E.scene();
        const std::string stem = fs::path(path).stem().string();
        size_t roots = 0;
        for (auto& n : res.nodes) roots += n.parent < 0 ? 1 : 0;
        NodeId top = 0, under = parent;
        if (roots != 1) {
          Json comps = Json::object();
          comps.set("transform", schema_defaults(E.component_types_.at("transform").schema));
          top = under = sc.create(stem.empty() ? "가져온 모델" : stem, parent, std::move(comps));
        }
        // 뼈대·동작은 이름 경로로 노드를 가리키므로 형제끼리 같은 이름이면 뒤에 번호를 붙인다
        if (!res.skins.empty() || !res.clips.empty()) {
          std::map<std::pair<int, std::string>, int> seen;
          for (ImportedNode& in : res.nodes) {
            if (in.name.empty()) in.name = stem.empty() ? "노드" : stem;
            for (char& ch : in.name)
              if (ch == '/') ch = '_';
            const int k = ++seen[{in.parent, in.name}];
            if (k > 1) in.name += " " + std::to_string(k);
          }
        }
        std::vector<NodeId> made(res.nodes.size(), 0);
        for (size_t i = 0; i < res.nodes.size(); ++i) {
          const ImportedNode& in = res.nodes[i];
          Json comps = Json::object();
          Json tr = schema_defaults(E.component_types_.at("transform").schema);
          set_trs(tr, xf::decompose(in.local));
          comps.set("transform", std::move(tr));
          if (in.mesh >= 0 && size_t(in.mesh) < ids.size()) {
            Json m = schema_defaults(E.component_types_.at("mesh").schema);
            m.set("asset", ids[size_t(in.mesh)]);
            static constexpr double kWhite[3] = {1, 1, 1};
            m.set("color", Json::numbers(std::begin(kWhite), std::end(kWhite)));
            if (size_t(in.mesh) < res.mesh_materials.size()) {
              Json slots = Json::array();
              bool any = false;
              for (int k : res.mesh_materials[size_t(in.mesh)]) {
                const std::string id = k >= 0 && size_t(k) < mat_ids.size() ? mat_ids[size_t(k)] : std::string();
                any = any || !id.empty();
                slots.push(id);
              }
              if (any) m.set("materials", std::move(slots));
            }
            comps.set("mesh", std::move(m));
            if (!in.morph.empty()) {
              Json w = Json::object(), face = Json::object();
              for (size_t k = 0; k < in.morph.size(); ++k) w.set(face_names[size_t(in.mesh)][k], double(in.morph[k]));
              face.set("weights", std::move(w));
              comps.set("morph", std::move(face));
            }
          }
          const NodeId p = in.parent >= 0 && size_t(in.parent) < i ? made[size_t(in.parent)] : under;
          made[i] = sc.create(in.name.empty() ? stem : in.name, p, std::move(comps));
          if (!top) top = made[i];
        }
        if (!top) return err("만든 노드가 없음");
        // 뼈대 메시: 뼈 경로·역바인드 행렬 (정점의 뼈 번호·무게는 메시 에셋에)
        size_t skinned = 0;
        for (size_t i = 0; i < res.nodes.size(); ++i) {
          const int si = res.nodes[i].skin;
          if (si < 0 || size_t(si) >= res.skins.size() || !made[i]) continue;
          const ImportedSkin& sk = res.skins[size_t(si)];
          Json skin = Json::object(), joints = Json::array(), ibm = Json::array();
          int up = 0;
          for (NodeId x = made[i]; x && x != top; x = sc.get(x)->parent) ++up;
          for (size_t j = 0; j < sk.joints.size(); ++j) {
            joints.push(anim::path_of(sc, top, made[size_t(sk.joints[j])]));
            ibm.push(Json::numbers(sk.inverse_bind[j].begin(), sk.inverse_bind[j].end()));
          }
          skin.set("root_up", double(up));
          skin.set("joints", std::move(joints));
          skin.set("inverse_bind", std::move(ibm));
          sc.set_component(made[i], "skin", std::move(skin));
          ++skinned;
        }
        // 동작 클립: 맨 위 노드를 애니메이터로 (지금 자세가 기본자세)
        if (!res.clips.empty() || skinned) {
          anim::Animator an;
          an.rest = anim::capture(sc, top);
          for (const ImportedClip& ic : res.clips) {
            anim::Clip c;
            c.name = ic.name;
            c.length = ic.length;
            for (const ImportedChannel& ich : ic.channels) {
              if (ich.node < 0 || size_t(ich.node) >= made.size() || !made[size_t(ich.node)]) continue;
              const auto prop = anim::prop_of(ich.prop);
              if (!prop) continue;
              anim::Channel ch;
              ch.path = anim::path_of(sc, top, made[size_t(ich.node)]);
              ch.prop = *prop;
              ch.morph = ich.morph;
              for (size_t k = 0; k < ich.times.size(); ++k) {
                const auto& v = ich.values[k];
                anim::Key key;
                key.t = ich.times[k];
                key.linear = ich.linear;
                key.v = *prop == anim::Prop::Rotation ? anim::euler_of(anim::normalize({v[0], v[1], v[2], v[3]})) : DVec3{v[0], v[1], v[2]};
                if (!ch.keys.empty() && std::abs(ch.keys.back().t - key.t) < 1e-6) ch.keys.back() = key;
                else ch.keys.push_back(key);
              }
              c.channels.push_back(std::move(ch));
            }
            an.clips.push_back(std::move(c));
          }
          if (an.clips.empty()) an.clips.push_back({"동작 1", 2.0, {}});
          sc.set_component(top, "animator", anim::to_json(an));
        }
        if (a["position"].is_arr()) {
          const Node* t = sc.get(top);
          xf::Trs trs = node_trs(*t);
          trs.position = {a["position"][0].as_num(), a["position"][1].as_num(), a["position"][2].as_num()};
          Json tr = node_transform(*t);
          set_trs(tr, trs);
          sc.set_component(top, "transform", std::move(tr));
        }
        if (a.flag("select", true)) E.set_selection({top});
        E.set_label("가져오기: " + fs::path(path).filename().string());
        // 알림
        const ImportReport& rp = res.report;
        if (!rp.missing_textures.empty())
          E.notify("warn", "그림 파일 " + std::to_string(rp.missing_textures.size()) + "개를 찾지 못함: " + rp.missing_textures[0] +
                               (rp.missing_textures.size() > 1 ? " 외" : ""), "file.import", top);
        if (!rp.flipped.empty())
          E.notify("warn", "법선이 안쪽을 보는 메시 " + std::to_string(rp.flipped.size()) + "개: " + rp.flipped[0] +
                               (a.flag("flip_flipped", false) ? " (바로잡음)" : " (flip_flipped로 바로잡기)"), "file.import", top);
        for (auto& [name, n] : rp.heavy)
          E.notify("warn", name + ": 삼각형 " + std::to_string(n) + "개로 많음", "file.import", top);
        for (auto& w : rp.warnings) E.notify("warn", w, "file.import", top);
        E.notify("info", "가져옴: " + fs::path(path).filename().string() + " (" + rp.format + ", 단위 " + rp.unit + ", 위쪽 " + rp.up +
                             ", 삼각형 " + std::to_string(rp.triangles) +
                             (made_mats ? ", 재질 " + std::to_string(made_mats) : std::string()) + ")", "file.import", top);
        Json r = Json::object();
        r.set("id", double(top));
        Json nodes = Json::array();
        for (NodeId id : made) nodes.push(double(id));
        r.set("nodes", nodes);
        r.set("assets", strings(ids));
        Json mats = Json::array();
        for (const std::string& id : mat_ids)
          if (!id.empty()) mats.push(id);
        r.set("materials", std::move(mats));
        r.set("skins", double(skinned));
        r.set("clips", double(res.clips.size()));
        r.set("report", report_json(rp));
        return ok(std::move(r));
      });

  def("file.export", "고른 노드(아래 포함)·셀·씬 전체를 모델 파일로 내보낸다. 형식은 확장자(.gltf .glb .fbx .obj .usd .usda .usdz .stl .ply .dae .3ds)로 정한다. glTF·GLB에는 입힌 재질의 색·바탕색 그림·비침(오려 내기·반투명)도 싣는다",
      R"J({"type":"object","title":"내보내기","x-history":false,"x-group":"file","additionalProperties":false,"required":["path"],
          "properties":{
            "path":{"type":"string","minLength":1,"title":"파일 경로 (.gltf .glb .fbx .obj .usda .usdz .stl .ply .dae .3ds)","x-widget":"file","x-save":true},
            "what":{"type":"string","enum":["selection","scene","cell"],"default":"selection","title":"무엇을"},
            "ids":{"type":"array","items":{"type":"integer","minimum":1},"title":"노드 id (없으면 고른 것)"},
            "cell":{"type":"string","pattern":"^-?[0-9]+_-?[0-9]+$","title":"셀 (예: 0_-1)"},
            "up":{"type":"string","enum":["y","z"],"default":"y","title":"위쪽 축"},
            "unit":{"type":"string","enum":["m","cm","mm","in","ft"],"default":"m","title":"단위"},
            "include_hidden":{"type":"boolean","default":false,"title":"숨긴 노드도"}}})J",
      [this, &E](const Json& a) -> Out {
        const Scene& sc = E.scene();
        const std::string what = a.str("what", a.has("cell") ? "cell" : "selection");
        std::vector<NodeId> tops;
        if (what == "scene") {
          tops = sc.roots();
        } else if (what == "cell") {
          const std::string cell = a.str("cell");
          if (cell.empty()) return err("셀을 정해야 함 (예: 0_0)");
          for (NodeId r : sc.roots())
            if (node_cell(sc, r, E.world_origin).str() == cell) tops.push_back(r);
          if (tops.empty()) return err("그 셀에 노드가 없음: " + cell);
        } else {
          tops = sc.top_level(ids_or_selection(a));
          if (tops.empty()) return err("내보낼 노드가 없음 (고른 것도 없음)");
        }
        const bool hidden_too = a.flag("include_hidden", false);
        std::vector<ExportItem> items;
        size_t skipped = 0;
        const std::string ext = fs::path(a.str("path")).extension().string();
        const bool gltf = ext == ".gltf" || ext == ".glb" || ext == ".GLTF" || ext == ".GLB";
        for (NodeId t : tops)
          for (NodeId id : sc.subtree(t)) {
            const Node* n = sc.get(id);
            if (!n || !n->components["mesh"].is_obj()) continue;
            if (!hidden_too && n->components["state"].flag("hidden", false)) continue;
            ExportItem it;
            it.name = n->name;
            if (!node_mesh(*n, &it.mesh)) {
              ++skipped;
              continue;
            }
            if (gltf) apply_slot_materials(n->components["mesh"], &it.mesh);  // 다른 형식은 메시 자체 색만 싣는다
            it.world = node_world(sc, id);
            items.push_back(std::move(it));
          }
        if (items.empty()) return err("내보낼 메시가 없음");
        static const std::map<std::string, double> kUnits = {{"m", 1}, {"cm", 100}, {"mm", 1000}, {"in", 1 / 0.0254}, {"ft", 1 / 0.3048}};
        ExportOptions o;
        o.up = a.str("up", "y");
        o.scale = kUnits.count(a.str("unit", "m")) ? kUnits.at(a.str("unit", "m")) : 1.0;
        ExportStats st;
        std::string error;
        if (!export_model(a.str("path"), items, o, &st, &error)) return err(error);
        if (skipped) E.notify("warn", std::to_string(skipped) + "개 노드의 메시 에셋을 찾지 못해 뺌", "file.export");
        E.notify("info", "내보냄: " + a.str("path") + " (메시 " + std::to_string(st.meshes) + "개, 삼각형 " + std::to_string(st.triangles) + ")",
                 "file.export");
        Json r = Json::object();
        r.set("files", strings(st.files));
        r.set("meshes", double(st.meshes));
        r.set("triangles", double(st.triangles));
        return ok(std::move(r));
      });
}

}  // namespace prism::editor
