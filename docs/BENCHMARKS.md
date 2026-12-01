# CacheSculptor Benchmark Suite

## Fixtures
- `fixtures/false_sharing/`: `adjacent.cpp`, `plain.cpp`, `array.cpp`, `true_sharing.cpp`
- `fixtures/hot_cold/`: `bench.cpp`
- `fixtures/aos_soa/`: `bench.cpp`
- `fixtures/real_world_lob/`: `bench.cpp`

## Execution
Run the full configure, build, CTest, and `sculpt doctor` pipeline via:
```powershell
.\benchmarks\run_suite.ps1
```
