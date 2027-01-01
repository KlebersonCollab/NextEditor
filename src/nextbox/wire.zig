//! The frames between the editor and nextbox: docs/specs/remote-machines.md, Ports. src/machines/ports.cpp has the other side, with the
//! same numbers.
//!
//! A frame is its kind (1 byte), the number of a connection or of an order (4), the length of what follows (4), and that. Numbers are
//! little endian. Each side may send `window` bytes of data for a connection, and more only after the other one gave them back.
const std = @import("std");

pub const version = 1;
pub const head_size = 9;
/// No frame has more than this after its head.
pub const data_limit = 32 * 1024;
pub const window = 256 * 1024;

pub const Kind = enum(u8) {
    /// To the editor, first: the version, 4 bytes.
    hello = 'H',
    /// To nextbox: the port inside, 2 bytes. The editor chooses the number, and never the same one again.
    open = 'O',
    /// Both ways, for a connection.
    data = 'D',
    /// Both ways: so many bytes more may come, 4 bytes.
    window = 'W',
    /// Both ways: no more data comes from this side. The other direction goes on.
    end = 'E',
    /// Both ways: the connection is gone, with the reason from nextbox.
    close = 'C',
    /// To the editor: all ports that listen inside, 2 bytes each, at the start and after each change.
    ports = 'L',
    /// To nextbox: end the run of this name. To the editor: 1 byte, 1 when something of it is left, and 1 byte, 1 when there are
    /// processes at which it may not look.
    run = 'R',
    _,
};

/// Bytes that wait, in the order in which they came.
pub const Ring = struct {
    bytes: []u8,
    start: usize = 0,
    used: usize = 0,

    pub fn room(ring: *const Ring) usize {
        return ring.bytes.len - ring.used;
    }

    /// Who calls looked at room() before.
    pub fn put(ring: *Ring, from: []const u8) void {
        const at = (ring.start + ring.used) % ring.bytes.len;
        const first = @min(from.len, ring.bytes.len - at);
        @memcpy(ring.bytes[at..][0..first], from[0..first]);
        @memcpy(ring.bytes[0 .. from.len - first], from[first..]);
        ring.used += from.len;
    }

    /// The first of them that are beside each other.
    pub fn next(ring: *const Ring) []const u8 {
        return ring.bytes[ring.start..][0..@min(ring.used, ring.bytes.len - ring.start)];
    }

    pub fn drop(ring: *Ring, count: usize) void {
        ring.start = (ring.start + count) % ring.bytes.len;
        ring.used -= count;
    }

    pub fn putFrame(ring: *Ring, kind: Kind, id: u32, payload: []const u8) void {
        var head: [head_size]u8 = undefined;
        head[0] = @intFromEnum(kind);
        std.mem.writeInt(u32, head[1..5], id, .little);
        std.mem.writeInt(u32, head[5..9], @intCast(payload.len), .little);
        ring.put(&head);
        ring.put(payload);
    }
};
