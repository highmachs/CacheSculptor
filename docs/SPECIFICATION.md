# CacheSculptor Specification

- **Sample Record**: 64-byte aligned `Sample` + 64-byte `FileHeader` (`SCLPSMP1`, version 1). Nonzero `dropped_count` exits 4.
- **CLI Commands**: `sculpt doctor`, `sculpt build`, `sculpt profile`, `sculpt analyze`, `sculpt optimize`, `sculpt compare`, `sculpt assert`.
- **Detection Thresholds**:
  - False sharing: 64-byte line, >= 2 threads, >= 1 writer, non-overlapping bytes, >= 1,000 ownership changes, >= 5% object access share.
  - Hot/cold split: struct >= 128 bytes, hot fields (90% accesses) <= 32 bytes.
  - AoS to SoA: < 35% element bytes touched, >= 10,000 elements, no escaping element address.
- **Statistics Contract**: 30 paired AB/BA runs, 10,000 bootstrap resamples (seed `20261201`), A/A gate `[0.97, 1.03]` containing `1.0`, accept `p99_ci_high <= 0.90`, `throughput_ci_low >= 0.98`, `contention_ci_high <= 0.70`.
