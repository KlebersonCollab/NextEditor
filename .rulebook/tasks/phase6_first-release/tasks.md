## 1. Implementation
- [x] 1.1 GitHub Actions: build and tests on Windows
- [x] 1.2 Release zip with SHA-256
- [x] 1.3 nextupdate downloads, checks and installs a release — proven on 2026-12-31: the published 0.9.0 (zip) became the published 0.9.1 by the button, from GitHub, with its tabs and a draft; 93 of 93 files as in the zip (zig-out/upgrade-proof)
- [ ] 1.4 Speed and memory measured against VS Code and published in the docs — open: scripts/compare_vscode.py is ready and was not run, because it needs a computer at rest for 12 minutes and the release build (zig build release -Dtarget=x86_64-windows-gnu). Its parts were tried on 2026-12-30 with a program without a window; the two editors were not opened. Then: run it, put its table in the docs
- [x] 1.5 README with pictures (docs/images, six pictures in README.md)

## 2. Tail (docs + tests — check or waive with tailWaiver)
- [ ] 2.1 Update or create documentation covering the implementation (user-visible change: a `rulebook changelog add` fragment, never CHANGELOG.md edits)
- [ ] 2.2 Write tests covering the new behavior
- [ ] 2.3 Run tests and confirm they pass
