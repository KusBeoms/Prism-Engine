# 입력 파일을 C++ 바이트 배열로 담은 헤더를 만든다.
# 사용: cmake -DIN=<파일> -DOUT=<hpp> -DNAME=<상수 이름> -P embed_bytes.cmake
file(READ "${IN}" hex HEX)
string(REGEX REPLACE "(..)" "0x\\1," body "${hex}")
file(WRITE "${OUT}.tmp" "// ${IN}에서 만든 파일. 고치지 말 것.\n#pragma once\n#include <cstdint>\ninline constexpr uint8_t ${NAME}[] = {\n${body}};\n")
file(COPY_FILE "${OUT}.tmp" "${OUT}" ONLY_IF_DIFFERENT)
