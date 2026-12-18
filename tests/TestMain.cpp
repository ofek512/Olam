#include "TestFramework.h"

#include <cstring>

// Runs every test, or with arguments only the tests whose names contain one of them.
int main(int argc, char **argv)
{
    int failedTests = 0;
    int ran = 0;
    for (const auto &test : olam::test::registry())
    {
        bool selected = argc <= 1;
        for (int i = 1; i < argc && !selected; ++i)
            selected = std::strstr(test.name, argv[i]) != nullptr;
        if (!selected)
            continue;
        ++ran;
        const int before = olam::test::failureCount();
        test.body();
        const bool passed = olam::test::failureCount() == before;
        if (!passed)
            ++failedTests;
        std::printf("[%s] %s\n", passed ? " OK " : "FAIL", test.name);
    }

    std::printf("\n%d tests, %d failed\n", ran, failedTests);
    return failedTests == 0 ? 0 : 1;
}
