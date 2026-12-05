// Built with REAL_ENABLE_ASSERTS=0 regardless of the build type; see tests/CMakeLists.txt.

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

static_assert(REAL_ENABLE_ASSERTS == 0, "this test must be built with assertions disabled");

TEST_CASE("a disabled assertion does not evaluate its condition", "[assert]") {
    int evaluations = 0;
    REAL_ASSERT(countEvaluation(evaluations));
    REAL_ASSERT(countEvaluation(evaluations), "with a message");
    REQUIRE(evaluations == 0);
}

TEST_CASE("a disabled assertion does not fail on a false condition", "[assert]") {
    bool reachedEnd = false;
    REAL_ASSERT(false, "never checked");
    reachedEnd = true;
    REQUIRE(reachedEnd);
}
