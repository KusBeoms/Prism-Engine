// 래그돌 만들기. 규칙은 prism/editor/ragdoll.hpp 머리말에 있다.
#include "prism/editor/ragdoll.hpp"

#include <algorithm>
#include <cmath>
#include <map>

#include "prism/editor/anim.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/mesh.hpp"

namespace prism::editor {
namespace {

using xf::M3;

void split(const xf::Affine& w, DVec3* s, M3* r) {
  *s = {std::max(1e-9, xf::length(w.l.col(0))), std::max(1e-9, xf::length(w.l.col(1))), std::max(1e-9, xf::length(w.l.col(2)))};
  *r = w.l;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) r->m[i][j] /= xf::get(*s, j);
}
M3 turn_frame(DVec3 x) {
  const DVec3 y = xf::normalize(xf::cross(std::abs(x.y) < 0.9 ? DVec3{0, 1, 0} : DVec3{1, 0, 0}, x)), z = xf::cross(x, y);
  return {{{x.x, y.x, z.x}, {x.y, y.y, z.y}, {x.z, y.z, z.z}}};
}

}  // namespace

xf::Trs saved_trs(const Node& n) {  // 게임이 얹은 포즈가 아니라 씬에 저장된 자세
  xf::Trs t;
  const Json& j = n.components["transform"];
  const auto v3 = [](const Json& a, DVec3 d) { return a.is_arr() && a.size() == 3 ? DVec3{a[0].as_num(), a[1].as_num(), a[2].as_num()} : d; };
  t.position = v3(j["position"], {0, 0, 0});
  t.rotation = v3(j["rotation"], {0, 0, 0});
  t.scale = v3(j["scale"], {1, 1, 1});
  return t;
}

Ragdoll build_ragdoll(const Scene& sc, NodeId root, std::span<const NodeId> bones) {
  Ragdoll out;
  const Node* top = sc.get(root);
  if (!top) return out.error = "없는 노드", out;
  const Json& set = top->components["ragdoll"];

  // 1. 뼈와 뼈마다의 살 (뼈 안 좌표의 상자)
  std::map<NodeId, xf::Box> flesh;
  const std::vector<NodeId> under = sc.subtree(root);  // 부모가 먼저
  for (NodeId id : bones)
    if (id && id != root) flesh[id];
  for (NodeId id : under)  // 클립이 안 쓰는 뼈도: 자식이 있는 노드
    if (id != root && !sc.get(id)->children.empty()) flesh[id];
  for (NodeId id : under) {
    const Node* n = sc.get(id);
    if (!n->components["skin"].is_obj()) continue;
    anim::SkinRig rig;
    std::vector<xf::Affine> mats;
    const MeshAsset* mesh = mesh_store().resolve(n->components["mesh"].str("asset"));
    if (!mesh || !mesh->data.skinned() || !anim::skin_matrices(sc, id, &rig, &mats)) continue;
    for (const auto& j : rig.joints)
      if (j.id) flesh[j.id];
    const MeshData& m = mesh->data;
    for (size_t v = 0; v < m.positions.size(); ++v) {
      int best = 0;
      for (int k = 1; k < 4; ++k)
        if (m.weights[v][size_t(k)] > m.weights[v][size_t(best)]) best = k;
      const size_t j = m.joints[v][size_t(best)];
      if (j >= rig.joints.size() || !rig.joints[j].id) continue;
      flesh[rig.joints[j].id].add(rig.joints[j].bind.point({m.positions[v][0], m.positions[v][1], m.positions[v][2]}));
    }
  }
  const auto bone_above = [&](NodeId id, bool self) {
    for (const Node* n = sc.get(id); n && n->id != root; n = n->parent ? sc.get(n->parent) : nullptr)
      if ((self || n->id != id) && flesh.count(n->id)) return n->id;
    return NodeId(0);
  };
  for (NodeId id : under) {  // 뼈에 달린 딱딱한 메시
    const Node* n = sc.get(id);
    if (!n->components["mesh"].is_obj() || n->components["skin"].is_obj()) continue;
    const NodeId bone = bone_above(id, true);
    const xf::Box b = node_local_bounds(*n);
    if (!bone || b.empty()) continue;
    const xf::Affine rel = xf::inverse(node_world(sc, bone)) * node_world(sc, id);
    for (const DVec3& c : b.corners()) flesh[bone].add(rel.point(c));
  }
  if (flesh.empty()) return out.error = "뼈대가 없음 (animator 아래에 뼈 노드가 있어야 한다)", out;

  // 2. 작은 뼈는 위 뼈에 붙인다
  xf::Box all;
  for (const auto& [id, b] : flesh)
    if (!b.empty())
      for (const DVec3& c : b.corners()) all.add(node_world(sc, id).point(c));
  if (all.empty()) return out.error = "뼈에 딸린 메시가 없음", out;
  const DVec3 size = all.size();
  const double small = std::max({size.x, size.y, size.z}) * std::clamp(set.num("smallest", 0.09), 0.0, 1.0);
  for (auto it = under.rbegin(); it != under.rend(); ++it) {
    const auto f = flesh.find(*it);
    if (f == flesh.end()) continue;
    DVec3 s;
    M3 r;
    split(node_world(sc, *it), &s, &r);
    const DVec3 e = f->second.empty() ? DVec3{0, 0, 0} : xf::mul(f->second.size(), s);
    if (std::max({e.x, e.y, e.z}) >= small) continue;
    if (const NodeId up = bone_above(*it, false); up && !f->second.empty()) {
      const xf::Affine rel = xf::inverse(node_world(sc, up)) * node_world(sc, *it);
      for (const DVec3& c : f->second.corners()) flesh[up].add(rel.point(c));
    }
    flesh.erase(*it);
  }
  if (flesh.empty()) return out.error = "몸체로 만들 만큼 큰 뼈가 없음", out;

  // 3. 몸체
  std::map<NodeId, int> index;
  double volume = 0;
  std::vector<double> volumes;
  for (NodeId id : under) {
    const auto f = flesh.find(id);
    if (f == flesh.end()) continue;
    RagdollPart p;
    NodeBody& nb = p.body;
    const xf::Affine w = node_world(sc, id);
    M3 r;
    split(w, &nb.scale, &r);
    nb.id = id;
    nb.kind = BodyKind::Dynamic;
    nb.spec.shape = "box";
    nb.spec.center = (f->second.lo + f->second.hi) * 0.5;
    nb.spec.size = f->second.size();
    phys::Body& b = nb.body;
    b.id = id;
    b.pos = w.point(nb.spec.center);
    b.rot = r;
    b.friction = 0.7;
    b.col.shape = phys::Shape::Box;
    const DVec3 half = xf::mul(nb.spec.size, nb.scale) * 0.44;  // 살은 상자보다 둥글다
    b.col.half = {std::max(0.01, half.x), std::max(0.01, half.y), std::max(0.01, half.z)};
    volumes.push_back(b.col.half.x * b.col.half.y * b.col.half.z);
    volume += volumes.back();
    b.layer = uint8_t(std::max(0, layer_index(sc, set.str("layer"))));
    if (const NodeId up = bone_above(id, false)) p.parent = index.at(up);
    index[id] = int(out.parts.size());
    out.parts.push_back(std::move(p));
  }
  const double mass = std::clamp(set.num("mass", 70), 0.1, 1e6);
  for (size_t i = 0; i < out.parts.size(); ++i)  // 가벼운 손발에 무거운 몸이 매달리면 관절이 늘어난다
    out.parts[i].body.body.mass = mass * std::max(volumes[i] / volume, 0.03);

  // 4. 관절: 한계는 저장된 자세에서
  const size_t main = size_t(std::max_element(volumes.begin(), volumes.end()) - volumes.begin());
  std::vector<size_t> loose;
  for (size_t i = 0; i < out.parts.size(); ++i) {
    RagdollPart& p = out.parts[i];
    if (p.parent < 0 && i != main && i > main) p.parent = int(main);
    if (p.parent < 0) continue;
    const RagdollPart& up = out.parts[size_t(p.parent)];
    phys::Joint& j = p.joint;
    j.id = p.body.id;
    j.type = phys::JointType::Ball;
    const xf::Affine w = node_world(sc, p.body.id);
    DVec3 axis = p.body.body.pos - w.t;
    axis = xf::length(axis) > 1e-6 ? xf::normalize(axis) : p.body.body.rot.col(1);
    phys::attach(j, &p.body.body, &up.body.body, w.t, turn_frame(axis));
    if (sc.is_ancestor(up.body.id, p.body.id)) {  // 저장된 자세에서 이 뼈 → 부모 뼈 돌림
      M3 rest;
      for (const Node* n = sc.get(p.body.id); n && n->id != up.body.id; n = n->parent ? sc.get(n->parent) : nullptr) rest = xf::euler_deg(saved_trs(*n).rotation) * rest;
      j.frame_b = rest * j.frame_a;
    }
    j.limited = true;
    j.hi = std::clamp(set.num("swing", 50), 0.0, 180.0) * xf::kDeg;
    j.twist = std::clamp(set.num("twist", 25), 0.0, 180.0) * xf::kDeg;
    const Json& each = set["bones"];
    for (size_t k = 0; each.is_arr() && k < each.size(); ++k)
      if (each[k].str("name") == sc.get(p.body.id)->name) {
        j.hi = each[k].num("swing", j.hi / xf::kDeg) * xf::kDeg;
        j.twist = each[k].num("twist", j.twist / xf::kDeg) * xf::kDeg;
      }
    const DVec3 h = p.body.body.col.half;
    j.pose_damping = set.num("damping", 2) * p.body.body.mass * (h.x * h.x + h.y * h.y + h.z * h.z);
  }
  for (size_t i = 0; i < out.parts.size(); ++i)
    for (size_t k = i + 1; k < out.parts.size(); ++k) {
      const phys::Body& a = out.parts[k].body.body;
      if (phys::overlaps(phys::Probe::box(a.pos, a.col.half, a.rot), out.parts[i].body.body)) out.apart.push_back({int(i), int(k)});
    }
  return out;
}

const char* ragdoll_schema() {
  return R"J({"type":"object","additionalProperties":false,"properties":{
    "mass":{"type":"number","minimum":0.1,"maximum":1000000,"default":70,"title":"온몸 무게 (kg)"},
    "swing":{"type":"number","minimum":0,"maximum":180,"default":50,"title":"관절이 벌어지는 각 (도)"},
    "twist":{"type":"number","minimum":0,"maximum":180,"default":25,"title":"관절이 비틀리는 각 (도)"},
    "damping":{"type":"number","minimum":0,"maximum":100,"default":2,"title":"관절의 뻑뻑함"},
    "smallest":{"type":"number","minimum":0,"maximum":1,"default":0.09,"title":"따로 움직일 가장 작은 뼈 (온몸 크기에 대한 비율)"},
    "layer":{"type":"string","maxLength":40,"default":"","title":"충돌 층 (비면 기본)"},
    "bones":{"type":"array","default":[],"maxItems":200,"title":"뼈마다 다른 한계","items":{"type":"object","additionalProperties":false,"required":["name"],
      "properties":{"name":{"type":"string","title":"뼈 이름"},"swing":{"type":"number","minimum":0,"maximum":180,"title":"벌어지는 각 (도)"},"twist":{"type":"number","minimum":0,"maximum":180,"title":"비틀리는 각 (도)"}}}}}})J";
}

}  // namespace prism::editor
