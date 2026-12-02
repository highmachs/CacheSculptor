# CacheSculptor

**Deterministic C++23 Memory-Layout Profiler, Field-Level Attribution Engine, and Statistical Patch Validator**

[![CI](https://github.com/OWNER/CacheSculptor/actions/workflows/ci.yml/badge.svg)](https://github.com/OWNER/CacheSculptor/actions/workflows/ci.yml)

CacheSculptor detects costly CPU cache-line contention (**false sharing**, **true sharing**, **hot/cold bloat**, and **AoS-to-SoA opportunities**), maps raw runtime memory accesses back to exact C++ struct fields using Clang AST layouts + PDB/DWARF symbol cross-checks, refuses unsafe types statically, and accepts patches **only** after isolated `git worktree` builds, ASan/UBSan sanitizers, semantic equivalence checks, and CPU-pinned paired bootstrap benchmarks pass.

> **Core Principle:** *AI proposes offline. Deterministic compilers, sanitizers, and paired statistics decide.*

---

## Verified Highlights (Measured on Intel i7-14700HX, LLVM/Clang 23.1.7)

| Metric | Measured Result | PRD Budget | Evidence |
| --- | --- | --- | --- |
| **False-sharing `p99` latency ratio** (`fs_adjacent`) | **`0.4968`** `[0.4316, 0.5788]` (**50.3% reduction**) | `<= 0.90` | [evidence_fs_adjacent.json](docs/examples/evidence_fs_adjacent.json) |
| **Throughput speedup** (`fs_adjacent_padded`) | **`1.986x`** `[1.711x, 2.277x]` (up to **`2.24x`** in `optimize`) | `>= 0.98` | [RESULTS.md](docs/RESULTS.md) |
| **Contention reduction** (real `sw_cache_sim`) | **`0.001727`** (**99.83% fewer ownership changes**) | `<= 0.70` | [RESULTS.md](docs/RESULTS.md) |
| **Attribution corpus** (`44` labelled cases) | **`100%` precision / `100%` recall / `100%` field accuracy** | `>= 95%` | [expected.json](tests/attribution/expected.json) |
| **Safety refusal corpus** (`9` standalone `.cpp` targets) | **`9/9` exited `2`** (`0` unsafe patches accepted) | `0` accepted | [refusal_test.cpp](tests/safety_refusal/refusal_test.cpp) |
| **Sanitizers & Unit Tests** (`release` + `asan+ubsan`) | **`16/16` CTest passed** on both presets | `100%` pass | [CMakeLists.txt](CMakeLists.txt) |
| **Local LLM Schema Planning** (`qwen3:4b`, 100 trials) | **`100/100` valid**, `P50=1.98s`, `P95=3.02s` | `>= 95/100`, `<= 8s` | [S4.md](docs/spikes/S4.md) |

---

## Architecture Pipeline

```mermaid
flowchart LR
    A["C++23 Target + TrackedAllocator"] --> B["sculpt profile (SanitizerCoverage)"]
    B --> C["samples.bin + objects.json"]
    C --> D["Clang AST (-fdump-record-layouts) + PDB/DWARF Check"]
    D --> E["sculpt analyze (SARIF 2.1.0 + Perfetto Chrome Trace)"]
    E --> F{"Static Refusal Gate (exit 2)"}
    F -- "Safe" --> G["Planner (Template 64/128 or Local LLM)"]
    G --> H["Rewriter -> git worktree wt/slot0"]
    H --> I["Build + CTest + ASan/UBSan + Equivalence"]
    I --> J["Sandboxed Paired Bootstrap (A/A -> 30-pair A/B -> Confirm)"]
    J --> K["Accept (evidence.json) or Discard"]
```

---

## Quick Start (Windows 11 / Clang 23 + Ninja + sccache)

```powershell
# 1. Configure & build Release, Trace, and ASan+UBSan presets
cmake --preset windows-clang23-release && cmake --build --preset windows-clang23-release
cmake --preset windows-clang23-trace   && cmake --build --preset windows-clang23-trace
cmake --preset windows-clang23-asan    && cmake --build --preset windows-clang23-asan

# 2. Run the full test suite (16 tests including 44-case attribution & 9 E2E safety refusals)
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
