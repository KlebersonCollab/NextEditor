## 1. Implementation
- [ ] 1.1 The CI is green on the runner (needs the fix of Build and test), because the release waits for it
- [ ] 1.2 One version for all: the tag gives the version to the program, the zip and the MSI; a tag that is not vX.Y.Z fails with a clear message
- [ ] 1.3 Choose the tool that makes the MSI: look at its documentation and its license today (WiX and its fee for maintenance, msitools), pin the version, and write the reason in docs/decisions
- [ ] 1.4 Definition of the installer: for the user, no administrator, app/current/ inside, nextupdate.exe beside it, the shortcut in the Start menu, the licenses, the icon, and an entry in the installed apps of Windows
- [ ] 1.5 Install over an older version closes the windows in the right way and keeps the settings and sessions; removing it takes only what it installed
- [ ] 1.6 nextupdate.exe works in the installed folder, and what it changes is not undone or left behind by the MSI
- [ ] 1.7 release.yml: build once, make the zip and the MSI from the same files, a SHA-256 for each, upload as artifacts of the run, and publish only for a tag
- [ ] 1.8 workflow_dispatch: the same run by hand gives the artifacts and publishes nothing
- [ ] 1.9 Signature: without a certificate Windows warns when the MSI is opened. A certificate costs money, so it is the decision of the owner; leave the step ready, off without the secret
- [ ] 1.10 Proof on the runner: install the MSI without questions, open the editor hidden, check its version and the shortcut, install a newer one over it, remove it, and see that nothing of it stays
- [ ] 1.11 Update or create documentation covering the implementation (docs/specs/release.md, README with how to install, a rulebook changelog add fragment)
- [ ] 1.12 Write tests covering the new behavior
- [ ] 1.13 Run tests and confirm they pass

## 2. Tail (docs + tests — check or waive with tailWaiver)
- [ ] 2.1 Update or create documentation covering the implementation (user-visible change: a `rulebook changelog add` fragment, never CHANGELOG.md edits)
- [ ] 2.2 Write tests covering the new behavior
- [ ] 2.3 Run tests and confirm they pass
