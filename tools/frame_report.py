"""Report frame consistency by area from local boot logs. Never upload logs."""
import argparse
from collections import defaultdict
from pathlib import Path
import re

PACING = re.compile(r"\[t(\d+)\] EA frame pacing: requested_limit=(\d+), submissions_per_second=([\d.]+), samples=(\d+), elapsed=([\d.]+)s")
INTERVAL = re.compile(r"\[t(\d+)\] EA frame intervals .* p95=([\d.]+), .*over_50ms=(\d+)")
MAP = re.compile(r"EA map request: map=([\d/]+)")


def windows(lines):
    area = "initial"
    pending = {}
    for line in lines:
        if match := MAP.search(line):
            area = match[1]
        elif match := PACING.search(line):
            thread, cap, fps, count, elapsed = match.groups()
            pending[thread] = (area, int(cap), float(fps), int(count), float(elapsed))
        elif match := INTERVAL.search(line):
            data = pending.pop(match[1], None)
            if data:
                yield match[1], data, float(match[2]), int(match[3])


def report(path):
    with path.open(encoding="utf-8", errors="replace") as log:
        samples = list(windows(log))
    if not samples:
        raise ValueError(f"No completed samples in {path.name}")
    # Loading workers also issue swaps, sometimes minutes apart.
    totals = defaultdict(int)
    for thread, data, *_ in samples:
        totals[thread] += data[3]
    main = max(totals, key=totals.get)
    groups = defaultdict(list)
    for thread, (area, cap, fps, count, elapsed), p95, stalls in samples:
        if thread == main:
            groups[area, cap].append((fps, count, elapsed, p95, stalls))
    print(path.name, "including loads and menus, initial = before first map request")
    print("Area         cap  seconds   avg FPS   worst FPS   worst p95 ms   >50ms   windows below 98%")
    for (area, cap), rows in groups.items():
        fps, counts, elapsed, p95, stalls = zip(*rows)
        print(f"{area:12} {cap:3} {sum(elapsed):8.1f} {sum(counts)/sum(elapsed):9.2f}"
              f" {min(fps):10.2f} {max(p95):14.2f} {sum(stalls):7}"
              f"   {sum(x < cap*.98 for x in fps)}/{len(rows)}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("logs", type=Path, nargs="+")
    for file in parser.parse_args().logs:
        report(file)
