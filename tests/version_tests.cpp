#include "real/version.hpp"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("version reports the project version from CMake", "[version]") {
    REQUIRE(real::version() == REAL_EXPECTED_VERSION);
}
