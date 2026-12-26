"""Writes main/impl/TimeZoneData.cpp, the time zones that the firmware knows, from a release of the tz database.

Needs Linux (or WSL) with zic and Python 3.9 or newer. Get the newest tzdata<release>.tar.gz from
https://www.iana.org/time-zones, unpack it into an empty folder, and read its NEWS. Then, from the repo root:

    python3 -I tools/timezones/make_zones.py <that folder>

The C library of the device follows one rule in the form of the TZ variable, such as EST5EDT,M3.2.0,M11.1.0. Each zone
gets the rule that its data ends with. Where that rule is not right yet, or never is, the zone also gets a list of fixed
offsets, each with the moment until which it counts. Every zone is then compared with what zic made of the data, from the
release of the database to 2100, when the clock chip ends.
"""
import datetime
import os
import subprocess
import sys
import tempfile
import time
import unicodedata
import zoneinfo

SOURCES = ("africa", "antarctica", "asia", "australasia", "europe", "northamerica", "southamerica", "etcetera", "backward")
OUTPUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "main", "impl", "TimeZoneData.cpp")
UNTIL = int(datetime.datetime(2100, 1, 1, tzinfo=datetime.timezone.utc).timestamp())
STEP = 12 * 3600  # No zone changes twice within this

REGIONS = ("NORTH_AMERICA", "SOUTH_AMERICA", "EUROPE", "AFRICA", "ASIA", "AUSTRALIA", "PACIFIC")
SOUTH_AMERICA = {"AR", "BO", "BR", "CL", "CO", "EC", "FK", "GF", "GS", "GY", "PE", "PY", "SR", "UY", "VE"}
# The oceans that are no region of their own on TimezoneScreen. Antarctica is in no region, so it is not in the list
OCEANS = {
    "Arctic/Longyearbyen": "EUROPE", "Atlantic/Azores": "EUROPE", "Atlantic/Canary": "EUROPE",
    "Atlantic/Faroe": "EUROPE", "Atlantic/Madeira": "EUROPE", "Atlantic/Reykjavik": "EUROPE",
    "Atlantic/Bermuda": "NORTH_AMERICA", "Atlantic/South_Georgia": "SOUTH_AMERICA", "Atlantic/Stanley": "SOUTH_AMERICA",
    "Atlantic/Cape_Verde": "AFRICA", "Atlantic/St_Helena": "AFRICA", "Indian/Antananarivo": "AFRICA",
    "Indian/Comoro": "AFRICA", "Indian/Kerguelen": "AFRICA", "Indian/Mahe": "AFRICA", "Indian/Mauritius": "AFRICA",
    "Indian/Mayotte": "AFRICA", "Indian/Reunion": "AFRICA", "Indian/Chagos": "ASIA", "Indian/Maldives": "ASIA",
    "Indian/Christmas": "AUSTRALIA", "Indian/Cocos": "AUSTRALIA",
}
SPELLED = {"America/Sao_Paulo": "São Paulo"}  # As on TimezoneScreen. The fonts have these letters


def read_lines(folder, name):
    with open(os.path.join(folder, name), encoding="utf-8") as file:
        return [line.split("#")[0].split() for line in file if line.split("#")[0].strip()]


def transitions(offset, start, end):
    """The offset at start, and each moment until end at which it changes, with the new offset"""
    first = last = offset(start)
    changes = []
    for at in range(start + STEP, end + STEP, STEP):
        new = offset(at)
        if new != last:
            before, after = at - STEP, at
            while after - before > 1:
                middle = (before + after) // 2
                before, after = (middle, after) if offset(middle) == last else (before, middle)
            changes.append((after, new))
            last = new
    return first, changes


def rule_offset(rule):
    """What the C library of this PC makes of a rule. Only with os.environ["TZ"] set to it"""
    os.environ["TZ"] = rule
    time.tzset()
    return lambda at: time.localtime(at).tm_gmtoff


def offset_at(first, changes, at):
    for moment, offset in changes:
        if moment > at:
            break
        first = offset
    return first


def fixed(offset):
    """A rule for an offset that never changes, such as <+0545>-5:45 for 5 h 45 min ahead of UTC"""
    assert offset % 60 == 0
    hours, minutes = divmod(abs(offset) // 60, 60)
    name = f"<{'-' if offset < 0 else '+'}{hours:02}{f'{minutes:02}' if minutes else ''}>"
    return f"{name}{'' if offset <= 0 else '-'}{hours}{f':{minutes:02}' if minutes else ''}"


def zone_rules(path, start):
    """(the rule, [(until, rule before that), ...]) of one compiled zone"""
    with open(path, "rb") as file:
        footer = file.read().rstrip(b"\n").rsplit(b"\n", 1)[1].decode("ascii")
        file.seek(0)
        data = zoneinfo.ZoneInfo.from_file(file)

    def true_offset(at):
        return int(datetime.datetime.fromtimestamp(at, data).utcoffset().total_seconds())

    truth = transitions(true_offset, start, UNTIL)
    # The device's C library (newlib) reads a negative time of day, such as /-1, as 65535 hours
    readable = "/-" not in footer
    if readable and transitions(rule_offset(footer), start, UNTIL) == truth:
        return footer, []

    # From when on the rule is right, if ever
    right_from = UNTIL
    if readable:
        by_rule = rule_offset(footer)
        wrong = max(at for at in range(start, UNTIL, 3600) if by_rule(at) != offset_at(*truth, at))
        after = wrong + 3600
        while after - wrong > 1:
            middle = (wrong + after) // 2
            wrong, after = (middle, after) if by_rule(middle) != offset_at(*truth, middle) else (wrong, middle)
        right_from = after

    offset, changes = truth
    before = []
    for moment, new in changes:
        if moment >= right_from:
            break
        before.append((moment, fixed(offset)))
        offset = new
    if right_from < UNTIL:
        before.append((right_from, fixed(offset)))
        rule = footer
    else:
        rule = fixed(offset)

    # The device uses the first entry that has not ended, and the rule after the last one
    for moment in [start] + [at + step for at, _ in changes for step in (-1, 0)]:
        used = next((entry for until, entry in before if moment < until), rule)
        assert rule_offset(used)(moment) == offset_at(*truth, moment), (path, moment, used)
    return rule, before


def region_of(name, country):
    area = name.split("/")[0]
    if area == "America":
        return "SOUTH_AMERICA" if country in SOUTH_AMERICA else "NORTH_AMERICA"
    if area in ("Africa", "Asia", "Australia", "Europe", "Pacific"):
        return area.upper()
    if area == "Antarctica":
        return None
    return OCEANS[name]  # A new one needs a region here


def city_of(name):
    if name in SPELLED:
        return SPELLED[name]
    parts = name.split("/")[1:]
    city = parts[-1]
    # Such as Center, North Dakota, which says little without the state
    if len(parts) == 2 and parts[0] != "Argentina" and city not in ("Indianapolis", "Louisville"):
        city = f"{city}, {parts[0]}"
    return city.replace("_", " ")


def c_string(text):
    return '"' + "".join(chr(byte) if 32 <= byte < 127 and byte not in b'"\\' else f"\\{byte:03o}"
                         for byte in text.encode("utf-8")) + '"'


def make(folder):
    with open(os.path.join(folder, "version"), encoding="ascii") as file:
        version = file.read().strip()
    # The release date of the newest release, from the first line of NEWS. The device never shows an earlier time
    with open(os.path.join(folder, "NEWS"), encoding="utf-8") as file:
        date = next(line for line in file if line.startswith(f"Release {version} - ")).split(" - ")[1].split()[0]
    start = int(datetime.datetime.fromisoformat(date).replace(tzinfo=datetime.timezone.utc).timestamp())

    links = {words[2]: words[1] for source in SOURCES for words in read_lines(folder, source) if words[0] == "Link"}
    names = [words[1] for source in SOURCES for words in read_lines(folder, source) if words[0] == "Zone"]
    names = sorted(set(names) | set(links))

    cities = {}  # name: (region, city)
    for words in read_lines(folder, "zone.tab"):
        country, name = words[0], words[2]
        region = region_of(name, country)
        if region:
            cities[name] = (region, city_of(name))

    def listed(name):
        """The listed zone that this name stands for, or None"""
        at = name
        while at not in cities and at in links:
            at = links[at]
        return at if at in cities else None

    rules = {}  # (rule, before): number
    zones = []  # (name, number, listed name)
    compiled = {}
    with tempfile.TemporaryDirectory() as built:
        subprocess.run(["zic", "-d", built] + [os.path.join(folder, source) for source in SOURCES], check=True)
        for name in names:
            path = os.path.join(built, name)
            with open(path, "rb") as file:
                content = file.read()
            if content not in compiled:
                rule, before = zone_rules(path, start)
                compiled[content] = rules.setdefault((rule, tuple(before)), len(rules))
                if before:
                    print(f"{name}: {len(before)} fixed offsets before {rule}")
            zones.append((name, compiled[content], listed(name)))

    order = sorted(cities, key=lambda name: (REGIONS.index(cities[name][0]),
                                             unicodedata.normalize("NFKD", cities[name][1]).casefold()))
    assert len({cities[name] for name in order}) == len(order), "Two zones of a region have the same city"

    out = [f"// Made by tools/timezones/make_zones.py from tzdata {version}, released {date}. Do not edit",
           '#include "TimeZoneData.h"', "",
           f'const char* const TIME_ZONE_DATABASE = "{version}";', ""]
    for (rule, before), number in rules.items():
        if before:
            out.append(f"static const TimeZoneChange BEFORE_{number}[] = {{")
            out += [f"    {{{until}u, {c_string(entry)}}}," for until, entry in before]
            out.append("};")
    out.append("")
    out.append("static const TimeZoneRules RULES[] = {")
    for (rule, before), number in rules.items():
        out.append(f"    {{{c_string(rule)}, {f'BEFORE_{number}, {len(before)}' if before else 'nullptr, 0'}}},")
    out += ["};", "", "// In the order of strcmp", "static const TimeZoneName NAMES[] = {"]
    out += [f"    {{{c_string(name)}, &RULES[{number}], {c_string(city) if city else 'nullptr'}}},"
            for name, number, city in zones]
    out += ["};", "", "// By region, then by city", "static const TimeZoneCity CITIES[] = {"]
    out += [f"    {{{c_string(name)}, {c_string(cities[name][1])}, TIMEZONE_{cities[name][0]}}}," for name in order]
    out += ["};", "",
            "const std::span<const TimeZoneName> TIME_ZONE_NAMES = NAMES;",
            "const std::span<const TimeZoneCity> TIME_ZONE_CITIES = CITIES;", ""]
    with open(OUTPUT, "w", encoding="ascii", newline="\n") as file:
        file.write("\n".join(out))
    print(f"tzdata {version}: {len(zones)} names, {len(order)} cities, {len(rules)} rules")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    make(sys.argv[1])
