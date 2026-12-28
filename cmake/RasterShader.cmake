# cmake -DWGSL=<파일> -DOUT=<.wgsl> -P RasterShader.cmake
# 레이트레이싱을 켜지 않은 화면용 판을 만든다: "const RAYS: bool = true;" 한 줄을 false로 바꾼다.
# 광선 코드가 통째로 빠져 셰이더가 작아지고 레지스터를 덜 쓴다. 그림은 광선 비트가 0인 원래 판과 같다.
file(READ "${WGSL}" src)
string(REPLACE "const RAYS: bool = true;" "const RAYS: bool = false;" out "${src}")
if(out STREQUAL src)
  message(FATAL_ERROR "${WGSL}: 'const RAYS: bool = true;' 줄이 없다")
endif()
file(WRITE "${OUT}" "${out}")
