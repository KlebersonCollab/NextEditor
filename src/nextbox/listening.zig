//! The ports that listen inside the container, as Linux says them in /proc/net/tcp and tcp6.
const std = @import("std");
const linux = std.os.linux;

pub const Ports = std.StaticBitSet(65536);

pub fn look(ports: *Ports) void {
    ports.* = .initEmpty();
    read("/proc/net/tcp", ports);
    read("/proc/net/tcp6", ports);
}

fn read(path: [*:0]const u8, ports: *Ports) void {
    const opened = linux.open(path, .{ .CLOEXEC = true }, 0);
    if (linux.E.init(opened) != .SUCCESS) return; // such as tcp6 without IPv6
    const file: i32 = @intCast(opened);
    defer _ = linux.close(file);
    var buffer: [16 * 1024]u8 = undefined;
    var kept: usize = 0;
    while (true) {
        const count = linux.read(file, buffer[kept..].ptr, buffer.len - kept);
        if (linux.E.init(count) != .SUCCESS or count == 0) return;
        const all = buffer[0 .. kept + count];
        var from: usize = 0;
        while (std.mem.indexOfScalarPos(u8, all, from, '\n')) |end| : (from = end + 1) {
            if (portOf(all[from..end])) |port| ports.set(port);
        }
        kept = all.len - from;
        if (kept == buffer.len) kept = 0; // no line of Linux is so long
        std.mem.copyForwards(u8, buffer[0..kept], all[all.len - kept ..]);
    }
}

/// What a connection to 127.0.0.1 or ::1 reaches. Not 127.0.0.11, where Docker itself answers for names.
const reached = [_][]const u8{
    "00000000",
    "0100007F",
    "00000000000000000000000000000000",
    "00000000000000000000000001000000",
    "0000000000000000FFFF000000000000",
    "0000000000000000FFFF00000100007F",
};

/// A line is such as "0: 0100007F:1F90 00000000:0000 0A ...", where 0A is one that listens.
fn portOf(line: []const u8) ?u16 {
    var words = std.mem.tokenizeScalar(u8, line, ' ');
    _ = words.next() orelse return null;
    const local = words.next() orelse return null;
    _ = words.next() orelse return null;
    if (!std.mem.eql(u8, words.next() orelse return null, "0A")) return null;
    const colon = std.mem.indexOfScalar(u8, local, ':') orelse return null;
    for (reached) |address| {
        if (std.mem.eql(u8, local[0..colon], address)) return std.fmt.parseInt(u16, local[colon + 1 ..], 16) catch null;
    }
    return null;
}
