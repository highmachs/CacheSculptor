# CacheSculptor Verification Results

## Environment & Toolchain (`sculpt doctor`)
- **Host CPU Topology**: Intel Hybrid (8 P-cores, 12 E-cores; 20 physical cores, 28 logical CPUs)
- **Power**: AC connected (`ac_power: true`)
- **Compiler & Linker**: `clang-cl` 23.1.7 (`x86_64-pc-windows-msvc`), `lld-link` 23.1.7, `llvm-pdbutil` 23.1.7, `llvm-dwarfdump` 23.1.7, `sccache` 0.20.1 (`toolchain_ok: true`)
- **Active Backends**: `sw` (`available`, `1.0.0`, 111 ms trial passed); `vtune`, `etw`, `uprof`, `perf` (`absent`)
- **GPU / LLM Gate**: RTX 4060 Laptop GPU (`available`), `llama-server` (`127.0.0.1:8080`, `absent` — Phase 7 gated)

## CTest & Sanitizer Verification
- **`windows-clang23-release`**: **16/16 Passed (100%)**
- **`windows-clang23-asan`** (`-fsanitize=address,undefined -fno-sanitize-recover=all`): **16/16 Passed (100%)**
- **`attribution_test`** (`tests/attribution/expected.json`, 44 labelled cases):
  - `TP=32`, `TN=12`, `FP=0`, `FN=0`
  - **Precision:** `1.000` (budget `>= 0.95`)
  - **Recall:** `1.000` (budget `>= 0.95`)
  - **Exact field attribution:** `1.000` (budget `>= 0.95`)
- **`refusal_test`** (`tests/safety_refusal/cases/`, 9 standalone `.cpp` targets):
  - `virtuals.cpp`, `union_member.cpp`, `bitfield.cpp`, `offsetof_size.cpp`, `memcpy_serial.cpp`, `aliasing_cast.cpp`, `aggregate_init.cpp`, `exported_abi.cpp`, `template_struct.cpp` — **9/9 exited `2` via `sculpt optimize`** (0 unsafe patches accepted).

## End-to-End Suite (`benchmarks/run_suite.ps1`)
Executed on commit `3b28114` (branch `dev`):

### 1. Fixture Attribution (`sculpt profile` + `sculpt analyze`)
| Fixture | Finding Kind | Struct | Attributed Field(s) | Action |
| --- | --- | --- | --- | --- |
| `hot_cold_bench.exe` | `hot_cold` | `OrderRecord` | `price` (`access_share=0.922`) | `patchable` |
| `aos_soa_bench.exe` | `aos_soa` | `Particle` | `x` (`access_share=0.842`) | `patchable` |

### 2. Paired Sandboxed Comparison (`sculpt compare`, 30 pairs, 5M ops, seed `20261201`)
- **Targets:** `fs_adjacent.exe` vs `fs_adjacent_padded.exe`
- **Evidence SHA-256:** `52c30506cead1036bbac8b78e6410992b224e954f815c8a7e7840d8bd523f91b`
- **Contention Ratio (real `sw_cache_sim`):** `0.000778` `[0.000778, 0.000778]` (99.92% reduction in cross-thread cache-line ownership changes; passes `<= 0.70`)
- **p99 Ratio:** `0.9970` `[0.9821, 1.0139]`
- **Throughput Ratio:** `1.0069` `[0.9928, 1.0200]`
- **Decision:** `rejected` (`reason: p99_bound` — published transparently per PRD policy).

### 3. Open-Source Benchmark (`rigtorp/SPSCQueue` @ `cd49c7c`)
Command: `spsc_queue_bench.exe --warmup 100000 --ops 5000000 --cpus 0,2`
- `ops=5000000`, `p50_ns=99`, `p95_ns=99`, `p99_ns=99`, `ops_per_s=10021595`, `digest=00000bd2cc3baa60`, `migrated=false`

### 4. Layout Lock CI Gate (`sculpt assert`)
- `sculpt assert --run runs/suite/fs_adjacent --lock runs/suite/layout.lock.json --target fixtures/false_sharing/sculpt.target.json`: **PASSED** (exit `0`).
