# Pull requests

One ticket, one branch, one pull request. Its **base** is the branch it started from: normally the integration branch, or the blocker's `wp/` branch when it is stacked.

## Opening one

Write the body to a file in the scratchpad, then:

```
git push -u origin wp/1190-sd-card
gh pr create --base <base> --head wp/1190-sd-card --title "1190: Never format the SD card" --body-file <file>
```

The repository is public, so keep the OpenProject address and personal details out. The body holds:

- what changed and why, in a few plain sentences
- each acceptance criterion and how it was proved
- the result of the board check, and what only the user can still check there, if anything
- when stacked, as the first line: "Stacked on #12. Merge that one first."

Pull requests are opened from the user's own account, so GitHub does not let them approve one. Their merge is the approval.

## Changes to an open pull request

`gh pr view <number> --comments` shows the conversation; comments on lines come from `gh api repos/{owner}/{repo}/pulls/<number>/comments`. Act only on the user's comments, and tell them about anyone else's. Answer in the chat, because a reply on GitHub would appear under their name.

1. Check the branch out in a free slot and send the change to its worker with `SendMessage`, naming that slot. For a conflict, the worker merges the base into the branch.
2. Review again, then push.
3. If other branches are stacked on it, merge it into the next one up, build, and push, then the same for the one above that. Conflicts that need thought go to that ticket's worker.

Always merge, never rebase: a rebased branch needs a forced push and breaks the ones stacked on it.

## After a merge

1. Point every pull request stacked on the merged branch at that branch's own base, **before** deleting the branch: `gh pr edit <number> --base <base>`.
2. If it was merged into the integration branch, update the local copy with `git pull --ff-only`. In a free slot, `git switch --detach <integration branch>` and build. If this code differs from what the board check tested, because other tickets were merged in between, run `bench.py run <ticket>` there again. If anything breaks, start nothing new from it, tell the user, and send the fix to that ticket's worker as a new pull request.
3. Update the ticket. A stacked pull request merged into its blocker's branch has not reached the integration branch yet, so its ticket waits until that one is merged too.
4. Delete the merged branch: `git push origin --delete <branch>` and `git branch -D <branch>`.

Stacks need GitHub's "Create a merge commit". After a squash or rebase merge, the pull requests above show the same changes twice or conflict; have the worker merge the integration branch into the next one up, keeping the stacked branch's version where both hold the same change.
