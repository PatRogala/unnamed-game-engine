#include "real/editor/unsaved_changes.hpp"
#include "real/scene/scene.hpp"

#include <catch2/catch_test_macros.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

using real::editor::UnsavedChanges;
using real::scene::Scene;

namespace {

constexpr bool kEditing = true;
constexpr bool kNotEditing = false;

glm::mat4 raisedBy(float metres) {
    return glm::translate(glm::mat4{1.0F}, glm::vec3{0.0F, metres, 0.0F});
}

} // namespace

TEST_CASE("A scene starts with no unsaved changes", "[editor][unsaved_changes]") {
    Scene scene;
    scene.add("Box", "Box.glb", glm::mat4{1.0F});
    UnsavedChanges changes{scene};
    changes.notice(scene, kNotEditing);
    CHECK_FALSE(changes.any());
}

TEST_CASE("Each kind of edit to the scene is an unsaved change", "[editor][unsaved_changes]") {
    Scene scene;
    const auto box = scene.add("Box", "Box.glb", glm::mat4{1.0F});
    UnsavedChanges changes{scene};

    SECTION("adding") {
        scene.add("Avocado", "Avocado.glb", glm::mat4{1.0F});
    }
    SECTION("deleting") {
        scene.remove(box);
    }
    SECTION("duplicating") {
        scene.duplicate(box);
    }
    SECTION("renaming") {
        scene.rename(box, "Crate");
    }
    SECTION("transforming") {
        scene.setTransform(box, raisedBy(1.0F));
    }
    SECTION("editing the lighting") {
        scene.lighting().light.illuminance = 500.0F;
    }
    SECTION("editing the environment") {
        scene.lighting().environment.shown = false;
    }
    SECTION("editing the exposure") {
        scene.lighting().ev100 = 9.0F;
    }

    changes.notice(scene, kNotEditing);
    CHECK(changes.any());
}

TEST_CASE("A drag is counted when it is let go", "[editor][unsaved_changes]") {
    Scene scene;
    const auto box = scene.add("Box", "Box.glb", glm::mat4{1.0F});
    UnsavedChanges changes{scene};

    scene.setTransform(box, raisedBy(1.0F));
    changes.notice(scene, kEditing);
    scene.setTransform(box, raisedBy(2.0F));
    changes.notice(scene, kEditing);
    CHECK_FALSE(changes.any());

    changes.notice(scene, kNotEditing);
    CHECK(changes.any());
}

TEST_CASE("A drag that ends where it began is no change", "[editor][unsaved_changes]") {
    Scene scene;
    const auto box = scene.add("Box", "Box.glb", glm::mat4{1.0F});
    UnsavedChanges changes{scene};

    scene.setTransform(box, raisedBy(1.0F));
    changes.notice(scene, kEditing);
    scene.setTransform(box, glm::mat4{1.0F});
    changes.notice(scene, kNotEditing);
    CHECK_FALSE(changes.any());
}

TEST_CASE("Undoing an edit by hand leaves the unsaved change", "[editor][unsaved_changes]") {
    Scene scene;
    const auto box = scene.add("Box", "Box.glb", glm::mat4{1.0F});
    UnsavedChanges changes{scene};

    scene.rename(box, "Crate");
    changes.notice(scene, kNotEditing);
    scene.rename(box, "Box");
    changes.notice(scene, kNotEditing);
    CHECK(changes.any());
}

TEST_CASE("Clearing forgets the unsaved changes and starts from the scene given",
          "[editor][unsaved_changes]") {
    Scene scene;
    const auto box = scene.add("Box", "Box.glb", glm::mat4{1.0F});
    UnsavedChanges changes{scene};
    scene.rename(box, "Crate");
    changes.notice(scene, kNotEditing);
    REQUIRE(changes.any());

    changes.clear(scene);
    CHECK_FALSE(changes.any());
    changes.notice(scene, kNotEditing);
    CHECK_FALSE(changes.any());

    scene.rename(box, "Box");
    changes.notice(scene, kNotEditing);
    CHECK(changes.any());
}
