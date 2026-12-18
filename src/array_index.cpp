// ChessTrie - Data Structure 1: dynamic array with linear prefix scan

#include "array_index.h"

namespace chesstrie {

bool ArrayIndex::starts_with(const Game& g, const Move* moves, int len) {
    if (g.length < len) return false;
    for (int i = 0; i < len; ++i)
        if (g.moves[i] != moves[i]) return false;
    return true;
}

Stats ArrayIndex::query(const Move* moves, int len) const {
    Stats s;
    for (size_t i = 0; i < games_.size(); ++i)
        if (starts_with(games_[i], moves, len)) s.add(games_[i].result);
    return s;
}

int ArrayIndex::top_k(const Move* moves, int len, int k, Continuation* out) const {
    // Tally the move each matching game played next. There are only a few
    // dozen distinct next moves from any position, so a small unsorted list
    // with linear search is the simplest correct tally.
    Vector<Continuation> tally;
    for (size_t i = 0; i < games_.size(); ++i) {
        const Game& g = games_[i];
        if (g.length <= len || !starts_with(g, moves, len)) continue;
        Move next = g.moves[len];
        size_t j = 0;
        while (j < tally.size() && tally[j].move != next) ++j;
        if (j == tally.size()) {
            Continuation c;
            c.move = next;
            tally.push_back(c);
        }
        tally[j].stats.add(g.result);
    }

    TopK best(out, k);
    for (size_t j = 0; j < tally.size(); ++j) best.offer(tally[j]);
    return best.finish();
}

}  // namespace chesstrie
