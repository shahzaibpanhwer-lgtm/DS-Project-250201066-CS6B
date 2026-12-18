// ChessTrie - dataset loading
//
// File reading uses the standard library (std::ifstream), which the brief
// allows for auxiliary I/O. The games themselves go into the hand-written
// Vector<Game>.

#include "game.h"

#include <fstream>

namespace chesstrie {

namespace {

// Splits `text` at spaces/tabs, calling fn(token_start, token_length).
template <typename Fn>
void for_each_token(const std::string& text, Fn fn) {
    size_t i = 0, n = text.size();
    while (i < n) {
        while (i < n && (text[i] == ' ' || text[i] == '\t' || text[i] == '\r')) ++i;
        size_t start = i;
        while (i < n && text[i] != ' ' && text[i] != '\t' && text[i] != '\r') ++i;
        if (i > start && !fn(start, i - start)) return;
    }
}

}  // namespace

int parse_move_list(const std::string& text, Move* moves, int max_moves,
                    std::string& bad_token) {
    int count = 0;
    bool ok = true;
    for_each_token(text, [&](size_t start, size_t len) {
        std::string token = text.substr(start, len);
        Move m = parse_move(token);
        if (m == NO_MOVE) {
            bad_token = token;
            ok = false;
            return false;
        }
        if (count < max_moves) moves[count++] = m;
        return true;
    });
    return ok ? count : -1;
}

bool load_games(const std::string& path, Vector<Game>& out, std::string& error,
                size_t max_games) {
    std::ifstream in(path);
    if (!in) {
        error = "cannot open " + path;
        return false;
    }

    std::string line;
    size_t line_no = 0;
    while (std::getline(in, line)) {
        ++line_no;
        if (max_games && out.size() >= max_games) break;

        Game g;
        bool first = true, bad = false;
        for_each_token(line, [&](size_t start, size_t len) {
            if (first) {
                first = false;
                char r = line[start];
                if (len != 1 || (r != 'W' && r != 'D' && r != 'B')) {
                    bad = true;
                    return false;
                }
                g.result = r == 'W' ? WHITE_WIN : r == 'D' ? DRAW : BLACK_WIN;
                return true;
            }
            if (g.length == MAX_PLIES) return false;   // cut long games
            Move m = parse_move(line.substr(start, len));
            if (m == NO_MOVE) {
                bad = true;
                return false;
            }
            g.moves[g.length++] = m;
            return true;
        });
        if (first) continue;   // blank line
        if (bad) {
            error = path + ": line " + std::to_string(line_no) + " is not a valid game";
            return false;
        }
        out.push_back(g);
    }
    return true;
}

}  // namespace chesstrie
