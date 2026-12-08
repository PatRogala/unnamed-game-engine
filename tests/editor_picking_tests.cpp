#include "real/editor/picking.hpp"
#include "real/scene/scene.hpp"

#include <catch2/catch_test_macros.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>

#include <cstdint>
#include <optional>

using real::editor::pickedSelection;
using real::editor::pixelAt;

TEST_CASE("picking: a position in window size units becomes the pixel under it",
          "[editor][picking]") {
    SECTION("where window size and pixel size are the same, as on Windows") {
        CHECK(pixelAt({10.5F, 20.9F}, {1280, 720}, {1280, 720}) == glm::ivec2{10, 20});
    }
    SECTION("where a scaled display has twice the pixels in each direction") {
        CHECK(pixelAt({10.5F, 20.25F}, {640, 360}, {1280, 720}) == glm::ivec2{21, 40});
    }
    SECTION("rounded down, so the window's far edge is just past its last pixel") {
        CHECK(pixelAt({0.0F, 0.0F}, {640, 360}, {1280, 720}) == glm::ivec2{0, 0});
        CHECK(pixelAt({639.9F, 359.9F}, {640, 360}, {1280, 720}) == glm::ivec2{1279, 719});
    }
    SECTION("nothing for a window with no size") {
        CHECK_FALSE(pixelAt({0.0F, 0.0F}, {0, 0}, {0, 0}).has_value());
    }
}

TEST_CASE("picking: the answer selects the object it names, if it still exists",
          "[editor][picking]") {
    real::scene::Scene scene;
    const real::scene::ObjectId crate = scene.add("Crate", "crate.glb", glm::mat4{1.0F});
    const real::scene::ObjectId barrel = scene.add("Barrel", "barrel.glb", glm::mat4{1.0F});

    CHECK(pickedSelection(scene, static_cast<std::uint32_t>(barrel)) == barrel);
    SECTION("none where nothing was picked") {
        CHECK(pickedSelection(scene, 0) == real::scene::kNoObject);
    }
    SECTION("none where the object was deleted before the answer came") {
        REQUIRE(scene.remove(crate));
        CHECK(pickedSelection(scene, static_cast<std::uint32_t>(crate)) == real::scene::kNoObject);
    }
}
