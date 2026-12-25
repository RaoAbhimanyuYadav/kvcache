```` bash

# GET PROFILE
taskset -c 0 ./kvcache

# warm-up  500k writes across 100k keys
taskset -c 2 redis-benchmark -h 127.0.0.1 -p 6379 -t set -n 500000 -r 100000 -c 50 -d 64 -P 16 -q

# test 5 Million
taskset -c 2-3 redis-benchmark -h 127.0.0.1 -p 6379 -t get -n 5000000 -r 100000 -c 50 -d 64 -P 16 -q

perf stat -d -p $(pidof kvcache) -- sleep 10

perf record -F 999 -g --call-graph fp -p $(pidof kvcache) -- sleep 10

perf report --no-children -n -g none --stdio | head -n 35


````