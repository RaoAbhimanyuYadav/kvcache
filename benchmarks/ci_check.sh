#!/usr/bin/env bash
set -euo pipefail

# --- CONFIGURATION ---
# Define your baseline throughput for GET requests (requests per second)
BASELINE_GET_RPS="${CI_BASELINE_RPS:-50000}" 
THRESHOLD_PCT=80

# Calculate the minimum acceptable throughput
MIN_ACCEPTABLE_RPS=$(( BASELINE_GET_RPS * THRESHOLD_PCT / 100 ))

echo "=== Starting Redis CI Performance Check ==="
echo "Baseline Throughput: $BASELINE_GET_RPS rps"
echo "Minimum acceptable threshold (${THRESHOLD_PCT}%): $MIN_ACCEPTABLE_RPS rps"
echo "------------------------------------"

# --- WARMUP ---
echo "Warming up server..."
redis-benchmark -h 127.0.0.1 -p 6379 -n 20000 -c 10 -t set,get -r 20000 -q > /dev/null

# --- RUN BENCHMARK ---
echo "Running redis-benchmark..."
# Execute the benchmark. Note: -t set,get runs both if you want to test both.
# We map stderr to stdout so we can catch connection issues in the same variable.
CURRENT_OUTPUT=$(redis-benchmark -h 127.0.0.1 -p 6379 -n 100000 -c 10 -t set,get -r 20000 --csv 2>&1)

echo "$CURRENT_OUTPUT"
echo "------------------------------------"

# --- PARSE & VALIDATE ---
GET_RPS=$(echo "$CURRENT_OUTPUT" | grep -i '"GET"' | cut -d',' -f2 | tr -d '"' | cut -d'.' -f1 || true)
SET_RPS=$(echo "$CURRENT_OUTPUT" | grep -i '"SET"' | cut -d',' -f2 | tr -d '"' | cut -d'.' -f1 || true)

if [ -z "$GET_RPS" ] || ! [[ "$GET_RPS" =~ ^[0-9]+$ ]]; then
    echo "ERROR: Failed to parse GET throughput. Output was:"
    echo "$CURRENT_OUTPUT"
    exit 1
fi

echo "Current SET Throughput: ${SET_RPS:-N/A} rps"
echo "Current GET Throughput: $GET_RPS rps"

if [ "$GET_RPS" -lt "$MIN_ACCEPTABLE_RPS" ]; then
    echo "❌ REGRESSION DETECTED!"
    echo "GET performance dropped below the ${THRESHOLD_PCT}% threshold ($MIN_ACCEPTABLE_RPS rps)."
    exit 1
else
    echo "✅ PERFORMANCE CHECK PASSED!"
    exit 0
fi