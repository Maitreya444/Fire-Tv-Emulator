#include "khel/log.h"
#include "test_harness.h"

#include <cstdio>

int main() {
    // Show only warnings and errors from the engine while testing.
    khel::set_log_sink([](khel::LogLevel level, const char* message) {
        if (level >= khel::LogLevel::Warn) std::fprintf(stderr, "    (engine) %s\n", message);
    });
    return khel::test::run_all();
}
