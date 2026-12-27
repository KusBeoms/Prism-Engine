// 동작 glTF 내보내기. 노드 위계·메시·뼈대·동작을 그대로 남겨 다른 도구(Blender 등)와 이 엔진이 다시 읽는다.
#include "prism/editor/anim_io.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>

#include "mesh_io_internal.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/mesh.hpp"

namespace prism::editor {
namespace fs = std::filesystem;

namespace {

struct Writer {
  std::string bin;
  Json accessors = Json::array(), views = Json::array();

  size_t view(const void* data, size_t bytes, int target) {
    while (bin.size() % 4) bin.push_back('\0');
    Json v = Json::object();
    v.set("buffer", 0);
    v.set("byteOffset", double(bin.size()));
    v.set("byteLength", double(bytes));
    if (target) v.set("target", target);
    bin.append(static_cast<const char*>(data), bytes);
    views.push(std::move(v));
    return views.size() - 1;
  }
  size_t accessor(const void* data, size_t bytes, int target, int ctype, size_t count, const char* type) {
    const size_t v = view(data, bytes, target);
    Json a = Json::object();
    a.set("bufferView", double(v));
    a.set("componentType", ctype);
    a.set("count", double(count));
    a.set("type", type);
    accessors.push(std::move(a));
    return accessors.size() - 1;
  }
  void bounds(const std::vector<float>& v, size_t comps) {
    if (v.empty()) return;
    std::vector<double> lo(comps, 1e300), hi(comps, -1e300);
    for (size_t i = 0; i < v.size(); ++i) {
      lo[i % comps] = std::min(lo[i % comps], double(v[i]));
      hi[i % comps] = std::max(hi[i % comps], double(v[i]));
    }
    accessors.arr().back().set("min", Json::numbers(lo.begin(), lo.end()));
    accessors.arr().back().set("max", Json::numbers(hi.begin(), hi.end()));
  }
};

std::array<float, 4> quat4(anim::Quat q) { return {float(q.x), float(q.y), float(q.z), float(q.w)}; }

// 노드의 메시: 노드 안 좌표 (크기·offset을 굽고 색을 재질에). 뼈대 메시는 에셋 그대로 (역바인드와 맞춘다)
bool mesh_of(const Node& n, MeshData* out, bool* skinned) {
  const Json& m = n.components["mesh"];
  *skinned = false;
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
    *skinned = n.components["skin"].is_obj() && out->skinned();
  } else {
    *out = MeshData::from_primitive(m.str("shape", "box"), tint);
  }
  if (!*skinned) {
    out->transform(shape_local(n));
    out->joints.clear();
    out->weights.clear();
  }
  return !out->empty();
}

}  // namespace

bool export_anim_gltf(const Scene& sc, NodeId root, const anim::Animator& an, const std::vector<int>& clips,
                      const std::string& path, double fps, AnimExportStats* st, std::string* error) {
  auto fail = [&](const std::string& why) {
    if (error) *error = why;
    return false;
  };
  std::string ext = mio::lower(fs::path(path).extension().string());
  if (ext != ".gltf" && ext != ".glb") return fail("동작은 .gltf나 .glb로 내보낸다: " + path);
  if (!sc.has(root)) return fail("없는 노드");
  fps = std::clamp(fps, 1.0, 240.0);
  Writer w;
  Json nodes = Json::array(), meshes = Json::array(), materials = Json::array(), skins = Json::array(), animations = Json::array();
  std::map<std::string, size_t> mat_index;
  std::map<NodeId, size_t> index;  // 노드 → glTF 노드
  std::map<std::string, size_t> by_path;
  std::vector<NodeId> order;
  // 부모 먼저
  std::vector<NodeId> stack{root};
  while (!stack.empty()) {
    const NodeId id = stack.back();
    stack.pop_back();
    const Node* n = sc.get(id);
    if (!n) continue;
    index[id] = order.size();
    by_path[anim::path_of(sc, root, id)] = order.size();
    order.push_back(id);
    for (auto c = n->children.rbegin(); c != n->children.rend(); ++c) stack.push_back(*c);
  }
  std::map<std::string, std::vector<std::string>> faces;  // 노드 경로 → 표정 이름 (메시에 적은 차례)
  std::vector<std::pair<size_t, const Node*>> skinned_nodes;  // glTF 노드 → 뼈대를 나중에
  for (NodeId id : order) {
    const Node& n = *sc.get(id);
    const std::string p = anim::path_of(sc, root, id);
    auto rest = an.rest.find(p);
    const xf::Trs t = rest != an.rest.end() ? rest->second : node_trs(n);
    Json nj = Json::object();
    nj.set("name", n.name);
    if (id != root) {  // 뿌리는 제자리에 (월드 자리는 내보내지 않는다)
      const double tr[3] = {t.position.x, t.position.y, t.position.z};
      const auto q = quat4(anim::quat_euler_deg(t.rotation));
      const double sc3[3] = {t.scale.x, t.scale.y, t.scale.z};
      nj.set("translation", Json::numbers(std::begin(tr), std::end(tr)));
      nj.set("rotation", Json::numbers(q.begin(), q.end()));
      nj.set("scale", Json::numbers(std::begin(sc3), std::end(sc3)));
    } else {
      const auto q = quat4(anim::quat_euler_deg(t.rotation));
      const double sc3[3] = {t.scale.x, t.scale.y, t.scale.z};
      nj.set("rotation", Json::numbers(q.begin(), q.end()));
      nj.set("scale", Json::numbers(std::begin(sc3), std::end(sc3)));
    }
    Json kids = Json::array();
    for (NodeId c : n.children)
      if (index.count(c)) kids.push(double(index[c]));
    if (kids.size()) nj.set("children", std::move(kids));
    MeshData m;
    bool skinned = false;
    if (mesh_of(n, &m, &skinned)) {
      if (m.normals.size() != m.positions.size()) m.compute_normals();
      std::vector<float> pos, nor, uv, col, wts;
      for (auto& v : m.positions) pos.insert(pos.end(), v.begin(), v.end());
      for (auto& v : m.normals) nor.insert(nor.end(), v.begin(), v.end());
      const size_t ap = w.accessor(pos.data(), pos.size() * 4, 34962, 5126, m.positions.size(), "VEC3");
      w.bounds(pos, 3);
      const size_t anr = w.accessor(nor.data(), nor.size() * 4, 34962, 5126, m.normals.size(), "VEC3");
      long auv = -1, acol = -1, aj = -1, aw = -1;
      if (m.uvs.size() == m.positions.size()) {
        for (auto& v : m.uvs) uv.insert(uv.end(), v.begin(), v.end());
        auv = long(w.accessor(uv.data(), uv.size() * 4, 34962, 5126, m.uvs.size(), "VEC2"));
      }
      if (m.colors.size() == m.positions.size()) {
        for (auto& v : m.colors) col.insert(col.end(), v.begin(), v.end());
        acol = long(w.accessor(col.data(), col.size() * 4, 34962, 5126, m.colors.size(), "VEC3"));
      }
      if (skinned) {
        aj = long(w.accessor(m.joints.data(), m.joints.size() * 8, 34962, 5123, m.joints.size(), "VEC4"));
        for (auto& v : m.weights) wts.insert(wts.end(), v.begin(), v.end());
        aw = long(w.accessor(wts.data(), wts.size() * 4, 34962, 5126, m.weights.size(), "VEC4"));
      }
      // 표정: 모든 정점의 차이를 적는다 (같은 것을 프리미티브마다 같이 쓴다)
      Json targets = Json::array(), target_names = Json::array(), amounts = Json::array();
      std::vector<float> now;
      anim::morph_amounts(n, m, &now);
      for (size_t mi = 0; mi < m.morphs.size(); ++mi) {
        const MeshData::Morph& mo = m.morphs[mi];
        std::vector<float> dp(m.positions.size() * 3), dn(m.positions.size() * 3);
        for (size_t k = 0; k < mo.verts.size(); ++k)
          for (size_t c = 0; c < 3; ++c) {
            dp[mo.verts[k] * 3 + c] = mo.delta[k][c];
            dn[mo.verts[k] * 3 + c] = mo.delta[k][c + 3];
          }
        Json tj = Json::object();
        tj.set("POSITION", double(w.accessor(dp.data(), dp.size() * 4, 34962, 5126, m.positions.size(), "VEC3")));
        w.bounds(dp, 3);
        tj.set("NORMAL", double(w.accessor(dn.data(), dn.size() * 4, 34962, 5126, m.positions.size(), "VEC3")));
        targets.push(std::move(tj));
        target_names.push(mo.name);
        amounts.push(mi < now.size() ? double(now[mi]) : 0.0);
      }
      Json prims = Json::array();
      for (const auto& s : m.subs) {
        if (!s.count) continue;
        const MeshMaterial& mt = m.materials[s.material];
        const std::string key = mt.name + "|" + std::to_string(mt.color[0]) + "," + std::to_string(mt.color[1]) + "," + std::to_string(mt.color[2]);
        auto [it, fresh] = mat_index.emplace(key, materials.size());
        if (fresh) {
          Json mj = Json::object(), pbr = Json::object();
          const double c4[4] = {mt.color[0], mt.color[1], mt.color[2], 1.0};
          pbr.set("baseColorFactor", Json::numbers(std::begin(c4), std::end(c4)));
          pbr.set("metallicFactor", 0.0);
          pbr.set("roughnessFactor", 0.8);
          mj.set("name", mt.name);
          mj.set("pbrMetallicRoughness", std::move(pbr));
          materials.push(std::move(mj));
        }
        const size_t ai = w.accessor(m.indices.data() + s.first, size_t(s.count) * 4, 34963, 5125, s.count, "SCALAR");
        Json pr = Json::object(), at = Json::object();
        at.set("POSITION", double(ap));
        at.set("NORMAL", double(anr));
        if (auv >= 0) at.set("TEXCOORD_0", double(auv));
        if (acol >= 0) at.set("COLOR_0", double(acol));
        if (aj >= 0) {
          at.set("JOINTS_0", double(aj));
          at.set("WEIGHTS_0", double(aw));
        }
        pr.set("attributes", std::move(at));
        pr.set("indices", double(ai));
        pr.set("material", double(it->second));
        if (targets.size()) pr.set("targets", targets);
        prims.push(std::move(pr));
      }
      if (prims.size()) {
        Json mj = Json::object();
        mj.set("name", n.name);
        mj.set("primitives", std::move(prims));
        if (targets.size()) {
          Json extras = Json::object();
          for (const Json& name : target_names.arr()) faces[anim::path_of(sc, root, id)].push_back(name.as_str());
          extras.set("targetNames", std::move(target_names));
          mj.set("extras", std::move(extras));
          mj.set("weights", std::move(amounts));
        }
        nj.set("mesh", double(meshes.size()));
        meshes.push(std::move(mj));
        if (skinned) skinned_nodes.push_back({nodes.size(), &n});
      }
    }
    nodes.push(std::move(nj));
  }
  // 뼈대
  for (auto& [gi, n] : skinned_nodes) {
    const Json& skin = n->components["skin"];
    NodeId ref = n->id;
    for (int up = int(skin.num("root_up", 0)); up > 0 && sc.get(ref) && sc.get(ref)->parent; --up) ref = sc.get(ref)->parent;
    Json joints = Json::array();
    std::vector<float> ibm;
    bool ok = skin["joints"].is_arr();
    for (size_t j = 0; ok && j < skin["joints"].size(); ++j) {
      const auto jid = anim::resolve(sc, ref, skin["joints"][j].as_str());
      if (!jid || !index.count(*jid)) {
        ok = false;
        break;
      }
      joints.push(double(index[*jid]));
      std::array<float, 16> m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
      const Json& ib = skin["inverse_bind"].is_arr() && j < skin["inverse_bind"].size() ? skin["inverse_bind"][j] : Json();
      if (ib.is_arr() && ib.size() == 12) {
        for (int r = 0; r < 3; ++r)
          for (int k = 0; k < 3; ++k) m[size_t(k * 4 + r)] = float(ib[size_t(r * 3 + k)].as_num());
        m[12] = float(ib[9].as_num());
        m[13] = float(ib[10].as_num());
        m[14] = float(ib[11].as_num());
      }
      ibm.insert(ibm.end(), m.begin(), m.end());
    }
    if (!ok || !joints.size()) {
      nodes.arr()[gi].set("mesh", nullptr);  // 뼈를 못 찾으면 메시는 바인드 포즈로라도: 아래에서 지운다
      continue;
    }
    Json sj = Json::object();
    sj.set("name", n->name);
    sj.set("joints", std::move(joints));
    sj.set("inverseBindMatrices", double(w.accessor(ibm.data(), ibm.size() * 4, 0, 5126, ibm.size() / 16, "MAT4")));
    nodes.arr()[gi].set("skin", double(skins.size()));
    skins.push(std::move(sj));
  }
  // 못 맞춘 뼈대 메시는 메시를 뺀다 (뼈 무게가 있는 메시를 뼈대 없이 쓰면 glTF 규칙에 어긋난다)
  for (Json& nj : nodes.arr())
    if (nj.has("mesh") && nj["mesh"].is_null()) {
      Json clean = Json::object();
      for (auto& [k, v] : nj.obj())
        if (k != "mesh") clean.set(k, v);
      nj = std::move(clean);
    }
  // 동작
  for (int ci : clips) {
    if (ci < 0 || size_t(ci) >= an.clips.size()) continue;
    const anim::Clip& clip = an.clips[size_t(ci)];
    Json samplers = Json::array(), channels = Json::array();
    // ease 키가 있으면 구울 때 쓸 시각: 1/fps마다 + 키 시각
    std::vector<double> times;
    std::vector<anim::Pose> poses;
    auto baked = [&]() {
      if (!times.empty()) return;
      std::set<double> ts;
      const size_t steps = size_t(std::ceil(clip.length * fps));
      for (size_t i = 0; i <= steps; ++i) ts.insert(std::min(clip.length, double(i) / fps));
      for (const anim::Channel& ch : clip.channels)
        for (const anim::Key& k : ch.keys) ts.insert(std::clamp(k.t, 0.0, clip.length));
      for (double t : ts)
        if (times.empty() || t - times.back() > 1e-6) times.push_back(t);
      for (double t : times) poses.push_back(anim::sample_clip(an, clip, t));
    };
    for (const anim::Channel& ch : clip.channels) {
      auto node = by_path.find(ch.path);
      if (node == by_path.end() || ch.keys.empty() || ch.prop == anim::Prop::Morph) continue;
      const bool all_linear = std::all_of(ch.keys.begin(), ch.keys.end() - 1, [](const anim::Key& k) { return k.linear; });
      std::vector<float> in, out;
      const bool rot = ch.prop == anim::Prop::Rotation;
      anim::Quat prev;
      auto push = [&](double t, DVec3 v, anim::Quat q) {
        in.push_back(float(t));
        if (rot) {
          if (!out.empty() && anim::dot(prev, q) < 0) q = {-q.x, -q.y, -q.z, -q.w};
          prev = q;
          const auto f = quat4(q);
          out.insert(out.end(), f.begin(), f.end());
        } else {
          out.insert(out.end(), {float(v.x), float(v.y), float(v.z)});
        }
      };
      if (all_linear || ch.keys.size() == 1) {
        for (const anim::Key& k : ch.keys) push(k.t, k.v, rot ? anim::quat_euler_deg(k.v) : anim::Quat{});
      } else {
        baked();
        for (size_t i = 0; i < times.size(); ++i) {
          const anim::JointPose& jp = poses[i].at(ch.path);
          push(times[i], ch.prop == anim::Prop::Position ? jp.p : jp.s, jp.r);
        }
      }
      Json smp = Json::object();
      smp.set("input", double(w.accessor(in.data(), in.size() * 4, 0, 5126, in.size(), "SCALAR")));
      w.bounds(in, 1);
      smp.set("output", double(w.accessor(out.data(), out.size() * 4, 0, 5126, in.size(), rot ? "VEC4" : "VEC3")));
      smp.set("interpolation", "LINEAR");
      Json target = Json::object(), cj = Json::object();
      target.set("node", double(node->second));
      target.set("path", ch.prop == anim::Prop::Position ? "translation" : rot ? "rotation" : "scale");
      cj.set("sampler", double(samplers.size()));
      cj.set("target", std::move(target));
      samplers.push(std::move(smp));
      channels.push(std::move(cj));
      st->channels++;
    }
    // 표정: 한 노드의 채널을 모아 무게 줄 하나로 굽는다
    for (const auto& [where, names] : faces) {
      std::vector<const anim::Channel*> list(names.size());
      bool any = false;
      for (const anim::Channel& ch : clip.channels)
        if (ch.prop == anim::Prop::Morph && ch.path == where && !ch.keys.empty())
          for (size_t i = 0; i < names.size(); ++i)
            if (names[i] == ch.morph) list[i] = &ch, any = true;
      if (!any) continue;
      baked();
      std::vector<float> in, out;
      for (double t : times) {
        in.push_back(float(t));
        for (const anim::Channel* ch : list) out.push_back(ch ? float(anim::sample_value(*ch, t)) : 0.0f);
      }
      Json smp = Json::object(), target = Json::object(), cj = Json::object();
      smp.set("input", double(w.accessor(in.data(), in.size() * 4, 0, 5126, in.size(), "SCALAR")));
      w.bounds(in, 1);
      smp.set("output", double(w.accessor(out.data(), out.size() * 4, 0, 5126, out.size(), "SCALAR")));
      smp.set("interpolation", "LINEAR");
      target.set("node", double(by_path[where]));
      target.set("path", "weights");
      cj.set("sampler", double(samplers.size()));
      cj.set("target", std::move(target));
      samplers.push(std::move(smp));
      channels.push(std::move(cj));
      st->channels++;
    }
    if (!channels.size()) continue;
    Json aj = Json::object();
    aj.set("name", clip.name);
    aj.set("samplers", std::move(samplers));
    aj.set("channels", std::move(channels));
    animations.push(std::move(aj));
    st->clips++;
  }
  while (w.bin.size() % 4) w.bin.push_back('\0');
  Json doc = Json::object(), asset = Json::object(), buffer = Json::object(), scene = Json::object(), scenes = Json::array(),
       buffers = Json::array();
  asset.set("version", "2.0");
  asset.set("generator", "Prism Engine");
  doc.set("asset", std::move(asset));
  const double root_index[1] = {0};
  scene.set("nodes", Json::numbers(std::begin(root_index), std::end(root_index)));
  scenes.push(std::move(scene));
  doc.set("scene", 0);
  doc.set("scenes", std::move(scenes));
  st->nodes = nodes.size();
  st->meshes = meshes.size();
  st->skins = skins.size();
  doc.set("nodes", std::move(nodes));
  if (meshes.size()) doc.set("meshes", std::move(meshes));
  if (materials.size()) doc.set("materials", std::move(materials));
  if (skins.size()) doc.set("skins", std::move(skins));
  if (animations.size()) doc.set("animations", std::move(animations));
  if (w.accessors.size()) {
    doc.set("accessors", std::move(w.accessors));
    doc.set("bufferViews", std::move(w.views));
    buffer.set("byteLength", double(w.bin.size()));
    if (ext == ".gltf") buffer.set("uri", "data:application/octet-stream;base64," + base64_encode(w.bin));
    buffers.push(std::move(buffer));
    doc.set("buffers", std::move(buffers));
  }
  std::string text = doc.stringify();
  if (ext == ".gltf") return mio::write_file(path, text, error);
  while (text.size() % 4) text.push_back(' ');
  std::string out = "glTF";
  auto u32 = [&](uint32_t v) { out.append(reinterpret_cast<const char*>(&v), 4); };
  const bool has_bin = !w.bin.empty();
  u32(2);
  u32(uint32_t(12 + 8 + text.size() + (has_bin ? 8 + w.bin.size() : 0)));
  u32(uint32_t(text.size()));
  u32(0x4E4F534Au);
  out += text;
  if (has_bin) {
    u32(uint32_t(w.bin.size()));
    u32(0x004E4942u);
    out += w.bin;
  }
  return mio::write_file(path, out, error);
}

}  // namespace prism::editor
