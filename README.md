# ChessTrie — Chess Opening Explorer & Position Statistics Engine

**Data Structures (209111) — Semester Project, Fall 2026**
Institute of Space Technology, Department of Computing

| | |
|---|---|
| **Student** | Shahzaib Panhwer |
| **Registration No.** | 250201066 |
| **Section** | CS6B |
| **Instructor** | Hashim Ayub |
| **Repository** | https://github.com/shahzaibpanhwer-lgtm/DS-Project-250201066-CS6B |

---

## 1. Problem Statement

Chess players study openings by asking a database a simple question:

> *"I have played **1. e4 e5 2. Nf3**. How many games reached here, how did
> they end, and what do strong players play next?"*

Answering that at scale is a non-trivial indexing problem. Given a **sequence
of moves**, the engine must return:

1. **Frequency** — how many games in the corpus reached this position.
2. **Outcome distribution** — win / draw / loss percentages from White's view.
3. **Top-K continuations** — the most popular next moves, ranked, each with
   its own frequency and score.
4. **Transpositions** — positions reached by *different move orders* are the
   same position and must be counted together. `1. d4 Nf6 2. c4` and
   `1. c4 Nf6 2. d4` are identical; a naive move-sequence index cannot see
   this, and reports two half-populated entries instead of one correct one.

The fourth requirement is what makes the data-structure choice interesting:
indexing by **move sequence** is natural but blind to transpositions, while
indexing by **position identity** sees them but loses the sequential structure
that makes top-K continuation queries cheap.

### Dataset

Real human games from the **[Lichess Open Database](https://database.lichess.org/)**
(CC0-licensed, no registration required).

| Property | Value |
|---|---|
| Source archive | `lichess_db_standard_rated_2013-01.pgn.zst` (~17 MB compressed) |
| Games available | ~121,000 rated standard games |
| Games used | **100,000** (benchmarked at N = 10k, 25k, 50k, 100k) |
| Plies retained | First 30 half-moves (15 full moves) — the opening phase |
| Mean plies per game | 29.29 |
| Position records indexed | **2,928,624** |
| Outcome split (W/D/B) | 51,074 / 3,323 / 45,603 |
| Record schema | `result ∈ {W,D,B}` + ordered list of UCI moves |

The brief requires 50,000+ records. This project ingests 100,000 games, which
expand to **2.93 million individual position records** — comfortably past the
threshold, and large enough for asymptotic behaviour to show.

#### Measured dataset characteristics

Produced by `data_scripts/verify_dataset.py`, which replays every move through
an independent chess engine and scans the whole corpus. Full output is
committed at `benchmarks/results/dataset_verification.txt`.

| N (games) | Position records | Distinct move prefixes (trie nodes) | Distinct positions (hash entries) | Transposition saving | Peak saving (ply 5) |
|---:|---:|---:|---:|---:|---:|
| 10,000 | 292,520 | 236,318 | 228,165 | 3.5% | 22.8% |
| 25,000 | 731,330 | 575,066 | 550,213 | 4.3% | 27.2% |
| 50,000 | 1,463,841 | 1,122,596 | 1,063,361 | 5.3% | 31.1% |
| 100,000 | 2,928,624 | 2,197,619 | 2,062,876 | **6.1%** | **34.0%** |

Two findings already shape the expected verdict:

1. **The transposition advantage grows with N.** It rises monotonically from
   3.5% to 6.1% as the corpus quadruples. More games means more distinct move
   orders converging on the same board, so the position-keyed structure pulls
   further ahead rather than holding a constant lead. This is an asymptotic
   effect, not a fixed offset.

2. **It is strongly depth-dependent.** The global figure is diluted by deep,
   unique lines that never transpose. Measured per ply at N = 100k:

   | Ply | 1 | 5 | 9 | 13 | 17 | 21 |
   |---|---:|---:|---:|---:|---:|---:|
   | Saving | 0.0% | **34.0%** | 24.1% | 8.9% | 2.1% | 0.5% |

   At ply 5 — squarely inside the opening-book range this engine serves — a
   position index holds **a third fewer entries** than a move-sequence trie
   for identical information. That is precisely where real queries land, so
   the headline 6.1% understates the benefit for the actual workload.

---

## 2. Data Structures Compared

All three are implemented **from scratch in C++17** — no `std::map`,
`std::unordered_map`, or `std::set` in the core index logic. Nodes, child
pointers, hashing, probing, and resizing are hand-written.

### 2.1 Baseline — Dynamic Array with Linear Prefix Scan

A hand-rolled growable array (`Vector<Game>`, geometric ×2 resize) storing
every game as a flat move list. A query compares the query prefix against
every stored game, one by one.

* Insert: **O(L)** amortised — just append.
* Query: **O(N · L)** — every game is touched on every query.
* Transpositions: **not detected** (compares move text).
* Role: the honest control. It is correct, trivially simple, and shows what
  "no index" actually costs at scale.

### 2.2 Intermediate — Move-Sequence Trie

One node per distinct move prefix. Each node carries win/draw/loss counters
and a child list keyed by the move that leads out of it. Inserting a game
walks it down from the root, incrementing counters along the path.

* Insert: **O(L)** — one node step per ply.
* Query: **O(L)** — independent of N. This is the headline result.
* Top-K: **O(B + B log K)** over the node's B children, already co-located.
* Transpositions: **not detected** — the trie is keyed on move *order*.
* Cost: node count grows with distinct prefixes, which is the memory price.

### 2.3 Optimised — Open-Addressed Hash Table on Zobrist Keys

Each position gets a 64-bit **Zobrist hash**, updated incrementally as moves
are applied (XOR out the piece leaving a square, XOR in the piece arriving).
Positions are stored in a hand-written open-addressed table using linear
probing over a power-of-two capacity, with tombstone-free insertion and
geometric rehash at a 0.70 load factor.

* Insert: **O(1)** expected per position.
* Query: **O(L)** to replay the prefix, then **O(1)** to look up.
* Transpositions: **detected** — different move orders hash to one slot,
  which both corrects the statistics and shrinks the index.
* Cost: a probe sequence is a cache-unfriendly random walk; collision
  behaviour is measured, not assumed.

### Expected verdict (to be confirmed empirically)

The hash table should win on query latency and memory — the dataset scan above
already confirms it stores 6.1% fewer entries overall and 34% fewer in the
opening-book range. The trie should win on top-K continuation queries, where
a node's children are already co-located and need no board replay. The array
should lose decisively past N = 25k, where a single query must scan
731,330 position records.

The crossover point, the measured query latencies, and the peak RAM figures
are reported in the technical report once the benchmark harness has run.

---

## 3. Repository Layout

```
.
├── src/                    C++17 engine — all three data structures, from scratch
├── data_scripts/           Dataset download, PGN→UCI conversion, verification
│   ├── prepare_dataset.py    SAN→UCI conversion + N-size slicing
│   └── verify_dataset.py     Independent legality replay + structural stats
├── benchmarks/             Benchmark harness and plotting
│   └── results/              Generated CSV logs and PNG plots (git-ignored)
├── report/                 Technical report (PDF) and its sources
├── data/
│   ├── raw/                  Downloaded Lichess archives (git-ignored)
│   └── processed/            Converted .uci slices (git-ignored)
└── README.md
```

Raw archives and generated datasets are **excluded from version control** via
`.gitignore`, as required by the brief. Everything needed to regenerate them
is committed.

---

## 4. Build & Run

### 4.1 Prerequisites

```bash
# C++ toolchain (GCC 9+ or Clang 10+)
g++ --version

# Python 3.9+ for the dataset scripts only
pip install chess zstandard
```

### 4.2 Prepare the dataset

```bash
# 1. Download the Lichess archive (~17 MB)
mkdir -p data/raw && cd data/raw
curl -O https://database.lichess.org/standard/lichess_db_standard_rated_2013-01.pgn.zst
cd ../..

# 2. Convert SAN → UCI and slice into N = 10k / 25k / 50k / 100k
python3 data_scripts/prepare_dataset.py \
    --input data/raw/lichess_db_standard_rated_2013-01.pgn.zst \
    --out-dir data/processed

# 3. Verify every move is legal and print structural statistics
python3 data_scripts/verify_dataset.py data/processed/games_100k.uci
```

No network access? Generate an equivalent synthetic corpus instead:

```bash
python3 data_scripts/prepare_dataset.py --synthetic 100000 --out-dir data/processed
```

### 4.3 Build and run the engine

```bash
make                # builds ./build/chesstrie
./build/chesstrie   # interactive CLI
```

*(The C++ engine and its Makefile land in the next milestone — see the
commit history.)*

---

## 5. Benchmark Summary

Populated from `benchmarks/results/*.csv` once the harness has run across all
four input sizes. Metrics: build time, mean query latency (ms), peak RSS (MB),
and operations per second over a 10,000-operation mixed workload.

| N (games) | Structure | Build (ms) | Query (µs) | Peak RAM (MB) | Transpositions found |
|---|---|---|---|---|---|
| | | *pending* | | | |

---

## 6. Dataset Licence & Attribution

Game data is from the [Lichess Open Database](https://database.lichess.org/),
released under the **Creative Commons CC0** public-domain dedication.
SAN→UCI conversion uses [python-chess](https://python-chess.readthedocs.io/)
for offline parsing only; it is not used by the benchmarked C++ code paths.

Full tool and reference disclosure is given in Section 6 of the technical
report, per the project brief.
