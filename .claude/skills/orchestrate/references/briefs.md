# Briefs for subagents

Subagents start with no knowledge of this conversation. Fill in every `{...}` and send the whole brief.

## Scout

> Read OpenProject relations and write them to `{scratchpad}/edges.tsv`. Load the tool with a tool search for `select:mcp__openproject__list_work_package_relations`.
>
> Call it once for each of these tickets, several per message: {numbers from --list}
>
> The file is tab-separated. For each ticket write one line: `listed`, the ticket number, and the `total` it returned. For each relation write one line: the number at the end of `_links.from.href`, the `type`, the number at the end of `_links.to.href`, and the `description` (empty if null). Copy the direction and type exactly as returned. A relation seen from both ends may appear twice.
>
> Change nothing in OpenProject. Reply with only the number of tickets and relations written.

If `board.py` then names a ticket whose count is wrong, read that ticket's relations yourself and correct the file.

## Worker

> Invoke the `implement-ticket` skill for ticket {id} ({subject}) and follow it in **delegated** mode.
>
> - Worktree: `{absolute path}`
> - Branch: `{branch}`, already checked out there, started from `{base}`
> - Finished tickets to build on, including unmerged ones it is stacked on: {number, subject, and the functions, events or files each one added; or "none"}
> - Being changed by others now, keep out: {files or areas; or "nothing"}
> - Decisions from the user: {anything they said about this ticket; or "none"}

Later rounds go to the same worker with `SendMessage`: the reviewer's failures word for word, or the user's answer.

## Reviewer

> Review one finished ticket of mika-idf, ESP-IDF firmware for an ESP32-S3. Leave the source files, git and OpenProject unchanged.
>
> Fetch ticket {id} from OpenProject (`search_work_packages` with `id` and `level_of_detail: "full"`). The work is in `{absolute worktree path}`; see it with `git -C {path} diff {base}...HEAD`, which leaves out any ticket it is stacked on. Your shell starts in a different checkout, so change into the worktree in every command.
>
> 1. For each acceptance criterion, find your own evidence, in the code or by running something. Verdict: pass, fail, or only a person can tell.
> 2. For what the real board has to show, read the check in `tools/bench/checks/` and the newest report in `tools/bench/out/{id}/`. Is each limit the one from the ticket or the docs? Would the check notice the fault, and is its deliberate mistake a real one? Does the report name the commit you review? If not, run the check again as the `board-check` skill says.
> 3. Look for bugs the criteria miss, using the "On this device, watch for" list in `.claude/skills/implement-ticket/SKILL.md`.
> 4. Look for changes the ticket did not ask for.
> 5. Build it as "Building the firmware" in that same file says, since the obvious way passes without building. Run the ticket's tests, and `ui-check` if `main/ui` changed. Afterwards restore the files the build rewrote.
>
> Reply in under 300 words: **pass** or **fail**, the verdict and evidence for each criterion, then each problem with file, line and what goes wrong. Report only problems that would matter to someone using or building on this.

For a Figma ticket there is no build: replace the diff and steps 2 and 5 with the node IDs, and have it check the criteria against `get_metadata` and screenshots.
