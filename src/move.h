// ChessTrie - compact move encoding
// ==================================
//
// Every structure stores moves, millions of them, so a move is packed into
// 16 bits instead of being kept as a 4-5 character string:
//
//     bits  0-5   from-square  (0..63, a1 = 0)
//     bits  6-11  to-square    (0..63)
//     bits 12-14  promotion    (0 none, 1 knight, 2 bishop, 3 rook, 4 queen)
//
// The value 0 would mean "a1 to a1", which is never a real move, so 0 is
// used as "no move".

#ifndef CHESSTRIE_MOVE_H
#define CHESSTRIE_MOVE_H

#include <cstdint>
#include <string>

namespace chesstrie {

using Move = uint16_t;
constexpr Move NO_MOVE = 0;

inline int move_from(Move m)  { return m & 63; }
inline int move_to(Move m)    { return (m >> 6) & 63; }
inline int move_promo(Move m) { return (m >> 12) & 7; }

inline Move make_move(int from, int to, int promo) {
    return static_cast<Move>(from | (to << 6) | (promo << 12));
}

// "e2e4" / "e7e8q" -> Move. Returns NO_MOVE if the text is not a move.
inline Move parse_move(const char* s) {
    if (!s || !s[0] || !s[1] || !s[2] || !s[3]) return NO_MOVE;
    if (s[0] < 'a' || s[0] > 'h' || s[1] < '1' || s[1] > '8' ||
        s[2] < 'a' || s[2] > 'h' || s[3] < '1' || s[3] > '8')
        return NO_MOVE;
    int from = (s[1] - '1') * 8 + (s[0] - 'a');
    int to   = (s[3] - '1') * 8 + (s[2] - 'a');
    if (from == to) return NO_MOVE;
    int promo = 0;
    switch (s[4]) {
        case '\0': promo = 0; break;
        case 'n':  promo = 1; break;
        case 'b':  promo = 2; break;
        case 'r':  promo = 3; break;
        case 'q':  promo = 4; break;
        default:   return NO_MOVE;
    }
    if (promo && s[5] != '\0') return NO_MOVE;
    return make_move(from, to, promo);
}

inline Move parse_move(const std::string& s) { return parse_move(s.c_str()); }

// Move -> "e2e4" / "e7e8q".
inline std::string move_to_string(Move m) {
    if (m == NO_MOVE) return "(none)";
    static const char promo_letter[5] = {'\0', 'n', 'b', 'r', 'q'};
    std::string out;
    out += char('a' + move_from(m) % 8);
    out += char('1' + move_from(m) / 8);
    out += char('a' + move_to(m) % 8);
    out += char('1' + move_to(m) / 8);
    if (move_promo(m)) out += promo_letter[move_promo(m)];
    return out;
}

}  // namespace chesstrie

#endif  // CHESSTRIE_MOVE_H
