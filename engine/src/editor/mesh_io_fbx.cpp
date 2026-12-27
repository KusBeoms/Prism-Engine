// FBX 읽고 쓰기. 읽기: 이진(7.x, 32·64비트 오프셋, zlib 배열)과 글(7.x). 쓰기: 이진 7.4.
// 메시, 노드 계층(이동·회전(순서·Pre/Post)·크기·피벗), 기하 변형, 법선·UV·정점색, 재질 색과 바탕 그림을 다룬다.
// 뼈대·스킨·애니메이션·블렌드셰이프·NURBS는 읽지 않는다 (경고로 알린다).
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <set>

#include "mesh_io_internal.hpp"
#include "prism/image/image.hpp"

namespace prism::editor::mio {

namespace fs = std::filesystem;

namespace {

// ---------------------------------------------------------------- 나무

struct Prop {
  char type = 0;  // 'n' 수, 's' 글, 'a' 배열
  double num = 0;
  int64_t integer = 0;
  std::string str;
  std::vector<double> arr;
};

struct FNode {
  std::string name;
  std::vector<Prop> props;
  std::vector<FNode> kids;
  const FNode* child(std::string_view n) const {
    for (const FNode& k : kids)
      if (k.name == n) return &k;
    return nullptr;
  }
  double num(size_t i, double d = 0) const { return i < props.size() && props[i].type == 'n' ? props[i].num : d; }
  int64_t id(size_t i) const { return i < props.size() && props[i].type == 'n' ? props[i].integer : 0; }
  std::string str(size_t i) const { return i < props.size() && props[i].type == 's' ? props[i].str : std::string(); }
  const std::vector<double>* arr(size_t i = 0) const {
    return i < props.size() && props[i].type == 'a' ? &props[i].arr : nullptr;
  }
};

// ---------------------------------------------------------------- 이진 읽기

struct BinReader {
  std::string_view b;
  bool wide = false;
  std::string error;

  template <class T>
  bool get(size_t off, T* v) const {
    if (off + sizeof(T) > b.size()) return false;
    std::memcpy(v, b.data() + off, sizeof(T));
    return true;
  }
  bool fail(std::string why) {
    if (error.empty()) error = std::move(why);
    return false;
  }

  bool prop(size_t& off, Prop* p) {
    char t = 0;
    if (!get(off, &t)) return fail("FBX 속성이 잘림");
    ++off;
    auto scalar = [&](auto v, bool is_int) {
      if (!get(off, &v)) return fail("FBX 값이 잘림");
      off += sizeof(v);
      p->type = 'n';
      p->num = double(v);
      p->integer = is_int ? int64_t(v) : int64_t(std::llround(double(v)));
      return true;
    };
    switch (t) {
      case 'Y': return scalar(int16_t{}, true);
      case 'C': return scalar(uint8_t{}, true);
      case 'I': return scalar(int32_t{}, true);
      case 'F': return scalar(float{}, false);
      case 'D': return scalar(double{}, false);
      case 'L': return scalar(int64_t{}, true);
      case 'S':
      case 'R': {
        uint32_t len = 0;
        if (!get(off, &len) || off + 4 + len > b.size()) return fail("FBX 글이 잘림");
        p->type = 's';
        p->str.assign(b.data() + off + 4, len);
        off += 4 + size_t(len);
        return true;
      }
      case 'f':
      case 'd':
      case 'l':
      case 'i':
      case 'b': {
        uint32_t count = 0, enc = 0, clen = 0;
        if (!get(off, &count) || !get(off + 4, &enc) || !get(off + 8, &clen) || off + 12 + clen > b.size())
          return fail("FBX 배열이 잘림");
        const size_t es = t == 'd' || t == 'l' ? 8 : t == 'b' ? 1 : 4;
        if (size_t(count) > (size_t(1) << 28)) return fail("FBX 배열이 너무 큼");
        std::vector<uint8_t> raw;
        const uint8_t* src = reinterpret_cast<const uint8_t*>(b.data() + off + 12);
        if (enc == 1) {
          std::string why;
          if (!image::inflate_zlib({src, clen}, &raw, &why)) return fail("FBX 배열을 풀 수 없음: " + why);
        } else if (enc == 0) {
          raw.assign(src, src + clen);
        } else {
          return fail("모르는 FBX 배열 인코딩");
        }
        if (raw.size() < size_t(count) * es) return fail("FBX 배열 크기가 맞지 않음");
        off += 12 + size_t(clen);
        p->type = 'a';
        p->arr.resize(count);
        for (size_t i = 0; i < count; ++i) {
          const uint8_t* q = raw.data() + i * es;
          switch (t) {
            case 'f': { float v; std::memcpy(&v, q, 4); p->arr[i] = double(v); break; }
            case 'd': { double v; std::memcpy(&v, q, 8); p->arr[i] = v; break; }
            case 'l': { int64_t v; std::memcpy(&v, q, 8); p->arr[i] = double(v); break; }
            case 'i': { int32_t v; std::memcpy(&v, q, 4); p->arr[i] = double(v); break; }
            default: p->arr[i] = double(*q); break;
          }
        }
        return true;
      }
      default: return fail(std::string("모르는 FBX 속성 형: ") + t);
    }
  }

  // 노드 하나. 빈 노드(끝 표시)면 *null = true
  bool node(size_t& off, FNode* n, bool* null, int depth) {
    if (depth > 64) return fail("FBX 노드가 너무 깊음");
    uint64_t end = 0, nprops = 0, plen = 0;
    uint8_t namelen = 0;
    if (wide) {
      if (!get(off, &end) || !get(off + 8, &nprops) || !get(off + 16, &plen) || !get(off + 24, &namelen))
        return fail("FBX 노드가 잘림");
      off += 25;
    } else {
      uint32_t e = 0, np = 0, pl = 0;
      if (!get(off, &e) || !get(off + 4, &np) || !get(off + 8, &pl) || !get(off + 12, &namelen))
        return fail("FBX 노드가 잘림");
      end = e;
      nprops = np;
      plen = pl;
      off += 13;
    }
    *null = end == 0;
    if (*null) return true;
    if (end > b.size() || end < off) return fail("FBX 노드 끝이 이상함");
    if (off + namelen > b.size()) return fail("FBX 이름이 잘림");
    n->name.assign(b.data() + off, namelen);
    off += namelen;
    const size_t props_end = off + size_t(plen);
    if (props_end > end) return fail("FBX 속성 길이가 이상함");
    n->props.resize(size_t(std::min<uint64_t>(nprops, 1u << 20)));
    for (Prop& p : n->props)
      if (!prop(off, &p)) return false;
    off = props_end;
    while (off < end) {
      FNode k;
      bool kn = false;
      if (!node(off, &k, &kn, depth + 1)) return false;
      if (kn) break;
      n->kids.push_back(std::move(k));
    }
    off = size_t(end);
    return true;
  }
};

bool parse_binary(std::string_view bytes, FNode* root, uint32_t* version, std::string* error) {
  BinReader r;
  r.b = bytes;
  if (!r.get(23, version)) {
    *error = "FBX 머리가 잘림";
    return false;
  }
  r.wide = *version >= 7500;
  size_t off = 27;
  while (off < bytes.size()) {
    FNode n;
    bool null = false;
    if (!r.node(off, &n, &null, 0)) {
      *error = r.error;
      return false;
    }
    if (null) break;
    root->kids.push_back(std::move(n));
  }
  return true;
}

// ---------------------------------------------------------------- 글 읽기

struct AsciiReader {
  std::string_view s;
  size_t i = 0;
  std::string error;

  bool fail(std::string why) {
    if (error.empty()) {
      size_t line = 1;
      for (size_t k = 0; k < std::min(i, s.size()); ++k)
        if (s[k] == '\n') ++line;
      error = why + " (" + std::to_string(line) + "줄)";
    }
    return false;
  }
  void skip_line_ws() {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r')) ++i;
  }
  void skip_ws() {
    for (;;) {
      while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
      if (i < s.size() && s[i] == ';') {
        while (i < s.size() && s[i] != '\n') ++i;
        continue;
      }
      return;
    }
  }
  static bool word_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '+' || c == '.' || c == '|';
  }
  std::string_view word() {
    const size_t a = i;
    while (i < s.size() && word_char(s[i])) ++i;
    return s.substr(a, i - a);
  }
  static bool number(std::string_view w, double* v) {
    if (w.empty()) return false;
    std::string t(w);
    char* e = nullptr;
    *v = std::strtod(t.c_str(), &e);
    return e && *e == '\0';
  }

  bool value(Prop* p) {
    if (i >= s.size()) return fail("FBX 값이 없음");
    if (s[i] == '"') {
      const size_t a = ++i;
      while (i < s.size() && s[i] != '"') ++i;
      if (i >= s.size()) return fail("FBX 글이 닫히지 않음");
      p->type = 's';
      p->str.assign(s.substr(a, i - a));
      ++i;
      return true;
    }
    if (s[i] == '*') {  // *N { a: 값,... }
      ++i;
      word();
      skip_ws();
      if (i >= s.size() || s[i] != '{') return fail("FBX 배열에 { 가 없음");
      ++i;
      skip_ws();
      if (word() != "a") return fail("FBX 배열에 a: 가 없음");
      skip_ws();
      if (i < s.size() && s[i] == ':') ++i;
      p->type = 'a';
      for (;;) {
        skip_ws();
        if (i < s.size() && s[i] == '}') {
          ++i;
          return true;
        }
        if (i < s.size() && s[i] == ',') {
          ++i;
          continue;
        }
        const std::string_view w = word();
        double v = 0;
        if (!number(w, &v)) return fail("FBX 배열 값이 수가 아님");
        p->arr.push_back(v);
      }
    }
    const std::string_view w = word();
    if (w.empty()) return fail("FBX 값을 읽을 수 없음");
    double v = 0;
    if (number(w, &v)) {
      p->type = 'n';
      p->num = v;
      p->integer = std::strtoll(std::string(w).c_str(), nullptr, 10);
      if (double(p->integer) != v && w.find_first_of(".eE") != std::string_view::npos) p->integer = std::llround(v);
    } else {
      p->type = 's';
      p->str.assign(w);
    }
    return true;
  }

  bool nodes(std::vector<FNode>* out, int depth) {
    if (depth > 64) return fail("FBX 노드가 너무 깊음");
    for (;;) {
      skip_ws();
      if (i >= s.size()) return depth == 0 ? true : fail("FBX } 가 모자람");
      if (s[i] == '}') {
        if (depth == 0) return fail("FBX } 가 남음");
        ++i;
        return true;
      }
      FNode n;
      n.name.assign(word());
      if (n.name.empty()) return fail("FBX 노드 이름이 없음");
      skip_line_ws();
      if (i >= s.size() || s[i] != ':') return fail("FBX 노드 이름 뒤에 : 가 없음");
      ++i;
      for (;;) {
        skip_line_ws();
        if (i >= s.size() || s[i] == '\n' || s[i] == '{' || s[i] == '}' || s[i] == ';') break;
        Prop p;
        if (!value(&p)) return false;
        n.props.push_back(std::move(p));
        skip_line_ws();
        if (i < s.size() && s[i] == ',') {
          ++i;
          skip_ws();
          continue;
        }
        break;
      }
      skip_line_ws();
      if (i < s.size() && s[i] == '{') {
        ++i;
        if (!nodes(&n.kids, depth + 1)) return false;
      }
      out->push_back(std::move(n));
    }
  }
};

// ---------------------------------------------------------------- 뜻

std::string clean_name(const std::string& raw) {
  const size_t bin = raw.find(std::string("\0\x01", 2));
  if (bin != std::string::npos) return raw.substr(0, bin);
  const size_t asc = raw.find("::");
  if (asc != std::string::npos) return raw.substr(asc + 2);
  return raw;
}

// Properties70의 P들 (이름 → 노드)
std::map<std::string, const FNode*> props70(const FNode* obj) {
  std::map<std::string, const FNode*> m;
  const FNode* p70 = obj ? obj->child("Properties70") : nullptr;
  if (!p70) p70 = obj ? obj->child("Properties60") : nullptr;
  if (!p70) return m;
  for (const FNode& p : p70->kids)
    if (p.name == "P" || p.name == "Property") m[p.str(0)] = &p;
  return m;
}

DVec3 p_vec(const std::map<std::string, const FNode*>& m, const char* key, DVec3 d) {
  auto it = m.find(key);
  if (it == m.end()) return d;
  const FNode& p = *it->second;
  // P: 이름, 형, 이름표, 플래그, x, y, z (Properties60은 이름, 형, 플래그, x, y, z)
  const size_t first = p.name == "P" ? 4 : 3;
  return {p.num(first, d.x), p.num(first + 1, d.y), p.num(first + 2, d.z)};
}

double p_num(const std::map<std::string, const FNode*>& m, const char* key, double d) {
  auto it = m.find(key);
  if (it == m.end()) return d;
  const FNode& p = *it->second;
  return p.num(p.name == "P" ? 4 : 3, d);
}

xf::M3 euler(DVec3 deg, int order) {
  const xf::M3 x = xf::rot_x(deg.x * xf::kDeg), y = xf::rot_y(deg.y * xf::kDeg), z = xf::rot_z(deg.z * xf::kDeg);
  switch (order) {  // 앞 축이 먼저 돈다
    case 1: return y * z * x;  // XZY
    case 2: return x * z * y;  // YZX
    case 3: return z * x * y;  // YXZ
    case 4: return y * x * z;  // ZXY
    case 5: return x * y * z;  // ZYX
    default: return z * y * x;  // XYZ
  }
}

xf::Affine translate(DVec3 t) { return {xf::M3{}, t}; }
xf::Affine rotate(const xf::M3& r) { return {r, {0, 0, 0}}; }
xf::Affine scale(DVec3 s) {
  xf::M3 m;
  m.m[0][0] = s.x;
  m.m[1][1] = s.y;
  m.m[2][2] = s.z;
  return {m, {0, 0, 0}};
}

// FBX 노드 변형: T · Roff · Rp · Rpre · R · Rpost⁻¹ · Rp⁻¹ · Soff · Sp · S · Sp⁻¹
xf::Affine model_local(const FNode& model) {
  const auto p = props70(&model);
  const int order = int(p_num(p, "RotationOrder", 0));
  const DVec3 t = p_vec(p, "Lcl Translation", {0, 0, 0});
  const DVec3 r = p_vec(p, "Lcl Rotation", {0, 0, 0});
  const DVec3 s = p_vec(p, "Lcl Scaling", {1, 1, 1});
  const DVec3 roff = p_vec(p, "RotationOffset", {0, 0, 0}), rp = p_vec(p, "RotationPivot", {0, 0, 0});
  const DVec3 soff = p_vec(p, "ScalingOffset", {0, 0, 0}), sp = p_vec(p, "ScalingPivot", {0, 0, 0});
  const DVec3 pre = p_vec(p, "PreRotation", {0, 0, 0}), post = p_vec(p, "PostRotation", {0, 0, 0});
  return translate(t) * translate(roff) * translate(rp) * rotate(euler(pre, 0)) * rotate(euler(r, order)) *
         rotate(euler(post, 0).transposed()) * translate(-rp) * translate(soff) * translate(sp) * scale(s) *
         translate(-sp);
}

xf::Affine geometric(const FNode& model, bool* identity) {
  const auto p = props70(&model);
  const DVec3 t = p_vec(p, "GeometricTranslation", {0, 0, 0});
  const DVec3 r = p_vec(p, "GeometricRotation", {0, 0, 0});
  const DVec3 s = p_vec(p, "GeometricScaling", {1, 1, 1});
  *identity = xf::length(t) == 0 && xf::length(r) == 0 && s.x == 1 && s.y == 1 && s.z == 1;
  return translate(t) * rotate(euler(r, 0)) * scale(s);
}

// 층 요소에서 꼭짓점 하나의 값 (comps개). 없으면 거짓
bool layer_value(const FNode* le, const char* data_name, const char* index_name, size_t comps, size_t poly,
                 size_t corner, size_t vertex, double* out) {
  if (!le) return false;
  const FNode* dn = le->child(data_name);
  const std::vector<double>* data = dn ? dn->arr() : nullptr;
  if (!data) return false;
  const FNode* mn = le->child("MappingInformationType");
  const FNode* rn = le->child("ReferenceInformationType");
  const std::string map = mn ? mn->str(0) : "ByPolygonVertex";
  const std::string ref = rn ? rn->str(0) : "Direct";
  size_t k = 0;
  if (map == "ByPolygonVertex") k = corner;
  else if (map == "ByVertice" || map == "ByVertex" || map == "ByControlPoint") k = vertex;
  else if (map == "ByPolygon") k = poly;
  else if (map == "AllSame") k = 0;
  else return false;
  // Material layers store the slot numbers themselves; their "IndexToDirect" has no separate index array.
  if (index_name && (ref == "IndexToDirect" || ref == "Index")) {
    const FNode* in = le->child(index_name);
    const std::vector<double>* idx = in ? in->arr() : nullptr;
    if (!idx || k >= idx->size()) return false;
    const double v = (*idx)[k];
    if (v < 0) return false;
    k = size_t(v);
  }
  if ((k + 1) * comps > data->size()) return false;
  for (size_t c = 0; c < comps; ++c) out[c] = (*data)[k * comps + c];
  return true;
}

const FNode* first_layer(const FNode& geom, const char* name) {
  for (const FNode& k : geom.kids)
    if (k.name == name) return &k;
  return nullptr;
}

bool geometry_mesh(const FNode& geom, const std::vector<MeshMaterial>& mats, const xf::Affine& bake, bool baked,
                   MeshData* out, bool* file_normals) {
  const FNode* vn = geom.child("Vertices");
  const FNode* pn = geom.child("PolygonVertexIndex");
  const std::vector<double>* verts = vn ? vn->arr() : nullptr;
  const std::vector<double>* poly = pn ? pn->arr() : nullptr;
  if (!verts || !poly) return false;
  const FNode* ln = first_layer(geom, "LayerElementNormal");
  const FNode* lu = first_layer(geom, "LayerElementUV");
  const FNode* lc = first_layer(geom, "LayerElementColor");
  const FNode* lm = first_layer(geom, "LayerElementMaterial");
  *file_normals = ln != nullptr;
  PolyBuilder b(ln != nullptr, lu != nullptr, lc != nullptr);
  const size_t nverts = verts->size() / 3;
  size_t p = 0, start = 0;
  bool open = false;
  for (size_t c = 0; c < poly->size(); ++c) {
    if (!open) {
      double mat = 0;
      uint32_t slot = 0;
      if (layer_value(lm, "Materials", nullptr, 1, p, c, 0, &mat) && mat >= 0) slot = uint32_t(mat);
      b.begin(slot);
      open = true;
      start = c;
    }
    const long raw = long((*poly)[c]);
    const bool last = raw < 0;
    const size_t v = size_t(last ? ~raw : raw);
    if (v < nverts) {
      V3 pos{float((*verts)[v * 3]), float((*verts)[v * 3 + 1]), float((*verts)[v * 3 + 2])};
      double n[3] = {0, 0, 1}, uv[2] = {0, 0}, col[4] = {1, 1, 1, 1};
      if (ln) layer_value(ln, "Normals", "NormalsIndex", 3, p, c, v, n);
      if (lu) layer_value(lu, "UV", "UVIndex", 2, p, c, v, uv);
      if (lc) layer_value(lc, "Colors", "ColorIndex", 4, p, c, v, col);
      b.corner(pos, {float(n[0]), float(n[1]), float(n[2])}, {float(uv[0]), float(1.0 - uv[1])},
               {float(col[0]), float(col[1]), float(col[2])});
    }
    (void)start;
    if (last) {
      b.end();
      open = false;
      ++p;
    }
  }
  if (open) b.end();
  *out = b.build(mats);
  if (baked) out->transform(bake);
  return !out->empty();
}

}  // namespace

bool read_fbx(std::string_view bytes, const std::string& base_dir, const std::string& name, ImportResult* out,
              FileHints* hints, std::string* error) {
  auto fail = [&](const std::string& why) {
    if (error) *error = why;
    return false;
  };
  FNode root;
  uint32_t version = 0;
  std::string why;
  static constexpr std::string_view kMagic("Kaydara FBX Binary  \0", 21);
  if (bytes.size() >= 27 && bytes.substr(0, 21) == kMagic) {
    if (!parse_binary(bytes, &root, &version, &why)) return fail(why);
  } else {
    AsciiReader r;
    r.s = bytes;
    if (!r.nodes(&root.kids, 0)) return fail(r.error);
    if (const FNode* h = root.child("FBXHeaderExtension"))
      if (const FNode* v = h->child("FBXVersion")) version = uint32_t(v->id(0));
  }
  if (version != 0 && version < 7000)
    return fail("FBX " + std::to_string(version / 1000) + "." + std::to_string(version % 1000 / 100) +
                "은 아직 못 읽음 (7.0 이상)");
  // 단위·축
  if (const FNode* gs = root.child("GlobalSettings")) {
    const auto p = props70(gs);
    const double unit = p_num(p, "UnitScaleFactor", 1.0);
    if (unit > 0) hints->meters_per_unit = unit * 0.01;
    const int up = int(p_num(p, "UpAxis", 1));
    hints->up = up == 2 ? "z" : "y";
    if (up == 0) out->report.warnings.push_back("X축이 위인 FBX: Y가 위로 읽음");
  } else {
    hints->meters_per_unit = 0.01;
  }
  const FNode* objects = root.child("Objects");
  if (!objects) return fail("FBX에 Objects가 없음");
  std::map<int64_t, const FNode*> by_id;
  std::set<std::string> skipped;
  for (const FNode& o : objects->kids) {
    by_id[o.id(0)] = &o;
    if (o.name == "Deformer" || o.name == "AnimationCurve" || o.name == "AnimationCurveNode" || o.name == "Pose" ||
        o.name == "AnimationStack" || o.name == "AnimationLayer")
      skipped.insert(o.name == "Deformer" ? "스킨·뼈대" : o.name == "Pose" ? "포즈" : "애니메이션");
  }
  auto kind = [&](int64_t id) -> std::string {
    auto it = by_id.find(id);
    return it == by_id.end() ? std::string() : it->second->name;
  };
  // 연결
  std::map<int64_t, int64_t> model_parent;
  std::map<int64_t, std::vector<int64_t>> model_children;
  std::map<int64_t, int64_t> model_geom;
  std::map<int64_t, std::vector<int64_t>> model_mats;
  std::map<int64_t, int64_t> mat_texture, mat_alpha;  // 바탕색 그림, 비침 그림
  std::vector<int64_t> model_order;
  for (const FNode& o : objects->kids)
    if (o.name == "Model") model_order.push_back(o.id(0));
  if (const FNode* conns = root.child("Connections"))
    for (const FNode& c : conns->kids) {
      if (c.name != "C" && c.name != "Connect") continue;
      const std::string type = c.str(0);
      const int64_t child = c.id(1), parent = c.id(2);
      const std::string ck = kind(child), pk = parent == 0 ? std::string("Root") : kind(parent);
      if (ck == "Model" && (pk == "Model" || pk == "Root")) {
        model_parent[child] = parent;
      } else if (ck == "Geometry" && pk == "Model") {
        const FNode* g = by_id[child];
        if (g->str(2) == "Mesh" || g->child("PolygonVertexIndex")) model_geom[parent] = child;
        else skipped.insert("메시가 아닌 기하(" + g->str(2) + ")");
      } else if (ck == "Material" && pk == "Model") {
        model_mats[parent].push_back(child);
      } else if (ck == "Texture" && pk == "Material" && type == "OP") {
        const std::string prop = c.str(3);
        if (prop == "DiffuseColor" || prop == "Diffuse" || prop == "Maya|baseColor" || prop == "3dsMax|Parameters|base_color_map" ||
            !mat_texture.count(parent))
          mat_texture[parent] = child;
        if (prop == "TransparentColor" || prop == "TransparencyFactor" || prop == "Opacity" || prop == "Maya|opacity") mat_alpha[parent] = child;
      }
    }
  for (int64_t m : model_order)
    if (model_parent.count(m) && model_parent[m] != 0 && kind(model_parent[m]) == "Model")
      model_children[model_parent[m]].push_back(m);
  // 재질
  auto material = [&](int64_t id) {
    MeshMaterial mm;
    const FNode* m = by_id.count(id) ? by_id[id] : nullptr;
    if (!m) return mm;
    mm.name = clean_name(m->str(1));
    const auto p = props70(m);
    const DVec3 c = p_vec(p, p.count("DiffuseColor") ? "DiffuseColor" : "Diffuse", {0.8, 0.8, 0.8});
    mm.color = {float(c.x), float(c.y), float(c.z)};
    auto file_of = [&](const std::map<int64_t, int64_t>& maps) {
      std::string file;
      const auto it = maps.find(id);
      if (it == maps.end() || !by_id.count(it->second)) return file;
      const FNode* t = by_id[it->second];
      if (const FNode* rf = t->child("RelativeFilename")) file = rf->str(0);
      if (file.empty())
        if (const FNode* f = t->child("FileName")) file = f->str(0);
      std::replace(file.begin(), file.end(), '\\', '/');
      return file;
    };
    const std::string file = file_of(mat_texture), alpha = file_of(mat_alpha);
    if (!file.empty()) {
      const std::string found = find_texture(base_dir, file);
      if (found.empty()) out->report.missing_textures.push_back(file);
      mm.texture = found.empty() ? file : found;
    }
    // 비침: 프로그램마다 다르게 적는다. 비침 배율이 0이나 1이면(기본값) 불투명도 칸, 그다음 비침 색을 본다 (Blender 가져오기와 같은 차례)
    double opacity = 1 - p_num(p, "TransparencyFactor", 0);
    if (opacity <= 0 || opacity >= 1) opacity = p.count("Opacity") ? p_num(p, "Opacity", 1) : 1 - p_vec(p, "TransparentColor", {0, 0, 0}).x;
    set_opacity(mm, opacity, !alpha.empty() && alpha == file);
    if (!alpha.empty() && alpha != file)
      out->report.warnings.push_back(mm.name + ": 따로 둔 알파 그림은 못 읽음 (바탕색 그림의 알파에 넣어야 비침): " + alpha);
    return mm;
  };
  // 메시: (기하, 재질들, 기하 변형)마다 하나
  std::map<std::string, int> mesh_cache;
  auto mesh_for = [&](int64_t model_id) -> int {
    if (!model_geom.count(model_id)) return -1;
    const int64_t gid = model_geom[model_id];
    const FNode* model = by_id[model_id];
    bool ident = true;
    const xf::Affine geo = geometric(*model, &ident);
    std::string key = std::to_string(gid);
    for (int64_t m : model_mats[model_id]) key += "," + std::to_string(m);
    if (!ident) key += "@" + std::to_string(model_id);
    auto it = mesh_cache.find(key);
    if (it != mesh_cache.end()) return it->second;
    std::vector<MeshMaterial> mats;
    for (int64_t m : model_mats[model_id]) mats.push_back(material(m));
    MeshAsset a;
    a.name = clean_name(by_id[gid]->str(1));
    if (a.name.empty()) a.name = clean_name(model->str(1));
    bool file_normals = false;
    if (!geometry_mesh(*by_id[gid], mats, geo, !ident, &a.data, &file_normals)) return mesh_cache[key] = -1;
    if (!file_normals) a.data.compute_normals();
    if (looks_flipped(a.data, file_normals)) out->report.flipped.push_back(a.name);
    out->meshes.push_back(std::move(a));
    return mesh_cache[key] = int(out->meshes.size()) - 1;
  };
  // 노드: 뿌리부터 (부모 먼저)
  std::vector<std::pair<int64_t, int>> stack;
  for (auto it = model_order.rbegin(); it != model_order.rend(); ++it)
    if (!model_parent.count(*it) || model_parent[*it] == 0 || kind(model_parent[*it]) != "Model") stack.push_back({*it, -1});
  std::set<int64_t> seen;
  while (!stack.empty()) {
    auto [id, parent] = stack.back();
    stack.pop_back();
    if (!seen.insert(id).second) continue;
    const FNode* m = by_id[id];
    ImportedNode n;
    n.name = clean_name(m->str(1));
    if (n.name.empty()) n.name = name;
    n.parent = parent;
    n.local = model_local(*m);
    n.mesh = mesh_for(id);
    const int me = int(out->nodes.size());
    out->nodes.push_back(n);
    auto& kids = model_children[id];
    for (auto k = kids.rbegin(); k != kids.rend(); ++k) stack.push_back({*k, me});
  }
  // 모델에 붙지 않은 기하도 가져온다
  if (out->meshes.empty())
    for (const FNode& o : objects->kids)
      if (o.name == "Geometry" && o.child("PolygonVertexIndex")) {
        MeshAsset a;
        a.name = clean_name(o.str(1));
        bool fnorm = false;
        if (!geometry_mesh(o, {}, {}, false, &a.data, &fnorm)) continue;
        if (!fnorm) a.data.compute_normals();
        out->nodes.push_back({a.name, -1, {}, int(out->meshes.size())});
        out->meshes.push_back(std::move(a));
      }
  for (const std::string& s : skipped) out->report.warnings.push_back("FBX의 " + s + "은(는) 아직 읽지 않음");
  return true;
}

// ---------------------------------------------------------------- 쓰기 (이진 7.4)

namespace {

struct WNode {
  std::string name;
  std::string props;  // 이미 인코딩한 속성들
  uint32_t nprops = 0;
  std::vector<WNode> kids;

  template <class T>
  void raw(char t, T v) {
    props += t;
    props.append(reinterpret_cast<const char*>(&v), sizeof(T));
    ++nprops;
  }
  WNode& I(int32_t v) { raw('I', v); return *this; }
  WNode& L(int64_t v) { raw('L', v); return *this; }
  WNode& D(double v) { raw('D', v); return *this; }
  WNode& C(bool v) { raw('C', uint8_t(v ? 1 : 0)); return *this; }
  WNode& S(std::string_view s, char t = 'S') {
    props += t;
    const uint32_t n = uint32_t(s.size());
    props.append(reinterpret_cast<const char*>(&n), 4);
    props.append(s);
    ++nprops;
    return *this;
  }
  WNode& R(std::string_view s) { return S(s, 'R'); }
  template <class T>
  WNode& A(char t, const std::vector<T>& v) {
    std::string data(reinterpret_cast<const char*>(v.data()), v.size() * sizeof(T));
    uint32_t enc = 0;
    if (data.size() > 256) {
      const std::vector<uint8_t> z =
          image::deflate_zlib({reinterpret_cast<const uint8_t*>(data.data()), data.size()}, 6);
      if (z.size() < data.size()) {
        data.assign(reinterpret_cast<const char*>(z.data()), z.size());
        enc = 1;
      }
    }
    props += t;
    const uint32_t hdr[3] = {uint32_t(v.size()), enc, uint32_t(data.size())};
    props.append(reinterpret_cast<const char*>(hdr), 12);
    props += data;
    ++nprops;
    return *this;
  }
  WNode& kid(std::string n) {
    kids.push_back({std::move(n), {}, 0, {}});
    return kids.back();
  }
};

void put32(std::string& out, size_t at, uint32_t v) { std::memcpy(out.data() + at, &v, 4); }

void encode(std::string& out, const WNode& n) {
  const size_t at = out.size();
  out.append(12, '\0');
  out += char(uint8_t(n.name.size()));
  out += n.name;
  out += n.props;
  put32(out, at + 4, n.nprops);
  put32(out, at + 8, uint32_t(n.props.size()));
  for (const WNode& k : n.kids) encode(out, k);
  if (!n.kids.empty() || n.nprops == 0) out.append(13, '\0');
  put32(out, at, uint32_t(out.size()));
}

WNode& prop70(WNode& p70, std::string_view name, std::string_view type, std::string_view label, std::string_view flags) {
  WNode& p = p70.kid("P");
  p.S(name).S(type).S(label).S(flags);
  return p;
}

// FBX names may hold spaces and any UTF-8; only the "\0\x01" class separator and control bytes must go.
std::string plain_name(std::string s) {
  for (char& c : s)
    if (static_cast<unsigned char>(c) < 0x20) c = '_';
  return s.empty() ? std::string("mesh") : s;
}

std::string fbx_name(const std::string& n, const char* cls) { return n + std::string("\0\x01", 2) + cls; }

}  // namespace

bool write_fbx(const fs::path& path, const std::vector<FlatMesh>& items, const ExportOptions& o, ExportStats* st,
               std::string* error) {
  const bool zup = o.up == "z";
  std::vector<WNode> top;
  {
    WNode h{"FBXHeaderExtension", {}, 0, {}};
    h.kid("FBXHeaderVersion").I(1003);
    h.kid("FBXVersion").I(7400);
    h.kid("EncryptionType").I(0);
    WNode& ts = h.kid("CreationTimeStamp");
    ts.kid("Version").I(1000);
    for (const auto& [k, v] : std::vector<std::pair<const char*, int>>{
             {"Year", 2026}, {"Month", 1}, {"Day", 1}, {"Hour", 0}, {"Minute", 0}, {"Second", 0}, {"Millisecond", 0}})
      ts.kid(k).I(v);
    h.kid("Creator").S("Prism Engine");
    top.push_back(std::move(h));
  }
  top.push_back({"FileId", {}, 0, {}});
  top.back().R(std::string_view("\x28\xb3\x2a\xeb\xb6\x24\xcc\xc2\xbf\xc8\xb0\x2a\xa9\x2b\xfc\xf1", 16));
  top.push_back({"CreationTime", {}, 0, {}});
  top.back().S("1970-01-01 10:00:00:000");
  top.push_back({"Creator", {}, 0, {}});
  top.back().S("Prism Engine");
  {
    WNode g{"GlobalSettings", {}, 0, {}};
    g.kid("Version").I(1000);
    WNode& p = g.kid("Properties70");
    auto pint = [&](const char* k, int v) { prop70(p, k, "int", "Integer", "").I(v); };
    pint("UpAxis", zup ? 2 : 1);
    pint("UpAxisSign", 1);
    pint("FrontAxis", zup ? 1 : 2);
    pint("FrontAxisSign", zup ? -1 : 1);
    pint("CoordAxis", 0);
    pint("CoordAxisSign", 1);
    pint("OriginalUpAxis", zup ? 2 : 1);
    pint("OriginalUpAxisSign", 1);
    const double factor = 100.0 / (o.scale > 0 ? o.scale : 1.0);
    prop70(p, "UnitScaleFactor", "double", "Number", "").D(factor);
    prop70(p, "OriginalUnitScaleFactor", "double", "Number", "").D(factor);
    top.push_back(std::move(g));
  }
  {
    WNode d{"Documents", {}, 0, {}};
    d.kid("Count").I(1);
    WNode& doc = d.kid("Document");
    doc.L(999).S("").S("Scene");
    doc.kid("RootNode").L(0);
    top.push_back(std::move(d));
  }
  top.push_back({"References", {}, 0, {}});

  WNode objs{"Objects", {}, 0, {}};
  WNode conns{"Connections", {}, 0, {}};
  int64_t next = 1000000;
  size_t n_models = 0, n_geoms = 0, n_mats = 0, n_tex = 0;
  std::map<std::string, int64_t> mat_ids;
  for (const FlatMesh& f : items) {
    const MeshData& m = f.mesh;
    const int64_t model = next++, geom = next++;
    ++n_models;
    ++n_geoms;
    // 기하
    WNode& g = objs.kid("Geometry");
    g.L(geom).S(fbx_name(plain_name(f.name), "Geometry")).S("Mesh");
    std::vector<double> verts;
    verts.reserve(m.positions.size() * 3);
    for (const auto& p : m.positions) verts.insert(verts.end(), {double(p[0]), double(p[1]), double(p[2])});
    std::vector<int32_t> pvi;
    std::vector<double> normals;
    std::vector<int32_t> mats_per_poly;
    for (const auto& s : m.subs)
      for (uint32_t i = 0; i + 2 < s.count; i += 3) {
        for (int k = 0; k < 3; ++k) {
          const uint32_t v = m.indices[s.first + i + uint32_t(k)];
          pvi.push_back(k == 2 ? ~int32_t(v) : int32_t(v));
          if (v < m.normals.size())
            normals.insert(normals.end(), {double(m.normals[v][0]), double(m.normals[v][1]), double(m.normals[v][2])});
          else
            normals.insert(normals.end(), {0.0, 1.0, 0.0});
        }
        mats_per_poly.push_back(int32_t(s.material));
      }
    g.kid("Vertices").A('d', verts);
    g.kid("PolygonVertexIndex").A('i', pvi);
    g.kid("GeometryVersion").I(124);
    WNode& ln = g.kid("LayerElementNormal");
    ln.I(0);
    ln.kid("Version").I(101);
    ln.kid("Name").S("");
    ln.kid("MappingInformationType").S("ByPolygonVertex");
    ln.kid("ReferenceInformationType").S("Direct");
    ln.kid("Normals").A('d', normals);
    const bool has_uv = m.uvs.size() == m.positions.size() && !m.uvs.empty();
    const bool has_col = m.colors.size() == m.positions.size() && !m.colors.empty();
    if (has_col) {
      WNode& lc = g.kid("LayerElementColor");
      lc.I(0);
      lc.kid("Version").I(101);
      lc.kid("Name").S("Col");
      lc.kid("MappingInformationType").S("ByPolygonVertex");
      lc.kid("ReferenceInformationType").S("IndexToDirect");
      std::vector<double> cols;
      for (const auto& c : m.colors) cols.insert(cols.end(), {double(c[0]), double(c[1]), double(c[2]), 1.0});
      std::vector<int32_t> ci;
      for (int32_t v : pvi) ci.push_back(v < 0 ? ~v : v);
      lc.kid("Colors").A('d', cols);
      lc.kid("ColorIndex").A('i', ci);
    }
    if (has_uv) {
      WNode& lu = g.kid("LayerElementUV");
      lu.I(0);
      lu.kid("Version").I(101);
      lu.kid("Name").S("UVMap");
      lu.kid("MappingInformationType").S("ByPolygonVertex");
      lu.kid("ReferenceInformationType").S("IndexToDirect");
      std::vector<double> uv;
      for (const auto& t : m.uvs) uv.insert(uv.end(), {double(t[0]), 1.0 - double(t[1])});
      std::vector<int32_t> ui;
      for (int32_t v : pvi) ui.push_back(v < 0 ? ~v : v);
      lu.kid("UV").A('d', uv);
      lu.kid("UVIndex").A('i', ui);
    }
    WNode& lm = g.kid("LayerElementMaterial");
    lm.I(0);
    lm.kid("Version").I(101);
    lm.kid("Name").S("");
    lm.kid("MappingInformationType").S("ByPolygon");
    lm.kid("ReferenceInformationType").S("IndexToDirect");
    lm.kid("Materials").A('i', mats_per_poly);
    WNode& layer = g.kid("Layer");
    layer.I(0);
    layer.kid("Version").I(100);
    std::vector<const char*> types = {"LayerElementNormal", "LayerElementMaterial"};
    if (has_col) types.push_back("LayerElementColor");
    if (has_uv) types.push_back("LayerElementUV");
    for (const char* t : types) {
      WNode& e = layer.kid("LayerElement");
      e.kid("Type").S(t);
      e.kid("TypedIndex").I(0);
    }
    // 모델
    WNode& md = objs.kid("Model");
    md.L(model).S(fbx_name(plain_name(f.name), "Model")).S("Mesh");
    md.kid("Version").I(232);
    WNode& mp = md.kid("Properties70");
    prop70(mp, "Lcl Translation", "Lcl Translation", "", "A").D(0).D(0).D(0);
    prop70(mp, "Lcl Rotation", "Lcl Rotation", "", "A").D(0).D(0).D(0);
    prop70(mp, "Lcl Scaling", "Lcl Scaling", "", "A").D(1).D(1).D(1);
    md.kid("Shading").C(true);
    md.kid("Culling").S("CullingOff");
    conns.kid("C").S("OO").L(model).L(0);
    conns.kid("C").S("OO").L(geom).L(model);
    // 재질 (슬롯 순서 = 모델에 잇는 순서)
    for (const MeshMaterial& mt : m.materials) {
      char key[96];
      std::snprintf(key, sizeof key, "|%.5f|%.5f|%.5f|", double(mt.color[0]), double(mt.color[1]), double(mt.color[2]));
      const std::string k = mt.name + key + mt.texture;
      int64_t mid = 0;
      auto it = mat_ids.find(k);
      if (it == mat_ids.end()) {
        mid = next++;
        mat_ids[k] = mid;
        ++n_mats;
        WNode& mn = objs.kid("Material");
        mn.L(mid).S(fbx_name(plain_name(mt.name.empty() ? "재질" : mt.name), "Material")).S("");
        mn.kid("Version").I(102);
        mn.kid("ShadingModel").S("lambert");
        mn.kid("MultiLayer").I(0);
        WNode& p = mn.kid("Properties70");
        prop70(p, "DiffuseColor", "Color", "", "A").D(mt.color[0]).D(mt.color[1]).D(mt.color[2]);
        prop70(p, "DiffuseFactor", "Number", "", "A").D(1);
        if (!mt.texture.empty()) {
          const int64_t tid = next++;
          ++n_tex;
          WNode& t = objs.kid("Texture");
          t.L(tid).S(fbx_name(fs::path(mt.texture).stem().string(), "Texture")).S("");
          t.kid("Type").S("TextureVideoClip");
          t.kid("Version").I(202);
          t.kid("TextureName").S(fbx_name(fs::path(mt.texture).stem().string(), "Texture"));
          t.kid("FileName").S(mt.texture);
          t.kid("RelativeFilename").S(mt.texture);
          conns.kid("C").S("OP").L(tid).L(mid).S("DiffuseColor");
        }
      } else {
        mid = it->second;
      }
      conns.kid("C").S("OO").L(mid).L(model);
    }
    st->triangles += m.triangles();
  }
  {
    WNode d{"Definitions", {}, 0, {}};
    d.kid("Version").I(100);
    d.kid("Count").I(int32_t(1 + n_models + n_geoms + n_mats + n_tex));
    auto def = [&](const char* type, size_t count) {
      if (count == 0) return;
      WNode& t = d.kid("ObjectType");
      t.S(type);
      t.kid("Count").I(int32_t(count));
    };
    def("GlobalSettings", 1);
    def("Model", n_models);
    def("Geometry", n_geoms);
    def("Material", n_mats);
    def("Texture", n_tex);
    top.push_back(std::move(d));
  }
  top.push_back(std::move(objs));
  top.push_back(std::move(conns));
  {
    WNode t{"Takes", {}, 0, {}};
    t.kid("Current").S("");
    top.push_back(std::move(t));
  }

  std::string out("Kaydara FBX Binary  \0\x1a\0", 23);
  const uint32_t version = 7400;
  out.append(reinterpret_cast<const char*>(&version), 4);
  for (const WNode& n : top) encode(out, n);
  out.append(13, '\0');
  // 꼬리 (Autodesk SDK가 쓰는 모양)
  static const uint8_t kFoot1[16] = {0xfa, 0xbc, 0xab, 0x09, 0xd0, 0xc8, 0xd4, 0x66,
                                     0xb1, 0x76, 0xfb, 0x83, 0x1c, 0xf7, 0x26, 0x7e};
  static const uint8_t kFoot2[16] = {0xf8, 0x5a, 0x8c, 0x6a, 0xde, 0xf5, 0xd9, 0x7e,
                                     0xec, 0xe9, 0x0c, 0xe3, 0x75, 0x8f, 0x29, 0x0b};
  out.append(reinterpret_cast<const char*>(kFoot1), 16);
  out.append(4, '\0');
  const size_t pad = (16 - out.size() % 16) % 16;
  out.append(pad == 0 ? 16 : pad, '\0');
  out.append(reinterpret_cast<const char*>(&version), 4);
  out.append(120, '\0');
  out.append(reinterpret_cast<const char*>(kFoot2), 16);
  if (!write_file(path, out, error)) return false;
  st->files = {path.string()};
  return true;
}

}  // namespace prism::editor::mio
