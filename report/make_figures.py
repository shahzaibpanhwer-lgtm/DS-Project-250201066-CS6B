#!/usr/bin/env python3
"""Generate clean histogram bar charts from benchmark CSV."""
import csv, os, sys
try:
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    import numpy as np
except ImportError:
    sys.exit("pip install matplotlib numpy")

HERE = os.path.dirname(os.path.abspath(__file__))
CSV_PATH = os.path.join(HERE, "..", "benchmarks", "results", "benchmark_summary.csv")
FIG_DIR = os.path.join(HERE, "figures")

COLORS = {"array": "#e74c3c", "trie": "#27ae60", "hash": "#2980b9"}
LABELS = {"array": "Array", "trie": "Trie", "hash": "Hash Table"}

def load():
    rows = []
    with open(CSV_PATH) as f:
        for r in csv.DictReader(f):
            rows.append(r)
    return rows

def fmt_val(v):
    if v >= 1_000_000:
        return f"{v/1_000_000:.1f}M"
    if v >= 1_000:
        return f"{v/1_000:.0f}k"
    if v >= 10:
        return f"{v:.0f}"
    return f"{v:.2f}"

def bar_chart(title, ylabel, data, fname, log=False):
    fig, ax = plt.subplots(figsize=(5, 3))
    structs = ["array", "trie", "hash"]
    x = np.arange(len(data))
    w = 0.22
    for i, s in enumerate(structs):
        vals = [d[s] for d in data]
        ax.bar(x + i*w, vals, w, label=LABELS[s], color=COLORS[s],
               edgecolor="white", linewidth=0.5, zorder=3)
    ax.set_xlabel("Games (N)", fontsize=8.5, fontweight="bold")
    ax.set_ylabel(ylabel, fontsize=8.5)
    ax.set_title(title, fontsize=11, fontweight="bold", pad=8)
    ax.set_xticks(x + w)
    ax.set_xticklabels([d["label"] for d in data], fontsize=8)
    if log:
        ax.set_yscale("log")
    ax.legend(fontsize=7.5, loc="upper left", framealpha=0.9)
    ax.spines["top"].set_visible(False)
    ax.spines["right"].set_visible(False)
    ax.grid(axis="y", alpha=0.3, zorder=0)
    fig.tight_layout()
    fig.savefig(os.path.join(FIG_DIR, fname), dpi=200, bbox_inches="tight")
    plt.close(fig)
    print(f"  wrote {fname}")

def main():
    rows = load()
    sizes = [10000, 25000, 50000, 100000]
    labels = ["10k", "25k", "50k", "100k"]

    def get(n, s, col):
        for r in rows:
            if int(r["n_games"]) == n and r["structure"] == s:
                return float(r[col])
        return 0

    data = [{"label": l, "array": get(n,"array","query_mean_us"), "trie": get(n,"trie","query_mean_us"), "hash": get(n,"hash","query_mean_us")} for n, l in zip(sizes, labels)]
    bar_chart("Query Latency (Mean)", "Microseconds (µs)", data, "hist_query_latency.png", log=True)

    data = [{"label": l, "array": get(n,"array","build_ms"), "trie": get(n,"trie","build_ms"), "hash": get(n,"hash","build_ms")} for n, l in zip(sizes, labels)]
    bar_chart("Build Time", "Milliseconds (ms)", data, "hist_build_time.png", log=True)

    data = [{"label": l, "array": get(n,"array","struct_mb"), "trie": get(n,"trie","struct_mb"), "hash": get(n,"hash","struct_mb")} for n, l in zip(sizes, labels)]
    bar_chart("Allocated Memory", "Megabytes (MB)", data, "hist_memory.png")

    data = [{"label": l, "array": get(n,"array","mixed_ops_per_sec"), "trie": get(n,"trie","mixed_ops_per_sec"), "hash": get(n,"hash","mixed_ops_per_sec")} for n, l in zip(sizes, labels)]
    bar_chart("Mixed Throughput", "Ops / sec", data, "hist_throughput.png", log=True)

    data = [{"label": l, "array": get(n,"array","topk_mean_us"), "trie": get(n,"trie","topk_mean_us"), "hash": get(n,"hash","topk_mean_us")} for n, l in zip(sizes, labels)]
    bar_chart("Top-5 Query Latency", "Microseconds (µs)", data, "hist_topk.png", log=True)

    data = [{"label": l, "array": get(n,"array","entries"), "trie": get(n,"trie","entries"), "hash": get(n,"hash","entries")} for n, l in zip(sizes, labels)]
    bar_chart("Index Entries", "Count", data, "hist_entries.png")

    print("Done.")

if __name__ == "__main__":
    main()
