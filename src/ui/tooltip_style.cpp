#include "ui/tooltip_cmp.hpp"
#include "ui/tooltip_internal.hpp"
#include "core/hook.hpp"
#include "ui/rgl_utils.hpp"
#include "ui/text_format.hpp"
#include "ui/list_window.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace wse2inv {

namespace {

using namespace tooltip_detail;

using AdjustTooltipFrameFn = void(*)(RglWindowManager*, const RglVector2*, const RglVector2*);
AdjustTooltipFrameFn g_origAdjustTooltipFrame = nullptr;

constexpr float kTooltipFontShrink   = 0.78f;
constexpr float kTooltipMinFontScale = 0.014f;
constexpr float kNativeFramePad      = 0.010f;
constexpr float kExtraFramePadX      = 0.008f;
constexpr float kExtraFramePadTop    = 0.008f;
constexpr float kExtraFramePadBottom = 0.012f;
constexpr float kTotalFramePadX      = kNativeFramePad + kExtraFramePadX;
constexpr float kTotalFramePadTop    = kNativeFramePad + kExtraFramePadTop;
constexpr float kTotalFramePadBottom = kNativeFramePad + kExtraFramePadBottom;
constexpr float kBorderThicknessH    = 0.0022f;
constexpr float kScreenClampMinX     = 0.016f;
constexpr float kScreenClampMaxX     = 0.984f;
constexpr float kScreenClampMinY     = 0.025f;
constexpr float kScreenClampMaxY     = 0.725f;
constexpr float kCursorAnchorGapX    = 0.015f;

constexpr uint32_t kTooltipBackdropBg        = 0xFF1A120BU;
constexpr uint32_t kTooltipBgVertexOpaque    = 0xFF1A120BU; // 100% solid opaque dark walnut
constexpr uint32_t kTooltipVertexOpaqueWhite = 0xFFFFFFFFU;
constexpr uint32_t kTooltipBorderGold        = 0xFFC49A48U;
constexpr uint32_t kTooltipCornerGold        = 0xFFE2BA64U;
constexpr uint32_t kTooltipMatTintOpaque     = 0xFFFFFFFFU;

bool HasWarbandCjkSpacing(const std::string& s) {
    for (size_t i = 0; i + 6U < s.size(); ++i) {
        if (IsCjkIdeographAt(s, i) && s[i + 3U] == ' ' && IsCjkIdeographAt(s, i + 4U)) {
            return true;
        }
    }
    return false;
}

bool IsAsciiAlphaNum(char c) {
    return (c >= '0' && c <= '9') ||
           (c >= 'A' && c <= 'Z') ||
           (c >= 'a' && c <= 'z');
}

void WriteQuadVertices(uint8_t* verts, size_t startIdx, float x0, float y0, float x1, float y1, float z) {
    const float coords[4][2] = {
        {x0, y0},
        {x1, y0},
        {x1, y1},
        {x0, y1},
    };
    for (size_t i = 0; i < 4; ++i) {
        auto* f = reinterpret_cast<float*>(verts + (startIdx + i) * 24U);
        f[0] = coords[i][0];
        f[1] = coords[i][1];
        f[2] = z;
        f[3] = coords[i][0];
        f[4] = coords[i][1];
        f[5] = z;
    }
}

struct NativeTooltipStyleSnapshot {
    bool     captured            = false;
    bool     styled              = false;
    uint32_t bgColor             = 0;
    uint32_t borderColor         = 0;
    uint32_t frameMatColor       = 0;
    uint32_t cornerMatColors[4]  = {};
    bool     hasCorner[4]        = {};
    uint32_t baseVertexColors[4] = {};
    bool     hasBaseVertexColors = false;
};

NativeTooltipStyleSnapshot g_nativeTooltipSnap{};

void CaptureNativeTooltipStyleOnce(RglWindowManager* wm) {
    if (!wm || g_nativeTooltipSnap.captured) return;

    g_nativeTooltipSnap.bgColor     = wm->tooltipBgColor();
    g_nativeTooltipSnap.borderColor = wm->tooltipBorderColor();

    uint8_t* frameMesh = wm->tooltipFrameMeshRaw();
    g_nativeTooltipSnap.frameMatColor = *reinterpret_cast<uint32_t*>(frameMesh + 0xc0);

    uint8_t* fcBegin = *reinterpret_cast<uint8_t**>(frameMesh + 0xd8);
    uint8_t* fcEnd   = *reinterpret_cast<uint8_t**>(frameMesh + 0xe0);
    const size_t fcCount = (fcBegin && fcEnd > fcBegin) ? (static_cast<size_t>(fcEnd - fcBegin) / 0x44U) : 0U;
    if (fcBegin && fcCount >= 4U) {
        for (size_t i = 0; i < 4U; ++i) {
            g_nativeTooltipSnap.baseVertexColors[i] = *reinterpret_cast<uint32_t*>(fcBegin + i * 0x44U + 0x38);
        }
        g_nativeTooltipSnap.hasBaseVertexColors = true;
    }

    for (int i = 0; i < 4; ++i) {
        if (RglMesh* corner = wm->tooltipFrameCornerMesh(i)) {
            g_nativeTooltipSnap.cornerMatColors[i] =
                *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(corner) + 0xc0);
            g_nativeTooltipSnap.hasCorner[i] = true;
        }
    }
    g_nativeTooltipSnap.captured = true;
}

void CollapseTooltipBorderQuads(uint8_t* frameMesh, float anchorX, float anchorY) {
    if (!frameMesh) return;
    uint8_t* vBegin = *reinterpret_cast<uint8_t**>(frameMesh + 0x128);
    uint8_t* vEnd   = *reinterpret_cast<uint8_t**>(frameMesh + 0x130);
    const size_t vCount = (vBegin && vEnd > vBegin) ? (static_cast<size_t>(vEnd - vBegin) / 24U) : 0U;
    if (vCount == 20U && vBegin) {
        WriteQuadVertices(vBegin, 4U,  anchorX, anchorY, anchorX, anchorY, 0.0f);
        WriteQuadVertices(vBegin, 8U,  anchorX, anchorY, anchorX, anchorY, 0.0f);
        WriteQuadVertices(vBegin, 12U, anchorX, anchorY, anchorX, anchorY, 0.0f);
        WriteQuadVertices(vBegin, 16U, anchorX, anchorY, anchorX, anchorY, 0.0f);
        uint8_t* fcBegin = *reinterpret_cast<uint8_t**>(frameMesh + 0xd8);
        uint8_t* fcEnd   = *reinterpret_cast<uint8_t**>(frameMesh + 0xe0);
        const size_t fcCount = (fcBegin && fcEnd > fcBegin) ? (static_cast<size_t>(fcEnd - fcBegin) / 0x44U) : 0U;
        for (size_t i = 4U; i < fcCount; ++i) {
            *reinterpret_cast<uint32_t*>(fcBegin + i * 0x44U + 0x38) = 0x00000000U;
        }
        *(frameMesh + 0x21c) = 1;
        *(frameMesh + 0x355) = 0;
    }
}

void RestoreNativeTooltipFrameStyleInternal(RglWindowManager* wm) {
    if (!wm || !g_gameBase || !g_nativeTooltipSnap.captured) return;

    wm->tooltipBgColor()     = g_nativeTooltipSnap.bgColor;
    wm->tooltipBorderColor() = g_nativeTooltipSnap.borderColor;

    uint8_t* frameMesh = wm->tooltipFrameMeshRaw();
    *reinterpret_cast<uint32_t*>(frameMesh + 0xc0) = g_nativeTooltipSnap.frameMatColor;

    uint8_t* vBegin = *reinterpret_cast<uint8_t**>(frameMesh + 0x128);
    uint8_t* vEnd   = *reinterpret_cast<uint8_t**>(frameMesh + 0x130);
    const size_t vCount = (vBegin && vEnd > vBegin) ? (static_cast<size_t>(vEnd - vBegin) / 24U) : 0U;

    uint8_t* fcBegin = *reinterpret_cast<uint8_t**>(frameMesh + 0xd8);
    uint8_t* fcEnd   = *reinterpret_cast<uint8_t**>(frameMesh + 0xe0);
    const size_t fcCount = (fcBegin && fcEnd > fcBegin) ? (static_cast<size_t>(fcEnd - fcBegin) / 0x44U) : 0U;
    if (fcBegin && fcCount >= 4U && g_nativeTooltipSnap.hasBaseVertexColors) {
        for (size_t i = 0; i < 4U; ++i) {
            *reinterpret_cast<uint32_t*>(fcBegin + i * 0x44U + 0x38) = g_nativeTooltipSnap.baseVertexColors[i];
        }
    }

    float ax = 0.0f;
    float ay = 0.0f;
    if (vCount >= 4U && vBegin) {
        const auto* f0 = reinterpret_cast<const float*>(vBegin);
        ax = f0[0];
        ay = f0[1];
    }
    CollapseTooltipBorderQuads(frameMesh, ax, ay);
    *(frameMesh + 0x21c) = 1;
    *(frameMesh + 0x355) = 0;

    for (int i = 0; i < 4; ++i) {
        if (RglMesh* corner = wm->tooltipFrameCornerMesh(i)) {
            if (g_nativeTooltipSnap.hasCorner[i]) {
                auto* cRaw = reinterpret_cast<uint8_t*>(corner);
                *reinterpret_cast<uint32_t*>(cRaw + 0xc0) = g_nativeTooltipSnap.cornerMatColors[i];
                *(cRaw + 0x355) = 0;
            }
        }
    }

    g_nativeTooltipSnap.styled = false;
}

void ApplyOpaqueBackdropFallback(RglWindowManager* wm, uint8_t* frameMesh) {
    using SetVertColFn = void(*)(RglMesh*, uint32_t);
    GamePtr<SetVertColFn>(rva::rglMesh_setVertexColorAlpha)(
        reinterpret_cast<RglMesh*>(frameMesh), kTooltipVertexOpaqueWhite);
    wm->tooltipBgColor() = kTooltipBackdropBg;
    *reinterpret_cast<uint32_t*>(frameMesh + 0xc0) = kTooltipBackdropBg;
    *(frameMesh + 0x355) = 0;
}

void StyleTooltipFrameMeshAndCorners(RglWindowManager* wm, float x0, float y0, float x1, float y1) {
    if (!wm || !g_gameBase) return;
    CaptureNativeTooltipStyleOnce(wm);

    wm->tooltipBorderColor() = kTooltipBorderGold;

    uint8_t* frameMesh = wm->tooltipFrameMeshRaw();
    uint8_t* vBegin = *reinterpret_cast<uint8_t**>(frameMesh + 0x128);
    uint8_t* vEnd   = *reinterpret_cast<uint8_t**>(frameMesh + 0x130);
    size_t   vCount = (vBegin && vEnd > vBegin) ? (static_cast<size_t>(vEnd - vBegin) / 24U) : 0U;

    const float bH = kBorderThicknessH;
    const float bW = bH * GetAspectComp();
    constexpr float kBorderZ = 0.001f;

    // Expand native 4-vertex backdrop quad once with 4 border quads (total 20 vertices).
    if (vCount == 4U) {
        using MakeRectFn = void(*)(RglMesh*, const RglVector4*, const RglVector4*,
                                   const RglVector2*, const RglVector2*, uint32_t);
        auto makeRect = GamePtr<MakeRectFn>(rva::rglMesh_makeRectangleFace);
        const RglVector2 uv0{0.0f, 0.0f};
        const RglVector2 uv1{1.0f, 1.0f};
        auto* mesh = reinterpret_cast<RglMesh*>(frameMesh);

        const RglVector4 t0{x0, y1 - bH, kBorderZ, 0.0f}, t1{x1, y1, kBorderZ, 0.0f};
        const RglVector4 d0{x0, y0, kBorderZ, 0.0f},      d1{x1, y0 + bH, kBorderZ, 0.0f};
        const RglVector4 l0{x0, y0 + bH, kBorderZ, 0.0f}, l1{x0 + bW, y1 - bH, kBorderZ, 0.0f};
        const RglVector4 r0{x1 - bW, y0 + bH, kBorderZ, 0.0f}, r1{x1, y1 - bH, kBorderZ, 0.0f};

        makeRect(mesh, &t0, &t1, &uv0, &uv1, kTooltipBorderGold);
        makeRect(mesh, &d0, &d1, &uv0, &uv1, kTooltipBorderGold);
        makeRect(mesh, &l0, &l1, &uv0, &uv1, kTooltipBorderGold);
        makeRect(mesh, &r0, &r1, &uv0, &uv1, kTooltipBorderGold);

        vBegin = *reinterpret_cast<uint8_t**>(frameMesh + 0x128);
        vEnd   = *reinterpret_cast<uint8_t**>(frameMesh + 0x130);
        vCount = (vBegin && vEnd > vBegin) ? (static_cast<size_t>(vEnd - vBegin) / 24U) : 0U;
    }

    if (vCount == 20U && vBegin) {
        WriteQuadVertices(vBegin, 4U,  x0,      y1 - bH, x1,      y1,      kBorderZ);
        WriteQuadVertices(vBegin, 8U,  x0,      y0,      x1,      y0 + bH, kBorderZ);
        WriteQuadVertices(vBegin, 12U, x0,      y0 + bH, x0 + bW, y1 - bH, kBorderZ);
        WriteQuadVertices(vBegin, 16U, x1 - bW, y0 + bH, x1,      y1 - bH, kBorderZ);

        uint8_t* fcBegin = *reinterpret_cast<uint8_t**>(frameMesh + 0xd8);
        uint8_t* fcEnd   = *reinterpret_cast<uint8_t**>(frameMesh + 0xe0);
        const size_t fcCount = (fcBegin && fcEnd > fcBegin) ? (static_cast<size_t>(fcEnd - fcBegin) / 0x44U) : 0U;
        if (fcCount >= 20U) {
            for (size_t i = 0; i < 4U; ++i) {
                *reinterpret_cast<uint32_t*>(fcBegin + i * 0x44U + 0x38) = kTooltipBgVertexOpaque;
            }
            for (size_t i = 4U; i < 20U; ++i) {
                *reinterpret_cast<uint32_t*>(fcBegin + i * 0x44U + 0x38) = kTooltipBorderGold;
            }
        }
        wm->tooltipBgColor() = kTooltipMatTintOpaque;
        *reinterpret_cast<uint32_t*>(frameMesh + 0xc0) = kTooltipMatTintOpaque;
        *(frameMesh + 0x21c) = 1; // m_bufferUpdateRecs.m_update -> re-upload GPU VB
        *(frameMesh + 0x355) = 0; // m_renderOrderUpdated = false
    } else {
        ApplyOpaqueBackdropFallback(wm, frameMesh);
    }

    for (int i = 0; i < 4; ++i) {
        if (RglMesh* corner = wm->tooltipFrameCornerMesh(i)) {
            auto* cRaw = reinterpret_cast<uint8_t*>(corner);
            *reinterpret_cast<uint32_t*>(cRaw + 0xc0) = kTooltipCornerGold;
            *(cRaw + 0x355) = 0;
        }
    }
    g_nativeTooltipSnap.styled = true;
}

void HookAdjustTooltipFrame(RglWindowManager* wm, const RglVector2* minPos, const RglVector2* size) {
    if (!g_origAdjustTooltipFrame || !wm || !minPos || !size) return;

    if (!IsListInventoryWindowOpen()) {
        if (g_nativeTooltipSnap.styled) {
            RestoreNativeTooltipFrameStyleInternal(wm);
        }
        g_origAdjustTooltipFrame(wm, minPos, size);
        CollapseTooltipBorderQuads(wm->tooltipFrameMeshRaw(), minPos->x, minPos->y);
        return;
    }

    const RglVector2 paddedMin{minPos->x - kExtraFramePadX, minPos->y - kExtraFramePadBottom};
    const RglVector2 paddedSize{size->x + 2.0f * kExtraFramePadX,
                                size->y + kExtraFramePadTop + kExtraFramePadBottom};

    g_origAdjustTooltipFrame(wm, &paddedMin, &paddedSize);
    StyleTooltipFrameMeshAndCorners(wm,
                                    paddedMin.x,
                                    paddedMin.y,
                                    paddedMin.x + paddedSize.x,
                                    paddedMin.y + paddedSize.y);
}

uint32_t HarmonizeTooltipColor(uint32_t argb) {
    const uint32_t a = (argb & 0xFF000000U) ? (argb & 0xFF000000U) : 0xFF000000U;
    const uint32_t rgb = argb & 0x00FFFFFFU;

    if (rgb == 0x0066FF44U || rgb == 0x0000FF00U) return a | (kColorGreen & 0x00FFFFFFU);
    if (rgb == 0x00BBFF22U)                       return a | (kColorSoftOliveGreen & 0x00FFFFFFU);

    const int32_t r = static_cast<int32_t>((rgb >> 16) & 0xFFU);
    const int32_t g = static_cast<int32_t>((rgb >> 8) & 0xFFU);
    const int32_t b = static_cast<int32_t>(rgb & 0xFFU);
    const int32_t luma = (299 * r + 587 * g + 114 * b) / 1000;

    if (luma < 125) {
        if (b >= r + 40 && b >= g + 40) {
            return a | (kColorSoftBlue & 0x00FFFFFFU);
        }
        const int32_t nr = std::min(245, r + ((240 - r) * 58) / 100);
        const int32_t ng = std::min(245, g + ((232 - g) * 58) / 100);
        const int32_t nb = std::min(245, b + ((218 - b) * 58) / 100);
        return a | (static_cast<uint32_t>(nr) << 16) | (static_cast<uint32_t>(ng) << 8) | static_cast<uint32_t>(nb);
    }
    return a | rgb;
}

void ScaleMeshXAroundPivot(RglMesh* mesh, float pivotX, float scaleX) {
    if (!mesh || !g_gameBase || scaleX >= 0.999f) return;
    using MakeUniqueFn = void(*)(RglMesh*);
    GamePtr<MakeUniqueFn>(rva::rglMesh_makeUnique)(mesh);

    auto* raw = reinterpret_cast<uint8_t*>(mesh);
    uint8_t* pBegin = *reinterpret_cast<uint8_t**>(raw + 0x128);
    uint8_t* pEnd   = *reinterpret_cast<uint8_t**>(raw + 0x130);
    if (pBegin && pEnd > pBegin) {
        const size_t count = static_cast<size_t>(pEnd - pBegin) / 24U;
        for (size_t i = 0; i < count; ++i) {
            auto* f = reinterpret_cast<float*>(pBegin + i * 24U);
            f[0] = pivotX + (f[0] - pivotX) * scaleX;
            f[3] = pivotX + (f[3] - pivotX) * scaleX;
        }
    }

    const int32_t numFrames = *reinterpret_cast<int32_t*>(raw + 0x1b0);
    uint8_t* frames = *reinterpret_cast<uint8_t**>(raw + 0x1a0);
    if (numFrames > 0 && frames) {
        for (int32_t fr = 0; fr < numFrames; ++fr) {
            uint8_t* fEntry = frames + static_cast<size_t>(fr) * 0x30U;
            uint8_t* vBegin = *reinterpret_cast<uint8_t**>(fEntry + 0x00);
            uint8_t* vEnd   = *reinterpret_cast<uint8_t**>(fEntry + 0x08);
            if (!vBegin || vEnd <= vBegin) continue;
            const size_t vCount = static_cast<size_t>(vEnd - vBegin) / 12U;
            for (size_t v = 0; v < vCount; ++v) {
                auto* vf = reinterpret_cast<float*>(vBegin + v * 12U);
                vf[0] = pivotX + (vf[0] - pivotX) * scaleX;
            }
        }
    }

    *(raw + 0x21c) = 1; // m_bufferUpdateRecs.m_update -> re-upload GPU VB
    *(raw + 0x355) = 0; // m_renderOrderUpdated = false
    using BBoxFn = void(*)(RglMesh*);
    GamePtr<BBoxFn>(rva::rglMesh_updateBoundingBox)(mesh);
}

} // namespace

namespace tooltip_detail {

bool InstallTooltipStyleHook() {
    return InstallHookT(
        "rglWindowManager::adjustTooltipFrame",
        rva::rglWindowManager_adjustTooltipFrame,
        prolog::rglWindowManager_adjustTooltipFrame,
        sizeof(prolog::rglWindowManager_adjustTooltipFrame),
        &HookAdjustTooltipFrame,
        &g_origAdjustTooltipFrame);
}

void ApplyOpaqueTooltipBackdrop() {
    if (!g_gameBase || !IsListInventoryWindowOpen()) return;
    auto* wm = GamePtr<RglWindowManager*>(rva::g_windowManager);
    if (!wm) return;

    uint8_t* frameMesh = wm->tooltipFrameMeshRaw();
    uint8_t* vBegin = *reinterpret_cast<uint8_t**>(frameMesh + 0x128);
    uint8_t* vEnd   = *reinterpret_cast<uint8_t**>(frameMesh + 0x130);
    const size_t vCount = (vBegin && vEnd > vBegin) ? (static_cast<size_t>(vEnd - vBegin) / 24U) : 0U;

    if (vCount >= 4U && vBegin) {
        const auto* f0 = reinterpret_cast<const float*>(vBegin);
        const auto* f2 = reinterpret_cast<const float*>(vBegin + 2U * 24U);
        StyleTooltipFrameMeshAndCorners(wm, f0[0], f0[1], f2[0], f2[1]);
        return;
    }

    CaptureNativeTooltipStyleOnce(wm);
    wm->tooltipBorderColor() = kTooltipBorderGold;
    ApplyOpaqueBackdropFallback(wm, frameMesh);
    g_nativeTooltipSnap.styled = true;
}

void AppendNativeTooltipLine(const char* text, float scale, uint32_t argbColor, bool centered) {
    if (!g_gameBase || !text || text[0] == '\0') return;
    auto* wm = GamePtr<RglWindowManager*>(rva::g_windowManager);
    if (!wm || wm->tooltipCurLine() >= kTooltipMaxLines) return;

    ScopedRglString rText(text);
    using AddLineFn = void(*)(RglWindowManager*, const RglString*, float, uint32_t, bool);
    GamePtr<AddLineFn>(rva::rglWindowManager_addTooltipLine)(wm, &rText.get(), scale, argbColor, centered);
}

std::vector<std::string> SplitTooltipSectionLines(const std::string& raw) {
    std::vector<std::string> lines;
    size_t start = 0U;
    while (start <= raw.size()) {
        size_t end = raw.find_first_of("\n^", start);
        if (end == std::string::npos) end = raw.size();
        std::string line = raw.substr(start, end - start);
        while (!line.empty() && line.back() == '\r') line.pop_back();
        line = NormalizeTooltipText(std::move(line));
        if (!line.empty()) {
            lines.push_back(std::move(line));
        }
        if (end == raw.size()) break;
        start = end + 1U;
    }
    return lines;
}

void FinalizeStyledTooltipLayout(const RglVector2& cursorPos, int32_t anchorSide, float anchorEdgeX) {
    if (!g_gameBase) return;
    auto* wm = GamePtr<RglWindowManager*>(rva::g_windowManager);
    if (!wm) return;

    const int32_t lineCount = std::min(wm->tooltipCurLine(), kTooltipMaxLines);
    if (lineCount <= 0) return;

    float*    sizes  = wm->tooltipFontSizes();
    uint32_t* colors = wm->tooltipColors();
    for (int32_t i = 0; i < lineCount; ++i) {
        sizes[i]  = std::max(kTooltipMinFontScale, sizes[i] * kTooltipFontShrink);
        colors[i] = HarmonizeTooltipColor(colors[i]);
    }

    // redrawTooltip does not reset maxLineW (+0x29ec) or curLeftX (+0x29f0).
    auto* wmRaw = reinterpret_cast<uint8_t*>(wm);
    *reinterpret_cast<float*>(wmRaw + 0x29ec) = 0.0f;
    *reinterpret_cast<float*>(wmRaw + 0x29f0) = -0.03f;

    using RedrawFn = void(*)(RglWindowManager*);
    GamePtr<RedrawFn>(rva::rglWindowManager_redrawTooltip)(wm);

    RglMesh* tipMesh = wm->tooltipMesh();
    if (!tipMesh) {
        ApplyOpaqueTooltipBackdrop();
        return;
    }

    RglVector4 bMin{};
    RglVector4 bMax{};
    using StoreBoundsFn = void(*)(RglMesh*, RglVector4*, RglVector4*);
    auto storeBounds = GamePtr<StoreBoundsFn>(rva::rglMesh_storeBounds);
    storeBounds(tipMesh, &bMin, &bMax);
    if (bMin.x > bMax.x || bMin.y > bMax.y) {
        ApplyOpaqueTooltipBackdrop();
        return;
    }

    const float aspect = std::clamp(GetAspectComp(), 0.50f, 1.0f);
    if (aspect < 0.999f) {
        ScaleMeshXAroundPivot(tipMesh, bMin.x, aspect);
        storeBounds(tipMesh, &bMin, &bMax);
    }

    if (g_origAdjustTooltipFrame) {
        const RglVector2 baseMin{bMin.x - kNativeFramePad, bMin.y - kNativeFramePad};
        const RglVector2 baseSize{(bMax.x - bMin.x) + 2.0f * kNativeFramePad,
                                  (bMax.y - bMin.y) + 2.0f * kNativeFramePad};
        HookAdjustTooltipFrame(wm, &baseMin, &baseSize);
    } else {
        ApplyOpaqueTooltipBackdrop();
    }

    const float frameMinX = bMin.x - kTotalFramePadX;
    const float frameMaxX = bMax.x + kTotalFramePadX;
    const float frameMinY = bMin.y - kTotalFramePadBottom;
    const float frameMaxY = bMax.y + kTotalFramePadTop;
    const float frameW    = frameMaxX - frameMinX;
    const float frameH    = frameMaxY - frameMinY;

    RglVector2 targetPos = cursorPos;
    if (anchorSide < 0) {
        targetPos.x = anchorEdgeX - frameMaxX;
        targetPos.y = cursorPos.y - (frameMinY + frameMaxY) * 0.5f;
    } else if (anchorSide > 0) {
        targetPos.x = anchorEdgeX - frameMinX;
        targetPos.y = cursorPos.y - (frameMinY + frameMaxY) * 0.5f;
    } else {
        // Natural cursor-following placement:
        // default to bottom-right of cursor (RGL Y grows upward), flipping smoothly left/up on edge collision.
        constexpr float kCursorGapY = 0.014f;
        targetPos.x = (cursorPos.x + kCursorAnchorGapX) - frameMinX;
        if (targetPos.x + frameMaxX > kScreenClampMaxX) {
            targetPos.x = (cursorPos.x - kCursorAnchorGapX) - frameMaxX;
        }
        targetPos.y = (cursorPos.y - kCursorGapY) - frameMaxY;
        if (targetPos.y + frameMinY < kScreenClampMinY) {
            targetPos.y = (cursorPos.y + kCursorGapY) - frameMinY;
        }
    }

    if (frameW <= (kScreenClampMaxX - kScreenClampMinX)) {
        if (targetPos.x + frameMinX < kScreenClampMinX) {
            targetPos.x = kScreenClampMinX - frameMinX;
        }
        if (targetPos.x + frameMaxX > kScreenClampMaxX) {
            targetPos.x = kScreenClampMaxX - frameMaxX;
        }
    } else {
        targetPos.x = 0.5f - (frameMinX + frameMaxX) * 0.5f;
    }

    if (frameH <= (kScreenClampMaxY - kScreenClampMinY)) {
        if (targetPos.y + frameMinY < kScreenClampMinY) {
            targetPos.y = kScreenClampMinY - frameMinY;
        }
        if (targetPos.y + frameMaxY > kScreenClampMaxY) {
            targetPos.y = kScreenClampMaxY - frameMaxY;
        }
    } else {
        targetPos.y = kScreenClampMaxY - frameMaxY;
    }

    // alignMode = 0 avoids native widescreen center-outward X stretch (alignMode == 2).
    using SetPosFn = void(*)(RglWindowManager*, const RglVector2*, int32_t);
    GamePtr<SetPosFn>(rva::rglWindowManager_setTooltipPosition)(wm, &targetPos, 0);

    // Preserve exact anchor coordinates whenever native auto-shrink (tooltipScale < 1) did not trigger.
    if (wm->tooltipScale() >= 0.999f) {
        wm->tooltipPosition() = targetPos;
    }
}

} // namespace tooltip_detail

void ClearNativeTooltip() {
    if (!g_gameBase) return;
    auto* wm = GamePtr<RglWindowManager*>(rva::g_windowManager);
    if (!wm) return;
    using SetMeshFn = void(*)(RglWindowManager*, RglMesh*, bool);
    GamePtr<SetMeshFn>(rva::rglWindowManager_setTooltipMesh)(wm, nullptr, true);
}

void RestoreNativeTooltipStyle() {
    if (!g_gameBase || !g_nativeTooltipSnap.styled) return;
    auto* wm = GamePtr<RglWindowManager*>(rva::g_windowManager);
    if (!wm) return;
    RestoreNativeTooltipFrameStyleInternal(wm);
}

std::string NormalizeTooltipText(std::string s) {
    s = TrimTrailingSpaces(std::move(s));
    if (!ContainsCjkIdeograph(s)) return s;

    // Warband's CJK font consumes one trailing ASCII space after a CJK ideograph,
    // but renders spaces after ASCII characters verbatim.
    const size_t minCjkToAscii = HasWarbandCjkSpacing(s) ? 2U : 1U;
    enum class TokKind { None, Cjk, AsciiWord, Other };

    std::string out;
    out.reserve(s.size() + 8U);
    TokKind prevKind = TokKind::None;
    size_t pendingSpaces = 0U;

    size_t i = 0U;
    while (i < s.size()) {
        if (s[i] == ' ') {
            ++pendingSpaces;
            ++i;
            continue;
        }

        TokKind curKind = TokKind::Other;
        size_t step = 1U;
        const unsigned char b0 = static_cast<unsigned char>(s[i]);
        if (IsCjkIdeographAt(s, i)) {
            curKind = TokKind::Cjk;
            step = 3U;
        } else if (b0 < 0x80U) {
            curKind = IsAsciiAlphaNum(s[i]) ? TokKind::AsciiWord : TokKind::Other;
            step = 1U;
        } else if ((b0 & 0xE0U) == 0xC0U && i + 1U < s.size()) {
            step = 2U;
        } else if ((b0 & 0xF0U) == 0xE0U && i + 2U < s.size()) {
            step = 3U;
        } else if ((b0 & 0xF8U) == 0xF0U && i + 3U < s.size()) {
            step = 4U;
        }

        size_t emitSpaces = pendingSpaces;
        if (prevKind == TokKind::Cjk && curKind == TokKind::AsciiWord) {
            emitSpaces = std::max(pendingSpaces, minCjkToAscii);
        } else if (prevKind == TokKind::AsciiWord && curKind == TokKind::Cjk) {
            emitSpaces = std::max(pendingSpaces, size_t{1});
        }
        out.append(emitSpaces, ' ');
        pendingSpaces = 0U;

        out.append(s, i, step);
        prevKind = curKind;
        i += step;
    }
    return out;
}

void ShowSingleLineStyledTooltip(const char* text, const RglVector2& cursorPos, uint32_t argbColor) {
    if (!g_gameBase || !IsListInventoryWindowOpen() || !text || text[0] == '\0') return;
    auto* wm = GamePtr<RglWindowManager*>(rva::g_windowManager);
    if (!wm) return;

    ClearNativeTooltip();
    wm->tooltipCurLine() = 0;

    const std::string norm = NormalizeTooltipText(text);
    if (norm.empty()) return;
    const uint32_t col = (argbColor != 0U) ? argbColor : kColorNormal;
    AppendNativeTooltipLine(norm.c_str(), kLineScaleBody, col, true);
    FinalizeStyledTooltipLayout(cursorPos, 0, 0.0f);
}

void ShowMultiLineStyledTooltip(const std::vector<std::string>& sections,
                                const RglVector2& cursorPos) {
    if (!g_gameBase || !IsListInventoryWindowOpen()) return;
    auto* wm = GamePtr<RglWindowManager*>(rva::g_windowManager);
    if (!wm) return;

    std::vector<std::vector<std::string>> nonEmpty;
    nonEmpty.reserve(sections.size());
    for (const std::string& sec : sections) {
        auto lines = SplitTooltipSectionLines(sec);
        if (!lines.empty()) {
            nonEmpty.push_back(std::move(lines));
        }
    }
    if (nonEmpty.empty()) return;

    ClearNativeTooltip();
    wm->tooltipCurLine() = 0;

    for (size_t s = 0; s < nonEmpty.size(); ++s) {
        if (s > 0U) {
            AppendNativeTooltipLine(" ", kLineScaleSpacer, kColorMuted, true);
        }
        const auto& lines = nonEmpty[s];
        const bool highlightHeader = (lines.size() > 1U);
        for (size_t i = 0; i < lines.size(); ++i) {
            const uint32_t col = (highlightHeader && i == 0U) ? kColorGold : kColorNormal;
            AppendNativeTooltipLine(lines[i].c_str(), kLineScaleBody, col, true);
        }
    }
    FinalizeStyledTooltipLayout(cursorPos, 0, 0.0f);
}

} // namespace wse2inv
