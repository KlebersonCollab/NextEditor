# The network of a team

The list of members (`chain`), the program with the connections (`nextlink`), the door of the server (`nextdoor`) and what is said to it (`door-talk`), in Rust. Why: [0009](../docs/decisions/0009-iroh-for-the-team.md). What for: [team-network.md](../docs/specs/team-network.md). The installer has `nextlink`: [release.md](../docs/specs/release.md).

## Build

- `cargo build --release --locked -p nextlink`, started **in `link/`**: `.cargo/config.toml` there links the C runtime in, so the program needs no `vcruntime140.dll`. Target `x86_64-pc-windows-msvc`, Rust 1.91 or later (built here with 1.97.1). `CARGO_TARGET_DIR` into `zig-out/`. About 3 minutes with `-j 4`, 10 MB.
- `zig build link` runs this and puts `nextlink.exe` into `zig-out/bin`. Of the other steps only `zig build release` needs Rust. The CI has a job of its own for it.
- `tests/test_nextlink.py` gets both programs by `NEXTLINK` and `IROH_RELAY`, takes 160 s and only listens on `127.0.0.1`. `iroh-relay` 1.7.0 is not in this workspace: `cargo install iroh-relay --version 1.7.0 --locked --features server --root <folder in zig-out>` (the features were not tried again here).

- `tests/test_pieces.py` gets the same two programs and takes 50 s. Its files are in `zig-out/team-net/pieces/` while it runs.

## The door

- `nextdoor` runs on the server: the list of each network, the knocks, and who may use the relay. How to set it up: [team-server.md](../docs/team-server.md). The Linux program is not built yet.
- `door-talk` has the words between a PC and the door; its feature `client` adds the connection. `cargo build --release --locked -p door-talk --features client --example door-say` builds a program that speaks with a door by hand, one line of JSON in and one out.
- `tests/test_nextdoor.py` gets the programs by `NEXTDOOR`, `DOOR_SAY`, `NEXTLINK` and `IROH_RELAY`.

## THIRD-PARTY

`cargo tree -e normal` has 246 crates, with those of the build. No GPL, LGPL, AGPL or MPL. The texts of these go with the installer: MIT, Apache-2.0, BSD-2-Clause and BSD-3-Clause (most crates, each with its own copyright line), ISC (`ring`, `rustls-webpki`, `untrusted`), Zlib (`foldhash`, `slotmap`), Unicode-3.0 (ICU4X, 18 crates, and `unicode-ident`), CDLA-Permissive-2.0 (`webpki-roots`). `zig build release` makes the file from `Cargo.lock`, with `scripts/link_licenses.py`.

## Lines of nextlink

In, each with `"do"`:

| `do` | Fields |
|---|---|
| `open` | `key` (64 hex letters: 32 random bytes that the host makes and seals), `network` (absent only for who makes one), `relay`, `listen` (`["0.0.0.0", "::"]` in the product, no usual value), `port` (the one of the last time), `askModem` (UPnP, off), `addresses` (`{"<id>": ["ip:port"]}`) |
| `members` | `changes`: the whole chain, or what comes after the changes that are known |
| `sign` | `change` and its fields. It comes back as `signed` and **counts only after it came with `members`**, so the door can take it first |
| `sign-records` | `batch` (any number of the host), `records`: the bytes of each record of an asset in hex. Comes back as `signed-records` with `batch` and `signs`. The words `next-team record 1` go in front of the bytes, so **no such signature counts for a change of the list** |
| `check-records` | `batch`, `records`: of each one `key` (of the PC, as the list has it), `bytes`, `sign`. Comes back as `checked-records` with `batch` and `good`, a true or false for each |
| `send` | `to`, `line` (an object, at most 1 MB) |
| `hash` | `path`. Comes back as `hashed` with the id of the file |
| `offer`, `withdraw` | `file` (the id), `path`: others may get it from there, or not any more. `offer` can have `to` (ids of PCs): only these may, and `[]` is nobody. Without it all members may. Said again it replaces the one before, also for the `part` of a download. Of several places each counts. A PC that may not gets `gone`, as for a file that is not here, and what is on its way to it is cut. Say `offer` before the others are told that the file is here: who asks sooner gets `gone` |
| `fetch` | `file`, `size`, `part` (where it is put together), `from` (ids of PCs), `old` (an older version, only read), `to` (who may have what came, while it comes and from `part`, as for `offer`). Said again with the same `part` it adds PCs and replaces `to`. With another `part` it is a download of its own |
| `stop` | `file`, `part` (without it each download of the file). It has ended when `failed` with `stopped` came. The `.part` stays, and only after that line it can be fetched again or deleted |
| `limit` | `upload`: bytes for each second to PCs outside of the house, all together. 0 is no limit, 5 MB until it is said |

Out, each with `"is"`: `is-open` (`id`, `port`), `relay` (`on`, `why`), `members` (persons, roles, PCs, `me`), `signed`, `is-on` and `way` (`way`, `address` to remember), `came`, `is-off` (`why`), `failed` (`what`, `why`, and `again` in seconds for a call), `bad-command`. After each `is-on` the stream is a new one, so the host says `hello` again. The words of `why` are in `chain/src/refusal.rs` and `nextlink/src/why.rs`.

### With the door

`open` with `door` (`https://relay.example.com:8443`; `http://` only to `127.0.0.1`) lets nextlink speak with `nextdoor`. Who makes a network says `relay` too; who has a code says neither `network` nor `relay`. Then:

- **`members` is answered after the door was asked for news, at most 5 s later.** Nobody is connected before. With `"changes": []` and `network` the door gives the whole list, for a host that lost it. A door that does not answer is asked again every 30 s, and after each `relay` with `on`.
- **`members` has `changes` when there are new ones: the host keeps them,** and sends them to the others, whose hosts say `members` with them.
- The orders are done one after the other, and each is answered in that order, with its line or with `failed` and its word in `what`.

| `do` | Fields | Answer |
|---|---|---|
| `make` | `password`, `person`, `name`, `pc` | `members`, then `made`. After `door-is-off` say the same again: the network is not made twice |
| `new-code`, `stop-code` | none. The one before is stopped, with its knocks; taking somebody out stops it too | `code` with `letters`; `no-code` |
| `knocks` | `letters`. From then on, every 5 s and after 10 minutes every 30 s; without `letters` it ends. Say it after `code` and after each start | `knocks` when they are others than before: `knocks` (`knock`, `id`, `name`, `pc`, `number`, `time`) and `others`, the count of those that these letters do not open. `failed` with `no-such-code` once, when the door does not know the code at the first look |
| `answer` | `knock`, and `person` to let them in: a new id, or the one of a person who is in the list for another PC of theirs. **Without `person` it is a no.** Only for a knock that `knocks` said | `members`, then `answered` (`knock`, `yes`) |
| `change` | those of `sign`. The door takes it first | `members`, then `changed`. `look-again`: another owner was sooner, and `members` came before. After `door-is-off` the door can have it: a later `members` says so |
| `enter` | `letters`, `name`, `pc` | `knocked`: `knock`, `number` (the six digits), `network`, `relay`, `by`, `name` (who invites). Later `members`, or `not-let-in` with `no` or `gone` |
| `wait` | `knock` | as after `knocked` |

Without an order come `door` (`on`), `failed` with `list` (why the door gives no list) and `taken-out`, which is said once; then every order of the door fails with `taken-out`.

- **Who waits keeps `network`, `relay` and `knock` of `knocked`, and not the letters.** After a start: `open` with these and the same key, then `wait`.
- **A second owner needs the letters** to open knocks. The host of who made the code sends `{"do": "send", "to": "<id>", "line": {"say": "code", "letters": "K7QM-4TZP-9XWD-2HNC"}}` to each PC of an owner or second owner, after `code` and after each `is-on`, and with `"letters": null` after `no-code`. That host says `knocks` with them.
- Nothing of the letters, the password or the key is written by nextlink, and only `code` and what others send has letters.

Out, for files. `file` is the id of a file and `id` the one of a PC, and every path that comes in is absolute:

| `is` | Fields |
|---|---|
| `hashed` | `path`, `file`, `size` |
| `piece-count` | `file`, `part`, `have`, `of`, at most twice a second. **After the first one `old` is not read any more** |
| `whole` | `file`, `part`, `size`, `had` (pieces that did not have to come), `from` (`{"<id>": pieces}`). The file is in `part`, on the disk and checked. The host moves it and says `offer` with the new place; until then it is given from `part` |
| `gone` | `file` with `path`: the offer is not this version any more and was taken out. With `id`: that PC does not have it |
| `gave` | `id`, `file`, `pieces`, when that PC has all that it wanted |
| `wrong-piece` | `id`, `file`, `piece` (null for a wrong list or answer), `count`. After 3 that PC is asked for nothing until the next start |
| `failed` | `what` is `fetch` with `file` and `part`, or `hash` with `path`. `why`: `nobody-has-it`, `nobody-gives` (30 s without a PC that could, or 10 minutes without a piece), `stopped`, `too-large` (1 TB), `not-this-size`, `changed`, and for the disk `not-found`, `no-access`, `in-use`, `disk-full`, `no-file`, `disk` |

A new kind of stream is one line in `answer` of `nextlink/src/streams.rs` and a file of its own.

## Changes to the design

1. **The signed bytes are not the JSON.** They are fixed fields with their lengths (`signed_bytes`). The hash is BLAKE3 of the same bytes, without the signature.
2. **`make` is a change too**, number 1. `second`, `not-second` and `rename` name the person, `remove` the key, `takes-over` nothing.
3. **A second owner cannot add a PC to the owner or to another second owner.** Otherwise that is a way around "only by takes-over". They can add and remove their own PCs.
4. **`takes-over` puts out every PC of the old owner**, not one key. The last PC of the owner cannot be removed.
5. **An unknown kind of change or an unknown field refuses the chain**, unlike in a message. A later kind therefore needs a new build on all PCs first.
6. **A chain has at most 10 thousand changes**, a name 128 bytes, a PC 64, the id of a person 32 (`a-z`, `0-9`, `-`). After the last change a network can only be made anew.
7. **Both PCs call.** Two connections at once are made one: the call of the smaller id stays. The host can see `is-on`, `is-off` (`called-twice`), `is-on` then.
8. **A small question goes every 3 s** on a stream of its own, so a dead PC is `is-off` after 5 to 8 s, and not after 5.
9. **All are called at once when the relay is back**, and not only after the pause of up to 5 minutes.
10. **A stranger through the relay reads `refused`, a direct one `not-a-member`.** Who is taken out reads `taken-out` when connected.
11. `nextlink --check` has only what these tests need: another protocol, no direct way, all PCs outside of the house, wrong pieces, a PC that gives some pieces and is silent then, and `root`, the file of a certificate that a door on `https://127.0.0.1` may have. For any other address `root` is `bad-door`. The clock of the design is not built.
12. **The last pieces are asked elsewhere after twice the usual time, at least 0.5 s**, and not at once: otherwise each file of one piece comes twice.
13. **Of 64 random pieces the one that the fewest others have goes first**, so the PC with the whole file sends each about once.
14. **Who gives checks each piece before.** A file that was changed is `gone` then, and not a wrong piece of an honest PC.
15. **16 files at once**, the others wait: iroh allows 100 streams in a connection.
