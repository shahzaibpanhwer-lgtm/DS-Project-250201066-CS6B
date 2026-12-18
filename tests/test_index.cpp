// ChessTrie - unit tests for Vector, TopK and the three index structures
//
// Uses a six-game dataset small enough to work out every answer by hand:
//
//   1  W  e4 e5 Nf3 Nc6
//   2  B  e4 e5 Nf3 Nf6
//   3  D  e4 c5
//   4  W  d4 Nf6 c4        \  the same position by two move orders
//   5  B  c4 Nf6 d4        /  (a transposition)
//   6  W  Nf3 Nf6 Ng1 Ng8 e4   knights out and back, then e4: reaches the
//                               start position twice and "1. e4" at ply 5
//
// Build and run:  make test

#include "../src/array_index.h"
#include "../src/hash_index.h"
#include "../src/trie_index.h"

#include <cstdio>
#include <string>

using namespace chesstrie;

namespace {

int g_failures = 0;
int g_checks = 0;

void check(bool ok, const std::string& what) {
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::printf("  FAIL: %s\n", what.c_str());
    }
}

void check_stats(const Stats& s, uint32_t w, uint32_t d, uint32_t b, const std::string& what) {
    check(s.white == w && s.draws == d && s.black == b,
          what + ": want " + std::to_string(w) + "/" + std::to_string(d) + "/" +
          std::to_string(b) + ", got " + std::to_string(s.white) + "/" +
          std::to_string(s.draws) + "/" + std::to_string(s.black));
}

Game make_game(Result r, const std::string& moves) {
    Game g;
    g.result = r;
    std::string bad;
    g.length = static_cast<uint8_t>(parse_move_list(moves, g.moves, MAX_PLIES, bad));
    return g;
}

int to_moves(const std::string& text, Move* out) {
    std::string bad;
    return parse_move_list(text, out, MAX_PLIES, bad);
}

void sample_games(Vector<Game>& games) {
    games.push_back(make_game(WHITE_WIN, "e2e4 e7e5 g1f3 b8c6"));
    games.push_back(make_game(BLACK_WIN, "e2e4 e7e5 g1f3 g8f6"));
    games.push_back(make_game(DRAW,      "e2e4 c7c5"));
    games.push_back(make_game(WHITE_WIN, "d2d4 g8f6 c2c4"));
    games.push_back(make_game(BLACK_WIN, "c2c4 g8f6 d2d4"));
    games.push_back(make_game(WHITE_WIN, "g1f3 g8f6 f3g1 f6g8 e2e4"));
}

template <typename Index>
void build(Index& idx) {
    Vector<Game> games;
    sample_games(games);
    for (const Game& g : games) idx.insert(g);
}

template <typename Index>
Stats q(const Index& idx, const std::string& text) {
    Move m[MAX_PLIES];
    int n = to_moves(text, m);
    return idx.query(m, n);
}

template <typename Index>
std::string top(const Index& idx, const std::string& text, int k) {
    Move m[MAX_PLIES];
    Continuation out[64];
    int n = to_moves(text, m);
    int got = idx.top_k(m, n, k, out);
    std::string s;
    for (int i = 0; i < got; ++i) {
        if (i) s += ' ';
        s += move_to_string(out[i].move) + ":" + std::to_string(out[i].stats.games());
    }
    return s;
}

// --------------------------------------------------------------------------

void test_vector() {
    Vector<int> v;
    check(v.empty() && v.capacity() == 0, "new vector is empty");
    for (int i = 0; i < 1000; ++i) v.push_back(i * 3);
    check(v.size() == 1000, "1000 push_backs");
    check(v[0] == 0 && v[999] == 2997, "elements kept in order");
    check(v.capacity() == 1024, "capacity doubles 8 -> 16 -> ... -> 1024");
    v.resize(5);
    check(v.size() == 5 && v[4] == 12, "resize shrinks the count");
    v.resize(7);
    check(v[5] == 0 && v[6] == 0, "resize zero-fills new elements");
    Vector<int> w(std::move(v));
    check(w.size() == 7 && v.size() == 0, "move hands the block over");
}

void test_topk() {
    Continuation c[6];
    int counts[6] = {5, 9, 1, 9, 7, 3};
    for (int i = 0; i < 6; ++i) {
        c[i].move = static_cast<Move>(100 + i);
        c[i].stats.white = counts[i];
    }
    Continuation out[6];
    TopK best(out, 3);
    for (auto& x : c) best.offer(x);
    int n = best.finish();
    check(n == 3, "top-3 of 6 returns 3");
    check(out[0].stats.games() == 9 && out[0].move == 101, "best first, tie -> lower move");
    check(out[1].stats.games() == 9 && out[1].move == 103, "second is the other 9");
    check(out[2].stats.games() == 7, "third is 7");

    TopK all(out, 10);
    for (auto& x : c) all.offer(x);
    check(all.finish() == 6, "k larger than candidates returns all");
    check(out[5].stats.games() == 1, "worst last");
}

// The array and the trie are both keyed on move order: identical answers.
template <typename Index>
void test_sequence_index(const char* label) {
    Index idx;
    build(idx);
    std::string L = std::string(label) + ": ";

    check_stats(q(idx, ""), 3, 1, 2, L + "empty prefix = every game");
    check_stats(q(idx, "e2e4"), 1, 1, 1, L + "1. e4 (games 1-3; not game 6, wrong order)");
    check_stats(q(idx, "e2e4 e7e5 g1f3"), 1, 0, 1, L + "1. e4 e5 2. Nf3");
    check_stats(q(idx, "d2d4 g8f6 c2c4"), 1, 0, 0, L + "d4 Nf6 c4: only game 4");
    check_stats(q(idx, "c2c4 g8f6 d2d4"), 0, 0, 1, L + "c4 Nf6 d4: only game 5");
    check_stats(q(idx, "a2a3"), 0, 0, 0, L + "never played");
    check_stats(q(idx, "e2e4 e7e5 g1f3 b8c6 f1b5"), 0, 0, 0, L + "longer than any game");

    check(top(idx, "", 10) == "e2e4:3 g1f3:1 c2c4:1 d2d4:1", L + "first moves, ranked");
    check(top(idx, "e2e4", 5) == "e7e5:2 c7c5:1", L + "replies to 1. e4");
    check(top(idx, "e2e4", 1) == "e7e5:2", L + "top-1");
    check(top(idx, "e2e4 c7c5", 5) == "", L + "game ended: no continuation");
    check(top(idx, "h2h4", 5) == "", L + "unknown prefix: no continuation");
}

void test_trie_specific() {
    TrieIndex t;
    build(t);
    // root + e4 e5 Nf3 Nc6 + Nf6 + c5 + (d4 Nf6 c4) + (c4 Nf6 d4) + (Nf3 Nf6 Ng1 Ng8 e4)
    check(t.entry_count() == 1 + 4 + 1 + 1 + 3 + 3 + 5, "trie has one node per prefix (18)");
}

void test_hash_specific(size_t initial_capacity) {
    HashIndex h(initial_capacity);
    build(h);
    std::string L = "hash(cap " + std::to_string(initial_capacity) + "): ";

    check_stats(q(h, ""), 3, 1, 2, L + "start position: every game, game 6 counted once");
    check_stats(q(h, "e2e4"), 2, 1, 1, L + "1. e4 includes game 6 (reached at ply 5)");
    check_stats(q(h, "d2d4 g8f6 c2c4"), 1, 0, 1, L + "transposition: games 4 AND 5");
    check_stats(q(h, "c2c4 g8f6 d2d4"), 1, 0, 1, L + "same position, other order, same answer");
    check_stats(q(h, "a2a3"), 0, 0, 0, L + "never reached");

    // Start position: game 6 leaves it twice (Nf3, then e4 later); only the
    // first visit counts, so the tally matches the trie.
    check(top(h, "", 10) == "e2e4:3 g1f3:1 c2c4:1 d2d4:1", L + "first moves, ranked");
    check(top(h, "e2e4", 5) == "e7e5:2 c7c5:1", L + "replies to 1. e4");
    check(top(h, "d2d4 g8f6", 5) == "c2c4:1", L + "after d4 Nf6");

    check(h.load_factor() <= HashIndex::MAX_LOAD, L + "load factor never passes 0.70");
    if (initial_capacity <= 8) check(h.rehash_count() > 0, L + "tiny table had to grow");
}

}  // namespace

int main() {
    std::printf("index tests\n");
    test_vector();
    test_topk();
    test_sequence_index<ArrayIndex>("array");
    test_sequence_index<TrieIndex>("trie");
    test_trie_specific();
    test_hash_specific(1024);
    test_hash_specific(8);    // forces several rehashes mid-build
    std::printf("%d checks, %d failed\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
