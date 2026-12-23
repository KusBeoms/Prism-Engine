# cmake -DWGSL=<파일> -DINC=<shaders/rt_query.inc.wgsl> -DOUT=<.wgsl> -P RayQueryShader.cmake
# 소프트웨어로 BVH를 도는 셰이더에서 하드웨어 광선 질의(VK_KHR_ray_query) 판을 만든다:
# "// ── rt sw begin"부터 "// ── rt sw end" 줄까지를 INC로 바꾸고 맨 앞에 enable과 가속 구조 바인딩을 붙인다.
# 셰이더 고쳐 보기(engine/src/editor/shader_live.cpp의 ray_query_wgsl)가 실행 중에 같은 일을 한다.
file(READ "${WGSL}" src)
file(READ "${INC}" inc)
string(FIND "${src}" "// ── rt sw begin" a)
string(FIND "${src}" "// ── rt sw end" b)
if(a EQUAL -1 OR b LESS a)
  message(FATAL_ERROR "${WGSL}: rt sw begin … rt sw end 표시가 없다")
endif()
string(SUBSTRING "${src}" 0 ${a} head)
string(SUBSTRING "${src}" ${b} -1 tail)
file(WRITE "${OUT}" "enable wgpu_ray_query;\n@group(0) @binding(18) var rt_accel: acceleration_structure;\n${head}${inc}  ${tail}")
