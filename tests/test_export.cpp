// ChessTrie - tests for saving answers as CSV and JSON (src/export.h)
//
// Builds a QueryAnswer by hand, so every number in the output is known, and
// checks the exact text of both formats, the extension rules, and that a
// file really is written (and refused for an unknown extension).
//
// Build and run:  make test

#include "../src/export.h"

#include <cstdio>
#include <fstream>
#include <sstream>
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

bool contains(const std::string& s, const std::string& part) {
    return s.find(part) != std::string::npos;
}

int count_lines(const std::string& s) {
    int n = 0;
    for (char c : s) n += c == '\n';
    return n;
}

Stats make_stats(uint32_t w, uint32_t d, uint32_t b) {
    Stats s;
    s.white = w;
    s.draws = d;
    s.black = b;
    return s;
}

// "1. d4 Nf6 2. c4": 42 games by this order, 43 by any order.
QueryAnswer sample_answer() {
    QueryAnswer a;
    a.moves[0] = parse_move("d2d4");
    a.moves[1] = parse_move("g8f6");
    a.moves[2] = parse_move("c2c4");
    a.len = 3;
    a.fen = "rnbqkb1r/pppppppp/5n2/8/2PP4/8/PP2PPPP/RNBQKBNR b KQkq c3 0 1";
    a.dataset_games = 2000;
    a.array_stats = a.trie_stats = make_stats(20, 2, 20);
    a.hash_stats = make_stats(21, 2, 20);
    a.array_micros = 17.5;
    a.trie_micros = 5.25;
    a.hash_micros = 1.0;
    a.trie_next[0] = {parse_move("e7e6"), make_stats(10, 1, 8)};
    a.trie_next[1] = {parse_move("g7g6"), make_stats(4, 1, 5)};
    a.trie_count = 2;
    a.hash_next[0] = {parse_move("e7e6"), make_stats(10, 1, 8)};
    a.hash_next[1] = {parse_move("g7g6"), make_stats(5, 1, 5)};
    a.hash_count = 2;
    return a;
}

void test_format_for() {
    check(export_format_for("out.csv") == ExportFormat::CSV, ".csv");
    check(export_format_for("OUT.CSV") == ExportFormat::CSV, ".CSV (any case)");
    check(export_format_for("dir/out.json") == ExportFormat::JSON, ".json in a folder");
    check(export_format_for("out.txt") == ExportFormat::NONE, ".txt is refused");
    check(export_format_for("csv") == ExportFormat::NONE, "no dot: refused");
    check(export_format_for("") == ExportFormat::NONE, "empty name: refused");
}

void test_csv() {
    std::string csv = answer_to_csv(sample_answer());
    check(csv.rfind("position,section,structure,rank,move,games,white_wins,draws,"
                    "black_wins,white_score_pct\n", 0) == 0, "CSV header first");
    check(count_lines(csv) == 1 + 3 + 2 + 2, "header + 3 stats rows + 2 + 2 next-move rows");
    check(contains(csv, "d2d4 g8f6 c2c4,stats,array,,,42,20,2,20,50.00\n"), "array row");
    check(contains(csv, "d2d4 g8f6 c2c4,stats,hash,,,43,21,2,20,51.16\n"), "hash row");
    check(contains(csv, "d2d4 g8f6 c2c4,next,trie,1,e7e6,19,10,1,8,55.26\n"), "trie next #1");
    check(contains(csv, "d2d4 g8f6 c2c4,next,hash,2,g7g6,11,5,1,5,50.00\n"), "hash next #2");

    // Every row has the same number of fields as the header.
    std::istringstream in(csv);
    std::string line;
    bool same = true;
    while (std::getline(in, line)) {
        int commas = 0;
        for (char c : line) commas += c == ',';
        same = same && commas == 9;
    }
    check(same, "every CSV row has 10 fields");

    QueryAnswer start;
    start.dataset_games = 1;
    std::string s = answer_to_csv(start);
    check(contains(s, "\nstart,stats,trie,,,0,0,0,0,0.00\n"), "start position is named 'start'");
    check(count_lines(s) == 4, "no next moves: header + 3 rows");
}

void test_json() {
    std::string j = answer_to_json(sample_answer());
    check(j.front() == '{' && j[j.size() - 2] == '}', "JSON is one object");
    check(contains(j, "\"moves\": \"d2d4 g8f6 c2c4\""), "moves");
    check(contains(j, "\"ply\": 3"), "ply");
    check(contains(j, "\"fen\": \"rnbqkb1r/pppppppp/5n2/8/2PP4/8/PP2PPPP/RNBQKBNR b KQkq c3 0 1\""),
          "fen");
    check(contains(j, "\"trie\": {\"games\":42,\"white_wins\":20,\"draws\":2,\"black_wins\":20,"
                      "\"white_score_pct\":50.00,\"micros\":5.250}"), "trie stats + time");
    check(contains(j, "\"transposition_games\": 1"), "43 - 42 = 1 transposition game");
    check(contains(j, "{\"rank\":2,\"move\":\"g7g6\",\"games\":11"), "hash next #2");

    // Brackets and braces balance (a cheap well-formedness check; CI and
    // the manual test also load real output with a JSON parser).
    int braces = 0, brackets = 0;
    bool never_negative = true;
    for (char c : j) {
        braces += c == '{' ? 1 : c == '}' ? -1 : 0;
        brackets += c == '[' ? 1 : c == ']' ? -1 : 0;
        never_negative = never_negative && braces >= 0 && brackets >= 0;
    }
    check(braces == 0 && brackets == 0 && never_negative, "braces and brackets balance");

    QueryAnswer start;
    std::string s = answer_to_json(start);
    check(contains(s, "\"moves\": \"\"") && contains(s, "\"trie_next\": []"),
          "start position: empty moves, empty lists");
}

void test_write() {
    std::string err;
    QueryAnswer a = sample_answer();

    check(export_answer(a, "build/test_export.csv", err), "CSV file written: " + err);
    std::ifstream in("build/test_export.csv", std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    check(ss.str() == answer_to_csv(a), "file holds exactly the CSV text");

    check(export_answer(a, "build/test_export.json", err), "JSON file written: " + err);

    check(!export_answer(a, "build/test_export.txt", err), "unknown extension refused");
    check(contains(err, ".csv or .json"), "and the error says which are allowed");

    check(!export_answer(a, "build/no_such_dir/x.csv", err), "unwritable path refused");
    check(contains(err, "cannot write"), "with a clear message");
}

}  // namespace

int main() {
    std::printf("export tests\n");
    test_format_for();
    test_csv();
    test_json();
    test_write();
    std::printf("%d checks, %d failed\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
