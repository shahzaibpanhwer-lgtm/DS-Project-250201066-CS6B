// ChessTrie - edge-case tests
//
// test_board and test_index check that correct input gives correct answers.
// This file checks what happens at the edges, where a bug would otherwise
// show up as a crash or a silently wrong number instead of a clear "no":
//
//   * move parsing   - empty input, junk tokens, bad promotions, a1a1
//   * dataset loader - missing file, bad result letter, bad move, blank
//                      lines, games longer than MAX_PLIES, the max_games cap
//   * board          - moving from an empty square, the wrong side's piece,
//                      capturing your own piece; a rejected move leaves the
//                      board untouched
//   * indexes        - an empty index, k = 0, an illegal query sequence,
//                      a position no game reached, a one-game dataset
//
// Build and run:  make test

#include "../src/array_index.h"
#include "../src/board.h"
#include "../src/hash_index.h"
#include "../src/trie_index.h"

#include <cstdio>
#include <fstream>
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

int parse(const std::string& text, Move* out, std::string& bad) {
    bad.clear();
    return parse_move_list(text, out, MAX_PLIES, bad);
}

// Writes `contents` to a scratch file under build/ and returns its path.
std::string scratch_file(const std::string& name, const std::string& contents) {
    std::string path = "build/edge_" + name + ".uci";
    std::ofstream(path, std::ios::binary) << contents;
    return path;
}

// --------------------------------------------------------------------------

void test_parse_move() {
    check(parse_move("e2e4") == make_move(12, 28, 0), "e2e4 parses");
    check(parse_move("e7e8q") == make_move(52, 60, 4), "promotion to queen");
    check(parse_move("a7a8n") == make_move(48, 56, 1), "under-promotion to knight");

    check(parse_move("") == NO_MOVE, "empty string");
    check(parse_move("e2") == NO_MOVE, "too short");
    check(parse_move("e2e9") == NO_MOVE, "rank 9");
    check(parse_move("i2e4") == NO_MOVE, "file i");
    check(parse_move("E2E4") == NO_MOVE, "upper case is not UCI");
    check(parse_move("a1a1") == NO_MOVE, "from == to");
    check(parse_move("e7e8k") == NO_MOVE, "promotion to king");
    check(parse_move("e7e8qq") == NO_MOVE, "trailing letter after promotion");
    check(parse_move("e2e4x") == NO_MOVE, "junk after a move");
    check(parse_move(static_cast<const char*>(nullptr)) == NO_MOVE, "null pointer");

    // Every legal encoding survives a round trip through text.
    for (const char* m : {"e2e4", "g1f3", "e1g1", "e8c8", "h7h8r", "b2a1b"})
        check(move_to_string(parse_move(m)) == m, std::string("round trip ") + m);
    check(move_to_string(NO_MOVE) == "(none)", "NO_MOVE prints as (none)");
}

void test_parse_move_list() {
    Move m[MAX_PLIES];
    std::string bad;

    check(parse("", m, bad) == 0, "empty line = zero moves (the start position)");
    check(parse("   \t  ", m, bad) == 0, "whitespace only = zero moves");
    check(parse("  e2e4   e7e5\t", m, bad) == 2, "extra spaces and tabs are ignored");
    check(parse("e2e4 e7e5\r", m, bad) == 2, "Windows line ending is ignored");

    check(parse("e2e4 hello e7e5", m, bad) == -1, "junk token rejects the line");
    check(bad == "hello", "the bad token is reported");
    check(parse("e2e4 Nf3", m, bad) == -1 && bad == "Nf3", "SAN is not accepted");
    check(parse("e2e4,e7e5", m, bad) == -1, "commas are not separators here");

    // More moves than fit: the count is capped at max_moves, no overflow.
    std::string long_line;
    for (int i = 0; i < 40; ++i) long_line += (i % 2 ? "g8f6 " : "g1f3 ");
    check(parse(long_line, m, bad) == MAX_PLIES, "40 moves are capped at MAX_PLIES");
}

void test_loader() {
    Vector<Game> games;
    std::string err;

    check(!load_games("build/no_such_file.uci", games, err), "missing file fails");
    check(err.find("cannot open") != std::string::npos, "missing file: clear message");

    games.clear();
    std::string path = scratch_file("blank", "\nW e2e4 e7e5\n\n   \nB d2d4\n\n");
    check(load_games(path, games, err), "blank lines are skipped");
    check(games.size() == 2, "two games around the blank lines");
    check(games.size() == 2 && games[1].result == BLACK_WIN && games[1].length == 1,
          "second game read correctly");

    games.clear();
    path = scratch_file("result", "W e2e4\nX e2e4\n");
    check(!load_games(path, games, err), "bad result letter fails");
    check(err.find("line 2") != std::string::npos, "error names the line: " + err);

    games.clear();
    path = scratch_file("move", "D e2e4 e7e5\nW e2e4 zz99\n");
    check(!load_games(path, games, err), "bad move fails");
    check(err.find("line 2") != std::string::npos, "bad move: error names line 2");

    games.clear();
    path = scratch_file("noresult", "e2e4 e7e5\n");
    check(!load_games(path, games, err), "a line without a result letter fails");

    games.clear();
    std::string line = "W";
    for (int i = 0; i < 40; ++i) line += (i % 4 == 0 ? " g1f3" : i % 4 == 1 ? " g8f6"
                                        : i % 4 == 2 ? " f3g1" : " f6g8");
    path = scratch_file("long", line + "\n");
    check(load_games(path, games, err), "a 40-ply game loads");
    check(games.size() == 1 && games[0].length == MAX_PLIES, "and is cut to MAX_PLIES");

    games.clear();
    path = scratch_file("cap", "W e2e4\nD d2d4\nB c2c4\nW g1f3\n");
    check(load_games(path, games, err, 2) && games.size() == 2, "max_games = 2 stops at 2");

    games.clear();
    path = scratch_file("empty", "");
    check(load_games(path, games, err) && games.size() == 0, "empty file = zero games");
}

void test_board_rejections() {
    Board b;
    const std::string start = b.fen();
    const uint64_t start_hash = b.hash();

    check(!b.apply_uci("e3e4"), "no piece on e3");
    check(!b.apply_uci("e7e5"), "black piece while White is to move");
    check(!b.apply_uci("a1a2"), "rook captures its own pawn");
    check(!b.apply_uci("zz"), "junk text");
    check(!b.apply(NO_MOVE), "NO_MOVE");
    check(b.fen() == start && b.hash() == start_hash, "rejected moves leave the board as it was");

    check(b.apply_uci("e2e4"), "a normal move still works afterwards");
    check(!b.apply_uci("d2d4"), "White cannot move twice in a row");
    check(b.hash() == b.compute_hash_from_scratch(), "hash still consistent after rejections");

    // Reset really goes back to the start.
    b.reset();
    check(b.fen() == start && b.hash() == start_hash, "reset restores the start position");
}

Game make_game(Result r, const std::string& moves) {
    Game g;
    g.result = r;
    std::string bad;
    g.length = static_cast<uint8_t>(parse_move_list(moves, g.moves, MAX_PLIES, bad));
    return g;
}

template <typename Index>
void test_empty_index(const char* label) {
    Index idx;
    std::string L = std::string(label) + " (empty): ";
    Move m[MAX_PLIES];
    std::string bad;
    Continuation out[8];

    int n = parse("e2e4", m, bad);
    check(idx.query(m, 0).games() == 0, L + "start position has no games");
    check(idx.query(m, n).games() == 0, L + "1. e4 has no games");
    check(idx.top_k(m, 0, 5, out) == 0, L + "no continuations");
    check(idx.entry_count() <= 1, L + "at most a root entry");
}

template <typename Index>
void test_small_index(const char* label) {
    Index idx;
    idx.insert(make_game(WHITE_WIN, "e2e4 e7e5"));
    idx.insert(make_game(DRAW, "e2e4 c7c5"));
    std::string L = std::string(label) + ": ";
    Move m[MAX_PLIES];
    std::string bad;
    Continuation out[8];

    // k = 0 and k < 0 ask for nothing, and get nothing.
    check(idx.top_k(m, 0, 0, out) == 0, L + "k = 0 returns no moves");
    check(idx.top_k(m, 0, -3, out) == 0, L + "negative k returns no moves");

    // A position nobody reached (but legal): zero, not a crash.
    int n = parse("a2a3 a7a6", m, bad);
    check(idx.query(m, n).games() == 0, L + "a3 a6 never played");
    check(idx.top_k(m, n, 5, out) == 0, L + "and has no continuations");

    // Asking past the end of every game.
    n = parse("e2e4 e7e5 g1f3", m, bad);
    check(idx.query(m, n).games() == 0, L + "longer than any game");

    // The last move of a game: reached, but nothing played after it.
    n = parse("e2e4 e7e5", m, bad);
    check(idx.query(m, n).white == 1, L + "end of game 1 is reached once");
    check(idx.top_k(m, n, 5, out) == 0, L + "and has no continuation");

    // Score of an empty Stats is 0, not a division by zero.
    check(Stats().white_score() == 0.0, L + "empty Stats scores 0%");
}

void test_illegal_query_sequence() {
    HashIndex h;
    TrieIndex t;
    Game g = make_game(WHITE_WIN, "e2e4 e7e5 g1f3");
    h.insert(g);
    t.insert(g);

    Move m[MAX_PLIES];
    std::string bad;
    Continuation out[8];
    // "e2e4 e2e4": the second move has no piece on e2. The hash table must
    // replay the moves to find the position, so it has to notice and say
    // "nothing" rather than look up a half-applied board.
    int n = parse("e2e4 e2e4", m, bad);
    check(h.query(m, n).games() == 0, "hash: impossible sequence has no games");
    check(h.top_k(m, n, 5, out) == 0, "hash: and no continuations");
    check(t.query(m, n).games() == 0, "trie: impossible sequence was never played");
}

}  // namespace

int main() {
    std::printf("edge-case tests\n");
    test_parse_move();
    test_parse_move_list();
    test_loader();
    test_board_rejections();
    test_empty_index<ArrayIndex>("array");
    test_empty_index<TrieIndex>("trie");
    test_empty_index<HashIndex>("hash");
    test_small_index<ArrayIndex>("array");
    test_small_index<TrieIndex>("trie");
    test_small_index<HashIndex>("hash");
    test_illegal_query_sequence();
    std::printf("%d checks, %d failed\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
