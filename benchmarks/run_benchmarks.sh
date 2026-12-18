#!/bin/sh
# ChessTrie - run the full benchmark
#
#   sh benchmarks/run_benchmarks.sh            (or: make bench)
#
# For every dataset size (10k, 25k, 50k, 100k games) and every structure
# (array, trie, hash) it runs build/bench RUNS times, each in a fresh process
# so peak-memory readings do not mix. Then it runs build/crosscheck on each
# size, which re-checks correctness and counts how many of the same 10,000
# queries transpositions affect.
#
# Output (overwritten each run):
#   benchmarks/results/benchmark_runs.csv    one row per bench run
#   benchmarks/results/transpositions.csv    one row per dataset size
#
# Then:  python3 benchmarks/plot_results.py   (summary table + graphs)
#
# Needs the datasets in data/processed/ (README section 4.2) and the
# binaries (make). Takes about 5 minutes, mostly the array at 100k games.

set -e
cd "$(dirname "$0")/.."

RUNS=${RUNS:-3}
QUERIES=${QUERIES:-10000}
SIZES=${SIZES:-"10k 25k 50k 100k"}
OUT=benchmarks/results
mkdir -p "$OUT"

for size in $SIZES; do
    if [ ! -f "data/processed/games_$size.uci" ]; then
        echo "missing data/processed/games_$size.uci - see README section 4.2" >&2
        exit 1
    fi
done

rm -f "$OUT/benchmark_runs.csv"
echo "== benchmark: $RUNS runs x {array, trie, hash} x {$SIZES}, $QUERIES queries each"
for size in $SIZES; do
    for run in $(seq 1 "$RUNS"); do
        for structure in array trie hash; do
            ./build/bench --data "data/processed/games_$size.uci" --structure "$structure" \
                --queries "$QUERIES" --run "$run" --csv "$OUT/benchmark_runs.csv"
        done
    done
done

echo "== correctness cross-check and transposition count"
echo "n_games,queries,transposed_queries,trie_nodes,hash_entries" > "$OUT/transpositions.csv"
for size in $SIZES; do
    ./build/crosscheck "data/processed/games_$size.uci" 1000000 "$QUERIES" > "$OUT/crosscheck_$size.txt"
    tail -1 "$OUT/crosscheck_$size.txt"
    grep '^csv,' "$OUT/crosscheck_$size.txt" | cut -d, -f2- >> "$OUT/transpositions.csv"
done

echo "== done: $OUT/benchmark_runs.csv, $OUT/transpositions.csv"
