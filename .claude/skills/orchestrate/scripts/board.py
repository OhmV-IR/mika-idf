"""Work out which OpenProject tickets can start, from saved MCP output.

python board.py --pages page1.txt page2.txt --edges edges.tsv --scope 1171 [1190 ...] [--ahead] [--open-prs 1190 ...]

--pages  raw results of search_work_packages (level_of_detail full), one file per page
--edges  tab-separated lines, written while reading list_work_package_relations:
             listed <ticket> <total>              one per ticket whose relations were read
             <from> <type> <to> <description>     one per relation, exactly as returned
--scope  ticket, Feature or Epic numbers; containers expand to everything below them
--ahead  also accept blockers whose code is merged but which still wait for a board check
--open-prs  tickets where only the merge is left; those they block can start, stacked on their branch.
            One with a board check that is not ticked yet still blocks unless --ahead is given
"""
import argparse
import json
import re
import sys

DONE = {"Closed", "Tested"}
MERGED = {"Developed", "In testing"}
CONTAINERS = {"Epic", "Feature", "Summary task"}
PRIORITY = ["Immediate", "High", "Normal", "Low"]


def link_id(link):
    href = (link or {}).get("href")
    return int(href.rsplit("/", 1)[1]) if href else None


def needs_board(text):
    """Whether the board check still has a box to tick. One without boxes always counts."""
    check = re.search(r"Check on the board(.*?)(?=^#|\Z)", text, re.S | re.M)
    return bool(check) and ("[ ]" in check[1] or not re.search(r"\[x\]", check[1], re.I))


def load_pages(paths):
    tickets, total = {}, 0
    for path in paths:
        with open(path, encoding="utf-8") as f:
            page = json.load(f)
        total = max(total, page["total"])
        for item in page["items"]:
            links = item["_links"]
            text = (item.get("description") or {}).get("raw") or ""
            minutes = re.fullmatch(r"PT(?:(\d+)H)?(?:(\d+)M)?(?:[\d.]+S)?", item.get("estimatedTime") or "")
            flags = []
            if "not an agent" in text:
                flags.append("human")
            elif "Adrien" in text:
                flags.append("needs-user")
            if needs_board(text):
                flags.append("board")
            if item["subject"].startswith("Figma:"):
                flags.append("figma")
            tickets[item["id"]] = {
                "subject": item["subject"],
                "type": links["type"]["title"],
                "status": links["status"]["title"],
                "priority": (links.get("priority") or {}).get("title") or "Normal",
                "parent": link_id(links.get("parent")),
                "minutes": int(minutes[1] or 0) * 60 + int(minutes[2] or 0) if minutes else 0,
                "flags": flags,
            }
    if len(tickets) != total:
        sys.exit(f"Pages hold {len(tickets)} tickets but the project has {total}. Fetch the missing pages.")
    return tickets


def load_edges(path, tickets):
    listed, blocks, relates, rows = {}, {}, {}, set()
    with open(path, encoding="utf-8-sig") as f:
        for number, line in enumerate(f, 1):
            cells = line.rstrip("\n").split("\t")
            if not line.strip():
                continue
            if cells[0] == "listed":
                listed[int(cells[1])] = int(cells[2])
                continue
            a, kind, b = int(cells[0]), cells[1], int(cells[2])
            note = cells[3].strip() if len(cells) > 3 else ""
            rows.add((a, kind, b))
            if kind in ("blocks", "precedes"):
                blocks.setdefault(b, {})[a] = note
            elif kind in ("blocked", "follows", "requires"):
                blocks.setdefault(a, {})[b] = note
            elif kind in ("relates", "required", "duplicates", "duplicated", "includes", "partof"):
                if kind == "required":
                    blocks.setdefault(b, {})[a] = note
                else:
                    relates.setdefault(a, {})[b] = note
                    relates.setdefault(b, {})[a] = note
            else:
                sys.exit(f"{path}:{number}: unknown relation type {kind!r}")
    for ticket, count in listed.items():
        found = sum(ticket in (a, b) for a, _, b in rows)
        if found != count:
            sys.exit(f"Ticket {ticket} has {count} relations but {found} were saved. Read them again.")
    return listed, blocks, relates


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--pages", nargs="+", required=True)
    parser.add_argument("--edges")
    parser.add_argument("--scope", nargs="+", type=int, required=True)
    parser.add_argument("--ahead", action="store_true")
    parser.add_argument("--open-prs", nargs="+", type=int, default=[])
    parser.add_argument("--list", action="store_true", help="only print the tickets whose relations must be read")
    args = parser.parse_args()

    tickets = load_pages(args.pages)
    children = {}
    for key, ticket in tickets.items():
        children.setdefault(ticket["parent"], []).append(key)

    def ancestors(key):
        while (key := tickets[key]["parent"]) in tickets:
            yield key

    def leaves(key):
        if tickets[key]["type"] not in CONTAINERS and key not in children:
            return {key}
        return set().union(*(leaves(c) for c in children.get(key, [])))

    unknown = [k for k in args.scope + args.open_prs if k not in tickets]
    if unknown:
        sys.exit(f"Not in this project: {unknown}")
    scope = set().union(*(leaves(k) for k in args.scope))
    todo = {k for k in scope if tickets[k]["status"] not in DONE | {"Rejected"}}
    to_read = sorted(todo | {a for k in todo for a in ancestors(k)})
    if args.list:
        print(*to_read)
        return
    if not args.edges:
        sys.exit("--edges is required unless --list is given")
    listed, blocks, relates = load_edges(args.edges, tickets)
    missing = [k for k in to_read if k not in listed]
    if missing:
        sys.exit(f"Relations not read yet for: {' '.join(map(str, missing))}")

    ok = DONE | (MERGED if args.ahead else set())

    stackable = {k for k in args.open_prs if tickets[k]["status"] not in ok and (args.ahead or "board" not in tickets[k]["flags"])}

    def blockers(key):
        """Unfinished tickets that must finish first, including those blocking a parent."""
        found = set()
        for node in (key, *ancestors(key)):
            for blocker in blocks.get(node, {}):
                if blocker not in tickets:
                    sys.exit(f"{blocker} blocks {node} but is in another project; check it by hand.")
                parts = leaves(blocker) or {blocker}
                found |= {b for b in parts if tickets[b]["status"] not in ok}
        return found - {key}

    waiting = {k: blockers(k) for k in todo}
    stack_on = {k: sorted(w & stackable) for k, w in waiting.items()}
    waiting = {k: w - stackable for k, w in waiting.items()}
    unlocks = {k: sum(k in w for w in waiting.values()) for k in todo}

    def order(key):
        rank = tickets[key]["priority"]
        return (PRIORITY.index(rank) if rank in PRIORITY else 2, -unlocks[key], key)

    def line(key):
        t = tickets[key]
        extra = [f"{t['minutes']}m" if t["minutes"] else "", *t["flags"]]
        if unlocks[key]:
            extra.append(f"unlocks {unlocks[key]}")
        if stack_on[key]:
            extra.append("stack on " + ",".join(map(str, stack_on[key])))
        apart = [str(r) for r in relates.get(key, {}) if r in todo]
        if apart:
            extra.append("not alongside " + ",".join(apart))
        return f"  {key}  {t['type']}  {t['priority']}  {t['subject']}  [{'; '.join(filter(None, extra))}]"

    active = {k for k in todo if tickets[k]["status"] in MERGED | {"In progress", "On hold", "Test failed"}}
    if active:
        print("ALREADY STARTED")
        for key in sorted(active, key=order):
            print(line(key), "->", tickets[key]["status"])

    finished, left, number = set(), todo - active, 1
    # Merged tickets only count as finished for --ahead, which blockers() already handled.
    while ready := sorted((k for k in left if not waiting[k] - finished), key=order):
        print("READY NOW" if number == 1 else f"THEN, wave {number}")
        for key in ready:
            print(line(key))
        finished |= set(ready)
        left -= set(ready)
        number += 1
    if left:
        print("CANNOT BE REACHED IN THIS SCOPE")
        for key in sorted(left, key=order):
            reasons = [f"{b} ({tickets[b]['status']}{'' if b in scope else ', outside scope'})" for b in sorted(waiting[key] - finished)]
            print(line(key), "<- waits for", ", ".join(reasons))

    print("NOTES ON RELATIONS")
    for table, word in ((blocks, "waits for"), (relates, "relates to")):
        for a in sorted(table):
            for b, note in sorted(table[a].items()):
                if note and a in todo and (word == "waits for" or a < b):
                    print(f"  {a} {word} {b}: {note}")


main()
