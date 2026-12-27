// USD 읽고 쓰기: USDA(글)와 USDZ(줄이지 않은 ZIP 안 USDA·그림). USDC(이진)는 아직 읽지 않는다.
// 읽기: Xform 계층(xformOpOrder의 translate·rotate·scale·orient·transform), Mesh(점·면·법선·st·displayColor,
// leftHanded), GeomSubset 재질 슬롯, UsdPreviewSurface의 diffuseColor와 UsdUVTexture 그림, upAxis·metersPerUnit.
// 참조(references·payload)·인스턴스·변형 집합·암시 도형(Cube·Sphere)은 읽지 않는다 (경고로 알린다).
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <set>
#include <sstream>

#include "mesh_io_internal.hpp"
#include "prism/image/image.hpp"

namespace prism::editor::mio {

namespace fs = std::filesystem;

// ---------------------------------------------------------------- ZIP

namespace {

uint32_t crc32(std::string_view d) {
  static uint32_t table[256];
  static bool ready = false;
  if (!ready) {
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      table[i] = c;
    }
    ready = true;
  }
  uint32_t c = 0xFFFFFFFFu;
  for (char ch : d) c = table[(c ^ uint8_t(ch)) & 0xFF] ^ (c >> 8);
  return c ^ 0xFFFFFFFFu;
}

template <class T>
bool rd(std::string_view b, size_t off, T* v) {
  if (off + sizeof(T) > b.size()) return false;
  std::memcpy(v, b.data() + off, sizeof(T));
  return true;
}

template <class T>
void wr(std::string& o, T v) {
  o.append(reinterpret_cast<const char*>(&v), sizeof(T));
}

}  // namespace

bool zip_read(std::string_view b, std::vector<ZipEntry>* out, std::string* error) {
  auto fail = [&](const char* why) {
    if (error) *error = why;
    return false;
  };
  if (b.size() < 22) return fail("ZIP이 너무 짧음");
  size_t eocd = std::string_view::npos;
  for (size_t i = b.size() - 22 + 1; i-- > 0 && b.size() - i < 22 + 65536 + 1;) {
    uint32_t sig = 0;
    if (rd(b, i, &sig) && sig == 0x06054b50u) {
      eocd = i;
      break;
    }
  }
  if (eocd == std::string_view::npos) return fail("ZIP 끝 표시가 없음");
  uint16_t count = 0;
  uint32_t cd_off = 0;
  rd(b, eocd + 10, &count);
  rd(b, eocd + 16, &cd_off);
  size_t off = cd_off;
  for (uint16_t e = 0; e < count; ++e) {
    uint32_t sig = 0, csize = 0, usize = 0, local = 0;
    uint16_t method = 0, nlen = 0, xlen = 0, clen = 0;
    if (!rd(b, off, &sig) || sig != 0x02014b50u) return fail("ZIP 목록이 이상함");
    rd(b, off + 10, &method);
    rd(b, off + 20, &csize);
    rd(b, off + 24, &usize);
    rd(b, off + 28, &nlen);
    rd(b, off + 30, &xlen);
    rd(b, off + 32, &clen);
    rd(b, off + 42, &local);
    if (off + 46 + nlen > b.size()) return fail("ZIP 이름이 잘림");
    ZipEntry z;
    z.name.assign(b.data() + off + 46, nlen);
    off += 46 + size_t(nlen) + xlen + clen;
    uint16_t lnlen = 0, lxlen = 0;
    if (!rd(b, size_t(local) + 26, &lnlen) || !rd(b, size_t(local) + 28, &lxlen)) return fail("ZIP 항목 머리가 잘림");
    const size_t data = size_t(local) + 30 + lnlen + lxlen;
    if (data + csize > b.size()) return fail("ZIP 항목이 잘림");
    if (method == 0) {
      z.data.assign(b.data() + data, csize);
    } else if (method == 8) {
      std::vector<uint8_t> raw;
      std::string why;
      if (!image::inflate_raw({reinterpret_cast<const uint8_t*>(b.data() + data), csize}, &raw, &why))
        return fail("ZIP 항목을 풀 수 없음");
      z.data.assign(reinterpret_cast<const char*>(raw.data()), raw.size());
    } else {
      return fail("모르는 ZIP 압축 방식");
    }
    if (z.data.size() != usize && method == 0) return fail("ZIP 항목 크기가 맞지 않음");
    out->push_back(std::move(z));
  }
  return true;
}

std::string zip_write(const std::vector<ZipEntry>& entries, size_t align) {
  std::string o, cd;
  for (const ZipEntry& e : entries) {
    const uint32_t local = uint32_t(o.size());
    const uint32_t crc = crc32(e.data);
    size_t pad = 0;
    if (align > 1) {
      const size_t data_at = o.size() + 30 + e.name.size() + 4;  // 덧붙임 머리 4바이트
      pad = (align - data_at % align) % align;
    }
    wr(o, uint32_t(0x04034b50u));
    wr(o, uint16_t(20));
    wr(o, uint16_t(0x0800));  // UTF-8 이름
    wr(o, uint16_t(0));       // 줄이지 않음
    wr(o, uint16_t(0));
    wr(o, uint16_t(0x21));    // 1980-01-01
    wr(o, crc);
    wr(o, uint32_t(e.data.size()));
    wr(o, uint32_t(e.data.size()));
    wr(o, uint16_t(e.name.size()));
    wr(o, uint16_t(align > 1 ? 4 + pad : 0));
    o += e.name;
    if (align > 1) {
      wr(o, uint16_t(0x1986));  // 맞춤 덧붙임 (USD가 쓰는 번호)
      wr(o, uint16_t(pad));
      o.append(pad, '\0');
    }
    o += e.data;
    wr(cd, uint32_t(0x02014b50u));
    wr(cd, uint16_t(20));
    wr(cd, uint16_t(20));
    wr(cd, uint16_t(0x0800));
    wr(cd, uint16_t(0));
    wr(cd, uint16_t(0));
    wr(cd, uint16_t(0x21));
    wr(cd, crc);
    wr(cd, uint32_t(e.data.size()));
    wr(cd, uint32_t(e.data.size()));
    wr(cd, uint16_t(e.name.size()));
    wr(cd, uint16_t(0));
    wr(cd, uint16_t(0));
    wr(cd, uint16_t(0));
    wr(cd, uint16_t(0));
    wr(cd, uint32_t(0));
    wr(cd, local);
    cd += e.name;
  }
  const uint32_t cd_off = uint32_t(o.size());
  o += cd;
  wr(o, uint32_t(0x06054b50u));
  wr(o, uint16_t(0));
  wr(o, uint16_t(0));
  wr(o, uint16_t(entries.size()));
  wr(o, uint16_t(entries.size()));
  wr(o, uint32_t(cd.size()));
  wr(o, cd_off);
  wr(o, uint16_t(0));
  return o;
}

// ---------------------------------------------------------------- USDA 읽기

namespace {

struct UVal {
  char k = 0;  // 'n' 수, 's' 글·토큰, 'a' 자산, 'p' 경로, 't' 튜플, 'l' 목록, 'd' 사전
  double num = 0;
  std::string str;
  std::vector<double> flat;  // 수만 든 튜플·목록 (목록이면 width개씩)
  size_t width = 1;
  std::vector<UVal> items;
};

struct UProp {
  std::string type, name;
  UVal value;
  bool has_value = false;
  std::map<std::string, UVal> meta;
  std::string connect;              // .connect 대상
  std::vector<std::string> targets;  // rel 대상
};

struct UPrim {
  std::string spec, type, name, path;
  std::map<std::string, UVal> meta;
  std::vector<UProp> props;
  std::vector<UPrim> kids;
  const UProp* prop(std::string_view n) const {
    for (const UProp& p : props)
      if (p.name == n) return &p;
    return nullptr;
  }
};

struct Usda {
  std::string_view s;
  size_t i = 0;
  std::string error;
  std::set<std::string> unsupported;

  bool fail(std::string why) {
    if (error.empty()) {
      size_t line = 1;
      for (size_t k = 0; k < std::min(i, s.size()); ++k)
        if (s[k] == '\n') ++line;
      error = why + " (" + std::to_string(line) + "줄)";
    }
    return false;
  }
  void ws() {
    for (;;) {
      while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
      if (i < s.size() && s[i] == '#') {
        while (i < s.size() && s[i] != '\n') ++i;
        continue;
      }
      if (s.substr(i, 2) == "//") {
        while (i < s.size() && s[i] != '\n') ++i;
        continue;
      }
      if (s.substr(i, 2) == "/*") {
        const size_t e = s.find("*/", i + 2);
        i = e == std::string_view::npos ? s.size() : e + 2;
        continue;
      }
      return;
    }
  }
  char peek() {
    ws();
    return i < s.size() ? s[i] : '\0';
  }
  bool eat(char c) {
    if (peek() != c) return false;
    ++i;
    return true;
  }
  static bool ident_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == ':' || c == '.' ||
           (static_cast<unsigned char>(c) >= 0x80);
  }
  std::string ident() {
    ws();
    const size_t a = i;
    while (i < s.size() && ident_char(s[i])) ++i;
    std::string w(s.substr(a, i - a));
    if (s.substr(i, 2) == "[]") {
      w += "[]";
      i += 2;
    }
    return w;
  }
  bool string(std::string* out) {
    ws();
    if (i >= s.size()) return fail("USDA 글이 없음");
    const char q = s[i];
    if (s.substr(i, 3) == "\"\"\"" || s.substr(i, 3) == "'''") {
      const std::string_view end = s.substr(i, 3);
      const size_t e = s.find(end, i + 3);
      if (e == std::string_view::npos) return fail("USDA 글이 닫히지 않음");
      out->assign(s.substr(i + 3, e - i - 3));
      i = e + 3;
      return true;
    }
    ++i;
    while (i < s.size() && s[i] != q) {
      if (s[i] == '\\' && i + 1 < s.size()) {
        ++i;
        const char c = s[i];
        *out += c == 'n' ? '\n' : c == 't' ? '\t' : c;
      } else {
        *out += s[i];
      }
      ++i;
    }
    if (i >= s.size()) return fail("USDA 글이 닫히지 않음");
    ++i;
    return true;
  }
  bool value(UVal* v, int depth = 0) {
    if (depth > 32) return fail("USDA 값이 너무 깊음");
    const char c = peek();
    if (c == '"' || c == '\'') {
      v->k = 's';
      return string(&v->str);
    }
    if (c == '@') {
      v->k = 'a';
      if (s.substr(i, 3) == "@@@") {
        const size_t e = s.find("@@@", i + 3);
        if (e == std::string_view::npos) return fail("USDA 자산 경로가 닫히지 않음");
        v->str.assign(s.substr(i + 3, e - i - 3));
        i = e + 3;
      } else {
        const size_t e = s.find('@', i + 1);
        if (e == std::string_view::npos) return fail("USDA 자산 경로가 닫히지 않음");
        v->str.assign(s.substr(i + 1, e - i - 1));
        i = e + 1;
      }
      // 참조·페이로드는 뒤에 <프림 경로>와 (레이어 오프셋)이 올 수 있다: 읽지 않으니 건너뛴다
      if (peek() == '<') {
        const size_t e = s.find('>', i);
        if (e == std::string_view::npos) return fail("USDA 경로가 닫히지 않음");
        i = e + 1;
      }
      if (peek() == '(') {
        int open = 0;
        for (; i < s.size(); ++i) {
          if (s[i] == '(') ++open;
          else if (s[i] == ')' && --open == 0) break;
        }
        if (i >= s.size()) return fail("USDA 괄호가 닫히지 않음");
        ++i;
      }
      return true;
    }
    if (c == '<') {
      const size_t e = s.find('>', i);
      if (e == std::string_view::npos) return fail("USDA 경로가 닫히지 않음");
      v->k = 'p';
      v->str.assign(s.substr(i + 1, e - i - 1));
      i = e + 1;
      return true;
    }
    if (c == '(' || c == '[') {
      const char close = c == '(' ? ')' : ']';
      ++i;
      v->k = c == '(' ? 't' : 'l';
      bool first = true;
      while (!eat(close)) {
        if (!first && !eat(',')) return fail(std::string("USDA ") + close + " 가 없음");
        if (eat(close)) break;  // 끝 쉼표
        first = false;
        UVal e;
        if (!value(&e, depth + 1)) return false;
        if (e.k == 'n') {
          v->flat.push_back(e.num);
        } else if (e.k == 't' && e.items.empty() && !e.flat.empty() && v->k == 'l') {
          if (v->flat.empty()) v->width = e.flat.size();
          v->flat.insert(v->flat.end(), e.flat.begin(), e.flat.end());
        } else {
          v->items.push_back(std::move(e));
        }
      }
      return true;
    }
    if (c == '{') {  // 사전: 형 이름 = 값 (또는 시간: 값)
      ++i;
      v->k = 'd';
      while (!eat('}')) {
        UVal key;
        const char kc = peek();
        std::string t;
        if (kc == '-' || kc == '+' || kc == '.' || std::isdigit(static_cast<unsigned char>(kc)) || kc == '"' || kc == '\'') {
          if (!value(&key, depth + 1)) return false;
        } else {
          t = ident();
          key.str = t;
          if (peek() != '=' && peek() != ':') key.str = ident();  // 형 다음 이름
        }
        if (!eat('=') && !eat(':')) return fail("USDA 사전에 = 가 없음");
        UVal val;
        if (!value(&val, depth + 1)) return false;
        UVal entry;
        entry.k = 'e';
        entry.str = key.k == 'n' ? std::to_string(key.num) : key.str;
        entry.items.push_back(std::move(val));
        v->items.push_back(std::move(entry));
        eat(',');
        eat(';');
      }
      return true;
    }
    // 수 또는 낱말
    const size_t a = i;
    if (c == '-' || c == '+' || c == '.' || std::isdigit(static_cast<unsigned char>(c))) {
      char* e = nullptr;
      const std::string tmp(s.substr(i, std::min<size_t>(64, s.size() - i)));
      v->num = std::strtod(tmp.c_str(), &e);
      if (e != tmp.c_str()) {
        v->k = 'n';
        i += size_t(e - tmp.c_str());
        return true;
      }
    }
    std::string w = ident();
    if (w.empty()) {
      i = a;
      return fail("USDA 값을 읽을 수 없음");
    }
    v->k = 's';
    v->str = w;
    if (w == "inf") { v->k = 'n'; v->num = HUGE_VAL; }
    if (w == "-inf") { v->k = 'n'; v->num = -HUGE_VAL; }
    if (w == "nan") { v->k = 'n'; v->num = 0; }
    return true;
  }
  // ( key = value ... ) 또는 ( "설명" ... )
  bool metadata(std::map<std::string, UVal>* meta) {
    if (!eat('(')) return true;
    while (!eat(')')) {
      if (i >= s.size()) return fail("USDA ( 가 닫히지 않음");
      if (peek() == '"' || peek() == '\'') {
        std::string doc;
        if (!string(&doc)) return false;
        (*meta)["doc"] = UVal{'s', 0, doc, {}, 1, {}};
        continue;
      }
      std::string key = ident();
      if (key == "add" || key == "prepend" || key == "append" || key == "delete" || key == "reorder") key = ident();
      if (key.empty()) return fail("USDA 메타데이터 이름이 없음");
      if (!eat('=')) {  // 값 없는 메타(드묾)
        eat(';');
        continue;
      }
      UVal v;
      if (!value(&v)) return false;
      if (key == "references" || key == "payload" || key == "inherits" || key == "specializes")
        unsupported.insert(key == "payload" ? "페이로드" : key == "references" ? "참조" : "상속");
      if (key == "variantSets" || key == "variants") unsupported.insert("변형 집합");
      if (key == "instanceable") unsupported.insert("인스턴스");
      (*meta)[key] = std::move(v);
      eat(';');
    }
    return true;
  }
  bool skip_block() {  // { ... } 를 통째로
    if (!eat('{')) return fail("USDA { 가 없음");
    int d = 1;
    while (i < s.size() && d > 0) {
      const char c = s[i];
      if (c == '"' || c == '\'') {
        std::string t;
        if (!string(&t)) return false;
        continue;
      }
      if (c == '#') {
        ws();
        continue;
      }
      if (c == '{') ++d;
      if (c == '}') --d;
      ++i;
    }
    return d == 0 ? true : fail("USDA } 가 모자람");
  }
  bool prim(UPrim* p, const std::string& parent_path, int depth) {
    if (depth > 128) return fail("USDA 프림이 너무 깊음");
    p->spec = ident();
    if (peek() != '"' && peek() != '\'') p->type = ident();
    if (!string(&p->name)) return false;
    p->path = parent_path + "/" + p->name;
    if (!metadata(&p->meta)) return false;
    if (!eat('{')) return fail("USDA 프림에 { 가 없음");
    return body(p, depth);
  }
  bool body(UPrim* p, int depth) {
    for (;;) {
      const char c = peek();
      if (c == '}') {
        ++i;
        return true;
      }
      if (c == '\0') return fail("USDA 프림이 닫히지 않음");
      const size_t a = i;
      std::string w = ident();
      if (w.empty()) return fail("USDA 프림 안을 읽을 수 없음");
      if (w == "def" || w == "over" || w == "class") {
        i = a;
        UPrim k;
        if (!prim(&k, p->path, depth + 1)) return false;
        if (k.spec != "class") p->kids.push_back(std::move(k));
        continue;
      }
      if (w == "variantSet") {
        std::string n;
        if (!string(&n) || !eat('=')) return fail("USDA variantSet이 이상함");
        unsupported.insert("변형 집합");
        if (!skip_block()) return false;
        continue;
      }
      if (w == "reorder") {
        ident();
        if (!eat('=')) return fail("USDA reorder가 이상함");
        UVal v;
        if (!value(&v)) return false;
        continue;
      }
      UProp pr;
      if (w == "add" || w == "prepend" || w == "append" || w == "delete") w = ident();
      if (w == "custom") w = ident();
      if (w == "uniform" || w == "varying" || w == "config") w = ident();
      pr.type = w;
      pr.name = ident();
      if (pr.name.empty()) return fail("USDA 속성 이름이 없음");
      bool samples = false;
      const auto suffix = [&](const char* sfx) {
        const size_t n = std::strlen(sfx);
        if (pr.name.size() > n && pr.name.compare(pr.name.size() - n, n, sfx) == 0) {
          pr.name.erase(pr.name.size() - n);
          return true;
        }
        return false;
      };
      const bool connect = suffix(".connect");
      if (suffix(".timeSamples")) samples = true;
      if (eat('=')) {
        UVal v;
        if (!value(&v)) return false;
        if (connect) {
          if (v.k == 'p') pr.connect = v.str;
          else if (v.k == 'l' && !v.items.empty()) pr.connect = v.items[0].str;
        } else if (pr.type == "rel") {
          if (v.k == 'p') pr.targets.push_back(v.str);
          for (const UVal& t : v.items)
            if (t.k == 'p') pr.targets.push_back(t.str);
        } else if (samples) {
          if (v.k == 'd' && !v.items.empty() && !v.items[0].items.empty()) {  // 첫 시간의 값
            pr.value = v.items[0].items[0];
            pr.has_value = true;
          }
        } else {
          pr.value = std::move(v);
          pr.has_value = true;
        }
      }
      if (!metadata(&pr.meta)) return false;
      eat(';');
      // 같은 이름이 이미 있으면 (값과 .connect를 따로 적은 경우) 합친다
      bool merged = false;
      for (UProp& old : p->props)
        if (old.name == pr.name) {
          if (pr.has_value) { old.value = pr.value; old.has_value = true; }
          if (!pr.connect.empty()) old.connect = pr.connect;
          if (!pr.targets.empty()) old.targets = pr.targets;
          for (auto& [k, v] : pr.meta) old.meta[k] = v;
          merged = true;
        }
      if (!merged) p->props.push_back(std::move(pr));
    }
  }
};

const UPrim* find_path(const std::map<std::string, const UPrim*>& paths, std::string p) {
  const size_t dot = p.find('.');
  if (dot != std::string::npos) p.erase(dot);
  auto it = paths.find(p);
  return it == paths.end() ? nullptr : it->second;
}

xf::M3 rot_order(DVec3 deg, const std::string& order) {
  const xf::M3 x = xf::rot_x(deg.x * xf::kDeg), y = xf::rot_y(deg.y * xf::kDeg), z = xf::rot_z(deg.z * xf::kDeg);
  if (order == "XZY") return y * z * x;
  if (order == "YXZ") return z * x * y;
  if (order == "YZX") return x * z * y;
  if (order == "ZXY") return y * x * z;
  if (order == "ZYX") return x * y * z;
  return z * y * x;  // XYZ
}

DVec3 vec3(const UVal& v, DVec3 d) {
  if (v.k == 'n') return {v.num, v.num, v.num};
  if (v.flat.size() >= 3) return {v.flat[0], v.flat[1], v.flat[2]};
  return d;
}

xf::Affine xform_ops(const UPrim& p) {
  xf::Affine a;
  const UProp* order = p.prop("xformOpOrder");
  if (!order || !order->has_value) return a;
  for (const UVal& op : order->value.items) {
    std::string name = op.str;
    bool invert = false;
    if (name.rfind("!invert!", 0) == 0) {
      invert = true;
      name.erase(0, 8);
    }
    if (name == "!resetXformStack!") continue;
    const UProp* pr = p.prop(name);
    if (!pr || !pr->has_value || name.rfind("xformOp:", 0) != 0) continue;
    const std::string kind = name.substr(8, name.find(':', 8) == std::string::npos ? std::string::npos : name.find(':', 8) - 8);
    xf::Affine m;
    if (kind == "translate") {
      m.t = vec3(pr->value, {0, 0, 0});
    } else if (kind == "scale") {
      const DVec3 s = vec3(pr->value, {1, 1, 1});
      m.l.m[0][0] = s.x;
      m.l.m[1][1] = s.y;
      m.l.m[2][2] = s.z;
    } else if (kind == "rotateX" || kind == "rotateY" || kind == "rotateZ") {
      const double deg = pr->value.k == 'n' ? pr->value.num : 0;
      m.l = kind == "rotateX" ? xf::rot_x(deg * xf::kDeg) : kind == "rotateY" ? xf::rot_y(deg * xf::kDeg) : xf::rot_z(deg * xf::kDeg);
    } else if (kind.rfind("rotate", 0) == 0 && kind.size() == 9) {
      m.l = rot_order(vec3(pr->value, {0, 0, 0}), kind.substr(6));
    } else if (kind == "orient" && pr->value.flat.size() >= 4) {
      const double w = pr->value.flat[0], x = pr->value.flat[1], y = pr->value.flat[2], z = pr->value.flat[3];
      xf::M3& r = m.l;
      r.m[0][0] = 1 - 2 * (y * y + z * z); r.m[0][1] = 2 * (x * y - z * w); r.m[0][2] = 2 * (x * z + y * w);
      r.m[1][0] = 2 * (x * y + z * w); r.m[1][1] = 1 - 2 * (x * x + z * z); r.m[1][2] = 2 * (y * z - x * w);
      r.m[2][0] = 2 * (x * z - y * w); r.m[2][1] = 2 * (y * z + x * w); r.m[2][2] = 1 - 2 * (x * x + y * y);
    } else if (kind == "transform") {
      std::vector<double> f = pr->value.flat;
      for (const UVal& row : pr->value.items) f.insert(f.end(), row.flat.begin(), row.flat.end());
      if (f.size() >= 16) {  // 행 벡터 관례: 이동이 마지막 행
        for (int r = 0; r < 3; ++r)
          for (int c = 0; c < 3; ++c) m.l.m[r][c] = f[size_t(c * 4 + r)];
        m.t = {f[12], f[13], f[14]};
      }
    } else {
      continue;
    }
    a = a * (invert ? xf::inverse(m) : m);
  }
  return a;
}

std::string interp(const UProp* p, const std::string& d) {
  if (!p) return d;
  auto it = p->meta.find("interpolation");
  return it == p->meta.end() ? d : it->second.str;
}

// 프리머리 값 하나 (index: 점·꼭짓점·면 번호에서 고른다)
bool primvar(const UPrim& mesh, const UProp* p, size_t comps, size_t point, size_t corner, size_t face, double* out) {
  if (!p || !p->has_value) return false;
  const std::vector<double>& f = p->value.flat;
  const std::string mode = interp(p, "vertex");
  size_t k = mode == "faceVarying" ? corner : mode == "uniform" ? face : mode == "constant" ? 0 : point;
  if (const UProp* idx = mesh.prop(p->name + ":indices"); idx && idx->has_value) {
    if (k >= idx->value.flat.size()) return false;
    const double v = idx->value.flat[k];
    if (v < 0) return false;
    k = size_t(v);
  }
  if ((k + 1) * comps > f.size()) return false;
  for (size_t c = 0; c < comps; ++c) out[c] = f[k * comps + c];
  return true;
}

}  // namespace

bool read_usd(std::string_view bytes, bool usdz, const std::string& base_dir, const std::string& name, ImportResult* out,
              FileHints* hints, std::string* error) {
  auto fail = [&](const std::string& why) {
    if (error) *error = why;
    return false;
  };
  std::string layer_text;
  std::set<std::string> packaged;
  std::string_view text = bytes;
  if (usdz || (bytes.size() > 4 && bytes.substr(0, 4) == std::string_view("PK\x03\x04", 4))) {
    std::vector<ZipEntry> entries;
    std::string why;
    if (!zip_read(bytes, &entries, &why)) return fail("USDZ를 열 수 없음: " + why);
    const ZipEntry* root = nullptr;
    for (const ZipEntry& e : entries) {
      packaged.insert(e.name);
      const std::string ext = lower(fs::path(e.name).extension().string());
      if (!root && (ext == ".usda" || ext == ".usd" || ext == ".usdc")) root = &e;
    }
    if (!root) return fail("USDZ 안에 USD 파일이 없음");
    layer_text = root->data;
    text = layer_text;
  }
  if (text.substr(0, 8) == "PXR-USDC")
    return fail("USDC(이진) USD는 아직 못 읽음: USDA나 안이 USDA인 USDZ로 저장해 주세요");
  if (text.substr(0, 5) != "#usda") return fail("USDA 파일이 아님 (#usda 머리가 없음)");
  Usda u;
  u.s = text;
  std::map<std::string, UVal> stage;
  UPrim root;
  root.path = "";
  if (!u.metadata(&stage)) return fail(u.error);
  for (;;) {
    const char c = u.peek();
    if (c == '\0') break;
    UPrim p;
    if (!u.prim(&p, "", 0)) return fail(u.error);
    if (p.spec != "class") root.kids.push_back(std::move(p));
  }
  if (!u.error.empty()) return fail(u.error);
  hints->meters_per_unit = 0.01;  // USD 기본값은 센티미터
  if (stage.count("metersPerUnit") && stage["metersPerUnit"].k == 'n' && stage["metersPerUnit"].num > 0)
    hints->meters_per_unit = stage["metersPerUnit"].num;
  hints->up = stage.count("upAxis") && stage["upAxis"].str == "Z" ? "z" : "y";
  std::map<std::string, const UPrim*> paths;
  std::function<void(const UPrim&)> index = [&](const UPrim& p) {
    paths[p.path] = &p;
    for (const UPrim& k : p.kids) index(k);
  };
  for (const UPrim& k : root.kids) index(k);
  // 재질
  auto material = [&](const std::string& path) {
    MeshMaterial mm;
    const UPrim* m = find_path(paths, path);
    if (!m) return mm;
    mm.name = m->name;
    if (auto it = m->meta.find("customData"); it != m->meta.end())
      for (const UVal& e : it->second.items)
        if (e.str == "prismName" && !e.items.empty() && e.items[0].k == 's') mm.name = e.items[0].str;
    std::function<void(const UPrim&)> scan = [&](const UPrim& sh) {
      const UProp* id = sh.prop("info:id");
      if (id && id->has_value && id->value.str == "UsdPreviewSurface") {
        if (const UProp* dc = sh.prop("inputs:diffuseColor")) {
          if (dc->has_value) {
            const DVec3 c = vec3(dc->value, {0.18, 0.18, 0.18});
            mm.color = {float(c.x), float(c.y), float(c.z)};
          }
          if (!dc->connect.empty())
            if (const UPrim* tex = find_path(paths, dc->connect))
              if (const UProp* file = tex->prop("inputs:file"); file && file->has_value) {
                mm.texture = file->value.str;
                mm.color = {1, 1, 1};
                if (const UProp* sc = tex->prop("inputs:scale"); sc && sc->has_value && sc->value.flat.size() >= 3)
                  mm.color = {float(sc->value.flat[0]), float(sc->value.flat[1]), float(sc->value.flat[2])};
              }
        }
        if (const UProp* op = sh.prop("inputs:opacity")) {
          std::string file;
          if (!op->connect.empty())
            if (const UPrim* tex = find_path(paths, op->connect))
              if (const UProp* f = tex->prop("inputs:file"); f && f->has_value) file = f->value.str;
          const UProp* cut = sh.prop("inputs:opacityThreshold");
          if (!file.empty() && file != mm.texture) {
            out->report.warnings.push_back(mm.name + ": 따로 둔 알파 그림은 못 읽음 (바탕색 그림의 알파에 넣어야 비침): " + file);
          } else if (cut && cut->has_value && cut->value.num > 0) {
            if (!file.empty()) mm.alpha_cutoff = float(std::min(cut->value.num, 1.0));
          } else {
            set_opacity(mm, op->connect.empty() && op->has_value ? op->value.num : 1.0, !file.empty());
          }
        }
      }
      for (const UPrim& k : sh.kids) scan(k);
    };
    scan(*m);
    if (!mm.texture.empty()) {
      std::string t = mm.texture;
      if (t.rfind("./", 0) == 0) t.erase(0, 2);
      std::error_code ec;
      if (!packaged.count(t) && !fs::exists(fs::path(base_dir) / t, ec) && !fs::exists(fs::path(t), ec))
        out->report.missing_textures.push_back(mm.texture);
      mm.texture = t;
    }
    return mm;
  };
  auto binding = [&](const UPrim& p) -> std::string {
    if (const UProp* b = p.prop("material:binding"); b && !b->targets.empty()) return b->targets[0];
    return {};
  };
  std::set<std::string> skipped;
  auto mesh_of = [&](const UPrim& p, MeshAsset* a) -> bool {
    const UProp* pts = p.prop("points");
    const UProp* cnt = p.prop("faceVertexCounts");
    const UProp* idx = p.prop("faceVertexIndices");
    if (!pts || !cnt || !idx || !pts->has_value || !cnt->has_value || !idx->has_value) return false;
    const std::vector<double>& P = pts->value.flat;
    const std::vector<double>& C = cnt->value.flat;
    const std::vector<double>& I = idx->value.flat;
    const UProp* nrm = p.prop("primvars:normals");
    if (!nrm) nrm = p.prop("normals");
    const UProp* st = nullptr;
    for (const char* n : {"primvars:st", "primvars:st0", "primvars:UVMap", "primvars:uv", "primvars:map1"})
      if (!st) st = p.prop(n);
    if (!st)
      for (const UProp& pr : p.props)
        if (pr.type.rfind("texCoord2", 0) == 0 && pr.name.rfind("primvars:", 0) == 0 && pr.name.find(":indices") == std::string::npos) {
          st = &pr;
          break;
        }
    const UProp* col = p.prop("primvars:displayColor");
    const bool left = p.prop("orientation") && p.prop("orientation")->value.str == "leftHanded";
    // 면마다 슬롯
    std::vector<std::string> slot_paths{binding(p)};
    std::vector<uint32_t> face_slot(C.size(), 0);
    for (const UPrim& k : p.kids)
      if (k.type == "GeomSubset") {
        const std::string b = binding(k);
        auto it = std::find(slot_paths.begin(), slot_paths.end(), b);
        uint32_t slot = uint32_t(it - slot_paths.begin());
        if (it == slot_paths.end()) slot_paths.push_back(b);
        if (const UProp* fi = k.prop("indices"); fi && fi->has_value)
          for (double f : fi->value.flat)
            if (f >= 0 && size_t(f) < face_slot.size()) face_slot[size_t(f)] = slot;
      }
    PolyBuilder b(nrm && nrm->has_value, st && st->has_value, col && col->has_value && interp(col, "constant") != "constant");
    size_t corner = 0;
    const size_t npts = P.size() / 3;
    for (size_t f = 0; f < C.size(); ++f) {
      const size_t n = size_t(std::max(0.0, C[f]));
      if (corner + n > I.size()) break;
      b.begin(face_slot[f]);
      for (size_t j = 0; j < n; ++j) {
        const size_t c = left ? corner + (n - j) % n : corner + j;
        const double vi = I[c];
        if (vi < 0 || size_t(vi) >= npts) continue;
        const size_t v = size_t(vi);
        double nv[3] = {0, 1, 0}, uv[2] = {0, 0}, cv[3] = {1, 1, 1};
        primvar(p, nrm, 3, v, c, f, nv);
        primvar(p, st, 2, v, c, f, uv);
        primvar(p, col, 3, v, c, f, cv);
        b.corner({float(P[v * 3]), float(P[v * 3 + 1]), float(P[v * 3 + 2])}, {float(nv[0]), float(nv[1]), float(nv[2])},
                 {float(uv[0]), float(1.0 - uv[1])}, {float(cv[0]), float(cv[1]), float(cv[2])});
      }
      b.end();
      corner += n;
    }
    std::vector<MeshMaterial> mats;
    for (const std::string& sp : slot_paths) {
      MeshMaterial mm = sp.empty() ? MeshMaterial{} : material(sp);
      if (mm.name.empty()) mm.name = sp.empty() ? "재질" : sp;
      mats.push_back(mm);
    }
    // 재질이 없고 displayColor가 하나면 색으로
    if (slot_paths.size() == 1 && slot_paths[0].empty() && col && col->has_value && interp(col, "constant") == "constant" &&
        col->value.flat.size() >= 3)
      mats[0].color = {float(col->value.flat[0]), float(col->value.flat[1]), float(col->value.flat[2])};
    a->data = b.build(mats);
    const bool fn = nrm && nrm->has_value;
    if (!fn) a->data.compute_normals();
    if (looks_flipped(a->data, fn)) out->report.flipped.push_back(a->name);
    return !a->data.empty();
  };
  std::function<void(const UPrim&, int, int)> walk = [&](const UPrim& p, int parent, int depth) {
    if (depth > 128) return;
    if (p.type == "Material" || p.type == "Shader" || p.type == "NodeGraph" || p.type == "GeomSubset") return;
    if ((p.type == "Scope" || p.type.empty()) && !p.kids.empty() &&
        std::all_of(p.kids.begin(), p.kids.end(), [](const UPrim& k) { return k.type == "Material" || k.type == "NodeGraph"; }))
      return;  // 재질만 든 묶음
    if (p.type == "Cube" || p.type == "Sphere" || p.type == "Cylinder" || p.type == "Cone" || p.type == "Capsule" ||
        p.type == "Plane")
      skipped.insert("암시 도형(" + p.type + ")");
    if (p.type == "SkelRoot" || p.type == "Skeleton") skipped.insert("뼈대");
    if (p.type == "PointInstancer") skipped.insert("점 인스턴서");
    ImportedNode n;
    n.name = p.name;
    if (auto it = p.meta.find("customData"); it != p.meta.end())
      for (const UVal& e : it->second.items)
        if (e.str == "prismName" && !e.items.empty() && e.items[0].k == 's') n.name = e.items[0].str;
    if (auto it = p.meta.find("displayName"); it != p.meta.end() && it->second.k == 's') n.name = it->second.str;
    n.parent = parent;
    n.local = xform_ops(p);
    if (p.type == "Mesh") {
      MeshAsset a;
      a.name = n.name;
      if (mesh_of(p, &a)) {
        n.mesh = int(out->meshes.size());
        out->meshes.push_back(std::move(a));
      }
    }
    const int me = int(out->nodes.size());
    out->nodes.push_back(n);
    for (const UPrim& k : p.kids) walk(k, me, depth + 1);
  };
  for (const UPrim& k : root.kids) walk(k, -1, 0);
  (void)name;
  for (const std::string& s : u.unsupported) skipped.insert(s);
  for (const std::string& s : skipped) out->report.warnings.push_back("USD의 " + s + "은(는) 아직 읽지 않음");
  return true;
}

// ---------------------------------------------------------------- 쓰기

namespace {

// USD 프림 이름: 영문·숫자·_ 만, 숫자로 시작하지 않게
std::string prim_name(std::string_view s, std::set<std::string>* used) {
  std::string o;
  for (char c : s) o += std::isalnum(static_cast<unsigned char>(c)) || c == '_' ? c : '_';
  if (o.empty() || std::isdigit(static_cast<unsigned char>(o[0]))) o = "m_" + o;
  std::string base = o;
  for (int k = 2; used->count(o); ++k) o = base + "_" + std::to_string(k);
  used->insert(o);
  return o;
}

std::string usd_string(std::string_view s) {
  std::string o = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') o += '\\';
    if (c == '\n') {
      o += "\\n";
      continue;
    }
    o += c;
  }
  return o + "\"";
}

}  // namespace

bool write_usd(const fs::path& path, const std::vector<FlatMesh>& items, bool usdz, const ExportOptions& o,
               ExportStats* st, std::string* error) {
  std::ostringstream x;
  char buf[200];
  std::snprintf(buf, sizeof buf, "%.9g", 1.0 / (o.scale > 0 ? o.scale : 1.0));
  x << "#usda 1.0\n(\n    defaultPrim = \"Root\"\n    doc = \"Prism Engine\"\n    metersPerUnit = " << buf
    << "\n    upAxis = \"" << (o.up == "z" ? "Z" : "Y") << "\"\n)\n\ndef Xform \"Root\"\n{\n";
  // 재질
  struct Mat {
    std::string prim;
    MeshMaterial m;
    std::string file;  // 파일 안 그림 경로
  };
  std::vector<Mat> mats;
  std::vector<std::vector<size_t>> slot_mat(items.size());
  std::set<std::string> used_mats;
  std::vector<ZipEntry> package;
  for (size_t i = 0; i < items.size(); ++i)
    for (const MeshMaterial& mm : items[i].mesh.materials) {
      size_t k = 0;
      for (; k < mats.size(); ++k)
        if (mats[k].m.name == mm.name && mats[k].m.color == mm.color && mats[k].m.texture == mm.texture) break;
      if (k == mats.size()) {
        Mat m{prim_name(mm.name.empty() ? "Material" : mm.name, &used_mats), mm, mm.texture};
        if (usdz && !mm.texture.empty()) {  // 그림을 꾸러미에 넣는다 (찾으면)
          std::string bytes;
          // 그림 경로는 내보낼 파일 폴더 기준 (OBJ·glTF와 같음), 없으면 그대로 본다
          const fs::path tp = fs::path(mm.texture);
          const bool found = (tp.is_relative() && read_file(fs::path(path).parent_path() / tp, &bytes)) ||
                             read_file(tp, &bytes);
          if (found) {
            m.file = "textures/" + fs::path(mm.texture).filename().string();
            bool have = false;
            for (const ZipEntry& e : package) have = have || e.name == m.file;
            if (!have) package.push_back({m.file, bytes});
          }
        }
        mats.push_back(m);
      }
      slot_mat[i].push_back(k);
    }
  std::set<std::string> used;
  used.insert("Materials");
  for (size_t i = 0; i < items.size(); ++i) {
    const MeshData& m = items[i].mesh;
    const std::string pn = prim_name(items[i].name, &used);
    const bool single = m.subs.size() == 1;
    x << "    def Mesh \"" << pn << "\" (\n        prepend apiSchemas = [\"MaterialBindingAPI\"]\n";
    if (pn != items[i].name) x << "        customData = {\n            string prismName = " << usd_string(items[i].name) << "\n        }\n";
    x << "    )\n    {\n";
    x << "        int[] faceVertexCounts = [";
    for (size_t t = 0; t < m.triangles(); ++t) x << (t ? ", 3" : "3");
    x << "]\n        int[] faceVertexIndices = [";
    // 삼각형은 슬롯 순서대로 이미 모여 있다
    size_t face = 0;
    std::vector<std::pair<uint32_t, std::pair<size_t, size_t>>> ranges;
    bool first = true;
    for (const auto& s : m.subs) {
      ranges.push_back({s.material, {face, face + s.count / 3}});
      face += s.count / 3;
      for (uint32_t k = 0; k < s.count; ++k) {
        x << (first ? "" : ", ") << m.indices[s.first + k];
        first = false;
      }
    }
    x << "]\n        point3f[] points = [";
    for (size_t k = 0; k < m.positions.size(); ++k) {
      std::snprintf(buf, sizeof buf, "%s(%.7g, %.7g, %.7g)", k ? ", " : "", double(m.positions[k][0]),
                    double(m.positions[k][1]), double(m.positions[k][2]));
      x << buf;
    }
    x << "]\n";
    if (m.normals.size() == m.positions.size()) {
      x << "        normal3f[] normals = [";
      for (size_t k = 0; k < m.normals.size(); ++k) {
        std::snprintf(buf, sizeof buf, "%s(%.6g, %.6g, %.6g)", k ? ", " : "", double(m.normals[k][0]),
                      double(m.normals[k][1]), double(m.normals[k][2]));
        x << buf;
      }
      x << "] (\n            interpolation = \"vertex\"\n        )\n";
    }
    if (!m.uvs.empty() && m.uvs.size() == m.positions.size()) {
      x << "        texCoord2f[] primvars:st = [";
      for (size_t k = 0; k < m.uvs.size(); ++k) {
        std::snprintf(buf, sizeof buf, "%s(%.6g, %.6g)", k ? ", " : "", double(m.uvs[k][0]), 1.0 - double(m.uvs[k][1]));
        x << buf;
      }
      x << "] (\n            interpolation = \"vertex\"\n        )\n";
    }
    if (!m.colors.empty() && m.colors.size() == m.positions.size()) {
      x << "        color3f[] primvars:displayColor = [";
      for (size_t k = 0; k < m.colors.size(); ++k) {
        std::snprintf(buf, sizeof buf, "%s(%.6g, %.6g, %.6g)", k ? ", " : "", double(m.colors[k][0]),
                      double(m.colors[k][1]), double(m.colors[k][2]));
        x << buf;
      }
      x << "] (\n            interpolation = \"vertex\"\n        )\n";
    }
    x << "        uniform token subdivisionScheme = \"none\"\n";
    if (!single) x << "        uniform token subsetFamily:materialBind:familyType = \"partition\"\n";
    if (single && m.subs[0].material < slot_mat[i].size())
      x << "        rel material:binding = </Root/Materials/" << mats[slot_mat[i][m.subs[0].material]].prim << ">\n";
    if (!single)
      for (size_t r = 0; r < ranges.size(); ++r) {
        const uint32_t slot = ranges[r].first;
        x << "\n        def GeomSubset \"slot" << r << "\" (\n            prepend apiSchemas = [\"MaterialBindingAPI\"]\n"
          << "        )\n        {\n            uniform token elementType = \"face\"\n"
          << "            uniform token familyName = \"materialBind\"\n            int[] indices = [";
        for (size_t f = ranges[r].second.first; f < ranges[r].second.second; ++f)
          x << (f > ranges[r].second.first ? ", " : "") << f;
        x << "]\n";
        if (slot < slot_mat[i].size())
          x << "            rel material:binding = </Root/Materials/" << mats[slot_mat[i][slot]].prim << ">\n";
        x << "        }\n";
      }
    x << "    }\n\n";
    st->triangles += m.triangles();
  }
  x << "    def Scope \"Materials\"\n    {\n";
  for (const Mat& m : mats) {
    const std::string base = "/Root/Materials/" + m.prim;
    x << "        def Material \"" << m.prim << "\"";
    if (m.prim != m.m.name && !m.m.name.empty())
      x << " (\n            customData = {\n                string prismName = " << usd_string(m.m.name)
        << "\n            }\n        )";
    x << "\n        {\n"
      << "            token outputs:surface.connect = <" << base << "/Surface.outputs:surface>\n\n"
      << "            def Shader \"Surface\"\n            {\n                uniform token info:id = \"UsdPreviewSurface\"\n";
    if (m.file.empty()) {
      std::snprintf(buf, sizeof buf, "                color3f inputs:diffuseColor = (%.6g, %.6g, %.6g)\n",
                    double(m.m.color[0]), double(m.m.color[1]), double(m.m.color[2]));
      x << buf;
    } else {
      x << "                color3f inputs:diffuseColor.connect = <" << base << "/Texture.outputs:rgb>\n";
    }
    x << "                float inputs:roughness = 0.5\n                token outputs:surface\n            }\n";
    if (!m.file.empty()) {
      x << "\n            def Shader \"Texture\"\n            {\n                uniform token info:id = \"UsdUVTexture\"\n"
        << "                asset inputs:file = @" << m.file << "@\n"
        << "                float2 inputs:st.connect = <" << base << "/Coords.outputs:result>\n";
      std::snprintf(buf, sizeof buf, "                float4 inputs:scale = (%.6g, %.6g, %.6g, 1)\n", double(m.m.color[0]),
                    double(m.m.color[1]), double(m.m.color[2]));
      x << buf << "                float3 outputs:rgb\n            }\n\n"
        << "            def Shader \"Coords\"\n            {\n                uniform token info:id = \"UsdPrimvarReader_float2\"\n"
        << "                string inputs:varname = \"st\"\n                float2 outputs:result\n            }\n";
    }
    x << "        }\n";
  }
  x << "    }\n}\n";
  if (!usdz) {
    if (!write_file(path, x.str(), error)) return false;
    st->files = {path.string()};
    return true;
  }
  std::vector<ZipEntry> entries;
  entries.push_back({fs::path(path).stem().string() + ".usda", x.str()});
  for (ZipEntry& e : package) entries.push_back(std::move(e));
  if (!write_file(path, zip_write(entries, 64), error)) return false;
  st->files = {path.string()};
  return true;
}

}  // namespace prism::editor::mio
