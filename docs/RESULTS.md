# CacheSculptor Verification Results

## Environment & Toolchain (`sculpt doctor`)
- **Host CPU Topology**: Intel Hybrid (8 P-cores, 12 E-cores; 20 physical cores, 28 logical CPUs)
- **Power**: AC connected (`ac_power: true`)
- **Compiler & Linker**: `clang-cl` 23.1.7 (`x86_64-pc-windows-msvc`), `lld-link` 23.1.7, `llvm-pdbutil` 23.1.7, `llvm-dwarfdump` 23.1.7, `sccache` 0.20.1 (`toolchain_ok: true`)
- **Active Backends**: `sw` (`available`, `1.0.0`, trial passed); `etw` (`Windows Performance Recorder (ETW)` probe — `absent` without elevated Admin); `perf` (`linux_perf` probe — `absent` on Windows); `vtune`, `uprof` (`absent`)
- **GPU / LLM**: RTX 4060 Laptop GPU (`available`), local Ollama `qwen3:4b` (`100/100` schema-valid, `P95=3.022s`)

## CTest & Sanitizer Verification
- **`windows-clang23-release`**: **17/17 Passed (100%)**
- **`windows-clang23-asan`** (`-fsanitize=address,undefined -fno-sanitize-recover=all`): **17/17 Passed (100%)**
- **Linux Docker `ubuntu:24.04` TSan** (`clang++ 18.1.3 -stdlib=libc++ -fsanitize=thread`): **17/17 Passed (100%)**
- **`attribution_test`** (`tests/attribution/expected.json`, 44 labelled cases):
  - `TP=32`, `TN=12`, `FP=0`, `FN=0`
  - **Precision:** `1.000` (budget `>= 0.95`)
  - **Recall:** `1.000` (budget `>= 0.95`)
  - **Exact field attribution:** `1.000` (budget `>= 0.95`)
- **`refusal_test`** (`tests/safety_refusal/cases/`, 9 standalone `.cpp` targets):
  - `virtuals.cpp`, `union_member.cpp`, `bitfield.cpp`, `offsetof_size.cpp`, `memcpy_serial.cpp`, `aliasing_cast.cpp`, `aggregate_init.cpp`, `exported_abi.cpp`, `template_struct.cpp` — **9/9 exited `2` via `sculpt optimize`** (0 unsafe patches accepted).

## End-to-End Suite (`benchmarks/run_suite.ps1`)
Executed on branch `dev`:

### 1. Fixture Attribution (`sculpt profile` + `sculpt analyze`)
| Fixture | Finding Kind | Struct | Attributed Field(s) | Action |
| --- | --- | --- | --- | --- |
| `hot_cold_bench.exe` | `hot_cold` | `OrderRecord` | `price` (`access_share=0.922`) | `patchable` |
| `aos_soa_bench.exe` | `aos_soa` | `Particle` | `x` (`access_share=0.842`) | `patchable` |

### 2. Paired Sandboxed Comparisons (`sculpt compare`)
- **False Sharing (`fs_adjacent.exe` vs `fs_adjacent_padded.exe`, 30 pairs + 30-pair confirmation, 10M ops, seed `20261201`)**:
  - **Evidence SHA-256:** `27fb3725e05337f138eb683952d69cdfa26cbbfc648adf9a87e684c40ef23e80`
  - **A/A Gate (10 pairs):** **PASSED**
  - **p99 Ratio:** `0.4968` `[0.4316, 0.5788]` (**50.3% p99 latency reduction**, upper 95% bound `0.5788 <= 0.90`)
  - **Throughput Ratio:** `1.9861` `[1.7114, 2.2770]` (**1.99x throughput**, lower 95% bound `1.7114 >= 0.98`)
  - **Contention Ratio (real `sw_cache_sim`):** `0.001727` `[0.001727, 0.001727]` (**99.83% reduction**, upper bound `0.0017 <= 0.70`)
  - **30-Pair Confirmation Run:** **PASSED**
  - **Decision:** **`accepted`** (`reason: passed`, exit `0`).
- **AoS -> SoA (`aos_soa_bench.exe` vs `aos_soa_opt.exe`, 30 pairs, 5M ops, 1s pause)**:
  - **p99 Ratio:** `0.1755` `[0.1660, 0.1840]` (**82.4% p99 latency reduction**)
  - **Throughput Ratio:** `5.201` `[4.914, 5.513]` (**5.20x throughput**)
  - **Decision:** **`accepted`** (exit `0`).
- **Hot/Cold Split (`hot_cold_bench.exe` vs `hot_cold_split.exe`, 30 pairs, 50M ops, 1s pause)**:
  - **A/A Gate (10 pairs):** Failed (`p99 ratio=0.9581 [0.8339, 1.1058]`, exit `4`) due to background host variance exceeding the strict A/A tolerance.

### 3. Open-Source Benchmark (`rigtorp/SPSCQueue` @ `cd49c7c`)
Command: `spsc_queue_bench.exe --warmup 100000 --ops 5000000 --cpus 0,2`
- `ops=5000000`, `p50_ns=96`, `p95_ns=96`, `p99_ns=96`, `ops_per_s=10407564`, `digest=00000bd2cc3baa60`, `migrated=false`

### 4. Layout Lock CI Gate (`sculpt assert`)
- `sculpt assert --run runs/suite/fs_adjacent --lock runs/suite/layout.lock.json --target fixtures/false_sharing/sculpt.target.json`: **PASSED** (exit `0`).
