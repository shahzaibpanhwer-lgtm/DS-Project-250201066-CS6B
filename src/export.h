// ChessTrie - saving a query's answer to a file
// ==============================================
//
// The explorer prints its answers for a person to read. To keep an answer
// (for a report, a spreadsheet, or another program) it can also be saved:
//
//   ./build/chesstrie --query "e2e4 e7e5" --export answer.csv
//   ./build/chesstrie --query "e2e4 e7e5" --export answer.json
//
// or, at the interactive prompt, `export answer.csv` saves the last answer.
// The format follows the file extension (.csv or .json).
//
// CSV: one row per fact, so it opens directly in a spreadsheet:
//
//   position,section,structure,rank,move,games,white_wins,draws,black_wins,white_score_pct
//   e2e4 e7e5,stats,array,,,518,274,6,238,53.47
//   e2e4 e7e5,next,trie,1,g1f3,283,...
//
// JSON: one object with the position (moves, ply, FEN), each structure's
// statistics and query time, and both next-move lists.

#ifndef CHESSTRIE_EXPORT_H
#define CHESSTRIE_EXPORT_H

#include <string>

#include "game.h"

namespace chesstrie {

// Everything the explorer knows about one answered position.
struct QueryAnswer {
    Move   moves[MAX_PLIES] = {};
    int    len = 0;
    std::string fen;
    size_t dataset_games = 0;

    Stats  array_stats, trie_stats, hash_stats;
    double array_micros = 0, trie_micros = 0, hash_micros = 0;

    Continuation trie_next[64];
    Continuation hash_next[64];
    int    trie_count = 0, hash_count = 0;
};

enum class ExportFormat { NONE, CSV, JSON };

// ".csv" -> CSV, ".json" -> JSON (case-insensitive), anything else -> NONE.
ExportFormat export_format_for(const std::string& path);

std::string answer_to_csv(const QueryAnswer& a);
std::string answer_to_json(const QueryAnswer& a);

// Writes the answer to `path` in the format its extension names. Returns
// false and fills `error` if the extension is unknown or the file cannot be
// written.
bool export_answer(const QueryAnswer& a, const std::string& path, std::string& error);

}  // namespace chesstrie

#endif  // CHESSTRIE_EXPORT_H
