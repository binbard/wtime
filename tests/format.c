/* Exercise the actual formatters at unit boundaries without launching a process. */
#define wmain wtime_program_main
#include "../wtime.c"
#undef wmain

int wmain(void)
{
    static const struct {
        unsigned long long bytes;
        const char *expected;
    } cases[] = {
        {0, "0 B"},
        {483, "483 B"},
        {1023, "1023 B"},
        {1024, "1.000 KiB"},
        {1536, "1.500 KiB"},
        {1048575, "1023.999 KiB"},
        {1048576, "1.000 MiB"},
        {1073741824, "1.000 GiB"},
        {1099511627776ULL, "1.000 TiB"}
    };
    static const struct {
        double seconds;
        const char *expected;
    } durations[] = {
        {0, "0.000000 s"},
        {59.999999, "59.999999 s"},
        {60, "60.000000 s (1m 0s)"},
        {166.564389, "166.564389 s (2m 46s)"},
        {3599.999999, "3599.999999 s (59m 59s)"},
        {3600, "3600.000000 s (1h 0m 0s)"},
        {3661.5, "3661.500000 s (1h 1m 1s)"}
    };
    size_t i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        char actual[64];
        format_bytes(actual, sizeof(actual), cases[i].bytes);
        if (strcmp(actual, cases[i].expected)) {
            fprintf(stderr, "%llu bytes: expected '%s', got '%s'\n",
                    cases[i].bytes, cases[i].expected, actual);
            return 1;
        }
    }
    for (i = 0; i < sizeof(durations) / sizeof(durations[0]); ++i) {
        char actual[96];
        format_seconds(actual, sizeof(actual), durations[i].seconds);
        if (strcmp(actual, durations[i].expected)) {
            fprintf(stderr, "%.6f seconds: expected '%s', got '%s'\n",
                    durations[i].seconds, durations[i].expected, actual);
            return 1;
        }
    }
    return 0;
}
