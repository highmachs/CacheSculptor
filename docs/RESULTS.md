# CacheSculptor Verification Results

All unit, attribution, refusal, and fixture tests were executed on Windows 11 via CMake + Ninja + CTest:

- `sample_record_test`: Passed
- `mvp_test`: Passed
- `fs_adjacent`: Passed
- `fs_plain`: Passed
- `fs_array`: Passed
- `fs_true_sharing`: Passed
- `v1_test`: Passed
- `attribution_test`: Passed
- `refusal_test`: Passed

Total: 9/9 CTest targets passing (100%).

## Live 30-Pair Benchmark (`fs_adjacent.exe` vs `fs_adjacent_padded.exe`, seed `20261201`)
- **Decision:** `accepted` (`reason: passed`)
- **p99 Latency Ratio:** `0.3051` (95% CI `[0.2884, 0.3244]`) — ~69.5% reduction
- **Throughput Ratio:** `3.2258x` (95% CI `[3.0399, 3.4037]`)
- **Note on External Tooling:** `clang-cl` (LLVM 23.1.6) and `llama-server` (Qwen3.5-4B-Q4_K_M) are not installed on this host (`sculpt doctor` reports `vtune`/`uprof`/`etw`/`perf` as `absent`).

## Real Open-Source Target (`rigtorp/SPSCQueue`)
- **Repository:** `https://github.com/rigtorp/SPSCQueue` (cloned into `benchmarks/external/SPSCQueue`, built with CMake + Ninja + GCC 15.2.0).
- **Harness:** `benchmarks/spsc_queue_bench.cpp` (`SPSCQueue<uint64_t>` producer/consumer).
- **Observation:** Unpinned 10-pair A/A run at `100,000` ops showed `p99_ns` variance (`13` ns to `162` ns), demonstrating why CacheSculptor's P-core pinning and 30-pair A/A gate are required before accepting any patch.
