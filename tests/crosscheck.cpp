// ChessTrie - cross-check all three structures on a real dataset
//
//   crosscheck FILE [GAMES] [QUERIES]
//
// Builds the array, the trie and the hash table from the same games, then
// fires random queries (prefixes of real games, so most have answers) and
// checks:
//
//   1. array == trie, for both the statistics and the full top-K list.
//      Both are keyed on move order, so they must agree exactly.
//
//   2. hash == brute force. The hash table counts games that reached the
//      POSITION by any move order. The brute force works that out the slow,
//      obvious way: replay every game on a board and look for the position.
//
//   3. hash >= trie. Every game that played the exact moves also reached the
//      position, so the hash count can only be larger. When it IS larger,
//      the extra games are transpositions; the tool counts how often.
//
// Defaults: 10,000 games, 2,000 queries (brute force runs on 300 of them).
// The queries come from src/workload.h, so they are the benchmark's queries.

#include "../src/array_index.h"
#include "../src/hash_index.h"
#include "../src/trie_index.h"
#include "../src/workload.h"

#include <cstdio>
#include <cstdlib>
#include <string>

using namespace chesstrie;

namespace {

// The slow, obvious answer to a position query: replay every game and see
// whether (and where first) it reaches the target position.
Stats brute_force_position(const Vector<Game>& games, uint64_t target, Stats* edge_stats,
                           Move edge_move) {
    Stats s;
    for (const Game& g : games) {
        Board b;
        for (int ply = 0; ply <= g.length; ++ply) {
            if (b.hash() == target) {
                s.add(g.result);
                if (edge_stats && ply < g.length && g.moves[ply] == edge_move)
                    edge_stats->add(g.result);
                break;   // first visit only
            }
            if (ply < g.length) b.apply(g.moves[ply]);
        }
    }
    return s;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s FILE.uci [GAMES] [QUERIES]\n", argv[0]);
        return 2;
    }
    const size_t max_games = argc > 2 ? std::strtoul(argv[2], nullptr, 10) : 10000;
    const int queries      = argc > 3 ? std::atoi(argv[3]) : 2000;
    const int brute_every  = queries >= 300 ? queries / 300 : 1;

    Vector<Game> games;
    std::string err;
    if (!load_games(argv[1], games, err, max_games)) {
        std::fprintf(stderr, "%s\n", err.c_str());
        return 2;
    }

    ArrayIndex array;
    TrieIndex trie;
    HashIndex hash;
    for (const Game& g : games) {
        array.insert(g);
        trie.insert(g);
        hash.insert(g);
    }
    std::printf("games %zu | trie nodes %zu | hash entries %zu\n",
                games.size(), trie.entry_count(), hash.entry_count());

    // The same queries the benchmark asks (src/workload.h).
    Vector<Query> work;
    make_workload(games, static_cast<size_t>(queries), DEFAULT_SEED, work);
    int failures = 0, brute_checked = 0, transposed = 0;
    Continuation a_top[64], t_top[64], h_top[64];

    for (int qi = 0; qi < queries; ++qi) {
        const Move* moves = games[work[qi].game].moves;
        const int len = work[qi].len;

        // 1. array == trie
        Stats sa = array.query(moves, len), st = trie.query(moves, len);
        int na = array.top_k(moves, len, 64, a_top);
        int nt = trie.top_k(moves, len, 64, t_top);
        bool same = (sa == st) && (na == nt);
        for (int i = 0; same && i < na; ++i)
            same = a_top[i].move == t_top[i].move && a_top[i].stats == t_top[i].stats;
        if (!same) {
            if (++failures <= 5) std::printf("  FAIL array != trie at query %d (len %d)\n", qi, len);
        }

        // 3. hash >= trie
        Stats sh = hash.query(moves, len);
        if (sh.white < st.white || sh.draws < st.draws || sh.black < st.black) {
            if (++failures <= 5) std::printf("  FAIL hash < trie at query %d\n", qi);
        }
        if (sh.games() > st.games()) ++transposed;

        // 2. hash == brute force (slow, so only on a subset)
        if (qi % brute_every == 0) {
            Board b;
            for (int i = 0; i < len; ++i) b.apply(moves[i]);
            int nh = hash.top_k(moves, len, 64, h_top);
            Move edge = nh ? h_top[0].move : NO_MOVE;
            Stats edge_brute;
            Stats brute = brute_force_position(games, b.hash(), &edge_brute, edge);
            bool ok = (brute == sh) && (!nh || edge_brute == h_top[0].stats);
            if (!ok) {
                if (++failures <= 5)
                    std::printf("  FAIL hash != brute force at query %d: hash %u, brute %u\n",
                                qi, sh.games(), brute.games());
            }
            ++brute_checked;
        }
    }

    std::printf("queries %d | array==trie checked %d | hash==brute force checked %d\n",
                queries, queries, brute_checked);
    std::printf("queries where transpositions added games: %d (%.1f%%)\n",
                transposed, 100.0 * transposed / queries);
    // One machine-readable line for benchmarks/run_benchmarks.sh.
    std::printf("csv,%zu,%d,%d,%zu,%zu\n", games.size(), queries, transposed,
                trie.entry_count(), hash.entry_count());
    std::printf("%s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
