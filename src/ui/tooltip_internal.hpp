#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/common.hpp"

namespace wse2inv::tooltip_detail {

inline constexpr int32_t kTooltipMaxLines = 80;
inline constexpr float   kLineScaleBody   = 0.022f;
inline constexpr float   kLineScaleHint   = 0.020f;
inline constexpr float   kLineScaleSpacer = 0.010f;

inline constexpr uint32_t kColorGold           = 0xFFE9C45DU;
inline constexpr uint32_t kColorGreen          = 0xFF7CE884U;
inline constexpr uint32_t kColorRed            = 0xFFFF8278U;
inline constexpr uint32_t kColorMuted          = 0xFFD4C8B4U;
inline constexpr uint32_t kColorNormal         = 0xFFF0E0D0U;
inline constexpr uint32_t kColorSoftBlue       = 0xFF8CC8FFU;
inline constexpr uint32_t kColorSoftOliveGreen = 0xFFB8E06AU;

bool                     InstallTooltipStyleHook();
void                     ApplyOpaqueTooltipBackdrop();
void                     AppendNativeTooltipLine(const char* text, float scale, uint32_t argbColor, bool centered = true);
std::vector<std::string> SplitTooltipSectionLines(const std::string& raw);
void                     FinalizeStyledTooltipLayout(const RglVector2& cursorPos, int32_t anchorSide, float anchorEdgeX);

} // namespace wse2inv::tooltip_detail
