// ChessTrie - games, statistics and shared helpers
// =================================================
//
// Types shared by all three index structures:
//
//   Game          one game: its result and its first (up to 32) moves
//   Stats         how many games reached a point, split by result
//   Continuation  one candidate next move and its Stats
//   TopK          picks the K most-played continuations with a small heap
//
// and the loader that reads a .uci dataset file into a Vector<Game>.

#ifndef CHESSTRIE_GAME_H
#define CHESSTRIE_GAME_H

#include <cstdint>
#include <string>

#include "move.h"
#include "vector.h"

namespace chesstrie {

// The dataset keeps the first 30 plies of each game (the opening phase). A
// little headroom is left; longer lines are cut to this length on load.
constexpr int MAX_PLIES = 32;

enum Result : uint8_t { WHITE_WIN = 0, DRAW = 1, BLACK_WIN = 2 };

struct Game {
    uint8_t result = DRAW;        // Result
    uint8_t length = 0;           // number of moves stored
    Move    moves[MAX_PLIES] = {};
};

// Win / draw / loss counters, from White's point of view.
struct Stats {
    uint32_t white = 0;
    uint32_t draws = 0;
    uint32_t black = 0;

    uint32_t games() const { return white + draws + black; }

    void add(uint8_t result) {
        if (result == WHITE_WIN)  ++white;
        else if (result == DRAW)  ++draws;
        else                      ++black;
    }
    void add(const Stats& o) {
        white += o.white;
        draws += o.draws;
        black += o.black;
    }
    // White's score in percent: a win is 1 point, a draw 1/2.
    double white_score() const {
        uint32_t n = games();
        return n ? 100.0 * (white + 0.5 * draws) / n : 0.0;
    }
    bool operator==(const Stats& o) const {
        return white == o.white && draws == o.draws && black == o.black;
    }
    bool operator!=(const Stats& o) const { return !(*this == o); }
};

struct Continuation {
    Move  move = NO_MOVE;
    Stats stats;
};

// Keeps the K continuations with the most games, using a binary min-heap of
// size K: the root is the weakest of the current best K, so each new
// candidate is compared with the root and, if better, replaces it and sinks
// down. Feeding B candidates costs O(B log K) instead of O(B log B) for a
// full sort - and K is usually tiny (5) while B can be 20+.
//
// Ties on game count are broken by the move code, so every structure returns
// exactly the same order for the same candidates.
class TopK {
public:
    TopK(Continuation* out, int k) : heap_(out), k_(k) {}

    void offer(const Continuation& c) {
        if (k_ <= 0) return;
        if (size_ < k_) {
            heap_[size_] = c;
            sift_up(size_++);
        } else if (better(c, heap_[0])) {
            heap_[0] = c;
            sift_down(0);
        }
    }

    // Sorts the kept items best-first in place and returns how many there are.
    int finish() {
        int n = size_;
        // Heap sort: repeatedly move the weakest to the end.
        while (size_ > 1) {
            Continuation tmp = heap_[0];
            heap_[0] = heap_[size_ - 1];
            heap_[size_ - 1] = tmp;
            --size_;
            sift_down(0);
        }
        size_ = 0;
        return n;
    }

    static bool better(const Continuation& a, const Continuation& b) {
        if (a.stats.games() != b.stats.games()) return a.stats.games() > b.stats.games();
        return a.move < b.move;
    }

private:
    Continuation* heap_;
    int k_;
    int size_ = 0;

    // Min-heap on "better": the parent is never better than its children.
    void sift_up(int i) {
        while (i > 0) {
            int parent = (i - 1) / 2;
            if (!better(heap_[parent], heap_[i])) break;
            Continuation tmp = heap_[parent];
            heap_[parent] = heap_[i];
            heap_[i] = tmp;
            i = parent;
        }
    }
    void sift_down(int i) {
        for (;;) {
            int l = 2 * i + 1, r = l + 1, worst = i;
            if (l < size_ && better(heap_[worst], heap_[l])) worst = l;
            if (r < size_ && better(heap_[worst], heap_[r])) worst = r;
            if (worst == i) break;
            Continuation tmp = heap_[worst];
            heap_[worst] = heap_[i];
            heap_[i] = tmp;
            i = worst;
        }
    }
};

// Reads a .uci file ("W e2e4 e7e5 ..." per line). Returns false and fills
// `error` if the file cannot be opened or a line is malformed. If max_games
// is non-zero, stops after that many games.
bool load_games(const std::string& path, Vector<Game>& out, std::string& error,
                size_t max_games = 0);

// Parses a line of space-separated UCI moves into `moves`. Returns the number
// of moves, or -1 if a token is not a move (its text goes into `bad_token`).
int parse_move_list(const std::string& text, Move* moves, int max_moves,
                    std::string& bad_token);

}  // namespace chesstrie

#endif  // CHESSTRIE_GAME_H
