# Updating OpenProject

`update_work_package` needs the current `lockVersion`, so fetch the ticket immediately before:

```json
{"id": 1190, "data": {"lockVersion": 0, "_links": {"status": {"href": "/api/v3/statuses/7"}}}}
```

| Status | id | Set when |
|---|---|---|
| In progress | 7 | Work starts, and it stays until the pull request is merged. Also set it on the ticket's Feature and Epic if they are still `New` |
| Developed | 8 | Merged, and waiting only for a check that a person must do, or an outside check such as Jenkins |
| Test failed | 11 | The user reports a failed check |
| On hold | 13 | Waiting for a decision or an approval, or given up after the retries |
| Closed | 12 | Merged, and every criterion is proved |

When a board check passes, tick its boxes at once, changing nothing else, and add its `report.md` as a comment: `board.py` then lets other tickets stack on this one. Copy the lines under "To try by hand some time" to ticket 1290 too, naming the ticket they come from. If the user later rejects one of those, create a ticket to fix it.

With `Developed` or `Closed`, also tick the proved boxes in the description, changing nothing else in it, and add a comment: what changed, the pull request, the merge commit, how each criterion was proved, and what is left. Close a Feature or Epic when everything under it is closed.
