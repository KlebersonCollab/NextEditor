# Workbench groups: chat as a tab, groups, split, windows (r28)

## What the owner asked

Each conversation of the agent is a tab of the same tab system as the files. Editor groups as in VS Code: split right and
down, drag a tab to another group or to an edge, several OS windows, several chats at once, all of it back after a restart.

## Technique

- **Groups are written by hand**, as decision 0002 already said ("splitting the editor area into groups ... has to be
  written"). ImGui docking would give its own tab bars, its own look and its own `.ini` state, which the session would have to
  translate; the workbench already draws its own tabs, so a small grid of our own is less code and keeps the VS Code look.
- **Windows use ImGui multi-viewport.** `thirdparty/imgui` is the docking branch (1.93.1, `IMGUI_HAS_VIEWPORT`), and the host
  already turns `ImGuiConfigFlags_ViewportsEnable` on (not in `--hidden` checks) and calls `UpdatePlatformWindows` /
  `RenderPlatformWindowsDefault`. An extra editor window is an ImGui window placed outside the main viewport, so ImGui makes the
  Win32 window and the D3D11 swap chain for it. No second device, no second message loop.

## Structures

- `Document` gets `int group`: the group whose tabs it is in. `App::documents` stays the one flat list (every lookup by name in
  remote, mods, palette, unsaved keeps working); the order of the tabs of a group is their order in that list.
- A document is in one group at a time. Opening a file that is open in another group shows it there (VS Code's
  `revealIfOpen`). A file is never in two groups, so there is never a second buffer of the same file.
- `GroupGrid` (`src/app/groups.h`): a tree. A leaf is a group (`id`, name of its active tab). A branch lays its children side by
  side (`isRow`) or one under the other, with a share of the room for each. Split = insert a sibling or turn the leaf into a
  branch; remove = give the share to the neighbour and fold a branch with one child.
- `App::activeGroup`; `activeDocument` stays the index of the active tab of the active group, so all code that uses
  `ActiveDocument()` keeps working. `App::Activate(index)` and `App::FocusGroup(id)` keep the two in step.
- A group that becomes empty by closing or moving its last tab goes away, unless it is the only one. "New group" commands may
  leave an empty group, which shows a hint.
- Windows (phase 3): `App::windows`, each with its own `GroupGrid`, place and size. The main window is window 0.

## Chats as tabs

- A conversation tab is a document named `agent:<key>`. The key is a number that the assistant gives each open conversation and
  keeps in `assistant.json` beside it, so the session finds the same conversation after a restart. The tab shows the title of the
  conversation.
- `Assistant` keeps the list of conversations (the model), and one `AssistantView` per conversation
  (`std::map<const Conversation*, std::unique_ptr<AssistantView>>`), made when it is first drawn. `Assistant::Draw(app, key)`
  makes that conversation the active one while its view draws, so the inside of the panel (`assistant.Active()` everywhere) does
  not change. The focused conversation is the one of the active tab, or the last chat tab that was active.
- Requests that the assistant gets from inside the panel (new conversation, fork, open one of before, reopen) open a tab for the
  new conversation beside the current chat. Closing a chat tab closes the conversation, as the close of the inner tab did.
- The fixed agent column at the right goes away: a group at the right with chat tabs looks the same and is the same system. An old
  session that had the column comes back as two groups, files at the left and chats at the right, with the width of the column.
- `tools.agent` (Ctrl+Alt+B) shows the chat: the tab of the focused conversation, opened in a group at the right when no chat
  tab is open. `agent.new` opens a new chat tab.
- Inside the panel (agent-layout's files): the strip of conversation tabs and the "side / middle / hide" buttons become useless.
  That change waits for the coordinator to agree it with agent-layout.

## Window without tabs (r6 again)

With no tab at all, the window shows the start page in the single group. That is the simpler rule: no special block, the
start page already has the entries to open a folder, a file, or a conversation. The session brings the chat tabs back, so a
person who works with the agent sees it at once after a restart.

## Session

`sessions/<folder>.json` gets `grid` (the tree with ids, shares, active tab), `activeGroup`, and `group` in each tab. Without
`grid` (old files) everything opens in one group, and with the old `panels.agent` the chats go to a group at the right.
`chat.Open` moves before `sessions.Restore` in `main.cpp`, so the conversation tabs find their conversations.

## Phases

1. Groups and chat tabs: `Document::group`, grid, draw of the groups and their tabs, splitters, drag of a tab within a group, to
   another group and to the edges, Ctrl+\, Ctrl+1/2/3, Split Right/Down and Close Group in the menu and the tab menu, chat as tab,
   several chats, session. Tests in `test_workbench.py` and `test_agent.py`.
2. Panel inside the tab (with agent-layout): no inner tab strip, no side buttons.
3. Windows: Move to New Window, drag a tab out of the window, session of the windows.
