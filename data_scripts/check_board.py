#!/usr/bin/env python3
"""
ChessTrie - cross-check the C++ board against python-chess
===========================================================

Runs ``build/replay_check FILE --fen N``, which prints the C++ board's FEN
after every ply of the first N games, and replays the same games through
python-chess. Every FEN must match exactly: piece placement, side to move,
castling rights and en passant square.

This is the strongest test of the board. Unit tests only cover positions
someone thought to write down; this covers every position in the dataset,
including rare castling-rights and en passant cases nobody planned for.

Usage
-----
    make replay_check
    python3 data_scripts/check_board.py data/processed/games_10k.uci
    python3 data_scripts/check_board.py data/processed/games_100k.uci --games 0   # all
"""

from __future__ import annotations

import argparse
import subprocess
import sys

try:
    import chess
except ImportError:  # pragma: no cover
    sys.exit("error: python-chess is required.  Install it with:  pip install chess")


def python_fens(path: str, max_games: int):
    """Yield one list of FENs per game, as python-chess sees them."""
    with open(path, "r", encoding="ascii") as fh:
        for n, line in enumerate(fh):
            if max_games and n >= max_games:
                return
            parts = line.split()
            if len(parts) < 2:
                continue
            board = chess.Board()
            fens = []
            for token in parts[1:]:
                board.push_uci(token)
                # en_passant="fen" writes the ep square after every double
                # push, which is what the C++ board does. Clocks are not
                # tracked in C++, so they are normalised to "0 1".
                placement = board.fen(en_passant="fen").rsplit(" ", 2)[0]
                fens.append(placement + " 0 1")
            yield fens


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("path", help=".uci dataset file")
    ap.add_argument("--games", type=int, default=10000,
                    help="games to compare; 0 = whole file (default: 10000)")
    ap.add_argument("--binary", default="build/replay_check",
                    help="path to the replay_check binary")
    args = ap.parse_args()

    cmd = [args.binary, args.path, "--fen", str(args.games)]
    out = subprocess.run(cmd, capture_output=True, text=True)
    if out.returncode != 0:
        print(out.stderr, file=sys.stderr)
        print(f"replay_check failed (exit {out.returncode})", file=sys.stderr)
        return 1
    cpp_games = out.stdout.split("\n\n")

    games = plies = 0
    for game_no, py in enumerate(python_fens(args.path, args.games)):
        cpp = cpp_games[game_no].strip("\n").split("\n")
        if len(cpp) != len(py):
            print(f"game {game_no + 1}: C++ has {len(cpp)} plies, python {len(py)}")
            return 1
        for ply, (c, p) in enumerate(zip(cpp, py), start=1):
            if c != p:
                print(f"game {game_no + 1} ply {ply}: MISMATCH\n"
                      f"  C++    {c}\n  python {p}")
                return 1
        games += 1
        plies += len(py)

    print(f"checked {games:,} games, {plies:,} positions: every FEN matches python-chess")
    print("PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
