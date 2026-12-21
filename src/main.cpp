// ChessTrie - interactive opening explorer
// =========================================
//
// Loads a dataset, builds all three structures, then answers questions:
// type a sequence of moves, and it shows how many games reached that point,
// how they ended, the most popular next moves, and how long each structure
// took to answer.
//
//   ./build/chesstrie                                   (uses games_100k.uci)
//   ./build/chesstrie --data data/processed/games_10k.uci
//   ./build/chesstrie --query "e2e4 e7e5 g1f3"         (answer once and exit)
//   ./build/chesstrie --query "e2e4 e7e5" --export answer.csv   (also save it;
//                                                         .csv or .json)
//   ./build/chesstrie --web                             (clickable board in the
//                                                         browser: localhost:8080)
//
// Moves are in UCI notation: from-square then to-square, e.g. e2e4, g1f3.
// Castling is the king's move (e1g1); promotion adds a letter (e7e8q).

#include "array_index.h"
#include "export.h"
#include "hash_index.h"
#include "memory.h"
#include "trie_index.h"
#include "web_server.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

using namespace chesstrie;
using Clock = std::chrono::steady_clock;

namespace {

const char* DEFAULT_DATA = "data/processed/games_100k.uci";

double micros_since(Clock::time_point t0) {
    return std::chrono::duration<double, std::micro>(Clock::now() - t0).count();
}

// 1234567 -> "1,234,567"
std::string with_commas(unsigned long long n) {
    std::string digits = std::to_string(n), out;
    int count = 0;
    for (size_t i = digits.size(); i-- > 0;) {
        out.insert(out.begin(), digits[i]);
        if (++count % 3 == 0 && i > 0) out.insert(out.begin(), ',');
    }
    return out;
}

std::string pct(uint32_t part, uint32_t whole) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%5.1f%%", whole ? 100.0 * part / whole : 0.0);
    return buf;
}

std::string time_text(double us) {
    char buf[32];
    if (us >= 1000.0) std::snprintf(buf, sizeof buf, "%8.2f ms", us / 1000.0);
    else              std::snprintf(buf, sizeof buf, "%8.2f us", us);
    return buf;
}

// "e2e4 e7e5 g1f3" -> "1. e2e4 e7e5 2. g1f3"
std::string numbered(const Move* moves, int len) {
    if (len == 0) return "(starting position)";
    std::string out;
    for (int i = 0; i < len; ++i) {
        if (i % 2 == 0) out += std::to_string(i / 2 + 1) + ". ";
        out += move_to_string(moves[i]) + ' ';
    }
    out.pop_back();
    return out;
}

void print_board(const Board& b) {
    static const char symbol[13] = {
        '.', 'P', 'N', 'B', 'R', 'Q', 'K', 'p', 'n', 'b', 'r', 'q', 'k'};
    for (int rank = 7; rank >= 0; --rank) {
        std::printf("    %d  ", rank + 1);
        for (int file = 0; file < 8; ++file)
            std::printf("%c ", symbol[b.piece_at(rank * 8 + file)]);
        std::printf("\n");
    }
    std::printf("       a b c d e f g h      %s to move   (UPPER = White, lower = Black)\n",
                b.white_to_move() ? "White" : "Black");
}

struct Explorer {
    ArrayIndex array;
    TrieIndex  trie;
    HashIndex  hash;
    size_t     games = 0;
    int        top_k = 5;
    QueryAnswer last;            // the most recent answer, for `export`
    bool       have_last = false;

    void print_row(const char* label, const Stats& s, double us) const {
        std::printf("  %-20s %10s   %s   %s   %s   %s\n", label,
                    with_commas(s.games()).c_str(), pct(s.white, s.games()).c_str(),
                    pct(s.draws, s.games()).c_str(), pct(s.black, s.games()).c_str(),
                    time_text(us).c_str());
    }

    void print_top(const char* title, const Continuation* top, int n, uint32_t total) const {
        std::printf("\n  %s\n", title);
        if (n == 0) {
            std::printf("    (no game continued from here)\n");
            return;
        }
        for (int i = 0; i < n; ++i) {
            const Stats& s = top[i].stats;
            std::printf("    %d. %-6s %9s games  (%s of games here)   White scores %5.1f%%\n",
                        i + 1, move_to_string(top[i].move).c_str(),
                        with_commas(s.games()).c_str(), pct(s.games(), total).c_str(),
                        s.white_score());
        }
    }

    // Prints the answer for this position and keeps it in `last`. Returns
    // false if the moves cannot be played.
    bool answer(const Move* moves, int len) {
        Board board;
        for (int i = 0; i < len; ++i) {
            if (!board.apply(moves[i])) {
                std::printf("  Move %d (%s) is not possible in that position.\n", i + 1,
                            move_to_string(moves[i]).c_str());
                return false;
            }
        }

        std::printf("\n  Position after %s\n\n", numbered(moves, len).c_str());
        print_board(board);

        auto t0 = Clock::now();
        Stats sa = array.query(moves, len);
        double ta = micros_since(t0);
        t0 = Clock::now();
        Stats st = trie.query(moves, len);
        double tt = micros_since(t0);
        t0 = Clock::now();
        Stats sh = hash.query(moves, len);
        double th = micros_since(t0);

        std::printf("\n  %-20s %10s   %6s   %6s   %6s   %11s\n", "structure", "games",
                    "White", "Draw", "Black", "query time");
        print_row("array (move order)", sa, ta);
        print_row("trie  (move order)", st, tt);
        print_row("hash  (position)", sh, th);

        if (sh.games() > st.games())
            std::printf("\n  The hash table found %s more game(s) that reached this same\n"
                        "  position through a different move order (transpositions).\n",
                        with_commas(sh.games() - st.games()).c_str());

        QueryAnswer& a = last;
        a.len = len;
        for (int i = 0; i < len; ++i) a.moves[i] = moves[i];
        a.fen = board.fen();
        a.dataset_games = games;
        a.array_stats = sa;  a.array_micros = ta;
        a.trie_stats = st;   a.trie_micros = tt;
        a.hash_stats = sh;   a.hash_micros = th;
        a.trie_count = a.hash_count = 0;
        have_last = true;

        if (sh.games() == 0) {
            std::printf("\n  No game in the dataset reached this position.\n");
            return true;
        }

        int k = top_k < 64 ? top_k : 64;
        a.trie_count = trie.top_k(moves, len, k, a.trie_next);
        print_top("Most played next moves - trie (this exact move order):", a.trie_next,
                  a.trie_count, st.games());
        a.hash_count = hash.top_k(moves, len, k, a.hash_next);
        print_top("Most played next moves - hash (this position, any move order):", a.hash_next,
                  a.hash_count, sh.games());
        std::printf("\n");
        return true;
    }

    // Saves the last answer; prints what happened.
    bool export_last(const std::string& path) const {
        if (!have_last) {
            std::printf("  Nothing to export yet: ask about a position first.\n");
            return false;
        }
        std::string err;
        if (!export_answer(last, path, err)) {
            std::printf("  export failed: %s\n", err.c_str());
            return false;
        }
        std::printf("  saved to %s\n", path.c_str());
        return true;
    }

    void print_sizes() const {
        auto mb = [](size_t bytes) { return bytes / (1024.0 * 1024.0); };
        std::printf("\n  %-8s %14s %12s\n", "index", "entries", "memory");
        std::printf("  %-8s %14s %9.1f MB   (one entry per game)\n", "array",
                    with_commas(array.entry_count()).c_str(), mb(array.memory_bytes()));
        std::printf("  %-8s %14s %9.1f MB   (one node per distinct move sequence)\n", "trie",
                    with_commas(trie.entry_count()).c_str(), mb(trie.memory_bytes()));
        std::printf("  %-8s %14s %9.1f MB   (one entry per distinct position)\n", "hash",
                    with_commas(hash.entry_count()).c_str(), mb(hash.memory_bytes()));
        std::printf("  hash table: %s slots, load factor %.2f, %zu rehashes, "
                    "longest probe run %zu\n",
                    with_commas(hash.capacity()).c_str(), hash.load_factor(),
                    hash.rehash_count(), hash.longest_cluster());
        std::printf("  process peak memory: %.1f MB\n\n", mb(peak_memory_bytes()));
    }
};

void print_help(int top_k) {
    std::printf(
        "\n  Type moves in UCI notation, separated by spaces, for example:\n"
        "      e2e4 e7e5 g1f3\n"
        "  (from-square + to-square; castling is the king's move, e.g. e1g1;\n"
        "   promotion adds a letter, e.g. e7e8q)\n\n"
        "  Commands:\n"
        "      start       statistics for the starting position\n"
        "      top N       show the N most played next moves (now %d)\n"
        "      sizes       entry counts and memory of each structure\n"
        "      export F    save the last answer to F (.csv or .json)\n"
        "      help        this text\n"
        "      quit        leave\n\n",
        top_k);
}

void usage(const char* prog) {
    std::printf("usage: %s [--data FILE.uci] [--games N] [--top K] [--query \"e2e4 e7e5 ...\"]\n"
                "             [--export FILE.csv|FILE.json]   (with --query: save the answer)\n"
                "       %s --web [--port 8080] [--web-dir web]   (browser interface)\n",
                prog, prog);
}

}  // namespace

int main(int argc, char** argv) {
    std::string data = DEFAULT_DATA, one_query, export_path;
    bool have_query = false, web = false;
    int port = 8080;
    std::string web_dir = "web";
    size_t max_games = 0;
    int top_k = 5;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if ((a == "--data" || a == "-d") && i + 1 < argc)        data = argv[++i];
        else if (a == "--games" && i + 1 < argc)                 max_games = std::strtoul(argv[++i], nullptr, 10);
        else if (a == "--top" && i + 1 < argc)                   top_k = std::atoi(argv[++i]);
        else if ((a == "--query" || a == "-q") && i + 1 < argc) { one_query = argv[++i]; have_query = true; }
        else if (a == "--export" && i + 1 < argc)                export_path = argv[++i];
        else if (a == "--web")                                   web = true;
        else if (a == "--port" && i + 1 < argc)                  port = std::atoi(argv[++i]);
        else if (a == "--web-dir" && i + 1 < argc)               web_dir = argv[++i];
        else if (a == "--help" || a == "-h") { usage(argv[0]); return 0; }
        else { usage(argv[0]); return 2; }
    }
    if (top_k < 1 || top_k > 64) {
        std::fprintf(stderr, "error: --top must be from 1 to 64\n");
        return 2;
    }
    if (port < 1 || port > 65535) {
        std::fprintf(stderr, "error: --port must be from 1 to 65535\n");
        return 2;
    }
    if (!export_path.empty()) {
        if (!have_query) {
            std::fprintf(stderr, "error: --export needs --query (at the prompt, use: export FILE)\n");
            return 2;
        }
        if (export_format_for(export_path) == ExportFormat::NONE) {
            std::fprintf(stderr, "error: --export file must end in .csv or .json\n");
            return 2;
        }
    }

    // ---- load -----------------------------------------------------------
    Vector<Game> games;
    std::string err;
    auto t0 = Clock::now();
    if (!load_games(data, games, err, max_games)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        std::fprintf(stderr,
                     "\nThe dataset is not in the repository (it is generated, not committed).\n"
                     "Create it first - see README section 4.2 - or point to a file with --data.\n"
                     "To try it straight away, use the committed sample:\n"
                     "    %s --data data/sample/games_2k.uci\n", argv[0]);
        return 1;
    }
    double load_ms = micros_since(t0) / 1000.0;

    // ---- build ----------------------------------------------------------
    Explorer ex;
    ex.games = games.size();
    ex.top_k = top_k;
    t0 = Clock::now();
    for (const Game& g : games) ex.array.insert(g);
    double array_ms = micros_since(t0) / 1000.0;
    t0 = Clock::now();
    for (const Game& g : games) ex.trie.insert(g);
    double trie_ms = micros_since(t0) / 1000.0;
    t0 = Clock::now();
    for (const Game& g : games) ex.hash.insert(g);
    double hash_ms = micros_since(t0) / 1000.0;
    games.release();

    if (web) {
        std::printf("\n  %s games loaded from %s\n", with_commas(ex.games).c_str(), data.c_str());
        std::printf("  built: array %.0f ms | trie %.0f ms | hash table %.0f ms\n", array_ms,
                    trie_ms, hash_ms);
        WebContext ctx;
        ctx.array = &ex.array;
        ctx.trie = &ex.trie;
        ctx.hash = &ex.hash;
        ctx.games = ex.games;
        ctx.data_path = data;
        ctx.build_ms[0] = array_ms;
        ctx.build_ms[1] = trie_ms;
        ctx.build_ms[2] = hash_ms;
        return run_web_server(ctx, port, web_dir);
    }

    // One slot more than allowed, so a list that is too long is reported
    // instead of being cut short without a word.
    Move moves[MAX_PLIES + 1];
    if (have_query) {
        int len = parse_move_list(one_query, moves, MAX_PLIES + 1, err);
        if (len < 0) {
            std::fprintf(stderr, "error: '%s' is not a move in UCI notation\n", err.c_str());
            return 2;
        }
        if (len > MAX_PLIES) {
            std::fprintf(stderr, "error: at most %d moves (the dataset keeps only the opening)\n",
                         MAX_PLIES);
            return 2;
        }
        if (!ex.answer(moves, len)) return 1;
        if (!export_path.empty() && !ex.export_last(export_path)) return 1;
        return 0;
    }

    std::printf("\n  ChessTrie - chess opening explorer\n");
    std::printf("  %s games loaded from %s in %.0f ms\n", with_commas(ex.games).c_str(),
                data.c_str(), load_ms);
    std::printf("  built: array %.0f ms | trie %.0f ms | hash table %.0f ms\n", array_ms,
                trie_ms, hash_ms);
    print_help(ex.top_k);

    std::string line;
    for (;;) {
        std::printf("> ");
        std::fflush(stdout);
        if (!std::getline(std::cin, line)) break;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        size_t first = line.find_first_not_of(' ');
        line = first == std::string::npos ? "" : line.substr(first);

        if (line == "quit" || line == "exit" || line == "q") break;
        if (line == "help" || line == "?") { print_help(ex.top_k); continue; }
        if (line == "sizes") { ex.print_sizes(); continue; }
        if (line == "export" || line.rfind("export ", 0) == 0) {
            size_t f = line.find_first_not_of(' ', 6);
            if (f == std::string::npos) std::printf("  usage: export FILE.csv  or  export FILE.json\n");
            else ex.export_last(line.substr(f));
            continue;
        }
        if (line.rfind("top", 0) == 0) {
            int k = std::atoi(line.c_str() + 3);
            if (k > 0 && k <= 64) {
                ex.top_k = k;
                std::printf("  showing the top %d moves\n", k);
            } else {
                std::printf("  usage: top N   (N from 1 to 64)\n");
            }
            continue;
        }
        if (line.empty()) continue;

        int len = 0;
        if (line != "start") {
            len = parse_move_list(line, moves, MAX_PLIES + 1, err);
            if (len < 0) {
                std::printf("  '%s' is not a move. Use UCI notation like e2e4 (type help).\n",
                            err.c_str());
                continue;
            }
            if (len > MAX_PLIES) {
                std::printf("  At most %d moves: the dataset keeps only the opening.\n",
                            MAX_PLIES);
                continue;
            }
        }
        ex.answer(moves, len);
    }
    return 0;
}
