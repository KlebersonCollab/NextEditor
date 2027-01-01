//! A server in a container, for the tests of ports with the true Docker: it listens only on 127.0.0.1:5000 there, with a queue of 128, and
//! sends back what it gets. Each connection has a process of its own.
const std = @import("std");
const linux = std.os.linux;

pub fn main() void {
    const ignored: linux.Sigaction = .{ .handler = .{ .handler = linux.SIG.IGN }, .mask = linux.sigemptyset(), .flags = linux.SA.NOCLDWAIT };
    _ = linux.sigaction(linux.SIG.CHLD, &ignored, null);
    const listener: i32 = @intCast(linux.socket(linux.AF.INET, linux.SOCK.STREAM, 0));
    const address: linux.sockaddr.in = .{ .port = std.mem.nativeToBig(u16, 5000), .addr = std.mem.nativeToBig(u32, 0x7F000001) };
    if (linux.E.init(linux.bind(listener, @ptrCast(&address), @sizeOf(linux.sockaddr.in))) != .SUCCESS) return;
    _ = linux.listen(listener, 128);
    while (true) {
        const taken = linux.accept4(listener, null, null, 0);
        if (linux.E.init(taken) != .SUCCESS) continue;
        if (linux.fork() == 0) {
            _ = linux.close(listener);
            echo(@intCast(taken));
        }
        _ = linux.close(@intCast(taken));
    }
}

fn echo(socket: i32) noreturn {
    var part: [32 * 1024]u8 = undefined;
    while (true) {
        const count = linux.read(socket, &part, part.len);
        if (linux.E.init(count) != .SUCCESS or count == 0) linux.exit_group(0);
        var at: usize = 0;
        while (at < count) {
            const sent = linux.write(socket, part[at..].ptr, count - at);
            if (linux.E.init(sent) != .SUCCESS) linux.exit_group(0);
            at += sent;
        }
    }
}
