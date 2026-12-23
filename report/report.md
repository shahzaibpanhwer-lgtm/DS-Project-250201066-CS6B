---
title: "ChessTrie — Chess Opening Explorer & Position Statistics Engine"
subtitle: "Data Structures (209111) · Semester Project · Fall 2026"
---

<div class="titleblock" markdown="1">

| | |
|---|---|
| **Student** | Shahzaib Panhwer |
| **Reg. No.** | 250201066 |
| **Section** | CS6B |
| **Instructor** | Hashim Ayub |
| **Institute** | Institute of Space Technology, Dept. of Computing |
| **Repository** | github.com/shahzaibpanhwer-lgtm/DS-Project-250201066-CS6B |

</div>

## Section 1 — Introduction

ChessTrie answers: *after these moves, how many games reached this position, how did they end, and what is usually played next?* Three data structures, all implemented from scratch in C++17, compete to answer it:

1. **Array Index** — stores every game, scans linearly (baseline).
2. **Trie Index** — tree keyed on move sequences; first-child / next-sibling links with 32-bit indexes.
3. **Hash Table** — open-addressed table keyed on 64-bit Zobrist position hashes; linear probing, 0.70 load-factor limit.

Only the hash table handles **transpositions** (same position reached via different move orders), which affect **one query in five** at 100k games.

## Section 2 — Dataset

**Source:** 100,000 real rated games from the Lichess Open Database (CC0, January 2013 archive). First 30 half-moves kept per game → **2,928,624 position records**. Four slices (10k, 25k, 50k, 100k) allow scaling analysis. Preprocessing converts PGN → UCI notation using `python-chess`.

| Property | Value |
|---|---|
| Games | 100,000 (slices: 10k / 25k / 50k / 100k) |
| Positions | 2,928,624 |
| Outcomes (W / D / B) | 51,074 / 3,323 / 45,603 |

## Section 3 — Design & Implementation

**Shared components:** Custom `Vector<T>` (O(1) amortised push), 16-bit move encoding, incremental Zobrist hashing (O(1) per move via XOR), top-K min-heap (O(B log K)). No `std::vector`, `std::map`, or `std::unordered_map` used in any index.

| Operation | Array | Trie | Hash Table |
|---|---|---|---|
| Insert one game | O(L) | O(L·B) | O(L) expected |
| Statistics query | **O(N·L)** | O(L·B) | O(1) expected |
| Top-K query | O(N·L) | O(B log K) | O(1) + O(B log K) |
| Sees transpositions | No | No | **Yes** |

**Testing:** 122 board tests + 57 index tests = 179 all pass. Cross-check of 10,000 benchmark queries confirms all three structures agree. C++ board verified against python-chess at all 2.93M plies.

## Section 4 — Results

Benchmarked on 10k queries per run, median of 5 runs. Environment: Intel Xeon 2.3 GHz, 15 GB RAM, GCC 13.3 -O2.

| N | Structure | Build (ms) | Query (µs) | Top-5 (µs) | Ops/s | Memory (MB) | Entries |
|---:|---|---:|---:|---:|---:|---:|---:|
| 10k | Array | 0.9 | 49.2 | 65.2 | 18,667 | 1.0 | 10,000 |
| 10k | Trie | 9.9 | 0.40 | 0.42 | 2,500,784 | 6.0 | 236,319 |
| 10k | Hash | 61.6 | 0.37 | 0.57 | 2,418,663 | 17.0 | 228,166 |
| 100k | Array | 9.3 | 561 | 749 | 1,535 | 8.2 | 100,000 |
| 100k | Trie | 240 | 2.01 | 2.17 | 495,743 | 96 | 2,197,620 |
| 100k | Hash | 1,150 | **0.62** | **1.03** | **1,231,901** | 176 | 2,062,877 |

### 4.1 — Query Latency

![Query latency line graph](figures/query_latency.png)
![Query latency histogram](figures/hist_query_latency.png)

The array scales linearly as expected (49 → 561 µs). Both indexes answer in ~1 µs. At 100k the hash table is **905× faster** than the array. The trie slows 5× despite O(1) theory — each query chases ~90 scattered nodes through 96 MB of memory, causing cache misses. The hash table replays moves on a 64-byte board (stays in L1 cache) then reads 1.35 slots.

### 4.2 — Build Time & Memory

![Build time line graph](figures/build_time.png)
![Build time histogram](figures/hist_build_time.png)

![Memory line graph](figures/memory.png)
![Memory histogram](figures/hist_memory.png)

The hash table is **slowest to build** (1.15s vs 0.24s trie) and uses **most memory** (176 MB vs 96 MB). Open addressing at 0.49 load wastes half the slot array; the trie also wastes 46 MB from vector doubling.

### 4.3 — Throughput & Top-K

![Throughput line graph](figures/throughput.png)
![Throughput histogram](figures/hist_throughput.png)

![Top-K latency line graph](figures/topk_latency.png)
![Top-K histogram](figures/hist_topk.png)

Mixed throughput at 100k: hash table **1.23M ops/s** (2.5× trie, 800× array). The trie wins top-K only at 10k when it fits in cache; from 25k up the hash table wins.

### 4.4 — Transpositions

![Entries line graph](figures/entries.png)
![Entries histogram](figures/hist_entries.png)

At 100k: 134,743 entries merge (6.1%), but **20.9% of queries** get a different, more complete answer from the hash table. The effect peaks at **34% at ply 5** — exactly where players ask most.

## Section 5 — Conclusion

<div class="verdict-box" markdown="1">

**Winner: Zobrist Hash Table**

- **Query speed:** 905× faster than array, 3.2× faster than trie
- **Throughput:** 1.23 million ops/sec (2.5× trie, 800× array)
- **Transpositions:** only structure that handles them — 20.9% of queries differ
- **Trade-off:** slowest build (4.8× trie) and most memory (176 MB vs 96 MB)

</div>

The hash table is the right structure for an opening explorer. It gives correct answers when move orders transpose, and is the fastest to query at every corpus size from 25k up. Its higher build time and memory are one-off costs, acceptable for a read-heavy tool. The trie suits memory-constrained scenarios where transpositions can be ignored. The array is unusable past a few thousand games but served as the correctness reference.

## References

1. Lichess Open Database, database.lichess.org (CC0)
2. Zobrist, A.L. — *A New Hashing Method with Application for Game Playing*, 1970
3. Cormen et al. — *Introduction to Algorithms*, 3rd ed., MIT Press, 2009
4. Knuth — *The Art of Computer Programming*, Vol. 3, 2nd ed., 1998
