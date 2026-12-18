// ChessTrie - Data Structure 1: dynamic array with linear prefix scan
// ====================================================================
//
// The baseline. Every game is appended to a growable array, and a query
// compares the query's moves against every stored game, one by one.
//
//   insert : O(L) amortised      (copy one game onto the end)
//   query  : O(N * L)            (touch every game)
//   top-K  : O(N * L + N * B)    (scan, then tally the next move)
//
// It indexes nothing, so it cannot see transpositions: a game only matches
// if it played exactly the query's moves in exactly that order.
//
// It is deliberately simple. It is the control the other two are measured
// against: what does answering the question cost with no index at all?

#ifndef CHESSTRIE_ARRAY_INDEX_H
#define CHESSTRIE_ARRAY_INDEX_H

#include "game.h"

namespace chesstrie {

class ArrayIndex {
public:
    static const char* name() { return "array"; }

    void insert(const Game& g) { games_.push_back(g); }

    // Games whose first `len` moves are exactly `moves`.
    Stats query(const Move* moves, int len) const;

    // The (up to) k most-played next moves after `moves`, best first.
    // Returns how many were written to `out`.
    int top_k(const Move* moves, int len, int k, Continuation* out) const;

    size_t entry_count()  const { return games_.size(); }
    // memory_bytes: everything allocated. used_bytes: only what holds data
    // (the rest is spare capacity left by the array's doubling).
    size_t memory_bytes() const { return sizeof(*this) + games_.memory_bytes(); }
    size_t used_bytes()   const { return sizeof(*this) + games_.used_bytes(); }

private:
    Vector<Game> games_;

    static bool starts_with(const Game& g, const Move* moves, int len);
};

}  // namespace chesstrie

#endif  // CHESSTRIE_ARRAY_INDEX_H
