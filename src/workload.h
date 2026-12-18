// ChessTrie - the benchmark query workload
// =========================================
//
// A query is "the first `len` moves of game number `game`", with len drawn
// uniformly from 0 (the starting position) to the game's full length. Using
// prefixes of real games means queries look like what a player would ask:
// most have answers, shallow ones are answered by thousands of games, deep
// ones by a single game.
//
// Each query is also tagged as a statistics query or a top-K query, 70/30,
// for the mixed workload.
//
// The generator is seeded, so the benchmark and the cross-check tool ask
// exactly the same questions on every run and every machine.

#ifndef CHESSTRIE_WORKLOAD_H
#define CHESSTRIE_WORKLOAD_H

#include "game.h"

namespace chesstrie {

// xorshift64: a tiny, fast, deterministic pseudo-random generator.
struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed) : s(seed ? seed : 1) {}
    uint64_t next() {
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        return s;
    }
    size_t below(size_t n) { return static_cast<size_t>(next() % n); }
};

enum QueryKind : uint8_t { STATS_QUERY = 0, TOPK_QUERY = 1 };

struct Query {
    uint32_t  game = 0;   // index into the loaded games
    uint8_t   len = 0;    // how many of its moves to ask about
    QueryKind kind = STATS_QUERY;
};

constexpr uint64_t DEFAULT_SEED = 20250201;
constexpr int      TOPK_PERCENT = 30;

inline void make_workload(const Vector<Game>& games, size_t count, uint64_t seed,
                          Vector<Query>& out) {
    Rng rng(seed);
    out.clear();
    out.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        Query q;
        q.game = static_cast<uint32_t>(rng.below(games.size()));
        q.len = static_cast<uint8_t>(rng.below(games[q.game].length + 1u));
        q.kind = rng.below(100) < TOPK_PERCENT ? TOPK_QUERY : STATS_QUERY;
        out.push_back(q);
    }
}

}  // namespace chesstrie

#endif  // CHESSTRIE_WORKLOAD_H
