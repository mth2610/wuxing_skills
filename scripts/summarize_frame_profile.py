#!/usr/bin/env python3
"""Summarize visible fixture or gameplay FRAME_PROFILE logs."""

import argparse
import math
from pathlib import Path
import re
import statistics


FRAME = re.compile(r"\bFRAME_PROFILE: frame=(\d+) total=([0-9]+(?:\.[0-9]+)?)")
DELIVERED = re.compile(r"\bdelivered=([0-9]+(?:\.[0-9]+)?)")


def percentile(ordered, quantile):
    position = quantile * (len(ordered) - 1)
    lower = math.floor(position)
    fraction = position - lower
    return ordered[lower] + fraction * (ordered[math.ceil(position)] - ordered[lower])


def summarize(samples, budget, tolerance):
    frame_times = sorted(milliseconds for _, milliseconds in samples)
    tail_count = max(1, math.ceil(0.01 * len(frame_times)))
    misses = streak = longest = 0
    previous_frame = -2
    for frame, milliseconds in samples:
        if milliseconds > budget + tolerance:
            misses += 1
            streak = streak + 1 if frame == previous_frame + 1 else 1
            longest = max(longest, streak)
        else:
            streak = 0
        previous_frame = frame
    return (
        len(frame_times),
        1000.0 / statistics.mean(frame_times),
        statistics.median(frame_times),
        percentile(frame_times, 0.95),
        percentile(frame_times, 0.99),
        1000.0 / statistics.mean(frame_times[-tail_count:]),
        100.0 * misses / len(frame_times),
        longest,
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("logs", nargs="+", type=Path, help="One benchmark run per file")
    parser.add_argument("--refresh-hz", type=float, default=60.0)
    parser.add_argument("--tolerance-ms", type=float, default=0.0,
                        help="Allowance when counting frames over the refresh budget")
    parser.add_argument("--start-frame", type=int, default=0)
    parser.add_argument("--end-frame", type=int, help="Exclude this frame and later")
    parser.add_argument("--metric", choices=("total", "delivered"), default="total",
                        help="Profiled loop duration or raylib frame interval")
    args = parser.parse_args()
    if not math.isfinite(args.refresh_hz) or args.refresh_hz <= 0:
        parser.error("--refresh-hz must be finite and positive")
    if not math.isfinite(args.tolerance_ms) or args.tolerance_ms < 0:
        parser.error("--tolerance-ms must be finite and non-negative")

    budget = 1000.0 / args.refresh_hz
    print(f"{args.metric} frame budget {budget:.3f} ms, tolerance {args.tolerance_ms:.3f} ms")
    print("run\tframes\tmean FPS\tP50 ms\tP95 ms\tP99 ms\t1% low FPS\tover budget\tlongest streak")
    for log in args.logs:
        samples = []
        with log.open(encoding="utf-8", errors="replace") as stream:
            for line in stream:
                match = FRAME.search(line)
                if not match:
                    continue
                frame = int(match[1])
                if frame < args.start_frame or (args.end_frame is not None and frame >= args.end_frame):
                    continue
                delivered = DELIVERED.search(line) if args.metric == "delivered" else None
                if args.metric == "delivered" and not delivered:
                    parser.error(f"{log} does not contain delivered frame intervals")
                milliseconds = float(delivered[1] if delivered else match[2])
                if milliseconds > 0:
                    samples.append((frame, milliseconds))
        if not samples:
            parser.error(f"{log} has no samples in the requested interval")
        result = summarize(samples, budget, args.tolerance_ms)
        count, fps, p50, p95, p99, low, over, streak = result
        print(f"{log}\t{count}\t{fps:.1f}\t{p50:.2f}\t{p95:.2f}\t{p99:.2f}\t"
              f"{low:.1f}\t{over:.1f}%\t{streak}")


if __name__ == "__main__":
    main()
