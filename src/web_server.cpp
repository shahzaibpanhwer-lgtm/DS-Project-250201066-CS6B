// ChessTrie - web interface server (see web_server.h)
//
// A deliberately minimal HTTP/1.1 server: one request at a time, each
// connection closed after its answer. That is plenty for one person clicking
// on a board, and keeps the code short enough to read in one sitting.
// Sockets are an operating-system API, so Windows (Winsock) and Linux/macOS
// (BSD sockets) need slightly different calls; the differences are wrapped
// in the few helpers just below.

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
using socket_t = SOCKET;
static const socket_t BAD_SOCKET = INVALID_SOCKET;
static void close_socket(socket_t s) { closesocket(s); }
#else
#  include <arpa/inet.h>
#  include <netinet/in.h>
#  include <signal.h>
#  include <sys/socket.h>
#  include <unistd.h>
using socket_t = int;
static const socket_t BAD_SOCKET = -1;
static void close_socket(socket_t s) { close(s); }
#endif

#include "web_server.h"

#include "board.h"
#include "memory.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

namespace chesstrie {

namespace {

using Clock = std::chrono::steady_clock;

// --------------------------------------------------------------------------
// Small helpers
// --------------------------------------------------------------------------

bool send_all(socket_t s, const std::string& data) {
    size_t sent = 0;
    while (sent < data.size()) {
#if defined(_WIN32)
        int n = send(s, data.data() + sent, static_cast<int>(data.size() - sent), 0);
#else
        ssize_t n = send(s, data.data() + sent, data.size() - sent, 0);
#endif
        if (n <= 0) return false;
        sent += static_cast<size_t>(n);
    }
    return true;
}

const char* reason_phrase(int status) {
    switch (status) {
        case 200: return "OK";
        case 400: return "Bad Request";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 408: return "Request Timeout";
        case 414: return "URI Too Long";
        case 431: return "Request Header Fields Too Large";
        default:  return "Error";
    }
}

void respond(socket_t s, const HttpResponse& r) {
    std::ostringstream head;
    head << "HTTP/1.1 " << r.status << ' ' << reason_phrase(r.status) << "\r\n"
         << "Content-Type: " << r.content_type << "\r\n"
         << "Content-Length: " << r.body.size() << "\r\n"
         << "Cache-Control: no-store\r\n"
         << "X-Content-Type-Options: nosniff\r\n";
    if (r.status == 405) head << "Allow: GET\r\n";
    head << "Connection: close\r\n\r\n";
    send_all(s, head.str() + r.body);
}

HttpResponse text(int status, const std::string& body) {
    HttpResponse r;
    r.status = status;
    r.content_type = "text/plain; charset=utf-8";
    r.body = body;
    return r;
}

HttpResponse json(int status, const std::string& body) {
    HttpResponse r;
    r.status = status;
    r.content_type = "application/json";
    r.body = body;
    return r;
}

std::string read_file(const std::string& path, bool& ok) {
    std::ifstream in(path, std::ios::binary);
    ok = static_cast<bool>(in);
    if (!ok) return "";
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// Value of `key` in a query string like "moves=e2e4,e7e5&k=5".
std::string query_param(const std::string& query, const std::string& key) {
    size_t pos = 0;
    while (pos <= query.size()) {
        size_t amp = query.find('&', pos);
        if (amp == std::string::npos) amp = query.size();
        std::string pair = query.substr(pos, amp - pos);
        size_t eq = pair.find('=');
        if (pair.substr(0, eq) == key) {
            std::string value = eq == std::string::npos ? "" : pair.substr(eq + 1);
            // Moves are letters and digits only; decode just the separators
            // a browser might send ("%2C" for a comma, "+" for a space).
            std::string out;
            for (size_t i = 0; i < value.size(); ++i) {
                if (value[i] == '+') out += ' ';
                else if (value[i] == '%' && i + 2 < value.size() &&
                         value.compare(i + 1, 2, "2C") == 0) { out += ','; i += 2; }
                else if (value[i] == '%' && i + 2 < value.size() &&
                         value.compare(i + 1, 2, "20") == 0) { out += ' '; i += 2; }
                else out += value[i];
            }
            return out;
        }
        pos = amp + 1;
    }
    return "";
}

std::string json_escape(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if (static_cast<unsigned char>(c) < 0x20) out += ' ';
        else out += c;
    }
    return out;
}

std::string json_stats(const Stats& s) {
    std::ostringstream o;
    o << "\"games\":" << s.games() << ",\"white\":" << s.white << ",\"draws\":" << s.draws
      << ",\"black\":" << s.black;
    return o.str();
}

std::string json_continuations(const Continuation* top, int n) {
    std::string out = "[";
    for (int i = 0; i < n; ++i) {
        if (i) out += ',';
        out += "{\"move\":\"" + move_to_string(top[i].move) + "\"," + json_stats(top[i].stats) + "}";
    }
    return out + "]";
}

// Runs fn() `runs` times and returns the fastest time in microseconds. A
// single run is noisy (the first touch of memory is slow); the minimum of a
// few is a fairer picture of what the structure itself costs.
template <typename Fn>
double best_micros(Fn fn, int runs) {
    double best = 1e300;
    for (int i = 0; i < runs; ++i) {
        auto t0 = Clock::now();
        fn();
        double us = std::chrono::duration<double, std::micro>(Clock::now() - t0).count();
        if (us < best) best = us;
    }
    return best;
}

// --------------------------------------------------------------------------
// API
// --------------------------------------------------------------------------

std::string api_info(const WebContext& c) {
    auto mb = [](size_t b) { return b / (1024.0 * 1024.0); };
    char buf[2048];
    std::snprintf(buf, sizeof buf,
        "{\"games\":%zu,\"data\":\"%s\",\"peak_mb\":%.1f,\"structures\":["
        "{\"name\":\"array\",\"entries\":%zu,\"memory_mb\":%.1f,\"used_mb\":%.1f,\"build_ms\":%.1f},"
        "{\"name\":\"trie\",\"entries\":%zu,\"memory_mb\":%.1f,\"used_mb\":%.1f,\"build_ms\":%.1f},"
        "{\"name\":\"hash\",\"entries\":%zu,\"memory_mb\":%.1f,\"used_mb\":%.1f,\"build_ms\":%.1f}],"
        "\"hash\":{\"slots\":%zu,\"load\":%.3f,\"rehashes\":%zu,\"edges\":%zu,"
        "\"longest_cluster\":%zu}}",
        c.games, json_escape(c.data_path).c_str(), mb(peak_memory_bytes()),
        c.array->entry_count(), mb(c.array->memory_bytes()), mb(c.array->used_bytes()), c.build_ms[0],
        c.trie->entry_count(), mb(c.trie->memory_bytes()), mb(c.trie->used_bytes()), c.build_ms[1],
        c.hash->entry_count(), mb(c.hash->memory_bytes()), mb(c.hash->used_bytes()), c.build_ms[2],
        c.hash->capacity(), c.hash->load_factor(), c.hash->rehash_count(), c.hash->edge_count(),
        c.hash->longest_cluster());
    return buf;
}

HttpResponse api_error(const std::string& message) {
    return json(400, "{\"ok\":false,\"error\":\"" + json_escape(message) + "\"}");
}

HttpResponse api_query(const WebContext& c, const std::string& moves_text) {
    // Moves arrive comma-separated; parse_move_list splits on spaces. Only
    // the characters a move list can contain are accepted, so anything else
    // (quotes, slashes, control characters, stray percent signs) gets a
    // clear error instead of being passed on.
    std::string spaced = moves_text;
    for (char& ch : spaced) {
        if (ch == ',') ch = ' ';
        bool allowed = (ch >= 'a' && ch <= 'h') || (ch >= '1' && ch <= '8') || ch == ' ' ||
                       ch == 'n' || ch == 'r' || ch == 'q';   // b is already in a-h
        if (!allowed)
            return api_error("moves may only contain UCI moves (like e2e4) separated by commas");
    }

    // One slot more than allowed, so "too many moves" can be told apart from
    // "exactly MAX_PLIES moves".
    Move moves[MAX_PLIES + 1];
    std::string bad;
    int len = parse_move_list(spaced, moves, MAX_PLIES + 1, bad);
    if (len < 0) return api_error("'" + bad + "' is not a move");
    if (len > MAX_PLIES)
        return api_error("too many moves: at most " + std::to_string(MAX_PLIES) +
                         " (the dataset keeps only the opening)");

    Board board;
    for (int i = 0; i < len; ++i) {
        if (!board.apply(moves[i]))
            return api_error("move " + std::to_string(i + 1) + " (" + move_to_string(moves[i]) +
                             ") is not possible in that position");
    }

    // Statistics from all three structures, each timed separately.
    Stats sa, st, sh;
    const int runs = 5;
    double ta = best_micros([&] { sa = c.array->query(moves, len); }, runs);
    double tt = best_micros([&] { st = c.trie->query(moves, len); }, runs);
    double th = best_micros([&] { sh = c.hash->query(moves, len); }, runs);

    // Every continuation (up to 64), so the page knows which moves it may
    // offer on the board; it shows only the top few in its tables.
    Continuation trie_next[64], hash_next[64];
    int nt = 0, nh = 0;
    double tkt = best_micros([&] { nt = c.trie->top_k(moves, len, 64, trie_next); }, runs);
    double tkh = best_micros([&] { nh = c.hash->top_k(moves, len, 64, hash_next); }, runs);

    std::ostringstream o;
    o.setf(std::ios::fixed);
    o.precision(3);
    o << "{\"ok\":true,\"ply\":" << len << ",\"fen\":\"" << board.fen() << "\","
      << "\"white_to_move\":" << (board.white_to_move() ? "true" : "false") << ","
      << "\"timing_runs\":" << runs << ",\"results\":["
      << "{\"name\":\"array\"," << json_stats(sa) << ",\"micros\":" << ta << "},"
      << "{\"name\":\"trie\","  << json_stats(st) << ",\"micros\":" << tt << ",\"topk_micros\":" << tkt << "},"
      << "{\"name\":\"hash\","  << json_stats(sh) << ",\"micros\":" << th << ",\"topk_micros\":" << tkh << "}],"
      << "\"trie_next\":" << json_continuations(trie_next, nt) << ","
      << "\"hash_next\":" << json_continuations(hash_next, nh) << "}";
    return json(200, o.str());
}

// --------------------------------------------------------------------------
// Request handling
// --------------------------------------------------------------------------

// Reads one request's headers from the socket (GET requests have no body).
// Gives up after MAX_REQUEST_BYTES, and the socket's receive timeout stops a
// client that connects and then sends nothing from blocking the server.
std::string read_request(socket_t client, bool& truncated, bool& timed_out) {
    std::string request;
    char buf[4096];
    truncated = timed_out = false;
    while (request.find("\r\n\r\n") == std::string::npos) {
        if (request.size() > MAX_REQUEST_BYTES) {
            truncated = true;
            break;
        }
        int n = static_cast<int>(recv(client, buf, sizeof buf, 0));
        if (n <= 0) {
            timed_out = n < 0;   // 0 = the client closed; < 0 = error or timeout
            break;
        }
        request.append(buf, static_cast<size_t>(n));
    }
    return request;
}

void set_receive_timeout(socket_t s, int seconds) {
#if defined(_WIN32)
    DWORD ms = static_cast<DWORD>(seconds * 1000);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&ms), sizeof ms);
#else
    timeval tv;
    tv.tv_sec = seconds;
    tv.tv_usec = 0;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tv), sizeof tv);
#endif
}

void handle(socket_t client, const WebContext& ctx, const std::string& web_dir) {
    set_receive_timeout(client, RECV_TIMEOUT_SECS);
    bool truncated, timed_out;
    std::string request = read_request(client, truncated, timed_out);
    if (request.empty()) {
        // Nothing arrived: either the browser opened a spare connection and
        // closed it (normal), or the client went quiet. Answer only the latter.
        if (timed_out) respond(client, text(408, "request timed out\n"));
        return;
    }
    respond(client, handle_request(request, truncated, ctx, web_dir));
}

}  // namespace

HttpResponse handle_request(const std::string& raw, bool truncated, const WebContext& ctx,
                            const std::string& web_dir) {
    if (truncated || raw.size() > MAX_REQUEST_BYTES)
        return text(431, "request headers too large\n");

    // First line: "GET /path?query HTTP/1.1" - exactly three parts.
    size_t eol = raw.find("\r\n");
    if (eol == std::string::npos) return text(400, "malformed request\n");
    std::istringstream first(raw.substr(0, eol));
    std::string method, target, version, extra;
    first >> method >> target >> version;
    if (method.empty() || target.empty() || version.rfind("HTTP/1.", 0) != 0 || (first >> extra))
        return text(400, "malformed request line\n");
    if (method != "GET") return text(405, "only GET is supported\n");
    if (target.size() > MAX_TARGET_BYTES) return text(414, "request URL too long\n");
    if (target[0] != '/') return text(400, "the request target must start with /\n");

    size_t q = target.find('?');
    std::string path = target.substr(0, q);
    std::string query = q == std::string::npos ? "" : target.substr(q + 1);

    if (path == "/api/info") return json(200, api_info(ctx));
    if (path == "/api/query") return api_query(ctx, query_param(query, "moves"));

    // Static files: a fixed list, so no other file on the computer can ever
    // be requested through the server.
    struct StaticFile { const char* url; const char* file; const char* type; };
    static const StaticFile files[] = {
        {"/",           "index.html", "text/html; charset=utf-8"},
        {"/index.html", "index.html", "text/html; charset=utf-8"},
        {"/app.js",     "app.js",     "text/javascript; charset=utf-8"},
        {"/style.css",  "style.css",  "text/css; charset=utf-8"},
    };
    for (const StaticFile& f : files) {
        if (path == f.url) {
            bool ok;
            std::string body = read_file(web_dir + "/" + f.file, ok);
            if (!ok) return text(404, std::string("missing ") + f.file + "\n");
            HttpResponse r;
            r.content_type = f.type;
            r.body = body;
            return r;
        }
    }
    return text(404, "not found\n");
}

int run_web_server(const WebContext& ctx, int port, const std::string& web_dir) {
    bool ok;
    read_file(web_dir + "/index.html", ok);
    if (!ok) {
        std::fprintf(stderr, "error: %s/index.html not found. Run from the project folder, "
                             "or pass --web-dir.\n", web_dir.c_str());
        return 1;
    }

#if defined(_WIN32)
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        std::fprintf(stderr, "error: could not start Windows sockets\n");
        return 1;
    }
#else
    signal(SIGPIPE, SIG_IGN);   // a browser closing early must not kill the server
#endif

    socket_t server = socket(AF_INET, SOCK_STREAM, 0);
    if (server == BAD_SOCKET) {
        std::fprintf(stderr, "error: could not create a socket\n");
        return 1;
    }
    int yes = 1;
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof yes);

    sockaddr_in addr;
    std::memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<unsigned short>(port));
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);   // 127.0.0.1 only

    if (bind(server, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0 ||
        listen(server, 16) != 0) {
        std::fprintf(stderr, "error: cannot listen on port %d (already in use?). "
                             "Try --port 8081.\n", port);
        close_socket(server);
        return 1;
    }

    std::printf("\n  ChessTrie web interface is running.\n"
                "  Open  http://localhost:%d  in your browser.\n"
                "  Press Ctrl+C here to stop.\n\n", port);
    std::fflush(stdout);

    for (;;) {
        socket_t client = accept(server, nullptr, nullptr);
        if (client == BAD_SOCKET) continue;
        handle(client, ctx, web_dir);
        close_socket(client);
    }
}

}  // namespace chesstrie
