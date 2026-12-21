---
title: "ChessTrie: Chess Opening Explorer & Position Statistics Engine"
subtitle: "Technical Report: Data Structures (209111), Semester Project, Fall 2026"
---

<div class="titleblock" markdown="1">

| | |
|---|---|
| **Student** | Shahzaib Panhwer |
| **Registration No.** | 250201066 |
| **Section** | CS6B |
| **Instructor** | Hashim Ayub |
| **Institute** | Institute of Space Technology, Department of Computing |
| **Repository** | https://github.com/shahzaibpanhwer-lgtm/DS-Project-250201066-CS6B |

</div>

## Abstract

ChessTrie answers the question every chess player asks an opening database:
*after these moves, how many games reached this point, how did they end, and
what is usually played next?* Three structures were implemented from scratch in
C++17 to answer it: a dynamic array scanned linearly (the baseline), a trie
keyed on move sequences, and an open-addressed hash table keyed on 64-bit
Zobrist position hashes. They were benchmarked on 10,000 to 100,000 real games
from the Lichess Open Database (up to 2.93 million positions).

The array's query time grows linearly with the corpus and reaches 561 µs per
query at 100k games. Both indexes answer in about a microsecond. The **hash
table is the fastest index for N ≥ 25k** (0.62 µs vs. 2.01 µs for the trie at
100k) and the only structure that handles transpositions, which change the
answer to **one query in five**. It pays with the **slowest build (4.8× the
trie) and the most memory (176 MB vs. 96 MB)**. The trie loses ground as it
grows because each query chases ~90 scattered nodes through memory: an effect
of the memory hierarchy that big-O analysis does not show.

---

## 1. Introduction and Problem Statement

Given a sequence of moves from the starting position, the engine must return:

1. **Frequency**: how many games in the corpus reached this point.
2. **Outcome distribution**: White win / draw / Black win percentages.
3. **Top-K continuations**: the most popular next moves, ranked, each with its
   own frequency and score.
4. **Transpositions**: the same position reached by different move orders must
   be counted together. `1. d4 Nf6 2. c4` and `1. c4 Nf6 2. d4` produce an
   identical board; an index keyed on move order reports two half-populated
   entries instead of one correct one.

Requirement 4 makes the choice of structure interesting. Indexing by **move
sequence** is natural and makes "what comes next" cheap, but it cannot see
transpositions. Indexing by **position** sees transpositions, but needs a way
to identify a position and loses the tree shape that links a position to its
continuations. This project builds both, plus a no-index baseline, and
measures the trade-off.

---

## 2. Dataset

### 2.1 Source

Real human games from the **Lichess Open Database**
(<https://database.lichess.org/>, CC0 public-domain licence), archive
`lichess_db_standard_rated_2013-01.pgn.zst` (about 17 MB compressed, about
121,000 rated standard games).

### 2.2 Preprocessing

`data_scripts/prepare_dataset.py` streams the archive, discards games with no
result or fewer than 10 moves (2,188 skipped), and keeps the **first 30
half-moves (plies)** of each game: the opening phase, which is what an
opening explorer serves. Moves are converted from PGN's Standard Algebraic
Notation (`Nf3`) to UCI from-square/to-square notation (`g1f3`) with the
`python-chess` library. That conversion needs full legal-move generation,
which is outside the scope of a data-structures project, and the brief permits
standard libraries for auxiliary I/O parsing. Each game becomes one line:

    W e2e4 e7e5 g1f3 b8c6 f1b5 ...

The first 10k, 25k, 50k and 100k games are written as four slices, so every
smaller slice is a prefix of the larger ones.

### 2.3 Characteristics (measured)

| Property | Value |
|---|---|
| Games used | 100,000 (slices of 10k, 25k, 50k, 100k) |
| Plies kept per game | up to 30 (mean 29.29) |
| Positions reached | **2,928,624** |
| Outcomes White / Draw / Black | 51,074 / 3,323 / 45,603 |

The brief requires 50,000+ records; the corpus provides 100,000 games and
2.93 million position records.

### 2.4 Verification

Two independent checks confirm the data and the C++ board agree with a
reference chess implementation:

* `data_scripts/verify_dataset.py` replays games through python-chess and
  confirms every move is legal, and measures the structural statistics in
  Section 5.5.
* `data_scripts/check_board.py` compares the **C++ board's** full position
  (FEN) with python-chess after **every one of the 2,928,624 plies**. All
  match. The C++ count of distinct positions (2,062,876 at 100k) equals
  python-chess's Polyglot-hash count exactly.

---

## 3. Design and Implementation

All index code is hand-written C++17. **No `std::vector`, `std::map`,
`std::unordered_map` or `std::set` is used in any index structure.** Arrays,
nodes, links, hashing, probing and resizing are all implemented in the
project. The standard library is used only for file I/O, strings, timing and,
in the test and benchmark harnesses (not the indexes), for sorting
measurements.

### 3.1 Shared building blocks

**`Vector<T>`** (`src/vector.h`) is a growable array that doubles its capacity
when full. Over *n* insertions the total copying is below 2*n*, so
`push_back` is **O(1) amortised**. The cost is memory: right after a doubling,
up to half the block is empty. Section 5.4 measures this.

**Move encoding** (`src/move.h`): each move is packed into 16 bits
(from-square 6 bits, to-square 6 bits, promotion 3 bits), not stored as a
4 to 5 character string.

**Board and Zobrist hashing** (`src/board.cpp`): a 64-square array plus side to
move, castling rights and en passant square. It *applies* moves (including
castling, en passant and promotion) but does not generate them; dataset moves
are pre-validated. Every (piece, square) pair has a fixed random 64-bit number;
a position's key is the XOR of the numbers of its pieces, plus numbers for
side to move, castling rights and en passant file. Because `x ^ k ^ k = x`, a
move updates the key in **O(1)**: XOR the piece out of its old square and into
its new one. The en passant file is hashed only when an enemy pawn could
capture (the Polyglot rule), so an unusable en passant square does not split
one position into two.

**Top-K selection** (`src/game.h`): a binary min-heap of size *K* holding the
best *K* candidates seen so far, with the weakest at the root. Each of *B*
candidates costs O(log *K*): **O(B log K)** in total, against O(B log B) for a
full sort. Ties break on the move code, so all structures return identical
orderings.

### 3.2 Data Structure 1: Dynamic array with linear scan (baseline)

`ArrayIndex` stores every game in a `Vector<Game>`. A query compares the
query moves with the first moves of **every** stored game; top-K also tallies
each matching game's next move in a small list. It indexes nothing and cannot
see transpositions. It is the honest control: correct, simple, and a measure
of what "no index" costs.

### 3.3 Data Structure 2: Move-sequence trie

`TrieIndex` has one node per distinct move prefix. The root is the empty
sequence; a node's children are the moves played next. Each node stores the
win/draw/loss counts of the games that passed through it.

Children use the **first-child / next-sibling** representation: each node
holds the index of its first child and of its next sibling. That costs two
links per node whatever the branching factor, instead of a mostly empty
20-slot array. All nodes live in one `Vector<TrieNode>` and link by **32-bit
index rather than pointer**. This halves the link size on a 64-bit machine,
and growing the vector (which moves its block) cannot invalidate a link. A
node is 24 bytes.

Insertion walks down from the root, adding a node for each new prefix and
incrementing counters on the way. A query is the same walk without inserting.
For top-K, the children of the final node already *are* the continuations with
their statistics, so it only ranks them.

### 3.4 Data Structure 3: Open-addressed hash table on Zobrist keys

`HashIndex` replays each game on a `Board` and records **every position**
under its Zobrist key in a hand-written hash table:

* **Open addressing with linear probing.** Entries live directly in one slot
  array. A key's home slot is `key & mask`; on a clash, the next slot is tried,
  wrapping at the end.
* **Power-of-two capacity**, so the modulo is a single AND. Zobrist keys are
  uniformly random, so their low bits spread evenly.
* **Load-factor limit 0.70.** At that point the table doubles and every entry
  is re-inserted. Beyond about 0.7, linear probing forms long runs of full
  slots (primary clustering) and probe counts climb steeply.
* **No deletions**, so no tombstones are needed.
* Each entry also keeps a linked list of **edges**, the moves played *from*
  this position, each with its own counts. Edges live in a separate pool
  vector and link by index.

A game counts **at most once per position** even if it returns to the same
position (a knight going out and back), so "games" means the same thing in all
three structures. A query replays its moves on a board to compute the key,
then makes one table lookup.

### 3.5 User interfaces

The same three structures can be explored two ways:

* **Terminal**: `./build/chesstrie` takes moves typed in UCI notation and
  prints the board, each structure's answer and query time, and the top-K
  continuations. An answer can be saved with `--export answer.csv` (one row
  per fact, for a spreadsheet) or `--export answer.json`, or with
  `export FILE` at the prompt (`src/export.cpp`).
* **Web page**: `./build/chesstrie --web` starts a small HTTP server written
  in C++ (`src/web_server.cpp`, BSD sockets / Winsock, bound to 127.0.0.1)
  and serves a clickable chess board (`web/`). Each click sends the move list
  to `/api/query`. The C++ side replays it on the `Board`, queries all three
  structures, and returns the position (as FEN), the statistics with timings,
  and the continuations as JSON. The page contains no chess logic: it only
  offers the moves the hash table reports as played from the current
  position, so every clickable move is one that occurred in a real game.

Both front ends check their input instead of trusting it. A move list longer
than 32 moves is refused rather than silently cut (that would answer for a
different position than the one asked about). The web server accepts only
well-formed GET requests within size limits (8 KB of headers, 1 KB of URL)
and only the characters a move list can contain. It answers bad input with a
4xx status and a reason, and drops a connection that sends nothing after
5 seconds so it cannot block the single-threaded server. The design notes in
`docs/DESIGN.md` list every limit.

### 3.6 Complexity summary

*N* = games, *L* = plies in the query, *B* = branching factor (distinct next
moves; about 2 on average, about 20 at the root), *K* = continuations wanted.

| Operation | Array | Trie | Hash table |
|---|---|---|---|
| Insert one game | O(L) amortised | O(L · B) | O(L) expected (plus O(L²) ≤ 900 duplicate check) |
| Statistics query | **O(N · L)** | O(L · B) | O(L) replay + O(1) expected lookup |
| Top-K query | O(N · L + N · B) | O(L · B + B log K) | O(L) + O(1) + O(B log K) |
| Space | O(N · L) | O(distinct prefixes) | O(distinct positions / load + edges) |
| Sees transpositions | No | No | **Yes** |

Only the array's query cost depends on *N*. The trie and hash table answer in
time independent of corpus size, *in theory*. Section 5 shows what the memory
hierarchy does to that claim.

---

## 4. Experimental Methodology

### 4.1 Environment

| | |
|---|---|
| CPU | Intel Xeon @ 2.30 GHz, 4 virtual CPUs (cloud virtual machine) |
| RAM | 15 GB |
| OS | Linux, kernel 6.18 |
| Compiler | GCC 13.3, `-std=c++17 -O2` |

All benchmarks are single-threaded and ran one at a time on an otherwise idle
machine.

### 4.2 Workload

10,000 queries per run, generated by a seeded generator (`src/workload.h`), so
every run and every structure gets identical questions. Each query is the
first *len* moves of a randomly chosen real game, with *len* uniform from 0
(starting position) to the game's length. Real prefixes mean most queries
have answers, as in real use. Shallow queries match thousands of games; deep
ones match one.

Each query set runs three times per structure: once untimed (warm-up), once as
a batch for the **mean**, and once timing each query individually for the
**median (p50) and 99th percentile (p99)**. A **mixed workload** of the same
10,000 operations, 70% statistics queries and 30% top-5 queries, gives
throughput in operations per second.

### 4.3 Metrics

| Metric | How it is measured |
|---|---|
| Build time | wall-clock time to insert every game (`std::chrono::steady_clock`) |
| Query latency | mean, p50, p99 per query, in microseconds |
| Throughput | operations per second over the mixed workload |
| Allocated memory | the structure's own accounting: capacity × element size of each array |
| Memory holding data | the same, counting only filled elements (the rest is spare doubling capacity) |
| Peak RAM | the process's peak resident set size (`getrusage`, or `GetProcessMemoryInfo` on Windows) |
| Hash behaviour | load factor, rehashes, mean probes per insert and per query, longest cluster |

**Each structure runs in its own process.** Peak RAM is a high-water mark, so
two structures in one process would blur together. Every configuration is
repeated **5 times** and the **median** is reported.

### 4.4 Correctness testing

| Test | What it checks | Result |
|---|---|---|
| `tests/test_board.cpp` | 122 checks: transpositions, castling rights, en passant, promotion, bad input | all pass |
| `tests/test_index.cpp` | 57 checks on a 6-game dataset solvable by hand, a top-K heap, `Vector`, forced rehashing | all pass |
| `data_scripts/check_board.py` | C++ board vs. python-chess FEN at all 2,928,624 plies | all match |
| `tests/test_edge_cases.cpp` | 92 checks: malformed moves and files, illegal moves (board left unchanged), empty indexes, k = 0, impossible query sequences, over-long move lists | all pass |
| `tests/test_export.cpp` | 31 checks: the exact CSV and JSON text for a hand-built answer, file-name rules | all pass |
| `tests/test_web.cpp` | 38 checks: web API answers, JSON escaping, every refused request (bad request line, method, size, characters, too many or impossible moves), only the four static files served | all pass |
| `tests/crosscheck.cpp` | the benchmark's 10,000 queries at every N: array = trie exactly (statistics and full top-K list); hash = brute-force position scan; hash ≥ trie | 0 failures at every N |

The cross-check confirms the structures agree on the actual benchmark queries,
not only on hand-picked cases.

A 2,000-game sample of the dataset is committed (`data/sample/`), so
`make test` runs all five unit-test programs plus the cross-check and the
replay check without any download. GitHub Actions runs the same suite on
every push: on Ubuntu (g++ and clang++) and macOS (clang++) with warnings
treated as errors, again under AddressSanitizer and
UndefinedBehaviorSanitizer, and it re-verifies the sample against
python-chess.

## 5. Results, Discussion and Conclusion

All figures are medians of 5 runs; the full tables, including p50 and p99
latencies, are in `benchmarks/results/benchmark_summary.md`, and every raw
run is in `benchmarks/results/benchmark_runs.csv`.

### 5.1 Main results

| N (games) | Structure | Build (ms) | Query mean (µs) | Query p99 (µs) | Top-5 mean (µs) | Mixed ops/s | Allocated (MB) | Peak RAM (MB) | Entries |
|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 10,000 | array | 0.9 | 49.18 | 96.72 | 65.23 | 18,667 | 1.0 | 6.7 | 10,000 |
| 10,000 | trie | 9.9 | 0.40 | 0.96 | **0.42** | **2,500,784** | 6.0 | 14.4 | 236,319 |
| 10,000 | hash | 61.6 | **0.37** | **0.78** | 0.57 | 2,418,663 | 17.0 | 28.6 | 228,166 |
| 25,000 | array | 2.0 | 136 | 344 | 173 | 6,767 | 2.1 | 9.7 | 25,000 |
| 25,000 | trie | 41.0 | 0.94 | 2.62 | 0.97 | 1,048,405 | 24.0 | 43.2 | 575,067 |
| 25,000 | hash | 204.6 | **0.63** | **1.06** | **0.90** | **1,959,859** | 44.0 | 62.0 | 550,214 |
| 50,000 | array | 4.2 | 281 | 504 | 363 | 3,229 | 4.1 | 15.9 | 50,000 |
| 50,000 | trie | 99.1 | 1.35 | 3.68 | 1.33 | 819,295 | 48.0 | 82.8 | 1,122,597 |
| 50,000 | hash | 435.5 | **0.51** | **1.00** | **0.71** | **1,907,863** | 88.0 | 119.6 | 1,063,362 |
| 100,000 | array | 9.3 | 561 | 933 | 749 | 1,535 | 8.2 | 28.3 | 100,000 |
| 100,000 | trie | 239.5 | 2.01 | 5.76 | 2.17 | 495,743 | 96.0 | 161.9 | 2,197,620 |
| 100,000 | hash | 1,149.5 | **0.62** | **1.29** | **1.03** | **1,231,901** | 176.0 | 234.7 | 2,062,877 |

### 5.2 Query latency: the indexes win by three orders of magnitude

![Statistics query latency](figures/query_latency.png)

The **array** behaves exactly as O(N · L) predicts: 10× more games costs
11.4× more time (49 µs → 561 µs). At 100k games one query reads all
100,000 games (8 MB), and the structure manages only **1,535 operations per
second**.

Both indexes answer in about a microsecond. At 100k games the hash table is
**905× faster** than the array and the trie **279× faster**. The array loses
decisively from the smallest size measured: even at 10k it is 120× slower
than either index.

![Trie vs hash statistics query](figures/query_latency_indexed.png)

The surprise is the trie. Theory says its query time does not depend on N,
yet it rises **5×** (0.40 → 2.01 µs) as N grows 10×, while the hash table
barely moves (0.37 → 0.62 µs). The cause is memory access, not the number of
operations:

* A trie query is a chain of **dependent** memory reads: each node's address
  is only known after reading the previous one. Measured on the benchmark
  workload, a query (mean 14.7 plies) touches **66 nodes at 10k and 92 at
  100k**. The extra nodes are siblings scanned in lists that grow as more
  distinct moves appear. Those nodes are scattered over a 6 MB array at 10k
  but a 96 MB array at 100k. Once the structure no longer fits in the
  processor's caches, most of those ~90 reads wait on main memory.
* A hash query first replays its ~15 moves on a 64-byte board. That is pure
  computation on data already in the fastest cache. It then reads **1.35
  slots** on average, adjacent ones because of linear probing. That is one or
  two trips to main memory, whatever N is.

So the structure with more arithmetic per query (the hash table) beats the one
with less (the trie), because it makes far fewer *cache-missing* memory
accesses. Big-O counts operations, but at this scale the hardware charges by
memory access.

### 5.3 Top-K continuations

![Top-5 latency](figures/topk_latency.png)

The original hypothesis was that the trie would win top-K queries, because a
node's children are its continuations with statistics already attached, and
no board replay is needed. That holds **only at 10k games** (0.42 µs vs
0.57 µs), while the trie is small enough to stay in cache. From 25k up, the
hash table wins (at 100k: 1.03 µs vs 2.17 µs) for the same reason as in 5.2:
the trie's walk down to the node costs more than the hash table's replay plus
lookup, and the final ranking (B log K over ~2 to 20 children) is cheap for
both.

Combined in the 70/30 mixed workload, the hash table sustains **1.23 million
operations per second at 100k**, 2.5× the trie and 800× the array.

![Throughput](figures/throughput.png)

### 5.4 Build time and memory: where the hash table pays

![Build time](figures/build_time.png)

The hash table is the **slowest to build**: 1.15 s at 100k against 0.24 s
for the trie, 4.8× slower. Each insertion replays the game on a board, checks
the up-to-30 earlier positions of the same game for repeats, and probes a
table that is rehashed 12 times as it doubles from 1,024 to 4,194,304 slots.
The array builds in 9 ms because it only copies.

![Memory](figures/memory.png)

The hash table also uses the **most memory**, despite storing **6.1% fewer
entries** than the trie:

| At 100k games | Array | Trie | Hash table |
|---|---:|---:|---:|
| Entries | 100,000 | 2,197,620 | 2,062,877 + 2,097,679 edges |
| Allocated | 8.2 MB | 96.0 MB | 176.0 MB |
| Holding data | 6.3 MB | 50.3 MB | 136.0 MB (incl. empty slots) |
| Peak process RAM | 28.3 MB | 161.9 MB | 234.7 MB |

Three effects explain it:

1. **Empty slots.** Open addressing needs spare slots to keep probes short.
   With a 0.70 limit and doubling, the load factor ends anywhere between 0.35
   and 0.70; here it ended at **0.49**, so half of the 96 MB slot array is
   empty.
2. **Two arrays instead of one.** The trie stores a node's statistics and its
   link to the next continuation in one 24-byte node. The hash table needs a
   24-byte slot *and* a 20-byte edge for almost every position.
3. **Doubling slack.** Every `Vector` doubles when full. The trie's node array
   happened to fill just past a power of two, so **48% of its allocation is
   unused**: 96 MB allocated for 50 MB of nodes.

Peak process RAM is higher still for every structure, for two reasons: it
includes the loaded games and the query list (15.9 MB at 100k, the "RSS before
build" column in the summary), and during each doubling the old and new blocks
exist at the same time.

The original expectation that the hash table would win on memory is therefore
**refuted**. Merging transpositions saves 134,743 entries, but open-addressing
overhead and the separate edge pool cost far more than that.

### 5.5 Transpositions: small in aggregate, large where it matters

![Entries](figures/entries.png)

| N (games) | Trie nodes | Hash entries | Entries merged | Queries whose answer changed |
|---:|---:|---:|---:|---:|
| 10,000 | 236,319 | 228,166 | 8,153 (3.4%) | 1,153 / 10,000 (11.5%) |
| 25,000 | 575,067 | 550,214 | 24,853 (4.3%) | 1,504 / 10,000 (15.0%) |
| 50,000 | 1,122,597 | 1,063,362 | 59,235 (5.3%) | 1,851 / 10,000 (18.5%) |
| 100,000 | 2,197,620 | 2,062,877 | 134,743 (6.1%) | 2,085 / 10,000 (20.9%) |

Two findings:

* **The effect grows with N.** More games means more distinct move orders
  converging on the same board: 3.4% of entries merge at 10k, 6.1% at 100k.
* **It matters more than the aggregate suggests.** Only 6.1% of entries
  merge, but **one query in five (20.9%)** at 100k gets a *different, more
  complete* answer from the hash table. Per ply, the merging peaks at
  **34% at ply 5**, the heart of opening theory. Most entries are deep, unique
  lines that never transpose, but the shallow positions players actually ask
  about are exactly where transpositions concentrate.

A move-order index is not just less efficient here, it is **wrong**: for one
query in five, it under-reports the games that reached the position. The
example in Section 1 (`1. d4 Nf6 2. c4`, 100k games) shows the trie reporting
1,421 games and the hash table 1,448. The 27 missing games came via
`1. c4 Nf6 2. d4` and similar orders.

### 5.6 Hash table behaviour

| N (games) | Slots | Load factor | Rehashes | Probes / insert | Probes / query | Longest cluster |
|---:|---:|---:|---:|---:|---:|---:|
| 10,000 | 524,288 | 0.44 | 9 | 2.41 | 1.29 | 26 |
| 25,000 | 1,048,576 | 0.52 | 10 | 2.31 | 1.39 | 66 |
| 50,000 | 2,097,152 | 0.51 | 11 | 2.27 | 1.37 | 56 |
| 100,000 | 4,194,304 | 0.49 | 12 | 2.24 | 1.35 | 47 |

Knuth's analysis of linear probing predicts ½(1 + 1/(1 − α)) probes for a
successful search, **1.48 at α = 0.49**. The measured 1.35 is slightly better,
because popular positions (which most queries ask about) were inserted early,
when the table was emptier, and sit closer to their home slot. Insert probes
(2.2 to 2.4) are higher because they include the unsuccessful searches that
add new keys, at load factors up to 0.70. The longest cluster stays under 70
slots across 4 million. The uniform randomness of Zobrist keys means the
simple `key & mask` home slot does not cause the clustering that weaker hash
functions would.

### 5.7 Verdict

| Criterion | Winner | Margin at 100k |
|---|---|---|
| Statistics query latency | **Hash table** | 3.2× faster than trie, 905× faster than array |
| Top-K query latency | **Hash table** (trie at 10k only) | 2.1× faster than trie |
| Throughput (mixed) | **Hash table** | 1.23 M ops/s vs 0.50 M (trie) |
| Correct transposition handling | **Hash table** (only one) | 20.9% of queries differ |
| Build time | **Array**; trie best of the indexes | trie 4.8× faster to build than hash |
| Memory | **Array**; trie best of the indexes | trie 96 MB vs hash 176 MB allocated |

**For an opening explorer, the Zobrist hash table is the right structure.** It
is the only one that gives correct answers when move orders transpose, and
the fastest to query at every size from 25k games up. It pays in memory
(1.8× the trie) and build time (4.8× the trie), both one-off or bounded costs
for a read-heavy tool. The trie is the better choice only when memory is
tight and the application can accept move-order semantics. The linear array
is unusable past a few thousand games, but it is the most compact and the
simplest to build, and it served as the reference that confirmed the other
two are correct.

Compared with the expectations written before benchmarking (README §2): the
array lost decisively, as expected. The hash table won on queries, as
expected. It **did not** win on memory, and the trie **did not** win on top-K
beyond 10k games. Both refuted predictions trace to the same cause: the cost
of memory access, which asymptotic analysis does not model.

### 5.8 Limitations and possible improvements

* **Trie memory and locality.** Re-laying the nodes after building so each
  node's children are contiguous, and ordering siblings by popularity, would
  shorten the sibling scans and improve cache behaviour. Shrinking the arrays
  to fit after building would recover the 46 MB of doubling slack.
* **Hash memory.** Storing edges inside the entry for the common 1 to 2 move
  case, or a load factor closer to 0.85 with Robin Hood hashing, would cut the
  empty-slot overhead.
* **Hash collisions.** Two different positions sharing a 64-bit key would be
  merged silently. With about 2 million positions the probability is about
  10⁻⁷ (birthday bound n²/2⁶⁵); the exact match between C++ and python-chess
  position counts shows no collision occurred in this dataset.
* **Measurement.** Results come from one virtual machine. Absolute times will
  differ on other hardware; the ratios and trends are the findings.
* **Scope.** Only the first 30 plies of each game are indexed, the opening
  phase this tool serves.

---

## 6. Tools, Libraries, References and AI Disclosure

### 6.1 Tools and libraries

| Tool | Used for | Used in benchmarked code? |
|---|---|---|
| C++17, GCC 13.3 (`-O2`) | all three structures, board, CLI, benchmark | yes (compiler) |
| C++ standard library | file I/O, strings, timing; sorting of measurements in the harness | I/O and timing only; no containers in any index |
| Python 3 + `python-chess` | PGN to UCI conversion; independent verification of data and board | no (offline only) |
| `zstandard` (Python) | decompressing the Lichess archive | no |
| `matplotlib` (Python) | drawing the graphs in this report | no |
| HTML, CSS, JavaScript | drawing the web interface's board and tables (no chess or statistics logic) | no |
| GNU Make, Git, GitHub | building, version control | no |

### 6.2 AI assistance

The C++ implementation, the web interface, the tests, the benchmark harness,
the plotting script and the drafting of this report were done with **Claude Code**, an AI coding
assistant made by Anthropic, working in this repository at the student's
direction. The student set the project goals, the choice of the three
structures and the scope of each step. The assistant's commits are marked in
the Git history with a `Co-Authored-By: Claude` line.

Every number in this report comes from running the code in the repository
(Section 4, Appendix A). None of it was written from memory or estimated.

### 6.3 References

1. Lichess Open Database, <https://database.lichess.org/> (CC0).
2. A. L. Zobrist, *A New Hashing Method with Application for Game Playing*,
   Technical Report 88, University of Wisconsin, 1970.
3. Polyglot opening book format (Zobrist key and en passant conventions),
   as documented in the python-chess project, <https://python-chess.readthedocs.io/>.
4. T. H. Cormen, C. E. Leiserson, R. L. Rivest, C. Stein, *Introduction to
   Algorithms*, 3rd ed., MIT Press, 2009. Ch. 11 (hash tables, open
   addressing), Ch. 17 (amortised analysis of dynamic tables), Ch. 6 (heaps).
5. D. E. Knuth, *The Art of Computer Programming*, Vol. 3, *Sorting and
   Searching*, 2nd ed., Addison-Wesley, 1998. §6.3 (tries), §6.4 (linear
   probing analysis).
6. E. Fredkin, "Trie Memory", *Communications of the ACM* 3(9), 1960.

---

## Appendix A: Reproducing the results

```bash
pip install chess zstandard matplotlib
mkdir -p data/raw
curl -o data/raw/lichess_db_standard_rated_2013-01.pgn.zst \
     https://database.lichess.org/standard/lichess_db_standard_rated_2013-01.pgn.zst
python3 data_scripts/prepare_dataset.py \
     --input data/raw/lichess_db_standard_rated_2013-01.pgn.zst --out-dir data/processed
make                                   # builds everything into build/
make test                              # all tests (needs only the committed sample)
sh benchmarks/run_benchmarks.sh        # about 5 to 9 minutes
python3 benchmarks/plot_results.py     # tables + figures
./build/chesstrie                      # interactive explorer (terminal)
./build/chesstrie --web                # clickable board at http://localhost:8080
```
