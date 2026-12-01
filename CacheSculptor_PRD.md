# CacheSculptor PRD, Roadmap and Build Checklist

Prepared for Light Yagami · Dec 1, 2026 · @Light Yagami

## Read first: where the brief is wrong

Build the software tracer first. On Windows it is the only path in this plan that reliably gives you a runtime address you can map to a struct field. Treat hardware profilers as corroboration until a spike proves otherwise.

| # | Brief says | Reality | Design change |
| --- | --- | --- | --- |
| 1 | LLVM 23.1.4 | [23.1.6 shipped 17 Nov; 23.1.7 is scheduled for 1 Dec](https://llvm.org/) | Pin 23.1.6. Move to 23.1.7 only after fixtures pass |
| 2 | CMake presets v9+ | [CMake 4.5 supports schema 13](https://cmake.org/cmake/help/latest/release/4.5.html) | Use `"version": 13` |
| 3 | VTune 2026.7.0 | [Release notes list 2026.6 as newest](https://www.intel.com/content/www/us/en/developer/articles/release-notes/vtune-profiler/current.html). I found no 2026.7.0 | Pin 2026.6; `doctor` records the real version |
| 4 | VTune maps samples to objects | [Memory object analysis is Linux only. Windows can group by cache line](https://www.intel.com/content/www/us/en/docs/vtune-profiler/user-guide/2026-1/memory-usage-view.html) | Spike S1 before writing the adapter |
| 5 | `cpu_core` aware on Windows | `cpu_core` is a Linux PMU name | Classify cores with `EfficiencyClass` |
| 6 | AMD IBS works on any native Windows | [uProf 5.3 disables EBP and IBS under Hyper-V](https://docs.amd.com/r/en-US/63856-uProf-release-notes/6.1.-CPU-Profiling) | Assume the same for 6.0 until a probe proves otherwise |
| 7 | ETW gives LLC miss attribution | I found no documented data address in ETW PMC samples | ETW reports counters and instruction pointers only |
| 8 | Hyper-V always blocks counters | [Windows hosts have had Intel PMU access since version 1809](https://github.com/MicrosoftDocs/windowsserverdocs/blob/main/WindowsServerDocs/virtualization/hyper-v/manage/Performance-Monitoring-Hardware.md) | Probe by collecting; never infer from the VBS flag |
| 9 | CPU Sets pin strictly | [CPU Sets are soft affinity](https://learn.microsoft.com/en-us/windows/win32/procthread/cpu-sets) | Use a hard affinity mask and reject migrated runs |
| 10 | TSan where supported | [Windows is not on the TSan platform list](https://clang.llvm.org/docs/ThreadSanitizer.html) | Run TSan in WSL2 |
| 11 | `Sample` is cleanly 64 bytes | Fields end at byte 52, leaving 12 unnamed bytes in your binary log | `pad[9]` plus `static_assert` |
| 12 | `field_offset = address - base` | Wrong for arrays | `rel % sizeof(T)`; element is `rel / sizeof(T)` |
| 13 | Strict JSON schema is enough | [Grammar can be skipped while thinking is on](https://github.com/ggml-org/llama.cpp/issues/20345) | Disable thinking and validate again in Python |
| 14 | Custom LLVM pass for tracing | [Clang already has load and store callbacks](https://llvm.org/docs/doxygen/SanitizerCoverage_8cpp_source.html) | Try the built in flags first (spike S2) |
| 15 | Benchmarks prove a patch | They give statistical evidence; tests and sanitizers only find bugs on paths they run | Report confidence, never proof |

### Version pins on 1 December 2026

| Component | Pin | Status |
| --- | --- | --- |
| LLVM / Clang | 23.1.6 | Checked |
| MSVC Build Tools | [14.52 LTS, Visual Studio 2026 18.12, `/std:c++23`](https://devblogs.microsoft.com/cppblog/msvc-build-tools-version-14-52-now-generally-available/) | Checked |
| CMake | [4.5.1](https://en.wikipedia.org/wiki/CMake) | Checked, secondary source |
| VTune | 2026.6 | Checked |
| AMD uProf | [6.0.1520](https://github.com/spack/spack-packages/pull/7666) | Version seen in a packaging update; release notes not read |
| Model | Qwen3.5 4B, Q4\_K\_M first | No newer 4B class Qwen found |
| llama.cpp, sccache, uv, Ninja, Windows SDK | See Fixed specification; hashes go in `toolchain.lock.json` | Checked 1 Dec; not yet installed or tested together |

## PRD

CacheSculptor finds costly memory layouts, maps accesses to C++ fields, proposes a patch, and accepts it only when tests and paired benchmarks pass. AI proposes offline. Deterministic tools decide.

### Architecture goals

1. Every report carries an evidence tag, tool version and a list of unavailable events.
2. Attribution works with no hardware counters at all.
3. A rejected patch never touches your working tree.
4. The same binary sample format feeds every backend.
5. The tool proves its own sensitivity before judging a patch (A/A and canary gates).

### Pipeline

```text
C++23 target + benchmark
  -> TrackedAllocator<T> / TrackStackObject<T>   (object birth and death)
  -> ProfilerBackend                             (SW trace | VTune | uProf | ETW | perf)
  -> interval index: (address, time) -> object
  -> Clang record layout + PDB/DWARF check       -> field, element, cache line
  -> analyzer: false sharing | true sharing | hot/cold | stride waste
  -> static refusal gate
  -> llama-server: transform plan (JSON)
  -> LibTooling rewriter                         -> diff
  -> worktree build, tests, sanitizers
  -> A/A check -> paired A/B on pinned P cores
  -> accept with evidence bundle | discard with reason
```

### Hardware tier matrix

| Environment | Backend | Tag | Field attribution | Pinning and noise |
| --- | --- | --- | --- | --- |
| Windows 11, Intel hybrid (14700HX) | SW trace, then VTune 2026.6 | `HW_INTEL_PEBS` | SW yes. HW only if S1 passes | One thread per physical P core; record power plan |
| Windows 11, Intel homogeneous | Same | `HW_INTEL_PEBS` | Same | One thread per physical core |
| Windows 11, AMD | SW trace, then uProf IBS | `HW_AMD_IBS` | SW yes. HW only after a data address export spike | Keep threads on one CCD unless testing cross CCD |
| Windows, no vendor tool | ETW PMC | `HW_WIN_ETW` | No. Counters and instruction pointer only | Needs elevation |
| VBS or Hyper-V locked, VM, corporate | SW trace | `SW_CONTENTION` | Yes | Latency results marked low confidence in VMs |
| WSL2 | SW trace, TSan | `SW_CONTENTION` | Yes | Assume no PMU; no bare metal claims |
| Native Linux | `perf_event_open`, `perf c2c`, `perf mem` | `HW_LINUX_PERF` | Yes where data address sampling works | `sched_setaffinity` |

The tag names the backend that actually produced data, never the one you hoped for.

### Functional requirements

| Command | Must do |
| --- | --- |
| `sculpt doctor` | Probe CPU topology, tool versions, elevation, a 2 second trial collection per backend, GPU and llama-server |
| `sculpt build` | Configure and build target through a preset |
| `sculpt profile` | Collect and normalize samples; write `run.json` and `samples.bin` |
| `sculpt analyze` | Rank findings by field and cache line |
| `sculpt optimize` | Refuse, or plan, rewrite and validate |
| `sculpt compare` | Paired statistics between two binaries |

### Budgets (targets, not measured results)

| Measure | Budget |
| --- | --- |
| `doctor` run time | 15 s or less |
| Tracked allocation overhead | Under 3% throughput change on fixtures |
| SW trace slowdown | 30x or less |
| Patch plan latency | p95 8 s or less |
| Candidate build and unit tests on fixtures | 60 s or less |
| False sharing precision and recall | 95% or more each, on at least 40 labelled cases including negatives |
| Exact field attribution | 95% or more of labelled accesses |
| Contention reduction | Upper 95% bound of candidate/baseline at 0.70 or less |
| p99 latency | Upper 95% bound of ratio at 0.90 or less |
| Throughput | Lower 95% bound of ratio at 0.98 or more |
| Unsafe or broken patches accepted | Zero on the safety corpus |

Contention counts must come from the same backend and settings on both sides. A simulated count is never reported as a hardware HITM.

### Detection rules

- **False sharing:** different threads, same 64 byte line, at least one write, non overlapping bytes, interleaved in time.
- **True sharing:** the same bytes overlap. Padding will not fix it, so refuse the padding patch.
- **Inter object sharing:** elements `i` and `i+1` on one line count the same as fields inside one struct.
- **Line size:** use a configured constant of 64. Also benchmark 128, because adjacent line prefetch can matter. Do not bake `hardware_destructive_interference_size` into a public ABI.
- **AoS to SoA:** only when under 35% of bytes are touched and no element address escapes.

### Hard refusals, checked before the model is called

- Virtual functions or virtual bases
- Unions, `std::bit_cast` or `reinterpret_cast` aliasing
- `offsetof`, size assertions, packed layouts
- Exported types or external binary consumers
- Raw serialization, `memcpy` to disk or network, shared or mapped memory
- Designated or positional aggregate initialization that a reorder would break
- Bitfields in the first release
- Any use site outside `compile_commands.json`

### Statistics contract

1. Each run executes enough operations to estimate its own p99. Use 100,000 warmup and 1,000,000 measured operations.
2. Run exactly 30 pairs in seeded random AB or BA order, with warmup and a 5 second pause between pairs.
3. Bootstrap the paired log ratios. p99 is the single primary metric; the others are guard rails.
4. Run baseline against itself first. If that shows a win, the harness is broken.
5. Confirm the winning candidate on a fresh run, since trying many candidates inflates false wins.
6. Reject any pair where a thread was seen off its assigned CPU.

### Security

Building and running generated code is code execution. A path jail alone is not enough. The model returns only a typed plan; the rewriter owns the source edits. Run candidates in a Windows job object, under a low privilege account, with no network. Bind llama-server to `127.0.0.1`.

### Non goals

- Online or in production patching
- Global `new` or `malloc` hooks
- Windows on Arm, GPU memory layouts, NUMA tuning
- Automatic changes to lock free algorithms or memory orderings
- Faked or substituted hardware events
- Cloud model calls
- A graphical interface before the benchmark suite passes

## Fixed specification

These values are decisions. Where any other section differs, this one wins. The numbers are chosen starting values, not measured ones. Change one only by committing the change here with a reason.

### Toolchain

| Tool | Fixed version |
| --- | --- |
| LLVM / Clang | 23.1.6 |
| MSVC Build Tools | 14.52 LTS |
| Windows SDK | [10.0.26100.9457](https://learn.microsoft.com/en-us/windows/apps/windows-sdk/downloads) |
| CMake | 4.5.1 |
| Ninja | [1.13.2](https://github.com/ninja-build/ninja/releases) |
| sccache | [0.20.1](https://docs.rs/crate/sccache/latest) |
| Python | [3.15.2](https://python.org/downloads/latest/python3) |
| uv | [0.13.10](https://github.com/astral-sh/uv/releases/tag/0.13.10) |
| llama.cpp | [v1.1.0](https://releasealert.dev/github/ggml-org/llama.cpp), CUDA build |
| VTune | 2026.6 |
| AMD uProf | 6.0.1520, not needed on your machine |
| Model | Qwen3.5 4B, Q4\_K\_M only |

### Command line

| Command | Arguments and defaults |
| --- | --- |
| `sculpt doctor` | `--json <file>` |
| `sculpt build` | `--preset windows-clang23-release` |
| `sculpt profile` | `--target <exe> --backend sw\|vtune\|uprof\|etw\|perf` (default `sw`) `--out runs/<UTC yyyymmddThhmmssZ>/` |
| `sculpt analyze` | `--run <dir>`, writes `findings.json` |
| `sculpt optimize` | `--run <dir> --finding <id> --planner template\|llm` (default `template`) |
| `sculpt compare` | `--baseline <exe> --candidate <exe> --pairs 30 --seed 20261201` |
| `sculpt assert` | `--run <dir> --lock layout.lock.json` |

Exit codes are in the command contract. An unknown argument exits 4.

### Sample file format

`samples.bin` is little endian: one 64 byte header, then 64 byte `Sample` records.

```cpp
enum class EventKind : std::uint16_t {
    HW_HITM_LOCAL = 1, HW_HITM_REMOTE = 2, HW_LLC_MISS = 3, HW_L1D_MISS = 4,
    SW_WRITE_WRITE_CONTENTION = 5, SW_READ_WRITE_CONTENTION = 6,
    SW_LOAD = 7, SW_STORE = 8
};

struct FileHeader {
    char          magic[8];         // "SCLPSMP1", no terminator
    std::uint32_t version;          // 1
    std::uint32_t record_size;      // 64
    std::uint64_t record_count;
    std::uint64_t dropped_count;    // above 0 means exit 4
    std::uint64_t ticks_per_second; // QueryPerformanceFrequency
    std::uint8_t  pad[24];          // zero
};
static_assert(sizeof(FileHeader) == 64);
```

- `cpu_id` is processor group × 64 + processor number.
- `core_class`: 0 unknown, 1 P core, 2 E core.
- `timestamp_ns` is the performance counter converted to nanoseconds.
- `weight` is 1 for raw software accesses.
- Unused fields are zero.

### Patch plan schema

Save as `agent/schemas/patch_proposal.schema.json`.

```json
{
  "$schema": "https://json-schema.org/draft/2020-12/schema",
  "type": "object",
  "additionalProperties": false,
  "required": ["schema_version", "target_struct", "evidence_ids", "operations"],
  "properties": {
    "schema_version": { "const": 1 },
    "target_struct": { "type": "string", "minLength": 1 },
    "evidence_ids": { "type": "array", "minItems": 1, "items": { "type": "integer", "minimum": 1 } },
    "operations": {
      "type": "array", "minItems": 1, "maxItems": 3,
      "items": {
        "type": "object",
        "additionalProperties": false,
        "required": ["op", "fields"],
        "properties": {
          "op": { "enum": ["align_field", "split_hot_cold", "aos_to_soa"] },
          "fields": { "type": "array", "minItems": 1, "items": { "type": "string" } },
          "alignment": { "enum": [64, 128] }
        }
      }
    }
  }
}
```

`alignment` is required for `align_field` and forbidden otherwise; Python checks this.

### Detection thresholds

| Finding | Rule |
| --- | --- |
| False sharing | One 64 byte line, 2 or more threads, 1 or more writers, no shared bytes, at least 1,000 ownership changes, and at least 5% of that object's accesses |
| Ownership change | A write by a different thread from the last thread that wrote that line |
| True sharing | Same thresholds, but bytes overlap; report only |
| Hot fields | Smallest field set covering 90% of accesses |
| Hot/cold split | Struct is 128 bytes or more and hot fields total 32 bytes or less |
| AoS to SoA | Under 35% of element bytes touched, 10,000 or more elements, no escaping element address |
| Supported types | Non template, standard layout structs with every use in `compile_commands.json`; everything else is refused |

### Run limits

| Setting | Value |
| --- | --- |
| Trace buffer | 1,048,576 records per thread |
| Benchmark run | 100,000 warmup operations, then 1,000,000 measured |
| Pairs | Exactly 30, order randomised with seed 20261201 |
| Pause between pairs | 5 seconds |
| Bootstrap | 10,000 resamples, 95% percentile interval, seed 20261201 |
| A/A gate | p99 ratio between 0.97 and 1.03 and its interval includes 1.0; otherwise exit 4 |
| Accept | p99 upper bound 0.90 or less, throughput lower bound 0.98 or more, and for false sharing, contention upper bound 0.70 or less |
| Confirmation | One fresh set of 30 pairs must also pass |
| Alignment order | Try 64. Try 128 only if 64 fails |
| Candidates per finding | 3 at most |
| Timeouts | Build 300 s, tests 120 s, one benchmark run 60 s, model request 30 s |
| Power | AC connected, Windows power mode Best performance, otherwise exit 4 |
| Model request | Port 8080, temperature 0, seed 42, 1,024 output tokens, thinking off, 2 retries |
| Sandbox | Standard user `sculptrun`; job object with 4 GB memory, 16 processes, kill on close; firewall blocks outbound traffic for slot executables |

### Spike decisions

Each spike gets 2 working days. No answer by then counts as a fail.

| Spike | Pass means | On fail, do this |
| --- | --- | --- |
| S1 | CLI export holds data or cache line addresses | VTune reports at function level; field attribution comes from software trace |
| S2 | Known load, store and atomic counts match exactly | Write the LLVM pass |
| S3 | Seeded ASan and UBSan bugs are both reported on Windows | Run both sanitizers in WSL2 for portable targets; refuse patches to Windows only targets |
| S4 | 95 or more of 100 plans validate | Ship the template planner only |

### Repository tree

```text
CacheSculptor/
  CMakeLists.txt  CMakePresets.json  toolchain.lock.json  pyproject.toml  uv.lock
  include/  core/ profiler/ memory/ analysis/ validation/
  src/      cli/ core/ analysis/ patching/ benchmark/ validation/
    profiler/ win_vtune/ win_uprof/ win_etw/ sw_cache_sim/ linux_perf/
    symbols/  clang_ast_mapper/ pdb_reader/ dwarf_reader/
  agent/    schemas/ prompts/ patch_generator.py
  fixtures/ false_sharing/ hot_cold/ aos_soa/ real_world_lob/
  tests/    unit/ attribution/ safety_refusal/
  benchmarks/
  docs/     spikes/ ARCHITECTURE.md SPECIFICATION.md BENCHMARKS.md SECURITY.md RESULTS.md
```

## Roadmap

Critical path: topology and pinning, object registry, SW trace, record layout mapping, rewriter, validator. VTune and the model sit beside that path, so neither can block you.

### Phase 0: spikes (kill unknowns first)

| Spike | Question | If it fails |
| --- | --- | --- |
| S1 | Can VTune on Windows export cache line or data addresses from the CLI? | VTune becomes function level corroboration only |
| S2 | Do `trace-loads,trace-stores` work under `clang-cl`, and do they see `std::atomic` read modify write? | Add an LLVM pass for `atomicrmw` and `cmpxchg` |
| S3 | Do ASan and UBSan link under `clang-cl` + CMake + `lld-link`? | Link the runtimes explicitly, or run sanitizers in WSL2 |
| S4 | Does Qwen3.5 4B return schema valid plans with thinking off, 100 times running? | Tighten schema, or use deterministic templates only |

S2 matters most. A check on Ubuntu Clang 18.1.3 (not 23.1.6) showed two traps. `trace-loads,trace-stores` alone emitted no callbacks; it needed `edge,trace-loads,trace-stores`. Even then, `atomicrmw` got no callback. Plan on a small LLVM pass for atomics and repeat the check on 23.1.6.

Exit: each spike has a written yes or no with logs in `docs/spikes/`.

### Phases

| Phase | Deliverables | Depends on | Main risk and mitigation | Hard exit criteria |
| --- | --- | --- | --- | --- |
| MVP | `doctor`, topology pinner, tracked allocator, SW trace, 2 false sharing fixtures, optional VTune adapter | S1, S2 | Tracer perturbs timing: use it for detection only, never latency | Both fixtures flagged, padded and true sharing controls not flagged, 20 of 20 runs |
| V1 | Interval index, record layout extractor, PDB cross check, field report | MVP | Templates and inheritance confuse layout: refuse what you cannot map | 95% exact attribution, zero mismatches accepted silently, address reuse test passes |
| V2 | llama-server client, plan schema, LibTooling rewriter for 3 transforms, refusal engine | V1, S4 | Bad model output: rewriter rejects unknown names and offsets | Every refusal case rejected before any model call; plans replay to identical diffs |
| V3 | Worktree builder, test and sanitizer gate, paired benchmark, evidence bundle | V2, S3 | Thermal drift: interleave, cool, run A/A | A/A rejected in 19 of 20 trials or better; canary regression caught; broken patches never accepted |
| Benchmark suite | 3 synthetic fixtures, limit order book, `RESULTS.md` | V3 | Fixtures too easy: include negatives and a held out target | PRD budgets met or misses published; rerun reproduces every decision |

A missed budget is a result. Publish it instead of moving the threshold.

## Engineering checklist

Work top to bottom. Each item ends with its test. Do not start a phase until the previous one is green.

### Setup

- [ ] Install Visual Studio 2026 18.12 (C++ workload, ASan, Windows SDK with Performance Toolkit), LLVM 23.1.6 (installer plus the full `clang+llvm` archive for LibTooling libraries), CMake 4.5.1, Ninja, sccache, uv, VTune, llama.cpp CUDA build. Done when each prints a version in a developer PowerShell.
- [ ] `toolchain.lock.json`: exact versions and hashes, including the GGUF file. Done when `doctor` fails on drift.
- [ ] `CMakeLists.txt`: `cmake_minimum_required(VERSION 4.5)`, C++23, warnings as errors, CTest. Done when an empty test passes.
- [ ] `CMakePresets.json`: presets below. Done when a second clean build shows sccache hits.

```json
{
  "version": 13,
  "configurePresets": [
    {
      "name": "windows-clang23-release",
      "generator": "Ninja",
      "binaryDir": "${sourceDir}/build/${presetName}",
      "cacheVariables": {
        "CMAKE_BUILD_TYPE": "RelWithDebInfo",
        "CMAKE_CXX_COMPILER": "clang-cl",
        "CMAKE_LINKER_TYPE": "LLD",
        "CMAKE_CXX_COMPILER_LAUNCHER": "sccache",
        "CMAKE_CXX_STANDARD": "23",
        "CMAKE_CXX_STANDARD_REQUIRED": "ON",
        "CMAKE_EXPORT_COMPILE_COMMANDS": "ON",
        "CMAKE_MSVC_DEBUG_INFORMATION_FORMAT": "Embedded"
      }
    }
  ],
  "buildPresets": [
    { "name": "windows-clang23-release", "configurePreset": "windows-clang23-release" }
  ]
}
```

Embedded debug info keeps compiles cacheable. Add `windows-clang23-asan`, `wsl-sw-sim` and `linux-perf` after this one works. Check the language flag that CMake passes to `clang-cl`.

### MVP

- [ ] `include/core/sample_record.hpp`: the struct below. Done when it compiles on Windows and WSL2.

```cpp
struct alignas(64) Sample {
    std::uint64_t instruction_pointer;
    std::uint64_t data_address;
    std::uint64_t timestamp_ns;
    std::uint64_t weight;
    std::uint32_t pid;
    std::uint32_t tid;
    std::uint16_t cpu_id;
    std::uint8_t  core_class;
    std::uint8_t  access_size;
    EventKind     event_kind;   // underlying type uint16_t
    std::uint16_t pad[9];
};
static_assert(sizeof(Sample) == 64);
static_assert(std::has_unique_object_representations_v<Sample>);
```

- [ ] Add `SW_LOAD`, `SW_STORE` and a group aware CPU number to the format. Raw accesses and derived contention are different events. Version the file header.
- [ ] `include/core/clock.hpp`: one QPC based clock for registry and tracer. Done when cross thread order tests pass.
- [ ] `include/core/topology.hpp`, `src/core/topology_win.cpp`: `GetSystemCpuSetInformation`; group by `CoreIndex`; higher `EfficiencyClass` means faster core; pin with `SetThreadGroupAffinity`; verify with `GetCurrentProcessorNumberEx`. Done when your machine reports 8 P and 12 E cores.
- [ ] `include/memory/tracked_allocator.hpp`: separate birth and death events, so a free on another thread works. Preallocated per thread buffers, explicit drain, drop counter. Done when a nonzero drop count fails the run.
- [ ] `src/profiler/sw_cache_sim/runtime.cpp`: define `__sanitizer_cov_load1..16` and `store1..16`; filter to tracked ranges; record `_ReturnAddress()`; never instrument this file. Done when known access counts match exactly.
- [ ] `include/profiler/backend.hpp`: `probe()`, `collect()`, `capabilities()`. Done when a fake backend passes contract tests.
- [ ] `src/profiler/win_vtune/adapter.cpp`: run and report as below. Parse by column name. Done when a missing column yields `unavailable`.

```powershell
vtune -collect memory-access -result-dir r_ma -- .\fixture.exe
vtune -help report hw-events
vtune -report hw-events -result-dir r_ma -format=csv -csv-delimiter=comma -report-output=hw.csv
```

- [ ] `src/cli/doctor.cpp`: probe by collecting. Report `available`, `blocked` or `absent` with the raw error.
- [ ] `fixtures/false_sharing/`: adjacent atomics, adjacent plain counters, array neighbours, padded control, true sharing control.

### V1

- [ ] `include/memory/object_registry.hpp`: interval lookup on `[base, base+size)` and `[birth, death)`. Done when reused heap addresses resolve correctly in a stress test.
- [ ] `src/symbols/clang_ast_mapper/`: use `ASTContext::getASTRecordLayout`. `getFieldOffset` takes a field index and returns **bits**; divide by the char width. Walk bases and nested records.
- [ ] `src/symbols/pdb_reader/`: compare size and offsets with `llvm-pdbutil`. Done when any mismatch stops the pipeline.
- [ ] `src/symbols/dwarf_reader/`: same check against `DW_AT_data_member_location`.
- [ ] `src/analysis/`: `false_sharing`, `hot_cold`, `aos_soa`. Each finding gets a stable evidence ID.
- [ ] `tests/attribution/`: labelled corpus with arrays, nesting and address reuse; templates appear as refusal cases.

### V2

- [ ] `tests/safety_refusal/`: one failing target per refusal rule. Write these **before** the rewriter.
- [ ] `agent/schemas/patch_proposal.schema.json`: replace `unified_diff` with `operations` (`align_field`, `split_hot_cold`, `aos_to_soa`) holding struct and field names.
- [ ] `pyproject.toml`: Python 3.15.2, `uv.lock` committed.
- [ ] `agent/patch_generator.py`: loopback only, temperature 0, schema constrained, validated again locally. Check numeric limits yourself.
- [ ] `src/patching/rewriter.cpp`: LibTooling turns a plan into a diff. Done when the same plan gives byte identical output.

```powershell
llama-server -m models\Qwen3.5-4B-Q4_K_M.gguf -ngl 99 -fa on -c 8192 -np 1 --jinja --host 127.0.0.1 --port 8080
# per request: "chat_template_kwargs": {"enable_thinking": false}
```

Do not force `reasoning_format=none`; [one November report shows it breaking structured output](https://github.com/leon-ai/leon/issues/596).

### V3

- [ ] `src/validation/worktree.cpp`: fixed slot paths such as `wt/slot0`, so sccache keys stay stable. `git apply --check` first. Allowlist files.
- [ ] `src/validation/patch_validator.cpp`: build, unit, thread stress, output equivalence, ASan, UBSan; TSan job in WSL2.
- [ ] Equivalence uses a semantic result digest, never raw struct bytes, since layout changed on purpose.
- [ ] `include/validation/stats.hpp`: paired bootstrap with a stored seed. Done when synthetic data with a known effect is recovered.
- [ ] `src/benchmark/runner.cpp`: pinned, randomized pairs, per operation histogram, timer overhead measured, AC power required.
- [ ] `src/cli/compare.cpp`: write JSON evidence and `docs/RESULTS.md` with commit hash, tool versions, raw runs and rejection reason.

### Benchmark suite

- [ ] `fixtures/hot_cold/`, `fixtures/aos_soa/`: each with a case that should improve and one that should not.
- [ ] `fixtures/real_world_lob/`: deterministic replay with a fixed seed and a state digest.
- [ ] `benchmarks/run_suite.ps1`: one command from clean clone to results.
- [ ] `docs/`: `ARCHITECTURE`, `SPECIFICATION`, `BENCHMARKS`, `SECURITY`, `RESULTS`.

## File formats and full file list

This section is part of the fixed specification. All JSON is UTF-8. Paths are relative to the repository root with forward slashes. Hashes are SHA-256 in lowercase hex. An unknown or missing key exits 4.

### sculpt.target.json (one per target, written by you)

```json
{"schema_version":1,"name":"adjacent","cmake_target":"fs_adjacent","test_label":"fs_adjacent",
 "editable_files":["fixtures/false_sharing/adjacent.cpp"],"structs":["Counters"]}
```

### run.json

```json
{"schema_version":1,"run_id":"20261201T120000Z","target":"adjacent","binary_sha256":"<hex>",
 "backend":"sw","evidence_tag":"SW_CONTENTION","tool_versions":{"clang":"23.1.6"},
 "unavailable_events":["HW_HITM_LOCAL"],"samples_file":"samples.bin","objects_file":"objects.json",
 "record_count":0,"dropped_count":0}
```

### objects.json

```json
{"schema_version":1,"objects":[{"alloc_id":1,"type":"Counters","base":"0x0","size":16,
 "birth_ns":0,"death_ns":null}]}
```

### findings.json

```json
{"schema_version":1,"run_id":"20261201T120000Z","findings":[{
 "id":1,"kind":"false_sharing","struct":"Counters","file":"fixtures/false_sharing/adjacent.cpp","line":7,
 "cache_line":0,"fields":[{"name":"bid_updates","offset":0,"size":8,"reads":0,"writes":0,"threads":[1]}],
 "ownership_changes":0,"access_share":0.0,"action":"patchable","refusal_reason":null}]}
```

- `kind`: `false_sharing`, `true_sharing`, `hot_cold` or `aos_soa`.
- `action`: `patchable`, `report_only` or `refused`.
- Findings are sorted by `ownership_changes`, then `access_share`, both descending. `id` starts at 1 in that order.

### layout.lock.json

```json
{"schema_version":1,"line_size":64,"structs":[{"name":"Counters","size":128,"align":64,
 "fields":[{"name":"bid_updates","offset":0,"size":8,"line":0},{"name":"ask_updates","offset":64,"size":8,"line":1}],
 "shared_lines":[]}]}
```

`sculpt assert` exits 1 if a size, alignment or offset differs, or a shared line appears that is not listed. Structs and fields are sorted by name and offset.

### evidence.json

```json
{"schema_version":1,"decision":"rejected","reason":"p99_bound","finding_id":1,"commit":"<git sha>",
 "baseline_sha256":"<hex>","candidate_sha256":"<hex>","patch_sha256":"<hex>","seed":20261201,
 "pairs":[{"order":"AB","baseline":{},"candidate":{}}],
 "ratios":{"p99":[0.0,0.0,0.0],"throughput":[0.0,0.0,0.0],"contention":[0.0,0.0,0.0]}}
```

`decision`: `accepted`, `rejected`, `refused` or `invalid`. Each ratio is estimate, lower bound, upper bound. `reason` is `passed`, `refusal_rule`, `build`, `test`, `sanitizer`, `equivalence`, `aa_gate`, `migration`, `p99_bound`, `throughput_bound`, `contention_bound` or `confirmation`.

### toolchain.lock.json

```json
{"schema_version":1,"tools":[{"name":"clang","version":"23.1.6","path":"<absolute path>","sha256":"<hex>"}],
 "model":{"file":"Qwen3.5-4B-Q4_K_M.gguf","sha256":"<hex>"}}
```

### Benchmark program contract

Every benchmark accepts `--warmup 100000 --ops 1000000 --seed <n> --cpus <list>` and prints one line:

```json
{"ops":1000000,"p50_ns":0,"p95_ns":0,"p99_ns":0,"ops_per_s":0,"digest":"<hex>","migrated":false}
```

`digest` must depend only on results, never on timing or layout. Contention is the total ownership changes from one separate software trace of each binary with the same arguments.

### Patch meaning

| Operation | `fields` means | Result |
| --- | --- | --- |
| `align_field` | Fields to isolate | `alignas(N)` on each |
| `split_hot_cold` | Hot fields | `<Struct>Hot` and `<Struct>Cold`, matched by index |
| `aos_to_soa` | Every field of the struct | `<Struct>SoA`, one `std::vector` per field |

The model's system prompt is exactly: "Return one JSON object matching the schema. Use only the struct, field and evidence names given. Do not explain." The user message is the one finding from `findings.json` plus the struct source.

### Backend interface

```cpp
struct Capability { bool available; bool field_attribution; std::string tool_version; std::string reason; };
struct CollectRequest { std::filesystem::path target; std::vector<std::string> args; std::filesystem::path out_dir; };
struct BackendError { int exit_code; std::string message; };

class ProfilerBackend {
public:
    virtual ~ProfilerBackend() = default;
    virtual Capability probe() = 0;
    virtual std::expected<std::filesystem::path, BackendError> collect(const CollectRequest&) = 0;
};
```

`collect` returns the path of `run.json`. This replaces the separate `capabilities()` call named earlier.

### Extra presets

Add these to the `configurePresets` array, plus a build preset with the same name for each.

```json
{"name":"windows-clang23-asan","inherits":"windows-clang23-release","cacheVariables":{"SCULPT_ASAN":"ON"}},
{"name":"windows-clang23-trace","inherits":"windows-clang23-release","cacheVariables":{"SCULPT_TRACE":"ON"}},
{"name":"wsl-sw-sim","generator":"Ninja","binaryDir":"${sourceDir}/build/${presetName}","cacheVariables":{"CMAKE_BUILD_TYPE":"RelWithDebInfo","CMAKE_CXX_COMPILER":"clang++","CMAKE_CXX_STANDARD":"23","CMAKE_EXPORT_COMPILE_COMMANDS":"ON","SCULPT_TRACE":"ON"}},
{"name":"linux-perf","inherits":"wsl-sw-sim","cacheVariables":{"SCULPT_TRACE":"OFF"}}
```

`SCULPT_TRACE` adds the coverage flags to target code only, never to the tracer runtime. `SCULPT_ASAN` adds `-fsanitize=address,undefined`.

### Complete file list

Build in phase order. Add a new file to this table before creating it. Each `.hpp` listed with a `.cpp` is declared and implemented as a pair.

| Phase | File | Job | Done when |
| --- | --- | --- | --- |
| Setup | `CMakeLists.txt` | All targets and tests, both options above | Clean configure and build |
| Setup | `CMakePresets.json` | Five presets | Each lists in `cmake --list-presets` on its OS |
| Setup | `toolchain.lock.json` | Pins and hashes | `doctor` fails on drift |
| Setup | `pyproject.toml`, `uv.lock` | Python 3.15.2; dependency `jsonschema` only | `uv sync --locked` passes |
| Setup | `.gitignore` | Ignore `build/`, `runs/`, `wt/`, `models/` | `git status` stays clean after a run |
| MVP | `include/core/sample_record.hpp` | `Sample`, `FileHeader`, `EventKind` | Size asserts compile |
| MVP | `include/core/clock.hpp` | QPC or `steady_clock` nanoseconds | Order test passes |
| MVP | `include/core/topology.hpp`, `src/core/topology_win.cpp`, `src/core/topology_linux.cpp` | Detect and pin | Reports 8 P and 12 E cores on your machine |
| MVP | `include/core/json.hpp`, `src/core/json.cpp` | Strict read and write of the formats above, using LLVM `llvm/Support/JSON.h` | Round trip and unknown key tests |
| MVP | `include/memory/tracked_allocator.hpp` | `TrackedAllocator<T>`, `TrackStackObject<T>` | Cross thread free test, zero drops |
| MVP | `include/profiler/backend.hpp`, `src/profiler/select.cpp` | Interface and `--backend` choice | Fake backend test |
| MVP | `src/profiler/sw_cache_sim/runtime.cpp` | Load and store callbacks, atomics per S2 | Exact known counts |
| MVP | `src/profiler/win_vtune/adapter.cpp` | VTune run and CSV parse | Missing column reports unavailable |
| MVP | `src/cli/main.cpp`, `src/cli/doctor.cpp`, `src/cli/build.cpp`, `src/cli/profile.cpp` | Argument parsing and first three commands | Exit code tests |
| MVP | `fixtures/false_sharing/adjacent.cpp`, `plain.cpp`, `array.cpp`, `true_sharing.cpp`, `sculpt.target.json` | Positive and control cases; padded control is a build define | Benchmark contract test |
| MVP | `tests/unit/` one `<module>_test.cpp` per module | Unit tests through CTest | All green |
| V1 | `include/memory/object_registry.hpp`, `include/memory/layout_metadata.hpp`, `src/core/object_registry.cpp` | Interval lookup and layout records | Address reuse test |
| V1 | `src/symbols/clang_ast_mapper/mapper.cpp` | Offsets from Clang | Matches `offsetof` on corpus |
| V1 | `src/symbols/pdb_reader/reader.cpp`, `src/symbols/dwarf_reader/reader.cpp` | Cross check | Seeded mismatch stops run |
| V1 | `include/analysis/false_sharing.hpp`, `hot_cold.hpp`, `aos_soa.hpp` with matching `.cpp` in `src/analysis/` | Thresholds above | Positive and negative tests |
| V1 | `src/cli/analyze.cpp` | Write `findings.json` | Same input gives same bytes |
| V1 | `tests/attribution/corpus.cpp`, `expected.json` | Labelled cases | 95% or more exact |
| V2 | `tests/safety_refusal/` one `.cpp` per refusal rule | Must be refused | All exit 2 |
| V2 | `src/patching/refusal.cpp`, `template_planner.cpp`, `rewriter.cpp` | Refuse, plan, rewrite | Same plan gives same diff |
| V2 | `agent/schemas/patch_proposal.schema.json`, `agent/prompts/system.txt`, `agent/patch_generator.py` | Model planner | S4 result recorded |
| V3 | `include/validation/stats.hpp`, `patch_validator.hpp`, `src/validation/stats.cpp`, `worktree.cpp`, `patch_validator.cpp`, `sandbox_win.cpp` | Statistics, worktree, gates, job object | Broken patch rejected |
| V3 | `src/benchmark/runner.cpp` | Paired runs | A/A gate test |
| V3 | `src/cli/optimize.cpp`, `compare.cpp`, `assert.cpp` | Last three commands | `evidence.json` validates |
| Suite | `fixtures/hot_cold/`, `fixtures/aos_soa/`, `fixtures/real_world_lob/`, each with `bench.cpp`, `control.cpp`, `sculpt.target.json` | Cases that should and should not improve | Benchmark contract test |
| Suite | `benchmarks/run_suite.ps1` | Clean clone to results | One command finishes |
| Suite | `docs/ARCHITECTURE.md`, `SPECIFICATION.md`, `BENCHMARKS.md`, `SECURITY.md`, `RESULTS.md`, `docs/spikes/S1.md` to `S4.md` | Written record | Every claim links to a run |

The `win_uprof`, `win_etw` and `linux_perf` adapters (`adapter.cpp` in each folder) come after the benchmark suite. Until then `doctor` reports them as `absent` and selecting one exits 3. Your Intel machine does not need them to finish.

## First evidence

Padding two contended atomics made this fixture about 4.9 times faster by median in a quick check. This ran on a 2 CPU Linux cloud VM with g++ 13.3, not your 14700HX, unpinned, 5 runs each. It shows the effect exists. It is not a product result.

| Layout | `sizeof` (bytes) | Median (ms) | Range (ms) |
| --- | --- | --- | --- |
| Adjacent atomics | 16 | 1660 | 1502 to 1720 |
| `alignas(64)` each | 128 | 335 | 320 to 372 |

`fixtures/false_sharing/adjacent.cpp`. Build twice, the second time with `-DSCULPT_PADDED`.

```cpp
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <thread>

struct Counters {
#ifdef SCULPT_PADDED
    alignas(64) std::atomic<std::uint64_t> bid_updates{0};
    alignas(64) std::atomic<std::uint64_t> ask_updates{0};
#else
    std::atomic<std::uint64_t> bid_updates{0};
    std::atomic<std::uint64_t> ask_updates{0};
#endif
};

int main() {
    constexpr std::uint64_t n = 50'000'000;
    alignas(64) static Counters c;
    const auto start = std::chrono::steady_clock::now();
    {
        std::jthread bid([] {
            for (std::uint64_t i = 0; i < n; ++i)
                c.bid_updates.fetch_add(1, std::memory_order_relaxed);
        });
        std::jthread ask([] {
            for (std::uint64_t i = 0; i < n; ++i)
                c.ask_updates.fetch_add(1, std::memory_order_relaxed);
        });
    }
    const std::chrono::duration<double, std::milli> ms =
        std::chrono::steady_clock::now() - start;
    std::printf("sum=%llu size=%zu ms=%.1f\n",
        static_cast<unsigned long long>(c.bid_updates.load() + c.ask_updates.load()),
        sizeof(Counters), ms.count());
}
```

## Industry value

Sell proof and regression prevention, not automatic rewriting. These are hypotheses until users confirm them.

| Buyer | Likely pain | What CacheSculptor gives | How to test demand |
| --- | --- | --- | --- |
| Trading systems | Tail latency from shared counters and queues | p99 evidence per patch | Offer a free audit of one open source order book |
| Game engines | Frame time lost to wide structs | Hot/cold and SoA findings by field | Profile one open source ECS |
| Databases and storage | Contended metadata under high core counts | CI check for new shared lines | Submit one measured upstream patch |
| Telecom and packet processing | Per packet cache misses | Field level hot path map | Interview 5 engineers |
| Security products | Telemetry agents slowing hosts | Lower overhead with an audit trail | Run it on CyberFortress components, if any are native C++ |

### Where it differs

Profilers such as VTune and `perf c2c` find contention. CacheSculptor's aim is to close the loop: field, patch, tests, statistics, decision. I did not run a full competitor search, so do not claim to be first.

### Features that raise industry value

| Priority | Feature | Done when |
| --- | --- | --- |
| 1 | `sculpt assert` CI gate with a layout lockfile | A PR adding a shared line fails |
| 2 | [SARIF 2.1.0 output](https://docs.github.com/en/enterprise-cloud@latest/code-security/code-scanning/integrating-with-code-scanning) | Findings show as code scanning alerts |
| 3 | Audit mode that never edits code | One command yields a ranked report |
| 4 | Evidence bundle with hashes of source, tools and raw runs | A second machine can recheck the decision |
| 5 | Cost estimate from user supplied core hours and price | Report shows the inputs, never a default saving |

### Command contract

| Exit code | Meaning |
| --- | --- |
| 0 | Success, or patch accepted |
| 1 | Patch rejected by evidence |
| 2 | Refused by a safety rule |
| 3 | Backend or tool unavailable |
| 4 | Invalid run: dropped events, migration or failed A/A |

### First six weeks

| Week | Ship | Proof to show |
| --- | --- | --- |
| 1 | Toolchain lock, spikes S2 and S3 | Logs in `docs/spikes/` |
| 2 | Topology pinner and fixtures | Pinned results on your 14700HX |
| 3 | Object registry and tracer | Both fixtures flagged, controls clean |
| 4 | Field attribution | Report naming `bid_updates` and `ask_updates` |
| 5 | Paired benchmark and statistics | A/A passes, padding accepted |
| 6 | Audit mode and short demo | Public repository and 2 minute video |

This is a target for a focused student builder. The AI patcher comes after it.

## Resume and portfolio

Claim only what you have measured. Fill each blank from `RESULTS.md`; delete any line you cannot back.

- Built CacheSculptor, a C++23 tool that maps cross thread memory accesses to struct fields, with \_\_\_% exact attribution on \_\_\_ labelled cases.
- Cut p99 latency by \_\_\_% (95% CI \_\_\_ to \_\_\_) on a \_\_\_ workload through validated layout changes on an i7-14700HX.
- Designed an accept or reject gate using sanitizers and \_\_\_ paired runs; \_\_\_ unsafe patches accepted across \_\_\_ safety cases.
- Added a CI check that blocks new false sharing, adopted by \_\_\_.

Interview proof: explain one rejected patch, one wrong first assumption, and how A/A testing protects your numbers.

## Edge, Light Yagami

A layout optimizer is easy to imitate. A trustworthy evidence trail is not. Make that your advantage.

### Ideas to build after V3

I did not check whether equivalents already exist.

| Idea | What it does | Why it matters |
| --- | --- | --- |
| Layout lockfile | `layout.lock.json` records offsets and cache lines; CI shows the diff | Catches silent layout regressions in review |
| Coherence budget | `sculpt assert` fails a PR that adds a new cross thread line | Turns a one time fix into a standing guard |
| Canary patch | Deliberately reintroduces false sharing and expects detection | Proves the harness can still see |
| Line size tournament | Tries 64 and 128 byte isolation, keeps the measured winner | Replaces folklore with data per machine |
| Evidence replay | Signed bundle that another machine can verify | Makes results credible to employers and customers |
| Draft MTP decoding | [Qwen3.5 4B MTP build](https://huggingface.co/unsloth/Qwen3.5-4B-MTP-GGUF) with `--spec-type draft-mtp` | May cut plan latency; measure it |

### Questions that decide the project

1. If VTune gives you no addresses on Windows, is your product still worth using? Your answer should be yes.
2. What would make you reject your own best looking result?
3. Who feels this pain enough to pay: trading, game engines, databases?
4. Which part can you demonstrate in two minutes without explaining it?

### Not verified

- uProf 6.0 behaviour under Hyper-V, and its exact IBS collect options. Run `AMDuProfCLI collect --help` before writing the adapter.
- VTune data address export on Windows (spike S1).
- SW trace flag behaviour on Clang 23.1.6 and clang-cl (spike S2; only Clang 18 was tested).
- The fixed toolchain installed together. llama.cpp 1.x removed some flags and changed its default port, so run llama-server --help and confirm every flag used here.
- Sanitizer linking details on your exact toolchain (spike S3).

### Sources

- [LLVM releases](https://llvm.org/)
- [CMake 4.5 release notes](https://cmake.org/cmake/help/latest/release/4.5.html)
- [MSVC 14.52 general availability](https://devblogs.microsoft.com/cppblog/msvc-build-tools-version-14-52-now-generally-available/)
- [VTune release notes](https://www.intel.com/content/www/us/en/developer/articles/release-notes/vtune-profiler/current.html)
- [VTune memory usage view](https://www.intel.com/content/www/us/en/docs/vtune-profiler/user-guide/2026-1/memory-usage-view.html)
- [VTune memory-access command line](https://www.intel.com/content/www/us/en/docs/vtune-profiler/user-guide/2025-4/run-memory-access-analysis-command-line.html)
- [uProf 5.3 CPU profiling limits](https://docs.amd.com/r/en-US/63856-uProf-release-notes/6.1.-CPU-Profiling)
- [Windows CPU Sets](https://learn.microsoft.com/en-us/windows/win32/procthread/cpu-sets)
- [Hyper-V performance monitoring hardware](https://github.com/MicrosoftDocs/windowsserverdocs/blob/main/WindowsServerDocs/virtualization/hyper-v/manage/Performance-Monitoring-Hardware.md)
- [ThreadSanitizer supported platforms](https://clang.llvm.org/docs/ThreadSanitizer.html)
- [SanitizerCoverage source](https://llvm.org/docs/doxygen/SanitizerCoverage_8cpp_source.html)
- [llama.cpp grammar and thinking issue](https://github.com/ggml-org/llama.cpp/issues/20345)
