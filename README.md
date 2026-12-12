# wtime

A small Windows CLI benchmark in one C file. Measures runtime, CPU, memory,
and I/O without polling.

## Usage

```text
wtime ls
wtime -v ls
wtime --verbose cmd /c dir
wtime --show-output ls
```

The default report shows the executable path, PID, and a short summary:

```text
C:\Program Files\Git\usr\bin\ls.exe (PID 1234):
  Elapsed:           0.045392 s
  CPU time:          0.031250 s (100% kernel)
  Avg cores:         0.6885
  Memory:            5.832 MiB
  Read/Write:        483 B / 0 B
```

`-v` or `--verbose` adds separate user/kernel CPU times, peak working set,
peak commit, I/O operation counts, CPU cycles, and the decimal exit code.
Memory in the short report means peak private commit. Sizes use B, KiB, MiB,
or larger units as needed.
Durations of a minute or more also show minutes/seconds, with hours when needed.

Child output is hidden unless `--show-output` is used; child stdin gets EOF.
Reports go to stderr. The command's exit code is returned, or 127 if it cannot
be launched. Only the launched process is measured, not its children.
Use an explicit shell for built-ins, such as `wtime cmd /c dir`.

## Build

Requires Windows, CMake 3.25+, MinGW-w64 GCC, and Ninja. Tests use PowerShell 7.

```powershell
cmake --preset gcc-release
cmake --build --preset gcc-release
ctest --preset gcc-release
.\build\gcc-release\wtime.exe ls
```

Other presets: `gcc-debug`, `msvc-release`, and `msvc-debug` (Visual Studio 2022).

For a single-file GCC build:

```powershell
gcc -O2 -municode wtime.c -o wtime.exe -lpsapi
```

GitHub Releases are created by pushing a `v*` tag matching the version in
`CMakeLists.txt`, after all CI tests pass.

[MIT license](LICENSE).
