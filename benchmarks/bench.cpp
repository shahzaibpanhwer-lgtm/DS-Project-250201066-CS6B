// ChessTrie - benchmark harness
// ==============================
//
//   bench --data FILE.uci --structure array|trie|hash [--queries 10000]
//         [--seed S] [--run R] [--csv OUT.csv]
//
// Measures ONE structure per process. That matters for memory: "peak memory"
// is the most RAM the process ever held, so building two structures in one
// process would blend their peaks together. benchmarks/run_benchmarks.sh
// runs this once per (dataset size, structure, repetition).
//
// What is measured
// ----------------
//   build_ms           time to insert every game
//   entries            games / trie nodes / hash entries stored
//   struct_mb          bytes the structure has allocated (its arrays'
//                      capacity x element size), from its own accounting
//   used_mb            the part of struct_mb that holds data; the rest is
//                      spare capacity left over from doubling the arrays
//   peak_mb            process peak RSS after building and querying
//   baseline_mb        process peak RSS after loading the games, before
//                      building: peak_mb - baseline_mb is what building cost
//   query_*_us         statistics queries: mean, median (p50), 99th percentile
//   topk_*_us          top-5 continuation queries: same
//   mixed_ops_per_sec  throughput over the 70/30 mixed workload
//   checksum           sum of every answer's game count: equal for array and
//                      trie (same answers), larger for hash (transpositions)
//
// Each query set is first run once untimed (warm-up: page faults, caches),
// then timed as one batch for the mean, then timed query by query for the
// percentiles.

#include "../src/array_index.h"
#include "../src/hash_index.h"
#include "../src/memory.h"
#include "../src/trie_index.h"
#include "../src/workload.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

using namespace chesstrie;
using Clock = std::chrono::steady_clock;

namespace {

constexpr int TOP_K = 5;

double micros_between(Clock::time_point a, Clock::time_point b) {
    return std::chrono::duration<double, std::micro>(b - a).count();
}

double mb(size_t bytes) { return bytes / (1024.0 * 1024.0); }

struct Latency {
    double mean = 0, p50 = 0, p99 = 0;
};

// Answers one query and returns a number derived from the answer, so the
// compiler cannot skip the work.
template <typename Index>
uint64_t run_one(const Index& idx, const Vector<Game>& games, const Query& q, QueryKind kind) {
    const Move* moves = games[q.game].moves;
    if (kind == STATS_QUERY) return idx.query(moves, q.len).games();
    Continuation top[TOP_K];
    int n = idx.top_k(moves, q.len, TOP_K, top);
    uint64_t sum = 0;
    for (int i = 0; i < n; ++i) sum += top[i].stats.games();
    return sum;
}

template <typename Index>
Latency time_queries(const Index& idx, const Vector<Game>& games, const Vector<Query>& work,
                     QueryKind kind, uint64_t& checksum) {
    Latency lat;
    uint64_t sink = 0;

    for (const Query& q : work) sink += run_one(idx, games, q, kind);   // warm-up

    auto t0 = Clock::now();
    uint64_t sum = 0;
    for (const Query& q : work) sum += run_one(idx, games, q, kind);
    lat.mean = micros_between(t0, Clock::now()) / work.size();
    checksum += sum;

    // Per-query timings for the distribution. The clock itself costs a few
    // tens of nanoseconds, which is why the mean comes from the batch above.
    std::vector<double> each;
    each.reserve(work.size());
    for (const Query& q : work) {
        auto a = Clock::now();
        sink += run_one(idx, games, q, kind);
        each.push_back(micros_between(a, Clock::now()));
    }
    std::sort(each.begin(), each.end());
    lat.p50 = each[each.size() / 2];
    lat.p99 = each[std::min(each.size() - 1, each.size() * 99 / 100)];

    if (sink == 42) std::printf(" ");   // keep `sink` alive
    return lat;
}

template <typename Index>
double mixed_throughput(const Index& idx, const Vector<Game>& games, const Vector<Query>& work) {
    uint64_t sink = 0;
    auto t0 = Clock::now();
    for (const Query& q : work) sink += run_one(idx, games, q, q.kind);
    double seconds = micros_between(t0, Clock::now()) / 1e6;
    if (sink == 42) std::printf(" ");
    return work.size() / seconds;
}

struct Options {
    std::string data, structure, csv;
    size_t queries = 10000;
    uint64_t seed = DEFAULT_SEED;
    int run = 1;
};

template <typename Index>
int bench(Index& idx, const Options& opt) {
    Vector<Game> games;
    std::string err;
    if (!load_games(opt.data, games, err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        return 2;
    }
    Vector<Query> work;
    make_workload(games, opt.queries, opt.seed, work);
    const double baseline = mb(peak_memory_bytes());

    // ---- build ----------------------------------------------------------
    auto t0 = Clock::now();
    for (const Game& g : games) idx.insert(g);
    const double build_ms = micros_between(t0, Clock::now()) / 1000.0;

    // ---- query ----------------------------------------------------------
    uint64_t checksum = 0;
    Latency q = time_queries(idx, games, work, STATS_QUERY, checksum);
    Latency t = time_queries(idx, games, work, TOPK_QUERY, checksum);
    double ops = mixed_throughput(idx, games, work);
    const double peak = mb(peak_memory_bytes());

    // ---- report ---------------------------------------------------------
    char hash_cols[256] = ",,,,,,";
    if constexpr (std::is_same<Index, HashIndex>::value) {
        std::snprintf(hash_cols, sizeof hash_cols, "%zu,%.4f,%zu,%.4f,%.4f,%zu,%zu",
                      idx.capacity(), idx.load_factor(), idx.rehash_count(),
                      idx.mean_insert_probes(), idx.mean_query_probes(),
                      idx.longest_cluster(), idx.edge_count());
    }

    char row[1024];
    std::snprintf(row, sizeof row,
                  "%zu,%s,%d,%zu,%zu,%.2f,%.2f,%.2f,%.2f,%.2f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.0f,%llu,%s",
                  games.size(), Index::name(), opt.run, opt.queries, idx.entry_count(),
                  mb(idx.memory_bytes()), mb(idx.used_bytes()), peak, baseline, build_ms, q.mean, q.p50, q.p99,
                  t.mean, t.p50, t.p99, ops, static_cast<unsigned long long>(checksum),
                  hash_cols);

    std::printf("%-5s N=%-7zu build %9.1f ms | query %9.3f us | top-5 %9.3f us | "
                "%10.0f ops/s | struct %7.1f MB | peak %7.1f MB\n",
                Index::name(), games.size(), build_ms, q.mean, t.mean, ops,
                mb(idx.memory_bytes()), peak);

    if (!opt.csv.empty()) {
        FILE* f = std::fopen(opt.csv.c_str(), "a");
        if (!f) {
            std::fprintf(stderr, "error: cannot write %s\n", opt.csv.c_str());
            return 2;
        }
        std::fseek(f, 0, SEEK_END);
        if (std::ftell(f) == 0)
            std::fprintf(f,
                         "n_games,structure,run,queries,entries,struct_mb,used_mb,peak_mb,baseline_mb,"
                         "build_ms,query_mean_us,query_p50_us,query_p99_us,topk_mean_us,"
                         "topk_p50_us,topk_p99_us,mixed_ops_per_sec,checksum,hash_capacity,"
                         "hash_load,hash_rehashes,hash_insert_probes,hash_query_probes,"
                         "hash_longest_cluster,hash_edges\n");
        std::fprintf(f, "%s\n", row);
        std::fclose(f);
    }
    return 0;
}

void usage(const char* prog) {
    std::fprintf(stderr,
                 "usage: %s --data FILE.uci --structure array|trie|hash "
                 "[--queries N] [--seed S] [--run R] [--csv OUT.csv]\n", prog);
}

}  // namespace

int main(int argc, char** argv) {
    Options opt;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        bool has_value = i + 1 < argc;
        if (a == "--data" && has_value)           opt.data = argv[++i];
        else if (a == "--structure" && has_value) opt.structure = argv[++i];
        else if (a == "--queries" && has_value)   opt.queries = std::strtoul(argv[++i], nullptr, 10);
        else if (a == "--seed" && has_value)      opt.seed = std::strtoull(argv[++i], nullptr, 10);
        else if (a == "--run" && has_value)       opt.run = std::atoi(argv[++i]);
        else if (a == "--csv" && has_value)       opt.csv = argv[++i];
        else { usage(argv[0]); return 2; }
    }
    if (opt.data.empty() || opt.queries == 0) { usage(argv[0]); return 2; }

    if (opt.structure == "array") { ArrayIndex idx; return bench(idx, opt); }
    if (opt.structure == "trie")  { TrieIndex idx;  return bench(idx, opt); }
    if (opt.structure == "hash")  { HashIndex idx;  return bench(idx, opt); }
    usage(argv[0]);
    return 2;
}
