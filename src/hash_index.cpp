// ChessTrie - Data Structure 3: open-addressed hash table on Zobrist keys

#include "hash_index.h"

#include <cstdint>

namespace chesstrie {

HashIndex::HashIndex(size_t initial_capacity) {
    size_t cap = 8;
    while (cap < initial_capacity) cap *= 2;   // round up to a power of two
    slots_.resize(cap);
    mask_ = cap - 1;
    edges_.push_back(HashEdge());               // index 0 = "no edge"
}

size_t HashIndex::find_or_insert(uint64_t key) {
    // Grow BEFORE inserting, so the load factor never passes the limit.
    if (double(count_ + 1) > MAX_LOAD * double(slots_.size())) grow();

    ++insert_lookups_;
    size_t i = key & mask_;
    for (;;) {
        ++insert_probes_;
        HashEntry& e = slots_[i];
        if (e.key == key) return i;
        if (e.key == 0) {           // empty slot: the key is not in the table
            e.key = key;
            ++count_;
            return i;
        }
        i = (i + 1) & mask_;        // linear probing, wrapping at the end
    }
}

size_t HashIndex::find(uint64_t key) const {
    ++query_lookups_;
    size_t i = key & mask_;
    for (;;) {
        ++query_probes_;
        const HashEntry& e = slots_[i];
        if (e.key == key) return i;
        if (e.key == 0) return SIZE_MAX;
        i = (i + 1) & mask_;
    }
}

void HashIndex::grow() {
    // Double the capacity and re-insert every entry at its new home slot.
    // Edges are untouched: they live in their own pool and entries refer to
    // them by index, which does not change.
    Vector<HashEntry> old;
    old.swap(slots_);
    slots_.resize(old.size() * 2);
    mask_ = slots_.size() - 1;
    for (size_t j = 0; j < old.size(); ++j) {
        if (old[j].key == 0) continue;
        size_t i = old[j].key & mask_;
        while (slots_[i].key != 0) i = (i + 1) & mask_;
        slots_[i] = old[j];
    }
    ++rehashes_;
}

void HashIndex::insert(const Game& g) {
    Board board;
    uint64_t seen[MAX_PLIES + 1];
    int seen_count = 0;

    for (int ply = 0; ply <= g.length; ++ply) {
        const uint64_t key = stored_key(board.hash());

        // Count each position once per game (see the header).
        bool repeat = false;
        for (int j = 0; j < seen_count && !repeat; ++j) repeat = (seen[j] == key);

        if (!repeat) {
            seen[seen_count++] = key;
            size_t slot = find_or_insert(key);
            slots_[slot].stats.add(g.result);

            if (ply < g.length) {
                // Record the move played from here.
                const Move m = g.moves[ply];
                uint32_t e = slots_[slot].first_edge;
                while (e != 0 && edges_[e].move != m) e = edges_[e].next;
                if (e == 0) {
                    HashEdge fresh;
                    fresh.move = m;
                    fresh.next = slots_[slot].first_edge;
                    e = static_cast<uint32_t>(edges_.size());
                    edges_.push_back(fresh);
                    slots_[slot].first_edge = e;
                }
                edges_[e].stats.add(g.result);
            }
        }

        if (ply < g.length && !board.apply(g.moves[ply])) return;   // corrupt game: stop
    }
}

bool HashIndex::replay(const Move* moves, int len, Board& board) {
    for (int i = 0; i < len; ++i)
        if (!board.apply(moves[i])) return false;
    return true;
}

Stats HashIndex::query(const Move* moves, int len) const {
    Board board;
    if (!replay(moves, len, board)) return Stats();
    size_t slot = find(stored_key(board.hash()));
    return slot == SIZE_MAX ? Stats() : slots_[slot].stats;
}

int HashIndex::top_k(const Move* moves, int len, int k, Continuation* out) const {
    Board board;
    if (!replay(moves, len, board)) return 0;
    size_t slot = find(stored_key(board.hash()));
    if (slot == SIZE_MAX) return 0;

    TopK best(out, k);
    for (uint32_t e = slots_[slot].first_edge; e != 0; e = edges_[e].next) {
        Continuation cand;
        cand.move = edges_[e].move;
        cand.stats = edges_[e].stats;
        best.offer(cand);
    }
    return best.finish();
}

size_t HashIndex::longest_cluster() const {
    // Runs can wrap from the end of the table to the start, so scan twice
    // round; the table is never full (load <= 0.7), so a run always ends.
    size_t longest = 0, run = 0, n = slots_.size();
    for (size_t j = 0; j < 2 * n; ++j) {
        if (slots_[j & mask_].key != 0) {
            if (++run > longest) longest = run;
        } else {
            run = 0;
        }
    }
    return longest;
}

}  // namespace chesstrie
