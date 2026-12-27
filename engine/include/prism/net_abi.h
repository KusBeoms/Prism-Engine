/* 여럿이 하는 게임의 연결 (prism.net 플러그인의 서비스, C ABI).
 *
 * 게임 스크립트 실행기가 방을 만들고 글을 주고받는다. 진짜 웹소켓은 앱의 페이지(브라우저·웹뷰)가 열고,
 * 프레임마다 한 번 net.pump 명령으로 들어온 글과 나갈 글을 바꾼다. 글은 차례대로, 빠짐없이 온다.
 * 스크립트는 주소를 고르지 못한다: 사람이 net.server.set으로 정한 서버 하나에만 닿는다.
 */
#ifndef PRISM_NET_ABI_H
#define PRISM_NET_ABI_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PRISM_NET_SERVICE "prism.net.v1"

typedef enum PrismNetPhase { PRISM_NET_OFF = 0, PRISM_NET_OPENING = 1, PRISM_NET_HOST = 2, PRISM_NET_GUEST = 3 } PrismNetPhase;
typedef enum PrismNetEvent {
  PRISM_NET_NONE = 0,
  PRISM_NET_READY = 1, /* 방에 들어왔다. from은 내 번호(방장은 0), text는 방 번호 */
  PRISM_NET_JOIN = 2,  /* from이 들어왔다 */
  PRISM_NET_LEAVE = 3, /* from이 나갔다 */
  PRISM_NET_TEXT = 4,  /* from이 보낸 글 */
  PRISM_NET_END = 5    /* 끊겼거나 들어가지 못했다. text는 까닭 */
} PrismNetEvent;

typedef struct PrismNetMessage {
  PrismNetEvent event;
  int32_t from;
  const char* text; /* 다음 receive 전까지 산다. UTF-8, 끝에 0 */
  uint32_t size;
} PrismNetMessage;

typedef struct PrismNetV1 {
  uint32_t struct_size;
  void* user;
  /* 프로젝트의 서버 주소. 스크립트 플러그인이 입력 표와 함께 저장한다. set은 맞지 않는 주소면 0 */
  const char* (*server)(void* user);
  int32_t (*set_server)(void* user, const char* url);
  /* room이 NULL이면 players명까지 들어오는 방을 만든다. 못 하면 까닭, 되면 NULL (결과는 receive로) */
  const char* (*open)(void* user, const char* room, int32_t players);
  void (*close)(void* user);
  PrismNetPhase (*phase)(void* user);
  /* 방장은 누구에게나(-1은 모두), 손님은 방장(0)에게만 보낸다 */
  void (*send)(void* user, int32_t to, const char* text, uint32_t size);
  /* now는 게임 시간(초): 느린 연결 흉내(net.sim.set)의 시계다 */
  void (*receive)(void* user, double now, PrismNetMessage* out);
} PrismNetV1;

#ifdef __cplusplus
}
#endif
#endif
