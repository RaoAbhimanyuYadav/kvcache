## BENCHMARK
```bash

# -P pipeline each of the 50 clients sends 1 request and waits for 1 reply before sending the next
# -P 1 for optimising network layer
# -P 16 optimize your C++ cache engine, each client sends 16 requests in a single TCP write
# -d 64 Value size — default is 3 bytes
# -t set / -t get: Runs only one command type at a time so your perf profile isn't a mix of reads and writes.
# -r 100000: Picks random keys between 0 and 99,999. After the 500k SET warmup, ~99.3% of these keys exist, so your GET run actually profiles cache hits.
# -n 5000000: Sends 5 million requests so the benchmark stays alive long enough for perf to collect a clean 10-second sample.
# -c 50: Opens 50 concurrent client connections to keep your epoll loop fed.
# -q: Quiet mode—prints just the final requests-per-second (RPS) without noisy progress bars.
redis-benchmark -h 127.0.0.1 -p 6379 -t set -n 500000 -r 100000 -c 50 -d 64 -P 1 -q

redis-benchmark -h 127.0.0.1 -p 6379 -t get -n 50000000 -r 100000 -c 50 -d 64 -P 15 

```


