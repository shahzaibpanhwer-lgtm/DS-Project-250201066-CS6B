// ChessTrie - Data Structure 2: move-sequence trie

#include "trie_index.h"

namespace chesstrie {

TrieIndex::TrieIndex() {
    nodes_.push_back(TrieNode());   // the root: the empty move sequence
}

void TrieIndex::insert(const Game& g) {
    uint32_t node = 0;
    nodes_[0].stats.add(g.result);

    for (int ply = 0; ply < g.length; ++ply) {
        const Move m = g.moves[ply];

        // Look for an existing child for this move.
        uint32_t child = nodes_[node].first_child;
        while (child != 0 && nodes_[child].move != m) child = nodes_[child].next_sibling;

        if (child == 0) {
            // New prefix: add a node and link it in at the front of the list.
            // (Front insertion is O(1); order does not matter, because top-K
            // ranks the children rather than relying on list order.)
            TrieNode fresh;
            fresh.move = m;
            fresh.next_sibling = nodes_[node].first_child;
            child = static_cast<uint32_t>(nodes_.size());
            nodes_.push_back(fresh);   // may move the block: re-index, never hold a reference
            nodes_[node].first_child = child;
        }

        nodes_[child].stats.add(g.result);
        node = child;
    }
}

uint32_t TrieIndex::find(const Move* moves, int len, bool& found) const {
    uint32_t node = 0;
    for (int ply = 0; ply < len; ++ply) {
        uint32_t child = nodes_[node].first_child;
        while (child != 0 && nodes_[child].move != moves[ply])
            child = nodes_[child].next_sibling;
        if (child == 0) {
            found = false;
            return 0;
        }
        node = child;
    }
    found = true;
    return node;
}

Stats TrieIndex::query(const Move* moves, int len) const {
    bool found;
    uint32_t node = find(moves, len, found);
    return found ? nodes_[node].stats : Stats();
}

int TrieIndex::top_k(const Move* moves, int len, int k, Continuation* out) const {
    bool found;
    uint32_t node = find(moves, len, found);
    if (!found) return 0;

    // The node's children ARE the continuations, with their statistics
    // already counted: no further work beyond ranking them.
    TopK best(out, k);
    for (uint32_t c = nodes_[node].first_child; c != 0; c = nodes_[c].next_sibling) {
        Continuation cand;
        cand.move = nodes_[c].move;
        cand.stats = nodes_[c].stats;
        best.offer(cand);
    }
    return best.finish();
}

}  // namespace chesstrie
