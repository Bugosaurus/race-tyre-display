"""Plays through race days with an invented API. Run: python3 pipeline/test_update.py"""
import json
import shutil
import tempfile
import zlib
from datetime import datetime
from pathlib import Path

import build_data as B
import update as U

HERE = Path(__file__).resolve().parent
OVERRIDE = {"races": [{"name": "Bahrain Grand Prix", "round": 1, "date": "2027-03-14", "race": None, "tentative": True}]}
api = {"asked": 0, "races": {}, "cal": {}, "round": {}}


def race(year, rnd, name, date, laps=5, have=5, winner=0):
    d = [{"id": f"d{i}", "code": f"D{i:02}", "num": str(i + 1), "team": "x", "grid": i + 1, "pos": i + 1, "laps": laps,
          "status": "Finished", "time": laps * 90000 + i * 500, "fl": None} for i in range(20)]
    return {"race": {"n": name, "round": rnd, "date": date, "time": "14:00:00Z", "circuit": "x"}, "drivers": d, "pits": [],
            "laps": [[[i, i + 1, 90000 + (i * 500 if n == 0 else 0)] for i in range(20)] for n in range(have)]}


def fake_get(path):
    api["asked"] += 1
    year = path[:4]
    if "races.json" in path:
        return {"RaceTable": {"Races": api["cal"].get(year, [])}}
    r = api["round"].get(year)
    rows = [{"position": "1", "Driver": {"code": "D00", "permanentNumber": "1"}, "points": "25", "wins": "1"}]
    return {"StandingsTable": {"StandingsLists": [{"round": str(r), "season": year, "DriverStandings": rows}] if r else []}}


B._get = fake_get
B.fetch_race = lambda y, r: (api.__setitem__("asked", api["asked"] + 1), api["races"].get((int(y), int(r))))[1]


def run(at, quick):
    api["asked"] = 0
    U.update(OUT, OVERRIDE, datetime.fromisoformat(at + "+00:00"), quick)
    for name, row in zip(("latest.json", "season.jsonl"), (OUT / "stamp.txt").read_text().splitlines()):
        b = (OUT / name).read_bytes()
        assert row == f"{zlib.crc32(b):08x} {len(b)}"
    latest = json.loads((OUT / "latest.json").read_text())
    return latest, [json.loads(x) for x in (OUT / "season.jsonl").read_text().splitlines()], api["asked"]


OUT = Path(tempfile.mkdtemp())
for f in ("latest.json", "season.jsonl"):
    shutil.copy(HERE.parent / "firmware/assets" / {"latest.json": "demo.json"}.get(f, f), OUT / f)

# winter, no calendar for the new year yet
api["cal"]["2026"] = [{"round": "23", "raceName": "Abu Dhabi Grand Prix", "date": "2026-12-06", "time": "13:00:00Z"}]
api["round"]["2026"] = 23
a, s, _ = run("2026-12-24T05:00:00", False)
assert a["next"]["source"] == "override" and len(s) == 23
before = (OUT / "latest.json").read_text()
run("2026-12-25T05:00:00", False)
assert (OUT / "latest.json").read_text() == before, "a quiet day must not change the file"

# new year, calendar is there
api["cal"]["2027"] = [{"round": str(i + 1), "raceName": n, "date": d, "time": "15:00:00Z", "Qualifying": {"date": d, "time": "10:00:00Z"}}
                      for i, (n, d) in enumerate((("Bahrain Grand Prix", "2027-03-14"), ("Second Grand Prix", "2027-03-21"), ("Third Grand Prix", "2027-12-05")))]
a, s, _ = run("2027-01-02T05:00:00", False)
assert a["next"]["source"] == "jolpica" and a["next"]["race"] == "2027-03-14T15:00:00Z" and len(s) == 23 and a["last"]["round"] == 23

# race day: nothing to ask before the end, then no result, then half the laps, then everything
assert run("2027-03-14T14:07:00", True)[2] == 0 and run("2027-03-14T16:07:00", True)[2] == 0
a, s, n = run("2027-03-14T16:27:00", True)
assert n and a["next"]["round"] == 1 and a["last"]["round"] == 23
api["races"][2027, 1] = race(2027, 1, "Bahrain Grand Prix", "2027-03-14", have=3)
assert run("2027-03-14T16:47:00", True)[0]["last"]["round"] == 23
api["races"][2027, 1] = race(2027, 1, "Bahrain Grand Prix", "2027-03-14")
a, s, _ = run("2027-03-14T17:07:00", True)
assert a["last"]["round"] == 1 and a["next"]["round"] == 2 and len(s) == 1 and a["standings"]["season"] == 2026
api["round"]["2027"] = 1  # standings come later
assert run("2027-03-14T17:27:00", True)[0]["standings"]["season"] == 2027
assert run("2027-03-14T17:47:00", True)[2] == 0

# a penalty two days later
api["races"][2027, 1]["drivers"][1]["time"] += 5000
assert run("2027-03-16T05:00:00", False)[0]["classification"][1]["gap_ms"] == 5500

# the job slept through a race day, the daily run catches up
api["races"][2027, 2] = race(2027, 2, "Second Grand Prix", "2027-03-21")
api["round"]["2027"] = 2
a, s, _ = run("2027-03-25T05:00:00", False)
assert len(s) == 2 and a["last"]["round"] == 2 and a["next"]["round"] == 3

# a race without a result (cancelled) does not block the calendar for ever
a, s, _ = run("2027-12-08T05:00:00", False)
assert a["next"] is None and a["last"]["round"] == 2
shutil.rmtree(OUT)
print("all good")
