#!/usr/bin/env bash
# 윈도우 러너에 소프트웨어 Vulkan 드라이버를 등록한다 (player.yml, release.yml의 켜 보기 검사용. 배포물에는 넣지 않는다).
# Electron에 든 SwiftShader는 엔진의 셰이더 준비에만 10분 가까이 걸려 Mesa lavapipe(mesa-dist-win, MIT)를 쓴다.
set -euo pipefail
tmp="$(cygpath -u "$RUNNER_TEMP")"
curl -fsSL --retry 3 -o "$tmp/mesa.7z" https://github.com/pal1000/mesa-dist-win/releases/download/26.2.8/mesa3d-26.2.8-release-msvc.7z
echo "e4d6da116961fc5ab94c0b94ec3717a2f1c6fb93571d39f7544a20bb56c13c53 *$tmp/mesa.7z" | sha256sum -c -
7z x -y -o"$(cygpath -w "$tmp/mesa")" "$(cygpath -w "$tmp/mesa.7z")" x64 > /dev/null
test -f "$tmp/mesa/x64/lvp_icd.x86_64.json"
# 러너는 관리자 권한이라 로더가 VK_DRIVER_FILES를 무시한다. 레지스트리에 적는다
ICD="$(cygpath -w "$tmp/mesa/x64/lvp_icd.x86_64.json")" powershell -NoProfile -Command '$k = "HKLM:\SOFTWARE\Khronos\Vulkan\Drivers"; New-Item -Force $k | Out-Null; New-ItemProperty -Force -Path $k -Name $env:ICD -Value 0 -PropertyType DWord | Out-Null'
