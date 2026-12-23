/*
 * Prism Engine 플러그인 C ABI (v1).
 *
 * 플러그인과 엔진(호스트)은 이 헤더의 C 구조체와 함수 포인터로만 대화한다.
 * 경계를 넘는 값은 POD와 UTF-8 문자열(명령 인자·결과는 JSON 문자열)뿐이다.
 *
 * 네이티브 개발 빌드: 플러그인은 공유 라이브러리이고 `prism_plugin_v1_entry`를 내보낸다.
 * 웹과 출시 빌드: 같은 코드를 정적으로 묶고, 진입점 이름에 플러그인 id가 붙는다
 *   (`prism_plugin_v1_entry_<id>`). 빌드가 만든 등록 표가 이 함수들을 부른다.
 */
#ifndef PRISM_PLUGIN_ABI_H
#define PRISM_PLUGIN_ABI_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 구조체 배치가 바뀌면 올린다. 로더는 같은 값만 받는다. */
#define PRISM_PLUGIN_ABI_V1 1u
/* 호스트 API에 함수가 더해지면 올린다. 플러그인은 자기가 아는 값 이하를 요구한다. */
#define PRISM_ENGINE_API_VERSION 3u

typedef enum PrismLogLevel {
  PRISM_LOG_DEBUG = 0,
  PRISM_LOG_INFO = 1,
  PRISM_LOG_WARN = 2,
  PRISM_LOG_ERROR = 3
} PrismLogLevel;

/* 명령 하나를 실행하는 동안만 살아 있는 결과 상자. */
typedef struct PrismCommandCtx PrismCommandCtx;

/* 0이면 성공. 결과는 host->command_result, 실패 사유는 host->command_error로 넘긴다. */
typedef int32_t (*PrismCommandFn)(void* user, const char* args_json, PrismCommandCtx* ctx);

typedef struct PrismCommandDesc {
  const char* name;        /* 'scope.verb' 꼴. '_'는 쓰지 않는다 (MCP 도구 이름이 '.'을 '_'로 바꾼 것) */
  const char* description; /* 에디터 도움말과 MCP 도구 설명 */
  const char* schema_json; /* 입력 JSON Schema. 에디터 입력 칸과 MCP 입력 스키마를 여기서 만든다 */
  PrismCommandFn fn;
  void* user;
} PrismCommandDesc;

/* 토픽 메시지는 프레임마다 모았다가 dispatch 때 한 번에 전달한다. msg는 그 호출 동안만 유효하다. */
typedef void (*PrismTopicFn)(void* user, const void* msg, uint32_t size);

typedef struct PrismHostApiV1 {
  uint32_t struct_size; /* sizeof(PrismHostApiV1): 뒤에 함수가 더해져도 앞부분은 그대로 */
  uint32_t engine_api;  /* PRISM_ENGINE_API_VERSION */
  void* host;           /* 아래 함수의 첫 인자로 그대로 넘긴다 */

  void (*log)(void* host, PrismLogLevel level, const char* plugin, const char* message);

  /* 0이면 성공. 같은 이름이 이미 있으면 실패한다. 문자열은 호스트가 복사한다. */
  int32_t (*register_command)(void* host, const PrismCommandDesc* desc);
  void (*command_result)(PrismCommandCtx* ctx, const char* json);
  void (*command_error)(PrismCommandCtx* ctx, const char* message);

  /* 이름을 한 번 id로 바꿔 두고, 핫 패스에서는 id만 쓴다. */
  uint32_t (*topic_id)(void* host, const char* name);
  int32_t (*subscribe)(void* host, uint32_t topic, PrismTopicFn fn, void* user);
  /* 메시지를 복사해 이번 프레임 버퍼에 쌓는다. */
  void (*publish)(void* host, uint32_t topic, const void* msg, uint32_t size);

  /* 엔진 API 2부터. struct_size로 있는지 확인한다.
   * 다시 불러오기(핫 리로드)를 넘어 남는 플러그인별 저장 칸. shutdown에서 state_put으로 넣고,
   * 다음 register_plugin에서 state_get으로 꺼낸다. 값은 아무 UTF-8 문자열(보통 JSON).
   * state_get이 돌려준 포인터는 다음 state_put 전까지만 유효하다. 없으면 NULL. */
  void (*state_put)(void* host, const char* key, const char* value);
  const char* (*state_get)(void* host, const char* key);

  /* 엔진 API 3부터. 이름 붙은 서비스(C 함수 표). 내놓은 플러그인이 내려갈 때 NULL로 거둔다.
   * 받는 쪽은 쓸 때마다 다시 묻는다(플러그인이 다시 불러와질 수 있다). 없으면 NULL. */
  void (*service_put)(void* host, const char* name, const void* table);
  const void* (*service_get)(void* host, const char* name);
} PrismHostApiV1;

typedef struct PrismPluginV1 {
  uint32_t abi;            /* PRISM_PLUGIN_ABI_V1 */
  const char* name;        /* 'prism.gfx' 꼴 */
  const char* version;     /* semver */
  uint32_t engine_api;     /* 이 플러그인이 요구하는 최소 엔진 API 버전 */
  const char* const* depends; /* 먼저 등록돼야 하는 플러그인 이름들 */
  uint32_t depends_count;
  /* 명령과 구독을 등록한다. state에 플러그인 상태를 돌려준다. 0이면 성공. */
  int32_t (*register_plugin)(const PrismHostApiV1* host, void** state);
  void (*shutdown)(void* state);
} PrismPluginV1;

typedef const PrismPluginV1* (*PrismPluginEntryFn)(void);

#if defined(_WIN32)
#define PRISM_PLUGIN_EXPORT __declspec(dllexport)
#else
#define PRISM_PLUGIN_EXPORT __attribute__((visibility("default")))
#endif

#define PRISM_PLUGIN_CAT_(a, b) a##b
#define PRISM_PLUGIN_CAT(a, b) PRISM_PLUGIN_CAT_(a, b)

/*
 * PRISM_PLUGIN_ENTRY(id) { return &desc; }
 * 공유 라이브러리 빌드(PRISM_PLUGIN_SHARED)에서는 prism_plugin_v1_entry,
 * 정적 빌드에서는 prism_plugin_v1_entry_<id>를 만든다.
 */
#if defined(PRISM_PLUGIN_SHARED)
#define PRISM_PLUGIN_ENTRY(id) PRISM_PLUGIN_EXPORT const PrismPluginV1* prism_plugin_v1_entry(void)
#else
#define PRISM_PLUGIN_ENTRY(id) const PrismPluginV1* PRISM_PLUGIN_CAT(prism_plugin_v1_entry_, id)(void)
#endif

/* --- 호스트가 밖(에디터, MCP 다리, JS)에 내보내는 C 함수 --- */

/* 명령을 부르고 결과 JSON을 돌려준다. {"ok":true,"result":...} 또는 {"ok":false,"error":"..."}.
 * 돌려준 문자열은 prism_string_free로 푼다. */
char* prism_command_call(const char* name, const char* args_json);
/* 누가 부르는지(origin: "editor", "mcp", "script", "api")를 밝혀 부른다. 에디터 코어가 있으면
 * 실행 취소 기록, MCP 읽기 전용·승인 같은 규칙이 origin을 보고 정해진다. prism_command_call은 "api"다. */
char* prism_command_call_as(const char* name, const char* args_json, const char* origin);
/* 등록된 명령 목록 JSON 배열(ok로 감싸지 않는다): [{"name","tool","description","plugin","schema"}...] */
char* prism_command_list(void);
void prism_string_free(char* s);

#ifdef __cplusplus
}
#endif

#endif /* PRISM_PLUGIN_ABI_H */
