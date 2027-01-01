//! Ends all that runs in the container with NEXT_RUN=<name> among its variables. That finds also what left its group and its parent.
const std = @import("std");
const linux = std.os.linux;

pub const Result = struct { is_left: bool, is_hidden: bool };

const gently_ms = 5000;
const surely_ms = 2000;
const look_ms = 100;
/// Exit codes of who looks as one user: how many it found up to this, or that it may not become that user.
const most = 100;
const refused = 101;

/// In a process of its own, so that no connection waits for it, and it goes on when the editor goes away. Null when Linux has no room.
pub fn start(name: []const u8) ?i32 {
    const box = linux.getpid();
    const forked = linux.fork();
    if (linux.E.init(forked) != .SUCCESS) return null;
    if (forked != 0) return @intCast(forked);
    // The connections and the output are of the one that started it: they must end when that one ends them.
    const all = linux.syscall3(.close_range, 0, std.math.maxInt(u32), 0);
    if (linux.E.init(all) != .SUCCESS) for (0..4096) |file| {
        _ = linux.close(@intCast(file)); // Linux before 5.9
    };
    const result = end(name, box);
    linux.exit_group(@as(i32, @intFromBool(result.is_left)) | @as(i32, @intFromBool(result.is_hidden)) << 1);
}

/// What start() said by its end. Null while it runs.
pub fn ended(process: i32) ?Result {
    var status: u32 = 0;
    const got = linux.waitpid(process, &status, linux.W.NOHANG);
    if (linux.E.init(got) != .SUCCESS) return .{ .is_left = true, .is_hidden = false };
    if (got == 0) return null;
    if (!linux.W.IFEXITED(status)) return .{ .is_left = true, .is_hidden = false };
    const code = linux.W.EXITSTATUS(status);
    return .{ .is_left = code & 1 != 0, .is_hidden = code & 2 != 0 };
}

fn end(name: []const u8, box: i32) Result {
    // A shell with a terminal does not end by SIGTERM, but by the end of its terminal.
    var result = round(name, box, &.{ linux.SIG.HUP, linux.SIG.TERM });
    var waited: usize = 0;
    while (result.is_left and waited < gently_ms) : (waited += look_ms) {
        sleep();
        result = round(name, box, &.{});
    }
    waited = 0;
    while (result.is_left and waited < surely_ms) : (waited += look_ms) { // again, because one can start another meanwhile
        _ = round(name, box, &.{linux.SIG.KILL});
        sleep();
        result = round(name, box, &.{});
    }
    return result;
}

fn sleep() void {
    const time: linux.timespec = .{ .sec = 0, .nsec = look_ms * std.time.ns_per_ms };
    _ = linux.nanosleep(&time, null);
}

const Owner = struct { user: u32, group: u32 };

/// Sends the signals to all of the run. Docker takes from root the right to read the variables of others, and leaves it the one to become
/// them: so one process looks for each user that has something here.
fn round(name: []const u8, box: i32, signals: []const i32) Result {
    var result: Result = .{ .is_left = false, .is_hidden = false };
    var owners: [64]Owner = undefined;
    var count: usize = 0;
    var folder = std.fs.openDirAbsolute("/proc", .{ .iterate = true }) catch return .{ .is_left = true, .is_hidden = true };
    defer folder.close();
    var all = folder.iterate();
    next: while (all.next() catch null) |entry| {
        const owner = ownerOf(std.fmt.parseInt(i32, entry.name, 10) catch continue) orelse continue;
        for (owners[0..count]) |known| if (known.user == owner.user and known.group == owner.group) continue :next;
        if (count == owners.len) {
            result.is_hidden = true;
            break;
        }
        owners[count] = owner;
        count += 1;
    }
    for (owners[0..count]) |owner| {
        const forked = linux.fork();
        if (linux.E.init(forked) != .SUCCESS) {
            result.is_left = true;
            continue;
        }
        if (forked == 0) linux.exit_group(if (become(owner)) signalAll(name, box, signals) else refused);
        var status: u32 = 0;
        while (linux.E.init(linux.waitpid(@intCast(forked), &status, 0)) == .INTR) {}
        const found = if (linux.W.IFEXITED(status)) linux.W.EXITSTATUS(status) else most;
        if (found == refused) result.is_hidden = true else if (found > 0) result.is_left = true;
    }
    return result;
}

fn become(owner: Owner) bool {
    if (linux.geteuid() == owner.user and linux.getegid() == owner.group) return true;
    const none = [_]linux.gid_t{0};
    return linux.E.init(linux.setgroups(0, &none)) == .SUCCESS and
        linux.E.init(linux.setresgid(owner.group, owner.group, owner.group)) == .SUCCESS and
        linux.E.init(linux.setresuid(owner.user, owner.user, owner.user)) == .SUCCESS;
}

fn signalAll(name: []const u8, box: i32, signals: []const i32) i32 {
    var folder = std.fs.openDirAbsolute("/proc", .{ .iterate = true }) catch return most;
    defer folder.close();
    var found: i32 = 0;
    var all = folder.iterate();
    while (all.next() catch null) |entry| {
        const process = std.fmt.parseInt(i32, entry.name, 10) catch continue;
        // The first one is the container itself.
        if (process <= 1 or process == box or !isOfRun(process, name)) continue;
        for (signals) |signal| _ = linux.kill(process, signal);
        found = @min(found + 1, most);
    }
    return found;
}

/// Zero when it does not open, as of a process that ended meanwhile.
fn open(process: i32, name: []const u8) ?i32 {
    var path: [64]u8 = undefined;
    const text = std.fmt.bufPrintZ(&path, "/proc/{d}/{s}", .{ process, name }) catch return null;
    const opened = linux.open(text, .{ .CLOEXEC = true }, 0);
    return if (linux.E.init(opened) == .SUCCESS) @intCast(opened) else null;
}

fn ownerOf(process: i32) ?Owner {
    const file = open(process, "status") orelse return null;
    defer _ = linux.close(file);
    var buffer: [4096]u8 = undefined;
    const count = linux.read(file, &buffer, buffer.len);
    if (linux.E.init(count) != .SUCCESS) return null;
    return .{ .user = numberAfter(buffer[0..count], "\nUid:") orelse return null, .group = numberAfter(buffer[0..count], "\nGid:") orelse return null };
}

fn numberAfter(text: []const u8, name: []const u8) ?u32 {
    const at = std.mem.indexOf(u8, text, name) orelse return null;
    var words = std.mem.tokenizeAny(u8, text[at + name.len ..], "\t \n");
    return std.fmt.parseInt(u32, words.next() orelse return null, 10) catch null;
}

fn isOfRun(process: i32, name: []const u8) bool {
    const file = open(process, "environ") orelse return false;
    defer _ = linux.close(file);
    var search: Search = .{ .name = name };
    var buffer: [4096]u8 = undefined;
    while (true) {
        const count = linux.read(file, &buffer, buffer.len);
        if (linux.E.init(count) != .SUCCESS) return false;
        if (count == 0) return search.isWhole();
        for (buffer[0..count]) |letter| if (search.isFoundBy(letter)) return true;
    }
}

/// Looks for the variable in text that comes in parts, so that no length of it matters.
const Search = struct {
    const before = "NEXT_RUN=";
    name: []const u8,
    /// How many letters of it came. Null when this variable is another one.
    at: ?usize = 0,

    fn isWhole(search: *const Search) bool {
        return search.at == before.len + search.name.len;
    }

    fn isFoundBy(search: *Search, letter: u8) bool {
        if (letter == 0) {
            if (search.isWhole()) return true;
            search.at = 0;
        } else if (search.at) |at| {
            const wanted = if (at < before.len) before[at] else if (at < before.len + search.name.len) search.name[at - before.len] else 0;
            search.at = if (letter == wanted) at + 1 else null;
        }
        return false;
    }
};
