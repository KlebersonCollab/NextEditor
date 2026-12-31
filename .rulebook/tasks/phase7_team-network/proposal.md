# Proposal: phase7_team-network

## Why
A team that makes games shares large files, and git keeps the history of binaries that nobody needs. The owner asked on 2026-12-31 for a private network of the team, easy to leave and easy to take somebody out of, for assets, AI services with limits and graphics cards.

## What Changes
A network of approved computers, assets from PC to PC with only the current version, AI services by key lent with limits, and hardware, as in docs/specs/team-network.md. Owns link/, src/nexthost/team/, src/nexthost/lend/, src/team_page/ and tests/test_team*.py.

## Impact
- Affected specs: docs/specs/team-network.md, nexthost.md, ai-services.md
- Affected code: src/nexthost/, src/services_page/, build.zig, the installer
- Breaking change: NO
- User benefit: the team gets assets with a press, without git carrying them
