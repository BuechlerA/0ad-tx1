#!/usr/bin/env python3
# dispstats.py <displaylog>...: display intervals after the first 300 frames, and the late ones (over 40 ms) by
# what the frame's update carried: 1 = a turn's start, 16 = its second half, 32 = its tail (0.28: the AI's read of
# the state, the pathfinder's grid), 2 = the GUI's update, 4 = AI, 8 = garbage collection (CGame::GetFrameWork).
import collections, sys
for p in sys.argv[1:]:
    rows = [l.split() for l in open(p) if l.strip()][300:]
    v = sorted(int(r[0]) / 1000 for r in rows)
    n = len(v)
    if not n:
        print(f"{p}: no frames"); continue
    q = lambda f: v[min(n - 1, int(f * n))]
    late = collections.Counter(int(r[1]) for r in rows if int(r[0]) > 40000)
    total = sum(late.values())
    print(f"{p.split('/')[-1]}: {n} frames, p1 {q(.01):.2f} p50 {q(.5):.2f} p99 {q(.99):.2f} p99.9 {q(.999):.2f} ms; "
          f"late {total} ({total / n * 100:.2f} %), by update {dict(late)}")
