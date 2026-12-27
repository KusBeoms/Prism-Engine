// 노드 편집 상태(숨김·잠금·클릭 안 됨·레이어), 아웃라이너 찾기, 셀 묶기.
#include "prism/editor/state.hpp"
#include "prism/editor/material.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

#include "prism/editor/geometry.hpp"
#include "prism/world/origin.hpp"

namespace prism::editor {
namespace {

std::string lower(std::string_view s) {
  std::string out(s);
  std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return char(std::tolower(c)); });
  return out;
}

bool contains(std::string_view text, std::string_view needle) {
  return lower(text).find(lower(needle)) != std::string::npos;
}

}  // namespace

NodeFlags own_flags(const Node& node) {
  NodeFlags f;
  f.off = node.off;
  const Json& s = node.components["state"];
  if (!s.is_obj()) return f;
  f.hidden = s.flag("hidden", false);
  f.locked = s.flag("locked", false);
  f.unpickable = s.flag("unpickable", false);
  f.layer = s.str("layer");
  return f;
}

const Json* find_layer(const Scene& scene, std::string_view name) {
  for (auto& l : scene.layers().arr())
    if (l.is_obj() && l.str("name") == name) return &l;
  return nullptr;
}

NodeFlags effective_flags(const Scene& scene, NodeId id) {
  NodeFlags out;
  const Node* n = scene.get(id);
  if (!n) return out;
  out = own_flags(*n);
  for (NodeId p = n->parent; p;) {
    const Node* pn = scene.get(p);
    if (!pn) break;
    const NodeFlags pf = own_flags(*pn);
    out.off = out.off || pf.off;
    out.hidden = out.hidden || pf.hidden;
    out.locked = out.locked || pf.locked;
    out.unpickable = out.unpickable || pf.unpickable;
    if (out.layer.empty()) out.layer = pf.layer;  // 레이어도 물려받는다 (자식이 따로 정하지 않았으면)
    p = pn->parent;
  }
  if (!out.layer.empty())
    if (const Json* l = find_layer(scene, out.layer)) {
      out.hidden = out.hidden || !l->flag("visible", true);
      out.locked = out.locked || l->flag("locked", false);
    }
  out.off_only = out.off && !out.hidden;
  out.hidden = out.hidden || out.off;
  return out;
}

std::string first_locked(const Scene& scene, const std::vector<NodeId>& ids) {
  for (NodeId id : ids)
    if (const Node* n = scene.get(id); n && effective_flags(scene, id).locked) return n->name;
  return {};
}

std::string node_kind(const Node& node) {
  const Json& c = node.components;
  if (c["mesh"].is_obj()) return "mesh";
  if (c["light"].is_obj()) return "light";
  if (c["camera"].is_obj()) return "camera";
  for (auto& [k, v] : c.obj())
    if (k != "transform" && k != "state" && k != "tag") return k;
  return "folder";
}

NodeQuery parse_query(std::string_view text) {
  NodeQuery q;
  size_t i = 0;
  while (i < text.size()) {
    while (i < text.size() && text[i] == ' ') ++i;
    size_t j = i;
    while (j < text.size() && text[j] != ' ') ++j;
    const std::string word(text.substr(i, j - i));
    i = j;
    if (word.empty()) continue;
    const size_t colon = word.find(':');
    if (colon != std::string::npos && colon > 0 && colon + 1 < word.size()) {
      const std::string key = lower(word.substr(0, colon)), value = word.substr(colon + 1);
      if (key == "t" || key == "type" || key == "종류") { q.kind = lower(value); continue; }
      if (key == "tag" || key == "태그") { q.tag = value; continue; }
      if (key == "mat" || key == "material" || key == "재질") { q.material = value; continue; }
      if (key == "layer" || key == "레이어") { q.layer = value; continue; }
      if (key == "comp" || key == "컴포넌트") { q.component = value; continue; }
    }
    q.words.push_back(word);
  }
  // 한글 종류 이름
  static const std::pair<const char*, const char*> kKinds[] = {
      {"메시", "mesh"}, {"광원", "light"}, {"빛", "light"}, {"카메라", "camera"}, {"폴더", "folder"}, {"빈", "folder"}, {"데칼", "decal"}};
  for (auto& [ko, en] : kKinds)
    if (q.kind == ko) q.kind = en;
  return q;
}

bool node_matches(const Node& node, const NodeQuery& q) {
  for (auto& w : q.words)
    if (!contains(node.name, w)) return false;
  if (!q.kind.empty() && node_kind(node) != q.kind) return false;
  const Json& c = node.components;
  if (!q.component.empty() && !c[q.component].is_obj()) return false;
  if (!q.tag.empty()) {
    bool hit = false;
    if (const Json& tags = c["tag"]["tags"]; tags.is_arr())
      for (auto& t : tags.arr()) hit = hit || (t.is_str() && contains(t.as_str(), q.tag));
    if (!hit) return false;
  }
  if (!q.material.empty()) {
    std::string m;
    if (c["material"].is_obj()) m = c["material"].str("name", c["material"].stringify());
    else if (c["decal"].is_obj()) {
      // 데칼: 재질 에셋 id와 이름
      m = c["decal"].str("material");
      if (const Material* mt = m.empty() ? nullptr : material_store().resolve(m)) m += " " + mt->name;
    } else if (c["mesh"].is_obj()) {
      m = c["mesh"].str("material");
      // 입힌 재질 에셋의 이름
      if (const Json& mats = c["mesh"]["materials"]; mats.is_arr())
        for (auto& x : mats.arr())
          if (x.is_str() && !x.as_str().empty())
            if (const Material* mt = material_store().resolve(x.as_str())) m += " " + mt->name;
      // 기본 도형은 색으로 찾는다: #rrggbb
      if (const Json& col = c["mesh"]["color"]; col.is_arr() && col.size() == 3) {
        char hex[8];
        auto b = [&](size_t k) { return unsigned(std::lround(std::clamp(col[k].as_num(), 0.0, 1.0) * 255.0)); };
        std::snprintf(hex, sizeof hex, "#%02x%02x%02x", b(0), b(1), b(2));
        m += std::string(" ") + hex;
      }
    }
    if (m.empty() || !contains(m, q.material)) return false;
  }
  if (!q.layer.empty() && !contains(own_flags(node).layer, q.layer)) return false;
  return true;
}

std::vector<NodeId> find_nodes(const Scene& scene, const NodeQuery& q) {
  std::vector<NodeId> out;
  for (auto& [id, n] : scene.nodes())
    if (node_matches(n, q)) out.push_back(id);
  return out;
}

CellKey node_cell(const Scene& scene, NodeId id, DVec3 origin) {
  NodeId top = id;
  for (const Node* n = scene.get(id); n && n->parent; n = scene.get(n->parent)) top = n->parent;
  const xf::Affine w = node_world(scene, top);
  const DVec3 p = origin + w.t;
  const CellPos c = to_cell(p.x, p.z);
  return {int(c.cx), int(c.cz)};
}

uint64_t content_hash(std::string_view bytes) {
  uint64_t h = 1469598103934665603ull;
  for (unsigned char ch : bytes) {
    h ^= ch;
    h *= 1099511628211ull;
  }
  return h;
}

}  // namespace prism::editor
