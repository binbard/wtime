# wtime

A small Windows command timer in one C file. No polling, tracing, or injected code:
it launches a program, blocks until it exits, and reads Windows accounting counters
once. Metrics go to stderr. Like Hyperfine's defaults, child stdin reads from NUL
(immediate EOF), and child stdout/stderr are discarded through NUL handles.

[Landing page](https://binbard.github.io/wtime/) |
[Releases](https://github.com/binbard/wtime/releases) |
[Issues](https://github.com/binbard/wtime/issues)

## Managed builds

Requires Windows, CMake 3.25+, and either MinGW-w64 GCC with Ninja, or Visual Studio
2022 with the Desktop development with C++ workload. Tests require PowerShell 7.

```powershell
cmake --preset gcc-release
cmake --build --preset gcc-release
ctest --preset gcc-release
.\build\gcc-release\wtime.exe --version
.\build\gcc-release\wtime.exe cmd /c dir
```

Use `gcc-debug`, `msvc-release`, or `msvc-debug` in all three commands to select
another configuration. MSVC executables are in `build/msvc-release/Release/` or
`build/msvc-debug/Debug/`. Each preset uses its own build directory.

Tests cover help/version, invalid invocations, exit status including Windows error
codes, Unicode and quoted arguments, isolated standard streams, and known CPU/memory/I/O
workloads. Disable tests with `-DBUILD_TESTING=OFF` when configuring if PowerShell 7
is unavailable. No testing tools are required to run the built executable.

Install to a directory of your choice, then add its `bin` directory to PATH:

```powershell
cmake --install build/gcc-release --prefix "$env:LOCALAPPDATA\Programs\wtime"
```

## Standalone builds

Build with MinGW-w64 GCC:

```powershell
gcc -O2 -Wall -Wextra -Werror -municode wtime.c -o wtime.exe -lpsapi
```

Or from an MSVC developer command prompt:

```bat
cl /nologo /O2 /W4 wtime.c /Fe:wtime.exe /link psapi.lib
```

Standalone builds report `wtime dev`; CMake supplies the version from
`project(wtime VERSION ...)` in `CMakeLists.txt`.

## Usage and metrics

Run from PowerShell in this directory:

```powershell
.\wtime.exe ls
.\wtime.exe "C:\path with spaces\program.exe" argument
.\wtime.exe cmd /c dir
.\wtime.exe --show-output ls
```

With this directory on PATH, use `wtime ls`. `ls` must be an executable on PATH;
PowerShell aliases/functions are not executables. Invoke a shell explicitly when
benchmarking shell commands, for example `wtime pwsh -NoProfile -Command Get-ChildItem`.

Only the metrics are shown by default. `--show-output` explicitly sends the child's
stdout/stderr to the parent's destinations for debugging; child stdin still gets
EOF. Output rendering changes benchmark time. Commands that need input should open
an input file themselves or use an explicit shell redirection. The normal path
uses no pipes or forwarding threads, and inherits only the three child I/O handles.

Reports elapsed time, user/kernel CPU time, average cores used, peak working set,
peak private commit, read/write bytes, read/write/other I/O operations, CPU cycles,
and exit code. The wrapper returns the command's exit code (127 for launcher errors).
Failed metric queries are reported as unavailable rather than as zero.

Measurements cover only the launched process, not its child processes. Elapsed
time includes process creation and the parent's wakeup delay; reporting happens
after the timer stops. CPU accounting can round to zero for very short commands.
Average cores is (user CPU + kernel CPU) / elapsed time and can exceed 1.

Peak working set includes shared resident pages. Peak commit is committed private
memory, not actual pagefile usage. I/O counters describe process I/O, not physical
disk traffic. CPU cycles are Windows' process cycle accounting, not an instruction
count. There is a small fixed measurement cost, not literally zero overhead.
Commands can behave differently when output is redirected to NUL; this is the
same tradeoff as Hyperfine's default output mode.

## Packaging and releases

```powershell
cpack --preset gcc-release
```

This creates a versioned ZIP and SHA256 checksum in `build/gcc-release/packages/`.
The ZIP contains `bin/wtime.exe`, README, license, and changelog. Use the
`msvc-release` package preset for the MSVC build. Test helpers are not installed
or packaged. Both builds use only Windows runtime libraries at execution time;
the MSVC build links its C runtime statically.

Windows CI builds and tests GCC/MSVC in Debug and Release on pushes and pull
requests. Release builds are uploaded as workflow artifacts. To publish a release:

1. Update the version in `CMakeLists.txt` and date the entry in `CHANGELOG.md`.
2. Commit and push the changes after the tests pass.
3. Create and push the matching tag, for example `git tag v0.1.0` followed by
   `git push origin v0.1.0`.

The tag workflow verifies the version, waits for all four builds/tests to pass,
and publishes both compiler ZIPs and their checksums to GitHub Releases. The
release version is maintained only in `CMakeLists.txt`; other build metadata is
derived from it. GitHub Actions dependencies are pinned and tracked by Dependabot.

## Landing page

The static website lives in `docs/` and needs no frontend build or dependencies.
Open `docs/index.html` locally to preview it. The Pages workflow deploys that
directory when it changes on `main`, or when manually dispatched. In the GitHub
repository settings, Pages must use **GitHub Actions** as its build source.

## Contributing

Use repository issues for bugs/features and pull requests for changes. Include
the Windows version, command, compiler/preset, expected behavior, and actual output
when reporting a bug. Run the relevant CTest preset before submitting changes.
Preserve existing line endings and whitespace on untouched lines. Generated builds
and local `CMakeUserPresets.json` overrides are ignored by Git.

Licensed under the [MIT license](LICENSE).
