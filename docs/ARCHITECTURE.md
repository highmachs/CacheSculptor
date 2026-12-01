# CacheSculptor Architecture

CacheSculptor is a deterministic C++23 memory-layout profiler, analyzer, and patch validator:
1. **Core & Topology (`src/core/`, `include/core/`)**: High-resolution QPC/steady_clock timing, Windows/Linux CPU topology discovery and hard thread pinning, strict JSON parser/writer, and 64-byte `Sample` binary format.
2. **Profiler (`src/profiler/`)**: Software load/store/atomic tracer (`sw_cache_sim`) with per-thread preallocated buffers and drop accounting, plus optional hardware adapters (`win_vtune`).
3. **Attribution & Analysis (`src/analysis/`, `src/symbols/`)**: Interval-based `ObjectRegistry` supporting address reuse, AST/PDB/DWARF layout cross-checking, and analyzers for `false_sharing`, `true_sharing`, `hot_cold`, and `aos_soa`.
4. **Refusal & Patching (`src/patching/`, `agent/`)**: Static refusal gate before any model call, typed JSON patch plan schema (`agent/schemas/patch_proposal.schema.json`), and deterministic source rewriter.
5. **Validation & Benchmarking (`src/validation/`, `src/benchmark/`)**: Fixed-slot git worktrees, Windows Job Object sandbox, paired AB/BA randomized benchmark runner, and 10,000-resample paired bootstrap statistics.
