#include "prism/editor/mirrors.hpp"

#include <algorithm>
#include <cmath>

#include "prism/editor/geometry.hpp"
#include "prism/editor/xform.hpp"

namespace prism::editor {

MirrorSettings mirror_settings(const Json& mesh) {
  MirrorSettings m;
  if (!mesh.is_obj()) return m;
  m.mirror = mesh.flag("mirror", m.mirror);
  m.reflectance = std::clamp(mesh.num("mirror_reflectance", m.reflectance), 0.0, 1.0);
  if (const Json& t = mesh["mirror_tint"]; t.is_arr() && t.size() == 3)
    m.tint = {std::clamp(t[0].as_num(), 0.0, 1.0), std::clamp(t[1].as_num(), 0.0, 1.0), std::clamp(t[2].as_num(), 0.0, 1.0)};
  m.roughness = std::clamp(mesh.num("mirror_roughness", m.roughness), 0.0, 0.2);
  return m;
}

DVec3 mirror_color(const MirrorSettings& m) {
  return {m.tint.x * m.reflectance, m.tint.y * m.reflectance, m.tint.z * m.reflectance};
}

bool is_mirror_plane(const Node& node) {
  const Json& mesh = node.components["mesh"];
  return mesh.is_obj() && mesh.flag("mirror", false) && node_shape(node) == "plane";
}

std::vector<MirrorPlane> scene_mirrors(const Scene& scene, DVec3 origin, const std::function<bool(NodeId)>& visible,
                                       const std::set<NodeId>* among) {
  std::vector<MirrorPlane> out;
  for (const NodeId id : among ? *among : scene.with("mesh")) {
    const Node* found = scene.get(id);
    if (!found || !is_mirror_plane(*found)) continue;
    const Node& node = *found;
    if (visible && !visible(id)) continue;
    const xf::Affine w = node_world(scene, id) * shape_local(node);
    const DVec3 vx = w.vector({1, 0, 0}), vy = w.vector({0, 1, 0}), vz = w.vector({0, 0, 1});
    DVec3 n{vz.y * vx.z - vz.z * vx.y, vz.z * vx.x - vz.x * vx.z, vz.x * vx.y - vz.y * vx.x};  // z × x = 판의 위
    const double nl = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    if (nl < 1e-12) continue;
    n = {n.x / nl, n.y / nl, n.z / nl};
    if (n.x * vy.x + n.y * vy.y + n.z * vy.z < 0) n = {-n.x, -n.y, -n.z};  // 음수 크기로 뒤집혔으면 +Y 쪽으로
    MirrorPlane p;
    p.id = id;
    p.point = w.t + origin;
    p.normal = n;
    p.half_u = {vx.x * 0.5, vx.y * 0.5, vx.z * 0.5};
    p.half_v = {vz.x * 0.5, vz.y * 0.5, vz.z * 0.5};
    p.radius = 0.5 * std::sqrt(vx.x * vx.x + vx.y * vx.y + vx.z * vx.z + vz.x * vz.x + vz.y * vz.y + vz.z * vz.z);
    out.push_back(p);
  }
  std::sort(out.begin(), out.end(), [](const MirrorPlane& a, const MirrorPlane& b) { return a.id < b.id; });
  return out;
}

}  // namespace prism::editor
