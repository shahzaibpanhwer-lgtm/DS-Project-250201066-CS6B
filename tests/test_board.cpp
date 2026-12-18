// ChessTrie - unit tests for the board and its Zobrist hashing
//
// Each test plays a short, hand-picked line and checks the resulting FEN
// (so the pieces really are where they should be) and the hash (so the
// incremental update agrees with a from-scratch recomputation, and so
// transposing move orders give the same key).
//
// Build and run:  make test

#include "../src/board.h"

#include <cstdio>
#include <initializer_list>
#include <string>

using chesstrie::Board;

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

// Plays the moves, checking after every one that the incremental hash still
// matches a full recomputation. Returns false if any move was rejected.
bool play(Board& b, std::initializer_list<const char*> moves) {
    for (const char* m : moves) {
        if (!b.apply_uci(m)) {
            check(false, std::string("move rejected: ") + m);
            return false;
        }
        check(b.hash() == b.compute_hash_from_scratch(),
              std::string("incremental hash drifted after ") + m);
    }
    return true;
}

// The first three FEN fields: pieces, side to move, castling rights.
// Used where two boards are the same position but one has an unusable
// en passant square written in its FEN.
std::string board_part(const std::string& fen) {
    size_t cut = 0;
    for (int spaces = 0; cut < fen.size(); ++cut)
        if (fen[cut] == ' ' && ++spaces == 3) break;
    return fen.substr(0, cut);
}

void expect_fen(const Board& b, const std::string& want, const std::string& name) {
    std::string got = b.fen();
    check(got == want, name + "\n        want " + want + "\n        got  " + got);
}

// --------------------------------------------------------------------------

void test_start_position() {
    Board b;
    expect_fen(b, "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
               "start position");
    check(b.hash() == b.compute_hash_from_scratch(), "start hash");
    check(b.hash() != 0, "start hash is non-zero");
}

void test_simple_moves() {
    Board b;
    play(b, {"e2e4", "e7e5", "g1f3"});
    expect_fen(b, "rnbqkbnr/pppp1ppp/8/4p3/4P3/5N2/PPPP1PPP/RNBQKB1R b KQkq - 0 1",
               "1. e4 e5 2. Nf3");
}

// The example from the README: two move orders, one position.
void test_transposition_same_hash() {
    Board a, b;
    play(a, {"d2d4", "g8f6", "c2c4"});
    play(b, {"c2c4", "g8f6", "d2d4"});
    // Both lines end on a double push, so the FENs show different (and
    // unusable) ep squares, c3 and d3; the board itself is identical.
    check(board_part(a.fen()) == board_part(b.fen()), "transposed lines reach the same board");
    check(a.hash() == b.hash(), "transposed lines get the same hash");
}

// Same pieces, different side to move: must NOT be the same key.
void test_side_to_move_matters() {
    Board a, b;
    play(a, {"g1f3", "g8f6", "f3g1", "f6g8"});   // back to start, white to move
    play(b, {"g1f3", "g8f6", "f3g1"});            // black to move
    Board start;
    check(a.hash() == start.hash(), "knights out and back = start position");
    check(a.hash() != b.hash(), "side to move changes the hash");
}

void test_castling_kingside() {
    Board b;
    play(b, {"e2e4", "e7e5", "g1f3", "b8c6", "f1c4", "f8c5", "e1g1"});
    expect_fen(b,
        "r1bqk1nr/pppp1ppp/2n5/2b1p3/2B1P3/5N2/PPPP1PPP/RNBQ1RK1 b kq - 0 1",
        "white castles kingside: rook h1->f1, rights KQ lost");
}

void test_castling_queenside() {
    Board b;
    play(b, {"d2d4", "d7d5", "b1c3", "b8c6", "c1f4", "c8f5", "d1d2", "d8d7",
             "e1c1", "e8c8"});
    expect_fen(b,
        "2kr1bnr/pppqpppp/2n5/3p1b2/3P1B2/2N5/PPPQPPPP/2KR1BNR w - - 0 1",
        "both sides castle queenside: rooks a->d");
}

// Moving a rook (not the king) removes only that side's right.
void test_rook_move_loses_one_right() {
    Board b;
    play(b, {"h2h4", "a7a5", "h1h3", "a8a6"});
    expect_fen(b, "1nbqkbnr/1ppppppp/r7/p7/7P/7R/PPPPPPP1/RNBQKBN1 w Qk - 0 1",
               "rook moves drop K (white) and q (black)");
}

// Capturing a rook on its home square removes the *victim's* right.
void test_capturing_rook_loses_its_right() {
    Board b;
    play(b, {"g2g3", "b7b6", "f1g2", "e7e6", "g2a8"});
    expect_fen(b, "Bnbqkbnr/p1pp1ppp/1p2p3/8/8/6P1/PPPPPP1P/RNBQK1NR b KQk - 0 1",
               "bishop takes a8 rook: black loses q");
}

void test_en_passant_capture() {
    Board b;
    play(b, {"e2e4", "a7a6", "e4e5", "d7d5"});
    // d5 pawn can be taken en passant: ep square is d6.
    expect_fen(b, "rnbqkbnr/1pp1pppp/p7/3pP3/8/8/PPPP1PPP/RNBQKBNR w KQkq d6 0 1",
               "double push sets ep square");
    play(b, {"e5d6"});
    expect_fen(b, "rnbqkbnr/1pp1pppp/p2P4/8/8/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1",
               "en passant removes the d5 pawn");
}

// Two move orders reach the same board; one leaves an en passant square
// behind (the last move was a double pawn push), the other does not.
//
// Unusable: after 1. e4 no black pawn stands on d4 or f4, so the e3 square
// can never be used. Polyglot ignores it, and so must we: same key.
void test_unusable_ep_square_ignored_in_hash() {
    Board a, b;
    play(a, {"g1f3", "g8f6", "f3g1", "f6g8", "e2e4"});   // ends on a double push
    play(b, {"e2e4", "g8f6", "d1e2", "f6g8", "e2d1"});   // e4 played long ago
    check(a.ep_square() != chesstrie::NO_SQUARE, "line a leaves an ep square");
    check(b.ep_square() == chesstrie::NO_SQUARE, "line b leaves none");
    check(board_part(a.fen()) == board_part(b.fen()), "same pieces, side and castling rights");
    check(a.hash() == b.hash(), "unusable ep square does not change the key");
}

// Usable: the white pawn on e5 can capture d5 en passant, so the position
// with the ep square really is different (white has an extra legal move).
void test_usable_ep_square_in_hash() {
    Board a, b;
    play(a, {"e2e4", "g8f6", "e4e5", "f6g8", "g1f3", "d7d5"});
    // b: same pieces, but black reaches d5 in two single steps and spends
    // the spare tempo on a queen triangle d8-d7-d6-d8.
    play(b, {"e2e4", "d7d6", "e4e5", "d6d5", "g1f3", "d8d7",
             "b1c3", "d7d6", "c3b1", "d6d8"});
    expect_fen(a, "rnbqkbnr/ppp1pppp/8/3pP3/8/5N2/PPPP1PPP/RNBQKB1R w KQkq d6 0 1",
               "line a: double push leaves usable ep square d6");
    expect_fen(b, "rnbqkbnr/ppp1pppp/8/3pP3/8/5N2/PPPP1PPP/RNBQKB1R w KQkq - 0 1",
               "line b: same board, no ep square");
    check(a.hash() != b.hash(), "usable ep square changes the key");
}

void test_promotion() {
    Board b;
    play(b, {"h2h4", "g7g5", "h4g5", "h7h6", "g5h6", "f8g7", "h6g7", "g8f6",
             "g7h8q"});
    expect_fen(b, "rnbqk2Q/pppppp2/5n2/8/8/8/PPPPPPP1/RNBQKBNR b KQq - 0 1",
               "pawn takes h8 rook, promotes to queen; black loses k");
    Board u;
    play(u, {"h2h4", "g7g5", "h4g5", "h7h6", "g5h6", "f8g7", "h6g7", "g8f6",
             "g7h8n"});
    check(u.piece_at(63) == chesstrie::W_KNIGHT, "under-promotion to knight");
    check(u.hash() != b.hash(), "queen vs knight promotion hash differs");
}

void test_bad_input_rejected() {
    Board b;
    uint64_t before = b.hash();
    std::string fen_before = b.fen();
    check(!b.apply_uci("e7e5"), "black piece on white's turn rejected");
    check(!b.apply_uci("e3e4"), "empty from-square rejected");
    check(!b.apply_uci("z2e4"), "bad file rejected");
    check(!b.apply_uci("e2"),   "too short rejected");
    check(!b.apply_uci("e2e4x"), "bad promotion letter rejected");
    check(!b.apply_uci("a1b1"), "capturing own piece rejected");
    check(b.hash() == before && b.fen() == fen_before, "rejected moves change nothing");
}

}  // namespace

int main() {
    std::printf("board tests\n");
    test_start_position();
    test_simple_moves();
    test_transposition_same_hash();
    test_side_to_move_matters();
    test_castling_kingside();
    test_castling_queenside();
    test_rook_move_loses_one_right();
    test_capturing_rook_loses_its_right();
    test_en_passant_capture();
    test_unusable_ep_square_ignored_in_hash();
    test_usable_ep_square_in_hash();
    test_promotion();
    test_bad_input_rejected();

    std::printf("%d checks, %d failed\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
