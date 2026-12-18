// ChessTrie - Data Structure 2: move-sequence trie
// =================================================
//
// One node per distinct move prefix. The root is the empty prefix (the
// starting position); its children are every first move ever played; their
// children are every reply; and so on. Each node counts the games that
// passed through it, split by result.
//
//         (root)            100,000 games
//           |-- e2e4          ...
//           |     |-- e7e5    ...
//           |     `-- c7c5    ...
//           `-- d2d4          ...
//
// Children are kept as a "first child / next sibling" linked list: each node
// stores the index of its first child, and each child stores the index of
// the next child of the same parent. This needs only two links per node,
// whatever the branching factor, instead of a 20+ slot array that would be
// mostly empty deep in the tree.
//
// Nodes live in one Vector<TrieNode> and refer to each other by 32-bit
// index rather than by pointer: half the size of a 64-bit pointer, and the
// Vector can grow (and move its block) without invalidating any link.
//
//   insert : O(L * B)  - walk down, scanning B siblings at each of L levels
//   query  : O(L * B)  - the same walk; independent of N, the number of games
//   top-K  : O(L * B + B log K) - walk down, then rank that node's children
//
// B, the branching factor, is small (about 2 on average, ~20 at the root),
// so in practice a query costs a few dozen steps whether there are 10,000
// games or 10 million.
//
// Like the array, it is keyed on move ORDER, so it cannot see
// transpositions: 1.d4 Nf6 2.c4 and 1.c4 Nf6 2.d4 are two separate nodes.

#ifndef CHESSTRIE_TRIE_INDEX_H
#define CHESSTRIE_TRIE_INDEX_H

#include "game.h"

namespace chesstrie {

struct TrieNode {
    Stats    stats;                 // games that played this exact prefix
    uint32_t first_child  = 0;      // index of first child, 0 = none
    uint32_t next_sibling = 0;      // index of next sibling, 0 = none
    Move     move = NO_MOVE;        // the move that leads into this node
};

class TrieIndex {
public:
    static const char* name() { return "trie"; }

    TrieIndex();

    void insert(const Game& g);

    // Games whose first `len` moves are exactly `moves`.
    Stats query(const Move* moves, int len) const;

    // The (up to) k most-played next moves after `moves`, best first.
    int top_k(const Move* moves, int len, int k, Continuation* out) const;

    size_t entry_count()  const { return nodes_.size(); }
    size_t memory_bytes() const { return sizeof(*this) + nodes_.memory_bytes(); }
    size_t used_bytes()   const { return sizeof(*this) + nodes_.used_bytes(); }

private:
    // Node 0 is the root, so "0" can double as "no child / no sibling": no
    // node ever points back to the root.
    Vector<TrieNode> nodes_;

    // Index of the node for `moves`, or 0 if no game played that prefix
    // (0 is also the root, so callers check len == 0 separately).
    uint32_t find(const Move* moves, int len, bool& found) const;
};

}  // namespace chesstrie

#endif  // CHESSTRIE_TRIE_INDEX_H
