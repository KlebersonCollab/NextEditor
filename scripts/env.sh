# Finds the Zig that builds the editor. ZIG names another one.
if [ -z "${ZIG:-}" ]; then
    ZIG=$(command -v zig) || ZIG=$(command ls "$LOCALAPPDATA"/Microsoft/WinGet/Packages/zig.zig*/zig-x86_64-windows-0.15.2/zig.exe 2>/dev/null | head -1)
fi
[ -n "$ZIG" ] || { echo "Zig 0.15.2 was not found"; exit 1; }
