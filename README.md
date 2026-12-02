<div align="center">

# CacheSculptor

**Deterministic C++23 Memory-Layout Profiler, Field-Level Attribution Engine, and Statistical Patch Validator**

[![CI](https://github.com/highmachs/CacheSculptor/actions/workflows/ci.yml/badge.svg)](https://github.com/highmachs/CacheSculptor/actions/workflows/ci.yml)
![C++23](https://img.shields.io/badge/C%2B%2B-23-00599C?logo=cplusplus&logoColor=white)
![Clang 23](https://img.shields.io/badge/LLVM%2FClang-23.1.7-262D3A?logo=llvm&logoColor=white)
![Sanitizers](https://img.shields.io/badge/ASan%20%2B%20UBSan%20%2B%20TSan-17%2F17%20Passing-2ea44f)
![Platform](https://img.shields.io/badge/Windows%2011%20%7C%20Linux-x86__64-0078D6)

*AI proposes offline. Deterministic compilers, sanitizers, and paired bootstrap statistics decide.*

</div>

---

## Why CacheSculptor?

Hardware profilers like VTune and `perf` tell you *which cache line* or *which function* is hot, but closing the loop—mapping contention to exact C++ struct fields, rejecting unsafe transforms, applying layout patches cleanly, and proving `p99` tail-latency wins without thermal or scheduler bias—is usually manual and error-prone.

**CacheSculptor** automates the full loop end-to-end:
1. **Traces** tracked heap/stack objects via compiler instrumentation (`SCULPT_TRACE`) into a unified 64-byte binary sample format (`samples.bin`).
2. **Attributes** contention to exact struct fields using **Clang AST record layouts** (`-fdump-record-layouts`) cross-checked against **PDB** (`llvm-pdbutil`) / **DWARF** (`llvm-dwarfdump`).
3. **Refuses** unsafe structs statically (`exit 2` on virtuals, unions, bitfields, `memcpy`, `offsetof`, `reinterpret_cast`, aggregate init, exported ABI, templates).
4. **Rewrites & Validates** safe structs (`align_field`, `split_hot_cold`, `aos_to_soa`) inside isolated `git worktree` slots (`wt/slot0`), gated by **Release CTest**, **ASan + UBSan**, semantic `digest` equivalence, and a **Windows Job Object** sandboxed paired benchmark (`10`-pair A/A → `30`-pair A/B → `30`-pair confirmation).
5. **Guards CI** (`sculpt assert`) with `layout.lock.json` so shared cache lines never regress silently.

---

## Verified Highlights (Intel i7-14700HX · LLVM/Clang 23.1.7)

| Metric | Measured Result | PRD Budget | Evidence |
| --- | --- | --- | --- |
| **False-sharing `p99` latency ratio** (`fs_adjacent`) | **`0.4968`** `[0.4316, 0.5788]` (**50.3% reduction**) | `<= 0.90` | [evidence_fs_adjacent.json](docs/examples/evidence_fs_adjacent.json) |
| **Throughput speedup** (`fs_adjacent_padded`) | **`1.986x`** `[1.711x, 2.277x]` (up to **`2.24x`** in `optimize`) | `>= 0.98` | [RESULTS.md](docs/RESULTS.md) |
| **Contention reduction** (real `sw_cache_sim`) | **`0.001727`** (**99.83% fewer ownership changes**) | `<= 0.70` | [RESULTS.md](docs/RESULTS.md) |
| **Attribution corpus** (`44` labelled cases) | **`100%` precision · `100%` recall · `100%` field accuracy** | `>= 95%` | [expected.json](tests/attribution/expected.json) |
| **Safety refusal corpus** (`9` standalone `.cpp` targets) | **`9/9` exited `2`** (`0` unsafe patches accepted) | `0` accepted | [refusal_test.cpp](tests/safety_refusal/refusal_test.cpp) |
| **AoS → SoA `p99` & throughput** (`aos_soa_bench` vs `aos_soa_opt`) | **`0.1755`** `[0.1660, 0.1840]` (**`5.201x`** throughput) | `<= 0.90`, `>= 0.98` | [RESULTS.md](docs/RESULTS.md) |
| **Sanitizers & Unit Tests** (`release`, `asan+ubsan`, Docker `tsan`) | **`17/17` CTest passed** on all 3 presets | `100%` pass | [CMakeLists.txt](CMakeLists.txt) |
| **Local LLM Schema Planning** (`qwen3:4b`, 100 trials) | **`100/100` valid** · `P50=1.98s` · `P95=3.02s` | `>= 95/100`, `<= 8s` | [S4.md](docs/spikes/S4.md) |

---

## Architecture Pipeline

```mermaid
flowchart LR
    A["C++23 Target + TrackedAllocator"] --> B["sculpt profile (SanitizerCoverage)"]
    B --> C["samples.bin + objects.json"]
    C --> D["Clang AST + PDB/DWARF Cross-Check"]
    D --> E["sculpt analyze (SARIF 2.1.0 + Perfetto Trace)"]
    E --> F{"Static Refusal Gate (exit 2)"}
    F -- "Safe" --> G["Planner (Template 64/128 or Local LLM)"]
    G --> H["Rewriter -> git worktree wt/slot0"]
    H --> I["Build + CTest + ASan/UBSan + Equivalence"]
    I --> J["Sandboxed Paired Bootstrap (A/A -> 30-pair A/B -> Confirm)"]
    J --> K["Accept (evidence.json) or Discard"]
```

---

## Quick Start

```powershell
git clone https://github.com/highmachs/CacheSculptor.git
cd CacheSculptor

# 1. Configure & build Release, Trace, and ASan+UBSan presets
cmake --preset windows-clang23-release && cmake --build --preset windows-clang23-release
cmake --preset windows-clang23-trace   && cmake --build --preset windows-clang23-trace
cmake --preset windows-clang23-asan    && cmake --build --preset windows-clang23-asan

# 2. Run the full test suite (17 tests including 44-case attribution & 9 E2E safety refusals)
ctest --test-dir build/windows-clang23-release --output-on-failure
ctest --test-dir build/windows-clang23-asan --output-on-failure

# 3. Run the 60-second end-to-end demo (doctor -> profile -> analyze -> optimize --dry-run)
.\scripts\demo.ps1

# 4. Run the full benchmark & verification suite
.\benchmarks\run_suite.ps1
```

---

## CLI Reference

| Command | Purpose |
| --- | --- |
| `sculpt doctor` | Verifies CPU P/E-core topology, AC power, `toolchain.lock.json` SHA-256 hashes, 2s backend trials, and GPU/LLM availability |
| `sculpt build` | Configures and builds a CMake preset |
| `sculpt profile` | Executes target under `SCULPT_TRACE`, producing 64-byte `samples.bin` + `objects.json` + `run.json` |
| `sculpt analyze` | Extracts Clang AST + PDB/DWARF layouts and emits `findings.json`, `--sarif`, and `--chrome-trace` (for `ui.perfetto.dev`) |
| `sculpt optimize` | Enforces static refusal rules (`exit 2`), rewrites in `wt/slot0`, runs ASan/UBSan + paired benchmarks, and writes `evidence.json` |
| `sculpt compare` | Runs 10-pair A/A gate + 30-pair randomized A/B + 30-pair confirmation inside a Windows Job Object sandbox |
| `sculpt assert` | CI layout lockfile gate (`layout.lock.json`) that fails (`exit 1`) on size/align/offset drift or unlisted shared cache lines |

---

## Documentation
- [Architecture](docs/ARCHITECTURE.md) · [Specification](docs/SPECIFICATION.md) · [Benchmarks](docs/BENCHMARKS.md) · [Security](docs/SECURITY.md)
- [Verified Results](docs/RESULTS.md) · [`rigtorp/SPSCQueue` Case Study](docs/CASE_STUDY_SPSC.md)
- [Spikes S1–S4](docs/spikes/S4.md) · [Example Evidence Bundle](docs/examples/evidence_fs_adjacent.json) · [Example SARIF 2.1.0](docs/examples/findings.sarif)
