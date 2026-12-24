// Each binary lists its tests without arguments and runs one test by name.
#pragma once
#include <stdio.h>
#include <string.h>

typedef struct { const char *name; void (*run)(void); } unit_test_t;
static int check_failures;

#define CHECK_EQ(actual, expected) do { \
    const long actual_ = (long)(actual), expected_ = (long)(expected); \
    if (actual_ != expected_) { \
        fprintf(stderr, "%s:%d: %s is %ld, expected %ld\n", __FILE__, __LINE__, #actual, actual_, expected_); \
        check_failures++; \
    } \
} while (0)

static int run_tests(int argc, char **argv, const unit_test_t *tests, size_t count) {
    for (size_t i = 0; i < count; i++) {
        if (argc < 2) puts(tests[i].name);
        else if (!strcmp(argv[1], tests[i].name)) {
            tests[i].run();
            return check_failures != 0;
        }
    }
    return argc < 2 ? 0 : 2;
}
