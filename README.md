# ChessTrie — Chess Opening Explorer & Position Statistics Engine

[![CI](https://github.com/shahzaibpanhwer-lgtm/DS-Project-250201066-CS6B/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/shahzaibpanhwer-lgtm/DS-Project-250201066-CS6B/actions/workflows/ci.yml)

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

## Quick start (no download needed)

A 2,000-game sample of the real dataset is committed in `data/sample/`, so a
fresh clone can build, test and run straight away:

```bash
make            # build everything into build/
```

```bash
make test       # 5 unit-test programs (340 checks) + cross-check + replay check
```

```bash
make demo       # interactive explorer on the sample
```

For the full 100,000-game dataset and the benchmark, see [section 4](#4-build--run).
Design decisions are explained in [`docs/DESIGN.md`](docs/DESIGN.md).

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

All three are implemented **from scratch in C++17**: no `std::vector`,
`std::map`, `std::unordered_map` or `std::set` in any index structure. Arrays,
nodes, child links, hashing, probing and resizing are hand-written
(`src/vector.h`, `src/array_index.cpp`, `src/trie_index.cpp`,
`src/hash_index.cpp`).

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
and a first-child / next-sibling list of the moves that lead out of it. All
nodes live in one array and link by 32-bit index. Inserting a game walks it
down from the root, incrementing counters along the path.

* Insert: **O(L · B)**: one node step per ply, scanning B siblings.
* Query: **O(L · B)**: independent of N in theory (see the results for what
  the memory hierarchy does to that).
* Top-K: **O(B log K)** over the node's B children, with their statistics
  already attached.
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

### Expected verdict (written before benchmarking)

The hash table should win on query latency and memory — the dataset scan above
already confirms it stores 6.1% fewer entries overall and 34% fewer in the
opening-book range. The trie should win on top-K continuation queries, where
a node's children are already co-located and need no board replay. The array
should lose decisively past N = 25k, where a single query must scan
731,330 position records.

### Measured verdict

Two of the four predictions held and two were refuted. See Section 5 below and
the technical report (`report/ChessTrie_Technical_Report.pdf`).

| Prediction | Outcome |
|---|---|
| Array loses decisively past 25k | **Confirmed**: it is 120× slower than either index already at 10k, and 905× slower than the hash table at 100k |
| Hash table wins on query latency | **Confirmed** from 25k up: 0.62 µs vs 2.01 µs for the trie at 100k |
| Hash table wins on memory | **Refuted**: 176 MB vs 96 MB for the trie, because of empty slots and the separate edge pool |
| Trie wins on top-K | **Refuted** beyond 10k: the trie's walk touches ~90 scattered nodes per query, so cache misses outweigh the hash table's board replay |

Transpositions change the answer to **one query in five** (20.9%) at 100k
games. That is the correctness argument for the position-keyed index.

---

## 3. Repository Layout

```
.
├── src/                      C++17 engine, all from scratch
│   ├── vector.h                hand-written growable array (used by everything)
│   ├── move.h                  16-bit move encoding
│   ├── board.h/.cpp            chess board + incremental Zobrist hashing
│   ├── game.h/.cpp             Game, Stats, top-K heap, dataset loader
│   ├── array_index.h/.cpp      Data Structure 1: array + linear scan
│   ├── trie_index.h/.cpp       Data Structure 2: move-sequence trie
│   ├── hash_index.h/.cpp       Data Structure 3: open-addressed Zobrist hash table
│   ├── workload.h              seeded benchmark query generator
│   ├── memory.h                peak-RAM reading (Linux, macOS, Windows)
│   ├── export.h/.cpp           save an answer as CSV or JSON
│   ├── web_server.h/.cpp       small HTTP server for the browser interface
│   └── main.cpp                explorer: ./build/chesstrie (terminal or --web)
├── web/                      browser interface: clickable board (HTML/CSS/JS)
├── tests/
│   ├── test_board.cpp          122 board checks
│   ├── test_index.cpp          57 checks on a hand-solvable dataset
│   ├── test_edge_cases.cpp     92 checks: bad input, empty indexes, limits
│   ├── test_export.cpp         31 checks: exact CSV / JSON output
│   ├── test_web.cpp            38 checks: web API answers and refusals
│   ├── crosscheck.cpp          array = trie, hash = brute force, on real data
│   └── replay_check.cpp        replays a whole dataset through the board
├── benchmarks/
│   ├── bench.cpp               benchmark harness (one structure per process)
│   ├── run_benchmarks.sh       runs every size x structure x repetition
│   ├── plot_results.py         summary tables + graphs
│   └── results/                CSV results, summary tables, verification logs
├── data_scripts/             Python helpers: dataset download/conversion and checks
├── report/
│   ├── ChessTrie_Technical_Report.pdf
│   ├── report.md               report source
│   ├── figures/                graphs used in the report
│   └── build_report.py         rebuilds the PDF
├── docs/
│   └── DESIGN.md               why each structure is built the way it is
├── data/
│   ├── sample/games_2k.uci     2,000 real games, committed (tests + demo)
│   ├── raw/, processed/        downloaded and generated data (git-ignored)
├── .github/workflows/ci.yml  build + all tests on Linux/macOS, sanitizers
├── Makefile
└── README.md
```

Raw archives and generated datasets are **excluded from version control** via
`.gitignore`, as required by the brief. Everything needed to regenerate them
is committed. The one exception is the small sample in `data/sample/`
(about 290 KB), kept so that the tests and the demo work on a fresh clone.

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

### 4.3 Build, test and run

```bash
make                # builds everything into build/
```

```bash
make test           # every test: see the table below
```

| Test program | Checks | What it covers |
|---|---:|---|
| `test_board` | 122 | board moves, castling, en passant, promotion, Zobrist key |
| `test_index` | 57 | all three structures on a 6-game dataset solvable by hand |
| `test_edge_cases` | 92 | bad moves and files, illegal moves, empty indexes, k = 0 |
| `test_export` | 31 | exact CSV and JSON output, file-name rules |
| `test_web` | 38 | web API answers and every refused request |
| `crosscheck` | 2,000 queries | array = trie, hash = brute force, on the 2k sample |
| `replay_check` | 58,290 positions | no Zobrist drift across the 2k sample |

The same tests run on every push in GitHub Actions (Ubuntu with g++ and
clang++, macOS with clang++, and once more under AddressSanitizer and
UndefinedBehaviorSanitizer). The CI also re-checks the sample with
python-chess. Results are under the repository's **Actions** tab.

```bash
./build/chesstrie   # interactive explorer (uses data/processed/games_100k.uci)
```

Type moves in UCI notation (`e2e4 e7e5 g1f3`). The program shows the board,
the game count and result split from all three structures with each one's
query time, and the most played next moves. Other commands: `start`,
`top N`, `sizes`, `help`, `quit`. For a single answer without the prompt:

```bash
./build/chesstrie --query "d2d4 g8f6 c2c4"
```

To keep an answer, save it as CSV (opens in a spreadsheet) or JSON. The file
extension picks the format:

```bash
./build/chesstrie --query "d2d4 g8f6 c2c4" --export answer.csv
```

```bash
./build/chesstrie --query "d2d4 g8f6 c2c4" --export answer.json
```

At the interactive prompt, `export answer.csv` saves the last answer.

No dataset yet? Every command works on the committed sample too: add
`--data data/sample/games_2k.uci`.

### 4.4 Web interface (clickable board)

```bash
./build/chesstrie --web
```

Then open **http://localhost:8080** in your browser.

![ChessTrie web interface](report/figures/web_interface.png)

 Click a piece, then one of
the highlighted squares, or click a move in either "Next moves" table. The
page shows, for the current position, the game count and result split from
each of the three structures with its C++ query time, and the most played
next moves by move order (trie) and by position (hash table). A green box
appears when the hash table finds transpositions. `Back`/`Forward` (or the
arrow keys) step through the moves, and `Flip` turns the board.

The C++ program does all the work: it loads the games, builds the three
structures and answers every click through a small built-in web server
(`src/web_server.cpp`). The page in `web/` only draws the board and the
tables. The server listens only on this computer (127.0.0.1). Use
`--port 8081` if port 8080 is busy, and Ctrl+C to stop it.

The server checks every request before answering. It accepts only GET.
Requests with headers over 8 KB or URLs over 1 KB are refused, as are move
lists with anything but UCI moves, more than 32 moves, or an impossible
move. Each refusal comes back as a 4xx status with a short reason. A
connection that sends nothing is dropped after 5 seconds, so it cannot block
the server.

### 4.5 On Windows

Install **MSYS2** from <https://www.msys2.org>, open the **MSYS2 UCRT64**
terminal, and install the tools once:

```bash
pacman -S mingw-w64-ucrt-x86_64-gcc make git
```

Every command in this README then works unchanged inside that terminal. Do
not run `make` from plain PowerShell or CMD: the Makefile uses `mkdir -p` and
`rm -rf`. For the dataset scripts, install Python for Windows and run
`pip install chess zstandard` once.

### 4.6 Reproduce the benchmark and report

```bash
sh benchmarks/run_benchmarks.sh      # about 5-9 minutes; writes benchmarks/results/
```

```bash
pip install matplotlib markdown
```

```bash
python3 benchmarks/plot_results.py   # summary tables + report/figures/*.png
```

```bash
python3 report/build_report.py       # rebuilds report/ChessTrie_Technical_Report.pdf
```

---

## 5. Benchmark Summary

Real Lichess games, 10,000 queries per run (prefixes of real games), **median
of 5 runs**, single-threaded, Intel Xeon 2.30 GHz cloud VM, GCC 13.3 `-O2`.
Full tables (p50/p99 latencies, hash probe counts, memory breakdown) are in
[`benchmarks/results/benchmark_summary.md`](benchmarks/results/benchmark_summary.md).

| N (games) | Structure | Build (ms) | Query (µs) | Top-5 (µs) | Mixed ops/s | Allocated (MB) | Peak RAM (MB) | Transpositions found |
|---:|---|---:|---:|---:|---:|---:|---:|---|
| 10,000 | array | 0.9 | 49.18 | 65.23 | 18,667 | 1.0 | 6.7 | no |
| 10,000 | trie | 9.9 | 0.40 | **0.42** | **2,500,784** | 6.0 | 14.4 | no |
| 10,000 | hash | 61.6 | **0.37** | 0.57 | 2,418,663 | 17.0 | 28.6 | 8,153 positions merged; 11.5% of queries |
| 25,000 | array | 2.0 | 136 | 173 | 6,767 | 2.1 | 9.7 | no |
| 25,000 | trie | 41.0 | 0.94 | 0.97 | 1,048,405 | 24.0 | 43.2 | no |
| 25,000 | hash | 204.6 | **0.63** | **0.90** | **1,959,859** | 44.0 | 62.0 | 24,853 merged; 15.0% of queries |
| 50,000 | array | 4.2 | 281 | 363 | 3,229 | 4.1 | 15.9 | no |
| 50,000 | trie | 99.1 | 1.35 | 1.33 | 819,295 | 48.0 | 82.8 | no |
| 50,000 | hash | 435.5 | **0.51** | **0.71** | **1,907,863** | 88.0 | 119.6 | 59,235 merged; 18.5% of queries |
| 100,000 | array | 9.3 | 561 | 749 | 1,535 | 8.2 | 28.3 | no |
| 100,000 | trie | 239.5 | 2.01 | 2.17 | 495,743 | 96.0 | 161.9 | no |
| 100,000 | hash | 1,149.5 | **0.62** | **1.03** | **1,231,901** | 176.0 | 234.7 | 134,743 merged; 20.9% of queries |

"% of queries" is the share of the 10,000 benchmark queries for which the hash
table found extra games that reached the same position by a different move
order.

**Correctness:** on every dataset size, `tests/crosscheck.cpp` confirms the
array and trie give identical answers (statistics and full top-K lists) on
all 10,000 queries, and the hash table matches a brute-force position scan.
The C++ board matches python-chess on all 2,928,624 positions.

![Statistics query latency](report/figures/query_latency.png)

---

## 6. Dataset Licence & Attribution

Game data is from the [Lichess Open Database](https://database.lichess.org/),
released under the **Creative Commons CC0** public-domain dedication.
SAN→UCI conversion uses [python-chess](https://python-chess.readthedocs.io/)
for offline parsing only; it is not used by the benchmarked C++ code paths.

Full tool and reference disclosure is given in Section 6 of the technical
report, per the project brief.
