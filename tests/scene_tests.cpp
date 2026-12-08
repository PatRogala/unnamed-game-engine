#include "real/scene/lighting.hpp"
#include "real/scene/scene.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <filesystem>
#include <numbers>
#include <string>
#include <vector>

using real::scene::kNoObject;
using real::scene::ObjectId;
using real::scene::Scene;
using real::scene::SceneObject;

namespace {

const glm::mat4 kRaised = glm::translate(glm::mat4{1.0F}, glm::vec3{0.0F, 2.0F, 0.0F});

constexpr float kPi = std::numbers::pi_v<float>;
constexpr double kTolerance = 1e-5;

void requireNear(float actual, float expected) {
    REQUIRE_THAT(static_cast<double>(actual),
                 Catch::Matchers::WithinRel(static_cast<double>(expected), kTolerance));
}

void requireNear(const glm::vec3& actual, const glm::vec3& expected) {
    requireNear(actual.x, expected.x);
    requireNear(actual.y, expected.y);
    requireNear(actual.z, expected.z);
}

std::vector<ObjectId> idsOf(const Scene& scene) {
    std::vector<ObjectId> ids;
    for (const SceneObject& object : scene.objects()) {
        ids.push_back(object.id);
    }
    return ids;
}

std::vector<std::string> namesOf(const Scene& scene) {
    std::vector<std::string> names;
    for (const SceneObject& object : scene.objects()) {
        names.push_back(object.name);
    }
    return names;
}

} // namespace

TEST_CASE("A new scene holds no objects", "[scene]") {
    const Scene scene;

    CHECK(scene.objects().empty());
}

TEST_CASE("Adding an object stores what it was given under a new ID", "[scene]") {
    Scene scene;

    const ObjectId id = scene.add("Crate", "models/crate.glb", kRaised);

    REQUIRE(id != kNoObject);
    const SceneObject* object = scene.find(id);
    REQUIRE(object != nullptr);
    CHECK(object->id == id);
    CHECK(object->name == "Crate");
    CHECK(object->model == std::filesystem::path{"models/crate.glb"});
    CHECK(object->transform == kRaised);
}

TEST_CASE("Objects are listed in the order they were added", "[scene]") {
    Scene scene;
    const ObjectId first = scene.add("A", "a.glb", glm::mat4{1.0F});
    const ObjectId second = scene.add("B", "b.glb", glm::mat4{1.0F});
    const ObjectId third = scene.add("C", "c.glb", glm::mat4{1.0F});

    CHECK(idsOf(scene) == std::vector{first, second, third});
}

TEST_CASE("IDs are unique and increase", "[scene]") {
    Scene scene;
    const ObjectId first = scene.add("A", "a.glb", glm::mat4{1.0F});
    const ObjectId second = scene.add("B", "a.glb", glm::mat4{1.0F});

    CHECK(first != second);
    CHECK(first < second);
}

TEST_CASE("Deleting an object removes only that object", "[scene]") {
    Scene scene;
    const ObjectId first = scene.add("A", "a.glb", glm::mat4{1.0F});
    const ObjectId second = scene.add("B", "b.glb", glm::mat4{1.0F});
    const ObjectId third = scene.add("C", "c.glb", glm::mat4{1.0F});

    CHECK(scene.remove(second));

    CHECK(idsOf(scene) == std::vector{first, third});
    CHECK(namesOf(scene) == std::vector<std::string>{"A", "C"});
    CHECK(scene.find(second) == nullptr);
}

TEST_CASE("IDs are never reused after a delete", "[scene]") {
    Scene scene;
    scene.add("A", "a.glb", glm::mat4{1.0F});
    const ObjectId last = scene.add("B", "b.glb", glm::mat4{1.0F});
    REQUIRE(scene.remove(last));

    const ObjectId next = scene.add("C", "c.glb", glm::mat4{1.0F});

    CHECK(next != last);
    CHECK(last < next);
}

TEST_CASE("Unknown IDs are reported, not treated as programmer errors", "[scene]") {
    Scene scene;
    const ObjectId deleted = scene.add("A", "a.glb", glm::mat4{1.0F});
    REQUIRE(scene.remove(deleted));

    for (const ObjectId id : {kNoObject, deleted, ObjectId{1000}}) {
        CHECK(scene.find(id) == nullptr);
        CHECK_FALSE(scene.remove(id));
        CHECK_FALSE(scene.rename(id, "B"));
        CHECK_FALSE(scene.setTransform(id, kRaised));
        CHECK(scene.duplicate(id) == kNoObject);
    }
    CHECK(scene.objects().empty());
}

TEST_CASE("Duplicating an object adds a copy with a new ID and a unique name", "[scene]") {
    Scene scene;
    const ObjectId original = scene.add("Crate", "models/crate.glb", kRaised);
    const ObjectId other = scene.add("Lamp", "models/lamp.glb", glm::mat4{1.0F});

    const ObjectId copyId = scene.duplicate(original);

    REQUIRE(copyId != kNoObject);
    CHECK(copyId != original);
    CHECK(other < copyId);
    const SceneObject* copy = scene.find(copyId);
    REQUIRE(copy != nullptr);
    CHECK(copy->name == "Crate 2");
    CHECK(copy->model == std::filesystem::path{"models/crate.glb"});
    CHECK(copy->transform == kRaised);
    CHECK(idsOf(scene) == std::vector{original, other, copyId});
}

TEST_CASE("A duplicate's name takes the lowest number not yet in use", "[scene]") {
    Scene scene;
    const ObjectId crate = scene.add("Crate", "crate.glb", glm::mat4{1.0F});
    const ObjectId second = scene.duplicate(crate);
    scene.duplicate(crate);
    REQUIRE(scene.remove(second));

    SECTION("from the original") {
        scene.duplicate(crate);

        CHECK(namesOf(scene) == std::vector<std::string>{"Crate", "Crate 3", "Crate 2"});
    }

    SECTION("from a numbered copy, whose number is replaced rather than extended") {
        const ObjectId third = scene.objects().back().id;

        scene.duplicate(third);

        CHECK(namesOf(scene) == std::vector<std::string>{"Crate", "Crate 3", "Crate 2"});
    }
}

TEST_CASE("Duplicating a name that ends in a number not preceded by a space appends one",
          "[scene]") {
    Scene scene;
    const ObjectId id = scene.add("Room101", "room.glb", glm::mat4{1.0F});

    const ObjectId copyId = scene.duplicate(id);

    REQUIRE(scene.find(copyId) != nullptr);
    CHECK(scene.find(copyId)->name == "Room101 2");
}

TEST_CASE("Renaming changes only the name", "[scene]") {
    Scene scene;
    const ObjectId id = scene.add("Crate", "crate.glb", kRaised);

    CHECK(scene.rename(id, "Box"));

    const SceneObject* object = scene.find(id);
    REQUIRE(object != nullptr);
    CHECK(object->id == id);
    CHECK(object->name == "Box");
    CHECK(object->model == std::filesystem::path{"crate.glb"});
    CHECK(object->transform == kRaised);
}

TEST_CASE("Setting the transform changes only the transform", "[scene]") {
    Scene scene;
    const ObjectId id = scene.add("Crate", "crate.glb", glm::mat4{1.0F});

    CHECK(scene.setTransform(id, kRaised));

    const SceneObject* object = scene.find(id);
    REQUIRE(object != nullptr);
    CHECK(object->id == id);
    CHECK(object->name == "Crate");
    CHECK(object->model == std::filesystem::path{"crate.glb"});
    CHECK(object->transform == kRaised);
}

TEST_CASE("A new scene has the default lighting", "[scene][lighting]") {
    const Scene scene;

    CHECK(scene.lighting() == real::scene::Lighting{});
}

TEST_CASE("The default light is a clear noon sun 45 degrees up, to the right of and behind",
          "[scene][lighting]") {
    const real::scene::DirectionalLight light;

    requireNear(light.elevation, kPi / 4.0F);
    requireNear(light.azimuth, kPi * 2.0F / 3.0F);
    CHECK(light.color == glm::vec3{1.0F, 1.0F, 1.0F});
    CHECK(light.illuminance == 100'000.0F);
}

TEST_CASE("The default ambient light is a clear blue sky over a darker, warmer ground",
          "[scene][lighting]") {
    const real::scene::AmbientLight ambient;

    requireNear(ambient.skyColor * ambient.skyLuminance, {4'000.0F, 5'000.0F, 6'500.0F});
    requireNear(ambient.groundColor * ambient.groundLuminance, {2'500.0F, 2'200.0F, 1'800.0F});
    // The tints' brightest channel is 1, so that the luminance alone says how strong each is.
    CHECK(ambient.skyColor.z == 1.0F);
    CHECK(ambient.groundColor.x == 1.0F);
}

TEST_CASE("The default environment names no panorama, is shown, unturned and clear-sky bright",
          "[scene][lighting]") {
    const real::scene::Environment environment;

    CHECK_FALSE(environment.panorama.has_value());
    CHECK(environment.yaw == 0.0F);
    CHECK(environment.shown);
    CHECK(environment.illuminance == 16'000.0F);
    CHECK(environment.luminanceCeiling == 1.5F);
}

TEST_CASE("The default exposure suits a clear noon", "[scene][lighting]") {
    CHECK(real::scene::Lighting{}.ev100 == 15.0F);
}

TEST_CASE("The lighting is edited in place and leaves the objects alone", "[scene][lighting]") {
    Scene scene;
    const ObjectId id = scene.add("Crate", "crate.glb", kRaised);

    scene.lighting().light.illuminance = 2'000.0F;
    scene.lighting().environment.panorama = "studio.hdr";
    scene.lighting().ev100 = 12.0F;

    CHECK(scene.lighting().light.illuminance == 2'000.0F);
    CHECK(scene.lighting().environment.panorama == "studio.hdr");
    CHECK(scene.lighting().ev100 == 12.0F);
    CHECK(idsOf(scene) == std::vector<ObjectId>{id});
}
