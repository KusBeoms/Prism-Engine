// 패널과 배치 (C1-7): 패널 등록, 왼쪽·오른쪽·아래 자리의 탭, 탭을 끌어 다른 자리로 옮기거나 띄우기,
// 자리 넓이 끌기, 이름 있는 배치(편집·도시·조명과 저장한 것), 키보드 초점(F6), 패널마다 ? 단추,
// 테마·화면 배율·언어, 파일 메뉴, 복구 창, 플러그인 명령 패널(스키마에 x-panel).
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <unordered_map>

#include "prism/ui/editor_ui.hpp"
#include "ui_common.hpp"

namespace prism::ui {
using namespace uc;

namespace {

constexpr const char* kRegions[] = {"left", "right", "bottom", "float"};
constexpr const char* kPanelPayload = "PRISM_PANEL";
constexpr float kSplit = 5.0f;

bool valid_region(std::string_view r) {
  for (auto* k : kRegions)
    if (r == k) return true;
  return false;
}

Json str_list(std::initializer_list<const char*> l) {
  Json a = Json::array();
  for (auto* s : l) a.push(std::string(s));
  return a;
}

const std::unordered_map<std::string_view, const char*>& english() {
  static const std::unordered_map<std::string_view, const char*> m = {
      {"파일", "File"},
      {"편집", "Edit"},
      {"만들기", "Create"},
      {"화면·빛", "Screen & light"},
      {"하늘", "Sky"},
      {"구름", "Clouds"},
      {"안개", "Fog"},
      {"색 보정", "Color grading"},
      {"색 보정·렌즈", "Color grading & lens"},
      {"후처리 구역", "Post volume"},
      {"후처리 구역 만들기", "Add post volume"},
      {"프로브 GI", "Probe GI"},
      {"프로브 볼륨", "Probe volume"},
      {"날씨 구역", "Weather zone"},
      {"입자 방출기", "Particle emitter"},
      {"불 영역", "Fire area"},
      {"불·폭발·자국", "Fire, explosions & decals"},
      {"폭발", "Explosions"},
      {"자국", "Decals"},
      {"폭발 크기 (m)", "Explosion size (m)"},
      {"3D 커서에서 폭발", "Explode at 3D cursor"},
      {"3D 커서에 자국", "Decal at 3D cursor"},
      {"그을음", "Scorch"},
      {"검댕", "Soot"},
      {"젖은 자국", "Wet"},
      {"금", "Crack"},
      {"낙엽", "Leaves"},
      {"물감", "Paint"},
      {"타는 칸", "Burning cells"},
      {"다 탄 칸", "Burnt cells"},
      {"불 붙이기", "Ignite"},
      {"불 끄기", "Put out"},
      {"불 영역 만들기", "Add fire area"},
      {"모두 지우기", "Clear all"},
      {"불은 바람을 따라 번지고 비에 꺼진다. 불 영역 값은 인스펙터의 불 칸, 렌즈·열 아지랑이·흔들림은 그리기 설정의 색 보정·렌즈 묶음에서 바꾼다",
       "Fire spreads with the wind and goes out in rain. Fire area values are in the inspector's Fire fields; lens, heat haze and shake are in the render settings' Color grading & lens group"},
      {"물", "Water"},
      {"곡선 강", "Curved river"},
      {"바다", "Ocean"},
      {"호수", "Lake"},
      {"강", "River"},
      {"폭포", "Waterfall"},
      {"물 밑", "Underwater"},
      {"유의 파고", "Wave height"},
      {"프로브", "probes"},
      {"굽는 중", "Baking"},
      {"구움", "Baked"},
      {"PBR 그리기에서만 굽는다", "Bakes only in PBR rendering"},
      {"다시 굽기", "Rebake"},
      {"장면을 고친 뒤 눌러 튕긴 빛·가림을 맞춘다. 볼륨 값·위치를 바꾸면 저절로 다시 굽는다", "Press after editing the scene to update bounce light and occlusion. Changing the volume's values or position rebakes on its own"},
      {"켜진 볼륨이 여럿이면 첫째만 쓴다", "With several enabled volumes only the first is used"},
      {"프로브 볼륨이 없어 하늘 환경광만 쓴다", "No probe volume, so only sky ambient light is used"},
      {"프로브 볼륨 만들기", "Add probe volume"},
      {"먹는 구역", "Active volume"},
      {"물리", "Physics"},
      {"애니메이션", "Animation"},
      {"소리", "Sound"},
      {"길 찾기·군중", "Navigation & crowds"},
      {"걸을 수 있는 곳 보이기", "Show walkable area"},
      {"초록 걸을 수 있음, 파랑 차도, 주황 너무 가파름, 빨강 막힘", "Green walkable, blue road, orange too steep, red blocked"},
      {"차로 보이기", "Show lanes"},
      {"3D 뷰에서 차로 고치기", "Edit lanes in the 3D view"},
      {"연결을 누르면 끄고 켠다 (더한 연결은 지운다). 노드에서 노드로 끌면 새 연결 (Shift: 양쪽)", "Click a link to turn it off or on (added links are removed). Drag from node to node to add a link (Shift: both ways)"},
      {"설정 노드가 없어 3D 커서 둘레를 쓴다", "No settings node, so the area around the 3D cursor is used"},
      {"여기에 길 찾기 범위 만들기", "Set navigation area here"},
      {"범위를 3D 커서로", "Move area to 3D cursor"},
      {"모두 다시 만들기", "Rebuild all"},
      {"타일", "Tiles"},
      {"마지막에 다시 잰 타일", "Last rebuilt"},
      {"걸을 수 있음", "Walkable"},
      {"차도", "Road"},
      {"가파름", "Steep"},
      {"막힘", "Blocked"},
      {"차로 연결", "Lane links"},
      {"저절로", "Automatic"},
      {"더함", "Added"},
      {"손질 되돌리기", "Reset edits"},
      {"범위 안에 도로가 없음 (도시 패널에서 도로를 놓는다)", "No roads in the area (place roads in the City panel)"},
      {"사람", "People"},
      {"차", "Cars"},
      {"돌려 보기", "Run"},
      {"사람은 보도(없으면 걸을 수 있는 곳)를, 차는 켜진 차로를 다닌다. 씬은 바뀌지 않는다", "People walk the sidewalks (or the walkable area), cars drive the enabled lanes. The scene is not changed"},
      {"멈추기", "Stop"},
      {"멈춘 차", "stopped"},
      {"도시 땅·도로·건물 쓰기", "Use city ground, roads and buildings"},
      {"범위 가운데 (x, z)", "Area center (x, z)"},
      {"범위 한 변(m)", "Area size (m)"},
      {"칸 크기(m)", "Cell size (m)"},
      {"사람 반지름(m)", "Agent radius (m)"},
      {"사람 키(m)", "Agent height (m)"},
      {"오를 수 있는 기울기(높이/거리)", "Max slope (rise/run)"},
      {"넘는 턱 높이(m)", "Max step (m)"},
      {"소리 장치", "Audio device"},
      {"소리 장치 없음 (웹은 화면을 한 번 누르면 켜진다)", "No audio device (on the web it turns on after your first click)"},
      {"전체 크기", "Master volume"},
      {"소리 놓기", "Place sound"},
      {"3D 커서 자리에 소리를 놓는다. 3D 뷰의 원 손잡이로 들리는 거리를 끈다", "Places a sound at the 3D cursor. Drag the circle handles in the 3D view to set how far it carries"},
      {"모두 재생", "Play all"},
      {"모두 멈춤", "Stop all"},
      {"모든 소리 범위 보이기", "Show all sound ranges"},
      {"씬 소리", "Scene sounds"},
      {"소리가 없음. '소리 놓기'로 만든다", "No sounds. Use 'Place sound'"},
      {"소리를 고르면 값을 고친다", "Select a sound to edit it"},
      {"내장", "Built-in"},
      {"소리 (.wav 또는 내장)", "Sound (.wav or built-in)"},
      {"크기", "Volume"},
      {"다 들리는 거리(m)", "Full volume within (m)"},
      {"안 들리는 거리(m)", "Silent beyond (m)"},
      {"플레이할 때 저절로 재생", "Play automatically on Play"},
      {"채널", " ch"},
      {"소리 파일을 읽지 못함 (.wav 또는 내장 이름)", "Couldn't read the sound (.wav or a built-in name)"},
      {"노드를 고르면 애니메이터를 만든다 (그 노드와 아래 노드가 관절이 된다)", "Select a node to make an animator (it and its children become joints)"},
      {"고른 노드에 애니메이터가 없다", "The selected node has no animator"},
      {"애니메이터 만들기", "Make animator"},
      {"지금 변형을 기본자세로 잡고 빈 클립 하나를 둔다. glTF로 가져온 뼈대·동작은 저절로 애니메이터가 된다", "Takes the current transforms as the rest pose and adds one empty clip. Skeletons and motions imported from glTF become animators on their own"},
      {"재생", "Play"},
      {"처음", "Start"},
      {"되풀이", "Loop"},
      {"클립", "Clip"},
      {"타임라인", "Timeline"},
      {"자동 키", "Auto key"},
      {"켜면 관절을 옮기거나 돌릴 때마다 재생 헤드 자리에 키가 찍힌다", "When on, moving or rotating a joint sets a key at the playhead"},
      {"켜면 3D 뷰에서 손발 끝 관절 점을 끌어 팔꿈치·무릎까지 함께 굽힌다", "When on, dragging an end joint dot in the 3D view bends the elbow or knee with it"},
      {"◆ 키", "◆ Key"},
      {"고른 관절의 지금 위치·회전·크기로 재생 헤드 자리에 키를 찍는다", "Sets a key at the playhead from the selected joints' current position, rotation and scale"},
      {"기본자세 다시 잡기", "Reset rest pose"},
      {"내보내기…", "Export…"},
      {"클립 (끌어서 타임라인에)", "Clips (drag onto the timeline)"},
      {"타임라인 끝에 놓기", "Place at timeline end"},
      {"복사", "Duplicate"},
      {"+ 클립", "+ Clip"},
      {"여기서 재생 범위 시작", "Start play range here"},
      {"여기서 재생 범위 끝", "End play range here"},
      {"재생 범위 없애기", "Clear play range"},
      {"일정하게", "Linear"},
      {"완만-급격-완만", "Ease in-out"},
      {"키 지우기", "Delete key"},
      {"모든 관절", "All joints"},
      {"(뿌리)", "(root)"},
      {"재생 헤드 자리에 이 속성 키를 찍는다", "Set a key for this property at the playhead"},
      {"관절을 고르면 그 관절 키가 따로 보인다", "Select a joint to see its own keys"},
      {"+ 트랙 (놓기)", "+ Track (drop)"},
      {"섞기", "Mix"},
      {"덮기", "Override"},
      {"끄기", "Mute"},
      {"섞기: 기본자세가 아닌 트랙끼리 평균. 덮기: 이 트랙이 쓰는 관절은 이 트랙으로. 끄기: 빼기", "Mix: average tracks that move a joint away from rest. Override: this track wins on joints it moves. Mute: left out"},
      {"타임라인에서 빼기", "Remove from timeline"},
      {"왼쪽 클립을 끌어 줄에 놓는다. 끝끼리 가까우면 붙고, 두 줄에 쌓으면 관절마다 합친다", "Drag a clip from the left onto a row. Ends close together snap, and two stacked rows combine per joint"},
      {"충돌체 선 보이기", "Show colliders"},
      {"static 파랑, dynamic 초록, kinematic 주황. 켠 채 몸체 하나를 고르면 3D 뷰에서 면 손잡이로 충돌체 크기를 끈다", "static blue, dynamic green, kinematic orange. With this on, select one body and drag the face handles in the 3D view to size its collider"},
      {"움직임", "Dynamic"},
      {"스스로", "Kinematic"},
      {"고정", "Static"},
      {"물리 돌려 보기", "Run physics"},
      {"플레이어 없이 몸체만 움직인다. 끝낼 때 결과를 남기거나 처음으로 되돌린다", "Moves bodies without a player. When you finish, keep the result or go back to the start"},
      {"돌리는 중", "Running"},
      {"깨어 있음", "awake"},
      {"잠", "asleep"},
      {"접촉", "contacts"},
      {"계속", "Resume"},
      {"한 프레임", "One frame"},
      {"결과 남기기", "Keep result"},
      {"노드를 고르면 몸체와 충돌체를 고친다", "Select a node to edit its body and collider"},
      {"개 (첫 노드 값을 보이고 모두 바꾼다)", " (showing the first node, edits apply to all)"},
      {"몸체", "Body"},
      {"몸체 없음", "No body"},
      {"스스로 움직임", "Kinematic"},
      {"몸체가 없는 메시는 움직이지 않는 벽·바닥으로 친다", "A mesh without a body counts as a fixed wall or floor"},
      {"충돌체", "Collider"},
      {"볼록", "Convex"},
      {" (메시에서 저절로)", " (measured from the mesh)"},
      {"메시를 감싸는 상자·구, 메시 점의 볼록 껍질, 삼각형 그대로(움직이지 않는 몸체만, 움직이면 볼록)", "Box or sphere around the mesh, convex hull of its points, or the triangles as they are (fixed bodies only; moving ones use the hull)"},
      {"충돌체 떼기 (저절로 재기)", "Remove collider (measure automatically)"},
      {"종류 (움직임·고정·스스로 움직임)", "Type (dynamic, static, kinematic)"},
      {"무게 (kg)", "Mass (kg)"},
      {"마찰", "Friction"},
      {"튀기", "Bounce"},
      {"중력 배율", "Gravity scale"},
      {"처음 속도 (m/s)", "Start velocity (m/s)"},
      {"처음 돌기 (도/s)", "Start spin (deg/s)"},
      {"모양 (상자·구·볼록·메시)", "Shape (box, sphere, convex, mesh)"},
      {"가운데 (노드 안)", "Center (node space)"},
      {"상자 크기 (노드 안)", "Box size (node space)"},
      {"구 반지름 (노드 안)", "Sphere radius (node space)"},
      {"물리 충돌체 선을 보이고, 고른 몸체의 충돌체 크기 손잡이를 준다", "Shows physics collider lines and size handles for the selected body"},
      {"카메라가 들어간 구역이 없어 아래 장면 값을 쓴다", "camera is in no volume; scene values below apply"},
      {"공기 원근이 먼 곳을 하늘빛으로 바래게 한다", "Aerial perspective fades distant things to sky color"},
      {"보기", "View"},
      {"도구", "Tools"},
      {"도움말", "Help"},
      {"아웃라이너", "Outliner"},
      {"인스펙터", "Inspector"},
      {"기록", "History"},
      {"알림", "Log"},
      {"플러그인", "Plugins"},
      {"설정", "Settings"},
      {"도시", "City"},
      {"조명", "Lighting"},
      {"새 씬...", "New scene..."},
      {"상자", "Box"},
      {"구", "Sphere"},
      {"원기둥", "Cylinder"},
      {"판", "Plane"},
      {"원뿔", "Cone"},
      {"계단", "Stairs"},
      {"경사로", "Ramp"},
      {"회색 블록", "Gray block"},
      {"광원", "Light"},
      {"새 광원", "New light"},
      {"점", "Point"},
      {"스포트", "Spot"},
      {"방향(해)", "Directional (sun)"},
      {"사각 면광", "Rect area"},
      {"원판 면광", "Disk area"},
      {"하늘", "Sky"},
      {"씬 광원", "Scene lights"},
      {"한 프레임 최대", "max per frame"},
      {"광원이 없음. 위에서 만들거나 '만들기 > 광원'", "No lights. Create one above or with Create > Light"},
      {"이름", "Name"},
      {"종류", "Type"},
      {"세기", "Intensity"},
      {"색", "Color"},
      {"켜기", "On"},
      {"개 (첫 광원 값을 보이고 모두 바꾼다)", " (showing the first light, edits apply to all)"},
      {"lm 루멘(전체 빛), cd 칸델라(한 방향 세기), lux 럭스(1 m 떨어진 면의 밝기, 해는 이것)", "lm lumen (total light), cd candela (intensity in one direction), lux (illuminance at 1 m; use for the sun)"},
      {"1900 촛불 · 3000 전구 · 5500 한낮 · 6500 흐린 하늘 · 10000 파란 하늘", "1900 candle · 3000 bulb · 5500 noon · 6500 overcast · 10000 blue sky"},
      {"비추는 쪽", "Aim"},
      {"비스듬히", "Slanted"},
      {"앞(-Z)", "Front (-Z)"},
      {"뒤(+Z)", "Back (+Z)"},
      {"3D 커서로", "At 3D cursor"},
      {"3D 뷰에서는 화살표 끝을 끌어 돌린다. 범위 점과 원뿔 점도 끌 수 있다", "In the 3D view, drag the arrow tip to aim. The range dot and cone dot can be dragged too"},
      {"그림자를 드리우는 방향 광원 가운데 가장 센 하나가 해 대신 단계 그림자를 맡는다", "The strongest shadow-casting directional light takes over the cascaded shadows from the sun"},
      {"그림자를 드리우는 광원 가운데 가깝고 센 것부터 정한 수만큼 그린다", "Shadows are drawn for the nearest and brightest shadow-casting lights, up to the set count"},
      {"해와 달", "Sun and moon"},
      {"높이", "Elevation"},
      {"방위", "Azimuth"},
      {"낮: 해가 비춤", "Day: sunlight"},
      {"해 질 녘: 노을", "Dusk: sunset glow"},
      {"밤: 달빛", "Night: moonlight"},
      {"판을 끌어 해를 옮긴다 (안쪽 원 밖은 밤)", "Drag on the dial to move the sun (outside the inner circle is night)"},
      {"해 그림자", "Sun shadows"},
      {"그림자 해상도(단계 한 칸, px)", "Shadow resolution (per cascade, px)"},
      {"그림자 단계 수", "Shadow cascades"},
      {"단계 나누기 (0 고르게, 1 가까이 촘촘)", "Cascade split (0 even, 1 dense near)"},
      {"그림자 진하기", "Shadow strength"},
      {"도시 가로등", "City streetlights"},
      {"등", "lamps"},
      {"색온도로 색 정하기", "Color from temperature"},
      {"색온도(K)", "Temperature (K)"},
      {"세기 단위 (루멘, 칸델라, 럭스)", "Unit (lumen, candela, lux)"},
      {"닿는 거리(m)", "Range (m)"},
      {"스포트 바깥 각(도)", "Spot outer angle (°)"},
      {"스포트 안쪽 각(도)", "Spot inner angle (°)"},
      {"면광 가로 (원판은 지름, m)", "Area width (disk diameter, m)"},
      {"면광 세로(m)", "Area height (m)"},
      {"그림자 드리우기", "Cast shadow"},
      {"그림자 해상도", "Shadow resolution"},
      {"그림자 거리(m)", "Shadow distance (m)"},
      {"도시 가로등 모두 켜기", "All city streetlights on"},
      {"가로등 하나 밝기(lm)", "Brightness per lamp (lm)"},
      {"가로등 색온도(K)", "Streetlight temperature (K)"},
      {"카메라", "Camera"},
      {"파일에서 가져오기...", "Import from file..."},
      {"메시", "Mesh"},
      {"요소 편집 (점·선·면)", "Edit elements (vertex, edge, face)"},
      {"떨어진 덩어리로 나누기", "Separate loose parts"},
      {"재질별로 나누기", "Separate by material"},
      {"하나로 합치기", "Merge into one"},
      {"합친 것 풀기", "Unmerge"},
      {"셀·재질로 묶기...", "Batch by cell and material..."},
      {"법선 뒤집기", "Flip normals"},
      {"메시 정보", "Mesh info"},
      {"곡선", "Curve"}, {"데칼", "Decal"},
      {"3D 뷰의 물체에 끌어 놓으면 입힌다 (Alt: 면 하나만, Shift: 데칼로 붙이기)", "Drag onto an object in the 3D view to apply (Alt: one face, Shift: stick as a decal)"},
      {"배치", "Arrange"},
      {"오토 레이아웃으로 묶기", "Group as auto layout"},
      {"배열 만들기", "Make array"},
      {"줄로 복제...", "Linear array..."},
      {"격자로 복제...", "Grid array..."},
      {"둥글게 복제...", "Radial array..."},
      {"곡선 따라 놓기...", "Along curve..."},
      {"영역에 흩뿌리기...", "Scatter in area..."},
      {"배열 다시 만들기", "Rebuild array"},
      {"규칙 굽기 (보통 노드로)", "Bake rule (plain nodes)"},
      {"맞추기", "Align"},
      {"작은 쪽", "min"},
      {"가운데", "center"},
      {"큰 쪽", "max"},
      {"자세히...", "More..."},
      {"간격 똑같이", "Distribute"},
      {" 축", " axis"},
      {"간격을 숫자로...", "Exact gap..."},
      {"거울 복사", "Mirror copy"},
      {"같은 자리 교체...", "Replace in place..."},
      {"프리팹", "Prefab"}, {"고른 것을 프리팹으로...", "Make prefab from selection..."}, {"원본에 반영", "Apply to prefab"},
      {"원본대로 되돌리기", "Revert to prefab"}, {"프리팹 풀기", "Unpack prefab"}, {"에셋 브라우저", "Asset browser"},
      {"재질 라이브러리", "Material library"}, {"재질 라이브러리 (온라인)", "Material library (online)"},
      {"모든 분류", "All categories"}, {"개 · CC0 (Poly Haven)", "materials · CC0 (Poly Haven)"},
      {"재질 라이브러리를 쓸 수 없음", "Material library unavailable"}, {"목록을 받는 중...", "Downloading list..."},
      {"다시 시도", "Retry"}, {"받는 중", "Downloading"},
      {"누르면 원본(1K)을 받아 재질로 만든다", "Click to download the 1K maps and make a material"},
      {"누르면 재질 패널에서 연다", "Click to open in the material panel"},
      {"에셋", "Assets"}, {"찾기", "Search"}, {"모두", "All"}, {"새 폴더", "New folder"},
      {"새로 고침", "Refresh"}, {"프리팹 만들기", "Make prefab"}, {"폴더 이름", "Folder name"},
      {"작업 폴더가 없어 메모리 안의 에셋만 보임", "No work folder: showing in-memory assets only"},
      {"모든 에셋", "All assets"}, {"(맨 위)", "(top)"}, {"가운데에 놓기", "Place at center"},
      {"폴더로 옮기기", "Move to folder"}, {"쓰는 곳 찾기", "Find usages"},
      {"삼각형", "triangles"}, {"노드", "nodes"},
      {"에셋이 없음. 모델을 가져오거나 고른 것을 프리팹으로 만든다", "No assets. Import a model or make a prefab from the selection"},
      {"바꾸기", "Rename"}, {"취소", "Cancel"}, {"쓰는 곳", "Used by"}, {"프리팹 안", "Inside prefab"},
      {"쓰는 곳이 없음", "Not used anywhere"}, {"프리팹 복사본", "Prefab instance"}, {"덮어쓴 칸", "overrides"},
      {"원본대로", "Revert all"}, {"풀기", "Unpack"}, {"프리팹 원본을 찾지 못함", "Prefab source not found"},
      {"원본 값으로", "Revert to prefab value"},
      {"도시 편집", "City"}, {"도시 도구", "City tools"}, {"검사", "Checks"}, {"손으로 고친 것", "Hand edits"},
      {"지형", "Terrain"}, {"붓", "Brush"}, {"반경", "Radius"}, {"한 획 높이", "Stroke height"}, {"붓 세기", "Strength"},
      {"길 폭", "Path width"}, {"깎는 비탈", "Cut slope"}, {"메우는 비탈", "Fill slope"},
      {"3D 뷰에서 끌거나(붓) 점을 찍고 Enter(길)", "Drag in the 3D view (brush) or click points and press Enter (path)"},
      {"높이 지도", "Heightmap"}, {"높이 지도 가져오기", "Import heightmap"}, {"지형 편집", "Terrain edits"},
      {"땅 층", "Ground layer"}, {"심을 것", "Plant"}, {"놓을 것", "Place"}, {"밀도", "Density"}, {"지우개", "Eraser"},
      {"월드", "World"}, {"셀", "Cell"}, {"원점 셀", "Origin cell"}, {"옮김", "moves"}, {"정밀도", "precision"}, {"올린 셀", "Loaded cells"},
      {"기다림", "Queued"}, {"폴리곤", "Polygons"}, {"내림", "Unloaded"}, {"불러옴", "Loaded"}, {"예산 넘음", "Over budget"},
      {"사람이 내림", "Unloaded by hand"}, {"스트리밍 설정", "Streaming settings"}, {"일하는 셀", "Working cells"},
      {"고른 것이 든 셀만", "Only cells with the selection"}, {"일하는 셀 풀기", "Release working cells"},
      {"멀리 셀 합친 메시", "Merged meshes for far cells"}, {"합친 메시 만들기", "Build merged meshes"},
      {"합친 메시 지우기", "Clear merged meshes"}, {"만든 셀", "Built cells"}, {"지금 그림", "drawn now"},
      {"아직 만들지 않음", "Not built yet"}, {"합친 메시", "Merged mesh"}, {" (낡음)", " (stale)"}, {" (그리는 중)", " (drawn)"},
      {"셀이 바뀌어 합친 메시가 낡았다 (원래 메시로 그린다). 다시 만들면 된다.",
       "cells changed, so their merged meshes are stale (original meshes are drawn). Build again to refresh."},
      {"셀마다 도시와 메시 노드를 한데 모아 줄인 것(LOD 1)과 기둥 임포스터(LOD 2)를 만든다. 멀리 있는 셀은 이것으로 그린다.",
       "Builds, per cell, a merged and simplified mesh of the city and mesh nodes (LOD 1) and a column impostor (LOD 2). Far cells are drawn with these."},
      {"누르면 내리기·올리기, Shift+누르기는 일하는 셀에 넣고 빼기", "Click to unload or load, Shift+click to add or remove a working cell"},
      {"편집 원점에서 먼 셀이 있어 정점 위치가 1mm보다 거칠다. 그 셀을 내리거나 내용을 원점 가까이로 옮긴다.",
       "Some cells are far from the edit origin, so vertex positions are coarser than 1 mm. Unload them or move the content closer."},
      {"노드 id", "Node id"}, {"고른 것으로", "Use selection"}, {" (상한에 닿음)", " (limit reached)"}, {"풀", "Grass"}, {"나무", "Trees"},
      {"가져오기", "Import"}, {"구역 규칙", "Zone rules"}, {"도로 따라 소품", "Props along roads"},
      {"성능", "Performance"}, {"셰이더", "Shaders"}, {"셰이더 오류", "shader error"}, {"예산", "Budget"}, {" · 예산을 넘음", " · over budget"},
      {"그리기 설정", "Rendering"}, {"품질", "Quality"}, {"낮음", "Low"}, {"보통", "Medium"}, {"높음", "High"}, {"웹", "Web"},
      {"낮음은 예전 모습(톤매핑 없이)과 반 해상도, 웹은 브라우저에 맞춘 가벼운 단계",
       "Low keeps the classic look (no tonemapping) at half resolution; Web is a light profile for browsers"},
      {"내부 해상도", "Internal resolution"}, {"예전 모습", "classic"}, {"켬", "on"}, {"끔", "off"},
      {"블룸 단계", "bloom levels"}, {"품질 단계가 바꿈", "changed by quality"}, {"모두 기본값", "All defaults"},
      {"그리기 경로 (예전 모습, PBR)", "Render path (classic, PBR)"}, {"톤매핑 방법 (ACES, AgX, 중립, Reinhard, 끔)", "Tonemapping (ACES, AgX, neutral, Reinhard, off)"},
      {"노출 보정(EV)", "Exposure compensation (EV)"}, {"자동 노출", "Auto exposure"},
      {"자동 노출이 맞출 중간 회색", "Auto exposure key (middle gray)"},
      {"자동 노출 범위: 가장 어둡게(EV)", "Auto exposure min (EV)"}, {"자동 노출 범위: 가장 밝게(EV)", "Auto exposure max (EV)"},
      {"밝아질 때 적응 속도(초당)", "Adapt speed brighter (/s)"}, {"어두워질 때 적응 속도(초당)", "Adapt speed darker (/s)"},
      {"블룸 세기 (0이면 끔)", "Bloom strength (0 = off)"}, {"블룸 퍼짐", "Bloom radius"},
      {"FXAA 계단 줄이기", "FXAA anti-aliasing"}, {"TAA 시간 계단 줄이기 (원근만)", "TAA (perspective only)"},
      {"TAA 이전 프레임 비율", "TAA history weight"}, {"후처리 보기 (최종, HDR, 블룸만, 휘도)", "Post view (final, HDR, bloom, luminance)"},
      {"해 높이(도, 0 아래는 밤: 달이 뜬다)", "Sun elevation (deg, below 0 is night: the moon rises)"}, {"해 방위(도)", "Sun azimuth (deg)"}, {"해 세기", "Sun intensity"},
      {"해 크기 (1이 진짜 크기)", "Sun size (1 is true size)"}, {"달 크기 (1이 진짜 크기)", "Moon size (1 is true size)"},
      {"스타버스트 (해에서 뻗는 빛 갈래)", "Starburst (rays from the sun)"},
      {"조리개 날 수 (짝수면 갈래가 그만큼, 홀수면 두 배)", "Aperture blades (even: that many rays, odd: twice)"},
      {"하늘 환경광 세기", "Sky light intensity"},
      {"GPU 패스 시간", "GPU pass times"}, {"이 장치는 GPU 시간을 재지 못함", "This device can't measure GPU time"},
      {"플러그인별 시간", "Time per plugin"}, {"명령", "Commands"}, {"메시지", "Messages"},
      {"누적 0으로", "Reset totals"}, {"아직 잰 값이 없음", "Nothing measured yet"},
      {"아직 그린 프레임이 없음", "No frames drawn yet"}, {"평균", "avg"}, {"최대", "max"},
      {"예산을 넘은 프레임", "frames over budget"}, {"예산(ms)", "Budget (ms)"},
      {"메모리와 예산", "Memory and budgets"}, {"재질 그림", "Material textures"}, {"메시 (노드·도시·합친 것)", "Meshes (nodes, city, HLOD)"},
      {"그림 수", "textures"}, {"노드 메시", "node meshes"}, {"메시 에셋", "mesh assets"}, {"예산(MB)", "Budget (MB)"},
      {"예산을 넘으면 알리기", "Warn when over budget"}, {"내용 있는 셀", "cells with content"}, {"비행 기록", "Flythrough"},
      {"컬링 (시험/시야 밖/가려짐)", "Culling (tested/frustum/occluded)"}, {"가리개", "occluders"}, {"꺼짐", "off"},
      {"책갈피 순서", "Bookmarks in order"}, {"한 바퀴", "Orbit once"}, {"초", "s"}, {"시작", "Start"}, {"멈춤", "Stop"},
      {"프레임", "frames"}, {"메모리", "memory"},
      {"3D 뷰에 통계 겹쳐 보이기", "Show stats over the 3D view"}, {"프레임 제한 풀기 (최대 FPS)", "Uncap the frame rate (max FPS)"}, {"그리기 호출", "Draw calls"}, {"정점", "Vertices"},
      {"노드 (그림/모두)", "Nodes (drawn/all)"}, {"3D 뷰 크기", "3D view size"}, {"셰이딩한 광원 (칠함/켜짐)", "Shaded lights (drawn/on)"}, {"광원 그림자 (광원/그린 수)", "Light shadows (lights/draws)"}, {"그림자 (단계/그린 수)", "Shadows (cascades/draws)"}, {"없음", "none"}, {"그리기", "draws"},
      {"등록된 셰이더가 없음", "No shaders registered"}, {"컴파일", "Compiler"}, {"WGSL 그대로 (웹)", "WGSL as is (web)"},
      {"오류", "error"}, {"고친 판", "edited"}, {"검사 중", "checking"}, {"빌드 판", "built-in"}, {"줄", " line"},
      {"칸", " col"}, {"이 파일을 다른 편집기로 고쳐도 저장하면 바로 다시 불러온다",
                     "You can edit this file in another editor too; saving reloads it at once"},
      {"작업 폴더가 없어 고친 셰이더를 둘 곳이 없음", "No work folder to keep edited shaders"},
      {"저장하고 다시 불러오기", "Save and reload"}, {"파일에서 다시 읽기", "Reload from file"},
      {"빌드 판으로 되돌리기", "Revert to built-in"}, {"저장 안 됨", "Unsaved"},
      {"앞의 판으로 그리는 중. 눌러서 고치기", "Drawing with the previous version. Click to fix"},
      {"프리팹 원본과 다르게 바꾼 칸. 오른쪽 클릭으로 원본 값으로 되돌린다", "Overridden from the prefab. Right-click to revert"},
      {"내보내기...", "Export..."},
      {"가져오기...", "Import..."},
      {"열기...", "Open..."},
      {"저장", "Save"},
      {"다른 이름으로 저장...", "Save as..."},
      {"씬 복제", "Duplicate scene"},
      {"지난 작업 복구", "Recover last work"},
      {"지금 자동 저장", "Autosave now"},
      {"패널", "Panels"},
      {"배치", "Layout"},
      {"지금 배치를 새 이름으로...", "Save layout as..."},
      {"이 배치를 처음대로", "Reset this layout"},
      {"상태 막대", "Status bar"},
      {"아래 패널", "Bottom panels"},
      {"플러그인 패널", "Plugin panels"},
      {"왼쪽에 붙이기", "Dock left"},
      {"오른쪽에 붙이기", "Dock right"},
      {"아래에 붙이기", "Dock bottom"},
      {"떼어 띄우기", "Float"},
      {"닫기", "Close"},
      {"이 패널의 도움말", "Help for this panel"},
      {"찾기: 이름, t:종류, tag:태그, mat:재질", "Find: name, t:type, tag:, mat:"},
      {"셀로 묶기", "By cell"},
      {"레이어", "Layers"},
      {"새 레이어 이름", "New layer name"},
      {"더하기", "Add"},
      {"노드가 없음. 만들기 메뉴나 Ctrl+K", "No nodes. Create menu or Ctrl+K"},
      {"맞는 노드가 없음", "No matching nodes"},
      {"지난번에 저장하지 않고 끝난 작업이 있습니다. 다시 열까요?", "Unsaved work from last time was found. Reopen it?"},
      {"복구", "Recover"},
      {"버리기", "Discard"},
      {"나중에", "Later"},
      {"실행", "Run"},
      {"결과", "Result"},
      {"여기에 놓기", "Drop here"},
      {"왼쪽", "Left"},
      {"오른쪽", "Right"},
      {"아래", "Bottom"},
      {"띄우기", "Float"},
      {"고른 것을 이 레이어로", "Move selection here"},
      {"이 레이어 노드 고르기", "Select nodes in layer"},
      {"이름 바꾸기", "Rename"},
      {"지우기", "Delete"},
      {"모든 명령 문서", "All commands"},
      {"MCP 도구 문서와 같은 글", "Same text as MCP tool docs"},
      {"빈 노드", "Empty node"},
      {"이름과 함께 만들기...", "Create with name..."},
      {"설정·단축키", "Settings & keys"},
      {"되돌리기", "Undo"},
      {"다시 하기", "Redo"},
      {"고른 것이 없음", "Nothing selected"},
  };
  return m;
}

// 패널 자리 이름 (배치 JSON의 칸)
const char* region_title(const std::string& r) {
  if (r == "left") return "왼쪽";
  if (r == "right") return "오른쪽";
  if (r == "bottom") return "아래";
  return "띄우기";
}

}  // namespace

// ---------------------------------------------------------------- 말·모양

const char* EditorUi::tr(const char* ko) const {
  if (!english_ || !ko) return ko;
  auto it = english().find(ko);
  return it == english().end() ? ko : it->second;
}

namespace {
ImVec4 hex(uint32_t rgb, float a = 1.0f) {
  return {float((rgb >> 16) & 255) / 255.0f, float((rgb >> 8) & 255) / 255.0f, float(rgb & 255) / 255.0f, a};
}
}  // namespace

// tokens.css와 같은 값 (바깥 에디터와 3D 뷰 위 창이 한 모양으로 보이게). 값을 바꾸면 두 곳을 같이 바꾼다.
void EditorUi::apply_prism_colors(ImGuiStyle& s) {
  ImVec4* c = s.Colors;
  c[ImGuiCol_Text] = hex(0xe6e7ea);
  c[ImGuiCol_TextDisabled] = hex(0x8b8f98);
  c[ImGuiCol_WindowBg] = hex(0x222328, 0.96f);
  c[ImGuiCol_PopupBg] = hex(0x26272d, 0.98f);
  c[ImGuiCol_ChildBg] = hex(0x000000, 0.0f);
  c[ImGuiCol_Border] = hex(0x34363d);
  c[ImGuiCol_BorderShadow] = hex(0x000000, 0.0f);
  c[ImGuiCol_FrameBg] = hex(0x17181b);
  c[ImGuiCol_FrameBgHovered] = hex(0x1d1e22);
  c[ImGuiCol_FrameBgActive] = hex(0x1d1e22);
  c[ImGuiCol_TitleBg] = hex(0x1b1c20);
  c[ImGuiCol_TitleBgActive] = hex(0x1b1c20);
  c[ImGuiCol_MenuBarBg] = hex(0x1b1c20);
  c[ImGuiCol_ScrollbarBg] = hex(0x000000, 0.0f);
  c[ImGuiCol_ScrollbarGrab] = hex(0x3a3c44);
  c[ImGuiCol_ScrollbarGrabHovered] = hex(0x4a4d57);
  c[ImGuiCol_ScrollbarGrabActive] = hex(0x5a5e6a);
  c[ImGuiCol_CheckMark] = hex(0x7b93ff);
  c[ImGuiCol_SliderGrab] = hex(0x7b93ff);
  c[ImGuiCol_SliderGrabActive] = hex(0x96a9ff);
  c[ImGuiCol_Button] = hex(0x2e3036);
  c[ImGuiCol_ButtonHovered] = hex(0x383a42);
  c[ImGuiCol_ButtonActive] = hex(0x3d4a7a);
  c[ImGuiCol_Header] = hex(0x7b93ff, 0.22f);
  c[ImGuiCol_HeaderHovered] = hex(0x383a42);
  c[ImGuiCol_HeaderActive] = hex(0x7b93ff, 0.32f);
  c[ImGuiCol_Separator] = hex(0x34363d);
  c[ImGuiCol_SeparatorHovered] = hex(0x7b93ff);
  c[ImGuiCol_SeparatorActive] = hex(0x7b93ff);
  c[ImGuiCol_ResizeGrip] = hex(0x000000, 0.0f);
  c[ImGuiCol_Tab] = hex(0x1b1c20);
  c[ImGuiCol_TabHovered] = hex(0x2a2b31);
  c[ImGuiCol_TextSelectedBg] = hex(0x7b93ff, 0.35f);
  c[ImGuiCol_ModalWindowDimBg] = hex(0x000000, 0.45f);
  s.WindowRounding = 6.0f;
  s.PopupRounding = 6.0f;
  s.FrameRounding = 4.0f;
  s.GrabRounding = 4.0f;
  s.ScrollbarRounding = 4.0f;
  s.WindowBorderSize = 1.0f;
  s.PopupBorderSize = 1.0f;
  s.FrameBorderSize = 0.0f;
  s.ScrollbarSize = 8.0f;
  s.WindowPadding = {10.0f, 8.0f};
  s.FramePadding = {8.0f, 4.0f};
  s.ItemSpacing = {6.0f, 6.0f};
}

void EditorUi::apply_style() {
  // 바깥 HTML 에디터 안에서는 그 화면 색(editor-app/src/app/theme/tokens.css)에 맞춘 "prism" 모양을 쓴다
  const std::string theme = host_mode ? std::string("prism") : ed_.settings().str("theme", "dark");
  const double scale = std::clamp(ed_.settings().num("ui_scale", 1.0), 0.5, 3.0);
  english_ = ed_.settings().str("language", "ko") == "en";
  if (!style_ready_) {
    // 처음 본 모양(앱이 고친 둥글기·두께, 앱이 맞춘 배율)을 바탕으로 삼는다
    base_style_ = ImGui::GetStyle();
    base_scale_ = scale;
    style_ready_ = true;
    style_theme_ = theme;
    style_scale_ = scale;
    if (theme == "dark") return;
  }
  if (theme == style_theme_ && scale == style_scale_) return;
  style_theme_ = theme;
  style_scale_ = scale;
  ImGuiStyle s = base_style_;
  if (theme == "light") ImGui::StyleColorsLight(&s);
  else if (theme == "classic") ImGui::StyleColorsClassic(&s);
  else ImGui::StyleColorsDark(&s);
  s.Colors[ImGuiCol_WindowBg].w = theme == "light" ? 0.98f : 0.96f;
  if (theme == "prism") apply_prism_colors(s);
  const float k = float(scale / base_scale_);
  if (std::fabs(k - 1.0f) > 1e-3f) s.ScaleAllSizes(k);
#if IMGUI_VERSION_NUM >= 19200
  s.FontScaleMain = k;
#else
  ImGui::GetIO().FontGlobalScale = k;
#endif
  ImGui::GetStyle() = s;
}

// ---------------------------------------------------------------- 패널 등록

void EditorUi::register_panels() {
  add_panel({"outliner", "아웃라이너", {"scene", "outliner", "layer", "selection", "file"}, "", "", [this] { draw_outliner(); }});
  add_panel({"inspector", "인스펙터", {"inspector", "component", "transform"}, "", "", [this] { draw_inspector(); }});
  add_panel({"history", "기록", {"edit"}, "", "", [this] { draw_history(); }});
  add_panel({"log", "알림", {"log", "status"}, "", "", [this] { draw_log(); }});
  add_panel({"mcp", "MCP", {"mcp"}, "", "", [this] { draw_mcp(); }});
  add_panel({"plugins", "플러그인", {"plugin"}, "", "", [this] { draw_plugins(); }});
  add_panel({"help", "도움말", {"help"}, "", "", [this] { draw_help(); }});
  add_panel({"assets", "에셋", {"asset"}, "", "", [this] { draw_assets(); }});
  add_panel({"material", "재질", {"material"}, "", "", [this] { draw_material(); }});
  add_panel({"texlib", "재질 라이브러리", {"texlib"}, "prism.texlib", "", [this] { draw_texlib(); }});
  add_panel({"light", "광원", {"light"}, "", "", [this] { draw_light(); }});
  add_panel({"physics", "물리", {"physics"}, "", "", [this] { draw_physics(); }});
  add_panel({"anim", "애니메이션", {"anim"}, "prism.anim", "", [this] { draw_anim(); }});
  add_panel({"audio", "소리", {"audio"}, "prism.audio", "", [this] { draw_audio(); }});
  add_panel({"nav", "길 찾기·군중", {"nav"}, "prism.nav", "", [this] { draw_nav(); }});
  add_panel({"perf", "성능", {"view"}, "", "", [this] { draw_perf(); }});
  add_panel({"render", "그리기 설정", {"render"}, "", "", [this] { draw_render(); }});
  add_panel({"city", "도시 편집", {"city"}, "", "", [this] { draw_city(); }});
  add_panel({"world", "월드", {"world"}, "", "", [this] { draw_world(); }});
  add_panel({"shaders", "셰이더", {"shader"}, "", "", [this] { draw_shaders(); }});
  add_panel({"settings", "설정", {"settings", "ui", "view"}, "", "", [this] { draw_settings(); }});
}

void EditorUi::add_panel(Panel p) {
  for (auto& q : panel_list_)
    if (q.id == p.id) {
      q = std::move(p);
      return;
    }
  if (!panels_.count(p.id)) panels_[p.id] = false;
  panel_list_.push_back(std::move(p));
}

std::vector<std::string> EditorUi::panel_ids() const {
  std::vector<std::string> out;
  for (auto& p : panel_list_) out.push_back(p.id);
  return out;
}

const EditorUi::Panel* EditorUi::panel(std::string_view id) const {
  for (auto& p : panel_list_)
    if (p.id == id) return &p;
  return nullptr;
}

// 플러그인 명령 가운데 스키마에 x-panel이 있는 것은 패널이 된다 (보기 > 플러그인 패널)
void EditorUi::sync_plugin_panels() {
  const uint64_t rev = ed_.kernel().commands().revision();
  if (rev == plugin_panels_seen_) return;
  plugin_panels_seen_ = rev;
  std::set<std::string> live;
  for (auto& m : ed_.commands()) {
    const Json& xp = m.schema["x-panel"];
    if (!(xp.is_str() || (xp.is_bool() && xp.as_bool()))) continue;
    const std::string id = "cmd:" + m.name;
    live.insert(id);
    Panel p;
    p.id = id;
    p.title = xp.is_str() && !xp.as_str().empty() ? xp.as_str() : m.title;
    p.plugin = m.plugin;
    p.command = m.name;
    if (!m.group.empty()) p.groups = {m.group};
    add_panel(std::move(p));
  }
  std::erase_if(panel_list_, [&](const Panel& p) { return p.id.rfind("cmd:", 0) == 0 && !live.count(p.id); });
}

// ---------------------------------------------------------------- 보이기·옮기기

void EditorUi::show_panel(std::string_view name, bool shown) {
  if (name == "status") {
    panels_["status"] = shown;
    return;
  }
  if (name == "bottom") {
    // 아래 자리의 모든 패널 (예전 이름)
    for (auto& id : regions_["bottom"]) panels_[id] = shown;
    store_layout();
    return;
  }
  if (!panel(name)) return;
  const std::string id(name);
  bool placed = false;
  for (auto& [r, list] : regions_) placed = placed || std::find(list.begin(), list.end(), id) != list.end();
  if (shown && !placed) {
    // 처음 보이는 패널: 기본 배치의 자리, 없으면(플러그인 패널) 오른쪽
    std::string where = id == "anim" ? "bottom" : "right";  // 타임라인은 넓은 아래 자리
    Json def = builtin_layout("편집");
    for (auto* r : kRegions)
      for (auto& x : items(def[r]))
        if (x.is_str() && x.as_str() == id) where = r;
    regions_[where].push_back(id);
  }
  panels_[id] = shown;
  if (shown) {
    if (auto r = panel_region(id); !r.empty()) region_tab_[r] = id;
    select_tab_.insert(id);
  }
  store_layout();
}

bool EditorUi::panel_shown(std::string_view name) const {
  if (name == "bottom") return shown_in("bottom");
  auto it = panels_.find(name);
  if (it == panels_.end() || !it->second) return false;
  if (name == "status") return true;
  for (auto& [r, list] : regions_)
    if (std::find(list.begin(), list.end(), name) != list.end()) return true;
  return false;
}

bool EditorUi::shown_in(const std::string& region) const {
  auto it = regions_.find(region);
  if (it == regions_.end()) return false;
  for (auto& id : it->second) {
    auto p = panels_.find(id);
    if (p != panels_.end() && p->second && panel(id)) return true;
  }
  return false;
}

std::string EditorUi::panel_region(std::string_view id) const {
  auto it = panels_.find(id);
  if (it == panels_.end() || !it->second) return {};
  for (auto& [r, list] : regions_)
    if (std::find(list.begin(), list.end(), id) != list.end()) return r;
  return {};
}

bool EditorUi::move_panel(std::string_view id, std::string_view region, int index) {
  if (!panel(id) || !valid_region(region)) return false;
  const std::string sid(id), sr(region);
  for (auto& [r, list] : regions_) std::erase(list, sid);
  auto& list = regions_[sr];
  if (index < 0 || size_t(index) > list.size()) list.push_back(sid);
  else list.insert(list.begin() + index, sid);
  panels_[sid] = true;
  region_tab_[sr] = sid;
  select_tab_.insert(sid);
  focus_request_ = sid;
  store_layout();
  return true;
}

void EditorUi::focus_panel(std::string_view id) {
  if (id == "view") {
    focused_ = "view";
    ImGui::SetWindowFocus(nullptr);
    return;
  }
  if (!panel_shown(id)) show_panel(id, true);
  const std::string r = panel_region(id);
  if (r.empty()) return;
  region_tab_[r] = std::string(id);
  select_tab_.insert(std::string(id));
  focus_request_ = std::string(id);
  focused_ = std::string(id);
}

void EditorUi::focus_next(bool back) {
  // 보이는 패널: 왼쪽, 3D 뷰, 오른쪽, 아래, 띄운 것 순서. 같은 자리의 탭도 하나씩.
  std::vector<std::string> order;
  auto add_region = [&](const char* r) {
    auto it = regions_.find(r);
    if (it == regions_.end()) return;
    for (auto& id : it->second)
      if (panel_shown(id) && panel(id)) order.push_back(id);
  };
  add_region("left");
  order.push_back("view");
  add_region("right");
  add_region("bottom");
  add_region("float");
  auto it = std::find(order.begin(), order.end(), focused_);
  size_t i = it == order.end() ? 0 : size_t(it - order.begin());
  if (it != order.end()) i = back ? (i + order.size() - 1) % order.size() : (i + 1) % order.size();
  focus_panel(order[i]);
}

// ---------------------------------------------------------------- 배치

Json EditorUi::builtin_layout(std::string_view name) {
  Json l = Json::object();
  if (name == "도시") {
    l.set("left", str_list({"outliner"}));
    l.set("right", str_list({"city", "inspector", "plugins"}));
    l.set("bottom", str_list({"log", "assets", "history", "perf", "mcp", "help", "settings"}));
    l.set("left_w", 300.0);
    l.set("right_w", 360.0);
    l.set("bottom_h", 200.0);
  } else if (name == "조명") {
    l.set("left", str_list({"outliner"}));
    l.set("right", str_list({"inspector", "settings"}));
    l.set("bottom", str_list({"history", "log", "mcp", "plugins", "help"}));
    l.set("left_w", 240.0);
    l.set("right_w", 380.0);
    l.set("bottom_h", 180.0);
  } else if (name == "애니메이션") {
    l.set("left", str_list({"outliner"}));
    l.set("right", str_list({"inspector", "plugins"}));
    l.set("bottom", str_list({"anim", "history", "log", "assets", "mcp", "help", "settings"}));
    l.set("left_w", 240.0);
    l.set("right_w", 330.0);
    l.set("bottom_h", 300.0);
  } else if (name == "편집") {
    l.set("left", str_list({"outliner"}));
    l.set("right", str_list({"inspector"}));
    l.set("bottom", str_list({"history", "log", "assets", "perf", "mcp", "plugins", "help", "settings"}));
    l.set("left_w", 250.0);
    l.set("right_w", 330.0);
    l.set("bottom_h", 230.0);
  } else {
    return nullptr;
  }
  l.set("float", Json::array());
  l.set("hidden", Json::array());
  return l;
}

Json EditorUi::layout_json() const {
  Json l = Json::object();
  Json hidden = Json::array();
  for (auto* r : kRegions) {
    Json list = Json::array();
    if (auto it = regions_.find(r); it != regions_.end())
      for (auto& id : it->second) {
        list.push(id);
        auto p = panels_.find(id);
        if (p == panels_.end() || !p->second) hidden.push(id);
      }
    l.set(r, std::move(list));
  }
  l.set("hidden", std::move(hidden));
  l.set("left_w", double(std::round(left_w_)));
  l.set("right_w", double(std::round(right_w_)));
  l.set("bottom_h", double(std::round(bottom_h_)));
  return l;
}

bool EditorUi::apply_layout(const Json& l, std::string* error) {
  if (!l.is_obj()) {
    if (error) *error = "배치는 객체여야 함";
    return false;
  }
  std::map<std::string, std::vector<std::string>> regions;
  std::set<std::string> seen;
  for (auto* r : kRegions) {
    if (l.has(r) && !l[r].is_arr()) {
      if (error) *error = std::string(r) + "는 패널 이름 목록이어야 함";
      return false;
    }
    for (auto& x : items(l[r]))
      if (x.is_str() && !seen.count(x.as_str())) {
        regions[r].push_back(x.as_str());
        seen.insert(x.as_str());
      }
  }
  std::set<std::string> hidden;
  for (auto& x : items(l["hidden"]))
    if (x.is_str()) hidden.insert(x.as_str());
  regions_ = std::move(regions);
  for (auto& [id, shown] : panels_)
    if (id != "status") shown = seen.count(id) && !hidden.count(id);
  for (auto& id : seen) panels_[id] = !hidden.count(id);
  left_w_ = float(std::clamp(l.num("left_w", 250), 120.0, 1200.0));
  right_w_ = float(std::clamp(l.num("right_w", 330), 160.0, 1200.0));
  bottom_h_ = float(std::clamp(l.num("bottom_h", 230), 80.0, 1200.0));
  region_tab_.clear();
  return true;
}

std::vector<std::string> EditorUi::layout_names() const {
  std::vector<std::string> out = {"편집", "도시", "조명", "애니메이션"};
  for (auto& [k, v] : members(ed_.settings()["layouts"]))
    if (std::find(out.begin(), out.end(), k) == out.end()) out.push_back(k);
  return out;
}

bool EditorUi::load_layout(std::string_view name, std::string* error) {
  const std::string n(name);
  Json l = ed_.settings()["layouts"][n];
  if (!l.is_obj()) l = builtin_layout(n);
  if (!l.is_obj()) {
    if (error) *error = "없는 배치: " + n;
    return false;
  }
  if (!apply_layout(l, error)) return false;
  if (ed_.settings().str("layout") != n) {
    Json a = Json::object();
    a.set("layout", n);
    ed_.run("settings.set", a, "editor");
  }
  return true;
}

bool EditorUi::save_layout(std::string_view name, std::string* error) {
  const std::string n(name);
  if (n.empty() || n.size() > 40) {
    if (error) *error = "배치 이름은 1~40자";
    return false;
  }
  Json layouts = ed_.settings()["layouts"].is_obj() ? ed_.settings()["layouts"] : Json::object();
  layouts.set(n, layout_json());
  Json a = Json::object();
  a.set("layouts", std::move(layouts));
  a.set("layout", n);
  std::string e;
  ed_.run("settings.set", a, "editor", &e);
  if (!e.empty()) {
    if (error) *error = e;
    return false;
  }
  return true;
}

// 사람이 패널을 옮기거나 넓이를 바꾸면 지금 배치 이름에 바로 남긴다 (다음에 열어도 그대로)
void EditorUi::store_layout() {
  if (!layout_ready_) return;
  const std::string name = ed_.settings().str("layout", "편집");
  Json now = layout_json();
  if (ed_.settings()["layouts"][name] == now) return;
  if (!ed_.settings()["layouts"].is_obj() && builtin_layout(name) == now) return;
  save_layout(name);
}

// ---------------------------------------------------------------- 그리기

void EditorUi::draw_panels(float top, float bottom) {
  const ImGuiViewport* vp = ImGui::GetMainViewport();
  const float x0 = vp->WorkPos.x, total_w = vp->WorkSize.x;
  const float left = shown_in("left") ? std::clamp(left_w_, 120.0f, std::max(120.0f, total_w * 0.45f)) : 0.0f;
  const float right = shown_in("right") ? std::clamp(right_w_, 160.0f, std::max(160.0f, total_w * 0.45f)) : 0.0f;
  const float bh = shown_in("bottom") ? std::clamp(bottom_h_, 80.0f, std::max(80.0f, (bottom - top) * 0.6f)) : 0.0f;
  view_ = {x0 + left, top, std::max(1.0f, total_w - left - right), std::max(1.0f, bottom - top - bh)};
  if (left > 0) draw_region("left", {x0, top}, {left, bottom - top});
  if (right > 0) draw_region("right", {x0 + total_w - right, top}, {right, bottom - top});
  if (bh > 0) draw_region("bottom", {view_.x, view_.y + view_.h}, {view_.w, bh});

  const auto floating = regions_["float"];
  for (size_t i = 0; i < floating.size(); ++i) {
    const std::string& id = floating[i];
    const Panel* p = panel(id);
    if (!p || !panel_shown(id)) continue;
    ImGui::SetNextWindowSize({380, 320}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos({view_.x + view_.w * 0.5f - 190 + float(i) * 24, view_.y + 40 + float(i) * 24},
                            ImGuiCond_FirstUseEver);
    if (focus_request_ == id) {
      ImGui::SetNextWindowFocus();
      focus_request_.clear();
    }
    bool open = true;
    const std::string name = std::string(tr(p->title.c_str())) + "###" + id;
    if (ImGui::Begin(name.c_str(), &open, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse)) {
      if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) focused_ = id;
      draw_panel_header(*p);
      ImGui::BeginChild("##body", {0, 0}, 0);
      draw_panel_body(*p);
      ImGui::EndChild();
    }
    ImGui::End();
    if (!open) show_panel(id, false);
  }
  draw_drop_zones();
}

void EditorUi::draw_region(const std::string& region, ImVec2 pos, ImVec2 size) {
  // 이 자리의 탭에 초점을 주라는 요청
  bool want_focus = false;
  if (!focus_request_.empty()) {
    auto& list = regions_[region];
    want_focus = std::find(list.begin(), list.end(), focus_request_) != list.end();
    if (want_focus) focus_request_.clear();
  }
  ImGui::SetNextWindowPos(pos);
  ImGui::SetNextWindowSize(size);
  if (want_focus) ImGui::SetNextWindowFocus();
  const ImGuiWindowFlags flags = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
                                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {4, 4});
  const std::string wname = "##region_" + region;
  const bool visible = ImGui::Begin(wname.c_str(), nullptr, flags);
  ImGui::PopStyleVar();
  if (visible) {
    // 넓이 끌기 손잡이 (3D 뷰 쪽 가장자리)
    auto splitter = [&](ImVec2 sz, float* value, float sign, bool vertical_bar) {
      ImGui::InvisibleButton("##split", sz);
      const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
      if (hot) ImGui::SetMouseCursor(vertical_bar ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_ResizeNS);
      if (ImGui::IsItemActive()) {
        const ImVec2 d = ImGui::GetIO().MouseDelta;
        *value = std::max(60.0f, *value + sign * (vertical_bar ? d.x : d.y));
      }
      if (ImGui::IsItemDeactivated()) store_layout();
      if (hot)
        ImGui::GetWindowDrawList()->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                                  ImGui::GetColorU32(ImGuiCol_SeparatorHovered));
    };
    ImVec2 col = ImGui::GetContentRegionAvail();
    if (region == "bottom") {
      splitter({col.x, kSplit}, &bottom_h_, -1.0f, false);
      col.y -= kSplit + ImGui::GetStyle().ItemSpacing.y;
    } else {
      col.x -= kSplit;
    }
    if (region == "right") {
      splitter({kSplit, col.y}, &right_w_, -1.0f, true);
      ImGui::SameLine(0, 0);
    }
    ImGui::BeginChild("##col", col, 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    if (ImGui::BeginTabBar("##tabs", ImGuiTabBarFlags_FittingPolicyScroll)) {
      const auto list = regions_[region];
      for (auto& id : list) {
        const Panel* p = panel(id);
        if (!p || !panel_shown(id)) continue;
        std::string label = tr(p->title.c_str());
        if (id == "log") {
          size_t warn = 0;
          for (auto& e : ed_.log()) warn += e.level != "info";
          if (warn) label += " (" + std::to_string(warn) + ")";
        }
        if (id == "mcp" && !ed_.pending().empty()) label += " (" + std::to_string(ed_.pending().size()) + ")";
        label += "###" + id;
        ImGuiTabItemFlags tf = 0;
        if (select_tab_.count(id)) {
          tf |= ImGuiTabItemFlags_SetSelected;
          select_tab_.erase(id);
        }
        const bool open = ImGui::BeginTabItem(label.c_str(), nullptr, tf);
        // 탭을 끌어 다른 자리나 3D 뷰(띄우기)에 놓는다
        if (ImGui::BeginDragDropSource()) {
          ImGui::SetDragDropPayload(kPanelPayload, id.c_str(), id.size() + 1);
          ImGui::TextUnformatted(tr(p->title.c_str()));
          ImGui::EndDragDropSource();
        }
        if (open) {
          region_tab_[region] = id;
          if (region == "bottom") bottom_tab_ = id;
          draw_panel_header(*p);
          ImGui::BeginChild("##body", {0, 0}, 0);
          draw_panel_body(*p);
          ImGui::EndChild();
          ImGui::EndTabItem();
        }
      }
      ImGui::EndTabBar();
    }
    ImGui::EndChild();
    if (region == "left") {
      ImGui::SameLine(0, 0);
      splitter({kSplit, col.y}, &left_w_, 1.0f, true);
    }
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
      auto t = region_tab_.find(region);
      if (t != region_tab_.end()) focused_ = t->second;
    }
    // 다른 자리의 탭을 여기에 놓으면 이 자리 탭 끝에 쌓는다
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    if (ImGui::BeginDragDropTargetCustom(w->Rect(), w->ID)) {
      if (const ImGuiPayload* pl = ImGui::AcceptDragDropPayload(kPanelPayload))
        move_panel(static_cast<const char*>(pl->Data), region);
      ImGui::EndDragDropTarget();
    }
  }
  ImGui::End();
}

// 탭을 끄는 동안 3D 뷰 위에 놓을 자리를 보인다: 왼쪽·오른쪽·아래 띠, 가운데는 떼어 띄우기
void EditorUi::draw_drop_zones() {
  const ImGuiPayload* pl = ImGui::GetDragDropPayload();
  if (!pl || !pl->IsDataType(kPanelPayload)) return;
  ImGui::SetNextWindowPos({view_.x, view_.y});
  ImGui::SetNextWindowSize({view_.w, view_.h});
  const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground |
                                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                 ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove;
  if (ImGui::Begin("##dropzones", nullptr, flags)) {
    struct Zone {
      const char* region;
      ImRect r;
    };
    const float x = view_.x, y = view_.y, w = view_.w, h = view_.h;
    const Zone zones[] = {
        {"left", ImRect(x, y, x + w * 0.2f, y + h)},
        {"right", ImRect(x + w * 0.8f, y, x + w, y + h)},
        {"bottom", ImRect(x + w * 0.2f, y + h * 0.75f, x + w * 0.8f, y + h)},
        {"float", ImRect(x + w * 0.2f, y, x + w * 0.8f, y + h * 0.75f)},
    };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (auto& z : zones) {
      const bool hot = ImGui::IsMouseHoveringRect(z.r.Min, z.r.Max, false);
      dl->AddRectFilled(z.r.Min, z.r.Max, ImGui::GetColorU32(ImGuiCol_DragDropTarget, hot ? 0.35f : 0.08f));
      outline(dl, z.r.Min, z.r.Max, ImGui::GetColorU32(ImGuiCol_DragDropTarget, 0.8f));
      const char* label = tr(region_title(z.region));
      const ImVec2 ts = ImGui::CalcTextSize(label);
      dl->AddText({z.r.GetCenter().x - ts.x * 0.5f, z.r.GetCenter().y - ts.y * 0.5f}, ImGui::GetColorU32(ImGuiCol_Text), label);
      if (ImGui::BeginDragDropTargetCustom(z.r, ImGui::GetID(z.region))) {
        if (const ImGuiPayload* got = ImGui::AcceptDragDropPayload(kPanelPayload))
          move_panel(static_cast<const char*>(got->Data), z.region);
        ImGui::EndDragDropTarget();
      }
    }
  }
  ImGui::End();
}

// 패널 머리: (띄운 패널이면 끄는 손잡이) ... ? 단추, ⋮ 메뉴(자리 옮기기, 닫기)
void EditorUi::draw_panel_header(const Panel& p) {
  ImGui::PushID("##head");
  const std::string region = panel_region(p.id);
  const float bw = ImGui::GetFrameHeight();
  if (region == "float") {
    ImGui::SmallButton("::");
    if (ImGui::BeginDragDropSource()) {
      ImGui::SetDragDropPayload(kPanelPayload, p.id.c_str(), p.id.size() + 1);
      ImGui::TextUnformatted(tr(p.title.c_str()));
      ImGui::EndDragDropSource();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", tr("왼쪽에 붙이기"));
    ImGui::SameLine();
  }
  const float right_edge = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
  ImGui::SameLine(std::max(ImGui::GetCursorPosX(), right_edge - bw * 2.0f - ImGui::GetStyle().ItemSpacing.x));
  if (ImGui::SmallButton("?")) open_panel_help(p.id);
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", tr("이 패널의 도움말"));
  ImGui::SameLine();
  if (ImGui::SmallButton("...")) ImGui::OpenPopup("##panelmenu");
  if (ImGui::BeginPopup("##panelmenu")) {
    const char* moves[][2] = {{"left", "왼쪽에 붙이기"}, {"right", "오른쪽에 붙이기"}, {"bottom", "아래에 붙이기"}, {"float", "떼어 띄우기"}};
    for (auto& m : moves)
      if (ImGui::MenuItem(tr(m[1]), nullptr, region == m[0], region != m[0])) move_panel(p.id, m[0]);
    ImGui::Separator();
    if (ImGui::MenuItem(tr("이 패널의 도움말"))) open_panel_help(p.id);
    if (ImGui::MenuItem(tr("닫기"))) show_panel(p.id, false);
    ImGui::EndPopup();
  }
  ImGui::PopID();
}

void EditorUi::draw_panel_body(const Panel& p) {
  if (p.draw) p.draw();
  else draw_command_panel(p);
}

// 명령 패널: 스키마로 인자 칸을 그리고, 실행 단추와 결과. 읽기 명령은 처음 보일 때 한 번 돈다.
void EditorUi::draw_command_panel(const Panel& p) {
  auto m = ed_.meta(p.command);
  if (!m) {
    ImGui::TextColored(kDim, "없는 명령: %s", p.command.c_str());
    return;
  }
  if (!command_panel_args_.count(p.id)) command_panel_args_[p.id] = editor::schema_defaults(m->schema);
  Json& args = command_panel_args_[p.id];
  if (!m->description.empty()) {
    ImGui::PushStyleColor(ImGuiCol_Text, kDim);
    ImGui::TextWrapped("%s", m->description.c_str());
    ImGui::PopStyleColor();
  }
  schema_form(m->schema, args);
  bool run_now = ImGui::Button(tr("실행"));
  tooltip_for(p.command);
  if (!command_panel_result_.count(p.id) && m->readonly && !m->schema["required"].size()) run_now = true;
  if (run_now) {
    std::string error;
    Json r = ed_.run(p.command, args, "editor", &error);
    Json shown = Json::object();
    if (!error.empty()) shown.set("error", error);
    else shown.set("value", r);
    command_panel_result_[p.id] = std::move(shown);
  }
  auto it = command_panel_result_.find(p.id);
  if (it == command_panel_result_.end()) return;
  ImGui::SeparatorText(tr("결과"));
  if (it->second.has("error")) {
    ImGui::TextColored(kRed, "%s", it->second.str("error").c_str());
    return;
  }
  const Json& v = it->second["value"];
  if (v.is_obj() && ImGui::BeginTable("##result", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
    for (auto& [k, x] : members(v)) {
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(k.c_str());
      ImGui::TableNextColumn();
      const std::string s = x.is_str() ? x.as_str() : x.stringify();
      ImGui::TextWrapped("%s", s.c_str());
    }
    ImGui::EndTable();
  } else {
    const std::string s = v.is_str() ? v.as_str() : v.stringify();
    ImGui::TextWrapped("%s", s.c_str());
  }
}

void EditorUi::open_panel_help(std::string_view id) {
  const Panel* p = panel(id);
  if (!p) return;
  Json args = Json::object();
  if (!p->plugin.empty() && p->plugin != "prism.kernel" && p->plugin != "prism.editor" && p->plugin != "prism.ui") {
    args.set("plugin", p->plugin);
  } else if (!p->groups.empty()) {
    Json g = Json::array();
    for (auto& x : p->groups) g.push(x);
    args.set("groups", std::move(g));
  }
  Json r = ed_.run("help.docs", args, "editor");
  help_cmd_.clear();
  help_text_ = "# " + std::string(tr(p->title.c_str())) + "\n\n" + (r.is_obj() ? r.str("markdown") : std::string());
  help_panel_ = p->id;
  focus_panel("help");
}

// ---------------------------------------------------------------- 파일 메뉴·복구

void EditorUi::draw_file_menu() {
  if (!ImGui::BeginMenu(tr("파일"))) return;
  command_item("scene.new", tr("새 씬..."));
  command_item("file.open", tr("열기..."));
  ImGui::Separator();
  command_item("file.save", tr("저장"));
  command_item("file.save.as", tr("다른 이름으로 저장..."));
  command_item("scene.clone", tr("씬 복제"));
  command_item("scene.remove", tr("씬 지우기..."));
  ImGui::Separator();
  command_item("file.import", tr("가져오기..."));
  command_item("file.export", tr("내보내기..."));
  ImGui::Separator();
  command_item("file.autosave", tr("지금 자동 저장"));
  if (ed_.recovery_available()) command_item("file.recover", tr("지난 작업 복구"));
  ImGui::EndMenu();
}

void EditorUi::answer_recovery(int choice) {
  recovery_prompt_ = false;
  if (choice == 0) run("file.recover");
  else if (choice == 1) invoke("file.recover.discard", [] {
    Json a = Json::object();
    a.set("confirm", true);
    return a;
  }());
}

void EditorUi::draw_recovery() {
  if (!recovery_checked_) {
    recovery_checked_ = true;
    recovery_prompt_ = ed_.recovery_available();
  }
  if (!recovery_prompt_) return;
  const char* id = "##recovery";
  if (!ImGui::IsPopupOpen(id)) ImGui::OpenPopup(id);
  ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
  if (ImGui::BeginPopupModal(id, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
    ImGui::TextUnformatted(tr("지난번에 저장하지 않고 끝난 작업이 있습니다. 다시 열까요?"));
    int choice = -1;
    if (ImGui::Button(tr("복구"))) choice = 0;
    ImGui::SameLine();
    if (ImGui::Button(tr("버리기"))) choice = 1;
    ImGui::SameLine();
    if (ImGui::Button(tr("나중에")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) choice = 2;
    if (choice >= 0) {
      ImGui::CloseCurrentPopup();
      answer_recovery(choice);
    }
    ImGui::EndPopup();
  }
}

void EditorUi::storage_ready() {
  recovery_checked_ = false;
  recovery_prompt_ = false;
  layout_ready_ = false;
  if (!load_layout(ed_.settings().str("layout", "편집"))) load_layout("편집");
  layout_ready_ = true;
}

}  // namespace prism::ui
