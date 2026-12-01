# CacheSculptor Verification Results

## Hardware & Environment (`sculpt doctor`)
- **CPU Topology**: 8 P-cores, 12 E-cores (20 physical cores, 28 logical CPUs)
- **Power**: AC connected (`ac_power: true`)
- **Backends**: `sw` (`available`, `1.0.0`); `vtune`, `etw`, `uprof`, `perf` (`absent`)

## Measured False-Sharing Benchmark (`fs_adjacent` vs `fs_adjacent_padded`)
Command: `--warmup 100000 --ops 1000000`

| Binary | `p99_ns` | `ops_per_s` | `digest` | `migrated` |
| --- | ---: | ---: | --- | --- |
| `fs_adjacent.exe` (unpadded) | 44 | 45,109,966 | `315920` | `false` |
| `fs_adjacent_padded.exe` (`alignas(64)`) | 11 | 180,448,414 | `315920` | `false` |

Observed speedup: **4.00x** throughput (`44 ns` -> `11 ns` per op) with identical semantic `digest` (`315920`).

## CTest Suite (14/14 Passing)
- `sample_record_test`, `mvp_test`, `fs_adjacent`, `fs_plain`, `fs_array`, `fs_true_sharing`, `v1_test`, `attribution_test`, `refusal_test`, `hot_cold_bench`, `aos_soa_bench`, `lob_bench`, `v3_test`, `v3_stats_test` — **14/14 Passed (100%)**.
