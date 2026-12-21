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
// A bad query (not a move, an impossible move, more than MAX_PLIES moves)
// is answered with status 400 and {"ok":false,"error":"..."}.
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

// Limits on what a request may contain. Anything over them is refused with a
// 4xx status and a short explanation instead of being cut or guessed at.
constexpr size_t MAX_REQUEST_BYTES = 8192;   // request line + headers
constexpr size_t MAX_TARGET_BYTES  = 1024;   // the "/path?query" part
constexpr int    RECV_TIMEOUT_SECS = 5;      // a silent client is dropped

struct HttpResponse {
    int         status = 200;
    std::string content_type = "text/plain";
    std::string body;
};

// The whole of one request's handling, minus the socket: takes the raw
// request text, returns the response. Split out so tests can call it
// directly (tests/test_web.cpp) without opening a port. `truncated` says the
// client sent more than MAX_REQUEST_BYTES before the end of its headers.
HttpResponse handle_request(const std::string& raw, bool truncated, const WebContext& ctx,
                            const std::string& web_dir);

// Serves until the process is stopped (Ctrl+C). Returns non-zero if the
// server could not start (e.g. the port is already in use).
int run_web_server(const WebContext& ctx, int port, const std::string& web_dir);

}  // namespace chesstrie

#endif  // CHESSTRIE_WEB_SERVER_H
