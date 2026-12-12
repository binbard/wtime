# Changelog

## 0.1.0 - Unreleased

- Run a Windows command and collect elapsed time, CPU time, average cores,
  peak memory, I/O bytes and operations, CPU cycles, and exit status without polling.
- Preserve command arguments, Unicode, and process exit codes.
- Isolate child stdin/stdout/stderr through NUL by default, with explicit
  `--show-output` for debugging, matching Hyperfine's default I/O behavior.
- Add GCC/MSVC build presets, integration tests, Windows CI, and ZIP packaging.
- Add `--version`, with the release version defined by CMake.
- Show a compact default report, with `-v` / `--verbose` for all metrics.
- Identify the executable path and PID, simplify launch errors, and use decimal
  exit codes and readable byte units.
