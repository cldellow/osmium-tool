#!/usr/bin/env python3
"""A Markdown table of benchmark/run.sh's results.

    benchmark/report.py RESULTS_DIR [RESULTS_DIR...]

Reads each folder's times.csv and same.csv. Per file and command: each
build's best time of its rounds and its peak memory, and the first build's
time over each other's (how many times faster it is).
"""
import csv, sys
from collections import defaultdict

best, rss, same, builds, order = {}, defaultdict(int), {}, [], []
for d in (a.rstrip("/") for a in sys.argv[1:]):
    for r in csv.DictReader(open(f"{d}/times.csv")):
        k = (r["pbf"], r["command"])
        if k not in order: order.append(k)
        if r["build"] not in builds: builds.append(r["build"])
        s = float(r["seconds"])
        best[k + (r["build"],)] = min(s, best.get(k + (r["build"],), s))
        rss[k + (r["build"],)] = max(rss[k + (r["build"],)], int(r["max_rss_kb"]))
    for r in csv.DictReader(open(f"{d}/same.csv")):
        same[(r["pbf"], r["command"])] = r["identical"]

base = builds[0]
head = ["file", "command"] + [f"{b} (s)" for b in builds] + [f"{base} / {b}" for b in builds[1:]] + [f"{b} peak memory (GB)" for b in builds] + ["same output"]
print("| " + " | ".join(head) + " |")
print("|" + "---|" * len(head))
for k in order:
    t = [best.get(k + (b,)) for b in builds]
    row = list(k) + [f"{x:.1f}" if x is not None else "" for x in t]
    row += [f"{t[0] / x:.2f}×" if x and t[0] else "" for x in t[1:]]
    row += [f"{rss[k + (b,)] / 1024 / 1024:.1f}" for b in builds]
    row += [same.get(k, "")]
    print("| " + " | ".join(row) + " |")
