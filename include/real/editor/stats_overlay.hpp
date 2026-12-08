#ifndef REAL_EDITOR_STATS_OVERLAY_HPP
#define REAL_EDITOR_STATS_OVERLAY_HPP

#include "real/frame_stats.hpp"

#include <optional>
#include <string>
#include <vector>

namespace real::editor {

// The stats overlay's lines (see CONTEXT.md), top to bottom: frames per second and the average
// frame time, then the average and longest CPU time, then GPU time, each in milliseconds. A time
// that has not been measured yet shows "--". Numbers are right-aligned to the width "--" takes, so
// the columns stay put while they change. With vsync off a last line says so, since the numbers
// are then no longer limited by the display.
[[nodiscard]] std::vector<std::string> statsOverlayLines(const std::optional<FrameSummary>& summary,
                                                         bool vsync);

// Shows statsOverlayLines() fixed in the window's top-right corner, without a title, letting every
// click through to the scene. Call it between the tool UI's beginFrame() and endFrame().
void showStatsOverlay(const std::optional<FrameSummary>& summary, bool vsync);

} // namespace real::editor

#endif // REAL_EDITOR_STATS_OVERLAY_HPP
