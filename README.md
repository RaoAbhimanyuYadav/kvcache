# kvcache

A high-throughput, single-threaded, in-memory TCP key-value store written in **C++17** using Linux `epoll`, a zero-copy RESP (Redis Serialization Protocol) parser, and a custom open-addressing flat hash map.

Designed from first principles using `perf`-guided profiling to eliminate syscalls, heap allocations, and cache-line pointer chases on the hot path.

---

## ✨ Features & Architecture

- **Custom `epoll` Event Loop (`PollingServer`)**: Non-blocking, single-threaded TCP server storing `ClientContext*` directly in `epoll_event.data.ptr` (avoiding per-event fd hash lookups) with conditional `EPOLLOUT` arming only on write backpressure.
- **Zero-Copy RESP Parser (`RESPParser`)**: Parses Redis-compatible RESP commands directly from the receive buffer into a reusable `std::vector<std::string_view>` using `std::from_chars` with zero intermediate string allocations.
- **Supported Commands (`QueryExecuter`)**: `PING`, `SET`, `GET`, `DEL`, `EXISTS` — formats bulk string responses directly into the client's output buffer via `std::to_chars`.
- **Custom `FlatHashMap` (`Store`)**:
  - Power-of-2 open-addressing table (1-cycle bitmask indexing instead of prime modulo).
  - Split 1-byte `ctrl_` metadata array with 7-bit hash fingerprints (`h2`)—packs 64 tags per L1 cache line to reject ~99% of probe collisions without touching slot data.
  - **FNV-1a 64-bit + Murmur3 finalizer** for strong avalanche in both low and high bits.
  - Tombstone-aware rehashing to prevent probe degradation under heavy `DEL` churn.
  - Inline string storage for both keys and values (with heap fallback) to bypass `libstdc++`'s 15-byte SSO cliff and eliminate heap pointer chases on `GET`.

---

## 📊 Benchmarks & Profiling Progression

Measured with `redis-benchmark` on loopback (`127.0.0.1:6379`), with server and client pinned to separate cores via `taskset`:

```bash
# Server (core 0)
taskset -c 0 ./build/kvcache

# Warm-up (core 2)
taskset -c 2 redis-benchmark -h 127.0.0.1 -p 6379 -t set -n 500000 -r 100000 -c 50 -d 64 -P 16 -q

# Benchmark (core 2)
taskset -c 2 redis-benchmark -h 127.0.0.1 -p 6379 -t get -n 50000000 -r 100000 -c 50 -d 64 -P 15
```

### Optimization Progression (`GET`, 64-byte payload, 100K keyspace, pipeline 15)

| Stage | Optimization | Throughput (`GET` RPS) | `p50` | `p95` | `p99` | Speedup |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| 0 | Initial baseline (`std::string` parser + `std::unordered_map`) | 485,159 req/s | 1.495 ms | — | — | 1.00× |
| 1–2 | Conditional `epoll_ctl` (`EPOLLOUT` only when blocked) + zero-copy `read_data` & `get_value` | 545,227 req/s | 1.303 ms | — | — | 1.12× |
| 3 | `ClientContext*` in `epoll_event.data.ptr` (eliminated fd map lookup) | 575,566 req/s | 1.295 ms | — | — | 1.19× |
| 4 | Flattened zero-copy `string_view` `RESPParser` + reusable `cmd_args` | 1,317,697 req/s | 0.543 ms | — | — | 2.72× |
| 5 | Custom `FlatHashMap` (`h2` control tags + FNV-1a 64-bit / Murmur3 finalizer) | 1,525,227 req/s | 0.447 ms | — | — | 3.14× |
| 6 | `InlineKey` in `FlatHashMap` (bypassed 15-byte `libstdc++` SSO cliff; `memcmp` 13.95% → 1.93%) | 1,608,597 req/s | 0.415 ms | 0.631 ms | 0.895 ms | 3.32× |
| 7 | Inline value storage in `FlatHashMap` (`memmove` 15.16% → 1.53%) | **1,720,756 req/s** | **0.223 ms** | **0.471 ms** | **0.719 ms** | **3.55×** |

*(Stage 7 full latency breakdown: `min = 0.072 ms`, `avg = 0.263 ms`, `p50 = 0.223 ms`, `p95 = 0.471 ms`, `p99 = 0.719 ms`, `max = 4.471 ms` — **3.55× throughput** and **6.7× lower p50 latency** vs. baseline)*

**Environment:** Intel(R) Core(TM) i5-10300H @ 2.50GHz · Linux `6.18.58.1-microsoft-standard-WSL2` · C++17 (`-O2`)

---

## 🚀 Getting Started

### Prerequisites

- **Linux** (uses `epoll`)
- **CMake** (v3.20 or higher)
- **C++17 Compiler** (GCC 13+ or Clang 17+)
- **Git**

> 💡 GoogleTest is fetched automatically via CMake `FetchContent`—no manual installation required.

### 1. Clone & Build

```bash
git clone [https://github.com/RaoAbhimanyuYadav/kvcache](https://github.com/RaoAbhimanyuYadav/kvcache)
cd kvcache
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

### 2. Run the Server

Run with default host/port (`127.0.0.1:6379`):

```bash
./build/kvcache
```

Or specify a custom IP and port:

```bash
./build/kvcache <Server_IP> <Port>
# Example:
./build/kvcache 127.0.0.1 8080
```

Connect using `redis-cli` or any RESP-compatible client:

```bash
redis-cli -p 6379 PING
redis-cli -p 6379 SET foo bar
redis-cli -p 6379 GET foo
```

### 3. Run Unit Tests

```bash
ctest --test-dir build --output-on-failure
```

---

## 🛠️ Project Layout

```text
kvcache/
├── CMakeLists.txt
├── .github/workflows/ci.yml
├── include/          # Header files (PollingServer, RESPParser, QueryExecuter, Store, FlatHashMap)
├── src/              # Implementation (.cpp) files
├── tests/            # GoogleTest unit & differential test suites
├── benchmarks/       # Benchmark scripts & perf snapshots (0.txt–7.txt for GET; SET planned)
├── docs/             # Architecture design documents and profiling workflow notes
└── spikes/           # practice programs
```

---

## 🤖 Continuous Integration (GitHub Actions)

Every push to `main` and every Pull Request runs `.github/workflows/ci.yml` on `ubuntu-latest`:
**Checkout ➡️ CMake Configure ➡️ Parallel Build ➡️ CTest Execution**.