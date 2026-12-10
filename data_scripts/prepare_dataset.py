#!/usr/bin/env python3
"""
ChessTrie - dataset preparation
================================

Converts a raw Lichess PGN archive (``.pgn`` or ``.pgn.zst``) into the compact
``.uci`` line format consumed by the C++ benchmark driver, and slices it into
the scaling sizes required by the project brief (N = 10k / 25k / 50k / 100k).

Why a pre-processing step at all?
---------------------------------
PGN stores moves in Standard Algebraic Notation ("Nbd7", "exd5", "O-O").
Resolving SAN to a concrete from-square/to-square pair requires full legal
move generation, including pin and check detection.  Doing that inside the
C++ engine would mean writing a complete chess rules engine, which is far
outside the scope of a data-structures project and would dominate the
benchmark timings we actually care about.

So SAN is resolved exactly once here, offline, using the ``python-chess``
library.  The project brief permits standard libraries for "auxiliary I/O
parsing", which is precisely this.  The C++ side then only has to apply
already-legal from/to moves to a bitboard-free mailbox board and update a
Zobrist hash incrementally - cheap, and it keeps the measured operations
honest.

Output format (one game per line)
---------------------------------
    <result> <uci_move> <uci_move> ...

``<result>`` is a single character from White's point of view:
    W  White won      (PGN "1-0")
    D  Draw           (PGN "1/2-1/2")
    B  Black won      (PGN "0-1")

``<uci_move>`` is 4 characters (``e2e4``) or 5 for a promotion (``e7e8q``).
Castling is encoded as the king's own movement (``e1g1``), which is the
standard UCI convention.

Example line::

    W e2e4 e7e6 d2d4 b7b6 a2a3 c8b7 b1c3 g8h6

Usage
-----
    python3 data_scripts/prepare_dataset.py \
        --input data/raw/lichess_db_standard_rated_2013-01.pgn.zst \
        --out-dir data/processed

    # No network / no archive?  Generate a synthetic corpus instead:
    python3 data_scripts/prepare_dataset.py --synthetic 100000 \
        --out-dir data/processed
"""

from __future__ import annotations

import argparse
import json
import os
import random
import re
import sys
import time
from typing import Iterable, Iterator, TextIO

try:
    import chess
except ImportError:  # pragma: no cover - guidance for a fresh checkout
    sys.exit("error: python-chess is required.  Install it with:  pip install chess")


# --------------------------------------------------------------------------
# Constants
# --------------------------------------------------------------------------

#: PGN "Result" tag -> single-character result code used in the .uci format.
RESULT_CODE = {"1-0": "W", "1/2-1/2": "D", "0-1": "B"}

#: Tokens that appear in movetext but are not moves.
_SKIP_TOKENS = {"1-0", "0-1", "1/2-1/2", "*"}

#: Matches a move-number prefix such as "1." or "23..." (with or without the
#: move glued on, e.g. "1.e4"), so it can be stripped before SAN parsing.
_MOVE_NUMBER_RE = re.compile(r"^\d+\.+")

#: Numeric Annotation Glyphs, e.g. "$1", "$18".
_NAG_RE = re.compile(r"^\$\d+$")

#: Default dataset slice sizes mandated by the project brief.
DEFAULT_SIZES = (10_000, 25_000, 50_000, 100_000)


# --------------------------------------------------------------------------
# PGN streaming
# --------------------------------------------------------------------------

def open_pgn(path: str) -> TextIO:
    """Open a PGN file, transparently decompressing ``.zst`` archives.

    The Lichess archives are Zstandard-compressed and expand to many times
    their on-disk size, so they are streamed rather than decompressed to disk.
    """
    if path.endswith(".zst"):
        try:
            import zstandard
        except ImportError:  # pragma: no cover
            sys.exit("error: zstandard is required for .zst input.  pip install zstandard")
        raw = open(path, "rb")
        # max_window_size is raised because Lichess uses a large window.
        dctx = zstandard.ZstdDecompressor(max_window_size=2**31)
        reader = dctx.stream_reader(raw)
        return io_text_wrapper(reader)
    return open(path, "r", encoding="utf-8", errors="replace")


def io_text_wrapper(binary_stream):
    """Wrap a binary stream as UTF-8 text, tolerating the odd bad byte."""
    import io
    return io.TextIOWrapper(binary_stream, encoding="utf-8", errors="replace")


def iter_pgn_games(fh: Iterable[str]) -> Iterator[tuple[dict, str]]:
    """Yield ``(headers, movetext)`` pairs from a PGN stream.

    A new game is detected by the ``[Event ...]`` tag, which PGN requires to be
    the first tag of every game.  Using that marker (rather than blank-line
    counting) means games with an empty movetext - common in the 2013 Lichess
    dumps, where a player aborted before moving - do not corrupt the game that
    follows them.
    """
    headers: dict[str, str] = {}
    movetext: list[str] = []

    for line in fh:
        line = line.strip()
        if not line:
            continue

        if line.startswith("["):
            # A new [Event ...] tag means the previous game is complete.
            if line.startswith("[Event ") and headers:
                yield headers, " ".join(movetext)
                headers, movetext = {}, []
            if line.endswith("]"):
                key, _, value = line[1:-1].partition(" ")
                headers[key] = value.strip().strip('"')
        else:
            movetext.append(line)

    if headers:
        yield headers, " ".join(movetext)


def strip_annotations(movetext: str) -> str:
    """Remove ``{comments}`` and ``(variations)`` from a movetext string.

    Both constructs nest, and comments may legally contain parentheses, so a
    simple regex is not enough; this walks the string tracking two depths.
    Lichess exports rarely contain variations, but handling them keeps the
    parser usable against other PGN sources.
    """
    out: list[str] = []
    brace = 0   # depth inside { }
    paren = 0   # depth inside ( )

    for ch in movetext:
        if ch == "{":
            brace += 1
        elif ch == "}":
            brace = max(0, brace - 1)
        elif ch == "(" and brace == 0:
            paren += 1
        elif ch == ")" and brace == 0:
            paren = max(0, paren - 1)
        elif brace == 0 and paren == 0:
            out.append(ch)

    return "".join(out)


def movetext_to_uci(movetext: str, max_plies: int) -> list[str] | None:
    """Convert SAN movetext to a list of UCI move strings.

    Returns ``None`` if the game contains an illegal or unparseable move, which
    happens occasionally in real dumps (truncated downloads, variant games that
    slipped into a standard archive).  Such games are counted and skipped
    rather than aborting the whole conversion.

    Only the first ``max_plies`` half-moves are converted: this is an *opening*
    explorer, and parsing the full 80-ply average game would roughly triple the
    conversion cost for data no query ever reaches.
    """
    board = chess.Board()
    moves: list[str] = []

    for token in strip_annotations(movetext).split():
        if len(moves) >= max_plies:
            break
        if token in _SKIP_TOKENS or _NAG_RE.match(token):
            continue

        token = _MOVE_NUMBER_RE.sub("", token)
        if not token or token in _SKIP_TOKENS:
            continue

        try:
            move = board.push_san(token)
        except (ValueError, AssertionError):
            return None
        moves.append(move.uci())

    return moves


# --------------------------------------------------------------------------
# Synthetic fallback corpus
# --------------------------------------------------------------------------

def generate_synthetic_games(count: int, max_plies: int, seed: int = 20250201) -> Iterator[str]:
    """Yield synthetic ``.uci`` lines, for use when the real archive is absent.

    Purely uniform-random play would produce a near-uniform trie in which every
    game follows its own branch, which would flatter the trie and hide the
    transposition behaviour we want to measure.  Instead each position biases
    play toward a small, deterministic set of "book" moves, so popular lines
    recur across games exactly as they do in a real database.
    """
    rng = random.Random(seed)
    results = ("W", "D", "B")
    # Real Lichess outcome split is roughly 49% / 4% / 47%.
    weights = (0.49, 0.04, 0.47)

    for _ in range(count):
        board = chess.Board()
        moves: list[str] = []

        for _ply in range(max_plies):
            legal = list(board.legal_moves)
            if not legal:
                break
            legal.sort(key=lambda m: m.uci())
            # 75% of the time play one of the three "book" moves for this
            # position, chosen deterministically from the position hash.
            if rng.random() < 0.75 and len(legal) > 3:
                idx = (board.transposition_key().__hash__() if hasattr(board, "transposition_key")
                       else hash(board.board_fen())) % 3
                move = legal[idx]
            else:
                move = rng.choice(legal)
            board.push(move)
            moves.append(move.uci())

        if len(moves) < 2:
            continue
        yield f"{rng.choices(results, weights)[0]} {' '.join(moves)}"


# --------------------------------------------------------------------------
# Driver
# --------------------------------------------------------------------------

def write_slices(lines: Iterator[str], out_dir: str, sizes: tuple[int, ...],
                 report_every: int = 10_000) -> dict:
    """Write nested dataset slices and return a statistics manifest.

    The slices are *prefixes* of one another: the first 10,000 lines of
    ``games_100k.uci`` are exactly ``games_10k.uci``.  Keeping them nested
    means the N = 10k and N = 100k benchmark runs differ only in how much of
    the same corpus they ingest, so scaling curves are not contaminated by
    the datasets themselves being different.
    """
    os.makedirs(out_dir, exist_ok=True)
    sizes = tuple(sorted(sizes))
    largest = sizes[-1]

    handles = {n: open(os.path.join(out_dir, f"{label_for(n)}.uci"), "w", encoding="ascii")
               for n in sizes}

    written = 0
    plies_total = 0
    outcome_counts = {"W": 0, "D": 0, "B": 0}
    started = time.time()

    try:
        for line in lines:
            if written >= largest:
                break
            for n, fh in handles.items():
                if written < n:
                    fh.write(line)
                    fh.write("\n")
            written += 1
            outcome_counts[line[0]] += 1
            plies_total += line.count(" ")  # one space per move, plus result

            if written % report_every == 0:
                rate = written / max(1e-9, time.time() - started)
                print(f"  wrote {written:,} games  ({rate:,.0f} games/s)",
                      file=sys.stderr, flush=True)
    finally:
        for fh in handles.values():
            fh.close()

    # A slice is only valid if it actually reached its target size.
    produced = {}
    for n in sizes:
        path = os.path.join(out_dir, f"{label_for(n)}.uci")
        if written >= n:
            produced[label_for(n)] = {"games": n, "path": path}
        else:
            print(f"  warning: only {written:,} games available, "
                  f"{label_for(n)} is short of its {n:,} target",
                  file=sys.stderr)
            produced[label_for(n)] = {"games": written, "path": path, "short": True}

    return {
        "games_written": written,
        "total_plies": plies_total,
        "mean_plies": round(plies_total / written, 2) if written else 0,
        "outcomes": outcome_counts,
        "slices": produced,
        "seconds": round(time.time() - started, 1),
    }


def label_for(n: int) -> str:
    """10000 -> 'games_10k', 100000 -> 'games_100k'."""
    return f"games_{n // 1000}k" if n % 1000 == 0 else f"games_{n}"


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--input", help="path to a .pgn or .pgn.zst archive")
    ap.add_argument("--synthetic", type=int, metavar="N",
                    help="generate N synthetic games instead of reading a PGN")
    ap.add_argument("--out-dir", default="data/processed",
                    help="directory for the .uci slices (default: data/processed)")
    ap.add_argument("--max-plies", type=int, default=30,
                    help="half-moves kept per game (default: 30, i.e. 15 full moves)")
    ap.add_argument("--min-plies", type=int, default=10,
                    help="discard games shorter than this (default: 10)")
    ap.add_argument("--sizes", default=",".join(str(n) for n in DEFAULT_SIZES),
                    help="comma-separated slice sizes (default: 10000,25000,50000,100000)")
    args = ap.parse_args()

    if not args.input and not args.synthetic:
        ap.error("supply either --input <archive> or --synthetic <N>")

    sizes = tuple(int(s) for s in args.sizes.split(",") if s.strip())

    if args.synthetic:
        print(f"Generating {args.synthetic:,} synthetic games "
              f"(max {args.max_plies} plies)...", file=sys.stderr)
        lines = generate_synthetic_games(args.synthetic, args.max_plies)
        source = f"synthetic:{args.synthetic}"
        skipped = 0
    else:
        print(f"Reading {args.input} (max {args.max_plies} plies per game)...",
              file=sys.stderr)
        fh = open_pgn(args.input)
        stats = {"skipped": 0}

        def _lines() -> Iterator[str]:
            for headers, movetext in iter_pgn_games(fh):
                code = RESULT_CODE.get(headers.get("Result", ""))
                if code is None:            # unfinished or unknown result
                    stats["skipped"] += 1
                    continue
                uci = movetext_to_uci(movetext, args.max_plies)
                if uci is None or len(uci) < args.min_plies:
                    stats["skipped"] += 1
                    continue
                yield f"{code} {' '.join(uci)}"

        lines = _lines()
        source = os.path.basename(args.input)
        skipped = stats

    manifest = write_slices(lines, args.out_dir, sizes)
    manifest["source"] = source
    manifest["max_plies"] = args.max_plies
    manifest["min_plies"] = args.min_plies
    manifest["skipped_games"] = skipped["skipped"] if isinstance(skipped, dict) else skipped

    manifest_path = os.path.join(args.out_dir, "manifest.json")
    with open(manifest_path, "w", encoding="utf-8") as fh:
        json.dump(manifest, fh, indent=2)

    print("\n--- dataset summary -------------------------------------", file=sys.stderr)
    print(f"  source           : {manifest['source']}", file=sys.stderr)
    print(f"  games written    : {manifest['games_written']:,}", file=sys.stderr)
    print(f"  games skipped    : {manifest['skipped_games']:,}", file=sys.stderr)
    print(f"  mean plies/game  : {manifest['mean_plies']}", file=sys.stderr)
    print(f"  outcomes W/D/B   : {manifest['outcomes']['W']:,} / "
          f"{manifest['outcomes']['D']:,} / {manifest['outcomes']['B']:,}", file=sys.stderr)
    print(f"  elapsed          : {manifest['seconds']}s", file=sys.stderr)
    print(f"  manifest         : {manifest_path}", file=sys.stderr)
    print("----------------------------------------------------------", file=sys.stderr)

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
