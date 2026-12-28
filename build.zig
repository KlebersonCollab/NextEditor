const std = @import("std");

/// Build of NextEditor.
///
///   zig build                      build into zig-out/bin, with the files that come with the editor beside it
///   zig build run -- <folder>      build and open it
///   zig build --prefix app         build another copy, so that the one that is open does not hold its files
pub fn build(b: *std.Build) void {
    const target = b.standardTargetOptions(.{});
    const optimize = b.option(std.builtin.OptimizeMode, "optimize", "Optimization mode") orelse .ReleaseFast;
    if (target.result.os.tag != .windows) @panic("the editor runs only on Windows for now");

    const module = b.createModule(.{ .target = target, .optimize = optimize, .link_libc = true, .link_libcpp = true });
    for ([_][]const u8{ "imgui", "imgui/backends", "imgui/misc/cpp", "stb", "nlohmann" }) |path|
        module.addSystemIncludePath(b.path(b.fmt("thirdparty/{s}", .{path})));
    module.addCSourceFiles(.{ .root = b.path("thirdparty/imgui"), .files = &.{
        "imgui.cpp",                     "imgui_draw.cpp",              "imgui_tables.cpp", "imgui_widgets.cpp",
        "backends/imgui_impl_win32.cpp", "backends/imgui_impl_dx11.cpp", "misc/cpp/imgui_stdlib.cpp",
    }, .flags = &.{ "-std=c++23", "-DIMGUI_IMPL_WIN32_DISABLE_GAMEPAD", "-DIMGUI_ENABLE_TEST_ENGINE", "-DIMGUI_USE_WCHAR32" } });

    // Includes name the folder: #include "code/code_view.h"
    module.addIncludePath(b.path("src"));
    module.addCSourceFiles(.{ .root = b.path("src"), .files = sources(b, "src", "", &.{ updater, asker, "nexthost/", "nextvoice/" }), .flags = &flags });
    for ([_][]const u8{ "d3d11", "d2d1", "dxgi", "d3dcompiler_47", "dwmapi", "imm32", "gdi32", "user32", "shell32", "ole32", "psapi", "winhttp", "comdlg32", "dbghelp", "advapi32", "bcrypt", "crypt32", "ntdll", "wevtapi", "version" }) |library|
        module.linkSystemLibrary(library, .{});
    module.addWin32ResourceFile(.{ .file = b.path("assets/nexteditor.rc") });

    // The manifest makes Windows give its messages in UTF-8. In the language of the person they have accents, which break JSON.
    const exe = b.addExecutable(.{ .name = "nexteditor", .root_module = module, .win32_manifest = b.path("src/platform/utf8.manifest") });
    exe.subsystem = .Windows;
    b.installArtifact(exe);
    for ([_][]const u8{ "assets", "bin", "settings", "python", "plugin_template" }) |folder|
        b.installDirectory(.{ .source_dir = b.path(folder), .install_dir = .bin, .install_subdir = folder, .exclude_extensions = &.{ ".pyc", ".rc" } });
    // Python for the mods. The editor loads it when the first one runs, so nothing is linked with it.
    b.installDirectory(.{ .source_dir = b.dependency("python", .{}).path("."), .install_dir = .bin, .install_subdir = "python/runtime", .exclude_extensions = &.{ ".cat", "pythonw.exe" } });

    const update = b.createModule(.{ .target = target, .optimize = optimize, .link_libc = true, .link_libcpp = true });
    update.addIncludePath(b.path("src"));
    update.addCSourceFiles(.{ .root = b.path("src"), .files = &.{ updater, "platform/files.cpp", "platform/process.cpp" }, .flags = &flags });
    for ([_][]const u8{ "user32", "shell32", "ole32", "advapi32" }) |library| update.linkSystemLibrary(library, .{});
    update.addWin32ResourceFile(.{ .file = b.path("assets/nexteditor.rc") });
    const update_exe = b.addExecutable(.{ .name = "nextupdate", .root_module = update, .win32_manifest = b.path("src/platform/utf8.manifest") });
    update_exe.subsystem = .Windows;
    b.installArtifact(update_exe);

    // A console program, because ssh reads its answer from the output.
    const askpass = b.createModule(.{ .target = target, .optimize = optimize, .link_libc = true, .link_libcpp = true });
    askpass.addIncludePath(b.path("src"));
    askpass.addCSourceFiles(.{ .root = b.path("src"), .files = &.{asker}, .flags = &flags });
    askpass.linkSystemLibrary("shell32", .{});
    askpass.addWin32ResourceFile(.{ .file = b.path("assets/nexteditor.rc") });
    const askpass_exe = b.addExecutable(.{ .name = "nextaskpass", .root_module = askpass, .win32_manifest = b.path("src/platform/utf8.manifest") });
    askpass_exe.subsystem = .Console;
    b.installArtifact(askpass_exe);

    // The host. A part of it is a folder in src/nexthost/, and needs nothing here unless it uses more of the editor.
    const host = b.createModule(.{ .target = target, .optimize = optimize, .link_libc = true, .link_libcpp = true });
    host.addIncludePath(b.path("src"));
    for ([_][]const u8{ "stb", "nlohmann" }) |path| host.addSystemIncludePath(b.path(b.fmt("thirdparty/{s}", .{path})));
    host.addCSourceFiles(.{ .root = b.path("src"), .files = sources(b, "src", "nexthost/", &.{}), .flags = &flags });
    host.addCSourceFiles(.{ .root = b.path("src"), .files = sources(b, "src", "platform/", &draws), .flags = &flags });
    host.addCSourceFiles(.{ .root = b.path("src"), .files = &shared_with_host, .flags = &flags });
    for ([_][]const u8{ "user32", "shell32", "ole32", "psapi", "winhttp", "dbghelp", "advapi32", "bcrypt", "crypt32", "ntdll", "wevtapi" }) |library| host.linkSystemLibrary(library, .{});
    host.addWin32ResourceFile(.{ .file = b.path("assets/nexteditor.rc") });
    const host_exe = b.addExecutable(.{ .name = "nexthost", .root_module = host, .win32_manifest = b.path("src/platform/utf8.manifest") });
    host_exe.subsystem = .Windows;
    b.installArtifact(host_exe);

    const run = b.addRunArtifact(exe);
    run.step.dependOn(b.getInstallStep());
    if (b.args) |args| run.addArgs(args);
    b.step("run", "Build and open the editor").dependOn(&run.step);
}

/// The program nextupdate.exe, which is not a part of the editor.
const updater = "update/update_main.cpp";
/// The program nextaskpass.exe, which answers ssh for the editor.
const asker = "git/askpass_main.cpp";
/// What needs a window, so the host has none of it.
const draws = [_][]const u8{ "platform/host.cpp", "platform/ico.cpp", "platform/live_texture.cpp", "platform/read_picture.cpp", "platform/screen_beat.cpp" };
/// What the host uses of the other folders of the editor.
const shared_with_host = [_][]const u8{ "agent/claude_link.cpp", "remote/channel.cpp", "remote/parameters.cpp", "settings/settings.cpp" };
const flags = [_][]const u8{ "-std=c++23", "-Wall", "-Wextra", "-Werror", "-DUNICODE", "-D_UNICODE", "-DNOMINMAX", "-DWIN32_LEAN_AND_MEAN", "-DIMGUI_ENABLE_TEST_ENGINE", "-DIMGUI_USE_WCHAR32" };

/// Every .cpp of a folder whose path in it begins with `start` and with none of `others`, in the same order each time so that the
/// cache is of use.
fn sources(b: *std.Build, folder: []const u8, start: []const u8, others: []const []const u8) []const []const u8 {
    var files: std.ArrayList([]const u8) = .empty;
    var root = b.build_root.handle.openDir(folder, .{ .iterate = true }) catch @panic("no folder of sources");
    defer root.close();
    var walker = root.walk(b.allocator) catch @panic("out of memory");
    next: while (walker.next() catch @panic("the sources cannot be read")) |entry| {
        if (entry.kind != .file or !std.mem.endsWith(u8, entry.basename, ".cpp")) continue;
        const path = b.dupe(entry.path);
        std.mem.replaceScalar(u8, path, '\\', '/');
        if (!std.mem.startsWith(u8, path, start)) continue;
        for (others) |other| if (std.mem.startsWith(u8, path, other)) continue :next;
        files.append(b.allocator, path) catch @panic("out of memory");
    }
    std.mem.sort([]const u8, files.items, {}, struct {
        fn before(_: void, left: []const u8, right: []const u8) bool {
            return std.mem.lessThan(u8, left, right);
        }
    }.before);
    return files.items;
}
