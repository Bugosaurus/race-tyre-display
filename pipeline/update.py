#!/usr/bin/env python3
"""
Keeps data/jolpica/ up to date. Runs as a GitHub Action, see .github/workflows/data.yml. Every display reads these files.

  latest.json    next race, last race with replay, standings
  season.jsonl   every finished race of the season, one per line, oldest first
  stamp.txt      checksum and length of both files, in this order. A display only loads what has changed
  calendar.json  start times, so that most runs can stop without asking the API

  update.py --quick   only does something once a race should be over and its result or standings are missing
  update.py           looks at everything: calendar, standings, results of the last week (penalties)
"""
import argparse
import json
import zlib
from datetime import datetime, timedelta, timezone
from pathlib import Path

import build_data as B

RACE_LENGTH = timedelta(minutes=80)  # no race with laps to replay is over sooner


def start(r):
    return datetime.fromisoformat(f'{r["d"]}T{r["t"] or "12:00:00Z"}'.replace("Z", "+00:00"))


def calendar(year):
    def at(x, k):
        s = x.get(k)
        return f'{s["date"]}T{s["time"]}' if s and s.get("time") else None
    return [{"r": int(x["round"]), "n": x["raceName"], "d": x["date"], "t": x.get("time"),
             "fp1": at(x, "FirstPractice"), "q": at(x, "Qualifying"), "s": at(x, "Sprint")}
            for x in B._get(f"{year}/races.json?limit=100")["RaceTable"]["Races"]]


def standings(year):
    lists = B._get(f"{year}/driverstandings.json")["StandingsTable"]["StandingsLists"]
    if not lists:
        return None
    return {"round": int(lists[0]["round"]), "season": int(lists[0]["season"]),
            "top": [{"p": int(x["position"]), "c": x["Driver"].get("code"), "n": x["Driver"].get("permanentNumber"),
                     "pts": float(x["points"]) if "." in x["points"] else int(x["points"]), "w": int(x["wins"])}
                    for x in lists[0]["DriverStandings"] if x.get("position")]}


def next_race(cal, last_date, override, now):
    """The first race after the last one with a result. It stays until its own result is here, or for two days."""
    for r in cal:
        if r["d"] > last_date and start(r) + timedelta(days=2) > now:
            return {"name": r["n"], "round": r["r"], "race": f'{r["d"]}T{r["t"]}' if r["t"] else None, "date": r["d"],
                    "fp1": r["fp1"], "quali": r["q"], "sprint": r["s"], "source": "jolpica", "tentative": False}
    return B.next_event({}, override, now)


def load(p):
    return json.loads(p.read_text(encoding="utf-8")) if p.exists() else None


def pack(x):
    return json.dumps(x, separators=(",", ":"), ensure_ascii=False)


def same(a, b):
    return {k: v for k, v in a.items() if k != "generated"} == {k: v for k, v in b.items() if k != "generated"}


def update(out, override, now, quick):
    latest, cal = load(out / "latest.json"), load(out / "calendar.json") or []
    lines = [json.loads(x) for x in (out / "season.jsonl").read_text(encoding="utf-8").splitlines() if x]
    last_date = latest["last"]["date"]
    done = [r for r in cal if start(r) + RACE_LENGTH < now]
    if quick:
        missing = done and done[-1]["d"] > last_date and now - start(done[-1]) < timedelta(days=2)
        st = latest["standings"]
        old_points = not st or (st["season"], st["round"]) != (int(last_date[:4]), latest["last"]["round"])
        if not missing and not (old_points and now.date() - datetime.fromisoformat(last_date).date() < timedelta(days=3)):
            print("nothing to do")
            return False
    else:
        cal = calendar(now.year)
        if not any(start(r) > now for r in cal):
            cal += calendar(now.year + 1)
        done = [r for r in cal if start(r) + RACE_LENGTH < now]

    # races that are new, or so young that penalties may still change the result
    have = {x["last"]["date"]: x for x in lines}
    for r in done:
        young = now - start(r) < timedelta(days=7)
        if r["d"] in have and (quick or not young):
            continue
        if r["d"] not in have and quick and r is not done[-1]:
            continue
        capture = B.fetch_race(r["d"][:4], r["r"])
        if not capture or len(capture["laps"]) < max(x["laps"] for x in capture["drivers"]):
            print("no complete result yet:", r["n"])
            continue
        device = B.build_device_file(capture, None, now)
        for line in B.validate(device, capture):
            print("check:", line)
        if device.pop("order_ok") < 0.8:
            print("left out, the order of the cars does not add up:", r["n"])
            continue
        device["replay"].pop("_reported_pos")
        for k in ("next", "standings", "attribution", "v"):
            device.pop(k)
        for d in device["replay"]["drivers"]:
            d.pop("t")
        if r["d"] not in have or not same(have[r["d"]], device):
            have[r["d"]] = device

    newest = max(have)
    races = [have[d] for d in sorted(have) if d[:4] == newest[:4]]  # a new season replaces the old one with its first race
    last = have[newest]
    points = standings(newest[:4]) or latest["standings"]
    new = {"v": B.FORMAT_VERSION, "generated": now.isoformat(timespec="seconds"), "attribution": latest["attribution"],
           "next": next_race(cal, newest, override, now), "last": last["last"], "classification": last["classification"],
           "standings": points, "events": last["events"], "replay": last["replay"]}
    if same(latest, new):
        new = latest
    files = {"latest.json": pack(new), "season.jsonl": "".join(pack(x) + "\n" for x in races)}
    changed = False
    for name, text in files.items():
        if (out / name).read_text(encoding="utf-8") != text:
            (out / name).write_text(text, encoding="utf-8")
            print("changed:", name, len(text.encode()), "bytes")
            changed = True
    (out / "calendar.json").write_text(json.dumps(cal, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
    write_stamp(out)
    return changed


def write_stamp(out):
    rows = []
    for name in ("latest.json", "season.jsonl"):
        b = (out / name).read_bytes()
        rows.append(f"{zlib.crc32(b):08x} {len(b)}\n")
    (out / "stamp.txt").write_text("".join(rows))


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--quick", action="store_true")
    here = Path(__file__).resolve().parent
    ap.add_argument("--out", type=Path, default=here.parent / "data" / "jolpica")
    a = ap.parse_args()
    update(a.out, load(here / "calendar_override.json"), datetime.now(timezone.utc), a.quick)
