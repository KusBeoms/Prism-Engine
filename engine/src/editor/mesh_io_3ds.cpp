// 3D Studio(.3ds) 읽고 쓰기. 물체(이름·정점·면·UV·재질 묶음)와 재질(이름·바탕색·바탕 그림).
// 3DS의 정점은 이미 월드 좌표라 노드 변형은 단위 행렬이다. 키프레임·빛·카메라는 읽지 않는다.
// 쓸 때 물체 하나가 정점·면 65535개를 넘으면 여러 물체로 나눈다.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

#include "mesh_io_internal.hpp"

namespace prism::editor::mio {

namespace fs = std::filesystem;

namespace {

enum : uint16_t {
  kMain = 0x4D4D,
  kVersion = 0x0002,
  kEditor = 0x3D3D,
  kMeshVersion = 0x3D3E,
  kMasterScale = 0x0100,
  kObject = 0x4000,
  kTriMesh = 0x4100,
  kVertices = 0x4110,
  kFaces = 0x4120,
  kFaceMaterial = 0x4130,
  kSmooth = 0x4150,
  kUv = 0x4140,
  kLocalMatrix = 0x4160,
  kMaterial = 0xAFFF,
  kMatName = 0xA000,
  kMatDiffuse = 0xA020,
  kMatTransparency = 0xA050,
  kPercentI = 0x0030,
  kPercentF = 0x0031,
  kTexMap = 0xA200,
  kMapFile = 0xA300,
  kColorF = 0x0010,
  kColor24 = 0x0011,
  kLinColor24 = 0x0012,
  kLinColorF = 0x0013,
  kKeyframer = 0xB000,
  kLight = 0x4600,
  kCamera = 0x4700,
};

struct Reader {
  std::string_view b;
  template <class T>
  bool get(size_t off, T* v) const {
    if (off + sizeof(T) > b.size()) return false;
    std::memcpy(v, b.data() + off, sizeof(T));
    return true;
  }
  std::string cstr(size_t& off, size_t end) const {
    std::string s;
    while (off < end && b[off] != '\0') s += b[off++];
    ++off;
    return s;
  }
  // 덩어리들을 돈다: f(id, 자료 시작, 끝)
  template <class F>
  void chunks(size_t off, size_t end, F&& f) const {
    while (off + 6 <= end) {
      uint16_t id = 0;
      uint32_t len = 0;
      get(off, &id);
      get(off + 2, &len);
      if (len < 6 || off + len > end) break;
      f(id, off + 6, off + len);
      off += len;
    }
  }
};

struct Obj3ds {
  std::string name;
  std::vector<V3> verts;
  std::vector<V2> uvs;
  std::vector<std::array<uint16_t, 3>> faces;
  std::vector<std::pair<std::string, std::vector<uint16_t>>> groups;  // 재질 이름, 면 번호들
};

void read_color(const Reader& r, size_t off, size_t end, V3* out) {
  bool lin = false;
  r.chunks(off, end, [&](uint16_t id, size_t a, size_t) {
    if (lin) return;
    if (id == kLinColorF || id == kColorF) {
      float c[3];
      for (int k = 0; k < 3; ++k) r.get(a + size_t(k) * 4, &c[k]);
      *out = {c[0], c[1], c[2]};
      lin = id == kLinColorF;
    } else if (id == kLinColor24 || id == kColor24) {
      uint8_t c[3] = {204, 204, 204};
      for (int k = 0; k < 3; ++k) r.get(a + size_t(k), &c[k]);
      // 24비트 색은 sRGB로 본다
      auto lin_of = [](uint8_t v) {
        const float s = float(v) / 255.0f;
        return s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f);
      };
      *out = {lin_of(c[0]), lin_of(c[1]), lin_of(c[2])};
      lin = id == kLinColor24;
    }
  });
}

}  // namespace

bool read_3ds(std::string_view bytes, const std::string& base_dir, const std::string& name, ImportResult* out,
              FileHints* hints, std::string* error) {
  auto fail = [&](const std::string& why) {
    if (error) *error = why;
    return false;
  };
  Reader r{bytes};
  uint16_t id = 0;
  uint32_t len = 0;
  if (!r.get(0, &id) || !r.get(2, &len) || id != kMain) return fail("3DS 파일이 아님");
  const size_t end = std::min<size_t>(len, bytes.size());
  std::map<std::string, MeshMaterial> mats;
  std::vector<Obj3ds> objs;
  bool keyframes = false, lights = false;
  double master = 1.0;
  r.chunks(6, end, [&](uint16_t cid, size_t a, size_t e) {
    if (cid == kKeyframer) keyframes = true;
    if (cid != kEditor) return;
    r.chunks(a, e, [&](uint16_t eid, size_t ea, size_t ee) {
      if (eid == kMasterScale) {
        float s = 1;
        if (r.get(ea, &s) && s > 0) master = s;
      } else if (eid == kMaterial) {
        MeshMaterial m;
        r.chunks(ea, ee, [&](uint16_t mid, size_t ma, size_t me) {
          if (mid == kMatName) {
            size_t o = ma;
            m.name = r.cstr(o, me);
          } else if (mid == kMatDiffuse) {
            read_color(r, ma, me, &m.color);
          } else if (mid == kMatTransparency) {
            r.chunks(ma, me, [&](uint16_t pid, size_t pa, size_t) {
              int16_t whole = 0;
              float part = 0;
              if (pid == kPercentI && r.get(pa, &whole)) set_opacity(m, 1 - whole / 100.0, false);
              if (pid == kPercentF && r.get(pa, &part)) set_opacity(m, 1 - double(part) / 100.0, false);
            });
          } else if (mid == kTexMap) {
            r.chunks(ma, me, [&](uint16_t tid, size_t ta, size_t te) {
              if (tid == kMapFile) {
                size_t o = ta;
                m.texture = r.cstr(o, te);
              }
            });
          }
        });
        if (!m.texture.empty()) {
          const std::string found = find_texture(base_dir, m.texture);
          if (found.empty()) out->report.missing_textures.push_back(m.texture);
          else m.texture = found;
        }
        mats[m.name] = m;
      } else if (eid == kObject) {
        Obj3ds ob;
        size_t o = ea;
        ob.name = r.cstr(o, ee);
        bool mesh = false;
        r.chunks(o, ee, [&](uint16_t oid, size_t oa, size_t oe) {
          if (oid == kLight || oid == kCamera) lights = true;
          if (oid != kTriMesh) return;
          mesh = true;
          r.chunks(oa, oe, [&](uint16_t tid, size_t ta, size_t te) {
            uint16_t n = 0;
            if (tid == kVertices && r.get(ta, &n)) {
              for (size_t i = 0; i < n && ta + 2 + i * 12 + 12 <= te; ++i) {
                V3 v;
                for (int k = 0; k < 3; ++k) r.get(ta + 2 + i * 12 + size_t(k) * 4, &v[size_t(k)]);
                ob.verts.push_back(v);
              }
            } else if (tid == kUv && r.get(ta, &n)) {
              for (size_t i = 0; i < n && ta + 2 + i * 8 + 8 <= te; ++i) {
                V2 v;
                r.get(ta + 2 + i * 8, &v[0]);
                r.get(ta + 2 + i * 8 + 4, &v[1]);
                ob.uvs.push_back({v[0], 1.0f - v[1]});
              }
            } else if (tid == kFaces && r.get(ta, &n)) {
              size_t fo = ta + 2;
              for (size_t i = 0; i < n && fo + 8 <= te; ++i, fo += 8) {
                std::array<uint16_t, 3> f;
                for (int k = 0; k < 3; ++k) r.get(fo + size_t(k) * 2, &f[size_t(k)]);
                ob.faces.push_back(f);
              }
              r.chunks(fo, te, [&](uint16_t gid, size_t ga, size_t ge) {
                if (gid != kFaceMaterial) return;
                size_t go = ga;
                std::string mn = r.cstr(go, ge);
                uint16_t gn = 0;
                std::vector<uint16_t> list;
                if (r.get(go, &gn))
                  for (size_t i = 0; i < gn && go + 2 + i * 2 + 2 <= ge; ++i) {
                    uint16_t f = 0;
                    r.get(go + 2 + i * 2, &f);
                    list.push_back(f);
                  }
                ob.groups.push_back({mn, list});
              });
            }
          });
        });
        if (mesh) objs.push_back(std::move(ob));
      }
    });
  });
  if (objs.empty()) return fail("3DS에 메시가 없음");
  for (const Obj3ds& ob : objs) {
    // 슬롯: 묶음 순서, 묶음에 없는 면은 마지막 슬롯
    std::vector<MeshMaterial> slot_mats;
    std::vector<uint32_t> face_slot(ob.faces.size(), uint32_t(ob.groups.size()));
    for (size_t g = 0; g < ob.groups.size(); ++g) {
      auto it = mats.find(ob.groups[g].first);
      MeshMaterial mm = it != mats.end() ? it->second : MeshMaterial{ob.groups[g].first, {0.8f, 0.8f, 0.8f}, {}};
      slot_mats.push_back(mm);
      for (uint16_t f : ob.groups[g].second)
        if (f < face_slot.size()) face_slot[f] = uint32_t(g);
    }
    const bool uv = ob.uvs.size() == ob.verts.size() && !ob.uvs.empty();
    PolyBuilder b(false, uv, false);
    for (size_t f = 0; f < ob.faces.size(); ++f) {
      b.begin(face_slot[f]);
      for (uint16_t v : ob.faces[f])
        if (v < ob.verts.size()) b.corner(ob.verts[v], {}, uv ? ob.uvs[v] : V2{}, {});
      b.end();
    }
    MeshAsset a;
    a.name = ob.name.empty() ? name : ob.name;
    a.data = b.build(slot_mats);
    if (a.data.empty()) continue;
    a.data.compute_normals();
    if (looks_flipped(a.data, false)) out->report.flipped.push_back(a.name);
    out->nodes.push_back({a.name, -1, {}, int(out->meshes.size())});
    out->meshes.push_back(std::move(a));
  }
  if (std::abs(master - 1.0) > 1e-9) {
    char buf[96];
    std::snprintf(buf, sizeof buf, "3DS 기준 크기(master scale) %.6g는 쓰지 않음", master);
    out->report.warnings.push_back(buf);
  }
  if (keyframes) out->report.warnings.push_back("3DS의 키프레임(애니메이션·계층)은 아직 읽지 않음");
  if (lights) out->report.warnings.push_back("3DS의 빛·카메라는 아직 읽지 않음");
  hints->meters_per_unit = 0;  // 3DS는 단위를 적지 않는다 (미터로 본다)
  return true;
}

// ---------------------------------------------------------------- 쓰기

namespace {

struct Chunk {
  std::string out;
  std::vector<size_t> open;
  void begin(uint16_t id) {
    open.push_back(out.size());
    out.append(reinterpret_cast<const char*>(&id), 2);
    out.append(4, '\0');
  }
  void end() {
    const size_t at = open.back();
    open.pop_back();
    const uint32_t len = uint32_t(out.size() - at);
    std::memcpy(out.data() + at + 2, &len, 4);
  }
  template <class T>
  void put(T v) {
    out.append(reinterpret_cast<const char*>(&v), sizeof(T));
  }
  void str(const std::string& s) {
    out += s;
    out += '\0';
  }
};

std::string short_name(const std::string& s, size_t max) {
  std::string o;
  for (char c : s) o += static_cast<unsigned char>(c) < 0x80 && c > ' ' ? c : '_';
  if (o.size() > max) o.resize(max);
  return o.empty() ? std::string("obj") : o;
}

}  // namespace

bool write_3ds(const fs::path& path, const std::vector<FlatMesh>& items, ExportStats* st, std::string* error) {
  st->meshes = 0;  // 나눈 물체 수로 센다
  Chunk c;
  c.begin(kMain);
  c.begin(kVersion);
  c.put(uint32_t(3));
  c.end();
  c.begin(kEditor);
  c.begin(kMeshVersion);
  c.put(uint32_t(3));
  c.end();
  c.begin(kMasterScale);
  c.put(1.0f);
  c.end();
  // 재질 (이름은 16자 안, 같은 것은 하나)
  std::vector<std::pair<std::string, MeshMaterial>> mats;
  std::vector<std::vector<std::string>> slot_name(items.size());
  for (size_t i = 0; i < items.size(); ++i)
    for (const MeshMaterial& mm : items[i].mesh.materials) {
      std::string found;
      for (auto& [n, m] : mats)
        if (m.name == mm.name && m.color == mm.color && m.texture == mm.texture) found = n;
      if (found.empty()) {
        found = short_name(mm.name.empty() ? "mat" : mm.name, 12) + std::to_string(mats.size());
        mats.push_back({found, mm});
      }
      slot_name[i].push_back(found);
    }
  for (auto& [n, m] : mats) {
    c.begin(kMaterial);
    c.begin(kMatName);
    c.str(n);
    c.end();
    c.begin(kMatDiffuse);
    c.begin(kColor24);
    auto srgb = [](float v) {
      const float s = v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1 / 2.4f) - 0.055f;
      return uint8_t(std::clamp(std::lround(s * 255.0f), 0L, 255L));
    };
    c.put(srgb(m.color[0]));
    c.put(srgb(m.color[1]));
    c.put(srgb(m.color[2]));
    c.end();
    c.begin(kLinColorF);
    c.put(m.color[0]);
    c.put(m.color[1]);
    c.put(m.color[2]);
    c.end();
    c.end();
    if (!m.texture.empty()) {
      c.begin(kTexMap);
      c.begin(kMapFile);
      c.str(m.texture);
      c.end();
      c.end();
    }
    c.end();
  }
  for (size_t i = 0; i < items.size(); ++i) {
    const MeshData& m = items[i].mesh;
    // 삼각형을 65535개 정점·면 묶음으로 나눈다
    std::vector<uint32_t> tris;
    std::vector<uint32_t> tri_slot;
    for (const auto& s : m.subs)
      for (uint32_t k = 0; k + 2 < s.count; k += 3) {
        tris.push_back(s.first + k);
        tri_slot.push_back(s.material);
      }
    size_t t = 0, part = 0;
    while (t < tris.size()) {
      std::map<uint32_t, uint16_t> remap;
      std::vector<uint32_t> verts;
      std::vector<std::array<uint16_t, 3>> faces;
      std::vector<uint32_t> slots;
      while (t < tris.size() && faces.size() < 65535) {
        size_t fresh = 0;
        for (int k = 0; k < 3; ++k) fresh += remap.count(m.indices[tris[t] + uint32_t(k)]) ? 0 : 1;
        if (verts.size() + fresh > 65535) break;
        std::array<uint16_t, 3> f{};
        for (int k = 0; k < 3; ++k) {
          const uint32_t v = m.indices[tris[t] + uint32_t(k)];
          auto it = remap.find(v);
          if (it == remap.end()) {
            it = remap.emplace(v, uint16_t(verts.size())).first;
            verts.push_back(v);
          }
          f[size_t(k)] = it->second;
        }
        faces.push_back(f);
        slots.push_back(tri_slot[t]);
        ++t;
      }
      std::string oname = short_name(items[i].name, 10);
      if (part > 0 || t < tris.size()) oname += "_" + std::to_string(part);
      ++part;
      ++st->meshes;
      c.begin(kObject);
      c.str(oname);
      c.begin(kTriMesh);
      c.begin(kVertices);
      c.put(uint16_t(verts.size()));
      for (uint32_t v : verts)
        for (float x : m.positions[v]) c.put(x);
      c.end();
      if (!m.uvs.empty() && m.uvs.size() == m.positions.size()) {
        c.begin(kUv);
        c.put(uint16_t(verts.size()));
        for (uint32_t v : verts) {
          c.put(m.uvs[v][0]);
          c.put(1.0f - m.uvs[v][1]);
        }
        c.end();
      }
      c.begin(kLocalMatrix);
      for (float v : {1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f}) c.put(v);
      c.end();
      c.begin(kFaces);
      c.put(uint16_t(faces.size()));
      for (const auto& f : faces) {
        c.put(f[0]);
        c.put(f[1]);
        c.put(f[2]);
        c.put(uint16_t(7));  // 모서리 보임 표시
      }
      for (size_t s = 0; s < slot_name[i].size(); ++s) {
        std::vector<uint16_t> list;
        for (size_t f = 0; f < faces.size(); ++f)
          if (slots[f] == s) list.push_back(uint16_t(f));
        if (list.empty()) continue;
        c.begin(kFaceMaterial);
        c.str(slot_name[i][s]);
        c.put(uint16_t(list.size()));
        for (uint16_t f : list) c.put(f);
        c.end();
      }
      c.begin(kSmooth);  // 모든 면 같은 매끈 묶음
      for (size_t f = 0; f < faces.size(); ++f) c.put(uint32_t(1));
      c.end();
      c.end();  // faces
      c.end();  // trimesh
      c.end();  // object
    }
    st->triangles += m.triangles();
  }
  c.end();  // editor
  c.end();  // main
  if (!write_file(path, c.out, error)) return false;
  st->files = {path.string()};
  return true;
}

}  // namespace prism::editor::mio
