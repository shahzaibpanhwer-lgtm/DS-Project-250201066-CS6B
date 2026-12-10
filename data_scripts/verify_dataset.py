#!/usr/bin/env python3
"""
ChessTrie - dataset verifier
=============================

Independently re-validates a ``.uci`` dataset slice produced by
``prepare_dataset.py``.

This is a deliberate cross-check rather than a unit test of the converter:
it replays every move of a sampled set of games through a *fresh*
``python-chess`` board and asserts that each move is legal in the position it
claims to occupy.  If the converter ever drifts - wrong castling encoding,
an off-by-one in the ply limit, a desynchronised board - this catches it
before the C++ engine ingests several million bad moves and produces
confidently wrong statistics.

It also reports the structural properties the benchmark depends on:
transposition rate (distinct positions vs. total positions reached) and
branching factor, which together predict how the trie and the hash table
will differ in size.

Usage
-----
    python3 data_scripts/verify_dataset.py data/processed/games_100k.uci
    python3 data_scripts/verify_dataset.py data/processed/games_100k.uci --sample 5000
    python3 data_scripts/verify_dataset.py data/processed/*.uci --sample 2000
"""

from __future__ import annotations

import argparse
import random
import sys
from collections import Counter

try:
    import chess
    import chess.polyglot  # provides the reference Zobrist hash used for stats
except ImportError:  # pragma: no cover
    sys.exit("error: python-chess is required.  Install it with:  pip install chess")


VALID_RESULTS = {"W", "D", "B"}


def verify_line(line: str, lineno: int) -> tuple[bool, str]:
    """Replay one ``.uci`` line and report whether it is wholly legal."""
    parts = line.split()
    if not parts:
        return False, f"line {lineno}: empty"
    if parts[0] not in VALID_RESULTS:
        return False, f"line {lineno}: bad result code {parts[0]!r}"
    if len(parts) < 2:
        return False, f"line {lineno}: no moves"

    board = chess.Board()
    for ply, token in enumerate(parts[1:], start=1):
        if len(token) not in (4, 5):
            return False, f"line {lineno} ply {ply}: malformed UCI {token!r}"
        try:
            move = chess.Move.from_uci(token)
        except ValueError:
            return False, f"line {lineno} ply {ply}: unparseable UCI {token!r}"
        if move not in board.legal_moves:
            return False, (f"line {lineno} ply {ply}: illegal move {token!r} "
                           f"in position {board.fen()}")
        board.push(move)

    return True, ""


def structural_stats(path: str, limit: int) -> dict:
    """Collect transposition and branching statistics over a ``.uci`` file.

    Two quantities are counted, and the gap between them is the whole point of
    comparing Data Structure 2 against Data Structure 3:

    ``distinct_move_prefixes``
        The number of distinct *move sequences* seen.  This is exactly the
        node count of the move-sequence trie, because the trie is keyed on
        move order.

    ``distinct_positions``
        The number of distinct *board positions* seen, by Zobrist hash.  This
        is the entry count of the position hash table.  It is smaller,
        because transpositions - the same position reached by different move
        orders - collapse into one entry.

    Both are counted with 64-bit keys held in sets rather than by storing the
    sequences themselves, so the scan stays within a few hundred MB even over
    the full 100,000-game corpus.  Branching is reported per depth, derived
    from the prefix counts, which avoids holding a child set for every node.

    Note that these statistics are deliberately computed over the *whole*
    file, independently of the ``--sample`` used for legality replay.  Sampling
    a few thousand games would wildly understate the transposition rate: two
    move orders can only be seen to converge if both of them are in the sample.
    """
    # FNV-1a 64-bit, used to give each distinct move prefix a compact id.
    FNV_OFFSET = 0xCBF29CE484222325
    FNV_PRIME = 0x100000001B3
    MASK = 0xFFFFFFFFFFFFFFFF

    distinct_positions: set[int] = set()
    prefixes_by_depth: list[set[int]] = []
    positions_by_depth: list[set[int]] = []
    positions = 0
    plies_total = 0
    games = 0

    with open(path, "r", encoding="ascii") as fh:
        for line in fh:
            if limit and games >= limit:
                break
            parts = line.split()
            if len(parts) < 2:
                continue
            games += 1
            plies_total += len(parts) - 1

            board = chess.Board()
            key = chess.polyglot.zobrist_hash(board)
            prefix_hash = FNV_OFFSET

            for depth, token in enumerate(parts[1:]):
                try:
                    move = chess.Move.from_uci(token)
                except ValueError:
                    break
                if move not in board.legal_moves:
                    break

                # Extend the prefix id by this move, then advance the board.
                for ch in token:
                    prefix_hash = ((prefix_hash ^ ord(ch)) * FNV_PRIME) & MASK
                board.push(move)
                key = chess.polyglot.zobrist_hash(board)

                while len(prefixes_by_depth) <= depth:
                    prefixes_by_depth.append(set())
                    positions_by_depth.append(set())
                prefixes_by_depth[depth].add(prefix_hash)
                positions_by_depth[depth].add(key)
                distinct_positions.add(key)
                positions += 1

    distinct_prefixes = sum(len(s) for s in prefixes_by_depth)

    # Branching at depth d is how many distinct prefixes of length d+1 exist
    # per distinct prefix of length d - i.e. the trie's average fan-out there.
    branching: list[float] = []
    for d in range(len(prefixes_by_depth) - 1):
        parent = len(prefixes_by_depth[d])
        branching.append(len(prefixes_by_depth[d + 1]) / parent if parent else 0.0)

    # Per-ply transposition saving: at ply d the trie must hold one node per
    # distinct move order, whereas a position index holds one entry per
    # distinct board.  The gap is where transpositions actually live, and it
    # is strongly depth-dependent: in the first few plies almost nothing
    # transposes, in the middle opening a great deal does, and deep in the
    # game most lines are unique again.
    saving_by_depth: list[float] = []
    for d in range(len(prefixes_by_depth)):
        pref = len(prefixes_by_depth[d])
        saving_by_depth.append(
            100.0 * (pref - len(positions_by_depth[d])) / pref if pref else 0.0)

    best_depth = max(range(len(saving_by_depth)), key=lambda d: saving_by_depth[d]) \
        if saving_by_depth else -1

    return {
        "games_scanned": games,
        "positions_reached": positions,
        "distinct_positions": len(distinct_positions),
        "distinct_move_prefixes": distinct_prefixes,
        "transposition_savings_pct": (
            100.0 * (distinct_prefixes - len(distinct_positions)) / distinct_prefixes
            if distinct_prefixes else 0.0
        ),
        "mean_branching_factor": (sum(branching) / len(branching)) if branching else 0.0,
        "branching_by_depth": [round(b, 3) for b in branching],
        "unique_prefixes_by_depth": [len(s) for s in prefixes_by_depth],
        "mean_plies": (plies_total / games) if games else 0.0,
        "saving_by_depth": [round(v, 2) for v in saving_by_depth],
        "peak_saving_ply": best_depth + 1,
        "peak_saving_pct": round(saving_by_depth[best_depth], 2) if best_depth >= 0 else 0.0,
        "unique_positions_by_depth": [len(s) for s in positions_by_depth],
    }


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("paths", nargs="+", help="one or more .uci files to verify")
    ap.add_argument("--sample", type=int, default=2000,
                    help="games to legality-replay per file; 0 = all (default: 2000)")
    ap.add_argument("--stats-limit", type=int, default=0,
                    help="games to include in the structural scan; 0 = whole file "
                         "(default: 0, because sampling understates transpositions)")
    ap.add_argument("--seed", type=int, default=20250201,
                    help="RNG seed for reproducible sampling (default: 20250201)")
    args = ap.parse_args()

    rng = random.Random(args.seed)
    exit_code = 0

    for path in args.paths:
        print(f"\n=== {path} " + "=" * max(0, 58 - len(path)))
        try:
            with open(path, "r", encoding="ascii") as fh:
                lines = fh.readlines()
        except OSError as exc:
            print(f"  ERROR: {exc}")
            exit_code = 1
            continue

        total = len(lines)
        print(f"  games in file      : {total:,}")

        # --- legality replay -------------------------------------------------
        indices = range(total)
        if args.sample and args.sample < total:
            indices = sorted(rng.sample(range(total), args.sample))

        failures: list[str] = []
        checked = 0
        for i in indices:
            ok, msg = verify_line(lines[i].rstrip("\n"), i + 1)
            checked += 1
            if not ok:
                failures.append(msg)
                if len(failures) >= 10:
                    break

        if failures:
            print(f"  legality replay    : FAILED ({len(failures)} of {checked} checked)")
            for msg in failures:
                print(f"      - {msg}")
            exit_code = 1
        else:
            print(f"  legality replay    : PASS ({checked:,} games fully replayed)")

        # --- structural statistics ------------------------------------------
        stats = structural_stats(path, args.stats_limit)
        print(f"  structural scan    : {stats['games_scanned']:,} games "
              f"({'whole file' if not args.stats_limit else 'limited'})")
        print(f"  mean plies/game    : {stats['mean_plies']:.2f}")
        print(f"  positions reached  : {stats['positions_reached']:,}")
        print(f"  distinct prefixes  : {stats['distinct_move_prefixes']:,}  "
              f"(what the TRIE must store)")
        print(f"  distinct positions : {stats['distinct_positions']:,}  "
              f"(what the HASH TABLE stores)")
        print(f"  transposition gain : {stats['transposition_savings_pct']:.1f}% fewer nodes")
        print(f"  mean branching     : {stats['mean_branching_factor']:.2f} moves/position")
        depths = stats["unique_prefixes_by_depth"]
        if depths:
            shown = ", ".join(f"d{d + 1}={depths[d]:,}"
                              for d in (0, 1, 3, 7, 15, len(depths) - 1) if d < len(depths))
            print(f"  trie width         : {shown}")
            print(f"  peak transposition : {stats['peak_saving_pct']:.1f}% "
                  f"at ply {stats['peak_saving_ply']}")
            print("  saving by ply      : " + ", ".join(
                f"p{d + 1}={stats['saving_by_depth'][d]:.1f}%"
                for d in range(0, min(len(depths), 24), 4)))

    print()
    return exit_code


if __name__ == "__main__":
    raise SystemExit(main())
