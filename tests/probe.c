#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

static int workload(const wchar_t *path)
{
    const SIZE_T memory_size = 32u * 1024u * 1024u;
    const DWORD io_size = 4u * 1024u * 1024u;
    unsigned char *memory = VirtualAlloc(NULL, memory_size,
                                        MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    HANDLE file;
    DWORD transferred;
    LARGE_INTEGER frequency, start, now;
    volatile unsigned long accumulator = 1;
    SIZE_T i;
    int result = 0;

    if (!memory)
        return 10;
    for (i = 0; i < memory_size; i += 4096)
        memory[i] = 42;
    file = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, NULL,
                       CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY |
                       FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        VirtualFree(memory, 0, MEM_RELEASE);
        return 11;
    }
    if (!WriteFile(file, memory, io_size, &transferred, NULL) || transferred != io_size)
        result = 12;
    if (SetFilePointer(file, 0, NULL, FILE_BEGIN) == INVALID_SET_FILE_POINTER)
        result = 13;
    if (!ReadFile(file, memory, io_size, &transferred, NULL) || transferred != io_size)
        result = 14;
    if (memory[0] != 42)
        result = 15;
    CloseHandle(file);

    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&start);
    do {
        for (i = 0; i < 100000; ++i)
            accumulator = accumulator * 1664525u + 1013904223u;
        QueryPerformanceCounter(&now);
    } while ((double)(now.QuadPart - start.QuadPart) / (double)frequency.QuadPart < 0.2);
    Sleep(150);
    VirtualFree(memory, 0, MEM_RELEASE);
    puts("workload complete");
    return result;
}

int wmain(int argc, wchar_t **argv)
{
    int i;
    if (argc < 2)
        return 2;
    if (!wcscmp(argv[1], L"exit") && argc == 3)
        ExitProcess((DWORD)wcstoul(argv[2], NULL, 0));
    if (!wcscmp(argv[1], L"identity")) {
        printf("%lu\n", (unsigned long)GetCurrentProcessId());
        return 0;
    }
    if (!wcscmp(argv[1], L"arguments")) {
        printf("%d\n", argc - 2);
        for (i = 2; i < argc; ++i) {
            const wchar_t *p;
            for (p = argv[i]; *p; ++p)
                printf("%04X", (unsigned int)*p);
            putchar('\n');
        }
        return 0;
    }
    if (!wcscmp(argv[1], L"streams")) {
        char buffer[4096];
        size_t count;
        _setmode(_fileno(stdin), _O_BINARY);
        _setmode(_fileno(stdout), _O_BINARY);
        count = fread(buffer, 1, sizeof(buffer), stdin);
        if (count != 0)
            return 3;
        fputs("probe stdout\n", stdout);
        fputs("probe stderr\n", stderr);
        return ferror(stdin) ? 4 : 0;
    }
    if (!wcscmp(argv[1], L"metrics") && argc == 3)
        return workload(argv[2]);
    return 2;
}
