// ChessTrie - tests for the web server's request handling
//
// Calls handle_request() directly with raw request text, so no port is
// opened: every answer, good or bad, can be checked exactly. Covers the
// API's normal answers and every way a request is refused - malformed
// request lines, other methods, oversized requests and URLs, characters
// that cannot be in a move list, too many moves, impossible moves, and
// paths outside the fixed list of static files.
//
// Build and run:  make test   (run from the project folder: it serves web/)

#include "../src/web_server.h"

#include <cstdio>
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

Game make_game(Result r, const std::string& moves) {
    Game g;
    g.result = r;
    std::string bad;
    g.length = static_cast<uint8_t>(parse_move_list(moves, g.moves, MAX_PLIES, bad));
    return g;
}

struct Fixture {
    ArrayIndex array;
    TrieIndex trie;
    HashIndex hash;
    WebContext ctx;

    Fixture() {
        const Game games[] = {
            make_game(WHITE_WIN, "e2e4 e7e5 g1f3"),
            make_game(BLACK_WIN, "e2e4 c7c5"),
            make_game(DRAW, "d2d4 g8f6 c2c4"),
            make_game(WHITE_WIN, "c2c4 g8f6 d2d4"),
        };
        for (const Game& g : games) {
            array.insert(g);
            trie.insert(g);
            hash.insert(g);
        }
        ctx.array = &array;
        ctx.trie = &trie;
        ctx.hash = &hash;
        ctx.games = 4;
        ctx.data_path = "test \"games\"";   // a quote, to check JSON escaping
    }

    HttpResponse get(const std::string& target) const {
        return handle_request("GET " + target + " HTTP/1.1\r\nHost: localhost\r\n\r\n", false, ctx,
                              "web");
    }
};

void test_api_ok(const Fixture& f) {
    HttpResponse r = f.get("/api/info");
    check(r.status == 200 && r.content_type == "application/json", "info: 200 JSON");
    check(contains(r.body, "\"games\":4"), "info: game count");
    check(contains(r.body, "\"data\":\"test \\\"games\\\"\""), "info: quote in the path is escaped");

    r = f.get("/api/query?moves=");
    check(r.status == 200 && contains(r.body, "\"ok\":true") && contains(r.body, "\"ply\":0"),
          "query: empty list = start position");

    r = f.get("/api/query");
    check(r.status == 200 && contains(r.body, "\"ply\":0"), "query: no moves parameter = start");

    r = f.get("/api/query?moves=e2e4,e7e5");
    check(r.status == 200 && contains(r.body, "\"ply\":2"), "query: two moves");
    check(contains(r.body, "\"trie_next\":[{\"move\":\"g1f3\""), "query: next move listed");

    r = f.get("/api/query?moves=e2e4%2Ce7e5");
    check(r.status == 200 && contains(r.body, "\"ply\":2"), "query: %2C works as a comma");

    r = f.get("/api/query?k=3&moves=d2d4,g8f6,c2c4");
    check(r.status == 200 && contains(r.body, "{\"name\":\"hash\",\"games\":2"),
          "query: transposition counted, other parameters ignored");

    // Exactly MAX_PLIES moves is allowed (knights out and back).
    std::string list;
    for (int i = 0; i < MAX_PLIES; ++i) {
        if (i) list += ',';
        list += (i % 4 == 0 ? "g1f3" : i % 4 == 1 ? "g8f6" : i % 4 == 2 ? "f3g1" : "f6g8");
    }
    r = f.get("/api/query?moves=" + list);
    check(r.status == 200 && contains(r.body, "\"ply\":32"), "query: exactly 32 moves is fine");
}

void test_api_refused(const Fixture& f) {
    HttpResponse r = f.get("/api/query?moves=e2e4,hello");
    check(r.status == 400 && contains(r.body, "\"ok\":false"), "junk letters: 400");
    check(contains(r.body, "may only contain"), "junk letters: says what is allowed");

    r = f.get("/api/query?moves=e2e4,e2e9");
    check(r.status == 400 && contains(r.body, "may only contain"), "rank 9: refused");

    r = f.get("/api/query?moves=e2e4,a1a1");
    check(r.status == 400 && contains(r.body, "'a1a1' is not a move"), "a1a1: named as not a move");

    r = f.get("/api/query?moves=e2e4,e2e4");
    check(r.status == 400 && contains(r.body, "move 2 (e2e4) is not possible"),
          "impossible move: named with its number");

    r = f.get("/api/query?moves=e2e4%22%7D");
    check(r.status == 400 && contains(r.body, "may only contain"), "quote and brace: refused");

    r = f.get("/api/query?moves=E2E4");
    check(r.status == 400, "upper case: refused");

    std::string list;
    for (int i = 0; i < MAX_PLIES + 1; ++i) {
        if (i) list += ',';
        list += (i % 4 == 0 ? "g1f3" : i % 4 == 1 ? "g8f6" : i % 4 == 2 ? "f3g1" : "f6g8");
    }
    r = f.get("/api/query?moves=" + list);
    check(r.status == 400 && contains(r.body, "too many moves"), "33 moves: refused, not cut");
    check(r.content_type == "application/json", "API errors are still JSON for the page");
}

void test_http_refused(const Fixture& f) {
    HttpResponse r = handle_request("POST /api/info HTTP/1.1\r\n\r\n", false, f.ctx, "web");
    check(r.status == 405, "POST: 405");

    r = handle_request("GET /api/info HTTP/1.1 extra\r\n\r\n", false, f.ctx, "web");
    check(r.status == 400, "four parts in the request line: 400");

    r = handle_request("GET\r\n\r\n", false, f.ctx, "web");
    check(r.status == 400, "no target: 400");

    r = handle_request("GET /api/info SPDY/9\r\n\r\n", false, f.ctx, "web");
    check(r.status == 400, "not HTTP/1.x: 400");

    r = handle_request("GET /api/info HTTP/1.1", false, f.ctx, "web");
    check(r.status == 400, "no line end at all: 400");

    r = handle_request("GET api/info HTTP/1.1\r\n\r\n", false, f.ctx, "web");
    check(r.status == 400, "target without leading /: 400");

    r = f.get("/api/query?moves=" + std::string(MAX_TARGET_BYTES, 'a'));
    check(r.status == 414, "very long URL: 414");

    r = handle_request("GET / HTTP/1.1\r\n", true, f.ctx, "web");
    check(r.status == 431, "headers over the limit: 431");

    std::string huge = "GET / HTTP/1.1\r\nX-Pad: " + std::string(MAX_REQUEST_BYTES, 'x') + "\r\n\r\n";
    r = handle_request(huge, false, f.ctx, "web");
    check(r.status == 431, "oversized request text: 431");
}

void test_static(const Fixture& f) {
    HttpResponse r = f.get("/");
    check(r.status == 200 && contains(r.content_type, "text/html"), "/ serves index.html");
    check(contains(r.body, "<html") || contains(r.body, "<!DOCTYPE"), "and it is the page");

    r = f.get("/app.js");
    check(r.status == 200 && contains(r.content_type, "javascript"), "app.js served");

    for (const char* path : {"/../Makefile", "/web/app.js", "/src/main.cpp", "/%2e%2e/Makefile",
                             "/index.html/../../Makefile", "/favicon.ico"})
        check(f.get(path).status == 404, std::string("not in the list: ") + path);

    HttpResponse missing = handle_request("GET / HTTP/1.1\r\n\r\n", false, f.ctx, "no_such_dir");
    check(missing.status == 404, "missing web folder: 404, not a crash");
}

}  // namespace

int main() {
    std::printf("web request tests\n");
    Fixture f;
    test_api_ok(f);
    test_api_refused(f);
    test_http_refused(f);
    test_static(f);
    std::printf("%d checks, %d failed\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
