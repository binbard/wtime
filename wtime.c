#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0600
#include <windows.h>
#include <psapi.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#ifndef WTIME_VERSION
#define WTIME_VERSION "dev"
#endif

/* Keep the original command line so Windows quoting and Unicode survive. */
static wchar_t *command_tail(int skip)
{
    wchar_t *p = GetCommandLineW();

    while (skip-- > 0) {
        int quoted = 0;
        while (*p == L' ' || *p == L'\t')
            ++p;
        while (*p) {
            if (*p == L'"')
                quoted = !quoted;
            else if (!quoted && (*p == L' ' || *p == L'\t'))
                break;
            ++p;
        }
        while (*p == L' ' || *p == L'\t')
            ++p;
    }
    return p;
}

static void close_child_io(STARTUPINFOEXW *startup, HANDLE handles[3])
{
    int i;
    if (startup->lpAttributeList) {
        DeleteProcThreadAttributeList(startup->lpAttributeList);
        HeapFree(GetProcessHeap(), 0, startup->lpAttributeList);
    }
    for (i = 0; i < 3; ++i)
        if (handles[i] && handles[i] != INVALID_HANDLE_VALUE)
            CloseHandle(handles[i]);
}

static DWORD prepare_child_io(STARTUPINFOEXW *startup, HANDLE handles[3], int show_output)
{
    SECURITY_ATTRIBUTES security = {sizeof(security), NULL, TRUE};
    SIZE_T size = 0;
    LPPROC_THREAD_ATTRIBUTE_LIST attributes;
    int i;

    for (i = 0; i < 3; ++i) {
        if (show_output && i > 0) {
            HANDLE source = GetStdHandle(i == 1 ? STD_OUTPUT_HANDLE : STD_ERROR_HANDLE);
            if (!DuplicateHandle(GetCurrentProcess(), source, GetCurrentProcess(),
                                 &handles[i], 0, TRUE, DUPLICATE_SAME_ACCESS))
                return GetLastError();
        } else {
            handles[i] = CreateFileW(L"NUL", i == 0 ? GENERIC_READ : GENERIC_WRITE,
                                     FILE_SHARE_READ | FILE_SHARE_WRITE, &security,
                                     OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
            if (handles[i] == INVALID_HANDLE_VALUE)
                return GetLastError();
        }
    }
    InitializeProcThreadAttributeList(NULL, 1, 0, &size);
    if (!size)
        return GetLastError();
    attributes = HeapAlloc(GetProcessHeap(), 0, size);
    if (!attributes)
        return ERROR_NOT_ENOUGH_MEMORY;
    if (!InitializeProcThreadAttributeList(attributes, 1, 0, &size)) {
        DWORD error = GetLastError();
        HeapFree(GetProcessHeap(), 0, attributes);
        return error;
    }
    startup->lpAttributeList = attributes;
    if (!UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                   handles, 3 * sizeof(HANDLE), NULL, NULL))
        return GetLastError();
    startup->StartupInfo.cb = sizeof(*startup);
    startup->StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup->StartupInfo.hStdInput = handles[0];
    startup->StartupInfo.hStdOutput = handles[1];
    startup->StartupInfo.hStdError = handles[2];
    return ERROR_SUCCESS;
}

static void report_error(const char *operation, DWORD error)
{
    char message[512];
    DWORD count = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM |
                                FORMAT_MESSAGE_IGNORE_INSERTS,
                                NULL, error, 0, message, sizeof(message), NULL);

    while (count && (message[count - 1] == '\r' || message[count - 1] == '\n'))
        message[--count] = '\0';
    fprintf(stderr, "wtime: %s failed (Windows error %lu)%s%s\n",
            operation, (unsigned long)error, count ? ": " : "",
            count ? message : "");
}

static double cpu_seconds(FILETIME time)
{
    ULARGE_INTEGER value;
    value.LowPart = time.dwLowDateTime;
    value.HighPart = time.dwHighDateTime;
    return (double)value.QuadPart / 10000000.0;
}

static void print_bytes(const char *label, unsigned long long bytes)
{
    fprintf(stderr, "  %-18s %llu bytes (%.3f MiB)\n",
            label, bytes, (double)bytes / 1048576.0);
}

/* Let the child receive Ctrl+C while the parent waits to report its exit. */
static BOOL WINAPI console_handler(DWORD event)
{
    return event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT;
}

int wmain(int argc, wchar_t **argv)
{
    STARTUPINFOEXW startup = {0};
    HANDLE child_handles[3] = {NULL, NULL, NULL};
    PROCESS_INFORMATION process = {0};
    PROCESS_MEMORY_COUNTERS memory = {0};
    IO_COUNTERS io = {0};
    FILETIME created, exited, kernel, user;
    LARGE_INTEGER frequency, start, end;
    ULONG64 cycles = 0;
    DWORD exit_code = 0;
    DWORD wait_result;
    DWORD wait_error;
    DWORD setup_error;
    DWORD times_error, memory_error, io_error, cycles_error, exit_error;
    wchar_t *command;
    SIZE_T command_bytes;
    double elapsed;
    int show_output = argc > 1 && !wcscmp(argv[1], L"--show-output");
    int command_index = show_output ? 2 : 1;

    if (argc == 2 && !wcscmp(argv[1], L"--version")) {
        printf("wtime %s\n", WTIME_VERSION);
        return 0;
    }

    if (argc <= command_index || (argc == 2 &&
        (!wcscmp(argv[1], L"--help") || !wcscmp(argv[1], L"-h")))) {
        FILE *out = argc <= command_index ? stderr : stdout;
        fprintf(out, "Usage: wtime [--show-output] <program> [arguments...]\n"
                     "       wtime --version\n"
                     "Example: wtime ls -la\n"
                     "Shell built-ins: wtime cmd /c dir\n"
                     "Reports the launched process's metrics to stderr.\n"
                     "Child stdin is NUL; stdout/stderr are discarded by default.\n"
                     "--show-output displays child stdout/stderr for debugging.\n"
                     "Returns the command's exit code; launcher errors return 127.\n");
        return argc <= command_index ? 127 : 0;
    }

    command_bytes = (wcslen(command_tail(command_index)) + 1) * sizeof(wchar_t);
    command = HeapAlloc(GetProcessHeap(), 0, command_bytes);
    if (!command) {
        fprintf(stderr, "wtime: cannot allocate command line\n");
        return 127;
    }
    memcpy(command, command_tail(command_index), command_bytes);

    if (!QueryPerformanceFrequency(&frequency)) {
        report_error("QueryPerformanceFrequency", GetLastError());
        HeapFree(GetProcessHeap(), 0, command);
        return 127;
    }
    if (!SetConsoleCtrlHandler(console_handler, TRUE)) {
        report_error("SetConsoleCtrlHandler", GetLastError());
        HeapFree(GetProcessHeap(), 0, command);
        return 127;
    }

    setup_error = prepare_child_io(&startup, child_handles, show_output);
    if (setup_error) {
        close_child_io(&startup, child_handles);
        HeapFree(GetProcessHeap(), 0, command);
        report_error("child I/O setup", setup_error);
        return 127;
    }

    QueryPerformanceCounter(&start);
    if (!CreateProcessW(NULL, command, NULL, NULL, TRUE, EXTENDED_STARTUPINFO_PRESENT,
                        NULL, NULL, &startup.StartupInfo, &process)) {
        DWORD error = GetLastError();
        close_child_io(&startup, child_handles);
        HeapFree(GetProcessHeap(), 0, command);
        report_error("CreateProcessW", error);
        return 127;
    }
    CloseHandle(process.hThread);
    wait_result = WaitForSingleObject(process.hProcess, INFINITE);
    wait_error = wait_result == WAIT_FAILED ? GetLastError() : 0;
    QueryPerformanceCounter(&end);
    close_child_io(&startup, child_handles);
    HeapFree(GetProcessHeap(), 0, command);
    if (wait_result != WAIT_OBJECT_0) {
        report_error("WaitForSingleObject", wait_error);
        CloseHandle(process.hProcess);
        return 127;
    }

    /* Read lifetime totals and high-water marks once, retaining the handle. */
    times_error = GetProcessTimes(process.hProcess, &created, &exited,
                                 &kernel, &user) ? 0 : GetLastError();
    memory.cb = sizeof(memory);
    memory_error = GetProcessMemoryInfo(process.hProcess, &memory,
                                       sizeof(memory)) ? 0 : GetLastError();
    io_error = GetProcessIoCounters(process.hProcess, &io) ? 0 : GetLastError();
    cycles_error = QueryProcessCycleTime(process.hProcess, &cycles)
                   ? 0 : GetLastError();
    exit_error = GetExitCodeProcess(process.hProcess, &exit_code)
                 ? 0 : GetLastError();
    CloseHandle(process.hProcess);

    elapsed = (double)(end.QuadPart - start.QuadPart) / (double)frequency.QuadPart;
    fprintf(stderr, "\nwtime (launched process):\n");
    fprintf(stderr, "  %-18s %.6f s\n", "Elapsed:", elapsed);
    if (!times_error) {
        double user_time = cpu_seconds(user);
        double kernel_time = cpu_seconds(kernel);
        fprintf(stderr, "  %-18s %.6f s\n", "User CPU:", user_time);
        fprintf(stderr, "  %-18s %.6f s\n", "Kernel CPU:", kernel_time);
        if (elapsed > 0)
            fprintf(stderr, "  %-18s %.4f\n", "Average cores:",
                    (user_time + kernel_time) / elapsed);
        else
            fprintf(stderr, "  Average cores:     unavailable (zero elapsed time)\n");
    } else {
        fprintf(stderr, "  User CPU / kernel CPU / average cores: unavailable\n");
        report_error("GetProcessTimes", times_error);
    }
    if (!memory_error) {
        print_bytes("Peak working set:", (unsigned long long)memory.PeakWorkingSetSize);
        print_bytes("Peak commit:", (unsigned long long)memory.PeakPagefileUsage);
    } else {
        fprintf(stderr, "  Peak working set / peak commit: unavailable\n");
        report_error("GetProcessMemoryInfo", memory_error);
    }
    if (!io_error) {
        print_bytes("Read bytes:", (unsigned long long)io.ReadTransferCount);
        print_bytes("Write bytes:", (unsigned long long)io.WriteTransferCount);
        fprintf(stderr, "  %-18s %llu\n", "Read I/O ops:",
                (unsigned long long)io.ReadOperationCount);
        fprintf(stderr, "  %-18s %llu\n", "Write I/O ops:",
                (unsigned long long)io.WriteOperationCount);
        fprintf(stderr, "  %-18s %llu\n", "Other I/O ops:",
                (unsigned long long)io.OtherOperationCount);
    } else {
        fprintf(stderr, "  Read bytes / write bytes / I/O ops: unavailable\n");
        report_error("GetProcessIoCounters", io_error);
    }
    if (!cycles_error)
        fprintf(stderr, "  %-18s %llu\n", "CPU cycles:", (unsigned long long)cycles);
    else {
        fprintf(stderr, "  CPU cycles:        unavailable\n");
        report_error("QueryProcessCycleTime", cycles_error);
    }
    if (exit_error) {
        fprintf(stderr, "  Exit code:         unavailable\n");
        report_error("GetExitCodeProcess", exit_error);
        return 127;
    }
    fprintf(stderr, "  %-18s %lu (0x%08lX)\n", "Exit code:",
            (unsigned long)exit_code, (unsigned long)exit_code);
    return (int)exit_code;
}
