#include "real/editor/stats_overlay.hpp"

#include <chrono>
#include <format>
#include <string_view>

#include <imgui.h>

namespace real::editor {

namespace {

// A time in milliseconds, as wide as a missing one is shown.
std::string milliseconds(std::chrono::nanoseconds time) {
    return std::format("{:6.2f}", std::chrono::duration<double, std::milli>(time).count());
}

// One line for one kind of time: its average and its longest.
std::string timeLine(std::string_view label, const std::optional<TimeSummary>& summary) {
    if (!summary) {
        return std::format("{} {:>6} ms  max {:>6}", label, "--", "--");
    }
    return std::format("{} {} ms  max {}", label, milliseconds(summary->average),
                       milliseconds(summary->longest));
}

} // namespace

std::vector<std::string> statsOverlayLines(const std::optional<FrameSummary>& summary, bool vsync) {
    std::vector<std::string> lines;
    lines.push_back(summary ? std::format("{:4.0f} FPS {} ms", summary->framesPerSecond,
                                          milliseconds(summary->frameTime.average))
                            : std::format("{:>4} FPS {:>6} ms", "--", "--"));
    lines.push_back(timeLine("CPU", summary ? std::optional{summary->cpuTime} : std::nullopt));
    lines.push_back(timeLine("GPU", summary ? summary->gpuTime : std::nullopt));
    if (!vsync) {
        lines.emplace_back("vsync off");
    }
    return lines;
}

void showStatsOverlay(const std::optional<FrameSummary>& summary, bool vsync) {
    const ImGuiViewport& viewport = *ImGui::GetMainViewport();
    // Half a line from the corner, so that the margin grows with the display scale like the text.
    const float margin = ImGui::GetFontSize() / 2.0F;
    ImGui::SetNextWindowPos(
        {viewport.WorkPos.x + viewport.WorkSize.x - margin, viewport.WorkPos.y + margin},
        ImGuiCond_Always, {1.0F, 0.0F});
    constexpr float kBackgroundAlpha = 0.35F;
    ImGui::SetNextWindowBgAlpha(kBackgroundAlpha);
    constexpr ImGuiWindowFlags kFlags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoDocking |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_NoNav;
    if (ImGui::Begin("##stats overlay", nullptr, kFlags)) {
        for (const std::string& line : statsOverlayLines(summary, vsync)) {
            ImGui::TextUnformatted(line.c_str());
        }
    }
    ImGui::End();
}

} // namespace real::editor
