//! nextbox: the program of the editor inside a container (docs/specs/remote-machines.md, Ports and Life). `docker exec -i` starts it. It
//! carries connections over its input and output, says which ports listen, ends runs, and ends itself with its input.
//!
//! It has one thread and waits for nothing but poll(). What comes in is not trusted: a frame that is not as in wire.zig ends it.
const std = @import("std");
const linux = std.os.linux;
const listening = @import("listening.zig");
const runs = @import("runs.zig");
const wire = @import("wire.zig");
const Ring = wire.Ring;

/// A fault of this program ends it with a line and the number 3, which the tests look for.
pub const panic = std.debug.FullPanic(struct {
    fn call(text: []const u8, _: ?usize) noreturn {
        leave(text, 3);
    }
}.call);

const connections_limit = 1024;
const runs_limit = 16;
const look_ms = 1000;
const run_ms = 50;
/// Room that the output keeps for frames without data. What needs more looks before.
const reserve = 4096;
const data_frame = wire.head_size + wire.data_limit;

const Connection = struct {
    id: u32,
    port: u16,
    socket: i32 = -1,
    is_second: bool = false,
    is_connected: bool = false,
    /// What the server has still to take.
    waiting: Ring,
    /// What the server took and the editor does not know yet.
    taken: u32 = 0,
    /// What the editor still has room for.
    credit: u32 = wire.window,
    editor_ended: bool = false,
    is_shut: bool = false,
    server_ended: bool = false,
    is_gone: bool = false,

    /// Tries 127.0.0.1, and then ::1, where a server that was told "localhost" can be. False when none of them answers.
    fn connect(one: *Connection) bool {
        while (true) {
            if (one.socket != -1) {
                _ = linux.close(one.socket);
                one.socket = -1;
                if (one.is_second) return false;
                one.is_second = true;
            }
            const made = linux.socket(if (one.is_second) linux.AF.INET6 else linux.AF.INET, linux.SOCK.STREAM | linux.SOCK.NONBLOCK | linux.SOCK.CLOEXEC, 0);
            if (linux.E.init(made) != .SUCCESS) return false;
            one.socket = @intCast(made);
            const yes: u32 = 1;
            _ = linux.setsockopt(one.socket, linux.IPPROTO.TCP, linux.TCP.NODELAY, std.mem.asBytes(&yes), @sizeOf(u32));
            const port = std.mem.nativeToBig(u16, one.port);
            const first: linux.sockaddr.in = .{ .port = port, .addr = std.mem.nativeToBig(u32, 0x7F000001) };
            const second: linux.sockaddr.in6 = .{ .port = port, .flowinfo = 0, .addr = @as([15]u8, @splat(0)) ++ .{1}, .scope_id = 0 };
            const answer = if (one.is_second) linux.connect(one.socket, &second, @sizeOf(linux.sockaddr.in6)) else linux.connect(one.socket, &first, @sizeOf(linux.sockaddr.in));
            switch (linux.E.init(answer)) {
                .SUCCESS => one.is_connected = true,
                .INPROGRESS, .INTR => {},
                else => continue,
            }
            return true;
        }
    }

    fn isConnectedNow(one: *Connection) bool {
        var problem: i32 = 0;
        var size: linux.socklen_t = @sizeOf(i32);
        const asked = linux.getsockopt(one.socket, linux.SOL.SOCKET, linux.SO.ERROR, std.mem.asBytes(&problem), &size);
        one.is_connected = linux.E.init(asked) == .SUCCESS and problem == 0;
        return one.is_connected;
    }
};

const Run = struct { id: u32, process: i32 };

const Box = struct {
    out: Ring,
    input: []u8,
    input_used: usize = 0,
    /// Where data is read to, before it is in a frame.
    part: []u8,
    connections: std.ArrayList(Connection),
    watched: []linux.pollfd,
    runs: [runs_limit]Run = undefined,
    runs_used: usize = 0,
    ports: listening.Ports = .initEmpty(),
    /// Who is served first, so that one which always has data does not keep the others waiting.
    turn: usize = 0,

    fn find(box: *Box, id: u32) ?*Connection {
        for (box.connections.items) |*one| if (one.id == id and !one.is_gone) return one;
        return null;
    }

    fn forget(box: *Box, one: *Connection, why: []const u8) void {
        box.out.putFrame(.close, one.id, why);
        one.is_gone = true;
    }

    /// Takes the frames that are whole, as long as there is room for what they answer.
    fn takeFrames(box: *Box) void {
        var from: usize = 0;
        while (box.out.room() >= reserve) {
            const all = box.input[from..box.input_used];
            if (all.len < wire.head_size) break;
            const size = std.mem.readInt(u32, all[5..9], .little);
            if (size > wire.data_limit) leave("a frame is too long", 2);
            if (all.len < wire.head_size + size) break;
            box.take(@enumFromInt(all[0]), std.mem.readInt(u32, all[1..5], .little), all[wire.head_size..][0..size]);
            from += wire.head_size + size;
        }
        std.mem.copyForwards(u8, box.input[0 .. box.input_used - from], box.input[from..box.input_used]);
        box.input_used -= from;
    }

    fn take(box: *Box, kind: wire.Kind, id: u32, payload: []const u8) void {
        switch (kind) {
            .open => {
                if (payload.len != 2 or box.find(id) != null) leave("a connection is not opened so", 2);
                box.open(id, std.mem.readInt(u16, payload[0..2], .little));
            },
            .data => if (box.find(id)) |one| {
                if (one.editor_ended or payload.len > one.waiting.room()) leave("more data than was asked for", 2);
                one.waiting.put(payload);
            },
            .window => {
                if (payload.len != 4) leave("a window has 4 bytes", 2);
                if (box.find(id)) |one| one.credit +|= std.mem.readInt(u32, payload[0..4], .little);
            },
            .end => if (box.find(id)) |one| {
                one.editor_ended = true;
            },
            .close => if (box.find(id)) |one| {
                one.is_gone = true;
            },
            .run => {
                if (payload.len == 0 or payload.len > 64) leave("a run has no such name", 2);
                for (payload) |letter| if (!std.ascii.isAlphanumeric(letter)) leave("a run has no such name", 2);
                const process = if (box.runs_used < runs_limit) runs.start(payload) else null;
                if (process) |started| {
                    box.runs[box.runs_used] = .{ .id = id, .process = started };
                    box.runs_used += 1;
                } else box.out.putFrame(.run, id, &.{ 1, 0 });
            },
            else => leave("a frame has no such kind", 2),
        }
    }

    fn open(box: *Box, id: u32, port: u16) void {
        if (box.connections.items.len == connections_limit) return box.out.putFrame(.close, id, "too many connections");
        const bytes = std.heap.page_allocator.alloc(u8, wire.window) catch return box.out.putFrame(.close, id, "no memory");
        var one: Connection = .{ .id = id, .port = port, .waiting = .{ .bytes = bytes } };
        if (!one.connect()) box.forget(&one, "nothing listens there");
        box.connections.appendAssumeCapacity(one);
    }

    fn serve(box: *Box, one: *Connection) void {
        if (!one.is_connected and !one.isConnectedNow()) {
            if (!one.connect()) box.forget(one, "nothing listens there");
            return;
        }
        while (one.waiting.used > 0) {
            const next = one.waiting.next();
            const sent = linux.sendto(one.socket, next.ptr, next.len, linux.MSG.NOSIGNAL, null, 0);
            switch (linux.E.init(sent)) {
                .SUCCESS => {},
                .AGAIN => break,
                .INTR => continue,
                else => return box.forget(one, "the server closed it"),
            }
            one.waiting.drop(sent);
            one.taken += @intCast(sent);
        }
        if (one.taken >= wire.window / 4) {
            var count: [4]u8 = undefined;
            std.mem.writeInt(u32, &count, one.taken, .little);
            box.out.putFrame(.window, one.id, &count);
            one.taken = 0;
        }
        if (box.wantsData(one)) {
            const count = linux.recvfrom(one.socket, box.part.ptr, @min(box.part.len, one.credit), 0, null, null);
            switch (linux.E.init(count)) {
                .SUCCESS => if (count == 0) {
                    one.server_ended = true;
                    box.out.putFrame(.end, one.id, "");
                } else {
                    one.credit -= @intCast(count);
                    box.out.putFrame(.data, one.id, box.part[0..count]);
                },
                .AGAIN, .INTR => {},
                else => box.forget(one, "the server closed it"),
            }
        }
    }

    fn wantsData(box: *const Box, one: *const Connection) bool {
        return !one.server_ended and one.credit > 0 and box.out.room() >= data_frame + reserve;
    }

    /// What poll() looks for. Nothing is a file of -1, because the end of a connection is said also to who did not ask for it.
    fn watch(box: *const Box, one: *Connection) linux.pollfd {
        var events: i16 = 0;
        if (!one.is_connected or one.waiting.used > 0) events |= linux.POLL.OUT;
        if (one.is_connected and box.wantsData(one)) events |= linux.POLL.IN;
        return .{ .fd = if (events == 0 or box.out.room() < reserve) -1 else one.socket, .events = events, .revents = 0 };
    }

    /// Ends the directions that are over, and takes out the connections that are.
    fn tidy(box: *Box) void {
        var i = box.connections.items.len;
        while (i > 0) {
            i -= 1;
            const one = &box.connections.items[i];
            if (!one.is_gone and one.is_connected and one.editor_ended and !one.is_shut and one.waiting.used == 0) {
                _ = linux.shutdown(one.socket, linux.SHUT.WR);
                one.is_shut = true;
            }
            if (!one.is_gone and !(one.is_shut and one.server_ended)) continue;
            if (one.socket != -1) _ = linux.close(one.socket);
            std.heap.page_allocator.free(one.waiting.bytes);
            _ = box.connections.swapRemove(i);
        }
    }

    fn tellRuns(box: *Box) void {
        var i = box.runs_used;
        while (i > 0) {
            i -= 1;
            const result = runs.ended(box.runs[i].process) orelse continue;
            box.out.putFrame(.run, box.runs[i].id, &.{ @intFromBool(result.is_left), @intFromBool(result.is_hidden) });
            box.runs_used -= 1;
            box.runs[i] = box.runs[box.runs_used];
        }
    }

    fn tellPorts(box: *Box, is_first: bool) void {
        var now: listening.Ports = undefined;
        listening.look(&now);
        if (!is_first and now.eql(box.ports)) return;
        box.ports = now;
        var size: usize = 0;
        var all = now.iterator(.{});
        while (all.next()) |port| {
            if (size + 2 > box.part.len) break;
            std.mem.writeInt(u16, box.part[size..][0..2], @intCast(port), .little);
            size += 2;
        }
        box.out.putFrame(.ports, 0, box.part[0..size]);
    }

    fn write(box: *Box) void {
        while (box.out.used > 0) {
            const next = box.out.next();
            const count = linux.write(1, next.ptr, next.len);
            switch (linux.E.init(count)) {
                .SUCCESS => box.out.drop(count),
                .AGAIN => return,
                .INTR => {},
                else => linux.exit_group(0),
            }
        }
    }

    fn read(box: *Box) void {
        const count = linux.read(0, box.input[box.input_used..].ptr, box.input.len - box.input_used);
        switch (linux.E.init(count)) {
            .SUCCESS => if (count == 0) linux.exit_group(0) else {
                box.input_used += count;
            },
            .AGAIN, .INTR => {},
            else => linux.exit_group(0),
        }
    }

    fn live(box: *Box) noreturn {
        var number: [4]u8 = undefined;
        std.mem.writeInt(u32, &number, wire.version, .little);
        box.out.putFrame(.hello, 0, &number);
        box.tellPorts(true);
        var looked = nowMs();
        while (true) {
            const count = box.connections.items.len;
            box.watched[0] = .{ .fd = if (box.input_used < box.input.len) 0 else -1, .events = linux.POLL.IN, .revents = 0 };
            box.watched[1] = .{ .fd = if (box.out.used > 0) 1 else -1, .events = linux.POLL.OUT, .revents = 0 };
            for (box.connections.items, box.watched[2..][0..count]) |*one, *watched| watched.* = box.watch(one);
            const left = looked + look_ms - nowMs();
            const longest: i64 = if (box.runs_used > 0) run_ms else look_ms;
            _ = linux.poll(box.watched.ptr, count + 2, @intCast(std.math.clamp(left, 0, longest)));

            if (box.watched[1].revents != 0) box.write();
            box.turn +%= 1;
            for (0..count) |i| {
                const at = (i + box.turn) % count;
                if (box.watched[at + 2].revents != 0 and box.out.room() >= reserve) box.serve(&box.connections.items[at]);
            }
            if (box.watched[0].revents != 0) box.read();
            box.takeFrames();
            box.tidy();
            if (box.out.room() >= reserve) box.tellRuns();
            if (nowMs() - looked >= look_ms and box.out.room() >= data_frame) {
                box.tellPorts(false);
                looked = nowMs();
            }
            box.write();
        }
    }
};

fn nowMs() i64 {
    var time: linux.timespec = undefined;
    _ = linux.clock_gettime(.MONOTONIC, &time);
    return time.sec * std.time.ms_per_s + @divFloor(time.nsec, std.time.ns_per_ms);
}

fn leave(why: []const u8, code: i32) noreturn {
    for ([_][]const u8{ "nextbox: ", why, "\n" }) |text| _ = linux.write(2, text.ptr, text.len);
    linux.exit_group(code);
}

fn dontWait(file: i32) void {
    const flags = linux.fcntl(file, linux.F.GETFL, 0);
    if (linux.E.init(flags) == .SUCCESS) _ = linux.fcntl(file, linux.F.SETFL, flags | @as(u32, @bitCast(linux.O{ .NONBLOCK = true })));
}

pub fn main() void {
    start() catch leave("no memory", 1);
}

fn start() !noreturn {
    dontWait(0);
    dontWait(1);
    const memory = std.heap.page_allocator;
    var box: Box = .{
        .out = .{ .bytes = try memory.alloc(u8, 1024 * 1024) },
        .input = try memory.alloc(u8, 4 * data_frame),
        .part = try memory.alloc(u8, wire.data_limit),
        .connections = try .initCapacity(memory, connections_limit),
        .watched = try memory.alloc(linux.pollfd, connections_limit + 2),
    };
    box.live();
}
