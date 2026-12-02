"""Frame statistics from a present_logger CSV.

usage: analyze.py <log.csv> [start_s] [end_s] [label]

start_s/end_s select a window in seconds since the layer started (default: whole file).
Frame time is the gap between consecutive presents.
"""
import statistics
import sys


def main() -> None:
    path = sys.argv[1]
    start = float(sys.argv[2]) if len(sys.argv) > 2 and sys.argv[2] else 0.0
    end = float(sys.argv[3]) if len(sys.argv) > 3 and sys.argv[3] else float("inf")
    label = sys.argv[4] if len(sys.argv) > 4 else path
    with open(path, encoding="ascii") as f:
        next(f)
        ts = [int(line) / 1e9 for line in f if line.strip()]
    ts = [t for t in ts if start <= t <= end]
    if len(ts) < 3:
        print(f"{label}: not enough presents in window ({len(ts)})")
        return
    gaps = sorted((b - a) * 1000.0 for a, b in zip(ts, ts[1:]))
    n = len(gaps)
    span = ts[-1] - ts[0]

    def pct(p: float) -> float:
        return gaps[min(n - 1, int(round(p / 100.0 * (n - 1))))]

    worst_1pct = gaps[int(n * 0.99):]
    low1 = 1000.0 / statistics.fmean(worst_1pct)
    print(
        f"{label}: window {ts[0]:.1f}-{ts[-1]:.1f}s ({span:.1f}s, {n} frames) | "
        f"avg {n / span:.1f} fps | median {statistics.median(gaps):.2f} ms | "
        f"p95 {pct(95):.2f} ms | p99 {pct(99):.2f} ms | 1% low {low1:.1f} fps | "
        f"max {gaps[-1]:.1f} ms | >25ms {sum(g > 25 for g in gaps)} | >50ms {sum(g > 50 for g in gaps)}"
    )


if __name__ == "__main__":
    main()
