// COLLADA(.dae) 1.4·1.5 읽고 쓰기. 메시(triangles·polylist·polygons), 노드 계층(matrix·translate·rotate·scale,
// instance_node), 재질 색과 바탕 그림, 단위·위쪽 축. 컨트롤러(스킨)·애니메이션·카메라·빛은 읽지 않는다.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <set>
#include <sstream>

#include "mesh_io_internal.hpp"

namespace prism::editor::mio {

namespace fs = std::filesystem;

namespace {

// ---------------------------------------------------------------- 작은 XML

struct XNode {
  std::string name;
  std::vector<std::pair<std::string, std::string>> attrs;
  std::string text;
  std::vector<XNode> kids;
  std::string attr(std::string_view k) const {
    for (const auto& [a, v] : attrs)
      if (a == k) return v;
    return {};
  }
  const XNode* child(std::string_view n) const {
    for (const XNode& k : kids)
      if (k.name == n) return &k;
    return nullptr;
  }
};

struct XmlReader {
  std::string_view s;
  size_t i = 0;
  std::string error;

  bool fail(std::string why) {
    if (error.empty()) error = std::move(why);
    return false;
  }
  static void decode(std::string_view raw, std::string* out) {
    for (size_t k = 0; k < raw.size(); ++k) {
      if (raw[k] != '&') {
        *out += raw[k];
        continue;
      }
      const size_t e = raw.find(';', k);
      if (e == std::string_view::npos || e - k > 10) {
        *out += '&';
        continue;
      }
      const std::string_view ent = raw.substr(k + 1, e - k - 1);
      if (ent == "lt") *out += '<';
      else if (ent == "gt") *out += '>';
      else if (ent == "amp") *out += '&';
      else if (ent == "quot") *out += '"';
      else if (ent == "apos") *out += '\'';
      else if (!ent.empty() && ent[0] == '#') {
        const long cp = ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X')
                            ? std::strtol(std::string(ent.substr(2)).c_str(), nullptr, 16)
                            : std::strtol(std::string(ent.substr(1)).c_str(), nullptr, 10);
        // UTF-8로
        if (cp < 0x80) *out += char(cp);
        else if (cp < 0x800) { *out += char(0xC0 | (cp >> 6)); *out += char(0x80 | (cp & 63)); }
        else if (cp < 0x10000) { *out += char(0xE0 | (cp >> 12)); *out += char(0x80 | ((cp >> 6) & 63)); *out += char(0x80 | (cp & 63)); }
        else { *out += char(0xF0 | (cp >> 18)); *out += char(0x80 | ((cp >> 12) & 63)); *out += char(0x80 | ((cp >> 6) & 63)); *out += char(0x80 | (cp & 63)); }
      } else {
        out->append(raw.substr(k, e - k + 1));
      }
      k = e;
    }
  }
  bool skip_misc() {
    for (;;) {
      while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
      if (s.substr(i, 4) == "<!--") {
        const size_t e = s.find("-->", i + 4);
        if (e == std::string_view::npos) return fail("XML 주석이 닫히지 않음");
        i = e + 3;
      } else if (s.substr(i, 2) == "<?" || s.substr(i, 2) == "<!") {
        const size_t e = s.find('>', i);
        if (e == std::string_view::npos) return fail("XML 선언이 닫히지 않음");
        i = e + 1;
      } else {
        return true;
      }
    }
  }
  static std::string_view strip_ns(std::string_view n) {
    const size_t c = n.find(':');
    return c == std::string_view::npos ? n : n.substr(c + 1);
  }
  bool element(XNode* n, int depth) {
    if (depth > 256) return fail("XML이 너무 깊음");
    if (i >= s.size() || s[i] != '<') return fail("XML 요소가 아님");
    ++i;
    size_t a = i;
    while (i < s.size() && !std::isspace(static_cast<unsigned char>(s[i])) && s[i] != '>' && s[i] != '/') ++i;
    n->name.assign(strip_ns(s.substr(a, i - a)));
    for (;;) {
      while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
      if (i >= s.size()) return fail("XML 요소가 닫히지 않음");
      if (s[i] == '/') {
        if (i + 1 >= s.size() || s[i + 1] != '>') return fail("XML /> 가 이상함");
        i += 2;
        return true;
      }
      if (s[i] == '>') {
        ++i;
        break;
      }
      a = i;
      while (i < s.size() && s[i] != '=' && !std::isspace(static_cast<unsigned char>(s[i]))) ++i;
      std::string key(s.substr(a, i - a));
      while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
      if (i >= s.size() || s[i] != '=') return fail("XML 속성에 = 가 없음");
      ++i;
      while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
      if (i >= s.size() || (s[i] != '"' && s[i] != '\'')) return fail("XML 속성 값에 따옴표가 없음");
      const char q = s[i++];
      a = i;
      while (i < s.size() && s[i] != q) ++i;
      if (i >= s.size()) return fail("XML 속성 값이 닫히지 않음");
      std::string v;
      decode(s.substr(a, i - a), &v);
      ++i;
      n->attrs.push_back({std::move(key), std::move(v)});
    }
    // 내용
    for (;;) {
      a = i;
      while (i < s.size() && s[i] != '<') ++i;
      if (i > a) decode(s.substr(a, i - a), &n->text);
      if (i >= s.size()) return fail("XML </" + n->name + "> 가 없음");
      if (s.substr(i, 2) == "</") {
        const size_t e = s.find('>', i);
        if (e == std::string_view::npos) return fail("XML 닫는 태그가 이상함");
        i = e + 1;
        return true;
      }
      if (s.substr(i, 4) == "<!--") {
        const size_t e = s.find("-->", i + 4);
        if (e == std::string_view::npos) return fail("XML 주석이 닫히지 않음");
        i = e + 3;
        continue;
      }
      if (s.substr(i, 9) == "<![CDATA[") {
        const size_t e = s.find("]]>", i + 9);
        if (e == std::string_view::npos) return fail("CDATA가 닫히지 않음");
        n->text.append(s.substr(i + 9, e - i - 9));
        i = e + 3;
        continue;
      }
      if (s.substr(i, 2) == "<?") {
        const size_t e = s.find("?>", i);
        if (e == std::string_view::npos) return fail("XML 처리 지시가 닫히지 않음");
        i = e + 2;
        continue;
      }
      XNode k;
      if (!element(&k, depth + 1)) return false;
      n->kids.push_back(std::move(k));
    }
  }
};

void numbers(const std::string& text, std::vector<double>* out) {
  const char* p = text.c_str();
  char* e = nullptr;
  for (;;) {
    while (*p && std::isspace(static_cast<unsigned char>(*p))) ++p;
    if (!*p) break;
    const double v = std::strtod(p, &e);
    if (e == p) {  // 수가 아닌 낱말(true·false 등)은 건너뛴다
      while (*p && !std::isspace(static_cast<unsigned char>(*p))) ++p;
      continue;
    }
    out->push_back(v);
    p = e;
  }
}

std::string ref_id(std::string u) {
  if (!u.empty() && u[0] == '#') u.erase(0, 1);
  return u;
}

struct Dae {
  std::map<std::string, const XNode*> ids;
  std::map<std::string, const XNode*> sids;  // 효과 안 newparam(sid)
  void index(const XNode& n) {
    const std::string id = n.attr("id");
    if (!id.empty()) ids[id] = &n;
    for (const XNode& k : n.kids) index(k);
  }
  const XNode* find(const std::string& url) const {
    auto it = ids.find(ref_id(url));
    return it == ids.end() ? nullptr : it->second;
  }
};

struct Source {
  std::vector<double> data;
  size_t stride = 1;
};

bool read_source(const XNode* src, Source* out) {
  if (!src) return false;
  const XNode* fa = src->child("float_array");
  if (!fa) fa = src->child("int_array");
  if (!fa) return false;
  numbers(fa->text, &out->data);
  out->stride = 1;
  if (const XNode* tc = src->child("technique_common"))
    if (const XNode* acc = tc->child("accessor")) {
      const long st = std::strtol(acc->attr("stride").c_str(), nullptr, 10);
      if (st > 0) out->stride = size_t(st);
    }
  return true;
}

// 효과 안 newparam을 sid로 찾는다
const XNode* find_param(const XNode& scope, const std::string& sid) {
  for (const XNode& k : scope.kids) {
    if (k.name == "newparam" && k.attr("sid") == sid) return &k;
    if (const XNode* f = find_param(k, sid)) return f;
  }
  return nullptr;
}

const XNode* find_deep(const XNode& n, std::string_view name) {
  for (const XNode& k : n.kids) {
    if (k.name == name) return &k;
    if (const XNode* f = find_deep(k, name)) return f;
  }
  return nullptr;
}

std::string image_file(const XNode* img) {
  if (!img) return {};
  const XNode* init = img->child("init_from");
  if (!init) return {};
  if (const XNode* r = init->child("ref")) return r->text;  // 1.5
  return init->text;
}

MeshMaterial dae_material(const Dae& d, const XNode* mat, const std::string& base_dir, ImportReport* rep) {
  MeshMaterial mm;
  if (!mat) return mm;
  mm.name = mat->attr("name").empty() ? mat->attr("id") : mat->attr("name");
  const XNode* ie = mat->child("instance_effect");
  const XNode* eff = ie ? d.find(ie->attr("url")) : nullptr;
  if (!eff) return mm;
  const XNode* diffuse = find_deep(*eff, "diffuse");
  if (!diffuse) return mm;
  if (const XNode* c = diffuse->child("color")) {
    std::vector<double> v;
    numbers(c->text, &v);
    if (v.size() >= 3) mm.color = {float(v[0]), float(v[1]), float(v[2])};
  }
  // sampler2D → surface → image (1.4), 또는 sampler2D/instance_image (1.5), 또는 바로 image id
  auto file_of = [&](const XNode* t) {
    const std::string tex = t->attr("texture");
    std::string file;
    if (const XNode* sp = find_param(*eff, tex)) {
      if (const XNode* s2 = sp->child("sampler2D")) {
        if (const XNode* ii = s2->child("instance_image")) file = image_file(d.find(ii->attr("url")));
        else if (const XNode* so = s2->child("source")) {
          if (const XNode* surf_p = find_param(*eff, so->text))
            if (const XNode* surf = surf_p->child("surface"))
              if (const XNode* init = surf->child("init_from")) file = image_file(d.find(init->text));
        }
      }
    }
    if (file.empty()) file = image_file(d.find(tex));
    if (file.rfind("file://", 0) == 0) file.erase(0, 7);
    std::replace(file.begin(), file.end(), '\\', '/');
    return file;
  };
  std::string base;
  if (const XNode* t = diffuse->child("texture")) {
    base = file_of(t);
    if (!base.empty()) {
      mm.color = {1, 1, 1};
      const std::string found = find_texture(base_dir, base);
      if (found.empty()) rep->missing_textures.push_back(base);
      mm.texture = found.empty() ? base : found;
    }
  }
  // 비침: transparent(색이나 그림)의 opaque 방식대로 × transparency (COLLADA 1.4.1 "Determining Transparency")
  const XNode* tr = find_deep(*eff, "transparent");
  double amount = 1;
  if (const XNode* t = find_deep(*eff, "transparency"))
    if (const XNode* f = t->child("float")) {
      std::vector<double> v;
      numbers(f->text, &v);
      if (!v.empty()) amount = v[0];
    }
  if (tr) {
    const std::string how = tr->attr("opaque").empty() ? "A_ONE" : tr->attr("opaque");
    if (const XNode* c = tr->child("color")) {
      std::vector<double> v;
      numbers(c->text, &v);
      v.resize(4, 1.0);
      const double lum = 0.212671 * v[0] + 0.71516 * v[1] + 0.072169 * v[2];
      set_opacity(mm, how == "RGB_ZERO" ? 1 - lum * amount : how == "RGB_ONE" ? lum * amount : how == "A_ZERO" ? 1 - v[3] * amount : v[3] * amount, false);
    } else if (const XNode* t = tr->child("texture")) {
      const std::string alpha = file_of(t);
      const bool same = !alpha.empty() && alpha == base && how == "A_ONE";
      set_opacity(mm, how == "A_ONE" ? amount : 1.0, same);
      if (!same) rep->warnings.push_back(mm.name + ": 따로 둔 알파 그림은 못 읽음 (바탕색 그림의 알파에 넣어야 비침): " + alpha);
    }
  }
  return mm;
}

struct Input {
  std::string semantic;
  const XNode* source = nullptr;
  size_t offset = 0;
  long set = 0;
};

bool dae_mesh(const Dae& d, const XNode& mesh, const std::map<std::string, const XNode*>& bindings,
              const std::string& base_dir, ImportReport* rep, MeshData* out, bool* file_normals) {
  std::map<const XNode*, Source> cache;
  auto source = [&](const XNode* n) -> const Source* {
    if (!n) return nullptr;
    auto it = cache.find(n);
    if (it != cache.end()) return &it->second;
    Source s;
    if (!read_source(n, &s)) return nullptr;
    return &(cache[n] = std::move(s));
  };
  // 슬롯: 쓰인 material 기호 순서
  std::vector<std::string> symbols;
  struct Prim {
    const XNode* node;
    uint32_t slot;
  };
  std::vector<Prim> prims;
  bool has_n = false, has_uv = false, has_c = false;
  for (const XNode& p : mesh.kids) {
    if (p.name != "triangles" && p.name != "polylist" && p.name != "polygons") continue;
    const std::string sym = p.attr("material");
    auto it = std::find(symbols.begin(), symbols.end(), sym);
    if (it == symbols.end()) {
      symbols.push_back(sym);
      it = symbols.end() - 1;
    }
    prims.push_back({&p, uint32_t(it - symbols.begin())});
    for (const XNode& in : p.kids) {
      if (in.name != "input") continue;
      const std::string sem = in.attr("semantic");
      if (sem == "NORMAL") has_n = true;
      if (sem == "TEXCOORD") has_uv = true;
      if (sem == "COLOR") has_c = true;
      if (sem == "VERTEX")
        if (const XNode* v = d.find(in.attr("source")))
          for (const XNode& vi : v->kids) {
            if (vi.name != "input") continue;
            const std::string vs = vi.attr("semantic");
            if (vs == "NORMAL") has_n = true;
            if (vs == "TEXCOORD") has_uv = true;
            if (vs == "COLOR") has_c = true;
          }
    }
  }
  *file_normals = has_n;
  PolyBuilder b(has_n, has_uv, has_c);
  for (const Prim& pr : prims) {
    const XNode& p = *pr.node;
    std::vector<Input> inputs;
    size_t stride = 0;
    for (const XNode& in : p.kids) {
      if (in.name != "input") continue;
      Input x;
      x.semantic = in.attr("semantic");
      x.offset = size_t(std::max(0L, std::strtol(in.attr("offset").c_str(), nullptr, 10)));
      x.set = std::strtol(in.attr("set").c_str(), nullptr, 10);
      stride = std::max(stride, x.offset + 1);
      if (x.semantic == "VERTEX") {
        const XNode* v = d.find(in.attr("source"));
        if (!v) continue;
        for (const XNode& vi : v->kids)
          if (vi.name == "input") inputs.push_back({vi.attr("semantic"), d.find(vi.attr("source")), x.offset, 0});
      } else {
        x.source = d.find(in.attr("source"));
        inputs.push_back(x);
      }
    }
    if (stride == 0) continue;
    // 첫 TEXCOORD 묶음만 쓴다
    long uv_set = -1;
    for (const Input& x : inputs)
      if (x.semantic == "TEXCOORD" && (uv_set < 0 || x.set < uv_set)) uv_set = x.set;
    auto corner = [&](const std::vector<double>& idx, size_t c) {
      V3 pos{}, n{}, col{1, 1, 1};
      V2 uv{};
      for (const Input& x : inputs) {
        const size_t at = c * stride + x.offset;
        if (at >= idx.size()) continue;
        const Source* s = source(x.source);
        if (!s || idx[at] < 0) continue;
        const size_t k = size_t(idx[at]) * s->stride;
        if (k + std::min<size_t>(s->stride, 3) > s->data.size()) continue;
        auto get = [&](size_t j) { return j < s->stride && k + j < s->data.size() ? float(s->data[k + j]) : 0.0f; };
        if (x.semantic == "POSITION") pos = {get(0), get(1), get(2)};
        else if (x.semantic == "NORMAL") n = {get(0), get(1), get(2)};
        else if (x.semantic == "TEXCOORD" && x.set == uv_set) uv = {get(0), 1.0f - get(1)};
        else if (x.semantic == "COLOR") col = {get(0), get(1), get(2)};
      }
      b.corner(pos, n, uv, col);
    };
    auto polygon = [&](const std::vector<double>& idx, size_t first, size_t count) {
      b.begin(pr.slot);
      for (size_t c = 0; c < count; ++c) corner(idx, first + c);
      b.end();
    };
    if (p.name == "triangles") {
      std::vector<double> idx;
      if (const XNode* pn = p.child("p")) numbers(pn->text, &idx);
      const size_t corners = idx.size() / stride;
      for (size_t c = 0; c + 3 <= corners; c += 3) polygon(idx, c, 3);
    } else if (p.name == "polylist") {
      std::vector<double> idx, vc;
      if (const XNode* pn = p.child("p")) numbers(pn->text, &idx);
      if (const XNode* vn = p.child("vcount")) numbers(vn->text, &vc);
      size_t c = 0;
      for (double n : vc) {
        const size_t k = size_t(std::max(0.0, n));
        if ((c + k) * stride > idx.size()) break;
        polygon(idx, c, k);
        c += k;
      }
    } else {
      for (const XNode& pn : p.kids) {
        if (pn.name != "p") continue;  // ph(구멍)는 바깥 고리만
        std::vector<double> idx;
        numbers(pn.text, &idx);
        polygon(idx, 0, idx.size() / stride);
      }
      for (const XNode& ph : p.kids)
        if (ph.name == "ph")
          if (const XNode* pn = ph.child("p")) {
            std::vector<double> idx;
            numbers(pn->text, &idx);
            polygon(idx, 0, idx.size() / stride);
          }
    }
  }
  std::vector<MeshMaterial> mats;
  for (const std::string& sym : symbols) {
    auto it = bindings.find(sym);
    const XNode* m = it != bindings.end() ? it->second : d.find(sym);
    MeshMaterial mm = dae_material(d, m, base_dir, rep);
    if (mm.name.empty()) mm.name = sym.empty() ? "재질" : sym;
    mats.push_back(mm);
  }
  *out = b.build(mats);
  return !out->empty();
}

xf::Affine node_transform(const XNode& n) {
  xf::Affine a;
  for (const XNode& k : n.kids) {
    std::vector<double> v;
    if (k.name == "matrix") {
      numbers(k.text, &v);
      if (v.size() < 16) continue;
      xf::Affine m;
      for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) m.l.m[r][c] = v[size_t(r * 4 + c)];
      m.t = {v[3], v[7], v[11]};
      a = a * m;
    } else if (k.name == "translate") {
      numbers(k.text, &v);
      if (v.size() >= 3) a = a * xf::Affine{xf::M3{}, {v[0], v[1], v[2]}};
    } else if (k.name == "rotate") {
      numbers(k.text, &v);
      if (v.size() >= 4 && xf::length({v[0], v[1], v[2]}) > 0)
        a = a * xf::Affine{xf::rot_axis(xf::normalize({v[0], v[1], v[2]}), v[3] * xf::kDeg), {0, 0, 0}};
    } else if (k.name == "scale") {
      numbers(k.text, &v);
      if (v.size() >= 3) {
        xf::M3 s;
        s.m[0][0] = v[0];
        s.m[1][1] = v[1];
        s.m[2][2] = v[2];
        a = a * xf::Affine{s, {0, 0, 0}};
      }
    }
  }
  return a;
}

}  // namespace

bool read_dae(std::string_view bytes, const std::string& base_dir, const std::string& name, ImportResult* out,
              FileHints* hints, std::string* error) {
  auto fail = [&](const std::string& why) {
    if (error) *error = why;
    return false;
  };
  XmlReader xr;
  xr.s = bytes;
  XNode root;
  if (!xr.skip_misc() || !xr.element(&root, 0)) return fail("DAE를 읽을 수 없음: " + xr.error);
  if (root.name != "COLLADA") return fail("COLLADA 파일이 아님");
  Dae d;
  d.index(root);
  if (const XNode* asset = root.child("asset")) {
    if (const XNode* u = asset->child("unit")) {
      const double m = std::strtod(u->attr("meter").c_str(), nullptr);
      if (m > 0) hints->meters_per_unit = m;
    }
    if (const XNode* up = asset->child("up_axis")) {
      std::string t = up->text;
      t.erase(std::remove_if(t.begin(), t.end(), [](char c) { return std::isspace(static_cast<unsigned char>(c)); }), t.end());
      hints->up = t == "Z_UP" ? "z" : "y";
      if (t == "X_UP") out->report.warnings.push_back("X축이 위인 DAE: Y가 위로 읽음");
    }
  }
  if (hints->meters_per_unit <= 0) hints->meters_per_unit = 1.0;
  if (root.child("library_controllers")) out->report.warnings.push_back("DAE의 스킨·뼈대는 아직 읽지 않음");
  if (root.child("library_animations")) out->report.warnings.push_back("DAE의 애니메이션은 아직 읽지 않음");
  std::map<std::string, int> mesh_cache;
  auto geometry = [&](const XNode& ig) -> int {
    const XNode* geo = d.find(ig.attr("url"));
    const XNode* mesh = geo ? geo->child("mesh") : nullptr;
    if (!mesh) {
      if (geo) out->report.warnings.push_back("메시가 아닌 DAE 기하는 건너뜀: " + geo->attr("id"));
      return -1;
    }
    std::map<std::string, const XNode*> bind;
    std::string key = geo->attr("id");
    if (const XNode* bm = ig.child("bind_material"))
      if (const XNode* tc = bm->child("technique_common"))
        for (const XNode& im : tc->kids)
          if (im.name == "instance_material") {
            bind[im.attr("symbol")] = d.find(im.attr("target"));
            key += "|" + im.attr("symbol") + "=" + im.attr("target");
          }
    auto it = mesh_cache.find(key);
    if (it != mesh_cache.end()) return it->second;
    MeshAsset a;
    a.name = geo->attr("name").empty() ? geo->attr("id") : geo->attr("name");
    bool fn = false;
    if (!dae_mesh(d, *mesh, bind, base_dir, &out->report, &a.data, &fn)) return mesh_cache[key] = -1;
    if (!fn) a.data.compute_normals();
    if (looks_flipped(a.data, fn)) out->report.flipped.push_back(a.name);
    out->meshes.push_back(std::move(a));
    return mesh_cache[key] = int(out->meshes.size()) - 1;
  };
  // 장면
  const XNode* vs = nullptr;
  if (const XNode* sc = root.child("scene"))
    if (const XNode* ivs = sc->child("instance_visual_scene")) vs = d.find(ivs->attr("url"));
  if (!vs)
    if (const XNode* lib = root.child("library_visual_scenes")) vs = lib->child("visual_scene");
  std::function<void(const XNode&, int, int)> walk = [&](const XNode& n, int parent, int depth) {
    if (depth > 64) return;
    ImportedNode node;
    node.name = n.attr("name").empty() ? n.attr("id") : n.attr("name");
    if (node.name.empty()) node.name = name;
    node.parent = parent;
    node.local = node_transform(n);
    std::vector<int> meshes;
    for (const XNode& k : n.kids)
      if (k.name == "instance_geometry") meshes.push_back(geometry(k));
    meshes.erase(std::remove(meshes.begin(), meshes.end(), -1), meshes.end());
    if (!meshes.empty()) node.mesh = meshes[0];
    const int me = int(out->nodes.size());
    out->nodes.push_back(node);
    for (size_t i = 1; i < meshes.size(); ++i)  // 한 노드에 기하가 여럿이면 자식으로
      out->nodes.push_back({node.name + " " + std::to_string(i + 1), me, {}, meshes[i]});
    for (const XNode& k : n.kids) {
      if (k.name == "node") walk(k, me, depth + 1);
      if (k.name == "instance_node")
        if (const XNode* ref = d.find(k.attr("url"))) walk(*ref, me, depth + 1);
    }
  };
  if (vs)
    for (const XNode& k : vs->kids)
      if (k.name == "node") walk(k, -1, 0);
  if (out->meshes.empty())  // 장면이 없으면 기하마다 하나
    if (const XNode* lib = root.child("library_geometries"))
      for (const XNode& g : lib->kids) {
        XNode ig;
        ig.name = "instance_geometry";
        ig.attrs.push_back({"url", "#" + g.attr("id")});
        const int m = geometry(ig);
        if (m >= 0) out->nodes.push_back({out->meshes[size_t(m)].name, -1, {}, m});
      }
  return true;
}

// ---------------------------------------------------------------- 쓰기

namespace {

std::string xml_escape(std::string_view s) {
  std::string o;
  for (char c : s) {
    switch (c) {
      case '<': o += "&lt;"; break;
      case '>': o += "&gt;"; break;
      case '&': o += "&amp;"; break;
      case '"': o += "&quot;"; break;
      case '\'': o += "&apos;"; break;
      default: o += c;
    }
  }
  return o;
}

// id로 쓸 수 있게 (영문·숫자·_·- 밖은 _ )
std::string xml_id(std::string_view s) {
  std::string o;
  for (char c : s) o += std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' ? c : '_';
  if (o.empty() || std::isdigit(static_cast<unsigned char>(o[0]))) o = "m" + o;
  return o;
}

}  // namespace

bool write_dae(const fs::path& path, const std::vector<FlatMesh>& items, const ExportOptions& o, ExportStats* st,
               std::string* error) {
  std::ostringstream x;
  char buf[160];
  const double meter = 1.0 / (o.scale > 0 ? o.scale : 1.0);
  x << "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
       "<COLLADA xmlns=\"http://www.collada.org/2005/11/COLLADASchema\" version=\"1.4.1\">\n"
       "  <asset>\n    <contributor><authoring_tool>Prism Engine</authoring_tool></contributor>\n"
       "    <created>2026-01-01T00:00:00</created>\n    <modified>2026-01-01T00:00:00</modified>\n";
  std::snprintf(buf, sizeof buf, "    <unit name=\"unit\" meter=\"%.9g\"/>\n", meter);
  x << buf << "    <up_axis>" << (o.up == "z" ? "Z_UP" : "Y_UP") << "</up_axis>\n  </asset>\n";
  // 재질 (내용이 같으면 하나)
  struct Mat {
    std::string id;
    MeshMaterial m;
  };
  std::vector<Mat> mats;
  std::vector<std::vector<size_t>> slot_mat(items.size());
  for (size_t i = 0; i < items.size(); ++i)
    for (const MeshMaterial& mm : items[i].mesh.materials) {
      size_t k = 0;
      for (; k < mats.size(); ++k)
        if (mats[k].m.name == mm.name && mats[k].m.color == mm.color && mats[k].m.texture == mm.texture) break;
      if (k == mats.size()) mats.push_back({"mat" + std::to_string(k) + "_" + xml_id(mm.name), mm});
      slot_mat[i].push_back(k);
    }
  std::vector<std::string> images;
  for (const Mat& m : mats)
    if (!m.m.texture.empty() && std::find(images.begin(), images.end(), m.m.texture) == images.end())
      images.push_back(m.m.texture);
  if (!images.empty()) {
    x << "  <library_images>\n";
    for (size_t i = 0; i < images.size(); ++i)
      x << "    <image id=\"img" << i << "\" name=\"img" << i << "\"><init_from>" << xml_escape(images[i])
        << "</init_from></image>\n";
    x << "  </library_images>\n";
  }
  x << "  <library_effects>\n";
  for (const Mat& m : mats) {
    x << "    <effect id=\"" << m.id << "-fx\">\n      <profile_COMMON>\n";
    long img = -1;
    if (!m.m.texture.empty()) {
      img = long(std::find(images.begin(), images.end(), m.m.texture) - images.begin());
      x << "        <newparam sid=\"img" << img << "-surface\"><surface type=\"2D\"><init_from>img" << img
        << "</init_from></surface></newparam>\n";
      x << "        <newparam sid=\"img" << img << "-sampler\"><sampler2D><source>img" << img
        << "-surface</source></sampler2D></newparam>\n";
    }
    x << "        <technique sid=\"common\">\n          <lambert>\n            <diffuse>";
    if (img >= 0) {
      x << "<texture texture=\"img" << img << "-sampler\" texcoord=\"UVMap\"/>";
    } else {
      std::snprintf(buf, sizeof buf, "<color sid=\"diffuse\">%.6g %.6g %.6g 1</color>", double(m.m.color[0]),
                    double(m.m.color[1]), double(m.m.color[2]));
      x << buf;
    }
    x << "</diffuse>\n          </lambert>\n        </technique>\n      </profile_COMMON>\n    </effect>\n";
  }
  x << "  </library_effects>\n  <library_materials>\n";
  for (const Mat& m : mats)
    x << "    <material id=\"" << m.id << "\" name=\"" << xml_escape(m.m.name.empty() ? m.id : m.m.name)
      << "\"><instance_effect url=\"#" << m.id << "-fx\"/></material>\n";
  x << "  </library_materials>\n  <library_geometries>\n";
  auto floats = [&](const std::string& id, const std::vector<float>& v, size_t stride, const char* params) {
    x << "        <source id=\"" << id << "\">\n          <float_array id=\"" << id << "-array\" count=\"" << v.size()
      << "\">";
    for (size_t i = 0; i < v.size(); ++i) {
      std::snprintf(buf, sizeof buf, i ? " %.7g" : "%.7g", double(v[i]));
      x << buf;
    }
    x << "</float_array>\n          <technique_common><accessor source=\"#" << id << "-array\" count=\""
      << v.size() / stride << "\" stride=\"" << stride << "\">";
    for (const char* p = params; *p; ++p) x << "<param name=\"" << *p << "\" type=\"float\"/>";
    x << "</accessor></technique_common>\n        </source>\n";
  };
  for (size_t i = 0; i < items.size(); ++i) {
    const MeshData& m = items[i].mesh;
    const std::string gid = "geom" + std::to_string(i);
    x << "    <geometry id=\"" << gid << "\" name=\"" << xml_escape(items[i].name) << "\">\n      <mesh>\n";
    std::vector<float> pos, nrm, uv, col;
    for (const auto& p : m.positions) pos.insert(pos.end(), p.begin(), p.end());
    for (const auto& n : m.normals) nrm.insert(nrm.end(), n.begin(), n.end());
    for (const auto& t : m.uvs) uv.insert(uv.end(), {t[0], 1.0f - t[1]});
    for (const auto& c : m.colors) col.insert(col.end(), c.begin(), c.end());
    const bool has_n = m.normals.size() == m.positions.size(), has_uv = !m.uvs.empty() && m.uvs.size() == m.positions.size(),
               has_c = !m.colors.empty() && m.colors.size() == m.positions.size();
    floats(gid + "-pos", pos, 3, "XYZ");
    if (has_n) floats(gid + "-nrm", nrm, 3, "XYZ");
    if (has_uv) floats(gid + "-uv", uv, 2, "ST");
    if (has_c) floats(gid + "-col", col, 3, "RGB");
    x << "        <vertices id=\"" << gid << "-vtx\"><input semantic=\"POSITION\" source=\"#" << gid
      << "-pos\"/></vertices>\n";
    for (const auto& s : m.subs) {
      x << "        <triangles material=\"slot" << s.material << "\" count=\"" << s.count / 3 << "\">\n";
      x << "          <input semantic=\"VERTEX\" source=\"#" << gid << "-vtx\" offset=\"0\"/>\n";
      if (has_n) x << "          <input semantic=\"NORMAL\" source=\"#" << gid << "-nrm\" offset=\"0\"/>\n";
      if (has_uv) x << "          <input semantic=\"TEXCOORD\" source=\"#" << gid << "-uv\" offset=\"0\" set=\"0\"/>\n";
      if (has_c) x << "          <input semantic=\"COLOR\" source=\"#" << gid << "-col\" offset=\"0\"/>\n";
      x << "          <p>";
      for (uint32_t k = 0; k < s.count; ++k) x << (k ? " " : "") << m.indices[s.first + k];
      x << "</p>\n        </triangles>\n";
    }
    x << "      </mesh>\n    </geometry>\n";
    st->triangles += m.triangles();
  }
  x << "  </library_geometries>\n  <library_visual_scenes>\n    <visual_scene id=\"Scene\" name=\"Scene\">\n";
  for (size_t i = 0; i < items.size(); ++i) {
    const std::string nid = "node" + std::to_string(i);
    x << "      <node id=\"" << nid << "\" name=\"" << xml_escape(items[i].name) << "\" type=\"NODE\">\n"
      << "        <matrix sid=\"transform\">1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1</matrix>\n"
      << "        <instance_geometry url=\"#geom" << i << "\">\n          <bind_material><technique_common>\n";
    for (const auto& s : items[i].mesh.subs) {
      if (s.material >= slot_mat[i].size()) continue;
      x << "            <instance_material symbol=\"slot" << s.material << "\" target=\"#" << mats[slot_mat[i][s.material]].id
        << "\"><bind_vertex_input semantic=\"UVMap\" input_semantic=\"TEXCOORD\" input_set=\"0\"/></instance_material>\n";
    }
    x << "          </technique_common></bind_material>\n        </instance_geometry>\n      </node>\n";
  }
  x << "    </visual_scene>\n  </library_visual_scenes>\n  <scene><instance_visual_scene url=\"#Scene\"/></scene>\n"
       "</COLLADA>\n";
  if (!write_file(path, x.str(), error)) return false;
  st->files = {path.string()};
  return true;
}

}  // namespace prism::editor::mio
