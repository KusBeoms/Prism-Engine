// C2c: FBX·DAE·USD(USDA·USDZ)·3DS 가져오기·내보내기. 왕복, 단위·위쪽 축 읽기, 손으로 쓴 파일, 거르는 경우.
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

#include "check.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/mesh_io.hpp"

using prism::DVec3;
using prism::editor::ExportItem;
using prism::editor::ImportOptions;
using prism::editor::ImportResult;
using prism::editor::MeshData;
namespace fs = std::filesystem;
namespace xf = prism::xf;

namespace {

bool near(double a, double b, double eps = 1e-3) { return std::abs(a - b) <= eps; }
bool near3(DVec3 a, DVec3 b, double eps = 1e-3) { return near(a.x, b.x, eps) && near(a.y, b.y, eps) && near(a.z, b.z, eps); }

fs::path temp_dir(const char* tag) {
  const auto n = std::chrono::steady_clock::now().time_since_epoch().count();
  fs::path p = fs::temp_directory_path() / (std::string("prism_") + tag + "_" + std::to_string(n));
  fs::remove_all(p);
  fs::create_directories(p);
  return p;
}

void spit(const fs::path& p, const std::string& s) {
  std::ofstream f(p, std::ios::binary);
  f << s;
}

std::string slurp(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), {});
}

MeshData two_boxes() {
  MeshData a = MeshData::from_primitive("box", {1, 0, 0});
  MeshData b = MeshData::from_primitive("box", {0, 0, 1});
  a.materials[0].name = "빨강";
  b.materials[0].name = "파랑";
  xf::Affine shift;
  shift.t = {3, 0, 0};
  a.append(b, shift);
  return a;
}

xf::Affine world_of(const ImportResult& r, size_t node) {
  xf::Affine w = r.nodes[node].local;
  for (int p = r.nodes[node].parent; p >= 0; p = r.nodes[size_t(p)].parent) w = r.nodes[size_t(p)].local * w;
  return w;
}

xf::Box node_bounds(const ImportResult& r, size_t node) {
  xf::Box b;
  const xf::Affine w = world_of(r, node);
  for (auto& v : r.meshes[size_t(r.nodes[node].mesh)].data.positions) b.add(w.point({v[0], v[1], v[2]}));
  return b;
}

xf::Box result_bounds(const ImportResult& r) {
  xf::Box b;
  for (size_t i = 0; i < r.nodes.size(); ++i) {
    if (r.nodes[i].mesh < 0) continue;
    const xf::Box nb = node_bounds(r, i);
    b.add(nb.lo);
    b.add(nb.hi);
  }
  return b;
}

size_t result_triangles(const ImportResult& r) {
  size_t t = 0;
  for (auto& m : r.meshes) t += m.data.triangles();
  return t;
}

int find_node(const ImportResult& r, const std::string& name) {
  for (size_t i = 0; i < r.nodes.size(); ++i)
    if (r.nodes[i].name == name) return int(i);
  return -1;
}

bool import(const fs::path& p, ImportResult* r, const ImportOptions& o = {}) {
  std::string error;
  const bool ok = prism::editor::import_model(p.string(), o, r, &error);
  if (!ok) std::fprintf(stderr, "  가져오기 실패 %s: %s\n", p.string().c_str(), error.c_str());
  return ok;
}

bool has_warning(const ImportResult& r, const char* part) {
  for (auto& w : r.report.warnings)
    if (w.find(part) != std::string::npos) return true;
  return false;
}

}  // namespace

TEST_CASE("새 형식 왕복: FBX·DAE·USDA·USDZ·3DS (재질·UV·이름)") {
  const fs::path dir = temp_dir("fmt_rt");
  ExportItem it;
  it.name = "두 상자";
  it.mesh = two_boxes();
  it.world.t = {0, 1, 0};
  it.mesh.uvs.clear();  // 위치마다 다른 UV (정점 자리로 UV를 찾을 수 있게)
  for (auto& p : it.mesh.positions) it.mesh.uvs.push_back({p[0] * 0.2f + 0.1f + p[1] * 0.05f, p[2] * 0.5f + 0.3f});
  const bool src_uv = true;
  for (const char* ext : {"fbx", "dae", "usda", "usdz", "3ds"}) {
    const fs::path file = dir / (std::string("m.") + ext);
    prism::editor::ExportStats st;
    std::string error;
    CHECK(prism::editor::export_model(file.string(), {it}, {}, &st, &error));
    CHECK(error.empty());
    CHECK(st.triangles == 24);
    ImportResult r;
    CHECK(import(file, &r));  // 단위·축은 파일에서 읽는다
    CHECK(result_triangles(r) == 24);
    const xf::Box b = result_bounds(r);
    CHECK(near3(b.lo, {-0.5, 0.5, -0.5}) && near3(b.hi, {3.5, 1.5, 0.5}));
    CHECK(r.report.flipped.empty());
    CHECK(r.report.unit == "m" && r.report.up == (std::string(ext) == "3ds" ? "z" : "y"));
    bool red = false, blue = false, names = false;
    for (auto& m : r.meshes) {
      for (auto& mt : m.data.materials) {
        if (mt.color[0] > 0.9f && mt.color[2] < 0.1f) red = true;
        if (mt.color[2] > 0.9f && mt.color[0] < 0.1f) blue = true;
        if (mt.name == "파랑") names = true;
      }
      if (src_uv) CHECK(m.data.uvs.size() == m.data.positions.size());
    }
    CHECK(red && blue);
    if (std::string(ext) != "3ds") {  // 3DS는 이름이 ASCII뿐
      CHECK(names);
      CHECK(find_node(r, "두 상자") >= 0);
    }
  }
  // 같은 UV가 돌아온다 (v 뒤집기를 두 번 해서 제자리)
  if (src_uv) {
    ImportResult r;
    CHECK(import(dir / "m.fbx", &r));
    const MeshData& m = r.meshes[0].data;
    bool found = false;
    for (size_t i = 0; i < m.positions.size() && !found; ++i)
      for (size_t k = 0; k < it.mesh.positions.size(); ++k)
        if (near(m.positions[i][0], it.mesh.positions[k][0]) && near(m.positions[i][1] - 1.0, it.mesh.positions[k][1]) &&
            near(m.positions[i][2], it.mesh.positions[k][2]) && near(m.uvs[i][0], it.mesh.uvs[k][0]) &&
            near(m.uvs[i][1], it.mesh.uvs[k][1]))
          found = true;
    CHECK(found);
  }
}

TEST_CASE("새 형식: Z 위·cm로 내보내면 파일에 적고, 자동으로 읽으면 제자리") {
  const fs::path dir = temp_dir("fmt_zup");
  ExportItem it;
  it.name = "상자";
  it.mesh = two_boxes();
  it.world.t = {0, 1, 0};
  prism::editor::ExportOptions zo;
  zo.up = "z";
  zo.scale = 100;
  for (const char* ext : {"fbx", "dae", "usda"}) {
    const fs::path file = dir / (std::string("z.") + ext);
    std::string error;
    CHECK(prism::editor::export_model(file.string(), {it}, zo, nullptr, &error));
    ImportResult r;
    CHECK(import(file, &r));
    CHECK(r.report.unit == "cm" && r.report.up == "z");
    const xf::Box b = result_bounds(r);
    CHECK(near3(b.lo, {-0.5, 0.5, -0.5}) && near3(b.hi, {3.5, 1.5, 0.5}));
    // 단위·축을 m·Y로 못박으면 파일 숫자 그대로 (높이가 z로, cm로)
    ImportOptions raw;
    raw.unit = "m";
    raw.up = "y";
    CHECK(import(file, &r, raw));
    const xf::Box rb = result_bounds(r);
    CHECK(near(rb.lo.z, 50, 0.05) && near(rb.hi.z, 150, 0.05));
  }
}

TEST_CASE("FBX ASCII: 부모·자식, PreRotation, 법선, 재질, 단위") {
  const fs::path dir = temp_dir("fbx_ascii");
  spit(dir / "a.fbx", R"(; FBX 7.4.0 project file
; 손으로 쓴 시험 파일
FBXHeaderExtension:  {
	FBXHeaderVersion: 1003
	FBXVersion: 7400
}
GlobalSettings:  {
	Version: 1000
	Properties70:  {
		P: "UpAxis", "int", "Integer", "",1
		P: "UpAxisSign", "int", "Integer", "",1
		P: "UnitScaleFactor", "double", "Number", "",100
	}
}
Objects:  {
	Geometry: 100, "Geometry::Quad", "Mesh" {
		Vertices: *12 {
			a: 0,0,0,1,0,0,
			   1,1,0,0,1,0
		}
		PolygonVertexIndex: *4 {
			a: 0,1,2,-4
		}
		LayerElementNormal: 0 {
			Version: 101
			MappingInformationType: "ByVertice"
			ReferenceInformationType: "Direct"
			Normals: *12 {
				a: 0,0,1,0,0,1,0,0,1,0,0,1
			}
		}
		LayerElementMaterial: 0 {
			MappingInformationType: "AllSame"
			ReferenceInformationType: "IndexToDirect"
			Materials: *1 {
				a: 0
			}
		}
	}
	Model: 200, "Model::Parent", "Null" {
		Properties70:  {
			P: "Lcl Translation", "Lcl Translation", "", "A",10,0,0
		}
	}
	Model: 201, "Model::Child", "Mesh" {
		Properties70:  {
			P: "PreRotation", "Vector3D", "Vector", "",0,0,90
			P: "Lcl Translation", "Lcl Translation", "", "A",0,5,0
		}
	}
	Material: 300, "Material::초록", "" {
		Properties70:  {
			P: "DiffuseColor", "Color", "", "A",0,1,0
		}
	}
	Deformer: 400, "Deformer::Skin", "Skin" {
	}
}
Connections:  {
	C: "OO",200,0
	C: "OO",201,200
	C: "OO",100,201
	C: "OO",300,201
}
)");
  ImportResult r;
  CHECK(import(dir / "a.fbx", &r));
  CHECK(r.report.unit == "m" && r.report.up == "y");
  const int parent = find_node(r, "Parent"), child = find_node(r, "Child");
  CHECK(parent >= 0 && child >= 0);
  if (child < 0) return;
  CHECK(r.nodes[size_t(child)].parent == parent);
  CHECK(r.nodes[size_t(child)].mesh >= 0);
  const xf::Box b = node_bounds(r, size_t(child));
  // 사각형 (0..1, 0..1, 0) → z 90° → (-1..0, 0..1) → (10, 5, 0) 옮김
  CHECK(near3(b.lo, {9, 5, 0}) && near3(b.hi, {10, 6, 0}));
  const MeshData& m = r.meshes[size_t(r.nodes[size_t(child)].mesh)].data;
  CHECK(m.triangles() == 2);
  CHECK(m.materials.size() == 1 && m.materials[0].name == "초록" && near(m.materials[0].color[1], 1));
  CHECK(has_warning(r, "Skin") || has_warning(r, "Deformer") || has_warning(r, "뼈"));
}

TEST_CASE("FBX 이진: 압축 배열, 옛 버전과 망가진 파일은 거른다") {
  const fs::path dir = temp_dir("fbx_bin");
  ExportItem it;
  it.name = "구";
  it.mesh = MeshData::from_primitive("sphere", {0.5f, 0.5f, 0.5f});
  CHECK(it.mesh.triangles() > 100);  // 배열이 커서 zlib로 줄여 쓴다
  std::string error;
  CHECK(prism::editor::export_model((dir / "s.fbx").string(), {it}, {}, nullptr, &error));
  const std::string bytes = slurp(dir / "s.fbx");
  CHECK(bytes.rfind("Kaydara FBX Binary  ", 0) == 0);
  ImportResult r;
  CHECK(import(dir / "s.fbx", &r));
  CHECK(result_triangles(r) == it.mesh.triangles());
  // 버전 6100
  std::string old = bytes;
  const uint32_t v = 6100;
  std::memcpy(&old[23], &v, 4);
  spit(dir / "old.fbx", old);
  CHECK(!prism::editor::import_model((dir / "old.fbx").string(), {}, &r, &error));
  CHECK(!error.empty());
  // 잘린 파일
  spit(dir / "cut.fbx", bytes.substr(0, bytes.size() / 3));
  error.clear();
  CHECK(!prism::editor::import_model((dir / "cut.fbx").string(), {}, &r, &error));
  CHECK(!error.empty());
}

TEST_CASE("DAE: polylist, translate·rotate·scale, instance_node, 단위·Z 위") {
  const fs::path dir = temp_dir("dae");
  spit(dir / "a.dae", R"(<?xml version="1.0" encoding="utf-8"?>
<!-- 손으로 쓴 시험 파일 -->
<COLLADA xmlns="http://www.collada.org/2005/11/COLLADASchema" version="1.4.1">
 <asset><unit meter="0.01" name="centimeter"/><up_axis>Z_UP</up_axis></asset>
 <library_effects><effect id="fx"><profile_COMMON><technique sid="c"><phong>
  <diffuse><color>0 0 1 1</color></diffuse></phong></technique></profile_COMMON></effect></library_effects>
 <library_materials><material id="mat" name="파랑 &amp; 하양"><instance_effect url="#fx"/></material></library_materials>
 <library_geometries><geometry id="g" name="quad"><mesh>
  <source id="p"><float_array id="pa" count="12">0 0 0 100 0 0 100 100 0 0 100 0</float_array>
   <technique_common><accessor source="#pa" count="4" stride="3"><param name="X" type="float"/>
   <param name="Y" type="float"/><param name="Z" type="float"/></accessor></technique_common></source>
  <vertices id="v"><input semantic="POSITION" source="#p"/></vertices>
  <polylist material="m0" count="1"><input semantic="VERTEX" source="#v" offset="0"/><vcount>4</vcount><p>0 1 2 3</p></polylist>
 </mesh></geometry></library_geometries>
 <library_animations><animation id="a"/></library_animations>
 <library_nodes><node id="lib" name="lib"><instance_geometry url="#g"><bind_material><technique_common>
  <instance_material symbol="m0" target="#mat"/></technique_common></bind_material></instance_geometry></node></library_nodes>
 <library_visual_scenes><visual_scene id="s"><node id="top" name="top">
  <translate>0 0 200</translate><rotate>0 0 1 90</rotate><scale>2 2 2</scale>
  <instance_node url="#lib"/></node></visual_scene></library_visual_scenes>
 <scene><instance_visual_scene url="#s"/></scene>
</COLLADA>
)");
  ImportResult r;
  CHECK(import(dir / "a.dae", &r));
  CHECK(r.report.unit == "cm" && r.report.up == "z");
  CHECK(result_triangles(r) == 2);
  // cm·Z 위 파일 숫자: x -200..0, y 0..200, z 200 → m·Y 위: (x, z, -y)
  const xf::Box b = result_bounds(r);
  CHECK(near3(b.lo, {-2, 2, -2}) && near3(b.hi, {0, 2, 0}));
  bool mat = false;
  for (auto& m : r.meshes)
    for (auto& mt : m.data.materials) mat = mat || (mt.name == "파랑 & 하양" && near(mt.color[2], 1));
  CHECK(mat);
  CHECK(has_warning(r, "애니메이션") || has_warning(r, "animation"));
}

TEST_CASE("DAE: 그림 경로의 %20 풀기, 위 폴더 textures/와 jpg·jpeg") {
  const fs::path dir = temp_dir("dae_tex");
  fs::create_directories(dir / "source" / "My Model1.2");
  fs::create_directories(dir / "textures");
  spit(dir / "source" / "My Model1.2" / "a b.png", "x");
  spit(dir / "textures" / "wood.jpeg", "x");
  auto dae = [](const std::string& image) {
    return R"(<COLLADA xmlns="http://www.collada.org/2005/11/COLLADASchema" version="1.4.1">
 <library_images><image id="img"><init_from>)" + image + R"(</init_from></image></library_images>
 <library_effects><effect id="fx"><profile_COMMON><technique sid="c"><lambert>
  <diffuse><texture texture="img" texcoord="UV"/></diffuse></lambert></technique></profile_COMMON></effect></library_effects>
 <library_materials><material id="mat" name="m"><instance_effect url="#fx"/></material></library_materials>
 <library_geometries><geometry id="g"><mesh>
  <source id="p"><float_array id="pa" count="9">0 0 0 1 0 0 0 1 0</float_array>
   <technique_common><accessor source="#pa" count="3" stride="3"/></technique_common></source>
  <vertices id="v"><input semantic="POSITION" source="#p"/></vertices>
  <triangles material="s" count="1"><input semantic="VERTEX" source="#v" offset="0"/><p>0 1 2</p></triangles>
 </mesh></geometry></library_geometries>
 <library_visual_scenes><visual_scene id="s1"><node><instance_geometry url="#g"><bind_material><technique_common>
  <instance_material symbol="s" target="#mat"/></technique_common></bind_material></instance_geometry></node></visual_scene></library_visual_scenes>
 <scene><instance_visual_scene url="#s1"/></scene>
</COLLADA>)";
  };
  const std::pair<const char*, const char*> cases[] = {
      {"My%20Model1.2/a%20b.png", "My Model1.2/a b.png"}, {"C:/x/wood.jpg", "../textures/wood.jpeg"}, {"none%2.png", ""}};
  for (auto [written, want] : cases) {
    spit(dir / "source" / "m.dae", dae(written));
    ImportResult r;
    CHECK(import(dir / "source" / "m.dae", &r));
    CHECK(r.report.missing_textures.size() == (*want ? 0u : 1u));
    CHECK(!r.meshes.empty() && !r.meshes[0].data.materials.empty());
    if (!r.meshes.empty() && !r.meshes[0].data.materials.empty())
      CHECK(r.meshes[0].data.materials[0].texture == (*want ? want : written));
  }
}

TEST_CASE("USDA: xformOp 순서, orient·pivot·transform, leftHanded, 바인딩, 시간 표본, 부분 집합") {
  const fs::path dir = temp_dir("usda");
  spit(dir / "a.usda", R"(#usda 1.0
(
    metersPerUnit = 1
    upAxis = "Y"
    doc = """여러 줄
설명"""
)

# 주석
def Xform "World" (
    kind = "component"
    customData = {
        string note = "a"
        dictionary deep = {
            int 1 = 2
        }
    }
)
{
    float3 xformOp:rotateXYZ = (30, 45, 60)
    float3 xformOp:scale = (2, 1, 0.5)
    double3 xformOp:translate = (1, 2, 3)
    uniform token[] xformOpOrder = ["xformOp:translate", "xformOp:rotateXYZ", "xformOp:scale"]

    def Xform "Child"
    {
        quatf xformOp:orient = (0.9238795, 0, 0.3826834, 0)
        float3 xformOp:rotateZYX = (10, 20, 30)
        double3 xformOp:translate:pivot = (0.5, 0, 0)
        uniform token[] xformOpOrder = ["xformOp:orient", "xformOp:translate:pivot", "xformOp:rotateZYX"]

        def Mesh "Quad" (
            prepend apiSchemas = ["MaterialBindingAPI"]
        )
        {
            int[] faceVertexCounts = [4, 4]
            int[] faceVertexIndices = [0, 1, 2, 3, 1, 4, 5, 2]
            rel material:binding = </World/Looks/Red>
            uniform token orientation = "leftHanded"
            point3f[] points = [(0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0), (2, 0, 0), (2, 1, 0)]
            texCoord2f[] primvars:st = [(0, 0), (1, 0), (1, 1)] (
                interpolation = "faceVarying"
            )
            int[] primvars:st:indices = [0, 1, 2, 0, 0, 1, 2, 0]
        }
    }

    def Mesh "Tri"
    {
        int[] faceVertexCounts = [3]
        int[] faceVertexIndices = [0, 1, 2]
        point3f[] points = [(0, 0, 0), (1, 0, 0), (0, 1, 0)]
        color3f[] primvars:displayColor = [(1, 0, 0)]
        matrix4d xformOp:transform = ( (1, 0, 0, 0), (0, 1, 0, 0), (0, 0, 1, 0), (5, 0, 0, 1) )
        uniform token[] xformOpOrder = ["xformOp:transform"]
    }

    def Mesh "Parts"
    {
        int[] faceVertexCounts = [3, 3]
        int[] faceVertexIndices = [0, 1, 2, 0, 2, 3]
        point3f[] points = [(0, 0, 0), (1, 0, 0), (1, 0, 1), (0, 0, 1)]
        double3 xformOp:translate.timeSamples = {
            0: (0, -10, 0),
            24: (0, 50, 0),
        }
        uniform token[] xformOpOrder = ["xformOp:translate"]

        def GeomSubset "a" (
            prepend apiSchemas = ["MaterialBindingAPI"]
        )
        {
            uniform token elementType = "face"
            uniform token familyName = "materialBind"
            int[] indices = [0]
            rel material:binding = </World/Looks/Red>
        }

        def GeomSubset "b" (
            prepend apiSchemas = ["MaterialBindingAPI"]
        )
        {
            uniform token elementType = "face"
            uniform token familyName = "materialBind"
            int[] indices = [1]
            rel material:binding = </World/Looks/Green>
        }
    }

    def "Looks"
    {
        def Material "Red"
        {
            token outputs:surface.connect = </World/Looks/Red/S.outputs:surface>

            def Shader "S"
            {
                uniform token info:id = "UsdPreviewSurface"
                color3f inputs:diffuseColor = (0.2, 0.4, 0.6)
                token outputs:surface
            }
        }

        def Material "Green"
        {
            token outputs:surface.connect = </World/Looks/Green/S.outputs:surface>

            def Shader "S"
            {
                uniform token info:id = "UsdPreviewSurface"
                color3f inputs:diffuseColor = (0, 1, 0)
                token outputs:surface
            }
        }
    }
}
)");
  ImportResult r;
  CHECK(import(dir / "a.usda", &r));
  CHECK(r.report.unit == "m" && r.report.up == "y");
  CHECK(find_node(r, "Looks") < 0);  // 재질만 든 묶음은 노드로 안 만든다
  const int quad = find_node(r, "Quad"), tri = find_node(r, "Tri"), parts = find_node(r, "Parts");
  CHECK(quad >= 0 && tri >= 0 && parts >= 0);
  if (quad < 0 || tri < 0 || parts < 0) return;
  // pxr(Pixar USD)로 잰 월드 상자
  xf::Box b = node_bounds(r, size_t(quad));
  CHECK(near3(b.lo, {0.23104, 2.38346, 1.11735}) && near3(b.hi, {1.11933, 4.59607, 3.00458}));
  b = node_bounds(r, size_t(tri));
  CHECK(near3(b.lo, {3.96231, 8.12372, -5.48528}) && near3(b.hi, {5.24264, 9.34847, -3.71751}));
  const MeshData& q = r.meshes[size_t(r.nodes[size_t(quad)].mesh)].data;
  CHECK(q.triangles() == 4 && q.uvs.size() == q.positions.size());
  CHECK(q.materials.size() == 1 && q.materials[0].name == "Red" && near(q.materials[0].color[2], 0.6));
  // leftHanded: 점 순서를 거꾸로 읽어 법선이 -z (지역 좌표)
  CHECK(!q.normals.empty() && q.normals[0][2] < -0.9f);
  // 시간 표본은 첫 값
  const DVec3 pt = r.nodes[size_t(parts)].local.t;
  CHECK(near(pt.y, -10));
  const MeshData& p = r.meshes[size_t(r.nodes[size_t(parts)].mesh)].data;
  CHECK(p.materials.size() == 2);
  CHECK(p.material_parts().size() == 2);
  bool green = false;
  for (auto& mt : p.materials) green = green || (mt.name == "Green" && near(mt.color[1], 1));
  CHECK(green);
}

TEST_CASE("USD: USDC(이진)는 알려 주고 거른다, 못 읽는 것은 알림") {
  const fs::path dir = temp_dir("usdc");
  spit(dir / "b.usd", std::string("PXR-USDC") + std::string(64, '\0'));
  ImportResult r;
  std::string error;
  CHECK(!prism::editor::import_model((dir / "b.usd").string(), {}, &r, &error));
  CHECK(error.find("USDC") != std::string::npos);
  spit(dir / "c.usda", R"(#usda 1.0
def Xform "Root" (
    references = @other.usda@</Thing>
)
{
    def Cube "Box"
    {
        double size = 2
    }
    def Mesh "M"
    {
        int[] faceVertexCounts = [3]
        int[] faceVertexIndices = [0, 1, 2]
        point3f[] points = [(0, 0, 0), (1, 0, 0), (0, 1, 0)]
    }
}
)");
  CHECK(import(dir / "c.usda", &r));
  CHECK(result_triangles(r) == 1);
  CHECK(r.report.unit == "cm");  // 적힌 metersPerUnit이 없으면 USD 기본 0.01
  CHECK(!r.report.warnings.empty());
}

TEST_CASE("USDZ: 64바이트 맞춤, 그림을 안에 넣고 찾는다") {
  const fs::path dir = temp_dir("usdz");
  // 아무 PNG (읽기만 확인)
  spit(dir / "tex.png", std::string("\x89PNG\r\n\x1a\n", 8) + std::string(40, '\0'));
  ExportItem it;
  it.name = "상자";
  it.mesh = MeshData::from_primitive("box", {1, 1, 1});
  it.mesh.materials[0].texture = "tex.png";
  std::string error;
  CHECK(prism::editor::export_model((dir / "a.usdz").string(), {it}, {}, nullptr, &error));
  const std::string z = slurp(dir / "a.usdz");
  // 로컬 헤더를 따라가며 자료 시작이 64의 배수인지
  size_t at = 0, files = 0;
  bool aligned = true, tex = false;
  while (at + 30 <= z.size() && z.compare(at, 4, std::string("PK\x03\x04", 4)) == 0) {
    auto u16 = [&](size_t o) { return size_t(uint8_t(z[o])) | size_t(uint8_t(z[o + 1])) << 8; };
    auto u32 = [&](size_t o) { return u16(o) | u16(o + 2) << 16; };
    const size_t n = u16(at + 26), e = u16(at + 28), size = u32(at + 18);
    CHECK(u16(at + 8) == 0);  // 압축 안 함
    const std::string name = z.substr(at + 30, n);
    if (name == "textures/tex.png") tex = true;
    if ((at + 30 + n + e) % 64 != 0) aligned = false;
    at += 30 + n + e + size;
    ++files;
  }
  CHECK(files == 2 && aligned && tex);
  ImportResult r;
  CHECK(import(dir / "a.usdz", &r));
  CHECK(r.report.missing_textures.empty());
  CHECK(result_triangles(r) == 12);
}

TEST_CASE("3DS: 65535 넘으면 나눠 쓰고, 재질 묶음·Z 위") {
  const fs::path dir = temp_dir("3ds");
  // 서로 안 붙은 삼각형 23000개 = 정점 69000개
  MeshData m;
  for (uint32_t i = 0; i < 23000; ++i) {
    const float x = float(i % 200), z = float(i / 200);
    m.positions.push_back({x, 0, z});
    m.positions.push_back({x + 0.5f, 0, z});
    m.positions.push_back({x, 0, z + 0.5f});
    for (uint32_t k = 0; k < 3; ++k) m.indices.push_back(i * 3 + k);
  }
  m.materials = {{"앞", {1, 0, 0}, ""}, {"뒤", {0, 1, 0}, ""}};
  m.subs = {{0, 30000, 0}, {30000, uint32_t(m.indices.size()) - 30000, 1}};
  m.compute_normals();
  ExportItem it;
  it.name = "big";
  it.mesh = m;
  prism::editor::ExportStats st;
  std::string error;
  CHECK(prism::editor::export_model((dir / "big.3ds").string(), {it}, {}, &st, &error));
  CHECK(st.meshes == 2);
  ImportResult r;
  CHECK(import(dir / "big.3ds", &r));
  CHECK(r.report.up == "z");
  CHECK(r.meshes.size() == 2);
  CHECK(result_triangles(r) == 23000);
  const xf::Box b = result_bounds(r);
  CHECK(near3(b.lo, {0, 0, 0}) && near3(b.hi, {199.5, 0, 114.5}));
  size_t red = 0, green = 0;
  for (auto& mesh : r.meshes)
    for (auto& [slot, tris] : mesh.data.material_parts()) {
      const auto c = mesh.data.materials[slot].color;
      if (c[0] > 0.9f) red += tris.size();
      if (c[1] > 0.9f) green += tris.size();
    }
  CHECK(red == 10000 && green == 13000);
}

TEST_CASE("비침: OBJ·DAE·USDA·FBX·3DS의 불투명도를 반투명으로 읽는다") {
  const fs::path dir = temp_dir("blend");
  auto only = [](const ImportResult& r) {
    CHECK(r.meshes.size() == 1 && r.meshes[0].data.materials.size() == 1);
    return r.meshes.empty() || r.meshes[0].data.materials.empty() ? prism::editor::MeshMaterial{} : r.meshes[0].data.materials[0];
  };
  // OBJ: d가 불투명도, Tr은 1 - d. d 0은 안 보이게 만들려는 값이 아니라 흔한 빈 값이라 불투명으로 본다
  for (const auto& [line, opacity] : {std::pair{"d 0.25", 0.25f}, {"Tr 0.25", 0.75f}, {"d 1", 1.0f}, {"d 0", 1.0f}}) {
    spit(dir / "a.mtl", std::string("newmtl m\nKd 1 0 0\n") + line + "\n");
    spit(dir / "a.obj", "mtllib a.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl m\nf 1 2 3\n");
    ImportResult r;
    CHECK(import(dir / "a.obj", &r));
    const auto m = only(r);
    CHECK(near(m.opacity, opacity) && m.blend == (opacity < 1));
  }
  // DAE: opaque 방식마다 (A_ONE 알파, RGB_ZERO는 1 - 밝기)
  const std::string dae = R"(<?xml version="1.0"?><COLLADA xmlns="http://www.collada.org/2005/11/COLLADASchema" version="1.4.1">
 <asset><unit meter="1"/><up_axis>Y_UP</up_axis></asset>
 <library_effects><effect id="fx"><profile_COMMON><technique sid="c"><phong><diffuse><color>0 0 1 1</color></diffuse>
  @</phong></technique></profile_COMMON></effect></library_effects>
 <library_materials><material id="mat" name="m"><instance_effect url="#fx"/></material></library_materials>
 <library_geometries><geometry id="g"><mesh><source id="p"><float_array id="pa" count="9">0 0 0 1 0 0 0 1 0</float_array>
  <technique_common><accessor source="#pa" count="3" stride="3"><param name="X" type="float"/><param name="Y" type="float"/><param name="Z" type="float"/></accessor></technique_common></source>
  <vertices id="v"><input semantic="POSITION" source="#p"/></vertices>
  <triangles material="m0" count="1"><input semantic="VERTEX" source="#v" offset="0"/><p>0 1 2</p></triangles></mesh></geometry></library_geometries>
 <library_visual_scenes><visual_scene id="s"><node id="n"><instance_geometry url="#g"><bind_material><technique_common>
  <instance_material symbol="m0" target="#mat"/></technique_common></bind_material></instance_geometry></node></visual_scene></library_visual_scenes>
 <scene><instance_visual_scene url="#s"/></scene></COLLADA>)";
  auto with = [](std::string text, const std::string& put) { return text.replace(text.find('@'), 1, put); };
  for (const auto& [text, opacity] :
       {std::pair{"<transparent opaque=\"A_ONE\"><color>1 1 1 0.4</color></transparent><transparency><float>0.5</float></transparency>", 0.2f},
        {"<transparent opaque=\"RGB_ZERO\"><color>0.3 0.3 0.3 1</color></transparent><transparency><float>1</float></transparency>", 0.7f},
        {"<transparent><color>1 1 1 1</color></transparent><transparency><float>1</float></transparency>", 1.0f},
        {"", 1.0f}}) {
    spit(dir / "a.dae", with(dae, text));
    ImportResult r;
    CHECK(import(dir / "a.dae", &r));
    const auto m = only(r);
    CHECK(near(m.opacity, opacity, 1e-3) && m.blend == (opacity < 1));
  }
  const std::string usd = R"(#usda 1.0
(
    metersPerUnit = 1
    upAxis = "Y"
)
def Mesh "T" (prepend apiSchemas = ["MaterialBindingAPI"])
{
    int[] faceVertexCounts = [3]
    int[] faceVertexIndices = [0, 1, 2]
    point3f[] points = [(0, 0, 0), (1, 0, 0), (0, 1, 0)]
    rel material:binding = </M>
}
def Material "M"
{
    token outputs:surface.connect = </M/S.outputs:surface>
    def Shader "S"
    {
        uniform token info:id = "UsdPreviewSurface"
        color3f inputs:diffuseColor = (1, 1, 0)
        float inputs:opacity = 0.35
        token outputs:surface
    }
}
)";
  spit(dir / "a.usda", usd);
  ImportResult r;
  CHECK(import(dir / "a.usda", &r));
  CHECK(near(only(r).opacity, 0.35, 1e-3) && only(r).blend);

  const std::string fbx = R"(; FBX 7.3.0 project file
FBXHeaderExtension:  {
	FBXVersion: 7300
}
GlobalSettings:  {
	Properties70:  {
		P: "UnitScaleFactor", "double", "Number", "",100
	}
}
Objects:  {
	Geometry: 100, "Geometry::", "Mesh" {
		Vertices: *9 {
			a: 0,0,0,1,0,0,0,1,0
		}
		PolygonVertexIndex: *3 {
			a: 0,1,-3
		}
		LayerElementMaterial: 0 {
			MappingInformationType: "AllSame"
			ReferenceInformationType: "IndexToDirect"
			Materials: *1 {
				a: 0
			}
		}
	}
	Model: 201, "Model::T", "Mesh" {
	}
	Material: 300, "Material::m", "" {
		Properties70:  {
			P: "DiffuseColor", "Color", "", "A",0,1,0
			@
		}
	}
}
Connections:  {
	C: "OO",201,0
	C: "OO",100,201
	C: "OO",300,201
}
)";
  for (const auto& [text, opacity] : {std::pair{"P: \"TransparencyFactor\", \"Number\", \"\", \"A\",0.4", 0.6f},
                                      {"P: \"Opacity\", \"double\", \"Number\", \"\",0.3", 0.3f},
                                      {"P: \"TransparencyFactor\", \"Number\", \"\", \"A\",1\n\t\t\tP: \"TransparentColor\", \"Color\", \"\", \"A\",0,0,0", 1.0f}}) {
    spit(dir / "a.fbx", with(fbx, text));
    ImportResult f;
    CHECK(import(dir / "a.fbx", &f));
    const auto m = only(f);
    CHECK(near(m.opacity, opacity, 1e-3) && m.blend == (opacity < 1));
  }
  // 3DS: 내보낸 파일의 재질 덩어리에 비침(0xA050, 0x0030 30%)을 끼워 넣는다
  MeshData box = MeshData::from_primitive("box", {1, 0, 0});
  box.materials[0].name = "m";
  ExportItem it;
  it.name = "b";
  it.mesh = box;
  std::string error;
  CHECK(prism::editor::export_model((dir / "a.3ds").string(), {it}, {}, nullptr, &error));
  std::string bytes = slurp(dir / "a.3ds");
  const size_t mat = bytes.find(std::string("\xFF\xAF", 2));
  CHECK(mat != std::string::npos);
  if (mat == std::string::npos) return;
  const std::string glass{"\x50\xA0\x0E\x00\x00\x00\x30\x00\x08\x00\x00\x00\x1E\x00", 14};
  bytes.insert(mat + 6, glass);
  auto grow = [&](size_t chunk) {  // 덩어리 길이 (번호 다음 4바이트)
    uint32_t n = 0;
    std::memcpy(&n, &bytes[chunk + 2], 4);
    n += uint32_t(glass.size());
    std::memcpy(&bytes[chunk + 2], &n, 4);
  };
  grow(mat);  // 재질 (0xAFFF)
  grow(0);    // 파일 전체 (0x4D4D)
  const size_t edit = bytes.find(std::string("\x3D\x3D", 2));
  CHECK(edit != std::string::npos && edit < mat);
  grow(edit);
  spit(dir / "a.3ds", bytes);
  ImportResult d;
  CHECK(import(dir / "a.3ds", &d));
  CHECK(!d.meshes.empty() && !d.meshes[0].data.materials.empty());
  if (!d.meshes.empty() && !d.meshes[0].data.materials.empty()) CHECK(near(d.meshes[0].data.materials[0].opacity, 0.7, 1e-3) && d.meshes[0].data.materials[0].blend);
}
