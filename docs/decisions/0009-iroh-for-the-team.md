# 0009. iroh connects the computers of a team

**Status:** accepted, 2026-12-31

## Context

The [network of a team](../specs/team-network.md) needs a way through the modems of houses, encryption, and an identity for each computer, without a driver and without an administrator.

## Decision

iroh 1.x, in a program of its own in Rust, `nextlink.exe`, with a relay on a server of the team. The public relays and the public discovery of its makers are not used.

## Reasons

- A PC is called by its key, so who may connect is one list, and a removal is one line less in it.
- It is stable since 1.0, and its relay is open and can run on a server of our own.
- It has no binding for C++, and a fault in it must not take the host along. So it is a process that speaks lines of JSON.
- Its part for files, iroh-blobs, is not ready for production by the words of its makers. The pieces are our own protocol.
- A trial on one PC held in 25 checks: about 145 MB/s from one PC, 210 from two, 105 through the relay, at most 14 MB of memory, and under 7 ms from a removal to the closed connection. The way through two modems is not proven yet.

## Not taken

- **A VPN such as WireGuard:** it needs a driver and an administrator, and opens the whole computer and not only what the editor offers.
- **[Lore](https://github.com/EpicGames/lore) of Epic Games:** its files come from a central server, and its formats may still change.

## Consequences

A build needs Rust. The version of iroh is fixed and raised on purpose, on the PCs and on the server at the same time.
