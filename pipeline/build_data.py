#!/usr/bin/env python3
"""
Turns results, lap times and pit stops from the Jolpica API into one compact file for the display.
update.py uses this every day. By hand:

  build_data.py --season current --out season.jsonl     all finished races of a season, one per line, oldest first
  build_data.py --live --out latest.json                the last race with calendar and standings

Data source: Jolpica F1 API (https://jolpi.ca), CC BY-NC-SA 4.0. The generated files stay under the same licence.
"""
import argparse
import json
import statistics
import sys
import time
import urllib.error
import urllib.request
from datetime import datetime, timezone
from pathlib import Path

API = "https://api.jolpi.ca/ergast/f1/"
REQUEST_PAUSE_S = 7.5          # Jolpica has an hourly limit; a whole season takes about 45 minutes
SC_FACTOR = 1.07                # lap slower than 107 % of the race median counts as neutralised
FORMAT_VERSION = 1


# ---------------------------------------------------------------- fetching

def _get(path, retries=6):
    url = API + path
    last = None
    for attempt in range(retries):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": "race-tyre-display (github.com/Bugosaurus/race-tyre-display)"})
            with urllib.request.urlopen(req, timeout=30) as r:
                data = json.load(r)
            time.sleep(REQUEST_PAUSE_S)
            return data["MRData"]
        except urllib.error.HTTPError as e:
            last = e
            wait = e.headers.get("Retry-After", "")
            time.sleep(min(900, int(wait) + 5) if wait.isdigit() else 60 * (attempt + 1) if e.code == 429 else 5 * 2 ** attempt)
        except Exception as e:  # Cloudflare hiccup, network
            last = e
            time.sleep(5 * 2 ** attempt)
    raise RuntimeError(f"Jolpica request failed: {url}: {last}")


def _to_ms(t):
    parts = t.split(":")
    if len(parts) == 2:
        return round((int(parts[0]) * 60 + float(parts[1])) * 1000)
    return round(float(parts[0]) * 1000)


def fetch_race(season, rnd):
    """One finished race: results, pit stops and every lap. None while Jolpica has no results or no laps yet."""
    base = f"{season}/{rnd}"
    races = _get(base + "/results.json?limit=100")["RaceTable"]["Races"]
    if not races:
        return None
    race, res = races[0], races[0]["Results"]
    pit_races = _get(base + "/pitstops.json?limit=100")["RaceTable"]["Races"]
    pits = pit_races[0]["PitStops"] if pit_races else []
    laps, off, total = [], 0, 1
    while off < total:
        m = _get(base + f"/laps.json?limit=100&offset={off}")
        total = int(m["total"])
        if not total:
            return None
        laps += m["RaceTable"]["Races"][0]["Laps"]
        off += 100
    drv = [x["Driver"]["driverId"] for x in res]
    lap_map = {}
    for L in laps:  # one lap can be split across two pages
        lap_map.setdefault(int(L["number"]), []).extend(L["Timings"])
    lap_list = [[[drv.index(t["driverId"]), int(t["position"]), _to_ms(t["time"])] for t in lap_map[n]]
                for n in sorted(lap_map)]
    return {
        "race": {"n": race["raceName"], "round": int(race["round"]), "date": race["date"],
                 "time": race.get("time"), "circuit": race["Circuit"]["circuitName"]},
        "drivers": [{"id": x["Driver"]["driverId"], "code": x["Driver"].get("code") or x["Driver"]["familyName"][:3].upper(),
                     "num": x["number"], "team": x["Constructor"]["name"], "grid": int(x["grid"]), "pos": int(x["position"]),
                     "laps": int(x["laps"]), "status": x["status"],
                     "time": int(x["Time"]["millis"]) if x.get("Time") and x["Time"].get("millis") else None,
                     "fl": x.get("FastestLap")} for x in res],
        "pits": [[drv.index(p["driverId"]), int(p["lap"]), p.get("duration")] for p in pits],
        "laps": lap_list,
    }


def fetch_capture(season="current"):
    """The last race plus calendar and standings, same compact structure as fixtures/*.json."""
    base = f"{season}/"
    capture = fetch_race(season, "last")
    cal_races = _get(base + "races.json?limit=100")["RaceTable"]["Races"]
    st = _get(base + "driverstandings.json")["StandingsTable"]
    lists = st["StandingsLists"]
    standings = None
    if lists:
        L0 = lists[0]
        standings = {"round": int(L0["round"]), "season": int(L0["season"]),
                     "top": [{"p": int(x["position"]), "c": x["Driver"].get("code"), "n": x["Driver"].get("permanentNumber"),
                              "pts": float(x["points"]) if "." in x["points"] else int(x["points"]), "w": int(x["wins"])}
                             for x in L0["DriverStandings"]]}

    def sess(x, k):
        s = x.get(k)
        return f'{s["date"]}T{s["time"]}' if s else None

    return {
        **capture,
        "standings": standings,
        "cal": [{"r": int(x["round"]), "n": x["raceName"], "d": x["date"], "t": x.get("time"),
                 "fp1": sess(x, "FirstPractice"), "q": sess(x, "Qualifying"), "s": sess(x, "Sprint")}
                for x in cal_races],
    }


# ---------------------------------------------------------------- transform

def _iso(d, t):
    return f"{d}T{t}" if t else None


def next_event(capture, override, now):
    """Next race from Jolpica; falls back to the hand maintained calendar file
    when Jolpica has no future race yet (e.g. the new season is not published)."""
    for r in capture.get("cal", []):
        start = _iso(r["d"], r["t"]) or f'{r["d"]}T00:00:00Z'
        if datetime.fromisoformat(start.replace("Z", "+00:00")) > now:
            return {"name": r["n"], "round": r["r"], "race": _iso(r["d"], r["t"]), "date": r["d"],
                    "fp1": r.get("fp1"), "quali": r.get("q"), "sprint": r.get("s"),
                    "source": "jolpica", "tentative": False}
    for r in (override or {}).get("races", []):
        if datetime.fromisoformat(r["date"] + "T23:59:59+00:00") > now:
            return {**r, "source": "override", "tentative": r.get("tentative", True)}
    return None


def shorten_stops(laps_by_driver):
    """A red flag puts the waiting time into one lap of every car. In the replay that would be a standstill of minutes,
    so the same amount is taken off all cars and the gaps stay as they were. Cars a lap down have the long lap one earlier."""
    med = statistics.median(ms for lt in laps_by_driver for ms in lt)
    for _ in range(4):  # at most a few red flags per race
        long = [(n, i) for i, lt in enumerate(laps_by_driver) for n, ms in enumerate(lt) if ms > 3 * med]
        best = max((sum(abs(n - m) <= 2 for n, _ in long) for m, _ in long), default=0)
        mid = next((m for m, _ in long if sum(abs(n - m) <= 2 for n, _ in long) == best), None)
        if mid is None or best < sum(len(lt) > mid for lt in laps_by_driver) / 2:
            return
        group = {}
        for n, i in long:
            if abs(n - mid) <= 2 and laps_by_driver[i][n] > laps_by_driver[i][group.get(i, n)] - 1:
                group[i] = n
        cut = min(laps_by_driver[i][n] for i, n in group.items()) - round(2.2 * med)
        for i, n in group.items():
            laps_by_driver[i][n] -= cut


def build_replay(capture):
    drivers = capture["drivers"]
    n = len(drivers)
    laps_by_driver = [[] for _ in range(n)]          # lap times in ms, in lap order
    reported_pos = [[] for _ in range(n)]
    for lap in capture["laps"]:
        for d, pos, ms in lap:
            laps_by_driver[d].append(ms)
            reported_pos[d].append(pos)

    shorten_stops(laps_by_driver)

    # neutralised laps: median lap time of the field clearly above the race median
    all_laps = [ms for lap in capture["laps"] for _, _, ms in lap]
    race_median = statistics.median(all_laps)
    lap_medians = [statistics.median(ms for _, _, ms in lap) for lap in capture["laps"]]
    sc_laps = [i + 1 for i, m in enumerate(lap_medians) if i > 0 and m > SC_FACTOR * race_median]

    pits = sorted({(d, lap) for d, lap, _ in capture["pits"]})
    return {
        "laps": len(capture["laps"]),
        "drivers": [{"c": x["code"], "n": x["num"], "t": x["team"], "g": x["grid"], "p": x["pos"],
                     "s": "F" if x["status"] in ("Finished", "Lapped") else "R"} for x in drivers],
        "lt": laps_by_driver,       # lap times per driver (ms); the device sums them up
        "pit": [list(p) for p in pits],
        "neutral": sc_laps,
        "_reported_pos": reported_pos,  # only for validation, stripped before publishing
    }


def build_classification(capture):
    """Every car with official position, gap or laps down, and retirements."""
    d = capture["drivers"]
    win, max_laps = d[0]["time"], d[0]["laps"]
    rows = []
    for x in d:
        if x["status"] == "Retired" or x["status"] not in ("Finished", "Lapped"):
            res = {"out": x["laps"] + 1 if x["laps"] < max_laps else None}
        elif x["laps"] < max_laps:
            res = {"down": max_laps - x["laps"]}
        else:
            res = {"gap_ms": None if x is d[0] or not x["time"] or not win else x["time"] - win}
        rows.append({"p": x["pos"], "c": x["code"], "n": x["num"], "g": x["grid"], **res})
    return rows


def build_events(capture, replay):
    """Key moments for the replay. Text is composed on the device, in its language."""
    d = capture["drivers"]
    code = [x["code"] for x in d]
    pits = {}
    for i, lap, _ in capture["pits"]:
        pits.setdefault(lap, set()).add(i)
    ev = []
    leader_prev = next((i for i, x in enumerate(d) if x["grid"] == 1), 0)
    for n, lap in enumerate(capture["laps"], 1):
        leader = next((i for i, p, _ in lap if p == 1), leader_prev)
        if leader != leader_prev:
            who_pitted = leader_prev if leader_prev in pits.get(n, set()) | pits.get(n - 1, set()) else None
            ev.append({"lap": n, "k": "start" if n == 1 else "lead", "c": code[leader],
                       "from": code[leader_prev], "pit": code[who_pitted] if who_pitted is not None else None})
        leader_prev = leader
    for n in replay["neutral"]:
        ev.append({"lap": n, "k": "neutral"})
    for i, x in enumerate(d):
        if x["status"] == "Retired":
            ev.append({"lap": x["laps"] + 1, "k": "out", "c": x["code"]})
        if x.get("fl") and x["fl"]["rank"] == "1":
            ev.append({"lap": int(x["fl"]["lap"]), "k": "fastest", "c": x["code"], "t": x["fl"]["Time"]["time"]})
    ev.append({"lap": len(capture["laps"]), "k": "finish", "c": d[0]["code"],
               "gap_ms": d[1]["time"] - d[0]["time"] if d[1]["time"] and d[0]["time"] else None})
    order = {"start": 0, "out": 1, "neutral": 2, "lead": 3, "fastest": 4, "finish": 5}
    return sorted(ev, key=lambda e: (e["lap"], order[e["k"]]))


def build_device_file(capture, override=None, now=None):
    now = now or datetime.now(timezone.utc)
    d = capture["drivers"]
    winner_ms = d[0]["time"]
    podium = []
    for x in d[:3]:
        gap = None if x is d[0] else (x["time"] - winner_ms if x["time"] and winner_ms else None)
        podium.append({"c": x["code"], "n": x["num"], "gap_ms": gap})
    fl = min((x for x in d if x.get("fl")), key=lambda x: int(x["fl"]["rank"]), default=None)
    replay = build_replay(capture)
    return {
        "v": FORMAT_VERSION,
        "generated": now.isoformat(timespec="seconds"),
        "attribution": "Data: Jolpica F1 API (jolpi.ca), CC BY-NC-SA 4.0, modified",
        "next": next_event(capture, override, now),
        "last": {"name": capture["race"]["n"], "round": capture["race"]["round"],
                 "date": capture["race"]["date"], "podium": podium,
                 "fastest": {"c": fl["code"], "time": fl["fl"]["Time"]["time"], "lap": int(fl["fl"]["lap"])} if fl else None},
        "classification": build_classification(capture),
        "standings": capture.get("standings"),
        "events": build_events(capture, replay),
        "replay": replay,
    }


# ---------------------------------------------------------------- validation

def validate(device, capture):
    """Checks that the replay can be trusted. Returns a list of findings."""
    r = device["replay"]
    out = []
    # 1. reconstructed order at every lap end versus the order Jolpica reports
    cum = []
    for lt in r["lt"]:
        acc, row = 0, []
        for ms in lt:
            acc += ms
            row.append(acc)
        cum.append(row)
    mism, checks = 0, 0
    for lap in range(r["laps"]):
        on_lap = [(cum[i][lap], i) for i in range(len(cum)) if len(cum[i]) > lap]
        order = [i for _, i in sorted(on_lap)]
        for rank, i in enumerate(order, 1):
            checks += 1
            # Jolpica position also ranks cars that are a lap down, so compare only within the same lap
            if r["_reported_pos"][i][lap] != rank:
                mism += 1
    device["order_ok"] = (checks - mism) / checks
    out.append(f"Lap end order matches Jolpica positions: {checks - mism}/{checks} ({100*(checks-mism)/checks:.1f} %)")
    # 2. summed lap times versus official race time for classified cars
    errs = []
    for i, x in enumerate(capture["drivers"]):
        if x["time"] and x["status"] == "Finished" and len(cum[i]) == r["laps"]:
            errs.append(abs(cum[i][-1] - x["time"]))
    if errs:
        out.append(f"Sum of lap times vs official race time, finishers on lead lap: max deviation {max(errs)} ms, median {statistics.median(errs):.0f} ms")
    out.append(f"Neutralised laps detected: {r['neutral'] or 'none'}")
    out.append(f"Retirements: {[d['c'] + ' after lap ' + str(len(r['lt'][i])) for i, d in enumerate(r['drivers']) if d['s'] == 'R']}")
    return out


def build_season(season, path):
    """Every finished race of a season, one JSON object per line. The device picks a line and reads it like the main file."""
    races = _get(f"{season}/races.json?limit=100")["RaceTable"]["Races"]
    now, lines, have = datetime.now(timezone.utc), [], {}
    if Path(path).exists():  # a finished race doesn't change any more, except for penalties in the days after it
        for line in Path(path).read_text(encoding="utf-8").splitlines():
            old = json.loads(line)
            if old["last"]["date"][:4] == races[0]["season"] and (now.date() - datetime.fromisoformat(old["last"]["date"]).date()).days > 7:
                have[old["last"]["round"]] = line
    for x in races:
        if datetime.fromisoformat(x["date"] + "T00:00:00+00:00") > now:
            continue
        if int(x["round"]) in have:
            lines.append(have[int(x["round"])])
            continue
        try:
            capture = fetch_race(x["season"], x["round"])
        except RuntimeError as e:  # keep what is there, the next run continues here
            print("stopped:", e)
            break
        if not capture:
            print("skipped, no laps:", x["raceName"])
            continue
        device = build_device_file(capture, None, now)
        print(f"--- {x['round']} {x['raceName']}")
        for line in validate(device, capture):
            print("check:", line)
        if device.pop("order_ok") < 0.8:
            print("skipped, the order of the cars does not add up")
            continue
        device["replay"].pop("_reported_pos")
        for k in ("next", "standings", "attribution", "v"):
            device.pop(k)
        for d in device["replay"]["drivers"]:
            d.pop("t")
        lines.append(json.dumps(device, separators=(",", ":"), ensure_ascii=False))
    if not lines:
        raise SystemExit("no races, the old file stays")
    Path(path).write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"wrote {path}: {len(lines)} races, {Path(path).stat().st_size} bytes")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--fixture", help="use a captured JSON instead of the live API")
    ap.add_argument("--live", action="store_true")
    ap.add_argument("--standings", help="standings fixture, used with --fixture")
    ap.add_argument("--override", default=str(Path(__file__).with_name("calendar_override.json")))
    ap.add_argument("--now", help="pretend current time, ISO format, for testing")
    ap.add_argument("--out", default="out/latest.json")
    ap.add_argument("--season", help="build the season file: a year or current")
    a = ap.parse_args()
    if a.season:
        return build_season(a.season, a.out)

    capture = json.load(open(a.fixture)) if a.fixture else fetch_capture()
    if a.standings:
        capture["standings"] = json.load(open(a.standings))
    override = json.load(open(a.override)) if Path(a.override).exists() else None
    now = datetime.fromisoformat(a.now.replace("Z", "+00:00")) if a.now else None
    device = build_device_file(capture, override, now)

    for line in validate(device, capture):
        print("check:", line)
    device.pop("order_ok")
    device["replay"].pop("_reported_pos")
    Path(a.out).parent.mkdir(parents=True, exist_ok=True)
    body = json.dumps(device, separators=(",", ":"), ensure_ascii=False)
    Path(a.out).write_text(body, encoding="utf-8")
    print(f"wrote {a.out}: {len(body.encode())} bytes")


if __name__ == "__main__":
    sys.exit(main())
