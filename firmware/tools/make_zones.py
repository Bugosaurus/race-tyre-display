#!/usr/bin/env python3
"""Writes the list of time zones with their rules from the tz database of this computer. Usage: make_zones.py out.h"""
import re, sys
D = "/usr/share/zoneinfo/"
names = [l.split("\t")[2].strip() for l in open(D + "zone.tab") if l[0] != "#"]
names = [n for n in names if re.match(r"(Africa|America|Asia|Atlantic|Australia|Europe|Indian|Pacific)/", n)]
key = lambda n: (n.split("/")[0], n.split("/")[-1])
rows = [(n, open(D + n, "rb").read().rstrip(b"\n").rsplit(b"\n", 1)[1].decode()) for n in sorted(set(names), key=key)]
assert all(r and len(n) < 32 for n, r in rows)
with open(sys.argv[1], "w") as f:
    f.write("// Time zones and their rules, made by tools/make_zones.py from the tz database. Sorted by region, then city.\n")
    f.write("static const struct { const char *name, *rule; } ZONES[] = {\n" + "".join(f'    {{"{n}", "{r}"}},\n' for n, r in rows) + "};\n")
print(len(rows), "zones", [r for _, r in rows if ",J" in r or re.search(r",\d", r)])
