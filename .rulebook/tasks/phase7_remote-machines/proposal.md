# Proposal: phase7_remote-machines

## Why
The PC of the owner is full while other computers stand idle. The owner asked on 2026-12-31 for two separate things: a project in a container of Docker, as VS Code does it, and other Windows PCs that wait for work, with their graphics cards, and that can be lent to the team.

## What Changes
Commands, terminals, ports and the own 3D script run in a container or on another PC while the project stays here, as in docs/specs/remote-machines.md. Owns src/machines/, src/nextbox/, src/nexthost/machines/, src/machines_page/ and the tests named in the steps.

## Impact
- Affected specs: docs/specs/remote-machines.md, team-network.md (Hardware of others), nexthost.md
- Affected code: src/terminal/, src/nexthost/, build.zig, link/nextlink/
- Breaking change: NO
- User benefit: work leaves a PC that is full
