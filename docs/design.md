# Kvcache — V2 System Design

**Status:** Completed (Single-Core Optimization)  
**Version:** V2  
**Document:** `docs/design.md`

---

## 1. Overview

### 1.1 Problem Statement

Kvcache is an in-memory key-value cache server that implements a small Redis-like command set over TCP.

V1 established a correct, measurable single-core baseline using `epoll`, a `std::string`-based RESP parser, and `std::unordered_map`. V2 builds directly on that baseline using `perf`-guided profiling to remove unnecessary syscalls, heap allocations, and cache-line pointer chases from the single-core request path.

The main objective of V2 is to push single-core throughput and tail latency close to the kernel loopback limit before evaluating multi-core execution or additional cache features.

### 1.2 V2 Scope

V2 supports:

- `GET`
- `SET`
- `DEL`
- `EXISTS`
- `PING`

The server supports multiple persistent TCP connections and command pipelining.

### 1.3 Future Scope

The following features are intentionally deferred:

#### Cache Features

- TTL
- LRU eviction

#### Performance and Scalability

- Multi-core processing (e.g., thread-per-core with `SO_REUSEPORT` or partitioned state)

#### Durability

- Persistence

#### Distributed Features

- Replication

---

## 2. Goals

### 2.1 Correctness

The server must correctly implement the supported command semantics.

| Command  | Condition       | Expected Result               |
| -------- | --------------- | ----------------------------- |
| `SET`    | Valid key/value | Store or replace value        |
| `GET`    | Key exists      | Return stored value           |
| `GET`    | Key missing     | Return cache miss             |
| `DEL`    | Key exists      | Remove key and report success |
| `DEL`    | Key missing     | Report no deletion            |
| `EXISTS` | Key exists      | Return true                   |
| `EXISTS` | Key missing     | Return false                  |
| `PING`   | Valid request   | Return `PONG`                 |

### 2.2 Concurrency

The server must maintain multiple TCP connections simultaneously and process requests independently without allowing one connection to indefinitely block progress for others.

### 2.3 Performance

V2 is evaluated using:

- **Throughput:** Requests processed per second (RPS).
- **Latency:** Request-response latency measured using p50, p95, and p99.
- **CPU profiling:** Per-function CPU breakdown and hardware counters via `perf`.
- **Capacity & Mixed Workload:** Pending (tracked in Section 8).

### 2.4 Reliability

The server must handle normal disconnects, connection errors, malformed client input, and configured limits without crashing.

When the server cannot safely continue processing a connection, that connection should be terminated without affecting other clients.

### 2.5 Extensibility

Networking (`PollingServer`), protocol parsing (`ParserStrategy` / `RESPParser`), command validation and execution (`QueryExecuter`), and cache storage (`Store` / `FlatHashMap`) remain logically separated so future features such as TTL, LRU, or alternative protocols can be introduced without large changes to unrelated code.

---

## 3. Non-Goals

The following features are outside V2.

| Feature               | Reason for Exclusion                                                                                                               |
| --------------------- | ---------------------------------------------------------------------------------------------------------------------------------- |
| Persistence           | Introduces disk I/O, recovery, serialization, and crash-consistency concerns unrelated to the in-memory request path.              |
| Replication           | Requires multiple instances, state synchronization, consistency decisions, and failure handling.                                   |
| Clustering            | Requires distributed request routing and cluster membership, while V2 is a single-server design.                                   |
| Multi-core processing | V2 focuses on exhausting single-core userspace optimizations first; multi-core support will follow based on profiling evidence.    |
| Authentication        | V2 targets a controlled development environment and focuses on the core request path.                                              |
| TTL                   | Adds expiration semantics and time-based processing.                                                                               |
| Transactions          | Adds command grouping and atomicity semantics beyond the V2 command model.                                                         |
| Pub/Sub               | Uses an asynchronous message-delivery model different from the request-response cache path.                                        |
| LRU eviction          | Adds recency metadata, eviction policy, and capacity management.                                                                   |
| TLS                   | Transport security is deferred while V2 remains a controlled development deployment.                                               |

---

## 4. Requirements

### 4.1 Functional Requirements

#### Server Startup

- The server listens on a configurable IP and TCP port (`./kvcache <Server_IP> <Port>`), defaulting to `127.0.0.1:6379` when arguments are omitted.
- The listening socket uses non-blocking I/O.

#### Connection Management

- The server accepts incoming TCP connections.
- Each accepted client has independent connection state (`ClientContext`).
- Client connections remain open across multiple requests.
- A connection is closed on client disconnect, connection-level failure, protocol violation requiring termination (`close_after_write`), or server shutdown.

#### Request Processing

- The server handles TCP stream fragmentation.
- A request may span multiple `read()` calls.
- One `read()` may contain multiple complete requests.
- Complete requests are parsed, validated, executed, and responded to in order.

#### Command Execution

- Supported commands are validated before execution.
- Invalid commands or invalid arguments do not modify the key-value store.
- Supported valid commands produce deterministic RESP-compatible responses.

#### Response Handling

- Responses are returned to the requesting client.
- Partial writes are handled using `output_offset` without shifting the output buffer on every partial write.
- Pending response data remains buffered until it is written or the connection is closed.

#### Invalid Input

- Malformed RESP does not crash the server.
- Unsupported commands and invalid command arguments return an error response and keep the connection open.
- Malformed framing sets `close_after_write = true`, flushes the error response when possible, and closes the connection.

#### Shutdown

- The server stops accepting new clients.
- Active client connections are closed.
- Associated resources are released before process termination.

### 4.2 Non-Functional Requirements

#### Performance

V2 measures single-command throughput and latency across optimization stages using `redis-benchmark` and `perf`.

#### Capacity & Mixed Workload

Connection-capacity knee-point testing and mixed-workload benchmarking are pending.

#### Reliability

The server remains stable under high-throughput pipelined workloads and terminates malformed connections cleanly.

---

## 5. V2 Architecture

### 5.1 Architecture Overview

V2 uses a single-threaded, event-driven architecture based on `epoll`.

The event loop monitors the listening socket and active client sockets (up to `KMaxEvents = 64` events per `epoll_wait()` call). When a new connection is ready, the server accepts it, creates a `ClientContext`, and registers the file descriptor with `epoll` using `epoll_event.data.ptr`.

For an active client, incoming bytes are read in chunks of up to `kBufferSize = 4096` bytes and fed into the connection's `RESPParser`. Complete RESP commands are parsed directly as `std::string_view`s into a reusable `cmd_args` vector owned by the server, validated, and executed against `Store` (backed by `FlatHashMap`). Generated responses are appended directly to `ClientContext::output_buffer` and written back using non-blocking I/O.

```mermaid
flowchart TD
    EventLoop["Event Loop / epoll_wait()"]
    ListenFD["Listening FD"]
    Accept["accept()"]
    ClientFD["Client FD"]
    Context["ClientContext (epoll data.ptr)"]
    Read["read() (4096B stack buf)"]
    Parser["RESPParser (zero-copy string_view)"]
    Args["Reusable cmd_args"]
    Executor["QueryExecuter (Validate & Execute)"]
    Store["Store / FlatHashMap"]
    Output["ClientContext::output_buffer"]
    Write["write() (tracked via output_offset)"]

    EventLoop --> ListenFD
    ListenFD --> Accept
    Accept --> Context
    Context --> ClientFD
    EventLoop --> ClientFD

    ClientFD --> Read
    Read --> Parser
    Parser --> Args
    Args --> Executor
    Executor --> Store
    Executor --> Output
    Output --> Write
    Write --> ClientFD
```

### 5.2 Threading Model

V2 runs the complete request path on one thread.

This keeps execution deterministic and avoids locking, synchronization, and cross-thread coordination. It also allows `Store::get_value()` to safely return `std::optional<std::string_view>` pointing directly into `FlatHashMap` slot memory until the response is appended to `output_buffer`.

Multi-core execution remains deferred until single-core profiling confirms that kernel TCP/IP overhead is the primary remaining bottleneck.

### 5.3 Event Loop and I/O Model

The server uses `epoll` in edge-triggered (ET) mode with non-blocking sockets.

For every readiness notification, the server continues the corresponding operation until it reaches `EAGAIN`.

For reads:

```text
EPOLLIN
   ↓
read() into 4096-byte buffer
   ↓
feed parser and process complete commands
   ↓
read again while data is available
   ↓
EAGAIN
   ↓
return to event loop
```

For writes:

```text
pending output (output_offset < output_buffer.size())
   ↓
write() from output_buffer.data() + output_offset
   ↓
advance output_offset
   ↓
buffer drained OR EAGAIN
```

### 5.4 Connection Management

Each client connection is represented by a `ClientContext` containing:

- Client file descriptor (`client_fd`)
- Output buffer (`output_buffer`, pre-reserved to `kBufferSize`) and read offset (`output_offset`)
- Protocol parser instance (`std::unique_ptr<ParserStrategy> input_parser`)
- Write state flags (`writer_blocked`, `close_after_write`)

Connection lifecycle:

```text
accept()
   ↓
create ClientContext
   ↓
register FD with epoll (data.ptr = ClientContext*)
   ↓
process EPOLLIN / EPOLLOUT events
   ↓
disconnect / connection error / close_after_write / shutdown
   ↓
remove FD from epoll
   ↓
close FD
   ↓
release ClientContext
```

### 5.5 Request Processing Flow

For an active connection:

1. Read available bytes from the non-blocking socket into a `kBufferSize` (4096-byte) buffer.
2. Feed the received bytes into `ClientContext::input_parser`.
3. Parse one complete RESP command directly into the server's reusable `cmd_args` (`std::vector<std::string_view>`).
4. If the request is incomplete, retain the remaining bytes in the parser and wait for more input.
5. If the request is complete, validate the command and arguments inside `QueryExecuter`.
6. Execute valid commands against `Store`.
7. Format and append the RESP response directly into `ClientContext::output_buffer` (using `std::to_chars` for bulk-string lengths).
8. Continue processing additional complete pipelined requests already present in the parser buffer.
9. Flush pending output via non-blocking `write()`.

### 5.6 Data Storage

V2 replaces `std::unordered_map<std::string, std::string>` with a custom open-addressing **`FlatHashMap`** (`include/flat_hash_map.hpp`).

#### Design & Memory Layout

- **Initial Capacity:** Pre-allocated to `kKeys = 1 << 20` (1,048,576 slots), always a power of 2 so bucket indexing uses a 1-cycle bitmask (`h & mask_`) instead of modulo.
- **Control Metadata (`ctrl_`):** Separate 1-byte-per-slot array storing empty (`kEmpty`), tombstone (`kTombstone`), or a 7-bit hash fingerprint (`h2`). Packing 64 tags per L1 cache line rejects ~99% of probe collisions without touching the `slots_` array.
- **Hashing:** **FNV-1a 64-bit + Murmur3 finalizer** for strong avalanche in both low bits (bucket index) and high bits (`h2` tag).
- **Inline Storage (`Slot`):** Both key and value use an inline buffer of `kInlineCap = 64` bytes (`kMaxKeySize = 64`, `kMaxValueSize = 64`) with a heap fallback for larger strings. This avoids `libstdc++`'s 15-byte SSO cutoff and eliminates heap pointer chases on `GET`.
- **Zero-Copy Lookup:** `FlatHashMap::get(std::string_view)` returns `std::optional<std::string_view>`, avoiding string copies on the read path.
- **Rehashing & Tombstones:** Rehashes when `(size_ + tombstones_ + 1) * 10 >= capacity_ * 7` (70% load factor including tombstones) so heavy `DEL` churn cannot degrade probe lengths.

#### Limits

- Maximum key size: **64 bytes** (`kMaxKeySize`)
- Maximum value size: **64 bytes** (`kMaxValueSize`, `kMaxValueSizeDigits = 2`)
- Initial table capacity: **1,048,576 slots** (`kKeys = 1 << 20`), grows dynamically at 70% load.

### 5.7 Response Handling

Generated responses are appended directly to `ClientContext::output_buffer`.

The write path follows these rules:

- Write from `output_buffer.data() + output_offset` while the socket accepts data.
- Advance `output_offset` on partial writes instead of erasing from the front of the string.
- Once all bytes are written, clear `output_buffer` and reset `output_offset = 0`.
- On `EAGAIN`, retain pending data, set `writer_blocked = true`, and enable `EPOLLOUT` via `epoll_ctl`.
- When `EPOLLOUT` is received, resume writing.
- Only call `epoll_ctl` to disable `EPOLLOUT` when `writer_blocked` was `true` and the buffer is now drained. This eliminates redundant `epoll_ctl` syscalls on every write.
- If `close_after_write` is set and the buffer is drained, close the connection.

---

## 6. Protocol Design

### 6.1 Protocol Choice

V2 uses a RESP-compatible subset for client-server communication, allowing direct interoperability with `redis-cli` and `redis-benchmark`.

### 6.2 Supported RESP Subset

V2 supports:

- **Arrays** — command plus arguments
- **Bulk Strings** — command names, keys, and values
- **Null Bulk String** — `GET` miss
- **Simple Strings** — `OK`, `PONG`
- **Integers** — `DEL` and `EXISTS` results
- **Errors** — protocol and command-validation failures

### 6.3 Request Format

Commands are accepted only as RESP arrays of bulk strings:

```text
*<element-count>\r\n
$<length>\r\n
<command>\r\n
$<length>\r\n
<argument>\r\n
...
```

Inline commands (e.g., `GET foo\r\n`) are not supported.

### 6.4 Response Format

| Command                    | Result      | RESP Response              |
| -------------------------- | ----------- | -------------------------- |
| `PING`                     | Success     | `+PONG\r\n`                |
| `SET`                      | Success     | `+OK\r\n`                  |
| `GET`                      | Key exists  | `$<length>\r\n<value>\r\n` |
| `GET`                      | Key missing | `$-1\r\n`                  |
| `DEL`                      | Key exists  | `:1\r\n`                   |
| `DEL`                      | Key missing | `:0\r\n`                   |
| `EXISTS`                   | Key exists  | `:1\r\n`                   |
| `EXISTS`                   | Key missing | `:0\r\n`                   |
| Invalid request or command | Error       | `-ERR <message>\r\n`       |

### 6.5 Parsing and Validation

Parsing and command validation are separate stages.

#### RESP Parsing

`RESPParser` (implementing `ParserStrategy`) parses commands directly without nested heap-allocated RESP AST nodes. It uses `std::from_chars` for integer length parsing and populates `std::vector<std::string_view>` pointing directly into the parser's buffer.

Outcomes:

- **Complete** — one full request was parsed into `cmd_args`.
- **Incomplete** — buffered bytes are a valid prefix; wait for more data.
- **Malformed** — framing rules were violated; return error and set `close_after_write = true`.

#### Command Validation

| Command  | Arguments | Validation                                              |
| -------- | --------: | ------------------------------------------------------- |
| `PING`   |         0 | No arguments                                            |
| `GET`    |         1 | Non-empty key, maximum 64 bytes                         |
| `SET`    |         2 | Non-empty key, maximum 64 bytes; value maximum 64 bytes |
| `DEL`    |         1 | Non-empty key, maximum 64 bytes                         |
| `EXISTS` |         1 | Non-empty key, maximum 64 bytes                         |

### 6.6 Pipelining

V2 supports command pipelining. Complete commands in the parser buffer are parsed, validated, and executed in a loop, appending all responses sequentially to `output_buffer` before flushing to the socket.

### 6.7 Constants & Buffer Behavior

| Constant              | Value       | Purpose                                                       |
| --------------------- | ----------: | ------------------------------------------------------------- |
| `kKeys`               | `1 << 20`   | Initial capacity of `FlatHashMap` (1,048,576 slots)           |
| `kMaxKeySize`         | 64 bytes    | Max allowed key size and inline key buffer capacity           |
| `kMaxValueSize`       | 64 bytes    | Max allowed value size and inline value buffer capacity       |
| `kMaxValueSizeDigits` | 2           | Max decimal digits for `kMaxValueSize` in RESP length headers |
| `KMaxEvents`          | 64          | Max events returned per `epoll_wait()` call                   |
| `kBufferSize`         | 4096 bytes  | Per-`read()` raw buffer size and initial `output_buffer` reserve |

Both the parser's internal input buffer and `ClientContext::output_buffer` are `std::string`-backed and can expand dynamically beyond `kBufferSize` when pipelined bursts exceed 4096 bytes.

| Condition                         | Action                                                |
| --------------------------------- | ----------------------------------------------------- |
| Incomplete RESP                   | Wait for more data                                    |
| Malformed RESP                    | Return protocol error, set `close_after_write = true` |
| Valid RESP, unsupported command   | Return error; keep connection open                    |
| Valid RESP, invalid arguments     | Return error; keep connection open                    |

---

## 7. Implementation Design

### 7.1 Core Data Structures

#### `ClientContext`

Each active client is represented by a `ClientContext`:

```cpp
struct ClientContext {
    int client_fd;
    std::string output_buffer;
    std::unique_ptr<ParserStrategy> input_parser;
    bool writer_blocked;    // tracks whether EPOLLOUT is currently armed
    bool close_after_write; // closes connection after flushing error on malformed RESP
    uint output_offset = 0;

    ClientContext() : client_fd(-1), writer_blocked(false), close_after_write(false) {
        output_buffer.reserve(kBufferSize);
    }

    ClientContext(int client_fd, std::string_view parser)
        : client_fd(client_fd), writer_blocked(false), close_after_write(false) {
        if (parser == "RESP") {
            input_parser = std::make_unique<RESPParser>();
        }
        output_buffer.reserve(kBufferSize);
    }
};
```

When a client socket is registered with `epoll`, a pointer to its `ClientContext` is stored directly in `epoll_event.data.ptr`:

```cpp
epoll_event event{};
event.events = EPOLLIN | EPOLLET;
event.data.ptr = client_context;
```

This eliminates the per-event `std::unordered_map<int, ClientContext>` lookup that previously appeared in the V1 profile.

#### Connection Registry

The server maintains ownership of active `ClientContext` objects in a registry keyed by file descriptor. The registry is used for lifecycle management, cleanup on disconnect, and server shutdown—not on the hot event-dispatch path.

Cleanup order:

```text
Remove FD from epoll
    ↓
Close client FD
    ↓
Erase ClientContext from registry
```

#### Key-Value Store (`Store` / `FlatHashMap`)

`Store` wraps `FlatHashMap`, pre-allocated with `kKeys` slots. Because command execution is single-threaded, no mutexes or atomics are required on the data path.

### 7.2 Event Loop Processing

- **Accept Path:** Loops on `accept()` until `EAGAIN`, sets each socket non-blocking, constructs `ClientContext`, stores it in the registry, and registers it with `epoll` (`EPOLLIN | EPOLLET`, `data.ptr = ctx`).
- **Read Path:** Loops on `read()` into a 4096-byte buffer until `EAGAIN`, feeds `input_parser`, parses and executes all complete pipelined commands using the server's reusable `cmd_args`, and triggers `write_data()`.
- **Write Path:** Writes from `output_buffer.data() + output_offset` until drained or `EAGAIN`. Arms `EPOLLOUT` (`writer_blocked = true`) only on `EAGAIN`, and disarms `EPOLLOUT` only if `writer_blocked` was previously set.
- **Event Ordering:** Checks connection errors/hangups first, then `EPOLLIN` and `EPOLLOUT`. If a handler closes the connection, no further operations touch that `ClientContext`.

---

## 8. Performance Evaluation

### 8.1 Benchmark Environment

- **CPU:** Intel(R) Core(TM) i5-10300H @ 2.50GHz
- **OS / Kernel:** Linux `6.18.58.1-microsoft-standard-WSL2`
- **Compiler / Flags:** C++17 (`-O2`)
- **Pinning:** Server pinned to core 0, `redis-benchmark` pinned to core 2 over TCP loopback (`127.0.0.1:6379`).

```bash
# Server
taskset -c 0 ./build-profile/kvcache

# Warm-up
taskset -c 2 redis-benchmark -h 127.0.0.1 -p 6379 -t set -n 500000 -r 100000 -c 50 -d 64 -P 16 -q

# Measurement (GET)
taskset -c 2 redis-benchmark -h 127.0.0.1 -p 6379 -t get -n 50000000 -r 100000 -c 50 -d 64 -P 15
```

### 8.2 Single-Command Optimization Progression (`GET`)

Workload: 100K keyspace, 64-byte payload, 50 concurrent clients, pipeline 15.

| Stage | Change | Throughput (`GET` RPS) | `p50` | `p95` | `p99` | Speedup |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| 0 | Initial baseline (`std::string` parser + `std::unordered_map`) | 485,159 req/s | 1.495 ms | — | — | 1.00× |
| 1–2 | Conditional `epoll_ctl` (`EPOLLOUT` only when `writer_blocked`) + zero-copy `read_data` & `get_value` | 545,227 req/s | 1.303 ms | — | — | 1.12× |
| 3 | `ClientContext*` in `epoll_event.data.ptr` (removed fd hash lookup) | 575,566 req/s | 1.295 ms | — | — | 1.19× |
| 4 | Flattened zero-copy `string_view` `RESPParser` + reusable `cmd_args` | 1,317,697 req/s | 0.543 ms | — | — | 2.72× |
| 5 | Custom `FlatHashMap` (`h2` control tags + FNV-1a 64-bit / Murmur3 finalizer) | 1,525,227 req/s | 0.447 ms | — | — | 3.14× |
| 6 | `InlineKey` (64B inline buffer; `memcmp` dropped 13.95% → 1.93%) | 1,608,597 req/s | 0.415 ms | 0.631 ms | 0.895 ms | 3.32× |
| 7 | Inline value storage (64B inline buffer; `memmove` dropped 15.16% → 1.53%) | **1,720,756 req/s** | **0.223 ms** | **0.471 ms** | **0.719 ms** | **3.55×** |

Stage 7 full latency summary: `min = 0.072 ms`, `avg = 0.263 ms`, `p50 = 0.223 ms`, `p95 = 0.471 ms`, `p99 = 0.719 ms`, `max = 4.471 ms`.

### 8.3 Single-Command Benchmarks (Other Commands) — *Pending*

`SET`, `DEL`, `EXISTS`, and `PING` benchmarks will be recorded under `benchmarks/` following the same methodology.

### 8.4 Capacity Testing — *Pending*

Evaluating sustainable connection capacity by scaling concurrent clients (`1 → 2 → 4 → 8 → 16 → 32 → ...`) to identify the single-core saturation knee point is pending.

### 8.5 Mixed Workload — *Pending*

Evaluating a state-stable mixed workload (e.g., 70% `GET`, 20% `SET`, 5% `EXISTS`, 5% `DEL`) at low, near-knee, and high load is pending.

### 8.6 Profiling Summary & Next Steps

At Stage 7, userspace overhead outside `Store::get_value` (`28.82%`) is minimal: `RESPParser` (`3.25%`), `QueryExecuter` (`3.06%`), `__memcmp_avx2_movbe` (`2.72%`), `std::from_chars` (`2.57%`), `__memmove_avx_unaligned_erms` (`1.53%`), and `std::string::_M_append` (`1.53%`). The remaining CPU time is dominated by the Linux kernel TCP/IP stack.

Future optimization candidates:

1. **Hashing:** Evaluate an 8-byte word-at-a-time hash against FNV-1a 64-bit inside `FlatHashMap`.
2. **Multi-core scaling:** Evaluate a thread-per-core architecture (`SO_REUSEPORT` or partitioned keyspace) once single-core benchmarks for all commands are complete.