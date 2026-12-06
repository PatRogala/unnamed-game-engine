#include "real/render/adapter.hpp"

#include <algorithm>
#include <format>

namespace real::render {

std::vector<std::string> unmetRequirements(const AdapterCandidate& adapter) {
    if (adapter.software) {
        return {"software adapter"};
    }
    if (!adapter.capabilities) {
        return {"no Direct3D 12 device"};
    }

    const AdapterCapabilities& found = *adapter.capabilities;
    std::vector<std::string> unmet;
    if (found.featureLevel < kRequiredFeatureLevel) {
        unmet.push_back(std::format("feature level {}_{}, needs {}_{}", found.featureLevel.major,
                                    found.featureLevel.minor, kRequiredFeatureLevel.major,
                                    kRequiredFeatureLevel.minor));
    }
    if (found.shaderModel < kRequiredShaderModel) {
        unmet.push_back(std::format("shader model {}.{}, needs {}.{}", found.shaderModel.major,
                                    found.shaderModel.minor, kRequiredShaderModel.major,
                                    kRequiredShaderModel.minor));
    }
    if (found.resourceBindingTier < kRequiredResourceBindingTier) {
        unmet.push_back(std::format("resource binding tier {}, needs {}", found.resourceBindingTier,
                                    kRequiredResourceBindingTier));
    }
    if (!found.enhancedBarriers) {
        unmet.emplace_back("no Enhanced Barriers");
    }
    return unmet;
}

std::optional<std::size_t> selectAdapter(std::span<const AdapterCandidate> adapters) {
    const auto suitable = std::ranges::find_if(adapters, [](const AdapterCandidate& adapter) {
        return unmetRequirements(adapter).empty();
    });
    if (suitable == adapters.end()) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(suitable - adapters.begin());
}

} // namespace real::render
