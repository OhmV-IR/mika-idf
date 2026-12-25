---
name: orchestrate
description: Work through mika-idf's OpenProject tickets by delegating them to subagents, in dependency order, with a suitable model and one pull request for each.
argument-hint: "<ticket, Feature or Epic numbers> [model=opus] [1194=fable] [review=sonnet] [parallel=2] [ahead] [plan]"
disable-model-invocation: true
---

# Orchestrate OpenProject tickets

You are the **orchestrator**. Subagents write the code; you choose what runs, brief them, judge the results, open the pull requests, and keep OpenProject true. Keep your own context for that: leave reading source, building features and long logs to subagents. Running this skill is the user's request to use subagents.

Request: $ARGUMENTS

| Argument | Meaning |
|---|---|
| numbers | Tickets, Features or Epics to work through. None given: show the open Features and ask |
| `model=X` | Every worker uses X |
| `1194=X` | That ticket uses X, whatever else is set |
| `review=X` | Every reviewer uses X |
| `parallel=N` | Most workers at once. Default 3 |
| `ahead` | Build on tickets that are merged but not yet checked on the board |
| `plan` | Stop after step 2 |

The user may say the same things in plain words, or change them midway. Valid models are the values of the Agent tool's `model` parameter.

## Rules that always hold

- **Dependencies.** A ticket starts only when every ticket blocking it, or blocking its parent, is `Closed` or `Tested`. With `ahead`, `Developed` and `In testing` count too. A `Rejected` blocker needs the user's decision.
- **Stack only on a blocker.** A blocker also counts as finished when only its merge is left: its pull request is open, your review passed, and no approval is waiting (nor an unproved board check, unless `ahead`). The ticket is then **stacked**: its branch starts from the blocker's branch. Every other ticket starts from the integration branch.
- **`relates` tickets never run at the same time.** On this board it marks two tickets that touch the same thing. A ticket is running until its pull request is merged.
- **One writer each.** Only you change OpenProject, push, and open pull requests. Only one worker at a time edits the Figma file.
- **Board checks go through the bench tool.** Workers prove "Check on the board" items with the `board-check` skill, without asking the user. `passed` and `passed, try later` in its report prove an item. `could not run` proves nothing. Ask the user only for what the report lists under "Only a person can do this".
- **The user merges.** Each ticket gets one pull request, which they review on GitHub. Merge one yourself only when they tell you to. Push only the integration branch and `wp/` branches, and never force a push.
- **Ask first.** Anything that changes `master`, orders parts or spends money needs the user's own request.

## 1. Read the board

The project is `mika-idf`, id 11. The OpenProject tools may be deferred; load them with a tool search.

1. Call `search_work_packages` with `project_id: 11` and `level_of_detail: "full"` for every page (40 per page). Each result is too large to show, so it is saved to a file; use those paths. If a page does come back inline, write it to the scratchpad unchanged.
2. Run `scripts/board.py --pages ... --scope ... --list` (in this skill's folder) to get the tickets whose relations are needed.
3. Relations arrive one ticket at a time and are bulky, so send a `haiku` subagent with the **scout** brief from [`references/briefs.md`](references/briefs.md). It writes `edges.tsv` to the scratchpad.
4. Run `board.py --pages ... --edges ... --scope ...`, adding `--ahead` if asked.

Read the relation notes it prints: some are conditional, such as "Remove this link if another place is chosen". If it says a ticket waits for something outside the scope, tell the user and suggest adding it.

Done when `board.py` prints waves without an error. It refuses incomplete data, so fix the data rather than working around it.

## 2. Plan and agree

Read the description of each ticket that is ready. Sort it by who can do it:

| Kind | How to tell | What happens |
|---|---|---|
| **agent** | Everything can be proved on the PC | Worker, review, pull request, `Closed` once merged |
| **agent, then board** | Has "Check on the board" | Worker, which also runs `board-check`, review, pull request, `Closed` once merged. If something is left that only a person can do: `Developed` once merged, then the user checks |
| **agent, then approval** | "Adrien has approved the look" | Worker makes it, `On hold` while you show pictures, `Closed` once the user approves and it is merged |
| **decision** | "Decide with Adrien", "agreed" | You discuss it with the user here; a subagent cannot ask them |
| **user's hands** | "not an agent", or needs parts, wiring or measuring | Give the user the steps. A worker may prepare firmware or a guide first |

Choose a model for each worker. The user's choice wins, in this order: the ticket's own, then `model=`, then this table:

| Model | Tickets |
|---|---|
| `haiku` | Text only: documentation, or moving known values around |
| `sonnet` | The ticket or existing code already shows the answer: one screen on the finished UI foundation, a Figma frame in the existing style, a small service like one already there, a fix whose cause is stated |
| `opus` | Others build on it, or mistakes are hard to see: app structure, drivers and pins, audio, tasks and locking, memory, power loss, Wi-Fi, build configuration, trials and research |
| `fable` | Only when the user names it |

If two rows fit, take the higher one. A reviewer uses its worker's model, and at least `sonnet`. Leave `effort` alone unless the user sets it.

Show one table: wave, ticket, kind, model, and a short reason. Mark the tickets likely to be stacked, and on which. Say what the user will be needed for, and that the run pushes branches and opens pull requests. Then ask for a go-ahead, once per run. Later waves continue without asking unless the scope or the models change.

Done when the user has agreed, or at once with `plan`.

## 3. Prepare the repository

- The **integration branch** is the branch checked out now. If that is `master`, ask for a name and create one. Ticket pull requests go into it, so push it: `git push -u origin <integration branch>`.
- `git status` must be clean. If it is not, ask the user what to do with their changes.
- Give each worker **slot** a worktree and keep it for the whole run. The first build in a worktree takes around 20 minutes; later ones only compile what changed.
  ```
  git worktree add --detach .claude/worktrees/slot-1 <integration branch>
  ```
  Make only as many as there are tickets ready to run side by side, up to `parallel`. Make them yourself: the Agent tool's own `isolation` may start from a different commit and miss finished blockers.
- Build slot 1 before any worker starts, following "Building the firmware" in [`implement-ticket`](../implement-ticket/SKILL.md), so later failures can be traced to a ticket. In Git Bash the build command passes without building. If the project is already broken, stop and tell the user, unless a ready ticket fixes it.

## 4. Run a wave

Fill free worker slots from the ready list, top first, leaving out any ticket that relates to a running one or would edit the same files. `sdkconfig`, `partitions.csv` and `main/main.cpp` are the usual clashes. For each ticket:

1. **Check again.** Fetch the ticket and its relations fresh, and confirm the status of every blocker. The board may have changed.
2. **Start its branch** in a free slot, from its **base**:
   ```
   git -C .claude/worktrees/slot-1 switch -c wp/1190-sd-card <base>
   ```
   The base is the integration branch, or the blocker's `wp/` branch if the ticket is stacked. With several unmerged blockers, use the one whose branch already contains the others; if none does, the ticket waits until one is left.
3. **Set `In progress`.** [`references/openproject.md`](references/openproject.md) says how to change tickets and what each status means.
4. **Send the worker** with the **worker** brief, which hands it the `implement-ticket` skill. Use `subagent_type: "general-purpose"`, and the agreed `model`. Send all workers of a wave in one message.

When a worker reports, handle it at once instead of waiting for the rest:

5. **Review.** Send a fresh subagent with the **reviewer** brief. It gets the ticket and the diff, and not the worker's claims.
6. **Fix.** Send failures back to the same worker with `SendMessage`, then review again. After two failed reviews, give the ticket and the findings to a new worker one model higher (`haiku`, `sonnet`, `opus`). If the user chose the model, or it is already `opus`, stop and ask instead.
7. **Open the pull request** into the base once every criterion passes that the PC or `board-check` can prove, as [`references/pull-requests.md`](references/pull-requests.md) says. The ticket stays `In progress`, and the slot is free again. A ticket with no commits, such as some Figma work, needs none: update it now.
8. **Refill.** Fetch the pages again and rerun `board.py`, giving `--open-prs` the tickets where only the merge is left. It marks which tickets to stack. The edges can be reused unless relations changed.

Do not wait for merges while anything can still start. Whenever a worker reports or the user writes, and before starting a ticket, look for pull requests that were merged or commented on:

```
gh pr list --state all --limit 100 --json number,headRefName,baseRefName,state,mergeable,updatedAt
```

- **Merged:** follow "After a merge" in `pull-requests.md`, update the ticket, and refill.
- **Commented on, or in conflict:** follow "Changes to an open pull request" there.

A worker that is blocked or finds the ticket wrong has done its job. Settle it with the user, and put the ticket `On hold` meanwhile.

## 5. Hand over to the user

When nothing more can start, send one message holding:

- the pull requests to review, with links, in the order to merge them: each stack from the bottom up
- what only a person can check on the board, from the reports of the `Developed` tickets, combined into one session in a sensible order, with the exact build to flash. They can keep the board free for it with `python tools/bench/bench.py reserve`
- approvals and decisions waiting, with pictures where there are any
- which tickets each answer unblocks

Checks passed: set `Closed` and go back to step 4. A check failed: set `Test failed`, comment what was seen, and send it to a worker as a fix.

The run ends when every ticket in scope is `Closed`, or waits for something only the user can give. Remove the slot worktrees that hold no unpushed work. Report what was merged, which pull requests are open, what waits and for what, which models were used, and any new problem found. Offer to create tickets for those problems; create them only if the user agrees. When every ticket pull request is merged, offer to open the one from the integration branch to `master`.

## Picking up an earlier run

OpenProject, GitHub and git hold all the state. For each `In progress` ticket look for its pull request, `wp/` branch and slot. Pull request merged: do "After a merge". Open: it waits for the user. Commits but no pull request: send it to review. Nothing there: start it again.
