/*
 * 게임 실행기 C ABI (v1): 플레이 방식 "game"에서 엔진 코어와 스크립트 실행기 플러그인이 만나는 곳.
 *
 * 실행기는 PrismGameRunnerV1을 서비스 "prism.game.runner"로 내놓는다(PrismHostApiV1::service_put).
 * 엔진은 play.start {mode:"game"} 뒤 첫 프레임에 start를 부르고, 프레임마다 고정 단계 수만큼 fixed_update와 contacts를,
 * 그다음 update를 한 번 부른다. 경계를 넘는 호출은 이렇게 프레임당 몇 번뿐이고, 노드 값은 PrismGameHostV1의
 * 함수로 숫자만 주고받는다(JSON 없음). 모두 메인 스레드에서 부른다. 문자열은 다음 호출 전까지만 유효하다.
 * 엔진은 고친 변형을 모아 두었다가 단계가 끝날 때 씬과 물리 월드에 한 번에 쓴다.
 */
#ifndef PRISM_GAME_ABI_H
#define PRISM_GAME_ABI_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PRISM_GAME_RUNNER_SERVICE "prism.game.runner"

typedef enum PrismGameVec {
  PRISM_GAME_POSITION = 0, /* 부모 기준 (m) */
  PRISM_GAME_ROTATION = 1, /* 부모 기준 (도, XYZ) */
  PRISM_GAME_SCALE = 2,
  PRISM_GAME_WORLD = 3,    /* 월드 자리 */
  PRISM_GAME_VELOCITY = 4, /* 움직이는 몸체의 빠르기 (m/s) */
  PRISM_GAME_ANGULAR = 5   /* 도는 빠르기 (도/s) */
} PrismGameVec;

typedef struct PrismGameNode {
  uint64_t id, parent;
  const char* name;
} PrismGameNode;

/* 캡슐 캐릭터: step 높이까지 올라서고 벽과 다른 몸체에 막힌다 */
typedef struct PrismGameCharacter {
  double radius, height, step, gravity;
} PrismGameCharacter;

typedef struct PrismGameCharacterState {
  double feet[3], velocity[3];
  int32_t on_ground;
} PrismGameCharacterState;

typedef struct PrismGameHit {
  uint64_t node; /* 0이면 땅이나 건물 */
  double point[3], normal[3], distance;
} PrismGameHit;

/* yaw 0은 -z를 본다. 왼쪽으로 돌면 +, pitch는 올려다보면 + (도) */
typedef struct PrismGameCamera {
  double position[3], yaw, pitch, fov;
} PrismGameCamera;

typedef struct PrismGameContact {
  uint64_t a, b;              /* 0이면 땅이나 건물 */
  double point[3], normal[3]; /* normal은 b에서 a */
  double speed;               /* 다가오던 빠르기 (m/s) */
  int32_t trigger, begin;     /* begin 1 닿기 시작, 0 떨어짐 */
} PrismGameContact;

/* 애니메이션. clips는 anim_clip이 준 번호. count가 2 이상이면 값(PRISM_GAME_ANIM_VALUE)이 at에 놓인 자리로 이웃한 둘을 섞는다 */
#define PRISM_GAME_ANIM_BLEND 8
typedef struct PrismGameAnimPlay {
  int32_t clips[PRISM_GAME_ANIM_BLEND];
  double at[PRISM_GAME_ANIM_BLEND];
  int32_t count, layer;  /* layer 0은 온몸, 1~3은 위에 덮는다 */
  double speed, fade, start;
  int32_t loop, then, mask, restart; /* then·mask는 없으면 -1 (클립 번호, anim_joint의 관절 번호) */
} PrismGameAnimPlay;
typedef enum PrismGameAnimWhat { PRISM_GAME_ANIM_VALUE = 0, PRISM_GAME_ANIM_SPEED = 1, PRISM_GAME_ANIM_WEIGHT = 2 } PrismGameAnimWhat;
typedef struct PrismGameAnimState {
  int32_t clip, playing; /* clip -1이면 재생한 것이 없다 */
  double time, length, weight;
} PrismGameAnimState;
typedef struct PrismGameAnimEvent {
  uint64_t node; /* 애니메이터 노드 */
  const char* name; /* 클립 사건 이름. 되풀이하지 않는 동작이 끝나면 "end" */
  const char* clip;
  int32_t layer;
} PrismGameAnimEvent;

typedef enum PrismGamePush {
  PRISM_GAME_FORCE = 0,        /* N. 다음 고정 단계 동안만 (fixedUpdate마다 부르면 이어진다) */
  PRISM_GAME_TORQUE = 1,       /* N·m */
  PRISM_GAME_IMPULSE = 2,      /* N·s, 바로 */
  PRISM_GAME_ANGULAR_IMPULSE = 3 /* N·m·s, 바로 */
} PrismGamePush;
/* 모양 질의. motion이 0이면 겹친 것, 아니면 그만큼 쓸면서 닿는 것 */
typedef enum PrismGameShape { PRISM_GAME_RAY = 0, PRISM_GAME_SPHERE = 1, PRISM_GAME_BOX = 2, PRISM_GAME_CAPSULE = 3 } PrismGameShape;
typedef struct PrismGameQuery {
  int32_t shape;
  uint32_t layers;     /* 볼 층 (비트) */
  int32_t triggers;    /* 0이 아니면 트리거도 */
  int32_t all;         /* 0이면 처음 닿는 것 하나 */
  uint64_t ignore;     /* 이 노드와 그 아래는 지나간다 */
  double at[3];        /* 시작점, 가운데, 캡슐의 한 끝 */
  double size[3];      /* 상자는 반 크기, 캡슐은 다른 끝 */
  double rotation[3];  /* 상자의 돌림 (도) */
  double radius;       /* 구와 캡슐 */
  double motion[3];
} PrismGameQuery;

/* 길을 따라 걷는 에이전트. 캐릭터가 아니면 캐릭터로 만든다. NaN이면 agent 컴포넌트의 값 */
typedef struct PrismGameAgent {
  double speed, accel, turn, reach; /* m/s, m/s², 도/s (0이면 안 돌린다), 닿은 것으로 볼 거리 */
  double radius, height;
  int32_t avoid; /* 서로 피하기. -1이면 컴포넌트의 값 */
} PrismGameAgent;
typedef struct PrismGameAgentState {
  int32_t state, ticket; /* 0 쉼, 1 길을 찾는 중, 2 가는 중, 3 닿음, 4 못 감. ticket은 agent_go가 준 번호 */
  double goal[3], left;  /* 남은 길 (m) */
} PrismGameAgentState;
typedef enum PrismGameNavPoint { PRISM_GAME_NAV_NEAREST = 0, PRISM_GAME_NAV_RANDOM = 1, PRISM_GAME_NAV_CLEAR = 2 } PrismGameNavPoint;

/* 관절. 각은 도, 길이는 m */
typedef enum PrismGameJointWhat {
  PRISM_GAME_JOINT_MOTOR = 0,  /* a 빠르기, b 가장 센 힘 (0이면 끔) */
  PRISM_GAME_JOINT_LIMIT = 1,  /* a부터 b까지. a가 b보다 크면 푼다 */
  PRISM_GAME_JOINT_SPRING = 2, /* a 세기, b 출렁임 줄이기 */
  PRISM_GAME_JOINT_REST = 3,   /* a 스프링 길이 */
  PRISM_GAME_JOINT_BREAK = 4   /* 끊는다 */
} PrismGameJointWhat;
typedef struct PrismGameJointState {
  double value, speed, force; /* 경첩 각·미끄럼 거리·스프링 길이·공이 벌어진 각, 그 빠르기, 붙드는 데 든 힘 (N) */
  int32_t broken;
} PrismGameJointState;

/* 탈것. steer는 -1(왼쪽)~1(오른쪽), throttle은 -1~1, 나머지는 0~1 */
typedef struct PrismGameDrive {
  double throttle, steer, brake, handbrake;
} PrismGameDrive;
typedef struct PrismGameWheel {
  uint64_t node, ground;   /* ground는 밟은 노드 (땅이면 0) */
  int32_t on_ground;
  double load, slip, rate; /* 누르는 힘 (N), 미끄러지는 빠르기 (m/s), 도는 빠르기 (도/s) */
} PrismGameWheel;

typedef struct PrismGameRagdollState {
  double position[3], velocity[3];  /* 온몸의 가운데 */
  int32_t sleeping;
} PrismGameRagdollState;

/* 실행 중 IK. end는 anim_part가 준 노드. node가 0이면 at(월드)을 본다. on이 0이면 fade초 동안 풀린다 */
typedef enum PrismGameIkKind { PRISM_GAME_IK_REACH = 0, PRISM_GAME_IK_LOOK = 1, PRISM_GAME_IK_FOOT = 2, PRISM_GAME_IK_HIPS = 3 } PrismGameIkKind;
typedef struct PrismGameIk {
  int32_t kind, on, align; /* align은 발바닥을 땅의 기울기에 맞추기 */
  uint64_t end, node;
  double at[3], forward[3]; /* forward는 몸에서 앞이 어느 쪽인가 (LOOK). 모두 0이면 정해 둔 것 */
  double weight, fade, limit, lift; /* limit은 고개를 돌리는 가장 큰 각 (도), lift는 발이 오르내리는 높이 (m). NaN이면 정해 둔 것 */
} PrismGameIk;

typedef void (*PrismGameScriptFn)(void* user, uint64_t node, const char* file, const char* values_json);

typedef struct PrismGameHostV1 {
  uint32_t struct_size;
  void* host;
  /* 없는 노드면 0을 돌려준다 */
  int32_t (*node)(void* host, uint64_t id, PrismGameNode* out);
  uint32_t (*children)(void* host, uint64_t id, uint64_t* out, uint32_t cap); /* id 0이면 맨 위. 모두 몇 개인지 돌려준다 */
  uint32_t (*find)(void* host, const char* name, uint64_t* out, uint32_t cap); /* 이름이 똑같은 노드 */
  /* under(0이면 씬 전체)와 그 아래의 켜진 script 컴포넌트마다 fn */
  void (*scripts)(void* host, uint64_t under, PrismGameScriptFn fn, void* user);
  int32_t (*get)(void* host, uint64_t id, PrismGameVec what, double out[3]);
  int32_t (*set)(void* host, uint64_t id, PrismGameVec what, const double v[3]);
  int32_t (*visible)(void* host, uint64_t id, int32_t on); /* on이 -1이면 읽기만 */
  int32_t (*impulse)(void* host, uint64_t id, const double v[3]); /* N·s */
  uint64_t (*spawn)(void* host, uint64_t from, const double* world); /* 아래까지 복사. world가 NULL이면 같은 자리 */
  int32_t (*destroy)(void* host, uint64_t id);
  int32_t (*character)(void* host, uint64_t id, const PrismGameCharacter* c); /* NULL이면 푼다 */
  int32_t (*character_state)(void* host, uint64_t id, PrismGameCharacterState* out);
  void (*character_move)(void* host, uint64_t id, double vx, double vz); /* 바꿀 때까지 이어진다 (m/s) */
  void (*character_jump)(void* host, uint64_t id, double speed);
  void (*character_teleport)(void* host, uint64_t id, const double feet[3]);
  int32_t (*raycast)(void* host, const double from[3], const double dir[3], double max, uint64_t ignore, PrismGameHit* out);
  void (*camera_set)(void* host, const PrismGameCamera* c);
  void (*camera_get)(void* host, PrismGameCamera* c);
  int32_t (*input_actions)(void* host, const char* table_json); /* 0이면 맞지 않는 표 */
  int32_t (*input_action)(void* host, const char* name);        /* 번호, 없으면 -1 */
  void (*input_get)(void* host, int32_t action, double* value, int32_t* pressed, int32_t* released);
  void (*input_mouse)(void* host, double out[3]);               /* dx, dy, 휠 */
  int32_t (*mouse_lock)(void* host, int32_t on);                /* on이 -1이면 읽기만 */
  /* 엔진 명령 (origin "script"). 무엇을 부를 수 있는지는 실행기가 거른다 */
  const char* (*command)(void* host, const char* name, const char* args_json, int32_t* ok);
  void (*restart)(void* host, const char* scene); /* 다음 프레임에 다시 시작. scene이 비면 지금 씬 */
  void (*notify)(void* host, int32_t level, uint64_t node, const char* message); /* PrismLogLevel */
  /* 여기부터는 뒤에 더한 것이다. struct_size로 있는지 본다. node는 애니메이터이거나 그것을 품은 노드 */
  int32_t (*anim_clip)(void* host, uint64_t node, const char* name);  /* 번호. 없는 클립 -1, 애니메이터가 없으면 -2 */
  const char* (*anim_clip_name)(void* host, uint64_t node, int32_t clip); /* 없으면 NULL */
  int32_t (*anim_joint)(void* host, uint64_t node, const char* name); /* 관절 번호, 없으면 -1 */
  int32_t (*anim_play)(void* host, uint64_t node, const PrismGameAnimPlay* p);
  int32_t (*anim_stop)(void* host, uint64_t node, int32_t layer, double fade);
  int32_t (*anim_set)(void* host, uint64_t node, int32_t layer, PrismGameAnimWhat what, double value);
  int32_t (*anim_state)(void* host, uint64_t node, int32_t layer, PrismGameAnimState* out);
  int32_t (*push)(void* host, uint64_t id, PrismGamePush what, const double v[3], const double* at); /* at은 월드 점, NULL이면 가운데 */
  int32_t (*layer)(void* host, const char* name); /* 충돌 층 번호 0~31, 없으면 -1 */
  uint32_t (*query)(void* host, const PrismGameQuery* q, PrismGameHit* out, uint32_t cap); /* 가까운 차례. 땅과 건물은 node 0 */
  /* 플레이어별 입력. player 1~4, 0은 모두. 키보드·마우스는 한 플레이어의 것(기본 1, 0이면 player 0에만) */
  void (*input_player)(void* host, int32_t player, int32_t action, double* value, int32_t* pressed, int32_t* released);
  uint32_t (*input_pads)(void* host);                             /* 꽂힌 패드 (비트 0~3) */
  void (*input_keyboard)(void* host, int32_t player);
  int32_t (*input_bind)(void* host, int32_t action, const char* keys_json); /* 이 플레이 동안만. 0이면 맞지 않는 키 */
  const char* (*input_keys)(void* host, int32_t action);          /* 키 이름 배열 JSON. 없는 동작이면 NULL */
  const char* (*input_last)(void* host);                          /* 이번 프레임에 처음 눌린 키 이름, 없으면 "" */
  uint32_t (*tagged)(void* host, const char* tag, uint64_t* out, uint32_t cap); /* find처럼. 치워 둔 노드는 빠진다 */
  int32_t (*tag)(void* host, uint64_t id, const char* tag, int32_t on); /* on이 -1이면 읽기만. 태그가 있는가 */
  int32_t (*enable)(void* host, uint64_t id, int32_t on);         /* 0이면 아래까지 숨기고 몸체를 뺀다. 씬을 다시 만들지 않는다 */
  /* 저장 칸: 글은 JSON 객체. 자리는 엔진이 정한다 */
  const char* (*save_read)(void* host, const char* slot);         /* 없으면 NULL */
  int32_t (*save_write)(void* host, const char* slot, const char* text); /* 빈 글이면 칸을 비운다. 0이면 못 씀 */
  uint32_t (*save_slot)(void* host, uint32_t index, const char** name);  /* index째 칸 이름. 모두 몇 칸인지 돌려준다 */
  /* 길 찾기. 프레임마다 정해진 만큼만 찾는다 */
  int32_t (*agent)(void* host, uint64_t id, const PrismGameAgent* a); /* NULL이면 푼다 */
  int32_t (*agent_go)(void* host, uint64_t id, const double* to, uint64_t target, double reach, int32_t keep); /* to가 NULL이면 target 노드로. 번호, 0이면 못 함 */
  int32_t (*agent_stop)(void* host, uint64_t id);
  int32_t (*agent_state)(void* host, uint64_t id, PrismGameAgentState* out);
  uint32_t (*agent_path)(void* host, uint64_t id, double* out, uint32_t cap); /* 남은 점 (x, y, z). 모두 몇 점인지 돌려준다 */
  int32_t (*nav_ask)(void* host, const double from[3], const double to[3], int32_t avoid_road, int32_t partial); /* 번호, 0이면 못 함 */
  int32_t (*nav_answer)(void* host, int32_t ask, double* out, uint32_t cap, uint32_t* count); /* 0 아직, 1 길, 2 가까운 데까지, -1 없음. count가 cap보다 크면 다시 부른다 */
  int32_t (*nav_point)(void* host, PrismGameNavPoint what, const double at[3], const double to[3], double radius, double out[3]);
  /* 관절. id는 joint 컴포넌트가 있는 노드. joint_make는 컴포넌트를 붙인다 (joint_json이 NULL이면 뗀다) */
  int32_t (*joint_make)(void* host, uint64_t id, const char* joint_json, const char** error);
  int32_t (*joint_set)(void* host, uint64_t id, PrismGameJointWhat what, double a, double b);
  int32_t (*joint_state)(void* host, uint64_t id, PrismGameJointState* out);
  /* 탈것. 바퀴 수를 돌려준다. 탈것이 아니면 -1. drive는 바꿀 때까지 이어진다 */
  int32_t (*vehicle_drive)(void* host, uint64_t id, const PrismGameDrive* d);
  int32_t (*vehicle_state)(void* host, uint64_t id, double* speed, PrismGameWheel* out, uint32_t cap); /* speed는 앞으로 (m/s) */
  /* 래그돌. id는 애니메이터 노드나 그 위. 몸체가 된 뼈 수, 못 하면 -1과 까닭 */
  int32_t (*ragdoll_start)(void* host, uint64_t id, const char** error);
  int32_t (*ragdoll_stop)(void* host, uint64_t id, double fade);
  int32_t (*ragdoll_state)(void* host, uint64_t id, PrismGameRagdollState* out, uint64_t* nodes, uint32_t cap); /* 쓰러져 있지 않으면 -1 */
  /* 상태 기계의 값. 번호, 없는 값 -1, 상태 기계가 없으면 -2 */
  int32_t (*anim_param)(void* host, uint64_t id, const char* name);
  int32_t (*anim_param_set)(void* host, uint64_t id, int32_t param, double value);
  int32_t (*anim_param_get)(void* host, uint64_t id, int32_t param, double* value);
  const char* (*anim_graph_state)(void* host, uint64_t id, int32_t layer); /* 지금 상태의 이름, 없으면 NULL */
  int32_t (*anim_graph_go)(void* host, uint64_t id, int32_t layer, const char* state, double fade);
  uint64_t (*anim_part)(void* host, uint64_t id, const char* name); /* 애니메이터 아래의 노드 (이름이나 경로). 없으면 0 */
  int32_t (*anim_ik)(void* host, uint64_t id, const PrismGameIk* goal);
  /* 표정(모프). id는 메시 노드나 그 위. morph_node는 표정이 있는 첫 노드 (없으면 0), 나머지는 그 노드로 부른다 */
  uint64_t (*morph_node)(void* host, uint64_t id);
  const char* (*morph_name)(void* host, uint64_t node, int32_t morph); /* 없으면 NULL */
  int32_t (*morph)(void* host, uint64_t node, int32_t morph, double* value, int32_t set);
  /* 패드 진동. player 1~4, 0은 모두. 세기 0~1, 0초면 멈춘다. 못 하는 기기에서는 아무 일도 없다 */
  void (*input_rumble)(void* host, int32_t player, double strong, double weak, double seconds);
  /* 화면 나누기. camera_views: 1~4개로 나누고 기본 자리를 잡는다(rows면 둘을 위아래로). 준 수를 돌려준다
     camera_view: view 0~3의 카메라(0은 camera_set과 같다)와 자리(x, y, 너비, 높이. 뷰 전체가 1). NULL은 그대로 둔다. 없는 화면이면 0 */
  int32_t (*camera_views)(void* host, int32_t count, int32_t rows);
  int32_t (*camera_view)(void* host, int32_t view, const PrismGameCamera* c, const double rect[4]);
  /* 천과 밧줄 (cloth·rope 컴포넌트의 노드). 점은 왼쪽 위부터 가로로, 밧줄은 첫 끝부터
     soft_info: 점 수(없으면 0)와 한 줄의 점 수. soft_point: 월드 자리와 빠르기. 없으면 0
     soft_pin: target 노드 안의 at에 맨다. target이 0이면 월드 자리 at에, at이 NULL이면 지금 자리(노드가 있으면 그 노드와의 지금 자리)에
     soft_free: 푼다. point가 음수면 모두. soft_push: 모든 점의 빠르기를 바꾼다 (m/s) */
  int32_t (*soft_info)(void* host, uint64_t node, int32_t* row);
  int32_t (*soft_point)(void* host, uint64_t node, int32_t point, double out[6]);
  int32_t (*soft_pin)(void* host, uint64_t node, int32_t point, uint64_t target, const double* at);
  int32_t (*soft_free)(void* host, uint64_t node, int32_t point);
  int32_t (*soft_push)(void* host, uint64_t node, const double v[3]);
  /* 온라인: 다른 컴퓨터의 값으로 움직이는 노드
     puppet: 물리가 스스로 옮기지 않는다 (움직이는 몸체는 제자리에 놓인 대로, 캐릭터는 character_step으로만). on이 0이면 되돌린다
     character_step: 캐릭터 하나만 바로 dt만큼 걷는다. replay면 지난 걸음을 다시 걷는 것이라 남을 밀거나 닿은 일을 알리지 않는다
     character_restore: 발 자리, 빠르기, 땅에 섰는지를 그대로 되돌린다 */
  int32_t (*puppet)(void* host, uint64_t id, int32_t on);
  int32_t (*character_step)(void* host, uint64_t id, double dt, int32_t replay);
  int32_t (*character_restore)(void* host, uint64_t id, const PrismGameCharacterState* state);
} PrismGameHostV1;

typedef struct PrismGameRunnerV1 {
  uint32_t struct_size;
  void* user;
  int32_t (*start)(void* user, const PrismGameHostV1* host); /* 0이면 돌지 않는다 */
  void (*fixed_update)(void* user, double dt);
  void (*contacts)(void* user, const PrismGameContact* list, uint32_t count);
  void (*update)(void* user, double dt);
  void (*stop)(void* user);
  /* 뒤에 더한 것 (struct_size로 있는지 본다): 고정 단계에서 지나간 클립 사건 */
  void (*anim_events)(void* user, const PrismGameAnimEvent* list, uint32_t count);
} PrismGameRunnerV1;

#ifdef __cplusplus
}
#endif

#endif /* PRISM_GAME_ABI_H */
