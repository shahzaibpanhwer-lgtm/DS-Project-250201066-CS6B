# ChessTrie — Design Notes

This document explains **why** the code is shaped the way it is: what each
data structure is for, what was chosen over what, what each operation costs,
and how each claim is checked. The README says how to build and run it; the
technical report (`report/`) has the full benchmark results. Numbers quoted
here come from those results (100,000 real Lichess games, median of 5 runs).

---

## 1. The question the system answers

> *Given a sequence of moves from the starting position: how many games
> reached this point, how did they end, and what was played next?*

Four requirements follow from it:

| # | Requirement | Consequence for the design |
|---|---|---|
| R1 | Frequency of a position | Every structure stores a game count per entry |
| R2 | Win / draw / loss split | The count is three counters (`Stats`), not one |
| R3 | Top-K next moves, ranked | Each entry must reach its continuations cheaply |
| R4 | Transpositions counted together | Something must be keyed on the **position**, not the move order |

R3 and R4 pull in opposite directions. A move-order index keeps the
continuations right next to each entry (good for R3) but cannot see that
`1.d4 Nf6 2.c4` and `1.c4 Nf6 2.d4` are the same position (bad for R4). A
position index merges them (good for R4) but loses the tree shape. That
tension is why the project compares three structures rather than building one.

---

## 2. How data flows

```
 Lichess PGN (.pgn.zst)
        │  data_scripts/prepare_dataset.py   (python-chess: SAN → UCI, once, offline)
        ▼
 games_*.uci   "W e2e4 e7e5 g1f3 ..."   one game per line, first 30 plies
        │  load_games()  (src/game.cpp)
        ▼
 Vector<Game>  ── insert ──►  ArrayIndex   (move order, no index)
                ── insert ──►  TrieIndex    (move order, tree)
                ── insert ──►  HashIndex    (position, Zobrist key)
                                   │
            query(moves, len) ◄────┘  top_k(moves, len, k, out)
                    │
        ┌───────────┼──────────────────┐
        ▼           ▼                  ▼
   CLI prompt   --export CSV/JSON   web server (JSON API → browser board)
```

Converting SAN to UCI needs full legal-move generation, which is a chess
engine, not a data structure. So it is done **once, offline**, in Python,
and the C++ side only *applies* moves that are already known to be legal. This
keeps the measured operations about the data structures.

---

## 3. Shared building blocks

| Block | File | Why it exists |
|---|---|---|
| `Vector<T>` | `src/vector.h` | The brief forbids STL containers in the indexes. Doubling growth gives O(1) amortised `push_back` (total copying < 2n). Copying is disabled so a 100 MB index is never duplicated by accident. |
| `Move` (16 bits) | `src/move.h` | from (6) + to (6) + promotion (3) bits. Millions of moves are stored; 2 bytes instead of a 5-byte string. `0` (a1→a1) is never a real move, so it means "none". |
| `Stats` (12 bytes) | `src/game.h` | Three `uint32_t` counters. The score (win = 1, draw = ½) is derived, not stored. |
| `TopK` | `src/game.h` | A size-K **min-heap**: the weakest of the best K sits at the root, so each candidate costs O(log K). With K = 5 and B up to ~20 this beats sorting all B. Ties break on the move code, so all three structures return the **same order**, which lets the tests compare them exactly. |
| `Board` + Zobrist | `src/board.{h,cpp}` | A 64-byte mailbox board that applies moves (castling, en passant, promotion) and keeps a 64-bit Zobrist key up to date with a few XORs per move. |

### Zobrist hashing in one paragraph

Every (piece, square) pair gets a fixed random 64-bit number, as do the side
to move, each castling-rights combination, and each en passant file. A
position's key is the XOR of the numbers that describe it. Because
`x ^ k ^ k = x`, a move updates the key in O(1): XOR the piece out of its old
square and into its new one. Two move orders that reach the same position
XOR the same set of numbers and so get the **same key**, which is exactly
what R4 needs. The en passant file is only hashed when a capture is actually
possible (the Polyglot rule), so an unusable en passant square does not split
one position into two.

---

## 4. The three structures

### 4.1 `ArrayIndex` — the baseline (no index)

**Layout.** `Vector<Game>`; a `Game` is 66 bytes (result, length, 32 moves).

**Query.** Compare the query's moves with the start of *every* game.

**Why it is here.** It is the control group: obviously correct, trivially
simple, and it shows what "no index" costs. At 100k games it needs 561 µs per
query, which is **905× slower** than the hash table.

**Not chosen as the answer because** its query cost is O(N · L): it grows with
the dataset, and the other two do not.

### 4.2 `TrieIndex` — move-sequence tree

**Layout.** One `TrieNode` (24 bytes) per distinct move prefix, all in one
`Vector<TrieNode>`:

```
struct TrieNode { Stats stats; uint32_t first_child; uint32_t next_sibling; Move move; };
```

**Decisions and the alternatives they beat:**

| Decision | Alternative rejected | Reason |
|---|---|---|
| first-child / next-sibling links | a fixed array of ~20 child slots per node | Only the root has ~20 children; the average position has 1.85 (100k games), so a slot array would be mostly empty. Two links per node fit any branching factor. |
| 32-bit **indices** into one vector | 64-bit pointers to separately allocated nodes | Half the link size; growing the vector (which moves its memory block) cannot break a link; one allocation instead of millions. |
| counts stored on every node | counts only on leaves, summed at query time | A query then reads one node instead of a whole subtree. |

**Strength.** The children of the node you land on *are* the continuations,
with their statistics already attached, so top-K is just "rank this node's
children".

**Weakness.** Keyed on move order, so it cannot see transpositions (R4).
Walking ~30 levels touches nodes scattered through a 96 MB array, so
cache misses grow with N even though the step count does not.

### 4.3 `HashIndex` — open-addressed hash table on positions

**Layout.** A power-of-two array of `HashEntry` slots (24 bytes: key, stats,
first edge) plus a separate pool of `HashEdge` records (20 bytes: stats, next,
move) for the moves played from each position.

**Decisions and the alternatives they beat:**

| Decision | Alternative rejected | Reason |
|---|---|---|
| key = 64-bit Zobrist hash of the position | key = the move string | The whole point is R4: different orders → same key → same slot. |
| open addressing, linear probing | separate chaining (a linked list per bucket) | No per-entry allocation, and probes read neighbouring memory. Zobrist keys are uniformly random, so linear probing's weakness (clustering on poor hashes) mostly does not apply. |
| power-of-two capacity | prime capacity | `key & mask` instead of a division. Safe because the low bits of a Zobrist key are as random as the high bits. |
| rehash at load factor **0.70** | 0.5 or 0.9 | Below 0.7 linear probing stays short; above it, primary clustering makes probe runs climb steeply. 0.70 is the usual compromise, and the benchmark records probe counts and the longest run to check it. |
| no deletion support | tombstones | The index is built once and only read, so tombstones would be pure cost. |
| edges in a separate pool | a fixed array of moves inside each entry | Most positions have 1–2 continuations, a few have 20+. A pool fits both. |
| each game counted **once per position** | count every visit | A game that sends a knight out and back reaches the start position twice; counting it twice would make "games" mean something different here than in the other two structures. |

**Strength.** Merges transpositions. At 100k games the hash table finds extra
games for **20.9% of queries**, so one answer in five is more complete than
what a move-order index gives. It also has the fastest statistics query
(0.62 µs at 100k): one replay of the moves plus about one probe.

**Weakness.** It uses the most memory: 176 MB vs 96 MB for the trie, because
30–65% of slots are empty by design and the edges live in a second array.
Building it is the slowest step (it replays every game on a board).

**Collision risk.** Two different positions sharing a 64-bit key would be
merged without anyone noticing. With 2.06 million distinct positions, the birthday bound
gives a probability of roughly 10⁻⁷. The C++ position count matching
python-chess's independent count shows that no collision happened in this
dataset.

---

## 5. Cost summary

*N* = games, *L* = plies in the query (≤ 32), *B* = distinct next moves
(1.85 on average at 100k games, ~20 at the root), *K* = continuations wanted.

| Operation | Array | Trie | Hash table |
|---|---|---|---|
| Insert one game | O(L) amortised | O(L · B) | O(L) expected |
| Statistics query | **O(N · L)** | O(L · B) | O(L) replay + O(1) expected probe |
| Top-K query | O(N · L) | O(L · B + B log K) | O(L) + O(1) + O(B log K) |
| Space | O(N · L) | O(distinct prefixes) | O(distinct positions / 0.7 + edges) |
| Sees transpositions | no | no | **yes** |

Measured at N = 100,000:

| | Array | Trie | Hash |
|---|---:|---:|---:|
| Statistics query | 561 µs | 2.01 µs | **0.62 µs** |
| Top-5 query | 749 µs | 2.17 µs | **1.03 µs** |
| Build | **9 ms** | 240 ms | 1,150 ms |
| Allocated memory | **8 MB** | 96 MB | 176 MB |

**Verdict.** If correct answers under transpositions matter, which they do for
an opening explorer, the hash table is the right index. It is also the
fastest at query time, and it pays for that in memory and build time. The
trie is the better choice when memory is tight and move order is what you
actually want to ask about. The array is only useful as a reference answer
for the tests.

---

## 6. Interfaces and their limits

All three front ends call the same `query` / `top_k` functions; none of them
contains chess or statistics logic of its own.

| Interface | Entry point | Input limits |
|---|---|---|
| Interactive prompt | `chesstrie` | UCI moves only; at most 32 moves (the dataset stores 30 plies), otherwise a clear message instead of a silent cut |
| One-shot query | `chesstrie --query "..."` | same; exit code 2 for bad input, 1 for an impossible move |
| Export | `--export F.csv` / `F.json`, or `export F` at the prompt | the extension picks the format; anything else is refused |
| Web API | `chesstrie --web` → `GET /api/query?moves=e2e4,e7e5` | only GET; request line must be `METHOD TARGET HTTP/1.x`; headers ≤ 8 KB (431); URL ≤ 1 KB (414); moves use only `a–h 1–8 n r q` and commas; ≤ 32 moves; bad input → 400 with `{"ok":false,"error":...}`; a client that sends nothing is dropped after 5 s (408); only four fixed static files are served; bound to 127.0.0.1 only |

The web server handles one request at a time. That is enough for one person
clicking on a board, and it keeps the code short. The 5-second receive timeout
is what stops a single silent connection from blocking it.

---

## 7. How each claim is checked

| Claim | Checked by | Runs in |
|---|---|---|
| The board applies moves correctly and the incremental key never drifts | `tests/test_board.cpp` (122 checks) | `make test`, CI |
| Each structure gives the hand-worked answer on a 6-game dataset, including a transposition and a forced rehash | `tests/test_index.cpp` (57 checks) | `make test`, CI |
| Bad input is refused, not crashed on or misread (parser, loader, board, empty indexes, k = 0, impossible sequences) | `tests/test_edge_cases.cpp` (92 checks) | `make test`, CI |
| CSV and JSON output is exactly as specified | `tests/test_export.cpp` (31 checks) | `make test`, CI |
| The web server refuses every malformed request and serves only its four files | `tests/test_web.cpp` (38 checks) | `make test`, CI |
| array = trie exactly, hash = brute-force position scan, on real queries | `tests/crosscheck.cpp` | sample in `make test`/CI; 10k–100k in the benchmark |
| The incremental key matches a from-scratch key at every ply of a real file | `tests/replay_check.cpp` | sample in `make test`/CI |
| The C++ board agrees with python-chess at every position | `data_scripts/check_board.py` | CI (sample); all 2.9 M positions for the report |
| No memory errors or undefined behaviour | the whole test suite under ASan + UBSan | CI |

The array, trie and hash table are three independent implementations of the
same question. Making them agree on thousands of real queries, and checking
the hash table against brute force, is the strongest correctness argument in
the project, stronger than any single hand-written test.

---

## 8. Known limitations and next steps

* **Trie locality.** Re-laying the nodes after building so each node's
  children are contiguous (and sorted by popularity) would cut cache misses
  and sibling scans.
* **Hash memory.** Storing the first one or two edges inside the entry, or
  Robin Hood hashing at a higher load factor, would cut the empty-slot and
  edge-pool overhead.
* **Opening phase only.** Games are cut at 30 plies, the part an opening
  explorer serves. Deeper positions would need a larger `MAX_PLIES` and more
  memory.
* **Single-threaded server.** It is fine for local use. It is not meant to be
  exposed to a network, which is why it binds to 127.0.0.1.
