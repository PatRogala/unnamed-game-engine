#ifndef REAL_RENDER_ADAPTER_HPP
#define REAL_RENDER_ADAPTER_HPP

#include <compare>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace real::render {

// A Direct3D version number such as feature level 12_2 or shader model 6.6.
struct ApiVersion {
    int major = 0;
    int minor = 0;

    auto operator<=>(const ApiVersion&) const = default;
};

// What a hardware adapter's Direct3D 12 device reports. Kept free of D3D12 types so that the
// selection rule below can be tested with made-up adapters.
struct AdapterCapabilities {
    ApiVersion featureLevel;
    ApiVersion shaderModel;
    int resourceBindingTier = 0;
    bool enhancedBarriers = false;
};

// An adapter as the operating system lists it (see CONTEXT.md). `capabilities` is empty for a
// software adapter, which is never asked, and for an adapter no Direct3D 12 device could be
// created on.
struct AdapterCandidate {
    std::string name;
    bool software = false;
    std::optional<AdapterCapabilities> capabilities;
};

// The engine's baseline from docs/adr/0007-direct3d-12-on-windows.md.
inline constexpr ApiVersion kRequiredFeatureLevel{.major = 12, .minor = 2};
inline constexpr ApiVersion kRequiredShaderModel{.major = 6, .minor = 6};
inline constexpr int kRequiredResourceBindingTier = 3;

// Why the adapter cannot be used, one short reason per unmet requirement, such as
// "feature level 12_1, needs 12_2". Empty if the adapter meets the baseline.
[[nodiscard]] std::vector<std::string> unmetRequirements(const AdapterCandidate& adapter);

// The index of the first adapter that meets the baseline. Adapters are expected in order of
// preference, so the first suitable one is the best.
[[nodiscard]] std::optional<std::size_t> selectAdapter(std::span<const AdapterCandidate> adapters);

} // namespace real::render

#endif // REAL_RENDER_ADAPTER_HPP
