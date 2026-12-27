# QuickJS-ng에 디버그 걸쇠를 넣은 사본을 만든다: quickjs.c, quickjs-opcode.h, prism_quickjs_debug.h
#
# - JS_SetDebugLines(rt, true)일 때 읽은 코드에는 문장마다 OP_debug_line이 들어간다. 아니면 바이트코드가 원래와 같다.
# - 그 자리에 오면 JSDebugHooks.line을 부른다. 읽을 때는 문장이 있는 줄을 JSDebugHooks.found로 알린다.
# - JS_DebugFrame, JS_DebugVars로 부른 차례와 변수를 읽는다 (값은 빌려주는 것).
function(prism_quickjs_replace var from to)
  string(FIND "${${var}}" "${from}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "QuickJS-ng 소스에서 디버그 걸쇠를 넣을 자리를 찾지 못함:\n${from}")
  endif()
  string(REPLACE "${from}" "${to}" out "${${var}}")
  set(${var} "${out}" PARENT_SCOPE)
endfunction()

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/PrismQuickJSDebug.cmake)
file(READ ${PRISM_QUICKJS_DIR}/quickjs-opcode.h js_op)
prism_quickjs_replace(js_op "DEF(            nop, 1, 0, 0, none)" "DEF(     debug_line, 5, 0, 0, u32)\nDEF(            nop, 1, 0, 0, none)")

file(READ ${PRISM_QUICKJS_DIR}/quickjs.c js_c)
prism_quickjs_replace(js_c "#include \"quickjs.h\"\n" "#include \"quickjs.h\"\n#include \"prism_quickjs_debug.h\"\n")
prism_quickjs_replace(js_c "    JSInterruptHandler *interrupt_handler;\n" "    JSInterruptHandler *interrupt_handler;\n    bool debug_lines;\n    JSDebugHooks debug;\n")
prism_quickjs_replace(js_c "    switch(tok = s->token.val) {\n    case '{':\n        if (js_parse_block(s))" [=[    if (ctx->rt->debug_lines && s->token.val != '{' && s->token.val != ';' && s->token.val != TOK_FUNCTION) {
        emit_source_loc(s);
        emit_op(s, OP_debug_line);
        emit_u32(s, s->token.line_num);
        if (ctx->rt->debug.found)
            ctx->rt->debug.found(ctx->rt->debug.opaque, s->filename, s->token.line_num);
    }

    switch(tok = s->token.val) {
    case '{':
        if (js_parse_block(s))]=])
prism_quickjs_replace(js_c "        CASE(OP_nop):\n            BREAK;\n" [=[        CASE(OP_debug_line):
            if (unlikely(ctx->rt->debug.line != NULL)) {
                sf->cur_pc = pc;
                ctx->rt->debug.line(ctx, ctx->rt->debug.opaque, get_u32(pc), this_obj);
            }
            pc += 4;
            BREAK;
        CASE(OP_nop):
            BREAK;
]=])
string(APPEND js_c [=[

/* ---- Prism: 디버그 걸쇠 */
void JS_SetDebugLines(JSRuntime *rt, bool on) { rt->debug_lines = on; }
void JS_SetDebugHooks(JSRuntime *rt, const JSDebugHooks *hooks) { rt->debug = *hooks; }

static JSStackFrame *debug_frame(JSContext *ctx, int level, JSFunctionBytecode **b)
{
    JSStackFrame *sf = ctx->rt->current_stack_frame;
    for (; sf; sf = sf->prev_frame) {
        JSObject *p;
        if (JS_VALUE_GET_TAG(sf->cur_func) != JS_TAG_OBJECT)
            continue;
        p = JS_VALUE_GET_OBJ(sf->cur_func);
        if (!js_class_has_bytecode(p->class_id))
            continue;
        if (level-- == 0) {
            *b = p->u.func.function_bytecode;
            return sf;
        }
    }
    return NULL;
}

bool JS_DebugFrame(JSContext *ctx, int level, JSDebugFrame *out)
{
    JSFunctionBytecode *b;
    JSStackFrame *sf = debug_frame(ctx, level, &b);
    int col;
    if (!sf)
        return false;
    out->file = b->filename;
    out->func = sf->cur_func;
    out->line = sf->cur_pc ? find_line_num(ctx, b, sf->cur_pc - b->byte_code_buf - 1, &col) : b->line_num;
    return true;
}

void JS_DebugVars(JSContext *ctx, int level, JSDebugVarFunc *fn, void *opaque)
{
    JSFunctionBytecode *b;
    JSStackFrame *sf = debug_frame(ctx, level, &b);
    JSVarRef **refs;
    int i;
    if (!sf)
        return;
    refs = JS_VALUE_GET_OBJ(sf->cur_func)->u.func.var_refs;
    for (i = 0; i < b->arg_count; i++)
        fn(ctx, opaque, b->vardefs[i].var_name, JS_DEBUG_ARG, sf->arg_buf[i]);
    for (i = 0; i < b->var_count; i++)
        fn(ctx, opaque, b->vardefs[b->arg_count + i].var_name, JS_DEBUG_LOCAL, sf->var_buf[i]);
    for (i = 0; refs && i < b->closure_var_count; i++) {
        int t = b->closure_var[i].closure_type;
        if (refs[i] && t != JS_CLOSURE_GLOBAL_REF && t != JS_CLOSURE_GLOBAL_DECL && t != JS_CLOSURE_GLOBAL)
            fn(ctx, opaque, b->closure_var[i].var_name, JS_DEBUG_OUTER, *refs[i]->pvalue);
    }
}
]=])
set(js_h [=[
/* Prism이 QuickJS-ng에 넣은 디버그 걸쇠 (cmake/PrismQuickJSDebug.cmake가 만든다) */
#ifndef PRISM_QUICKJS_DEBUG_H
#define PRISM_QUICKJS_DEBUG_H
#include "quickjs.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct JSDebugHooks {
    /* 문장을 돌리기 바로 전. this_val은 빌린 값 */
    void (*line)(JSContext *ctx, void *opaque, uint32_t line, JSValueConst this_val);
    /* 코드를 읽는 동안 문장이 있는 줄마다 */
    void (*found)(void *opaque, const char *file, uint32_t line);
    void *opaque;
} JSDebugHooks;
typedef struct JSDebugFrame {
    JSAtom file;       /* 빌린 값 */
    JSValueConst func; /* 빌린 값 */
    int line;
} JSDebugFrame;
enum { JS_DEBUG_ARG, JS_DEBUG_LOCAL, JS_DEBUG_OUTER };
typedef void JSDebugVarFunc(JSContext *ctx, void *opaque, JSAtom name, int kind, JSValueConst value);
/* 이 뒤에 읽는 코드에 줄 표시를 넣는다 */
JS_EXTERN void JS_SetDebugLines(JSRuntime *rt, bool on);
JS_EXTERN void JS_SetDebugHooks(JSRuntime *rt, const JSDebugHooks *hooks);
/* level 0이 지금 도는 함수. 없으면 false */
JS_EXTERN bool JS_DebugFrame(JSContext *ctx, int level, JSDebugFrame *out);
JS_EXTERN void JS_DebugVars(JSContext *ctx, int level, JSDebugVarFunc *fn, void *opaque);
#ifdef __cplusplus
}
#endif
#endif
]=])
foreach(k op c h)
  if(k STREQUAL "op")
    set(js_file quickjs-opcode.h)
  elseif(k STREQUAL "c")
    set(js_file quickjs.c)
  else()
    set(js_file prism_quickjs_debug.h)
  endif()
  set(js_old "")
  if(EXISTS ${prism_quickjs_patched}/${js_file})
    file(READ ${prism_quickjs_patched}/${js_file} js_old)
  endif()
  if(NOT js_old STREQUAL "${js_${k}}")  # 같으면 그대로 두어 다시 빌드하지 않는다
    file(WRITE ${prism_quickjs_patched}/${js_file} "${js_${k}}")
  endif()
endforeach()
