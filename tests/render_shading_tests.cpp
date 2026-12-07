#include "real/render/renderer.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <glm/vec3.hpp>

#include <cmath>
#include <numbers>

#include "shading_reference.hpp"

// The BRDF's pieces, checked on the CPU reference that the GPU tests in render_gpu_tests.cpp check
// the shader against (docs/adr/0026-physically-based-shading-in-physical-light-units.md).

namespace {

using Catch::Matchers::WithinAbs;
namespace shading = real::tests::shading;

// The integral of a function of θ, the angle from the normal, over the hemisphere: 2π times the
// integral from 0 to π/2 of f(θ) sin θ dθ, by the midpoint rule. Steps fine enough for GGX's
// sharpest lobe, at the smallest roughness, whose width is about α².
template <typename Function>
double overHemisphere(Function function) {
    constexpr int kSteps = 200'000;
    constexpr double kStep = std::numbers::pi / 2.0 / kSteps;
    double sum = 0.0;
    for (int step = 0; step < kSteps; ++step) {
        const double theta = (step + 0.5) * kStep;
        sum += function(theta) * std::sin(theta);
    }
    return 2.0 * std::numbers::pi * sum * kStep;
}

} // namespace

TEST_CASE("GGX integrates to 1 over the projected hemisphere", "[render][shading]") {
    // The microfacets' projected area adds up to the surface's: ∫ D(h) (n·h) dω = 1.
    const float roughness = GENERATE(shading::kMinRoughness, 0.1F, 0.25F, 0.5F, 0.75F, 1.0F);
    const float alpha = roughness * roughness;

    const double integral = overHemisphere([alpha](double theta) {
        const auto cosine = static_cast<float>(std::cos(theta));
        return static_cast<double>(shading::ggxDistribution(cosine, alpha) * cosine);
    });

    // At the smallest roughness the whole lobe lies within a few thousandths of a radian of the
    // normal, where N·H² (α² − 1) + 1 cancels down to about α² in 32-bit floats, as it does in the
    // shader, and loses a few tenths of a percent.
    const double tolerance = roughness < 0.1F ? 5e-3 : 1e-3;
    CAPTURE(roughness);
    CHECK_THAT(integral, WithinAbs(1.0, tolerance));
}

TEST_CASE("Fresnel at normal incidence is F0", "[render][shading]") {
    const glm::vec3 f0 = GENERATE(shading::kDielectricF0, glm::vec3{0.95F, 0.64F, 0.54F});

    const glm::vec3 fresnel = shading::schlickFresnel(f0, 1.0F);

    CHECK(fresnel == f0);
}

TEST_CASE("Fresnel at grazing incidence reflects everything", "[render][shading]") {
    const glm::vec3 fresnel = shading::schlickFresnel(shading::kDielectricF0, 0.0F);

    CHECK_THAT(fresnel.x, WithinAbs(1.0, 1e-6));
    CHECK_THAT(fresnel.y, WithinAbs(1.0, 1e-6));
    CHECK_THAT(fresnel.z, WithinAbs(1.0, 1e-6));
}

TEST_CASE("Smith visibility seen and lit head-on is a quarter whatever the roughness",
          "[render][shading]") {
    // G is 1 with no masking, which leaves the 1 / (4 N·L N·V) of the specular BRDF.
    const float roughness = GENERATE(shading::kMinRoughness, 0.5F, 1.0F);
    const float alpha = roughness * roughness;

    CHECK_THAT(shading::smithVisibility(1.0F, 1.0F, alpha), WithinAbs(0.25, 1e-6));
}

TEST_CASE("A metal has no diffuse light and reflects in its base colour", "[render][shading]") {
    const glm::vec3 gold{1.0F, 0.78F, 0.34F};
    const shading::Surface surface{.baseColor = gold, .metallic = 1.0F, .roughness = 0.5F};
    const real::render::DirectionalLight light{.direction = {0.0F, 0.0F, -1.0F},
                                               .illuminance = 1.0F};
    const real::render::AmbientLight ambient{.sky = {1.0F, 1.0F, 1.0F},
                                             .ground = {1.0F, 1.0F, 1.0F}};

    const shading::Shading result = shading::shade(surface, light, ambient);

    CHECK(result.directDiffuse == glm::vec3{0.0F});
    CHECK(result.ambientDiffuse == glm::vec3{0.0F});
    // Head-on, Fresnel is F0, the base colour itself, so the specular keeps its hue.
    const glm::vec3 ratio = result.directSpecular / gold;
    CHECK_THAT(ratio.y, WithinAbs(static_cast<double>(ratio.x), 1e-6));
    CHECK_THAT(ratio.z, WithinAbs(static_cast<double>(ratio.x), 1e-6));
}

TEST_CASE("A mirror's environment BRDF is Schlick's Fresnel at the view angle",
          "[render][shading]") {
    // As roughness goes to 0, every microfacet faces along the normal, so the integral over the
    // lobe is F at V·H = N·V. The table's smoothest row, at roughness 1/256, is close enough.
    const glm::vec3 f0{0.9F, 0.6F, 0.2F};
    for (const float nDotV : {0.2F, 0.5F, 0.8F, 0.99F}) {
        CAPTURE(nDotV);
        const glm::vec3 expected = shading::schlickFresnel(f0, nDotV);
        const glm::vec3 actual = shading::environmentBrdf(f0, 0.0F, nDotV);
        CHECK_THAT(actual.x, WithinAbs(static_cast<double>(expected.x), 0.005));
        CHECK_THAT(actual.y, WithinAbs(static_cast<double>(expected.y), 0.005));
        CHECK_THAT(actual.z, WithinAbs(static_cast<double>(expected.z), 0.005));
    }
}
