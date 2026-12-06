#include "real/render/adapter.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>

#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using Catch::Matchers::Equals;
using real::render::AdapterCandidate;
using real::render::AdapterCapabilities;

namespace {

const AdapterCapabilities kBaseline{
    .featureLevel = {.major = 12, .minor = 2},
    .shaderModel = {.major = 6, .minor = 6},
    .resourceBindingTier = 3,
    .enhancedBarriers = true,
};

AdapterCandidate hardwareAdapter(std::string name, AdapterCapabilities capabilities) {
    return {.name = std::move(name), .software = false, .capabilities = capabilities};
}

} // namespace

TEST_CASE("an adapter that meets the baseline has no unmet requirements", "[render][adapter]") {
    REQUIRE(real::render::unmetRequirements(hardwareAdapter("GPU", kBaseline)).empty());
}

TEST_CASE("an adapter beyond the baseline is suitable", "[render][adapter]") {
    AdapterCapabilities newer = kBaseline;
    newer.shaderModel = {.major = 6, .minor = 9};
    REQUIRE(real::render::unmetRequirements(hardwareAdapter("GPU", newer)).empty());
}

TEST_CASE("a software adapter is never suitable", "[render][adapter]") {
    const AdapterCandidate warp{
        .name = "Microsoft Basic Render Driver", .software = true, .capabilities = std::nullopt};
    REQUIRE_THAT(real::render::unmetRequirements(warp),
                 Equals(std::vector<std::string>{"software adapter"}));
}

TEST_CASE("an adapter without a Direct3D 12 device is not suitable", "[render][adapter]") {
    const AdapterCandidate adapter{
        .name = "Old GPU", .software = false, .capabilities = std::nullopt};
    REQUIRE_THAT(real::render::unmetRequirements(adapter),
                 Equals(std::vector<std::string>{"no Direct3D 12 device"}));
}

TEST_CASE("every unmet requirement is reported with what was found", "[render][adapter]") {
    const AdapterCapabilities old{
        .featureLevel = {.major = 12, .minor = 1},
        .shaderModel = {.major = 6, .minor = 5},
        .resourceBindingTier = 2,
        .enhancedBarriers = false,
    };
    REQUIRE_THAT(real::render::unmetRequirements(hardwareAdapter("Old GPU", old)),
                 Equals(std::vector<std::string>{
                     "feature level 12_1, needs 12_2",
                     "shader model 6.5, needs 6.6",
                     "resource binding tier 2, needs 3",
                     "no Enhanced Barriers",
                 }));
}

TEST_CASE("each requirement is checked on its own", "[render][adapter]") {
    AdapterCapabilities capabilities = kBaseline;
    capabilities.enhancedBarriers = false;
    REQUIRE_THAT(real::render::unmetRequirements(hardwareAdapter("GPU", capabilities)),
                 Equals(std::vector<std::string>{"no Enhanced Barriers"}));
}

TEST_CASE("the first suitable adapter is selected", "[render][adapter]") {
    AdapterCapabilities tooOld = kBaseline;
    tooOld.featureLevel = {.major = 12, .minor = 1};
    const std::array adapters{
        hardwareAdapter("Old GPU", tooOld),
        hardwareAdapter("First good GPU", kBaseline),
        hardwareAdapter("Second good GPU", kBaseline),
    };
    REQUIRE(real::render::selectAdapter(adapters) == std::optional<std::size_t>{1});
}

TEST_CASE("no adapter is selected when none is suitable", "[render][adapter]") {
    const std::array adapters{
        AdapterCandidate{.name = "Microsoft Basic Render Driver",
                         .software = true,
                         .capabilities = std::nullopt},
        AdapterCandidate{.name = "Old GPU", .software = false, .capabilities = std::nullopt},
    };
    REQUIRE_FALSE(real::render::selectAdapter(adapters).has_value());
    REQUIRE_FALSE(real::render::selectAdapter({}).has_value());
}
