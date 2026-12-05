#include "real/assert.hpp"

#include <catch2/catch_test_macros.hpp>

// A function call rather than `++count` in the condition: clang warns about an expression
// with side effects in an unevaluated context, which is what a disabled assertion is. Not
// in an anonymous namespace, because clang also warns about an internal function that is
// only used in an unevaluated context.
bool countEvaluation(int& count) {
    ++count;
    return true;
}

// Failing assertions end the process; CheckAssertProbe.cmake covers them.

TEST_CASE("a passing assertion lets execution continue", "[assert]") {
    bool reachedEnd = false;
    REAL_ASSERT(1 + 1 == 2);
    REAL_ASSERT(1 + 1 == 2, "arithmetic works");
    reachedEnd = true;
    REQUIRE(reachedEnd);
}

TEST_CASE("an assertion evaluates its condition once when enabled and never when disabled",
          "[assert]") {
    int evaluations = 0;
    REAL_ASSERT(countEvaluation(evaluations));
    REQUIRE(evaluations == REAL_ENABLE_ASSERTS);
}
