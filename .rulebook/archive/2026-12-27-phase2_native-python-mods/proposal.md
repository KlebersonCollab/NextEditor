# Proposal: phase2_native-python-mods

## Why
The operator wants Python native in the editor, to make mods in real time: change a file, save it, and see the editor change at once, without a restart and without a second process between the mod and the window.

## What Changes
CPython inside the editor process, shipped with it. Mods are .py files of the user or of the folder that draw each frame, add commands and panels, react to events and reload when they are saved. Plugins stay in their own process for packages of other people.

## Impact
- Affected specs: none
- Affected code: none
- Breaking change: NO
- User benefit: none
