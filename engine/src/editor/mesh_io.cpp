// 모델 파일 읽고 쓰기 (mesh_io.hpp). 예외를 쓰지 않는다(웹 빌드). 숫자는 strtod로 읽는다.
#include "prism/editor/mesh_io.hpp"

#include "mesh_io_internal.hpp"
#include "prism/editor/material.hpp"
#include "prism/image/image.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>

namespace prism::editor {

namespace fs = std::filesystem;

namespace mio {

std::string lower(std::string s) {
  for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

bool read_file(const fs::path& p, std::string* out) {
  std::ifstream f(p, std::ios::binary);
  if (!f) return false;
  std::stringstream ss;
  ss << f.rdbuf();
  *out = ss.str();
  return true;
}

bool write_file(const fs::path& p, std::string_view bytes, std::string* error) {
  std::error_code ec;
  if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
  std::ofstream f(p, std::ios::binary | std::ios::trunc);
  f.write(bytes.data(), std::streamsize(bytes.size()));
  if (!f) {
    if (error) *error = "파일을 쓸 수 없음: " + p.string();
    return false;
  }
  return true;
}


namespace {
DVec3 d3(const V3& v) { return {double(v[0]), double(v[1]), double(v[2])}; }
}  // namespace

// 메시가 닫혀 있고 부피가 음수면, 또는 파일 법선이 감김과 반대면 뒤집혔다
bool looks_flipped(const MeshData& m, bool file_normals) {
  if (m.indices.size() < 12) return false;
  if (file_normals && m.normals.size() == m.positions.size()) {
    size_t against = 0, total = 0;
    for (size_t i = 0; i + 2 < m.indices.size(); i += 3) {
      const DVec3 a = d3(m.positions[m.indices[i]]), b = d3(m.positions[m.indices[i + 1]]), c = d3(m.positions[m.indices[i + 2]]);
      const DVec3 fn = xf::cross(b - a, c - a);
      if (xf::length(fn) < 1e-20) continue;
      const DVec3 vn = d3(m.normals[m.indices[i]]) + d3(m.normals[m.indices[i + 1]]) + d3(m.normals[m.indices[i + 2]]);
      ++total;
      if (xf::dot(fn, vn) < 0) ++against;
    }
    if (total > 0 && against * 10 > total * 6) return true;
  }
  // 닫힌 메시: 모서리마다 두 번 (용접한 정점으로)
  std::map<std::array<float, 3>, uint32_t> weld;
  std::vector<uint32_t> canon(m.positions.size());
  for (size_t i = 0; i < m.positions.size(); ++i) canon[i] = weld.emplace(m.positions[i], uint32_t(i)).first->second;
  std::map<std::pair<uint32_t, uint32_t>, int> edges;
  double volume = 0;
  for (size_t i = 0; i + 2 < m.indices.size(); i += 3) {
    const uint32_t v[3] = {canon[m.indices[i]], canon[m.indices[i + 1]], canon[m.indices[i + 2]]};
    for (int k = 0; k < 3; ++k) {
      const uint32_t a = v[k], b = v[(k + 1) % 3];
      ++edges[{std::min(a, b), std::max(a, b)}];
    }
    const DVec3 a = d3(m.positions[v[0]]), b = d3(m.positions[v[1]]), c = d3(m.positions[v[2]]);
    volume += xf::dot(a, xf::cross(b, c));
  }
  for (auto& [e, n] : edges)
    if (n != 2) return false;
  return volume < 0;
}

std::string safe_name(std::string s) {
  for (char& c : s)
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r') c = '_';
  return s.empty() ? std::string("mesh") : s;
}


// ---- 비침과 glTF 재질
void set_opacity(MeshMaterial& m, double opacity, bool alpha_in_map) {
  if (!(opacity > 0) || opacity > 1) opacity = 1;
  m.opacity = float(opacity);
  if (opacity < 0.999 || alpha_in_map) m.blend = true;
}

long GltfMaterials::image(const std::string& path, const std::function<size_t(const void*, size_t)>& view) {
  if (auto it = image_index.find(path); it != image_index.end()) return long(it->second);
  std::string bytes, mime;
  const std::string ext = lower(fs::path(path).extension().string());
  if (ext == ".png" || ext == ".jpg" || ext == ".jpeg") {
    if (!read_file(path, &bytes)) return -1;
    mime = ext == ".png" ? "image/png" : "image/jpeg";
  } else {  // glTF가 못 담는 형식은 PNG로 바꾼다
    image::Image img;
    std::string why;
    if (!image::load(path, &img, &why)) return -1;
    if (img.hdr()) image::to_rgba8(img);
    if (img.block != image::Block::None && !image::decompress_blocks(img, &why)) return -1;
    if (img.rgba8.size() < size_t(img.width) * img.height * 4) return -1;
    const std::vector<uint8_t> png = image::encode_png(img.rgba8, img.width, img.height);
    bytes.assign(png.begin(), png.end());
    mime = "image/png";
  }
  if (bytes.empty()) return -1;
  Json im = Json::object(), tex = Json::object();
  im.set("bufferView", double(view(bytes.data(), bytes.size())));
  im.set("mimeType", mime);
  im.set("name", fs::path(path).stem().string());
  tex.set("source", double(images.size()));
  images.push(std::move(im));
  textures.push(std::move(tex));
  image_index[path] = textures.size() - 1;
  return long(textures.size() - 1);
}

size_t GltfMaterials::add(const MeshMaterial& m, const std::function<size_t(const void*, size_t)>& view) {
  char values[200];
  std::snprintf(values, sizeof values, "|%.6f,%.6f,%.6f|%d,%.4f,%.4f|%.5g,%.5g|", double(m.color[0]), double(m.color[1]), double(m.color[2]),
                int(m.blend), double(m.opacity), double(m.alpha_cutoff), double(m.uv_scale[0]), double(m.uv_scale[1]));
  const auto [it, fresh] = index.emplace(m.name + values + m.texture, materials.size());
  if (!fresh) return it->second;
  Json mj = Json::object(), pbr = Json::object();
  const double c4[4] = {m.color[0], m.color[1], m.color[2], m.blend ? double(m.opacity) : 1.0};
  pbr.set("baseColorFactor", Json::numbers(std::begin(c4), std::end(c4)));
  pbr.set("metallicFactor", 0.0);
  pbr.set("roughnessFactor", 0.8);
  std::error_code ec;
  if (const long tex = m.texture.empty() || !fs::exists(m.texture, ec) ? -1 : image(m.texture, view); tex >= 0) {
    Json t = Json::object();
    t.set("index", double(tex));
    if (m.uv_scale[0] != 1 || m.uv_scale[1] != 1) {
      const double sc[2] = {m.uv_scale[0], m.uv_scale[1]};
      Json tt = Json::object(), ext = Json::object();
      tt.set("scale", Json::numbers(std::begin(sc), std::end(sc)));
      ext.set("KHR_texture_transform", std::move(tt));
      t.set("extensions", std::move(ext));
      if (!extensions.size()) extensions.push("KHR_texture_transform");
    }
    pbr.set("baseColorTexture", std::move(t));
  }
  mj.set("name", m.name);
  mj.set("pbrMetallicRoughness", std::move(pbr));
  if (m.blend) {
    mj.set("alphaMode", "BLEND");
    mj.set("doubleSided", true);  // 엔진은 늘 두 면을 그린다
  } else if (m.alpha_cutoff > 0) {
    mj.set("alphaMode", "MASK");
    mj.set("alphaCutoff", double(m.alpha_cutoff));
    mj.set("doubleSided", true);
  }
  materials.push(std::move(mj));
  return it->second;
}

void GltfMaterials::write(Json& doc) {
  if (materials.size()) doc.set("materials", std::move(materials));
  if (textures.size()) doc.set("textures", std::move(textures));
  if (images.size()) doc.set("images", std::move(images));
  if (extensions.size()) doc.set("extensionsUsed", std::move(extensions));
}

// ---- PolyBuilder
size_t PolyBuilder::KeyHash::operator()(const std::array<uint32_t, 11>& k) const {
  uint64_t h = 1469598103934665603ull;
  for (uint32_t v : k) h = (h ^ v) * 1099511628211ull;
  return size_t(h);
}

void PolyBuilder::begin(uint32_t material) {
  material_ = material;
  poly_.clear();
}

void PolyBuilder::corner(const V3& p, const V3& n, const V2& uv, const V3& c) {
  poly_.push_back({p, normals_ ? n : V3{}, uvs_ ? uv : V2{}, colors_ ? c : V3{}});
}

uint32_t PolyBuilder::add_vertex(const Corner& c) {
  std::array<uint32_t, 11> k{};
  const float f[11] = {c.p[0], c.p[1], c.p[2], c.n[0], c.n[1], c.n[2], c.uv[0], c.uv[1], c.c[0], c.c[1], c.c[2]};
  for (size_t i = 0; i < 11; ++i) {
    const float v = f[i] == 0.0f ? 0.0f : f[i];  // -0과 0을 같게
    std::memcpy(&k[i], &v, 4);
  }
  auto [it, fresh] = index_.emplace(k, uint32_t(verts_.size()));
  if (fresh) verts_.push_back(c);
  return it->second;
}

void PolyBuilder::end() {
  if (poly_.size() >= 3) {
    ++polygons_;
    const uint32_t first = add_vertex(poly_[0]);
    uint32_t prev = add_vertex(poly_[1]);
    for (size_t i = 2; i < poly_.size(); ++i) {
      const uint32_t cur = add_vertex(poly_[i]);
      if (first != prev && prev != cur && first != cur) tris_.push_back({material_, {first, prev, cur}});
      prev = cur;
    }
  }
  poly_.clear();
}

MeshData PolyBuilder::build(std::vector<MeshMaterial> materials) const {
  MeshData m;
  m.positions.reserve(verts_.size());
  for (const Corner& c : verts_) {
    m.positions.push_back(c.p);
    if (normals_) m.normals.push_back(c.n);
    if (uvs_) m.uvs.push_back(c.uv);
    if (colors_) m.colors.push_back(c.c);
  }
  uint32_t max_mat = 0;
  for (const auto& t : tris_) max_mat = std::max(max_mat, t.first);
  while (materials.size() <= max_mat) materials.push_back({"재질 " + std::to_string(materials.size()), {0.8f, 0.8f, 0.8f}, {}});
  // 쓰인 재질만 남긴다 (번호 순서는 그대로)
  for (uint32_t mat = 0; mat <= max_mat; ++mat) {
    MeshData::Sub sub;
    sub.first = uint32_t(m.indices.size());
    sub.material = uint32_t(m.materials.size());
    for (const auto& t : tris_)
      if (t.first == mat) m.indices.insert(m.indices.end(), t.second.begin(), t.second.end());
    sub.count = uint32_t(m.indices.size()) - sub.first;
    if (sub.count == 0) continue;
    m.subs.push_back(sub);
    m.materials.push_back(materials[mat]);
  }
  if (m.materials.empty()) m.materials.push_back(materials.empty() ? MeshMaterial{} : materials[0]);
  return m;
}

// %20 같은 것을 푼다. 16진수 두 자리가 아니면 그대로 둔다
std::string unescape_uri(std::string_view uri) {
  auto hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
  std::string out;
  out.reserve(uri.size());
  for (size_t i = 0; i < uri.size(); ++i) {
    const int hi = uri[i] == '%' && i + 2 < uri.size() ? hex(uri[i + 1]) : -1;
    const int lo = hi >= 0 ? hex(uri[i + 2]) : -1;
    if (lo >= 0) {
      out.push_back(char(hi * 16 + lo));
      i += 2;
    } else {
      out.push_back(uri[i]);
    }
  }
  return out;
}

std::string find_texture(const std::string& base_dir, const std::string& written) {
  std::error_code ec;
  const fs::path base(base_dir);
  const std::string plain = unescape_uri(written);
  for (const std::string& p : {written, plain})
    if (fs::is_regular_file(base / p, ec)) return p;  // 절대 경로면 base는 무시된다
  const fs::path name = fs::path(plain).filename();
  std::vector<fs::path> names{name};
  const std::string ext = lower(name.extension().string());
  if (ext == ".jpg" || ext == ".jpeg") names.push_back(fs::path(name).replace_extension(ext == ".jpg" ? ".jpeg" : ".jpg"));
  for (const char* dir : {"", "textures", "../textures"})
    for (const fs::path& n : names)
      if (fs::is_regular_file(base / dir / n, ec)) return (fs::path(dir) / n).generic_string();
  return {};
}

}  // namespace mio

namespace {

using mio::V2;
using mio::V3;
using mio::lower;
using mio::looks_flipped;
using mio::read_file;
using mio::safe_name;
using mio::write_file;

// 글 줄을 공백으로 나눈다
std::vector<std::string_view> split_ws(std::string_view line) {
  std::vector<std::string_view> out;
  size_t i = 0;
  while (i < line.size()) {
    while (i < line.size() && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r')) ++i;
    size_t j = i;
    while (j < line.size() && line[j] != ' ' && line[j] != '\t' && line[j] != '\r') ++j;
    if (j > i) out.push_back(line.substr(i, j - i));
    i = j;
  }
  return out;
}

double num(std::string_view s, double d = 0) {
  if (s.empty() || s.size() > 63) return d;
  char buf[64];
  std::memcpy(buf, s.data(), s.size());
  buf[s.size()] = 0;
  char* end = nullptr;
  const double v = std::strtod(buf, &end);
  return end == buf ? d : v;
}

long inum(std::string_view s, long d = 0) {
  if (s.empty() || s.size() > 31) return d;
  char buf[32];
  std::memcpy(buf, s.data(), s.size());
  buf[s.size()] = 0;
  char* end = nullptr;
  const long v = std::strtol(buf, &end, 10);
  return end == buf ? d : v;
}

template <class F>
void for_lines(std::string_view text, F&& f) {
  size_t i = 0;
  while (i < text.size()) {
    size_t j = text.find('\n', i);
    if (j == std::string_view::npos) j = text.size();
    f(text.substr(i, j - i));
    i = j + 1;
  }
}

DVec3 d3(const V3& v) { return {double(v[0]), double(v[1]), double(v[2])}; }

xf::Affine convert_matrix(const std::string& up, double s) {
  xf::Affine c;
  if (up == "z") {  // (x, y, z) → (x, z, -y)
    c.l.m[0][0] = 1; c.l.m[0][1] = 0; c.l.m[0][2] = 0;
    c.l.m[1][0] = 0; c.l.m[1][1] = 0; c.l.m[1][2] = 1;
    c.l.m[2][0] = 0; c.l.m[2][1] = -1; c.l.m[2][2] = 0;
  }
  for (auto& row : c.l.m)
    for (double& v : row) v *= s;
  return c;
}

double unit_meters(const std::string& unit) {
  if (unit == "cm") return 0.01;
  if (unit == "mm") return 0.001;
  if (unit == "in") return 0.0254;
  if (unit == "ft") return 0.3048;
  return 1.0;
}

// 미터 값에 맞는 단위 이름 (맞는 것이 없으면 "0.5m"처럼)
std::string unit_name(double mpu) {
  for (const char* u : {"m", "cm", "mm", "in", "ft"})
    if (std::abs(unit_meters(u) / mpu - 1.0) < 1e-6) return u;
  char buf[48];
  std::snprintf(buf, sizeof buf, "%.6gm", mpu);
  return buf;
}

// ---------------------------------------------------------------- OBJ

struct ObjMaterial {
  V3 color{0.8f, 0.8f, 0.8f};
  std::string texture;
  std::string alpha_map;
  float opacity = 1.0f;
};

void read_mtl(std::string_view text, std::map<std::string, ObjMaterial>& mats, std::vector<std::string>& textures) {
  std::string cur;
  for_lines(text, [&](std::string_view line) {
    auto w = split_ws(line);
    if (w.empty() || w[0][0] == '#') return;
    if (w[0] == "newmtl" && w.size() >= 2) {
      cur = std::string(w[1]);
      mats[cur];
    } else if (w[0] == "Kd" && w.size() >= 4 && !cur.empty()) {
      mats[cur].color = {float(num(w[1], 0.8)), float(num(w[2], 0.8)), float(num(w[3], 0.8))};
    } else if (w[0] == "map_Kd" && w.size() >= 2 && !cur.empty()) {
      mats[cur].texture = std::string(w.back());
      textures.push_back(mats[cur].texture);
    } else if (w[0] == "map_d" && w.size() >= 2 && !cur.empty()) {
      mats[cur].alpha_map = std::string(w.back());
    } else if (w[0] == "d" && w.size() >= 2 && !cur.empty()) {  // "d -halo 0.5"도 있다
      mats[cur].opacity = float(std::clamp(num(w.back(), 1), 0.0, 1.0));
    } else if (w[0] == "Tr" && w.size() >= 2 && !cur.empty()) {
      mats[cur].opacity = float(std::clamp(1 - num(w[1], 0), 0.0, 1.0));
    }
  });
}

bool read_obj(std::string_view text, const std::string& base_dir, const std::string& file_name, ImportResult* out) {
  std::vector<V3> pos, nrm, col;
  std::vector<V2> uv;
  std::map<std::string, ObjMaterial> mats;
  std::vector<std::string> textures;
  struct Obj {
    std::string name;
    MeshData mesh;
    std::map<std::array<long, 3>, uint32_t> verts;
    std::map<std::string, uint32_t> mat_index;
    uint32_t cur_mat = 0;
    bool file_normals = false;
  };
  std::vector<Obj> objs;
  std::string cur_mtl;
  auto obj = [&]() -> Obj& {
    if (objs.empty()) objs.push_back({file_name, {}, {}, {}, 0, false});
    return objs.back();
  };
  auto use_material = [&](Obj& o, const std::string& name) {
    auto [it, fresh] = o.mat_index.emplace(name, uint32_t(o.mesh.materials.size()));
    if (fresh) {
      MeshMaterial m;
      m.name = name.empty() ? "기본" : name;
      if (auto mt = mats.find(name); mt != mats.end()) {
        m.color = mt->second.color;
        m.texture = mt->second.texture;
        mio::set_opacity(m, mt->second.opacity, !mt->second.alpha_map.empty() && mt->second.alpha_map == mt->second.texture);
        if (!mt->second.alpha_map.empty() && mt->second.alpha_map != mt->second.texture)
          out->report.warnings.push_back(m.name + ": 따로 둔 알파 그림은 못 읽음 (바탕색 그림의 알파에 넣어야 비침): " + mt->second.alpha_map);
      }
      o.mesh.materials.push_back(m);
    }
    o.cur_mat = it->second;
    if (o.mesh.subs.empty() || o.mesh.subs.back().material != o.cur_mat)
      o.mesh.subs.push_back({uint32_t(o.mesh.indices.size()), 0, o.cur_mat});
  };
  bool any_color = false;
  for_lines(text, [&](std::string_view line) {
    auto w = split_ws(line);
    if (w.empty() || w[0][0] == '#') return;
    const std::string_view k = w[0];
    if (k == "v" && w.size() >= 4) {
      pos.push_back({float(num(w[1])), float(num(w[2])), float(num(w[3]))});
      if (w.size() >= 7) {
        col.resize(pos.size() - 1, {1, 1, 1});
        col.push_back({float(num(w[4], 1)), float(num(w[5], 1)), float(num(w[6], 1))});
        any_color = true;
      }
    } else if (k == "vn" && w.size() >= 4) {
      nrm.push_back({float(num(w[1])), float(num(w[2])), float(num(w[3]))});
    } else if (k == "vt" && w.size() >= 3) {
      uv.push_back({float(num(w[1])), float(num(w[2]))});
    } else if ((k == "o" || k == "g") && w.size() >= 2) {
      Obj& o = obj();
      if (o.mesh.indices.empty() && objs.size() == 1 && o.name == file_name) o.name = std::string(w[1]);
      else if (!o.mesh.indices.empty()) objs.push_back({std::string(w[1]), {}, {}, {}, 0, false});
      else o.name = std::string(w[1]);
      use_material(objs.back(), cur_mtl);
    } else if (k == "usemtl") {
      cur_mtl = w.size() >= 2 ? std::string(w[1]) : std::string();
      use_material(obj(), cur_mtl);
    } else if (k == "mtllib" && w.size() >= 2) {
      std::string t;
      const std::string lib(line.substr(line.find(w[1])));
      std::string trimmed = lib;
      while (!trimmed.empty() && (trimmed.back() == '\r' || trimmed.back() == ' ')) trimmed.pop_back();
      if (read_file(fs::path(base_dir) / trimmed, &t)) read_mtl(t, mats, textures);
      else out->report.missing_textures.push_back(trimmed);
    } else if (k == "f" && w.size() >= 4) {
      Obj& o = obj();
      if (o.mesh.subs.empty()) use_material(o, cur_mtl);
      std::vector<uint32_t> face;
      for (size_t i = 1; i < w.size(); ++i) {
        // v, v/vt, v//vn, v/vt/vn (음수는 끝에서부터)
        long idx[3] = {0, 0, 0};
        std::string_view part = w[i];
        for (int c = 0; c < 3 && !part.empty(); ++c) {
          const size_t slash = part.find('/');
          idx[c] = inum(part.substr(0, slash), 0);
          if (slash == std::string_view::npos) break;
          part.remove_prefix(slash + 1);
        }
        auto fix = [](long v, size_t n) -> long { return v < 0 ? long(n) + v : v - 1; };
        const long vp = fix(idx[0], pos.size()), vt = idx[1] ? fix(idx[1], uv.size()) : -1,
                   vn = idx[2] ? fix(idx[2], nrm.size()) : -1;
        if (vp < 0 || size_t(vp) >= pos.size()) return;  // 잘못된 면은 건너뛴다
        const std::array<long, 3> key{vp, vt, vn};
        auto [it, fresh] = o.verts.emplace(key, uint32_t(o.mesh.positions.size()));
        if (fresh) {
          o.mesh.positions.push_back(pos[size_t(vp)]);
          if (vn >= 0 && size_t(vn) < nrm.size()) {
            o.mesh.normals.push_back(nrm[size_t(vn)]);
            o.file_normals = true;
          } else {
            o.mesh.normals.push_back({0, 0, 0});
          }
          o.mesh.uvs.push_back(vt >= 0 && size_t(vt) < uv.size() ? uv[size_t(vt)] : V2{0, 0});
          o.mesh.colors.push_back(size_t(vp) < col.size() ? col[size_t(vp)] : V3{1, 1, 1});
        }
        face.push_back(it->second);
      }
      for (size_t i = 1; i + 1 < face.size(); ++i) {
        o.mesh.indices.insert(o.mesh.indices.end(), {face[0], face[i], face[i + 1]});
        o.mesh.subs.back().count += 3;
      }
    }
  });
  for (auto& t : textures)
    if (!t.empty() && !fs::exists(fs::path(base_dir) / t)) out->report.missing_textures.push_back(t);
  for (Obj& o : objs) {
    if (o.mesh.indices.empty()) continue;
    std::erase_if(o.mesh.subs, [](const MeshData::Sub& s) { return s.count == 0; });
    if (!any_color) o.mesh.colors.clear();
    if (uv.empty()) o.mesh.uvs.clear();
    if (!o.file_normals) o.mesh.normals.clear();
    MeshAsset a;
    a.name = o.name;
    a.data = std::move(o.mesh);
    if (!o.file_normals) a.data.compute_normals();
    ImportedNode n;
    n.name = a.name;
    n.mesh = int(out->meshes.size());
    if (looks_flipped(a.data, o.file_normals)) out->report.flipped.push_back(a.name);
    out->meshes.push_back(std::move(a));
    out->nodes.push_back(n);
  }
  return true;
}

// ---------------------------------------------------------------- STL

bool read_stl(std::string_view bytes, const std::string& name, ImportResult* out, std::string* error) {
  MeshData m;
  std::map<std::array<float, 6>, uint32_t> seen;
  auto vertex = [&](V3 p, V3 n) {
    const std::array<float, 6> key{p[0], p[1], p[2], n[0], n[1], n[2]};
    auto [it, fresh] = seen.emplace(key, uint32_t(m.positions.size()));
    if (fresh) {
      m.positions.push_back(p);
      m.normals.push_back(n);
    }
    m.indices.push_back(it->second);
  };
  auto face_normal = [](V3 a, V3 b, V3 c) {
    const DVec3 n = xf::normalize(xf::cross(d3(b) - d3(a), d3(c) - d3(a)));
    return V3{float(n.x), float(n.y), float(n.z)};
  };
  uint32_t count = 0;
  if (bytes.size() >= 84) std::memcpy(&count, bytes.data() + 80, 4);
  const bool binary = bytes.size() >= 84 && size_t(84) + size_t(count) * 50 == bytes.size();
  if (binary) {
    for (uint32_t t = 0; t < count; ++t) {
      const char* r = bytes.data() + 84 + size_t(t) * 50;
      float f[12];
      std::memcpy(f, r, 48);
      const V3 a{f[3], f[4], f[5]}, b{f[6], f[7], f[8]}, c{f[9], f[10], f[11]};
      const V3 n = face_normal(a, b, c);  // 파일 법선은 자주 틀려서 감김으로 잰다
      vertex(a, n);
      vertex(b, n);
      vertex(c, n);
    }
  } else {
    std::vector<V3> corners;
    for_lines(bytes, [&](std::string_view line) {
      auto w = split_ws(line);
      if (w.size() >= 4 && w[0] == "vertex") {
        corners.push_back({float(num(w[1])), float(num(w[2])), float(num(w[3]))});
        if (corners.size() == 3) {
          const V3 n = face_normal(corners[0], corners[1], corners[2]);
          for (const V3& c : corners) vertex(c, n);
          corners.clear();
        }
      }
    });
  }
  if (m.indices.empty()) {
    if (error) *error = "STL에 삼각형이 없음";
    return false;
  }
  MeshAsset a;
  a.name = name;
  a.data = std::move(m);
  if (looks_flipped(a.data, false)) out->report.flipped.push_back(name);
  ImportedNode n;
  n.name = name;
  n.mesh = 0;
  out->meshes.push_back(std::move(a));
  out->nodes.push_back(n);
  return true;
}

// ---------------------------------------------------------------- PLY

struct PlyProp {
  std::string name, type, count_type;  // count_type이 있으면 목록
};
struct PlyElement {
  std::string name;
  size_t count = 0;
  std::vector<PlyProp> props;
};

size_t ply_size(const std::string& t) {
  if (t == "char" || t == "uchar" || t == "int8" || t == "uint8") return 1;
  if (t == "short" || t == "ushort" || t == "int16" || t == "uint16") return 2;
  if (t == "int" || t == "uint" || t == "float" || t == "int32" || t == "uint32" || t == "float32") return 4;
  if (t == "double" || t == "float64") return 8;
  return 0;
}

double ply_read(const char* p, const std::string& t, bool big) {
  unsigned char b[8];
  const size_t n = ply_size(t);
  std::memcpy(b, p, n);
  if (big) std::reverse(b, b + n);
  if (t == "char" || t == "int8") return double(int8_t(b[0]));
  if (t == "uchar" || t == "uint8") return double(b[0]);
  if (t == "short" || t == "int16") { int16_t v; std::memcpy(&v, b, 2); return v; }
  if (t == "ushort" || t == "uint16") { uint16_t v; std::memcpy(&v, b, 2); return v; }
  if (t == "int" || t == "int32") { int32_t v; std::memcpy(&v, b, 4); return v; }
  if (t == "uint" || t == "uint32") { uint32_t v; std::memcpy(&v, b, 4); return v; }
  if (t == "float" || t == "float32") { float v; std::memcpy(&v, b, 4); return double(v); }
  double v;
  std::memcpy(&v, b, 8);
  return v;
}

bool read_ply(std::string_view bytes, const std::string& name, ImportResult* out, std::string* error, std::string* up_hint) {
  auto fail = [&](const std::string& why) {
    if (error) *error = why;
    return false;
  };
  const size_t end = bytes.find("end_header");
  if (bytes.substr(0, 3) != "ply" || end == std::string_view::npos) return fail("PLY 머리가 없음");
  size_t body = bytes.find('\n', end);
  if (body == std::string_view::npos) return fail("PLY 머리가 잘림");
  ++body;
  std::string format;
  std::vector<PlyElement> elems;
  for_lines(bytes.substr(0, end), [&](std::string_view line) {
    auto w = split_ws(line);
    if (w.empty()) return;
    if (w[0] == "format" && w.size() >= 2) format = std::string(w[1]);
    else if (w[0] == "element" && w.size() >= 3) elems.push_back({std::string(w[1]), size_t(inum(w[2])), {}});
    else if (w[0] == "property" && !elems.empty()) {
      if (w.size() >= 5 && w[1] == "list") elems.back().props.push_back({std::string(w[4]), std::string(w[3]), std::string(w[2])});
      else if (w.size() >= 3) elems.back().props.push_back({std::string(w[2]), std::string(w[1]), {}});
    } else if (w[0] == "comment") {
      const std::string c = lower(std::string(line));
      if (c.find("z-up") != std::string::npos || c.find("z_up") != std::string::npos || c.find("up z") != std::string::npos)
        *up_hint = "z";
    }
  });
  const bool ascii = format == "ascii", big = format == "binary_big_endian";
  if (!ascii && format != "binary_little_endian" && !big) return fail("모르는 PLY 형식: " + format);
  MeshData m;
  bool has_n = false, has_c = false, has_uv = false;
  std::string_view rest = bytes.substr(body);
  // 글 형식은 낱말 단위로
  std::vector<std::string_view> words;
  size_t wi = 0;
  if (ascii) {
    for_lines(rest, [&](std::string_view line) {
      for (auto w : split_ws(line)) words.push_back(w);
    });
  }
  size_t off = 0;
  auto next = [&](const std::string& type, double* v) -> bool {
    if (ascii) {
      if (wi >= words.size()) return false;
      *v = num(words[wi++]);
      return true;
    }
    const size_t n = ply_size(type);
    if (n == 0 || off + n > rest.size()) return false;
    *v = ply_read(rest.data() + off, type, big);
    off += n;
    return true;
  };
  for (const PlyElement& e : elems) {
    for (size_t i = 0; i < e.count; ++i) {
      V3 p{0, 0, 0}, n{0, 0, 0}, c{1, 1, 1};
      V2 uv{0, 0};
      std::vector<uint32_t> face;
      for (const PlyProp& pr : e.props) {
        double v = 0;
        if (!pr.count_type.empty()) {
          double cnt = 0;
          if (!next(pr.count_type, &cnt)) return fail("PLY가 잘림");
          for (int k = 0; k < int(cnt); ++k) {
            if (!next(pr.type, &v)) return fail("PLY가 잘림");
            if (e.name == "face" && (pr.name == "vertex_indices" || pr.name == "vertex_index")) face.push_back(uint32_t(v));
          }
          continue;
        }
        if (!next(pr.type, &v)) return fail("PLY가 잘림");
        if (e.name != "vertex") continue;
        const float f = float(v);
        const bool byte_color = pr.type == "uchar" || pr.type == "uint8";
        if (pr.name == "x") p[0] = f;
        else if (pr.name == "y") p[1] = f;
        else if (pr.name == "z") p[2] = f;
        else if (pr.name == "nx") { n[0] = f; has_n = true; }
        else if (pr.name == "ny") n[1] = f;
        else if (pr.name == "nz") n[2] = f;
        else if (pr.name == "red" || pr.name == "r") { c[0] = byte_color ? f / 255.0f : f; has_c = true; }
        else if (pr.name == "green" || pr.name == "g") c[1] = byte_color ? f / 255.0f : f;
        else if (pr.name == "blue" || pr.name == "b") c[2] = byte_color ? f / 255.0f : f;
        else if (pr.name == "s" || pr.name == "u" || pr.name == "texture_u") { uv[0] = f; has_uv = true; }
        else if (pr.name == "t" || pr.name == "v" || pr.name == "texture_v") uv[1] = f;
      }
      if (e.name == "vertex") {
        m.positions.push_back(p);
        m.normals.push_back(n);
        // 색은 sRGB로 저장돼 있다 → 선형
        auto lin = [](float s) { return s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f); };
        m.colors.push_back({lin(c[0]), lin(c[1]), lin(c[2])});
        m.uvs.push_back(uv);
      } else if (e.name == "face") {
        for (size_t k = 1; k + 1 < face.size(); ++k)
          if (face[0] < m.positions.size() && face[k] < m.positions.size() && face[k + 1] < m.positions.size())
            m.indices.insert(m.indices.end(), {face[0], face[k], face[k + 1]});
      }
    }
  }
  if (m.indices.empty()) return fail("PLY에 면이 없음 (점구름은 아직 못 가져옴)");
  if (!has_n) m.normals.clear();
  if (!has_c) m.colors.clear();
  if (!has_uv) m.uvs.clear();
  m.materials.push_back({"기본", has_c ? V3{1, 1, 1} : V3{0.8f, 0.8f, 0.8f}, {}});
  m.subs.push_back({0, uint32_t(m.indices.size()), 0});
  MeshAsset a;
  a.name = name;
  a.data = std::move(m);
  if (!has_n) a.data.compute_normals();
  if (looks_flipped(a.data, has_n)) out->report.flipped.push_back(name);
  ImportedNode node;
  node.name = name;
  node.mesh = 0;
  out->meshes.push_back(std::move(a));
  out->nodes.push_back(node);
  return true;
}

// ---------------------------------------------------------------- glTF

struct Gltf {
  Json doc;
  std::vector<std::string> buffers;
  std::string base_dir;
  std::string error;

  bool accessor(size_t index, int want_comps, std::vector<float>* out, size_t* count) {
    const Json& acc = doc["accessors"].is_arr() && index < doc["accessors"].size() ? doc["accessors"][index] : Json();
    if (!acc.is_obj()) return fail("accessor 없음");
    static const std::map<std::string, int> kComps = {{"SCALAR", 1}, {"VEC2", 2}, {"VEC3", 3}, {"VEC4", 4}, {"MAT4", 16}};
    auto ct = kComps.find(acc.str("type"));
    if (ct == kComps.end()) return fail("모르는 accessor type");
    const int comps = ct->second;
    const int type = int(acc.num("componentType", 5126));
    const size_t n = size_t(acc.num("count", 0));
    const bool normalized = acc.flag("normalized", false);
    *count = n;
    out->assign(n * size_t(want_comps), 0.0f);
    if (acc.has("bufferView") && !read(size_t(acc.num("bufferView", 0)), size_t(acc.num("byteOffset", 0)), type, comps, normalized, n, want_comps, out->data())) return false;
    // sparse: 몇 자리만 다른 값 (표정에 많이 쓴다)
    if (const Json& sp = acc["sparse"]; sp.is_obj()) {
      const size_t k = size_t(sp.num("count", 0));
      if (k > n) return fail("sparse가 accessor보다 김");
      std::vector<float> at(k), v(k * size_t(want_comps));
      const Json &si = sp["indices"], &sv = sp["values"];
      if (!read(size_t(si.num("bufferView", -1)), size_t(si.num("byteOffset", 0)), int(si.num("componentType", 5125)), 1, false, k, 1, at.data()) ||
          !read(size_t(sv.num("bufferView", -1)), size_t(sv.num("byteOffset", 0)), type, comps, normalized, k, want_comps, v.data()))
        return false;
      for (size_t i = 0; i < k; ++i) {
        const size_t to = size_t(at[i]);
        if (to >= n) return fail("sparse 자리가 범위 밖");
        std::copy_n(&v[i * size_t(want_comps)], want_comps, &(*out)[to * size_t(want_comps)]);
      }
    }
    return true;
  }
  bool read(size_t bvi, size_t offset, int type, int comps, bool normalized, size_t n, int want_comps, float* out) {
    const size_t csize = type == 5126 || type == 5125 ? 4 : type == 5123 || type == 5122 ? 2 : 1;
    if (!doc["bufferViews"].is_arr() || bvi >= doc["bufferViews"].size()) return fail("bufferView 없음");
    const Json& bv = doc["bufferViews"][bvi];
    const size_t buf = size_t(bv.num("buffer", 0));
    if (buf >= buffers.size()) return fail("buffer 없음");
    const std::string& data = buffers[buf];
    const size_t stride = bv.has("byteStride") ? size_t(bv.num("byteStride", 0)) : csize * size_t(comps);
    const size_t base = size_t(bv.num("byteOffset", 0)) + offset;
    if (n > 0 && base + stride * (n - 1) + csize * size_t(comps) > data.size()) return fail("accessor가 buffer 밖");
    for (size_t i = 0; i < n; ++i)
      for (int c = 0; c < std::min(comps, want_comps); ++c) {
        const char* p = data.data() + base + stride * i + csize * size_t(c);
        float v = 0;
        switch (type) {
          case 5126: std::memcpy(&v, p, 4); break;
          case 5125: { uint32_t u; std::memcpy(&u, p, 4); v = float(u); break; }
          case 5123: { uint16_t u; std::memcpy(&u, p, 2); v = normalized ? float(u) / 65535.0f : float(u); break; }
          case 5122: { int16_t u; std::memcpy(&u, p, 2); v = normalized ? std::max(float(u) / 32767.0f, -1.0f) : float(u); break; }
          case 5121: { uint8_t u = uint8_t(*p); v = normalized ? float(u) / 255.0f : float(u); break; }
          case 5120: { int8_t u = int8_t(*p); v = normalized ? std::max(float(u) / 127.0f, -1.0f) : float(u); break; }
          default: return fail("모르는 componentType");
        }
        out[i * size_t(want_comps) + size_t(c)] = v;
      }
    return true;
  }
  bool fail(std::string why) {
    error = std::move(why);
    return false;
  }
};

bool load_uri(const std::string& uri, const std::string& base_dir, std::string* out) {
  if (uri.rfind("data:", 0) == 0) {
    const size_t comma = uri.find(',');
    if (comma == std::string::npos) return false;
    return base64_decode(std::string_view(uri).substr(comma + 1), out);
  }
  return read_file(fs::path(base_dir) / mio::unescape_uri(uri), out);
}

// glTF 그림 uri(%xx 풀기) → 절대 경로
std::string gltf_image_path(const std::string& uri, const std::string& base_dir) {
  const std::string path = mio::unescape_uri(uri);
  std::error_code ec;
  const fs::path abs = fs::absolute(fs::path(base_dir) / path, ec);
  return (ec ? fs::path(base_dir) / path : abs).lexically_normal().string();
}

xf::Affine node_affine(const Json& n) {
  xf::Affine a;
  if (n["matrix"].is_arr() && n["matrix"].size() == 16) {
    const Json& m = n["matrix"];  // 열 우선
    for (int c = 0; c < 3; ++c)
      for (int r = 0; r < 3; ++r) a.l.m[r][c] = m[size_t(c * 4 + r)].is_num() ? m[size_t(c * 4 + r)].as_num() : 0;
    a.t = {m[12].is_num() ? m[12].as_num() : 0, m[13].is_num() ? m[13].as_num() : 0, m[14].is_num() ? m[14].as_num() : 0};
    return a;
  }
  auto vec = [&](const char* k, size_t n_, double d) {
    std::array<double, 4> v{d, d, d, d};
    if (n[k].is_arr() && n[k].size() == n_)
      for (size_t i = 0; i < n_; ++i) v[i] = n[k][i].is_num() ? n[k][i].as_num() : d;
    return v;
  };
  const auto t = vec("translation", 3, 0), s = vec("scale", 3, 1);
  auto q = vec("rotation", 4, 0);
  if (!n["rotation"].is_arr()) q = {0, 0, 0, 1};
  const double x = q[0], y = q[1], z = q[2], w = q[3];
  xf::M3 r;
  r.m[0][0] = 1 - 2 * (y * y + z * z); r.m[0][1] = 2 * (x * y - z * w); r.m[0][2] = 2 * (x * z + y * w);
  r.m[1][0] = 2 * (x * y + z * w); r.m[1][1] = 1 - 2 * (x * x + z * z); r.m[1][2] = 2 * (y * z - x * w);
  r.m[2][0] = 2 * (x * z - y * w); r.m[2][1] = 2 * (y * z + x * w); r.m[2][2] = 1 - 2 * (x * x + y * y);
  for (int i = 0; i < 3; ++i) {
    r.m[i][0] *= s[0];
    r.m[i][1] *= s[1];
    r.m[i][2] *= s[2];
  }
  a.l = r;
  a.t = {t[0], t[1], t[2]};
  return a;
}

bool read_gltf(std::string_view bytes, bool glb, const std::string& base_dir, const std::string& name, ImportResult* out,
               std::string* error) {
  auto fail = [&](const std::string& why) {
    if (error) *error = why;
    return false;
  };
  Gltf g;
  g.base_dir = base_dir;
  std::string_view json_text = bytes, bin;
  if (glb) {
    if (bytes.size() < 20 || bytes.substr(0, 4) != "glTF") return fail("GLB 머리가 없음");
    size_t off = 12;
    json_text = {};
    while (off + 8 <= bytes.size()) {
      uint32_t len = 0, type = 0;
      std::memcpy(&len, bytes.data() + off, 4);
      std::memcpy(&type, bytes.data() + off + 4, 4);
      if (off + 8 + len > bytes.size()) return fail("GLB 조각이 잘림");
      if (type == 0x4E4F534Au) json_text = bytes.substr(off + 8, len);
      else if (type == 0x004E4942u) bin = bytes.substr(off + 8, len);
      off += 8 + ((len + 3) & ~3u);
    }
  }
  if (!Json::valid(json_text)) return fail("glTF JSON이 아님");
  g.doc = Json::parse(json_text);
  if (g.doc["asset"].str("version").rfind("2", 0) != 0) return fail("glTF 2.0만 읽는다");
  for (const auto& ext : g.doc["extensionsRequired"].is_arr() ? g.doc["extensionsRequired"].arr() : Json::Array{})
    if (ext.is_str()) out->report.warnings.push_back("못 읽는 확장: " + ext.as_str());
  if (g.doc["buffers"].is_arr())
    for (size_t i = 0; i < g.doc["buffers"].size(); ++i) {
      const Json& b = g.doc["buffers"][i];
      std::string data;
      if (b.has("uri")) {
        if (!load_uri(b.str("uri"), base_dir, &data)) return fail("buffer를 못 읽음: " + b.str("uri"));
      } else if (glb && i == 0) {
        data = std::string(bin);
      }
      g.buffers.push_back(std::move(data));
    }
  // 그림: 못 찾는 파일
  std::vector<std::string> image_names;
  if (g.doc["images"].is_arr())
    for (const Json& im : g.doc["images"].arr()) {
      const std::string uri = im.str("uri");
      image_names.push_back(uri.empty() ? im.str("name", "(내장 그림)") : (uri.rfind("data:", 0) == 0 ? "(내장 그림)" : uri));
      if (!uri.empty() && uri.rfind("data:", 0) != 0 && !fs::exists(gltf_image_path(uri, base_dir)))
        out->report.missing_textures.push_back(uri);
    }
  // 그림 참조: 밖 파일은 절대 경로, 안에 든 것(data URI·bufferView)은 out->images로 꺼내 "embedded:N"
  std::vector<std::string> image_refs;
  if (g.doc["images"].is_arr())
    for (size_t ii = 0; ii < g.doc["images"].size(); ++ii) {
      const Json& im = g.doc["images"][ii];
      const std::string uri = im.str("uri");
      std::string blob;
      if (!uri.empty() && uri.rfind("data:", 0) != 0) {
        image_refs.push_back(gltf_image_path(uri, base_dir));
        continue;
      }
      if (!uri.empty()) {
        load_uri(uri, base_dir, &blob);
      } else if (im.has("bufferView") && g.doc["bufferViews"].is_arr()) {
        const size_t bvi = size_t(im.num("bufferView", 0));
        if (bvi < g.doc["bufferViews"].size()) {
          const Json& bv = g.doc["bufferViews"][bvi];
          const size_t buf = size_t(bv.num("buffer", 0)), off = size_t(bv.num("byteOffset", 0)), len = size_t(bv.num("byteLength", 0));
          if (buf < g.buffers.size() && off + len <= g.buffers[buf].size()) blob = g.buffers[buf].substr(off, len);
        }
      }
      if (blob.empty()) {
        image_refs.push_back({});
        continue;
      }
      std::string mime = im.str("mimeType");
      if (mime.empty() && uri.rfind("data:", 0) == 0) mime = uri.substr(5, uri.find(';') == std::string::npos ? 0 : uri.find(';') - 5);
      const std::string ext = mime == "image/jpeg" ? ".jpg" : mime == "image/ktx2" ? ".ktx2" : mime == "image/webp" ? ".webp" : ".png";
      ImportedImage img;
      img.name = name + "_" + std::to_string(ii) + ext;
      img.bytes = std::move(blob);
      image_refs.push_back("embedded:" + std::to_string(out->images.size()));
      out->images.push_back(std::move(img));
    }
  // 텍스처 번호 → 그림 참조 (KHR_texture_basisu·EXT_texture_webp도 본다)
  auto texture_ref = [&](const Json& info) -> std::string {
    if (!info.is_obj()) return {};
    const size_t ti = size_t(info.num("index", -1));
    if (!g.doc["textures"].is_arr() || ti >= g.doc["textures"].size()) return {};
    const Json& tex = g.doc["textures"][ti];
    double src = tex.num("source", -1);
    for (const char* ext : {"EXT_texture_webp", "KHR_texture_basisu"})
      if (src < 0 && tex["extensions"][ext].is_obj()) src = tex["extensions"][ext].num("source", -1);
    return src >= 0 && size_t(src) < image_refs.size() ? image_refs[size_t(src)] : std::string();
  };
  // 그림 평균 (채널마다 0..1). 픽셀마다 쓰지 못하는 그림(빛, 둘째 UV를 쓰는 거칠기·금속도)은 평균으로 바꾼다
  auto image_average = [&](const std::string& ref, std::array<float, 4>* avg) {
    image::Image pic;
    std::string why;
    bool ok = false;
    if (ref.rfind("embedded:", 0) == 0) {
      const size_t k = size_t(std::atoi(ref.c_str() + 9));
      if (k < out->images.size()) {
        const std::string& b = out->images[k].bytes;
        ok = image::decode({reinterpret_cast<const uint8_t*>(b.data()), b.size()}, &pic, &why);
      }
    } else if (!ref.empty()) {
      ok = image::load(ref, &pic, &why);
    }
    if (!ok) return false;
    if (pic.hdr()) image::to_rgba8(pic);
    if (!pic.blocks.empty() && !image::decompress_blocks(pic, &why)) return false;
    const size_t n = size_t(pic.width) * pic.height;
    if (!n || pic.rgba8.size() < n * 4) return false;
    const size_t step = std::max<size_t>(1, n / 65536);  // 큰 그림은 건너뛰며 본다
    double sum[4] = {0, 0, 0, 0};
    size_t cnt = 0;
    for (size_t i = 0; i < n; i += step, ++cnt)
      for (size_t c = 0; c < 4; ++c) sum[c] += pic.rgba8[i * 4 + c] / 255.0;
    for (size_t c = 0; c < 4; ++c) (*avg)[c] = float(sum[c] / double(cnt));
    return true;
  };
  auto srgb_to_linear = [](float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); };
  // 재질 (PBR 값은 out->materials, 메시 안 이름·색은 mats)
  std::vector<MeshMaterial> mats;
  if (g.doc["materials"].is_arr())
    for (const Json& mj : g.doc["materials"].arr()) {
      ImportedMaterial im;
      im.name = mj.str("name", "재질 " + std::to_string(out->materials.size()));
      const Json& pbr = mj["pbrMetallicRoughness"];
      if (pbr.is_obj()) {  // glTF 기본값: 금속도 1, 거칠기 1
        im.metallic = float(std::clamp(pbr.num("metallicFactor", 1), 0.0, 1.0));
        im.roughness = float(std::clamp(pbr.num("roughnessFactor", 1), 0.0, 1.0));
      }
      if (pbr["baseColorFactor"].is_arr() && pbr["baseColorFactor"].size() >= 3)
        for (size_t k = 0; k < 3; ++k)
          im.base_color[k] = float(std::clamp(pbr["baseColorFactor"][k].is_num() ? pbr["baseColorFactor"][k].as_num() : 1.0, 0.0, 1.0));
      im.base_map = texture_ref(pbr["baseColorTexture"]);
      if (const Json& tt = pbr["baseColorTexture"]["extensions"]["KHR_texture_transform"]; tt["scale"].is_arr() && tt["scale"].size() == 2)
        im.uv_scale = {float(std::max(1e-3, tt["scale"][0].as_num())), float(std::max(1e-3, tt["scale"][1].as_num()))};
      if (const std::string orm = texture_ref(pbr["metallicRoughnessTexture"]); !orm.empty()) {
        std::array<float, 4> a{};
        const bool seen = image_average(orm, &a);  // G 거칠기, B 금속도
        if (pbr["metallicRoughnessTexture"].num("texCoord", 0) != 0) {
          out->report.warnings.push_back(im.name + ": 둘째 UV를 쓰는 거칠기·금속도 그림은 평균으로 바꿈");
          if (seen) {
            im.roughness *= a[1];
            im.metallic *= a[2];
          }
        } else {
          im.roughness_map = orm;
          // 금속이 아닌 재질: 까만 채널을 읽느니 0으로 둔다 (재질 이름·값을 보는 소리 짐작도 금속으로 보지 않는다)
          if (seen && im.metallic * a[2] < 0.02f) im.metallic = 0;
          else if (im.metallic > 0) im.metallic_map = orm;
        }
      }
      if (const std::string ao = texture_ref(mj["occlusionTexture"]); !ao.empty()) {
        if (mj["occlusionTexture"].num("texCoord", 0) != 0) {
          out->report.warnings.push_back(im.name + ": 둘째 UV를 쓰는 가림(AO) 그림은 뺌");
        } else {
          im.ao_map = ao;
          im.ao_strength = float(std::clamp(mj["occlusionTexture"].num("strength", 1), 0.0, 1.0));
        }
      }
      im.normal_map = texture_ref(mj["normalTexture"]);
      if (!im.normal_map.empty()) im.normal_strength = float(std::clamp(mj["normalTexture"].num("scale", 1), 0.0, 4.0));
      std::array<float, 3> em{0, 0, 0};
      if (mj["emissiveFactor"].is_arr() && mj["emissiveFactor"].size() == 3)
        for (size_t k = 0; k < 3; ++k) em[k] = float(std::max(0.0, mj["emissiveFactor"][k].as_num()));
      if (const std::string et = texture_ref(mj["emissiveTexture"]); !et.empty()) {
        std::array<float, 4> a{};
        if (image_average(et, &a))
          for (size_t k = 0; k < 3; ++k) em[k] *= srgb_to_linear(a[k]);
      }
      const float strength = float(mj["extensions"]["KHR_materials_emissive_strength"].num("emissiveStrength", 1));
      const float peak = std::max({em[0], em[1], em[2]});
      if (peak > 0) {
        for (size_t k = 0; k < 3; ++k) im.emissive[k] = em[k] / peak;
        im.emissive_strength = peak * strength;
      }
      const std::string mode = mj.str("alphaMode", "OPAQUE");
      if (mode == "MASK") im.alpha_cutoff = float(std::clamp(mj.num("alphaCutoff", 0.5), 0.001, 1.0));
      if (mode == "BLEND") {
        im.blend = true;
        const Json& factor = pbr["baseColorFactor"];
        if (factor.is_arr() && factor.size() >= 4 && factor[3].is_num()) im.opacity = float(std::clamp(factor[3].as_num(), 0.0, 1.0));
      }
      const Json& ext = mj["extensions"];
      if (ext["KHR_materials_transmission"].is_obj())
        im.transmission = float(std::clamp(ext["KHR_materials_transmission"].num("transmissionFactor", 0), 0.0, 1.0));
      if (ext["KHR_materials_ior"].is_obj()) im.ior = float(std::clamp(ext["KHR_materials_ior"].num("ior", 1.5), 1.0, 2.5));
      if (ext["KHR_materials_volume"].is_obj()) im.thin = !(ext["KHR_materials_volume"].num("thicknessFactor", 0) > 0);
      MeshMaterial m;
      m.name = im.name;
      m.color = im.base_color;
      if (pbr["baseColorTexture"].is_obj()) {
        const size_t ti = size_t(pbr["baseColorTexture"].num("index", 0));
        const Json& tex = g.doc["textures"].is_arr() && ti < g.doc["textures"].size() ? g.doc["textures"][ti] : Json();
        const size_t src = size_t(tex.num("source", -1));
        if (tex.is_obj() && src < image_names.size()) m.texture = image_names[src];
      }
      mats.push_back(m);
      out->materials.push_back(std::move(im));
    }
  // 메시
  std::vector<int> mesh_map;  // glTF 메시 → out 메시
  if (g.doc["meshes"].is_arr())
    for (size_t mi = 0; mi < g.doc["meshes"].size(); ++mi) {
      const Json& mj = g.doc["meshes"][mi];
      MeshData m;
      bool file_normals = true, any_color = false;
      std::map<int, uint32_t> mat_slot;
      std::vector<int> slot_material;  // 슬롯 → glTF 재질 번호
      for (const Json& pr : mj["primitives"].is_arr() ? mj["primitives"].arr() : Json::Array{}) {
        const int mode = int(pr.num("mode", 4));
        if (mode != 4 && mode != 5 && mode != 6) {
          out->report.warnings.push_back(mj.str("name", "메시") + ": 점·선 프리미티브는 건너뜀");
          continue;
        }
        const Json& at = pr["attributes"];
        if (!at.has("POSITION")) continue;
        std::vector<float> p, n, uv, c, idx;
        size_t np = 0, tmp = 0;
        if (!g.accessor(size_t(at.num("POSITION", 0)), 3, &p, &np)) return fail("glTF: " + g.error);
        if (at.has("NORMAL")) {
          if (!g.accessor(size_t(at.num("NORMAL", 0)), 3, &n, &tmp) || tmp != np) return fail("glTF 법선: " + g.error);
        } else {
          file_normals = false;
        }
        if (at.has("TEXCOORD_0") && (!g.accessor(size_t(at.num("TEXCOORD_0", 0)), 2, &uv, &tmp) || tmp != np))
          return fail("glTF UV: " + g.error);
        if (at.has("COLOR_0")) {
          if (!g.accessor(size_t(at.num("COLOR_0", 0)), 3, &c, &tmp) || tmp != np) return fail("glTF 색: " + g.error);
          any_color = true;
        }
        std::vector<float> jo, we;
        if (at.has("JOINTS_0") && at.has("WEIGHTS_0")) {
          if (!g.accessor(size_t(at.num("JOINTS_0", 0)), 4, &jo, &tmp) || tmp != np) return fail("glTF 뼈 번호: " + g.error);
          if (!g.accessor(size_t(at.num("WEIGHTS_0", 0)), 4, &we, &tmp) || tmp != np) return fail("glTF 뼈 무게: " + g.error);
        }
        const bool skin_prim = !jo.empty() || !m.joints.empty();
        if (skin_prim) {  // 한 메시 안에서 뼈 있는 것과 없는 것이 섞이면 없는 쪽은 무게 0
          m.joints.resize(m.positions.size());
          m.weights.resize(m.positions.size());
        }
        std::vector<uint32_t> tri;
        size_t ni = np;
        if (pr.has("indices")) {
          if (!g.accessor(size_t(pr.num("indices", 0)), 1, &idx, &ni)) return fail("glTF 인덱스: " + g.error);
        } else {
          idx.resize(np);
          for (size_t i = 0; i < np; ++i) idx[i] = float(i);
        }
        auto at_i = [&](size_t i) { return uint32_t(idx[i]); };
        if (mode == 4)
          for (size_t i = 0; i + 2 < ni; i += 3) tri.insert(tri.end(), {at_i(i), at_i(i + 1), at_i(i + 2)});
        else if (mode == 5)
          for (size_t i = 0; i + 2 < ni; ++i)
            i % 2 ? tri.insert(tri.end(), {at_i(i + 1), at_i(i), at_i(i + 2)}) : tri.insert(tri.end(), {at_i(i), at_i(i + 1), at_i(i + 2)});
        else
          for (size_t i = 1; i + 1 < ni; ++i) tri.insert(tri.end(), {at_i(0), at_i(i), at_i(i + 1)});
        const uint32_t base = uint32_t(m.positions.size());
        for (size_t i = 0; i < np; ++i) {
          m.positions.push_back({p[i * 3], p[i * 3 + 1], p[i * 3 + 2]});
          m.normals.push_back(n.empty() ? V3{0, 0, 0} : V3{n[i * 3], n[i * 3 + 1], n[i * 3 + 2]});
          m.uvs.push_back(uv.empty() ? V2{0, 0} : V2{uv[i * 2], uv[i * 2 + 1]});
          m.colors.push_back(c.empty() ? V3{1, 1, 1} : V3{c[i * 3], c[i * 3 + 1], c[i * 3 + 2]});
          if (skin_prim) {
            std::array<uint16_t, 4> jv{0, 0, 0, 0};
            std::array<float, 4> wv{0, 0, 0, 0};
            if (!jo.empty())
              for (size_t k = 0; k < 4; ++k) {
                jv[k] = uint16_t(std::clamp(jo[i * 4 + k], 0.0f, 65535.0f));
                wv[k] = we[i * 4 + k];
              }
            m.joints.push_back(jv);
            m.weights.push_back(wv);
          }
        }
        // 표정(모프): 프리미티브마다 같은 차례로 있다. 움직이는 정점만 남긴다
        if (const Json& ts = pr["targets"]; ts.is_arr())
          for (size_t t = 0; t < ts.size(); ++t) {
            if (m.morphs.size() <= t) {
              const Json& names = mj["extras"]["targetNames"];
              std::string label = names.is_arr() && t < names.size() && names[t].is_str() ? names[t].as_str() : "";
              if (label.empty() || m.morph(label) >= 0) label = "표정 " + std::to_string(t + 1);
              m.morphs.push_back({std::move(label), {}, {}});
            }
            std::vector<float> dp, dn;
            if (ts[t].has("POSITION") && (!g.accessor(size_t(ts[t].num("POSITION", 0)), 3, &dp, &tmp) || tmp != np)) return fail("glTF 표정: " + g.error);
            if (ts[t].has("NORMAL") && (!g.accessor(size_t(ts[t].num("NORMAL", 0)), 3, &dn, &tmp) || tmp != np)) return fail("glTF 표정 법선: " + g.error);
            MeshData::Morph& mo = m.morphs[t];
            for (size_t i = 0; i < np; ++i) {
              std::array<float, 6> q{};
              bool any = false;
              for (size_t k = 0; k < 3; ++k) {
                if (!dp.empty()) q[k] = dp[i * 3 + k];
                if (!dn.empty()) q[k + 3] = dn[i * 3 + k];
                any = any || std::abs(q[k]) > 1e-9f || std::abs(q[k + 3]) > 1e-6f;
              }
              if (!any) continue;
              mo.verts.push_back(base + uint32_t(i));
              mo.delta.push_back(q);
            }
          }
        const int mat = pr.has("material") ? int(pr.num("material", 0)) : -1;
        auto [it, fresh] = mat_slot.emplace(mat, uint32_t(m.materials.size()));
        if (fresh) {
          const bool known = mat >= 0 && size_t(mat) < mats.size();
          m.materials.push_back(known ? mats[size_t(mat)] : MeshMaterial{"기본", {1, 1, 1}, {}});
          slot_material.push_back(known ? mat : -1);
        }
        MeshData::Sub s{uint32_t(m.indices.size()), 0, it->second};
        for (uint32_t v : tri)
          if (v < np) m.indices.push_back(base + v);
        s.count = uint32_t(m.indices.size()) - s.first;
        s.count -= s.count % 3;
        m.indices.resize(s.first + s.count);
        if (s.count) m.subs.push_back(s);
      }
      if (!any_color) m.colors.clear();
      if (m.indices.empty()) {
        mesh_map.push_back(-1);
        continue;
      }
      MeshAsset a;
      a.name = mj.str("name", name + " " + std::to_string(mi));
      a.data = std::move(m);
      if (!file_normals) a.data.compute_normals();
      if (looks_flipped(a.data, file_normals)) out->report.flipped.push_back(a.name);
      mesh_map.push_back(int(out->meshes.size()));
      out->meshes.push_back(std::move(a));
      out->mesh_materials.push_back(std::move(slot_material));
    }
  // 노드: 장면의 뿌리부터 (부모 먼저)
  const Json& nodes = g.doc["nodes"];
  std::vector<size_t> roots;
  if (g.doc["scenes"].is_arr() && g.doc["scenes"].size() > 0) {
    const size_t si = size_t(g.doc.num("scene", 0));
    const Json& sc = g.doc["scenes"][std::min(si, g.doc["scenes"].size() - 1)];
    if (sc["nodes"].is_arr())
      for (const Json& r : sc["nodes"].arr()) roots.push_back(size_t(r.as_num()));
  } else if (nodes.is_arr()) {
    std::set<size_t> children;
    for (const Json& n : nodes.arr())
      if (n["children"].is_arr())
        for (const Json& c : n["children"].arr()) children.insert(size_t(c.as_num()));
    for (size_t i = 0; i < nodes.size(); ++i)
      if (!children.count(i)) roots.push_back(i);
  }
  std::vector<int> node_map(nodes.is_arr() ? nodes.size() : 0, -1);  // glTF 노드 → out 노드
  std::vector<std::pair<size_t, int>> stack;
  for (auto it = roots.rbegin(); it != roots.rend(); ++it) stack.push_back({*it, -1});
  size_t guard = 0;
  while (!stack.empty() && guard++ < 1000000) {
    auto [ni, parent] = stack.back();
    stack.pop_back();
    if (!nodes.is_arr() || ni >= nodes.size() || node_map[ni] >= 0) continue;
    const Json& nj = nodes[ni];
    ImportedNode n;
    n.name = nj.str("name", "노드 " + std::to_string(ni));
    n.parent = parent;
    n.local = node_affine(nj);
    if (nj.has("mesh")) {
      const size_t m = size_t(nj.num("mesh", 0));
      if (m < mesh_map.size()) n.mesh = mesh_map[m];
      if (n.mesh >= 0) {
        n.morph.assign(out->meshes[size_t(n.mesh)].data.morphs.size(), 0.0f);
        const Json& w = nj["weights"].is_arr() ? nj["weights"] : g.doc["meshes"][m]["weights"];
        for (size_t i = 0; w.is_arr() && i < n.morph.size() && i < w.size(); ++i)
          if (w[i].is_num()) n.morph[i] = float(w[i].as_num());
      }
    }
    if (nj.has("skin") && n.mesh >= 0) n.skin = int(nj.num("skin", 0));  // glTF 번호, 아래에서 바꾼다
    const int me = int(out->nodes.size());
    node_map[ni] = me;
    out->nodes.push_back(n);
    if (nj["children"].is_arr())
      for (auto c = nj["children"].arr().rbegin(); c != nj["children"].arr().rend(); ++c)
        if (c->is_num()) stack.push_back({size_t(c->as_num()), me});
  }
  // 뼈대: 뼈가 모두 가져온 노드 안에 있어야 쓴다
  std::vector<int> skin_map;
  if (g.doc["skins"].is_arr())
    for (size_t si = 0; si < g.doc["skins"].size(); ++si) {
      const Json& sj = g.doc["skins"][si];
      ImportedSkin sk;
      bool all = sj["joints"].is_arr() && sj["joints"].size() > 0;
      for (const Json& j : sj["joints"].is_arr() ? sj["joints"].arr() : Json::Array{}) {
        const size_t gi = size_t(j.as_num());
        if (gi >= node_map.size() || node_map[gi] < 0) {
          all = false;
          break;
        }
        sk.joints.push_back(node_map[gi]);
      }
      std::vector<float> ibm;
      size_t cnt = 0;
      if (all && sj.has("inverseBindMatrices") &&
          (!g.accessor(size_t(sj.num("inverseBindMatrices", 0)), 16, &ibm, &cnt) || cnt < sk.joints.size()))
        return fail("glTF 역바인드 행렬: " + g.error);
      for (size_t j = 0; all && j < sk.joints.size(); ++j) {
        std::array<double, 12> m{1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
        if (!ibm.empty()) {
          const float* c = ibm.data() + j * 16;  // 열 우선
          for (int r = 0; r < 3; ++r)
            for (int k = 0; k < 3; ++k) m[size_t(r * 3 + k)] = double(c[k * 4 + r]);
          m[9] = c[12];
          m[10] = c[13];
          m[11] = c[14];
        }
        sk.inverse_bind.push_back(m);
      }
      if (!all) {
        out->report.warnings.push_back(sj.str("name", "뼈대") + ": 장면 밖 뼈가 있어 뼈대를 건너뜀");
        skin_map.push_back(-1);
        continue;
      }
      skin_map.push_back(int(out->skins.size()));
      out->skins.push_back(std::move(sk));
    }
  for (ImportedNode& n : out->nodes)
    if (n.skin >= 0) {
      n.skin = size_t(n.skin) < skin_map.size() ? skin_map[size_t(n.skin)] : -1;
      if (n.skin >= 0 && n.mesh >= 0 && !out->meshes[size_t(n.mesh)].data.skinned()) n.skin = -1;
    }
  // 동작: 위치·회전·크기 채널과 표정(무게) 채널
  if (g.doc["animations"].is_arr())
    for (size_t ai = 0; ai < g.doc["animations"].size(); ++ai) {
      const Json& aj = g.doc["animations"][ai];
      ImportedClip clip;
      clip.name = aj.str("name", "동작 " + std::to_string(ai + 1));
      const Json& samplers = aj["samplers"];
      bool approx = false;
      for (const Json& ch : aj["channels"].is_arr() ? aj["channels"].arr() : Json::Array{}) {
        const Json& tg = ch["target"];
        const std::string path = tg.str("path");
        const size_t gn = size_t(tg.num("node", -1));
        const size_t sm = size_t(ch.num("sampler", -1));
        if (gn >= node_map.size() || node_map[gn] < 0 || !samplers.is_arr() || sm >= samplers.size()) continue;
        ImportedChannel c;
        c.node = node_map[gn];
        if (path == "weights") {  // 무게 여럿이 한 줄이다: 표정마다 한 채널로 나눈다
          const ImportedNode& in = out->nodes[size_t(c.node)];
          const size_t count = in.morph.size();
          if (!count) continue;
          const Json& sp = samplers[sm];
          const std::string interp = sp.str("interpolation", "LINEAR");
          std::vector<float> at, val;
          size_t nin = 0, nval = 0;
          if (!g.accessor(size_t(sp.num("input", 0)), 1, &at, &nin) || !g.accessor(size_t(sp.num("output", 0)), 1, &val, &nval)) return fail("glTF 표정 동작: " + g.error);
          const size_t per = interp == "CUBICSPLINE" ? 3 : 1;
          if (nval < nin * per * count) continue;
          if (interp != "LINEAR") approx = true;
          for (size_t t = 0; t < count; ++t) {
            ImportedChannel f;
            f.node = c.node;
            f.prop = "morph";
            f.morph = out->meshes[size_t(in.mesh)].data.morphs[t].name;
            bool moves = false;
            for (size_t i = 0; i < nin; ++i) {
              const double v = val[(i * per + (per == 3 ? 1 : 0)) * count + t];
              moves = moves || std::abs(v - double(in.morph[t])) > 1e-6;
              if (interp == "STEP" && i > 0) {
                f.times.push_back(std::max(double(at[i]) - 1e-3, f.times.back()));
                f.values.push_back(f.values.back());
              }
              f.times.push_back(at[i]);
              f.values.push_back({v, 0, 0, 0});
              clip.length = std::max(clip.length, double(at[i]));
            }
            if (moves) clip.channels.push_back(std::move(f));
          }
          continue;
        }
        c.prop = path == "translation" ? "position" : path == "rotation" ? "rotation" : path == "scale" ? "scale" : "";
        if (c.prop.empty()) continue;
        const Json& sp = samplers[sm];
        const std::string interp = sp.str("interpolation", "LINEAR");
        std::vector<float> in, val;
        size_t nin = 0, nval = 0;
        const int comps = c.prop == "rotation" ? 4 : 3;
        if (!g.accessor(size_t(sp.num("input", 0)), 1, &in, &nin) || !g.accessor(size_t(sp.num("output", 0)), comps, &val, &nval))
          return fail("glTF 동작: " + g.error);
        const size_t per = interp == "CUBICSPLINE" ? 3 : 1;  // 3개씩: 들어오는 기울기, 값, 나가는 기울기
        if (nval < nin * per) continue;
        if (interp != "LINEAR") approx = true;
        for (size_t i = 0; i < nin; ++i) {
          const size_t vi = i * per + (per == 3 ? 1 : 0);
          std::array<double, 4> v{0, 0, 0, 1};
          for (int k = 0; k < comps; ++k) v[size_t(k)] = val[vi * size_t(comps) + size_t(k)];
          if (interp == "STEP" && i > 0) {  // 계단: 바로 앞 값을 바뀌기 직전까지 유지
            c.times.push_back(std::max(double(in[i]) - 1e-3, c.times.back()));
            c.values.push_back(c.values.back());
          }
          c.times.push_back(in[i]);
          c.values.push_back(v);
          clip.length = std::max(clip.length, double(in[i]));
        }
        if (!c.times.empty()) clip.channels.push_back(std::move(c));
      }
      if (approx) out->report.warnings.push_back(clip.name + ": STEP·CUBICSPLINE 보간을 직선 키로 가깝게 바꿈");
      if (!clip.channels.empty()) {
        if (clip.length <= 0) clip.length = 1;
        out->clips.push_back(std::move(clip));
      }
    }
  if (out->nodes.empty())  // 노드가 없으면 메시마다 하나
    for (size_t i = 0; i < out->meshes.size(); ++i) out->nodes.push_back({out->meshes[i].name, -1, {}, int(i)});
  return true;
}

}  // namespace

std::string model_format(std::string_view path) {
  std::string ext = lower(fs::path(std::string(path)).extension().string());
  if (!ext.empty() && ext[0] == '.') ext.erase(0, 1);
  for (const std::string& f : import_formats())
    if (f == ext) return ext;
  return {};
}

const std::vector<std::string>& import_formats() {
  static const std::vector<std::string> k = {"gltf", "glb", "fbx", "obj", "usd", "usda", "usdz", "stl", "ply", "dae", "3ds"};
  return k;
}

const std::vector<std::string>& export_formats() {
  static const std::vector<std::string> k = {"gltf", "glb", "fbx", "obj", "usd", "usda", "usdz", "stl", "ply", "dae", "3ds"};
  return k;
}

bool import_model(const std::string& path, const ImportOptions& options, ImportResult* out, std::string* error) {
  const std::string format = model_format(path);
  if (format.empty()) {
    if (error) *error = "모르는 형식: " + path + " (glTF, GLB, FBX, OBJ, USD/USDA/USDZ, STL, PLY, DAE, 3DS)";
    return false;
  }
  std::string bytes;
  if (!read_file(path, &bytes)) {
    if (error) *error = "파일을 열 수 없음: " + path;
    return false;
  }
  const fs::path p(path);
  return import_model_bytes(bytes, format, p.parent_path().string(), p.stem().string(), options, out, error);
}

bool import_model_bytes(std::string_view bytes, std::string_view format_in, const std::string& base_dir,
                        const std::string& name, const ImportOptions& options, ImportResult* out, std::string* error) {
  *out = {};
  const std::string format(format_in);
  out->report.format = format;
  std::string unit = "m", up = "y";
  mio::FileHints hints;
  bool ok = false;
  bool has_hierarchy = false;
  if (format == "gltf" || format == "glb") {
    ok = read_gltf(bytes, format == "glb", base_dir, name, out, error);
  } else if (format == "obj") {
    ok = read_obj(bytes, base_dir, name, out);
  } else if (format == "stl") {
    ok = read_stl(bytes, name, out, error);
    up = "z";  // STL은 보통 CAD에서 와서 Z가 위
  } else if (format == "ply") {
    std::string hint;
    ok = read_ply(bytes, name, out, error, &hint);
    if (!hint.empty()) up = hint;
  } else if (format == "fbx") {
    ok = mio::read_fbx(bytes, base_dir, name, out, &hints, error);
    has_hierarchy = true;
  } else if (format == "dae") {
    ok = mio::read_dae(bytes, base_dir, name, out, &hints, error);
    has_hierarchy = true;
  } else if (format == "usd" || format == "usda" || format == "usdz") {
    ok = mio::read_usd(bytes, format == "usdz", base_dir, name, out, &hints, error);
    has_hierarchy = true;
  } else if (format == "3ds") {
    ok = mio::read_3ds(bytes, base_dir, name, out, &hints, error);
    up = "z";  // 3DS는 Z가 위
  } else {
    if (error) *error = "모르는 형식: " + format;
    return false;
  }
  if (!ok) return false;
  if (out->meshes.empty()) {
    if (error) *error = "가져올 메시가 없음";
    return false;
  }
  // STL은 단위가 없다: 크기가 50을 넘으면 mm로 본다 (3D 프린트 파일)
  if (format == "stl") {
    double ext = 0;
    for (auto& m : out->meshes) {
      const xf::Box b = m.data.bounds();
      ext = std::max({ext, b.size().x, b.size().y, b.size().z});
    }
    if (ext > 50) unit = "mm";
  }
  double mpu = unit_meters(unit);
  if (hints.meters_per_unit > 0) {
    mpu = hints.meters_per_unit;
    unit = unit_name(mpu);
  }
  if (!hints.up.empty()) up = hints.up;
  if (options.unit != "auto") {
    unit = options.unit;
    mpu = unit_meters(unit);
  }
  if (options.up != "auto") up = options.up;
  out->report.unit = unit;
  out->report.up = up;
  out->report.meters_per_unit = mpu;
  const xf::Affine conv = convert_matrix(up, mpu * options.scale);
  const bool identity = up == "y" && std::abs(mpu * options.scale - 1.0) < 1e-12;
  if (format == "gltf" || format == "glb") has_hierarchy = true;
  if (!identity) {
    if (has_hierarchy) {  // 뿌리 노드에 곱한다 (메시는 그대로 두어 여러 노드가 같이 쓸 수 있다)
      for (auto& n : out->nodes)
        if (n.parent < 0) n.local = conv * n.local;
    } else {
      for (auto& m : out->meshes) m.data.transform(conv);
    }
  }
  // 재질 슬롯 표: glTF가 아니면 바탕색 그림이 있거나 비치는 재질만 재질 에셋 후보로 (같은 이름·그림은 하나)
  if (out->mesh_materials.size() != out->meshes.size()) {
    out->mesh_materials.assign(out->meshes.size(), {});
    std::map<std::pair<std::string, std::string>, int> seen;
    for (size_t i = 0; i < out->meshes.size(); ++i)
      for (const MeshMaterial& mm : out->meshes[i].data.materials) {
        int k = -1;
        if (!mm.texture.empty() || mm.blend) {
          const std::string path = mm.texture.empty() ? std::string{} : gltf_image_path(mm.texture, base_dir);
          auto [it, fresh] = seen.emplace(std::make_pair(mm.name, path), int(out->materials.size()));
          if (fresh) {
            ImportedMaterial im;
            im.name = mm.name;
            im.base_color = mm.color;
            im.base_map = path;
            im.blend = mm.blend;
            im.opacity = mm.opacity;
            im.alpha_cutoff = mm.alpha_cutoff;
            out->materials.push_back(std::move(im));
          }
          k = it->second;
        }
        out->mesh_materials[i].push_back(k);
      }
  }
  for (size_t i = 0; i < out->meshes.size(); ++i) {
    MeshAsset& m = out->meshes[i];
    if (options.recompute_normals) m.data.compute_normals();
    m.data.normalize_subs();
    out->mesh_materials[i].resize(std::max<size_t>(m.data.materials.size(), 1), -1);
    const size_t t = m.data.triangles();
    out->report.triangles += t;
    if (t > options.heavy_triangles) out->report.heavy.push_back({m.name, t});
  }
  std::sort(out->report.missing_textures.begin(), out->report.missing_textures.end());
  out->report.missing_textures.erase(std::unique(out->report.missing_textures.begin(), out->report.missing_textures.end()),
                                     out->report.missing_textures.end());
  return true;
}

// ---------------------------------------------------------------- 내보내기

namespace {

using Flat = mio::FlatMesh;

std::vector<Flat> flatten(const std::vector<ExportItem>& items, const ExportOptions& o) {
  // 엔진(Y 위) → Z 위: (x, y, z) → (x, -z, y)
  xf::Affine conv;
  if (o.up == "z") {
    conv.l.m[0][0] = 1; conv.l.m[0][1] = 0; conv.l.m[0][2] = 0;
    conv.l.m[1][0] = 0; conv.l.m[1][1] = 0; conv.l.m[1][2] = -1;
    conv.l.m[2][0] = 0; conv.l.m[2][1] = 1; conv.l.m[2][2] = 0;
  }
  for (auto& row : conv.l.m)
    for (double& v : row) v *= o.scale;
  std::vector<Flat> out;
  for (const ExportItem& it : items) {
    Flat f{it.name, it.mesh};
    f.mesh.normalize_subs();
    if (f.mesh.normals.size() != f.mesh.positions.size()) f.mesh.compute_normals();
    f.mesh.transform(conv * it.world);
    out.push_back(std::move(f));
  }
  return out;
}

template <class T>
void append_raw(std::string& out, const T& v) {
  out.append(reinterpret_cast<const char*>(&v), sizeof(T));
}

bool write_obj(const fs::path& path, const std::vector<Flat>& items, ExportStats* st, std::string* error) {
  std::ostringstream obj, mtl;
  const fs::path mtl_path = fs::path(path).replace_extension(".mtl");
  obj << "# Prism Engine\nmtllib " << mtl_path.filename().string() << "\n";
  std::set<std::string> written;
  size_t base = 1;
  char buf[160];
  for (const Flat& f : items) {
    obj << "o " << safe_name(f.name) << "\n";
    for (const auto& p : f.mesh.positions) {
      std::snprintf(buf, sizeof buf, "v %.7g %.7g %.7g\n", double(p[0]), double(p[1]), double(p[2]));
      obj << buf;
    }
    for (const auto& n : f.mesh.normals) {
      std::snprintf(buf, sizeof buf, "vn %.6g %.6g %.6g\n", double(n[0]), double(n[1]), double(n[2]));
      obj << buf;
    }
    const bool uv = f.mesh.uvs.size() == f.mesh.positions.size();
    if (uv)
      for (const auto& t : f.mesh.uvs) {
        std::snprintf(buf, sizeof buf, "vt %.6g %.6g\n", double(t[0]), double(t[1]));
        obj << buf;
      }
    for (const auto& s : f.mesh.subs) {
      const MeshMaterial& m = f.mesh.materials[s.material];
      const std::string mn = safe_name(m.name) + "_" + std::to_string(int(m.color[0] * 255)) + "_" +
                             std::to_string(int(m.color[1] * 255)) + "_" + std::to_string(int(m.color[2] * 255));
      if (written.insert(mn).second) {
        std::snprintf(buf, sizeof buf, "newmtl %s\nKd %.4f %.4f %.4f\n", mn.c_str(), double(m.color[0]), double(m.color[1]),
                      double(m.color[2]));
        mtl << buf;
        if (!m.texture.empty()) mtl << "map_Kd " << m.texture << "\n";
        mtl << "\n";
      }
      obj << "usemtl " << mn << "\n";
      for (uint32_t i = 0; i + 2 < s.count; i += 3) {
        obj << "f";
        for (int k = 0; k < 3; ++k) {
          const size_t v = f.mesh.indices[s.first + i + uint32_t(k)] + base;
          obj << ' ' << v << '/' << (uv ? std::to_string(v) : std::string()) << '/' << v;
        }
        obj << "\n";
      }
    }
    base += f.mesh.positions.size();
    st->triangles += f.mesh.triangles();
  }
  if (!write_file(path, obj.str(), error) || !write_file(mtl_path, mtl.str(), error)) return false;
  st->files = {path.string(), mtl_path.string()};
  return true;
}

bool write_stl(const fs::path& path, const std::vector<Flat>& items, ExportStats* st, std::string* error) {
  std::string out(80, '\0');
  std::memcpy(out.data(), "Prism Engine STL", 16);
  uint32_t count = 0;
  for (const Flat& f : items) count += uint32_t(f.mesh.triangles());
  append_raw(out, count);
  for (const Flat& f : items)
    for (size_t i = 0; i + 2 < f.mesh.indices.size(); i += 3) {
      const V3 a = f.mesh.positions[f.mesh.indices[i]], b = f.mesh.positions[f.mesh.indices[i + 1]],
               c = f.mesh.positions[f.mesh.indices[i + 2]];
      const DVec3 n = xf::normalize(xf::cross(d3(b) - d3(a), d3(c) - d3(a)));
      const float nf[3] = {float(n.x), float(n.y), float(n.z)};
      out.append(reinterpret_cast<const char*>(nf), 12);
      for (const V3& v : {a, b, c}) out.append(reinterpret_cast<const char*>(v.data()), 12);
      out.append(2, '\0');
    }
  st->triangles = count;
  st->files = {path.string()};
  return write_file(path, out, error);
}

bool write_ply(const fs::path& path, const std::vector<Flat>& items, ExportStats* st, std::string* error) {
  size_t nv = 0, nf = 0;
  for (const Flat& f : items) {
    nv += f.mesh.positions.size();
    nf += f.mesh.triangles();
  }
  std::string out = "ply\nformat binary_little_endian 1.0\ncomment Prism Engine (Y up, meters)\nelement vertex " +
                    std::to_string(nv) +
                    "\nproperty float x\nproperty float y\nproperty float z\nproperty float nx\nproperty float ny\nproperty float nz\n"
                    "property uchar red\nproperty uchar green\nproperty uchar blue\nelement face " +
                    std::to_string(nf) + "\nproperty list uchar uint vertex_indices\nend_header\n";
  auto srgb = [](float l) {
    const float s = l <= 0.0031308f ? l * 12.92f : 1.055f * std::pow(l, 1.0f / 2.4f) - 0.055f;
    return uint8_t(std::clamp(s, 0.0f, 1.0f) * 255.0f + 0.5f);
  };
  for (const Flat& f : items) {
    std::vector<V3> vcol(f.mesh.positions.size(), V3{0.8f, 0.8f, 0.8f});
    for (const auto& s : f.mesh.subs)
      for (uint32_t i = 0; i < s.count; ++i) vcol[f.mesh.indices[s.first + i]] = f.mesh.materials[s.material].color;
    for (size_t v = 0; v < f.mesh.positions.size(); ++v) {
      out.append(reinterpret_cast<const char*>(f.mesh.positions[v].data()), 12);
      out.append(reinterpret_cast<const char*>(f.mesh.normals[v].data()), 12);
      V3 c = vcol[v];
      if (v < f.mesh.colors.size()) c = {c[0] * f.mesh.colors[v][0], c[1] * f.mesh.colors[v][1], c[2] * f.mesh.colors[v][2]};
      const uint8_t rgb[3] = {srgb(c[0]), srgb(c[1]), srgb(c[2])};
      out.append(reinterpret_cast<const char*>(rgb), 3);
    }
  }
  uint32_t base = 0;
  for (const Flat& f : items) {
    for (size_t i = 0; i + 2 < f.mesh.indices.size(); i += 3) {
      out.push_back(3);
      for (int k = 0; k < 3; ++k) append_raw(out, uint32_t(f.mesh.indices[i + size_t(k)] + base));
    }
    base += uint32_t(f.mesh.positions.size());
  }
  st->triangles = nf;
  st->files = {path.string()};
  return write_file(path, out, error);
}

bool write_gltf(const fs::path& path, const std::vector<Flat>& items, bool glb, ExportStats* st, std::string* error) {
  std::string bin;
  Json accessors = Json::array(), views = Json::array(), meshes = Json::array(), nodes = Json::array(),
       scene_nodes = Json::array();
  mio::GltfMaterials mats;
  auto view = [&](const void* data, size_t bytes, int target) {
    while (bin.size() % 4) bin.push_back('\0');
    Json v = Json::object();
    v.set("buffer", 0);
    v.set("byteOffset", double(bin.size()));
    v.set("byteLength", double(bytes));
    if (target) v.set("target", target);
    bin.append(static_cast<const char*>(data), bytes);
    views.push(v);
    return views.size() - 1;
  };
  auto accessor = [&](size_t v, int ctype, size_t count, const char* type) {
    Json a = Json::object();
    a.set("bufferView", double(v));
    a.set("componentType", ctype);
    a.set("count", double(count));
    a.set("type", type);
    accessors.push(a);
    return accessors.size() - 1;
  };
  for (const Flat& f : items) {
    if (f.mesh.empty()) continue;
    Json prims = Json::array();
    const size_t vp = view(f.mesh.positions.data(), f.mesh.positions.size() * 12, 34962);
    const size_t ap = accessor(vp, 5126, f.mesh.positions.size(), "VEC3");
    const xf::Box b = f.mesh.bounds();
    Json mn = Json::array(), mx = Json::array();
    for (double x : {b.lo.x, b.lo.y, b.lo.z}) mn.push(x);
    for (double x : {b.hi.x, b.hi.y, b.hi.z}) mx.push(x);
    accessors.arr().back().set("min", mn);
    accessors.arr().back().set("max", mx);
    const size_t an = accessor(view(f.mesh.normals.data(), f.mesh.normals.size() * 12, 34962), 5126, f.mesh.normals.size(), "VEC3");
    long auv = -1, acol = -1;
    if (f.mesh.uvs.size() == f.mesh.positions.size())
      auv = long(accessor(view(f.mesh.uvs.data(), f.mesh.uvs.size() * 8, 34962), 5126, f.mesh.uvs.size(), "VEC2"));
    if (f.mesh.colors.size() == f.mesh.positions.size())
      acol = long(accessor(view(f.mesh.colors.data(), f.mesh.colors.size() * 12, 34962), 5126, f.mesh.colors.size(), "VEC3"));
    for (const auto& s : f.mesh.subs) {
      if (!s.count) continue;
      const size_t mat = mats.add(f.mesh.materials[s.material], [&](const void* data, size_t bytes) { return view(data, bytes, 0); });
      const size_t ai = accessor(view(f.mesh.indices.data() + s.first, size_t(s.count) * 4, 34963), 5125, s.count, "SCALAR");
      Json pr = Json::object(), at = Json::object();
      at.set("POSITION", double(ap));
      at.set("NORMAL", double(an));
      if (auv >= 0) at.set("TEXCOORD_0", double(auv));
      if (acol >= 0) at.set("COLOR_0", double(acol));
      pr.set("attributes", at);
      pr.set("indices", double(ai));
      pr.set("material", double(mat));
      prims.push(pr);
    }
    Json mj = Json::object();
    mj.set("name", f.name);
    mj.set("primitives", prims);
    meshes.push(mj);
    Json nj = Json::object();
    nj.set("name", f.name);
    nj.set("mesh", double(meshes.size() - 1));
    scene_nodes.push(double(nodes.size()));
    nodes.push(nj);
    st->triangles += f.mesh.triangles();
  }
  while (bin.size() % 4) bin.push_back('\0');
  Json doc = Json::object(), asset = Json::object(), buffer = Json::object(), scene = Json::object(), scenes = Json::array();
  asset.set("version", "2.0");
  asset.set("generator", "Prism Engine");
  doc.set("asset", asset);
  scene.set("nodes", scene_nodes);
  scenes.push(scene);
  doc.set("scene", 0);
  doc.set("scenes", scenes);
  doc.set("nodes", nodes);
  doc.set("meshes", meshes);
  mats.write(doc);
  doc.set("accessors", accessors);
  doc.set("bufferViews", views);
  buffer.set("byteLength", double(bin.size()));
  if (!glb) buffer.set("uri", "data:application/octet-stream;base64," + base64_encode(bin));
  Json buffers = Json::array();
  buffers.push(buffer);
  doc.set("buffers", buffers);
  std::string text = doc.stringify();
  st->files = {path.string()};
  if (!glb) return write_file(path, text, error);
  while (text.size() % 4) text.push_back(' ');
  std::string out = "glTF";
  append_raw(out, uint32_t(2));
  append_raw(out, uint32_t(12 + 8 + text.size() + 8 + bin.size()));
  append_raw(out, uint32_t(text.size()));
  append_raw(out, uint32_t(0x4E4F534Au));
  out += text;
  append_raw(out, uint32_t(bin.size()));
  append_raw(out, uint32_t(0x004E4942u));
  out += bin;
  return write_file(path, out, error);
}

}  // namespace

void apply_slot_materials(const Json& mesh_component, MeshData* mesh) {
  for (size_t i = 0; i < mesh->materials.size(); ++i) {
    const std::string id = slot_material(mesh_component, uint32_t(i));
    const Material* m = id.empty() ? nullptr : material_store().resolve(id);
    if (!m) continue;
    MeshMaterial& out = mesh->materials[i];
    out.name = m->name;
    out.color = m->base_color;
    out.texture = material_store().resolve_map(*m, m->base_map);
    out.blend = m->blended();
    out.opacity = m->opacity;
    out.alpha_cutoff = m->cutout() ? m->alpha_cutoff : 0.0f;
    out.uv_scale = m->uv_scale;
  }
}

bool export_model(const std::string& path, const std::vector<ExportItem>& items, const ExportOptions& options,
                  ExportStats* stats, std::string* error) {
  ExportStats local;
  ExportStats* st = stats ? stats : &local;
  *st = {};
  std::string format = lower(fs::path(path).extension().string());
  if (!format.empty()) format.erase(0, 1);
  if (std::find(export_formats().begin(), export_formats().end(), format) == export_formats().end()) {
    if (error) *error = "모르는 내보내기 형식: " + path + " (.gltf .glb .fbx .obj .usd .usda .usdz .stl .ply .dae .3ds)";
    return false;
  }
  if (items.empty()) {
    if (error) *error = "내보낼 메시가 없음";
    return false;
  }
  if (format == "3ds") {
    // 3DS는 Z가 위인 형식이라 축은 언제나 Z로 쓴다
    ExportOptions z = options;
    z.up = "z";
    return mio::write_3ds(path, flatten(items, z), st, error);
  }
  const std::vector<Flat> flat = flatten(items, options);
  st->meshes = flat.size();
  if (format == "obj") return write_obj(path, flat, st, error);
  if (format == "stl") return write_stl(path, flat, st, error);
  if (format == "ply") return write_ply(path, flat, st, error);
  if (format == "fbx") return mio::write_fbx(path, flat, options, st, error);
  if (format == "dae") return mio::write_dae(path, flat, options, st, error);
  if (format == "usd" || format == "usda" || format == "usdz") return mio::write_usd(path, flat, format == "usdz", options, st, error);
  return write_gltf(path, flat, format == "glb", st, error);
}

}  // namespace prism::editor
