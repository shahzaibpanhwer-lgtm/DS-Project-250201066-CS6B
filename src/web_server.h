// ChessTrie - web interface server
// =================================
//
// `./build/chesstrie --web` starts a small HTTP server on this computer
// (http://localhost:8080 by default). The browser shows a clickable chess
// board (the files in web/); every time a move is played, the page asks this
// server, and the server answers from the SAME three C++ structures the
// command-line explorer uses. The browser only draws: no chess or
// statistics logic runs in JavaScript.
//
// API (all answers are JSON):
//   GET /api/info                    dataset and structure sizes
//   GET /api/query?moves=e2e4,e7e5   board + statistics + next moves
//
// Only the loopback address (127.0.0.1) is used, so the server cannot be
// reached from other computers on the network.

#ifndef CHESSTRIE_WEB_SERVER_H
#define CHESSTRIE_WEB_SERVER_H

#include <string>

#include "array_index.h"
#include "hash_index.h"
#include "trie_index.h"

namespace chesstrie {

struct WebContext {
    const ArrayIndex* array = nullptr;
    const TrieIndex*  trie = nullptr;
    const HashIndex*  hash = nullptr;
    size_t      games = 0;
    std::string data_path;
    double      build_ms[3] = {0, 0, 0};   // array, trie, hash
};

// Serves until the process is stopped (Ctrl+C). Returns non-zero if the
// server could not start (e.g. the port is already in use).
int run_web_server(const WebContext& ctx, int port, const std::string& web_dir);

}  // namespace chesstrie

#endif  // CHESSTRIE_WEB_SERVER_H
