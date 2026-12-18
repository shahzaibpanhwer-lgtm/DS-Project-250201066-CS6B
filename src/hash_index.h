// ChessTrie - Data Structure 3: open-addressed hash table on Zobrist keys
// ========================================================================
//
// Keyed on the POSITION, not the move order. Each game is replayed on a
// Board, and every position it reaches is looked up by its 64-bit Zobrist
// key (see board.h). Two move orders that reach the same position produce
// the same key, land in the same slot and are counted together. That is
// how this structure "sees" transpositions.
//
// The table
// ---------
// * Open addressing: the entries live directly in one array of slots. There
//   are no per-entry linked lists (that would be "separate chaining").
// * Linear probing: a key's home slot is (key & mask). If that slot holds a
//   different key, try the next slot, then the next, and so on, wrapping at
//   the end, until the key or an empty slot is found.
// * Power-of-two capacity, so "key mod capacity" is a single AND with mask.
//   Zobrist keys are uniformly random, so their low bits spread evenly.
// * Load factor limit 0.70: once 70% of slots are full, the table doubles
//   and every entry is re-inserted (rehashed). Beyond ~0.7, linear probing
//   forms long runs of full slots ("primary clustering") and probe lengths
//   climb steeply.
// * No deletions, so no tombstones are needed.
//
// Continuations
// -------------
// Each entry also keeps a linked list of "edges": the moves played FROM this
// position, each with its own result counts. Edges sit in a separate pool
// (one Vector) and link to each other by index, like the trie's siblings.
//
// Counting rule: each game counts at most once per position, even if it
// reaches the same position twice (e.g. knights out and back). Its edge is
// recorded at the first visit. This makes "games" mean the same thing in all
// three structures: number of games that reached this point.
//
//   insert : O(L) expected      - one O(1) table probe per ply
//   query  : O(L) + O(1)        - replay the moves on a board, then one probe
//   top-K  : O(L) + O(1) + O(B log K)
//
// Cost: replaying the query on a board is extra work the trie avoids, probes
// jump around memory, and the table keeps 30-65% of its slots empty.

#ifndef CHESSTRIE_HASH_INDEX_H
#define CHESSTRIE_HASH_INDEX_H

#include "board.h"
#include "game.h"

namespace chesstrie {

struct HashEntry {
    uint64_t key = 0;          // Zobrist key; 0 marks an empty slot
    Stats    stats;            // games that reached this position
    uint32_t first_edge = 0;   // index into the edge pool, 0 = none
};

struct HashEdge {
    Stats    stats;            // games that played `move` from this position
    uint32_t next = 0;         // next edge of the same position, 0 = none
    Move     move = NO_MOVE;
};

class HashIndex {
public:
    static const char* name() { return "hash"; }

    explicit HashIndex(size_t initial_capacity = 1024);

    void insert(const Game& g);

    // Games that reached the position after `moves`, by ANY move order.
    Stats query(const Move* moves, int len) const;

    // The (up to) k most-played moves from that position, best first.
    int top_k(const Move* moves, int len, int k, Continuation* out) const;

    size_t entry_count()  const { return count_; }
    size_t memory_bytes() const {
        return sizeof(*this) + slots_.memory_bytes() + edges_.memory_bytes();
    }
    // Empty slots are counted as used: an open-addressed table needs them.
    // Only the edge pool's spare capacity is excluded.
    size_t used_bytes() const {
        return sizeof(*this) + slots_.memory_bytes() + edges_.used_bytes();
    }

    // ---- collision and sizing statistics, reported by the benchmark ----
    size_t capacity()     const { return slots_.size(); }
    size_t edge_count()   const { return edges_.size() - 1; }
    double load_factor()  const { return capacity() ? double(count_) / capacity() : 0; }
    size_t rehash_count() const { return rehashes_; }
    // Mean slots examined per lookup (1.0 = always found at the home slot).
    double mean_insert_probes() const { return insert_lookups_ ? double(insert_probes_) / insert_lookups_ : 0; }
    double mean_query_probes()  const { return query_lookups_ ? double(query_probes_) / query_lookups_ : 0; }
    // Longest run of consecutive full slots in the table right now.
    size_t longest_cluster() const;

    static constexpr double MAX_LOAD = 0.70;

private:
    Vector<HashEntry> slots_;   // size() is the capacity, always a power of two
    Vector<HashEdge>  edges_;   // edges_[0] is unused, so index 0 means "none"
    size_t count_ = 0;
    size_t mask_ = 0;
    size_t rehashes_ = 0;

    // Probe counters. The query ones change inside const methods, so they are
    // `mutable`: they are measurements, not part of the index's contents.
    size_t insert_probes_ = 0, insert_lookups_ = 0;
    mutable size_t query_probes_ = 0, query_lookups_ = 0;

    static uint64_t stored_key(uint64_t zobrist) { return zobrist ? zobrist : 1; }

    // Slot holding `key`, inserting an empty entry for it if absent.
    size_t find_or_insert(uint64_t key);
    // Slot holding `key`, or SIZE_MAX if absent.
    size_t find(uint64_t key) const;
    void   grow();

    // Board position after `moves`; false if a move cannot be applied.
    static bool replay(const Move* moves, int len, Board& board);
};

}  // namespace chesstrie

#endif  // CHESSTRIE_HASH_INDEX_H
