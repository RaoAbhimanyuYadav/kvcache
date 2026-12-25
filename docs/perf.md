### SETUP

```bash
sudo apt update
sudo apt install linux-tools-common linux-tools-generic

ls -la /usr/lib/linux-tools/ /usr/bin/perf* 2>/dev/null

sudo ln -sf /usr/lib/linux-tools-6.8.0-155/perf /usr/local/bin/perf
# OR
sudo ln -sf /usr/lib/linux-tools/*/perf /usr/local/bin/perf

sudo setcap "cap_perfmon,cap_sys_ptrace=ep" /usr/lib/linux-tools-6.8.0-155/perf

perf --version
uname -r
getcap "$(readlink -f "$(which perf)")"

sudo apt update && sudo apt install -y git perl
git clone https://github.com/brendangregg/flamegraph
sudo ln -sf ~/flamegraph/stackcollapse-perf.pl /usr/local/bin/stackcollapse-perf.pl
sudo ln -sf ~/flamegraph/flamegraph.pl /usr/local/bin/flamegraph.pl

perf script | stackcollapse-perf.pl | flamegraph.pl --title "kvcache CPU Profile" > kvcache.svg
explorer.exe kvcache.svg
```


### BUILD
```bash
cmake -S . -B build-profile -DCMAKE_BUILD_TYPE=RelWithDebInfo 

cmake --build build-perf -j
```

### PERF COMMAND
``` bash
perf stat -d -p $(pidof kvcache) -- sleep 10
# -d detailed Adds extra L1 data cache and last-level cache (LLC) load/miss counters

perf record -F 999 -g --call-graph fp -p $(pidof kvcache) -- sleep 10
# --call-graph fp: Tells perf to unwind stacks by walking the CPU frame pointer (fp)


perf report --no-children -n -g none --stdio | head -n 35
# --no-children: By default, perf shows two percentages: Children (time in a function plus everything it called) and Self (time strictly inside that function). --no-children hides the cumulative column and sorts purely by Self, so your top lines are the actual leaf functions burning CPU instead of main() or your epoll loop.
# -n (--show-nr-samples): Adds a Samples column showing the raw count of how many times perf caught the CPU inside each function (e.g., 1,420 samples out of 9,990 total). This is a quick sanity check: if a function shows 12% but only has 3 samples, your recording was too short and the data is just statistical noise.
# --stdio: Prints the report as plain text directly to your terminal instead of opening perf's interactive full-screen TUI (ncurses) browser. This lets you pipe the output to head -n 35, grep, or copy-paste it easily.
# -g none: Hides the call-graph trees(who called a specific hot function) so each function takes just one line

perf report --no-children -n --stdio -s symbol --symbol-filter=__memmove_avx_unaligned_erms | head -n 30
# --symbol-filter=...: Tells perf to show only that one function and its call tree, so you can see whether __memmove is coming from

perf report --no-children -n --stdio | grep -A 25 "__memmove_avx_unaligned_erms"
# If you want to see where the other 1.39% of __memmove is coming from, grep is cleaner than --symbol-filter



```


### EXTRA
``` bash
ps aux | grep kvcache | grep -v grep | awk '{print $2}'
# or
pidof kvcache

```