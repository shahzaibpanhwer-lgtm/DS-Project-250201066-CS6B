// ChessTrie - saving a query's answer to a file (see export.h)

#include "export.h"

#include <cstdio>
#include <fstream>

namespace chesstrie {

namespace {

std::string moves_text(const QueryAnswer& a) {
    std::string out;
    for (int i = 0; i < a.len; ++i) {
        if (i) out += ' ';
        out += move_to_string(a.moves[i]);
    }
    return out;
}

std::string fixed2(double x) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.2f", x);
    return buf;
}

std::string fixed3(double x) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.3f", x);
    return buf;
}

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

bool ends_with(const std::string& s, const std::string& tail) {
    return s.size() >= tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0;
}

// ---- CSV -----------------------------------------------------------------

std::string csv_row(const std::string& position, const char* section, const char* structure,
                    const std::string& rank, const std::string& move, const Stats& s) {
    return position + ',' + section + ',' + structure + ',' + rank + ',' + move + ',' +
           std::to_string(s.games()) + ',' + std::to_string(s.white) + ',' +
           std::to_string(s.draws) + ',' + std::to_string(s.black) + ',' +
           fixed2(s.white_score()) + '\n';
}

// ---- JSON ----------------------------------------------------------------

std::string json_stats(const Stats& s) {
    return "\"games\":" + std::to_string(s.games()) + ",\"white_wins\":" + std::to_string(s.white) +
           ",\"draws\":" + std::to_string(s.draws) + ",\"black_wins\":" + std::to_string(s.black) +
           ",\"white_score_pct\":" + fixed2(s.white_score());
}

std::string json_next(const Continuation* next, int n) {
    std::string out = "[";
    for (int i = 0; i < n; ++i) {
        if (i) out += ',';
        out += "\n    {\"rank\":" + std::to_string(i + 1) + ",\"move\":\"" +
               move_to_string(next[i].move) + "\"," + json_stats(next[i].stats) + "}";
    }
    return out + (n ? "\n  ]" : "]");
}

}  // namespace

ExportFormat export_format_for(const std::string& path) {
    std::string p = lower(path);
    if (ends_with(p, ".csv")) return ExportFormat::CSV;
    if (ends_with(p, ".json")) return ExportFormat::JSON;
    return ExportFormat::NONE;
}

std::string answer_to_csv(const QueryAnswer& a) {
    // Moves never contain commas or quotes, so no field needs quoting; the
    // starting position is written as the word "start" so the field is never
    // empty.
    std::string pos = a.len ? moves_text(a) : "start";
    std::string out =
        "position,section,structure,rank,move,games,white_wins,draws,black_wins,white_score_pct\n";
    out += csv_row(pos, "stats", "array", "", "", a.array_stats);
    out += csv_row(pos, "stats", "trie", "", "", a.trie_stats);
    out += csv_row(pos, "stats", "hash", "", "", a.hash_stats);
    for (int i = 0; i < a.trie_count; ++i)
        out += csv_row(pos, "next", "trie", std::to_string(i + 1),
                       move_to_string(a.trie_next[i].move), a.trie_next[i].stats);
    for (int i = 0; i < a.hash_count; ++i)
        out += csv_row(pos, "next", "hash", std::to_string(i + 1),
                       move_to_string(a.hash_next[i].move), a.hash_next[i].stats);
    return out;
}

std::string answer_to_json(const QueryAnswer& a) {
    // The FEN and move text use only letters, digits, '/', '-' and spaces,
    // so nothing in this document needs escaping.
    uint32_t extra = a.hash_stats.games() > a.trie_stats.games()
                         ? a.hash_stats.games() - a.trie_stats.games() : 0;
    std::string out = "{\n";
    out += "  \"moves\": \"" + moves_text(a) + "\",\n";
    out += "  \"ply\": " + std::to_string(a.len) + ",\n";
    out += "  \"fen\": \"" + a.fen + "\",\n";
    out += "  \"dataset_games\": " + std::to_string(a.dataset_games) + ",\n";
    out += "  \"stats\": {\n";
    out += "    \"array\": {" + json_stats(a.array_stats) + ",\"micros\":" + fixed3(a.array_micros) + "},\n";
    out += "    \"trie\": {"  + json_stats(a.trie_stats)  + ",\"micros\":" + fixed3(a.trie_micros)  + "},\n";
    out += "    \"hash\": {"  + json_stats(a.hash_stats)  + ",\"micros\":" + fixed3(a.hash_micros)  + "}\n";
    out += "  },\n";
    out += "  \"transposition_games\": " + std::to_string(extra) + ",\n";
    out += "  \"trie_next\": " + json_next(a.trie_next, a.trie_count) + ",\n";
    out += "  \"hash_next\": " + json_next(a.hash_next, a.hash_count) + "\n";
    out += "}\n";
    return out;
}

bool export_answer(const QueryAnswer& a, const std::string& path, std::string& error) {
    ExportFormat f = export_format_for(path);
    if (f == ExportFormat::NONE) {
        error = "'" + path + "': the file name must end in .csv or .json";
        return false;
    }
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        error = "cannot write " + path;
        return false;
    }
    out << (f == ExportFormat::CSV ? answer_to_csv(a) : answer_to_json(a));
    if (!out) {
        error = "error while writing " + path;
        return false;
    }
    return true;
}

}  // namespace chesstrie
