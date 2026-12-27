// 애니메이션 (C5-1 327–329, 486–491): 노드 변형에 키를 찍고, 동작 클립을 타임라인 트랙에 놓아 재생한다.
//
// 데이터는 모두 노드 컴포넌트에 있어 되돌리기가 그대로 된다.
//  - animator (뿌리 노드): 클립 목록, 트랙(타임라인), 지금 시각, 재생 범위, 자동 키, 바인드 포즈(rest).
//    클립 채널은 뿌리에서 이름으로 내려가는 경로("Hips/Spine", 뿌리 자신은 "")로 노드를 가리킨다.
//    그래서 복제·저장·내보내기 뒤에도 그대로 맞는다.
//  - skin (뼈대 메시 노드): 뼈 경로와 역바인드 행렬. 정점의 뼈 번호·무게는 메시 에셋에 있다.
//
// 재생 규칙:
//  - 키 사이는 키마다 고른 보간(ease: 완만-급격-완만, linear: 일정)으로 잇는다 (491).
//  - 같은 트랙에서 클립이 떨어져 있으면 앞 클립 끝 포즈에서 다음 클립 첫 포즈로 완만-급격-완만하게 잇는다 (490).
//  - 같은 시각에 여러 트랙이 겹치면 관절마다: 바인드 포즈 그대로인(안 쓰는) 트랙은 빼고, 쓰는 트랙이
//    하나면 그것, 여럿이면 평균(회전은 쿼터니언 반반 섞기, 위치·크기는 평균)을 낸다 (489).
//    override 트랙이 그 관절을 쓰면 그것이 이기고, mute 트랙은 빼다.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "prism/editor/scene.hpp"
#include "prism/editor/xform.hpp"

namespace prism::editor {
struct MeshData;
}

namespace prism::editor::anim {

struct Quat {
  double x = 0, y = 0, z = 0, w = 1;
};
Quat quat_of(const xf::M3& r);  // 회전 행렬 (크기 없는)
xf::M3 mat_of(Quat q);
Quat quat_euler_deg(DVec3 deg);
DVec3 euler_of(Quat q);
Quat normalize(Quat q);
double dot(Quat a, Quat b);
Quat slerp(Quat a, Quat b, double t);  // 짧은 쪽으로
double angle_deg(Quat a, Quat b);       // 두 회전 사이 각

enum class Prop { Position, Rotation, Scale, Morph };
const char* prop_name(Prop p);
std::optional<Prop> prop_of(const std::string& name);

// 0..1 → 0..1 완만-급격-완만
inline double ease(double u) { return u * u * (3.0 - 2.0 * u); }

struct Key {
  double t = 0;
  DVec3 v{0, 0, 0};  // 회전은 도(XYZ, 변형 컴포넌트와 같은 꼴)
  bool linear = false;  // 이 키에서 다음 키까지: false = ease, true = linear
};
struct Channel {
  std::string path;
  Prop prop = Prop::Position;
  std::string morph = {};  // Prop::Morph: 표정 이름. 키 값은 v.x (0~1)
  std::vector<Key> keys = {};  // 시각 순
};
// 클립의 정한 시각에 게임 스크립트로 알리는 이름 (발소리, 타격)
struct ClipEvent {
  double t = 0;
  std::string name;
};
struct Clip {
  std::string name;
  double length = 1.0;
  std::vector<Channel> channels;
  std::vector<ClipEvent> events = {};  // 시각 순
  bool root = false;  // 게임에서 이 클립의 이동량으로 캐릭터를 옮긴다 (루트 모션)
  const Channel* find(const std::string& path, Prop p) const;
  Channel* find(const std::string& path, Prop p);
};
struct Placement {
  int clip = 0;
  double start = 0;
};
struct Track {
  std::string mode = "mix";  // mix, override, mute
  std::vector<Placement> items;  // 시작 시각 순, 겹치지 않음
};

struct JointPose {
  DVec3 p{0, 0, 0};
  Quat r;
  DVec3 s{1, 1, 1};
};
using Pose = std::map<std::string, JointPose>;

struct Animator {
  std::vector<Clip> clips;
  std::vector<Track> tracks;
  int active = 0;            // 키를 찍는 클립
  std::string view = "clip";  // clip: 고른 클립만, timeline: 트랙을 합쳐서
  double time = 0;
  double range_a = 0, range_b = 0;  // b <= a면 전체
  bool loop = true;
  bool auto_key = false;
  bool ik = false;
  double tol_deg = 0.5, tol_m = 0.001;  // 바인드 포즈와 같다고 보는 허용치
  std::map<std::string, xf::Trs> rest;
  std::string autoplay;  // 게임이 시작될 때 되풀이해 재생할 클립 이름 (비면 스크립트가 재생한다)

  // 클립 하나가 차지하는 끝
  double placement_end(const Placement& pl) const;
  double timeline_length() const;
  // 지금 보기(clip·timeline)의 길이
  double length() const;
};

Animator parse(const Json& j);
Json to_json(const Animator& a);

// 클립을 그 클립 안 시각에서: 채널이 있는 관절만 (없는 속성은 rest)
Pose sample_clip(const Animator& a, const Clip& c, double t);
// 클립이 그 관절을 쓰는가 (값이 rest와 허용치 넘게 다른가)
bool uses(const Animator& a, const std::string& path, const JointPose& jp);
// 지금 보기·시각의 포즈 (닿는 관절만)
Pose evaluate(const Animator& a, double t);

// 경로 ↔ 노드
std::optional<NodeId> resolve(const Scene& sc, NodeId root, const std::string& path);
std::string path_of(const Scene& sc, NodeId root, NodeId id);  // root 아래가 아니면 "\x01"
bool is_under(const Scene& sc, NodeId root, NodeId id);
// id를 품은 가장 가까운 animator 노드 (자기 포함), 없으면 0
NodeId animator_of(const Scene& sc, NodeId id);
// 뿌리 아래 모든 노드의 지금 변형 (rest를 처음 잡을 때)
std::map<std::string, xf::Trs> capture(const Scene& sc, NodeId root);

JointPose joint_of(const xf::Trs& t);
xf::Trs trs_of(const JointPose& j);

// 포즈를 노드 변형에 쓴다 (바뀐 것만). 쓴 노드 수
size_t apply(Scene& sc, NodeId root, const Pose& pose);
// 지금 시각의 표정을 morph 컴포넌트에 쓴다 (타임라인 보기면 재생 헤드 아래 맨 위 클립)
size_t apply_morphs(Scene& sc, NodeId root, const Animator& a);
double sample_value(const Channel& ch, double t);  // 표정 채널의 값
// 노드에 지금 걸린 표정 무게 (메시 에셋의 차례). 표정이 없거나 모두 0이면 비운다
void morph_amounts(const Node& n, const MeshData& mesh, std::vector<float>* out);
// 뼈나 표정으로 정점이 움직이는 메시인가
bool deforms(const Node& n);

// 지금 시각에 해당하는 클립과 그 클립 안 시각: clip 보기면 active, timeline이면 재생 헤드 아래 맨 위 트랙의 클립
struct KeyTarget {
  int clip = -1;
  double t = 0;
};
KeyTarget key_target(const Animator& a);
// 키를 넣거나 같은 시각(1e-4 안)의 키를 바꾼다. 바뀌었으면 참
bool set_key(Clip& c, const std::string& path, Prop p, double t, DVec3 v, std::optional<bool> linear);
// 그 시각 키의 보간만 바꾼다. 바뀐 키 수
size_t set_interp(Clip& c, const std::string& path, double t, bool linear);
size_t remove_keys(Clip& c, const std::string& path, double t);

// 클립을 트랙에 놓는다: 끝끼리 snap 초 안이면 붙이고, 겹치면 겹친 클립 끝 뒤로 민다. 놓인 시작 시각
double place(Animator& a, int track, int clip, double start, double snap, int skip_index = -1);

// 두 뼈 IK: end를 world 목표로. mid = end의 부모, root = mid의 부모. 바뀐 노드 변형 (노드 → 새 로컬 Trs)
std::map<NodeId, xf::Trs> two_bone_ik(const Scene& sc, NodeId end, DVec3 target);

// 같은 것을 메모리를 잡지 않고: root와 mid의 새 로컬 Trs. 못 하면 거짓
struct TwoBone {
  NodeId root = 0, mid = 0;
  xf::Trs root_trs, mid_trs;
};
bool two_bone(const Scene& sc, NodeId end, DVec3 target, TwoBone* out);
xf::M3 rotation_between(DVec3 a, DVec3 b);  // a를 b 쪽으로 돌리는 가장 짧은 회전

// 뼈대 메시의 뼈 행렬 (뼈마다: 메시 정점 → 노드 안 좌표). rig는 노드마다 하나를 두고 다시 넘기면 뼈 찾기를 아낀다.
// 뼈대 메시가 아니면 거짓
struct SkinRig {
  std::string asset;
  NodeId ref = 0;
  struct Joint {
    NodeId id = 0;  // 0이면 못 찾은 뼈
    NodeId parent = 0;
    std::string name;
    xf::Affine bind;
  };
  std::vector<Joint> joints;
  std::vector<std::pair<NodeId, xf::Affine>> worlds;  // 한 번 부르는 동안 구한 월드 변환 (다시 쓰는 자리)
};
bool skin_matrices(const Scene& sc, NodeId id, SkinRig* rig, std::vector<xf::Affine>* out);

// 뼈대 메시를 지금 포즈대로 노드 안 좌표로 굽는다. skin이 없거나 못 하면 거짓
bool skinned_mesh(const Scene& sc, NodeId id, MeshData* out);

}  // namespace prism::editor::anim
