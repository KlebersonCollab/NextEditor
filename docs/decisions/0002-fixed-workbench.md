# 0002. A fixed workbench instead of free docking

**Status:** accepted, 2026-12-27

## Context

The editor of UzEngine lets each kind of document arrange its own dockable panels. That suits a game editor. VS Code has one layout for everything.

## Decision

One fixed layout: activity bar, side bar, tabs with the editor, bottom panel, agent column, status bar. Only the sizes change, and whether each part is visible.

## Reasons

- The goal is to feel the same as VS Code.
- There is less state to save and restore, which makes reopening exact.

## Cost

Splitting the editor area into groups does not come for free from the docking and has to be written. It has its own task.
