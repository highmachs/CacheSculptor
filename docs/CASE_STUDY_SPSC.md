# Case Study: Auditing `rigtorp/SPSCQueue`

## Target
- **Repository:** `https://github.com/rigtorp/SPSCQueue` (commit `cd49c7c`)
- **Harness:** `benchmarks/spsc_queue_bench.cpp` (fetched via CMake `FetchContent`)
- **Configuration:** 2 threads pinned to distinct physical P-cores (`--cpus 0,2`), `100,000` warmup operations, `5,000,000` measured operations.

## Measured Baseline (`spsc_queue_bench.exe`)
```json
{"ops":5000000,"p50_ns":96,"p95_ns":96,"p99_ns":96,"ops_per_s":10407564,"digest":"00000bd2cc3baa60","migrated":false}
```

## Architectural Takeaways
1. **Zero Thread Migration:** Hard affinity pinning (`SetThreadGroupAffinity`) kept producer and consumer on separate physical P-cores (`migrated: false`).
2. **Negative Control Validation:** `rigtorp::SPSCQueue` already isolates `writeIdx_` and `readIdx_` with `alignas(64)` (`kCacheLineSize`) and caches indices locally. CacheSculptor's design guarantees that already-padded lock-free structures are not needlessly rewritten.
3. **Reproducibility:** A deterministic semantic `digest` (`00000bd2cc3baa60`) verifies exact FIFO element delivery across all 5,000,000 operations.
