# CacheSculptor Security Model

- **Typed Plan Boundary**: The local LLM (`llama-server` bound to `127.0.0.1:8080`, thinking disabled) emits only a typed JSON operation plan validated against `agent/schemas/patch_proposal.schema.json`.
- **Static Refusal Gate**: Virtuals, unions/`bit_cast`/`reinterpret_cast`, `offsetof`/packed layouts, exported types, raw serialization, aggregate init, bitfields, and external use sites are refused before any model call.
- **Allowlist & Worktree**: `WorktreeManager` enforces `editable_files` allowlist and `git apply --check` in isolated `wt/slotN` directories.
- **Windows Job Object Sandbox**: Candidate binaries run under a Job Object with 4 GB memory limit, 16 active process limit, and `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`.
