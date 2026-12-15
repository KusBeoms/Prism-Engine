# 입력 JSON을 C++ 문자열 상수로 담은 헤더를 만든다. MSVC의 한 리터럴 길이 제한 때문에 4000자씩 나눠 붙인다.
# 사용: cmake -DIN=<json> -DOUT=<hpp> -DNAME=<상수 이름> -P embed_json.cmake
file(READ "${IN}" text)
string(STRIP "${text}" text)
string(LENGTH "${text}" len)
set(body "")
set(pos 0)
while(pos LESS len)
  string(SUBSTRING "${text}" ${pos} 4000 piece)
  string(APPEND body "  R\"PRISMJSON(${piece})PRISMJSON\"\n")
  math(EXPR pos "${pos} + 4000")
endwhile()
file(WRITE "${OUT}.tmp" "// ${IN}에서 만든 파일. 고치지 말 것.\n#pragma once\ninline constexpr char ${NAME}[] =\n${body};\n")
file(COPY_FILE "${OUT}.tmp" "${OUT}" ONLY_IF_DIFFERENT)
