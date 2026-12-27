# 0001. C++23, Dear ImGui and Direct3D 11, built with Zig

**Status:** accepted, 2026-12-27

## Context

The editor could be written in C++ or in Rust. The author already has a working native editor in C++ inside UzEngine: Claude client, accounts, terminal, text editor, plugins, settings, remote control and a theme with the metrics of VS Code. The part that is useful here is about 22,000 lines.

## Decision

C++23 with Dear ImGui and Direct3D 11, compiled with Zig 0.15.2, starting from those modules. Windows first.

## Reasons

- Rust would mean writing all of that again before reaching the same point.
- Zig brings the C++ compiler and the build system in one download, and rebuilds only what changed.
- Direct3D 11 works on every Windows 10 and 11 computer, and an editor needs nothing newer.

## Cost

- Memory safety is on us. Mitigation: warnings are errors, risky work runs in other processes, and crashes leave a report.
- Linux and macOS will need another window and drawing backend. Dear ImGui has both.
