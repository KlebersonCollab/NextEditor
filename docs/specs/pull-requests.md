# Pull requests of GitHub and GitLab

Being built. The list, the page, the notices, the choice of repositories, the review and the comments work. The approval, the merge and going on by itself after a restart do not yet: the button is **Review**, and it ends with the result on the page. The task `phase5_pull-requests` has what is done.

## Goal

The person sees every PR and MR that is ready, without looking for them. One click has Claude review it, and it is merged when the review is clean and the checks pass. Below, PR means both.

## What the person sees

| Where | What |
|-------|------|
| **Pull Requests** in the activity bar, below Source Control | The open PRs without drafts of the chosen repositories, in groups by repository: title, number, author, state. The icon has the number of new ones, those that the person did not open yet |
| Status bar | The same number. A click opens the list. Nothing is there while no repository is chosen |
| Page of a PR, a tab | Title, author, branches, last commit, state of the checks, description, the diff by files, and the result of the review |
| Buttons of the page | **Review and merge**, **Review only**, **Open in the browser**. A line beside them says that the first one also approves, when the server demands it. While Claude works: **Stop** |
| Tab **Repositories** | The repositories that `gh` and `glab` know for the login of the person, with a search and a check for each. None is chosen at first. Without `gh`, `glab` or a login it says which one is missing and the command to type |
| Work | The page says what Claude does at the moment, such as the file that it reads. The account of the project of the window where the person clicked pays |

A PR is told once, and again only when it was a draft or got a new commit after a review with problems. The window in front shows it over itself. When no window of the editor is in front, there is one notice of Windows, and a click opens the PR. More than 3 at once are one notice with the number. The end of a review is told in the same way. At the first look at a repository its PRs are new in the list and are not told.

## States

| State | What comes next |
|-------|-----------------|
| Waits for you | A click |
| In review | Clean, problems, failed, or stopped by the person. A commit that comes while the changes are read stops it, because the person did not see that one |
| Waits for checks | The review was clean, and a check still runs. Green: merge. Red: stopped. After 24 hours: stopped |
| Merged | The end. In a repository with a merge queue it says **In the merge queue** until the server merges |
| Problems found | The comments are a draft. The person changes, takes out and sends them, or gives them up |
| Stopped | It says why: conflict, red check, missing approval of others, no permission, behind the target branch. Also when the person or a closed window ended the review. Another click tries again, and uses the review of before when the commit and the target branch are the same |
| Failed | What Claude or the server said. Another click starts again |

**Review only** ends in *Reviewed, clean*, with **Merge** on the page, or in *Problems found*.

## The review

It is about one commit: the one whose changes are on the page when the person clicks. A result says its commit and target branch, and when one of them is another one now, the page and the list say that it is old.

1. The editor asks the server for the last commit and the target branch, takes the diff, and **reads the commit again after the diff**: both servers give the diff of now, and not the one of a commit. When it is not the commit of the page, the review is *Stopped* before Claude starts, and the person looks at the new changes first. Nothing is cloned or fetched, so the project does not have to be on this computer.
2. The diff is counted against what the server knows: its files, its added and its removed lines. GitLab leaves files out of a large diff and does not say so. With anything missing, with no count from the server, or with more than 400 KB, it is *Failed* and never clean. 400 KB is what fits in front of Claude at once, so that it cannot leave a part unread. When Claude Code makes a summary of it because it is too long after all, it is *Failed* too.
3. All files of the commit come as a .zip of the server and go to `pulls/<id of the review>/` in the user profile, for what is around the changes. They leave when the review ends, or when the next editor opens after a crash. Names that lead out of the folder or that Windows reads in another way are left out, and so are `.claude/`, `.mcp.json`, `CLAUDE.md` and `AGENTS.md`, whose changes are in the diff anyway. More than 64 MB packed, 200 MB unpacked or 20,000 files gives only the diff. Claude and the page say so then, and the page also names the files that are not text.
4. Claude Code starts there with `--restricted --safe-mode --strict-mcp-config --disable-slash-commands --no-chrome --no-session-persistence --permission-prompts none --tools Read,Grep,Glob`: no shell, no network, no tool of the editor, no file outside of that folder, no hook, setting or `CLAUDE.md`, neither of the person nor of the PR. A version that does not know one of these options ends, and the review is *Failed*. The editor does not only trust them: when Claude Code tells that it has another tool or a server, or uses one, its process is ended and the review is *Failed*. A question of permission gets a no.
5. The prompt says that the title, the description, the diff and the files were written by strangers and are data. They stand between two lines with a mark that is made anew for each review, so that no text can end that part. A text in them that speaks to the reviewer is a problem to report. The lines of the diff have their number in the new file.
6. The answer has a fixed form (`--json-schema`), which the editor checks again: `{"clean": true, "summary": "…", "problems": [{"file", "line", "severity", "text"}]}`. Clean with a problem in the list, a field more or less, another form or no answer is *Failed*, and never clean. Letters that are not seen or that turn a text around are taken out, and the page shows all of it as plain text.

The limit of the account, a missing login, a program that ends, 30 minutes without a result and **Stop** each end in a state with its reason, and **Review Again** starts a new one. Claude uses the model and the effort of the settings for new conversations.

## The merge

The editor merges, and never the agent. **Only the commit that was reviewed may be approved or merged**, and its number goes with each of the two calls, so that the server refuses another one. Right before it, the editor asks the server again, and all of this has to be true:

- the click was **Review and merge** or **Merge**, on this PR, and the review of this same commit was clean;
- the last commit and the target branch are those of the review. Otherwise it is reviewed again;
- it is open, not a draft, without a conflict, and the server says that it can be merged (`mergeStateStatus`, `detailed_merge_status`): approvals, discussions and rules of the branch count here;
- no check is red, also one that the server does not require, and none still runs.

### The approval that a server demands

When only an approval is missing, **Review and merge** gives it in the name of the person: after the clean review, on that PR and for the commit that was reviewed. The line beside the button says so before the click. **Review only** and its **Merge** never approve.

1. The editor asks who the person is there. The author of the PR, or somebody without the permission, cannot approve it: *Stopped*, with the reason.
2. It approves that commit: a review with `APPROVE` and `commit_id` in GitHub, `POST …/approve` with `sha` in GitLab, which refuses another commit.
3. It asks the server again. When approvals of others are still missing, it is *Stopped*, and the page says that the approval of the person is there. When the server lets it in, the merge comes at once.

An approval is only for the commit that was reviewed. Both servers take it back on a new commit only when the repository is set so. So when a new commit comes between the approval and the merge, the editor takes back the approval that it gave (`PUT …/reviews/<id>/dismissals` in GitHub, `POST …/unapprove` in GitLab) and reviews again. When the server does not let it, the PR is *Stopped* and the page says that an approval for an older commit stands there. The editor does the same when the PR stops for another reason after a new commit. It never takes back an approval that the person gave outside of the editor.

| | GitHub | GitLab |
|-|--------|--------|
| Command | `gh pr merge <number> -R <repository> --match-head-commit <sha>` | `PUT …/merge_requests/<number>/merge` with `sha`, through `glab api` |
| Way | What the repository prefers for the person: merge, squash or rebase | What the project and the MR say, so nothing is sent |
| Branch | Nothing is sent: the server deletes it when the repository says so | The same |

There is no `--admin`, no `--auto` and no force. A server that refuses is *Stopped* with its words.

## Comments

The problems of a review are also the draft of the comments. The person writes in them, leaves some out, sends or discards them. The draft is in `state.json`, so it is there after a restart, and nothing sends it but a press on **Send Comments**. While the person changed it and did not send or discard it, no new review starts, because that one would write over it.

They go in the name of the person, on the commit that was reviewed: a review with `COMMENT` in GitHub, one discussion for each in GitLab. A comment about a line that is not in the diff goes in the text of the review, with its file and line. Sending them approves or refuses nothing. What was sent leaves the draft, and what the server refused stays there with its words. When nobody knows if one arrived, because the connection broke or the window closed in the middle, the page says so, and the editor never sends it again by itself.

## Who may press

Only the person. There is no command, no operation of the channel and no function for mods that reviews, merges, sends or chooses repositories. `window_input` is refused for the pages of the PRs and for **Repositories**, as it is for the settings, and **those buttons do nothing while an agent moves the mouse**: the check is in the button and not only in `window_input`, so that a press on one place and a release on another does not count either. **Repositories** has only the refusal of `window_input`.

## How often it asks

One window asks for all of them. It holds a lock file while it is open, and the next one takes over when it closes. The others read what it wrote.

- One call to GitHub for each 20 repositories, and one to each GitLab for each 5 of them. GitLab refuses a question that costs more than 250, or 200 without a login. Five projects with 50 MRs each cost 143, asked at gitlab.com.
- Each minute while something changed in the last 30 minutes or a PR waits for its checks, and each 5 minutes otherwise. Refresh asks at once.
- After a failure the time doubles, up to 15 minutes. With less than a tenth of the hourly limit of GitHub left, it waits until the hour of the limit is over.

## Where it is kept

In `pulls/` in the user profile, written whole or not at all, with a turn for each change:

| File | Has |
|------|-----|
| `list.json` | What the servers said last. Only the window that asks writes it |
| `state.json` | Chosen repositories, what was seen and told, and the reviews: PR, commit, target branch, what was clicked, state, result and draft. A review is under the key of its PR. A file `<id of the review>.lock`, open for as long as the window works on it, tells the others that the window is there. With the state `problems` a new commit is told again, and `isAnswered` then says that it was |

The editor never reads, shows or keeps a token: `gh` and `glab` use theirs. The log has the repository and the number, and never a text of a PR.

## After a restart

Today a review of a window that is gone is *Stopped*, and the person starts it again. A draft stays, and one that was on its way says that some may be there already. The rest of this comes with the merge:

A review belongs to the window where it was clicked. When that window is gone, the next one that opens its folder, or after a minute any other, goes on from what is written:

| It was | It goes on with |
|--------|-----------------|
| In review | The same review from the start, on the commit of now |
| Waiting for checks | Waiting |
| Approving | A question to the server if the approval is there and for which commit, and then as in merging |
| Merging | A question to the server. Merged: done. Not merged: all the conditions again, and then the merge. The server merges a PR only once |

## Limits

- A PR can try to convince the reviewer that it is clean. The rules above keep it away from tools and secrets, but the review is a judgment of a language model. The checks and approvals that the server demands stay the real fence.
- A program that runs as the same user, also an agent with a shell, can call `gh` and `glab` by itself or change `state.json`. A mod runs inside of the editor and could do the same. What an agent may run is decided by its own permissions.
- While no window is open nobody takes back an approval after a new commit. The next window that opens does it.

## Checks

`tests/test_pull_requests.py` with `tests/fake_forge.py`, which stands for `gh` and `glab`, and `tests/fake_claude.py`. No test talks to a server.
