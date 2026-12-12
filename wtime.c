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

static void print_wide(const wchar_t *text)
{
    HANDLE output = GetStdHandle(STD_ERROR_HANDLE);
    DWORD mode, written;
    int size;
    char *utf8;

    fflush(stderr);
    if (GetConsoleMode(output, &mode) &&
        WriteConsoleW(output, text, (DWORD)wcslen(text), &written, NULL))
        return;
    size = WideCharToMultiByte(CP_UTF8, 0, text, -1, NULL, 0, NULL, NULL);
    utf8 = size > 0 ? HeapAlloc(GetProcessHeap(), 0, (SIZE_T)size) : NULL;
    if (!utf8) {
        fputs("[unavailable]", stderr);
        return;
    }
    if (WideCharToMultiByte(CP_UTF8, 0, text, -1, utf8, size, NULL, NULL))
        fputs(utf8, stderr);
    HeapFree(GetProcessHeap(), 0, utf8);
}

static void report_launch_error(const wchar_t *program, DWORD error)
{
    const char *reason = NULL;
    wchar_t message[512];
    DWORD count;

    switch (error) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND: reason = "program not found"; break;
    case ERROR_ACCESS_DENIED: reason = "access denied"; break;
    case ERROR_BAD_EXE_FORMAT:
    case ERROR_EXE_MACHINE_TYPE_MISMATCH: reason = "not a valid executable"; break;
    case ERROR_ELEVATION_REQUIRED: reason = "administrator privileges required"; break;
    }
    fputs("Error: Failed to run command '", stderr);
    print_wide(program);
    fputs("': ", stderr);
    if (reason) {
        fputs(reason, stderr);
    } else {
        count = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                               NULL, error, 0, message, 512, NULL);
        while (count && (message[count - 1] == L'\r' || message[count - 1] == L'\n' ||
                         message[count - 1] == L'.'))
            message[--count] = L'\0';
        if (count)
            print_wide(message);
        else
            fputs("unable to start program", stderr);
    }
    fputc('\n', stderr);
}

static double cpu_seconds(FILETIME time)
{
    ULARGE_INTEGER value;
    value.LowPart = time.dwLowDateTime;
    value.HighPart = time.dwHighDateTime;
    return (double)value.QuadPart / 10000000.0;
}

static void format_seconds(char *buffer, size_t size, double seconds)
{
    unsigned long long whole = (unsigned long long)seconds;
    if (whole >= 3600)
        snprintf(buffer, size, "%.6f s (%lluh %llum %llus)", seconds,
                 whole / 3600, whole / 60 % 60, whole % 60);
    else if (whole >= 60)
        snprintf(buffer, size, "%.6f s (%llum %llus)", seconds, whole / 60, whole % 60);
    else
        snprintf(buffer, size, "%.6f s", seconds);
}

static void format_bytes(char *buffer, size_t size, unsigned long long bytes)
{
    static const char *units[] = {"B", "KiB", "MiB", "GiB", "TiB", "PiB", "EiB"};
    double value = (double)bytes;
    unsigned int unit = 0;

    if (bytes < 1024) {
        snprintf(buffer, size, "%llu B", bytes);
        return;
    }
    while (value >= 1024.0 && unit < sizeof(units) / sizeof(units[0]) - 1) {
        value /= 1024.0;
        ++unit;
    }
    snprintf(buffer, size, "%.3f %s", value, units[unit]);
}

static void print_bytes(const char *label, unsigned long long bytes)
{
    char formatted[64];
    fprintf(stderr, "  %-18s %llu bytes", label, bytes);
    if (bytes >= 1024) {
        format_bytes(formatted, sizeof(formatted), bytes);
        fprintf(stderr, " (%s)", formatted);
    }
    fputc('\n', stderr);
}

static void print_usage(FILE *out)
{
    fputs("Usage: wtime [options] <program> [arguments...]\n"
          "  -v, --verbose   Show all metrics\n"
          "  --show-output   Display child output (stdin still gets EOF)\n"
          "  -h, --help      Show help\n"
          "  --version       Show version\n"
          "Example: wtime -v cmd /c dir\n"
          "Metrics go to stderr; the command's exit code is returned.\n", out);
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
    wchar_t image_path[32768];
    DWORD image_size = sizeof(image_path) / sizeof(image_path[0]);
    BOOL have_image_path;
    wchar_t *command;
    SIZE_T command_bytes;
    double elapsed;
    char duration[96];
    int show_output = 0;
    int verbose = 0;
    int command_index = 1;

    for (; command_index < argc; ++command_index) {
        const wchar_t *option = argv[command_index];
        if (!wcscmp(option, L"--verbose") || !wcscmp(option, L"-v"))
            verbose = 1;
        else if (!wcscmp(option, L"--show-output"))
            show_output = 1;
        else if (!wcscmp(option, L"--version")) {
            printf("wtime %s\n", WTIME_VERSION);
            return 0;
        } else if (!wcscmp(option, L"--help") || !wcscmp(option, L"-h")) {
            print_usage(stdout);
            return 0;
        } else if (!wcscmp(option, L"--")) {
            ++command_index;
            break;
        } else {
            break;
        }
    }
    if (command_index >= argc) {
        print_usage(stderr);
        return 127;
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
    if (!CreateProcessW(NULL, command, NULL, NULL, TRUE,
                        EXTENDED_STARTUPINFO_PRESENT | CREATE_SUSPENDED,
                        NULL, NULL, &startup.StartupInfo, &process)) {
        DWORD error = GetLastError();
        close_child_io(&startup, child_handles);
        HeapFree(GetProcessHeap(), 0, command);
        report_launch_error(argv[command_index], error);
        return 127;
    }
    /* Capture the actual image path before even a very short command can exit. */
    have_image_path = QueryFullProcessImageNameW(process.hProcess, 0, image_path, &image_size);
    if (ResumeThread(process.hThread) == (DWORD)-1) {
        DWORD error = GetLastError();
        TerminateProcess(process.hProcess, 127);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        close_child_io(&startup, child_handles);
        HeapFree(GetProcessHeap(), 0, command);
        report_launch_error(argv[command_index], error);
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
    cycles_error = !verbose || QueryProcessCycleTime(process.hProcess, &cycles)
                   ? 0 : GetLastError();
    exit_error = GetExitCodeProcess(process.hProcess, &exit_code)
                 ? 0 : GetLastError();
    CloseHandle(process.hProcess);

    elapsed = (double)(end.QuadPart - start.QuadPart) / (double)frequency.QuadPart;
    fputc('\n', stderr);
    if (have_image_path)
        print_wide(image_path);
    else
        fputs("Executable path unavailable", stderr);
    fprintf(stderr, " (PID %lu):\n", (unsigned long)process.dwProcessId);
    format_seconds(duration, sizeof(duration), elapsed);
    fprintf(stderr, "  %-18s %s\n", verbose ? "Wall time:" : "Elapsed:", duration);
    if (!times_error) {
        double user_time = cpu_seconds(user);
        double kernel_time = cpu_seconds(kernel);
        double total_cpu = user_time + kernel_time;
        if (verbose) {
            format_seconds(duration, sizeof(duration), user_time);
            fprintf(stderr, "  %-18s %s\n", "User CPU:", duration);
            format_seconds(duration, sizeof(duration), kernel_time);
            fprintf(stderr, "  %-18s %s\n", "Kernel CPU:", duration);
        } else {
            format_seconds(duration, sizeof(duration), total_cpu);
            fprintf(stderr, "  %-18s %s (%.0f%% kernel)\n", "CPU time:", duration,
                    total_cpu > 0 ? kernel_time / total_cpu * 100.0 : 0.0);
        }
        if (elapsed > 0)
            fprintf(stderr, "  %-18s %.4f\n", verbose ? "Average cores:" : "Avg cores:",
                    total_cpu / elapsed);
        else
            fprintf(stderr, "  %-18s unavailable (zero elapsed time)\n",
                    verbose ? "Average cores:" : "Avg cores:");
    } else {
        fprintf(stderr, "  %s: unavailable\n", verbose ? "User CPU / kernel CPU / average cores"
                                                       : "CPU time / avg cores");
        report_error("GetProcessTimes", times_error);
    }
    if (!memory_error) {
        if (verbose) {
            print_bytes("Peak working set:", (unsigned long long)memory.PeakWorkingSetSize);
            print_bytes("Peak commit:", (unsigned long long)memory.PeakPagefileUsage);
        } else {
            char formatted[64];
            format_bytes(formatted, sizeof(formatted), (unsigned long long)memory.PeakPagefileUsage);
            fprintf(stderr, "  %-18s %s\n", "Memory:", formatted);
        }
    } else {
        fprintf(stderr, "  %s: unavailable\n", verbose ? "Peak working set / peak commit" : "Memory");
        report_error("GetProcessMemoryInfo", memory_error);
    }
    if (!io_error && verbose) {
        print_bytes("Read bytes:", (unsigned long long)io.ReadTransferCount);
        print_bytes("Write bytes:", (unsigned long long)io.WriteTransferCount);
        fprintf(stderr, "  %-18s %llu\n", "Read I/O ops:",
                (unsigned long long)io.ReadOperationCount);
        fprintf(stderr, "  %-18s %llu\n", "Write I/O ops:",
                (unsigned long long)io.WriteOperationCount);
        fprintf(stderr, "  %-18s %llu\n", "Other I/O ops:",
                (unsigned long long)io.OtherOperationCount);
    } else if (!io_error) {
        char read_bytes[64], write_bytes[64];
        format_bytes(read_bytes, sizeof(read_bytes), (unsigned long long)io.ReadTransferCount);
        format_bytes(write_bytes, sizeof(write_bytes), (unsigned long long)io.WriteTransferCount);
        fprintf(stderr, "  %-18s %s / %s\n", "Read/Write:", read_bytes, write_bytes);
    } else {
        fprintf(stderr, "  %s: unavailable\n", verbose ? "Read bytes / write bytes / I/O ops" : "Read/Write");
        report_error("GetProcessIoCounters", io_error);
    }
    if (verbose && !cycles_error)
        fprintf(stderr, "  %-18s %llu\n", "CPU cycles:", (unsigned long long)cycles);
    else if (verbose) {
        fprintf(stderr, "  CPU cycles:        unavailable\n");
        report_error("QueryProcessCycleTime", cycles_error);
    }
    if (exit_error) {
        fprintf(stderr, "  Exit code:         unavailable\n");
        report_error("GetExitCodeProcess", exit_error);
        return 127;
    }
    if (verbose)
        fprintf(stderr, "  %-18s %lu\n", "Exit code:", (unsigned long)exit_code);
    return (int)exit_code;
}
