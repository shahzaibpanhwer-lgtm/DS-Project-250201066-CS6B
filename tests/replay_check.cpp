// ChessTrie - replay a whole .uci dataset through the C++ board
//
// Two modes:
//
//   replay_check FILE
//       Replays every game. At every ply it checks that the incremental
//       Zobrist key equals a from-scratch recomputation, then reports how
//       many distinct positions the file contains. That number must match
//       the "distinct positions" figure from verify_dataset.py, which uses
//       python-chess's own Polyglot hashing. If it does, the C++ board and
//       the Python reference agree on which positions are the same.
//
//   replay_check FILE --fen [MAX_GAMES]
//       Prints the FEN after every ply, one per line, for
//       data_scripts/check_board.py to diff against python-chess.
//
// This is a test tool, not part of the benchmarked index, so it is free to
// use std::vector and std::sort for counting.

#include "../src/board.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using chesstrie::Board;

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s FILE.uci [--fen [MAX_GAMES]]\n", argv[0]);
        return 2;
    }
    const bool fen_mode = argc >= 3 && std::strcmp(argv[2], "--fen") == 0;
    const long max_games = (fen_mode && argc >= 4) ? std::atol(argv[3]) : 0;

    std::ifstream in(argv[1]);
    if (!in) {
        std::fprintf(stderr, "cannot open %s\n", argv[1]);
        return 2;
    }

    std::vector<uint64_t> keys;
    long games = 0, plies = 0, drift = 0, rejected = 0;
    std::string line, move;
    Board board;

    while (std::getline(in, line)) {
        if (line.empty()) continue;
        if (max_games && games >= max_games) break;
        ++games;
        board.reset();

        std::istringstream tokens(line);
        tokens >> move;  // result code (W / D / B)
        while (tokens >> move) {
            if (!board.apply_uci(move)) {
                ++rejected;
                std::fprintf(stderr, "game %ld: move %s rejected\n", games, move.c_str());
                break;
            }
            ++plies;
            if (board.hash() != board.compute_hash_from_scratch()) ++drift;
            if (fen_mode) {
                std::printf("%s\n", board.fen().c_str());
            } else {
                keys.push_back(board.hash());
            }
        }
        if (fen_mode) std::printf("\n");   // blank line between games
    }

    if (fen_mode) return (drift || rejected) ? 1 : 0;

    std::sort(keys.begin(), keys.end());
    long distinct = std::unique(keys.begin(), keys.end()) - keys.begin();

    std::printf("games              : %ld\n", games);
    std::printf("positions reached  : %ld\n", plies);
    std::printf("distinct positions : %ld\n", distinct);
    std::printf("rejected moves     : %ld\n", rejected);
    std::printf("hash drift         : %ld  (incremental != from-scratch)\n", drift);
    std::printf("%s\n", (drift == 0 && rejected == 0) ? "PASS" : "FAIL");
    return (drift == 0 && rejected == 0) ? 0 : 1;
}
