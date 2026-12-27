#!/usr/bin/env bash
# Checks the types of single source files, without building the program:
#   scripts/check.sh src/code/syntax.cpp src/code/text_buffer.cpp
# Without a file it checks everything in src.
set -u
cd "$(dirname "$0")/.."
zig=$(command -v zig || ls "$LOCALAPPDATA"/Microsoft/WinGet/Packages/zig*/*/zig.exe 2>/dev/null | head -1)
[ -n "$zig" ] || { echo "zig was not found" >&2; exit 2; }
[ $# -gt 0 ] || mapfile -t files < <(find src -name '*.cpp')
[ $# -eq 0 ] || files=("$@")
flags=(-target x86_64-windows-gnu -std=c++23 -O0 -c -Wall -Wextra -Werror -Wno-unused-command-line-argument -DUNICODE -D_UNICODE -DNOMINMAX -DWIN32_LEAN_AND_MEAN -DIMGUI_ENABLE_TEST_ENGINE
       -Isrc -isystem thirdparty/imgui -isystem thirdparty/imgui/backends -isystem thirdparty/imgui/misc/cpp -isystem thirdparty/stb -isystem thirdparty/nlohmann)
export zig; failed=0
mkdir -p .zig-cache/check
check() { "$zig" c++ "${@:2}" "$1" -o ".zig-cache/check/$(echo "$1" | tr '/' '_').o"; }
export -f check
printf '%s\0' "${files[@]}" | xargs -0 -P 8 -I{} bash -c 'check "$@"' _ {} "${flags[@]}" || failed=1
[ $failed -eq 0 ] && echo "ok: ${#files[@]} files"
exit $failed
