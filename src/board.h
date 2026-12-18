// ChessTrie - chess board with incremental Zobrist hashing
// =========================================================
//
// The hash-table index (Data Structure 3) is keyed on *positions*, not move
// sequences. To get a position key we need to know what the board looks like
// after a sequence of moves, so this file provides the smallest board that
// can do that:
//
//   * a 64-square "mailbox" array (one byte per square),
//   * side to move, castling rights and the en passant square,
//   * a 64-bit Zobrist hash that is updated incrementally on every move.
//
// It does NOT generate or validate legal moves. The dataset scripts already
// guarantee every move in a .uci file is legal (verify_dataset.py replays
// them through python-chess), so the board only has to *apply* moves.
//
// Square numbering: a1 = 0, b1 = 1, ..., h1 = 7, a2 = 8, ..., h8 = 63.
// So file = sq % 8 and rank = sq / 8.

#ifndef CHESSTRIE_BOARD_H
#define CHESSTRIE_BOARD_H

#include <cstdint>
#include <string>

#include "move.h"

namespace chesstrie {

// Piece codes. 0 is an empty square; white pieces are 1..6, black are 7..12.
// "piece - 1" is used as the row index into the Zobrist piece table.
enum Piece : uint8_t {
    EMPTY = 0,
    W_PAWN, W_KNIGHT, W_BISHOP, W_ROOK, W_QUEEN, W_KING,
    B_PAWN, B_KNIGHT, B_BISHOP, B_ROOK, B_QUEEN, B_KING
};

// Castling rights, as bit flags.
enum Castling : uint8_t {
    WHITE_KINGSIDE  = 1,
    WHITE_QUEENSIDE = 2,
    BLACK_KINGSIDE  = 4,
    BLACK_QUEENSIDE = 8
};

constexpr int NO_SQUARE = -1;

class Board {
public:
    // Starts at the standard initial position.
    Board();

    // Resets to the standard initial position.
    void reset();

    // Applies one move in UCI notation: "e2e4", "e1g1" (castling), "e7e8q"
    // (promotion). Returns false, leaving the board unchanged, if the text is
    // malformed or there is no piece of the side to move on the from-square.
    // It does not check full legality: dataset moves are pre-validated.
    bool apply_uci(const char* move);
    bool apply_uci(const std::string& move) { return apply_uci(move.c_str()); }

    // The same, for a move already packed into 16 bits (see move.h). This is
    // what the index structures call: no text parsing on the hot path.
    bool apply(Move move);

    // The current position's 64-bit Zobrist key, kept up to date by apply_uci.
    uint64_t hash() const { return hash_; }

    // Recomputes the key from nothing, by scanning the whole board. Slow, and
    // used only by tests: at every ply it must equal hash().
    uint64_t compute_hash_from_scratch() const;

    // The position as a FEN string (pieces, side, castling, en passant).
    // The en passant square is written whenever the last move was a double
    // pawn push, which is what python-chess calls en_passant="fen". The move
    // clocks are written as "0 1": they are not tracked because they are not
    // part of a position's identity for opening statistics.
    std::string fen() const;

    Piece piece_at(int sq) const { return static_cast<Piece>(squares_[sq]); }
    bool white_to_move() const { return white_to_move_; }
    uint8_t castling_rights() const { return castling_; }
    int ep_square() const { return ep_square_; }

private:
    uint8_t  squares_[64];
    bool     white_to_move_;
    uint8_t  castling_;      // OR of Castling flags
    int      ep_square_;     // square behind a double-pushed pawn, or NO_SQUARE
    uint64_t hash_;

    // Moves a piece in or out of a square and XORs its key into the hash.
    void put(int sq, uint8_t piece);
    void clear(int sq);

    // The en passant file only counts towards the hash when a pawn of the side
    // to move stands next to the double-pushed pawn, i.e. when a capture is at
    // least pseudo-legal. This matches the Polyglot standard, so two positions
    // that differ only by an uncapturable ep square hash the same - which they
    // should, because they are the same position for practical purposes.
    uint64_t ep_key() const;
};

// Parses "e4" style square names. Returns NO_SQUARE on bad input.
int parse_square(char file, char rank);

}  // namespace chesstrie

#endif  // CHESSTRIE_BOARD_H
