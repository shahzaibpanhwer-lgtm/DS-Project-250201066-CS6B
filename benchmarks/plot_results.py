#!/usr/bin/env python3
"""
ChessTrie - summarise benchmark results and draw the graphs
============================================================

Reads the raw results written by ``benchmarks/run_benchmarks.sh``:

    benchmarks/results/benchmark_runs.csv   one row per (size, structure, run)
    benchmarks/results/transpositions.csv   one row per size

and writes:

    benchmarks/results/benchmark_summary.csv   median of the runs
    benchmarks/results/benchmark_summary.md    the same, as Markdown tables
    report/figures/*.png                       the graphs used in the report

The median (not the mean) of the repeated runs is reported, so one run
disturbed by the machine doing something else does not skew the result.

Usage
-----
    pip install matplotlib
    python3 benchmarks/plot_results.py
"""

from __future__ import annotations

import csv
import os
import statistics
import sys
from collections import defaultdict

try:
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from matplotlib.ticker import FuncFormatter
except ImportError:  # pragma: no cover
    sys.exit("error: matplotlib is required.  Install it with:  pip install matplotlib")

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RESULTS = os.path.join(ROOT, "benchmarks", "results")
FIGURES = os.path.join(ROOT, "report", "figures")

STRUCTURES = ("array", "trie", "hash")
LABEL = {"array": "Array (linear scan)", "trie": "Trie (move order)",
         "hash": "Hash table (position)"}
# Three fixed categorical colours, always in this order, one per structure.
COLOR = {"array": "#257de0", "trie": "#f47230", "hash": "#00b894"}
MARKER = {"array": "o", "trie": "s", "hash": "^"}

TEXT = "#191919"
TEXT_2 = "#666666"
GRID = "#e6e6e6"

NUMERIC = ("entries", "struct_mb", "used_mb", "peak_mb", "baseline_mb", "build_ms",
           "query_mean_us", "query_p50_us", "query_p99_us", "topk_mean_us",
           "topk_p50_us", "topk_p99_us", "mixed_ops_per_sec", "checksum",
           "hash_capacity", "hash_load", "hash_rehashes", "hash_insert_probes",
           "hash_query_probes", "hash_longest_cluster", "hash_edges")


def load_runs(path: str) -> dict:
    """{(n_games, structure): {metric: median over runs}}"""
    grouped: dict = defaultdict(lambda: defaultdict(list))
    with open(path, newline="") as fh:
        for row in csv.DictReader(fh):
            key = (int(row["n_games"]), row["structure"])
            for m in NUMERIC:
                if row.get(m) not in (None, ""):
                    grouped[key][m].append(float(row[m]))
            grouped[key]["runs"].append(1.0)
    return {k: {m: (statistics.median(v) if m != "runs" else len(v)) for m, v in d.items()}
            for k, d in grouped.items()}


def load_transpositions(path: str) -> dict:
    out = {}
    if not os.path.exists(path):
        return out
    with open(path, newline="") as fh:
        for row in csv.DictReader(fh):
            out[int(row["n_games"])] = {k: int(v) for k, v in row.items()}
    return out


# --------------------------------------------------------------------------
# Tables
# --------------------------------------------------------------------------

def k(n: int) -> str:
    return f"{n // 1000}k"


def fmt_us(v: float) -> str:
    return f"{v:,.0f}" if v >= 100 else f"{v:.2f}"


def write_summary(summary: dict, trans: dict) -> None:
    sizes = sorted({n for n, _ in summary})
    with open(os.path.join(RESULTS, "benchmark_summary.csv"), "w", newline="") as fh:
        w = csv.writer(fh)
        w.writerow(["n_games", "structure", "runs"] + list(NUMERIC))
        for n in sizes:
            for s in STRUCTURES:
                d = summary.get((n, s))
                if d:
                    w.writerow([n, s, d["runs"]] + [d.get(m, "") for m in NUMERIC])

    lines = []
    lines.append("### Main results (median of runs)\n")
    lines.append("| N (games) | Structure | Build (ms) | Query mean (µs) | Query p99 (µs) "
                 "| Top-5 mean (µs) | Mixed ops/s | Allocated (MB) | Peak RAM (MB) "
                 "| Entries |")
    lines.append("|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|")
    for n in sizes:
        for s in STRUCTURES:
            d = summary.get((n, s))
            if not d:
                continue
            lines.append(
                f"| {n:,} | {s} | {d['build_ms']:,.1f} | {fmt_us(d['query_mean_us'])} "
                f"| {fmt_us(d['query_p99_us'])} | {fmt_us(d['topk_mean_us'])} "
                f"| {d['mixed_ops_per_sec']:,.0f} | {d['struct_mb']:,.1f} "
                f"| {d['peak_mb']:,.1f} | {int(d['entries']):,} |")

    lines.append("\n### Memory: allocated vs. actually used (MB)\n")
    lines.append("| N (games) | Structure | Allocated | Used by data | Spare capacity "
                 "| Peak RSS | RSS before build |")
    lines.append("|---:|---|---:|---:|---:|---:|---:|")
    for n in sizes:
        for s in STRUCTURES:
            d = summary.get((n, s))
            if not d:
                continue
            spare = 100 * (1 - d["used_mb"] / d["struct_mb"]) if d["struct_mb"] else 0
            lines.append(f"| {n:,} | {s} | {d['struct_mb']:,.1f} | {d['used_mb']:,.1f} "
                         f"| {spare:.0f}% | {d['peak_mb']:,.1f} | {d['baseline_mb']:,.1f} |")

    lines.append("\n### Hash table behaviour\n")
    lines.append("| N (games) | Entries | Slots | Load factor | Rehashes "
                 "| Probes / insert | Probes / query | Longest cluster | Edges |")
    lines.append("|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
    for n in sizes:
        d = summary.get((n, "hash"))
        if not d:
            continue
        lines.append(f"| {n:,} | {int(d['entries']):,} | {int(d['hash_capacity']):,} "
                     f"| {d['hash_load']:.2f} | {int(d['hash_rehashes'])} "
                     f"| {d['hash_insert_probes']:.2f} | {d['hash_query_probes']:.2f} "
                     f"| {int(d['hash_longest_cluster'])} | {int(d['hash_edges']):,} |")

    if trans:
        lines.append("\n### Transpositions\n")
        lines.append("| N (games) | Trie nodes | Hash entries | Entries saved "
                     "| Queries with extra games found |")
        lines.append("|---:|---:|---:|---:|---:|")
        for n in sizes:
            t = trans.get(n)
            if not t:
                continue
            saved = t["trie_nodes"] - t["hash_entries"]
            lines.append(f"| {n:,} | {t['trie_nodes']:,} | {t['hash_entries']:,} "
                         f"| {saved:,} ({100 * saved / t['trie_nodes']:.1f}%) "
                         f"| {t['transposed_queries']:,} / {t['queries']:,} "
                         f"({100 * t['transposed_queries'] / t['queries']:.1f}%) |")

    lines.append("\n### Answer checksums (sum of games over all queries)\n")
    lines.append("| N (games) | array | trie | hash |")
    lines.append("|---:|---:|---:|---:|")
    for n in sizes:
        row = [f"{int(summary[(n, s)]['checksum']):,}" if (n, s) in summary else "-"
               for s in STRUCTURES]
        lines.append(f"| {n:,} | " + " | ".join(row) + " |")

    with open(os.path.join(RESULTS, "benchmark_summary.md"), "w") as fh:
        fh.write("\n".join(lines) + "\n")


# --------------------------------------------------------------------------
# Figures
# --------------------------------------------------------------------------

def style_axes(ax, title: str, ylabel: str, sizes: list, log: bool) -> None:
    ax.set_title(title, loc="left", fontsize=12, color=TEXT, pad=10, fontweight="bold")
    ax.set_xlabel("Games indexed (N)", color=TEXT_2, fontsize=10)
    ax.set_ylabel(ylabel, color=TEXT_2, fontsize=10)
    ax.set_xticks(sizes)
    ax.set_xticklabels([k(n) for n in sizes])
    if log:
        ax.set_yscale("log")
    ax.grid(True, axis="y", color=GRID, linewidth=0.8, which="major")
    ax.set_axisbelow(True)
    for side in ("top", "right"):
        ax.spines[side].set_visible(False)
    for side in ("left", "bottom"):
        ax.spines[side].set_color("#bdbdbd")
    ax.tick_params(colors=TEXT_2, labelsize=9)


def end_label(ax, x, y, text) -> None:
    """Name the line at its right end, in text colour (not the series colour)."""
    ax.annotate(text, (x, y), xytext=(8, 0), textcoords="offset points",
                va="center", fontsize=9, color=TEXT)


def line_chart(summary, sizes, metric, title, ylabel, filename, log=False,
               value_fmt=None, structures=STRUCTURES, legend_loc="upper left") -> None:
    fig, ax = plt.subplots(figsize=(7.2, 4.2), dpi=200)
    for s in structures:
        xs = [n for n in sizes if (n, s) in summary]
        ys = [summary[(n, s)][metric] for n in xs]
        ax.plot(xs, ys, color=COLOR[s], linewidth=2, marker=MARKER[s], markersize=6,
                markeredgecolor="white", markeredgewidth=1.2, label=LABEL[s])
        last = value_fmt(ys[-1]) if value_fmt else ""
        end_label(ax, xs[-1], ys[-1], f"{s}  {last}".strip())
    style_axes(ax, title, ylabel, sizes, log)
    ax.set_xlim(sizes[0] - 4000, sizes[-1] * 1.18)
    ax.legend(frameon=False, fontsize=9, loc=legend_loc, labelcolor=TEXT)
    fig.tight_layout()
    fig.savefig(os.path.join(FIGURES, filename))
    plt.close(fig)


def memory_chart(summary, sizes) -> None:
    fig, ax = plt.subplots(figsize=(7.2, 4.2), dpi=200)
    for s in STRUCTURES:
        xs = [n for n in sizes if (n, s) in summary]
        alloc = [summary[(n, s)]["struct_mb"] for n in xs]
        used = [summary[(n, s)]["used_mb"] for n in xs]
        ax.plot(xs, alloc, color=COLOR[s], linewidth=2, marker=MARKER[s], markersize=6,
                markeredgecolor="white", markeredgewidth=1.2, label=f"{LABEL[s]} - allocated")
        ax.plot(xs, used, color=COLOR[s], linewidth=1.5, linestyle=(0, (4, 3)),
                label=f"{LABEL[s]} - holding data")
        end_label(ax, xs[-1], alloc[-1], f"{s}  {alloc[-1]:.0f} MB")
    style_axes(ax, "Memory held by each structure", "Megabytes", sizes, False)
    ax.set_xlim(sizes[0] - 4000, sizes[-1] * 1.18)
    ax.legend(frameon=False, fontsize=8, loc="upper left", labelcolor=TEXT)
    fig.tight_layout()
    fig.savefig(os.path.join(FIGURES, "memory.png"))
    plt.close(fig)


def entries_chart(trans, sizes) -> None:
    if not trans:
        return
    xs = [n for n in sizes if n in trans]
    trie = [trans[n]["trie_nodes"] / 1e6 for n in xs]
    hash_ = [trans[n]["hash_entries"] / 1e6 for n in xs]
    fig, ax = plt.subplots(figsize=(7.2, 4.2), dpi=200)
    ax.plot(xs, trie, color=COLOR["trie"], linewidth=2, marker=MARKER["trie"], markersize=6,
            markeredgecolor="white", markeredgewidth=1.2, label="Trie nodes (distinct move orders)")
    ax.plot(xs, hash_, color=COLOR["hash"], linewidth=2, marker=MARKER["hash"], markersize=6,
            markeredgecolor="white", markeredgewidth=1.2,
            label="Hash entries (distinct positions)")
    for n, t, h in zip(xs, trie, hash_):
        ax.annotate(f"-{100 * (t - h) / t:.1f}%", (n, h), xytext=(10, -12),
                    textcoords="offset points", ha="left", fontsize=8, color=TEXT_2)
    ax.set_ylim(bottom=0)
    end_label(ax, xs[-1], trie[-1], f"trie  {trie[-1]:.2f} M")
    end_label(ax, xs[-1], hash_[-1], f"hash  {hash_[-1]:.2f} M")
    style_axes(ax, "Entries stored: transpositions merge positions",
               "Millions of entries", sizes, False)
    ax.set_xlim(sizes[0] - 4000, sizes[-1] * 1.2)
    ax.legend(frameon=False, fontsize=9, loc="upper left", labelcolor=TEXT)
    fig.tight_layout()
    fig.savefig(os.path.join(FIGURES, "entries.png"))
    plt.close(fig)


def main() -> int:
    runs_path = os.path.join(RESULTS, "benchmark_runs.csv")
    if not os.path.exists(runs_path):
        sys.exit(f"error: {runs_path} not found - run  sh benchmarks/run_benchmarks.sh  first")
    os.makedirs(FIGURES, exist_ok=True)

    summary = load_runs(runs_path)
    trans = load_transpositions(os.path.join(RESULTS, "transpositions.csv"))
    sizes = sorted({n for n, _ in summary})
    write_summary(summary, trans)

    us = lambda v: f"{v:,.0f} µs" if v >= 100 else f"{v:.2f} µs"
    line_chart(summary, sizes, "query_mean_us",
               "Statistics query: mean latency (log scale)", "Microseconds per query",
               "query_latency.png", log=True, value_fmt=us, legend_loc="center left")
    line_chart(summary, sizes, "topk_mean_us",
               "Top-5 continuation query: mean latency (log scale)",
               "Microseconds per query", "topk_latency.png", log=True, value_fmt=us,
               legend_loc="center left")
    line_chart(summary, sizes, "build_ms", "Build time: inserting every game",
               "Milliseconds", "build_time.png", value_fmt=lambda v: f"{v:,.0f} ms")
    line_chart(summary, sizes, "mixed_ops_per_sec",
               "Throughput: 70/30 mixed workload (log scale)", "Operations per second",
               "throughput.png", log=True, value_fmt=lambda v: f"{v:,.0f}/s",
               legend_loc="center left")
    line_chart(summary, sizes, "query_mean_us", "Statistics query: trie vs. hash table",
               "Microseconds per query", "query_latency_indexed.png",
               value_fmt=us, structures=("trie", "hash"))
    memory_chart(summary, sizes)
    entries_chart(trans, sizes)

    print(f"wrote {RESULTS}/benchmark_summary.csv and .md")
    print(f"wrote figures to {FIGURES}/")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
