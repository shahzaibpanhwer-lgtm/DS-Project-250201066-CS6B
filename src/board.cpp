// ChessTrie - chess board with incremental Zobrist hashing
// See board.h for the design notes.

#include "board.h"

namespace chesstrie {

// --------------------------------------------------------------------------
// Zobrist keys
// --------------------------------------------------------------------------
//
// Zobrist hashing gives every (piece, square) pair a fixed random 64-bit
// number. A position's key is the XOR of the numbers for every piece on the
// board, plus numbers for side to move, castling rights and en passant file.
//
// Because XOR undoes itself (x ^ k ^ k == x), a move only has to XOR out the
// piece on its old square and XOR it in on its new square: O(1) per move
// instead of rescanning all 64 squares.
//
// The random numbers come from SplitMix64 with a fixed seed, so the keys are
// the same on every run and every machine.

namespace {

struct ZobristKeys {
    uint64_t piece[12][64];   // [piece - 1][square]
    uint64_t castling[16];    // one key per combination of the 4 rights
    uint64_t ep_file[8];
    uint64_t black_to_move;

    ZobristKeys() {
        uint64_t state = 0x43484553535452ULL;  // fixed seed ("CHESSTR")
        auto next = [&state]() {
            // SplitMix64: a small, well-tested 64-bit generator.
            uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
            return z ^ (z >> 31);
        };
        for (auto& row : piece)
            for (auto& k : row) k = next();
        // Each castling *right* gets its own key, and a set of rights is the
        // XOR of its members, so the 16 table entries stay consistent.
        uint64_t right_key[4];
        for (auto& k : right_key) k = next();
        for (int mask = 0; mask < 16; ++mask) {
            castling[mask] = 0;
            for (int bit = 0; bit < 4; ++bit)
                if (mask & (1 << bit)) castling[mask] ^= right_key[bit];
        }
        for (auto& k : ep_file) k = next();
        black_to_move = next();
    }
};

const ZobristKeys& keys() {
    static const ZobristKeys k;  // built once, on first use
    return k;
}

bool is_white(uint8_t p) { return p >= W_PAWN && p <= W_KING; }
bool is_black(uint8_t p) { return p >= B_PAWN && p <= B_KING; }

// Squares whose piece moving (or being captured) removes a castling right.
// For example, anything touching h1 means the white kingside rook has moved
// or been taken, so white can no longer castle kingside.
uint8_t rights_lost_by_touching(int sq) {
    switch (sq) {
        case 0:  return WHITE_QUEENSIDE;                   // a1
        case 4:  return WHITE_KINGSIDE | WHITE_QUEENSIDE;  // e1
        case 7:  return WHITE_KINGSIDE;                    // h1
        case 56: return BLACK_QUEENSIDE;                   // a8
        case 60: return BLACK_KINGSIDE | BLACK_QUEENSIDE;  // e8
        case 63: return BLACK_KINGSIDE;                    // h8
        default: return 0;
    }
}

}  // namespace

int parse_square(char file, char rank) {
    if (file < 'a' || file > 'h' || rank < '1' || rank > '8') return NO_SQUARE;
    return (rank - '1') * 8 + (file - 'a');
}

// --------------------------------------------------------------------------
// Board
// --------------------------------------------------------------------------

Board::Board() { reset(); }

void Board::reset() {
    static const uint8_t back_rank[8] = {
        W_ROOK, W_KNIGHT, W_BISHOP, W_QUEEN, W_KING, W_BISHOP, W_KNIGHT, W_ROOK};

    for (auto& s : squares_) s = EMPTY;
    hash_ = 0;
    for (int f = 0; f < 8; ++f) {
        put(f, back_rank[f]);                  // rank 1
        put(8 + f, W_PAWN);                    // rank 2
        put(48 + f, B_PAWN);                   // rank 7
        put(56 + f, back_rank[f] + 6);         // rank 8 (black = white + 6)
    }
    white_to_move_ = true;
    castling_ = WHITE_KINGSIDE | WHITE_QUEENSIDE | BLACK_KINGSIDE | BLACK_QUEENSIDE;
    ep_square_ = NO_SQUARE;
    hash_ ^= keys().castling[castling_];
}

void Board::put(int sq, uint8_t piece) {
    squares_[sq] = piece;
    hash_ ^= keys().piece[piece - 1][sq];
}

void Board::clear(int sq) {
    uint8_t piece = squares_[sq];
    if (piece == EMPTY) return;
    hash_ ^= keys().piece[piece - 1][sq];
    squares_[sq] = EMPTY;
}

uint64_t Board::ep_key() const {
    if (ep_square_ == NO_SQUARE) return 0;
    // The capturing pawn would stand on the rank of the pushed pawn, which is
    // one rank "behind" the ep square from the mover's point of view.
    int pawn_rank_sq = white_to_move_ ? ep_square_ - 8 : ep_square_ + 8;
    uint8_t own_pawn = white_to_move_ ? W_PAWN : B_PAWN;
    int file = ep_square_ % 8;
    bool can_capture =
        (file > 0 && squares_[pawn_rank_sq - 1] == own_pawn) ||
        (file < 7 && squares_[pawn_rank_sq + 1] == own_pawn);
    return can_capture ? keys().ep_file[file] : 0;
}

bool Board::apply_uci(const char* m) {
    // ---- parse --------------------------------------------------------
    if (!m || !m[0] || !m[1] || !m[2] || !m[3]) return false;
    int from = parse_square(m[0], m[1]);
    int to   = parse_square(m[2], m[3]);
    if (from == NO_SQUARE || to == NO_SQUARE || from == to) return false;

    char promo = m[4];
    if (promo != '\0' && promo != 'q' && promo != 'r' && promo != 'b' && promo != 'n')
        return false;
    if (promo != '\0' && m[5] != '\0') return false;

    uint8_t piece = squares_[from];
    if (piece == EMPTY) return false;
    if (white_to_move_ ? !is_white(piece) : !is_black(piece)) return false;
    uint8_t target = squares_[to];
    if (target != EMPTY && (is_white(target) == is_white(piece))) return false;

    // ---- take the old side-state out of the hash ----------------------
    hash_ ^= keys().castling[castling_];
    hash_ ^= ep_key();

    bool is_pawn = (piece == W_PAWN || piece == B_PAWN);
    bool is_king = (piece == W_KING || piece == B_KING);
    int  file_delta = (to % 8) - (from % 8);

    // ---- special captures and moves -----------------------------------
    // En passant: a pawn moves diagonally onto the (empty) ep square, and the
    // pawn it captures is beside it, not on the target square.
    if (is_pawn && to == ep_square_ && target == EMPTY && file_delta != 0) {
        clear(white_to_move_ ? to - 8 : to + 8);
    }

    // Castling: UCI writes it as the king moving two files ("e1g1"), so the
    // rook has to be moved as well.
    if (is_king && (file_delta == 2 || file_delta == -2)) {
        int rank_base = from - (from % 8);
        int rook_from = file_delta > 0 ? rank_base + 7 : rank_base + 0;
        int rook_to   = file_delta > 0 ? rank_base + 5 : rank_base + 3;
        uint8_t rook = squares_[rook_from];
        clear(rook_from);
        put(rook_to, rook);
    }

    // ---- the move itself ----------------------------------------------
    clear(to);        // ordinary capture (no-op if the square is empty)
    clear(from);
    if (promo != '\0') {
        uint8_t base = white_to_move_ ? 0 : 6;
        switch (promo) {
            case 'q': piece = base + W_QUEEN;  break;
            case 'r': piece = base + W_ROOK;   break;
            case 'b': piece = base + W_BISHOP; break;
            case 'n': piece = base + W_KNIGHT; break;
        }
    }
    put(to, piece);

    // ---- new side-state -----------------------------------------------
    castling_ &= ~(rights_lost_by_touching(from) | rights_lost_by_touching(to));

    ep_square_ = NO_SQUARE;
    if (is_pawn && (to - from == 16 || from - to == 16))
        ep_square_ = (from + to) / 2;   // the square the pawn jumped over

    white_to_move_ = !white_to_move_;
    hash_ ^= keys().black_to_move;

    // ep_key() looks at the *new* side to move, so it is added last.
    hash_ ^= keys().castling[castling_];
    hash_ ^= ep_key();
    return true;
}

uint64_t Board::compute_hash_from_scratch() const {
    uint64_t h = 0;
    for (int sq = 0; sq < 64; ++sq)
        if (squares_[sq] != EMPTY) h ^= keys().piece[squares_[sq] - 1][sq];
    h ^= keys().castling[castling_];
    h ^= ep_key();
    if (!white_to_move_) h ^= keys().black_to_move;
    return h;
}

std::string Board::fen() const {
    static const char symbol[13] = {
        '.', 'P', 'N', 'B', 'R', 'Q', 'K', 'p', 'n', 'b', 'r', 'q', 'k'};
    std::string out;
    for (int rank = 7; rank >= 0; --rank) {
        int empty_run = 0;
        for (int file = 0; file < 8; ++file) {
            uint8_t p = squares_[rank * 8 + file];
            if (p == EMPTY) { ++empty_run; continue; }
            if (empty_run) { out += char('0' + empty_run); empty_run = 0; }
            out += symbol[p];
        }
        if (empty_run) out += char('0' + empty_run);
        if (rank) out += '/';
    }
    out += white_to_move_ ? " w " : " b ";
    if (castling_ == 0) {
        out += '-';
    } else {
        if (castling_ & WHITE_KINGSIDE)  out += 'K';
        if (castling_ & WHITE_QUEENSIDE) out += 'Q';
        if (castling_ & BLACK_KINGSIDE)  out += 'k';
        if (castling_ & BLACK_QUEENSIDE) out += 'q';
    }
    out += ' ';
    if (ep_square_ == NO_SQUARE) {
        out += '-';
    } else {
        out += char('a' + ep_square_ % 8);
        out += char('1' + ep_square_ / 8);
    }
    out += " 0 1";
    return out;
}

}  // namespace chesstrie
