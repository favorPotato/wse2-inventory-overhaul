#include "ui/tooltip_cmp.hpp"
#include "core/config.hpp"
#include "core/hook.hpp"
#include "core/storage_adapter.hpp"
#include "ui/rgl_utils.hpp"
#include "ui/text_format.hpp"
#include "ui/list_window.hpp"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace wse2inv {

namespace {

using ShowItemTooltipFn    = void(*)(MbInventoryWindow*, const MbItem*, const RglVector2*, int32_t, int32_t, int32_t);
using AdjustTooltipFrameFn = void(*)(RglWindowManager*, const RglVector2*, const RglVector2*);

ShowItemTooltipFn    g_origShowItemTooltip    = nullptr;
AdjustTooltipFrameFn g_origAdjustTooltipFrame = nullptr;

HoverTooltipContext g_hoverCtx{};
int32_t             g_activeTroopOverride = -1;
int32_t             g_anchorSideOverride  = 0;
float               g_anchorEdgeXOverride = 0.0f;

constexpr int32_t  kTooltipMaxLines          = 80;
constexpr float    kLineScaleBody            = 0.022f;
constexpr float    kLineScaleHint            = 0.020f;
constexpr float    kLineScaleSpacer          = 0.010f;
constexpr float    kTooltipFontShrink        = 0.78f;
constexpr float    kTooltipMinFontScale      = 0.014f;
constexpr float    kNativeFramePad           = 0.010f;
constexpr float    kExtraFramePadX           = 0.008f;
constexpr float    kExtraFramePadTop         = 0.008f;
constexpr float    kExtraFramePadBottom      = 0.012f;
constexpr float    kTotalFramePadX           = kNativeFramePad + kExtraFramePadX;
constexpr float    kTotalFramePadTop         = kNativeFramePad + kExtraFramePadTop;
constexpr float    kTotalFramePadBottom      = kNativeFramePad + kExtraFramePadBottom;
constexpr float    kBorderThicknessH         = 0.0022f;
constexpr float    kScreenClampMinX          = 0.016f;
constexpr float    kScreenClampMaxX          = 0.984f;
constexpr float    kScreenClampMinY          = 0.025f;
constexpr float    kScreenClampMaxY          = 0.725f;
constexpr float    kCursorAnchorGapX         = 0.015f;

constexpr uint32_t kColorGold                = 0xFFE9C45DU;
constexpr uint32_t kColorGreen               = 0xFF7CE884U;
constexpr uint32_t kColorRed                 = 0xFFFF8278U;
constexpr uint32_t kColorMuted               = 0xFFD4C8B4U;
constexpr uint32_t kColorNormal              = 0xFFF0E0D0U;
constexpr uint32_t kColorSoftBlue            = 0xFF8CC8FFU;
constexpr uint32_t kColorSoftOliveGreen      = 0xFFB8E06AU;

constexpr uint32_t kTooltipBackdropBg        = 0xFF1A120BU;
constexpr uint32_t kTooltipBgVertexOpaque    = 0xFF1A120BU; // 100% solid opaque dark walnut
constexpr uint32_t kTooltipVertexOpaqueWhite = 0xFFFFFFFFU;
constexpr uint32_t kTooltipBorderGold        = 0xFFC49A48U;
constexpr uint32_t kTooltipCornerGold        = 0xFFE2BA64U;
constexpr uint32_t kTooltipMatTintOpaque     = 0xFFFFFFFFU;

struct ScopedPlayerTroopSwap {
    MbGame* game      = nullptr;
    int32_t savedNo   = -1;
    bool    swapped   = false;

    explicit ScopedPlayerTroopSwap(int32_t targetTroopNo) {
        game = GetGame();
        if (!game || targetTroopNo < 0 || targetTroopNo >= game->numTroops()) return;
        const int32_t cur = game->playerTroopNo();
        if (targetTroopNo != cur) {
            savedNo = cur;
            game->playerTroopNo() = targetTroopNo;
            swapped = true;
        }
    }

    ~ScopedPlayerTroopSwap() {
        if (swapped && game) {
            game->playerTroopNo() = savedNo;
        }
    }

    ScopedPlayerTroopSwap(const ScopedPlayerTroopSwap&) = delete;
    ScopedPlayerTroopSwap& operator=(const ScopedPlayerTroopSwap&) = delete;
};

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

bool IsSameItemAndModifier(const ItemCompareSpec& a, const ItemCompareSpec& b) {
    if (a.itemId != b.itemId) return false;
    const uint8_t modA = static_cast<uint8_t>((a.itemFlags >> 24) & 0xFFU);
    const uint8_t modB = static_cast<uint8_t>((b.itemFlags >> 24) & 0xFFU);
    return modA == modB;
}

int32_t CallItemGetHeadArmor(const MbItem* item) {
    using Fn = int32_t(*)(const MbItem*);
    return GamePtr<Fn>(rva::mbItem_getHeadArmor)(item);
}

int32_t CallItemGetBodyArmor(const MbItem* item) {
    using Fn = int32_t(*)(const MbItem*);
    return GamePtr<Fn>(rva::mbItem_getBodyArmor)(item);
}

int32_t CallItemGetLegArmor(const MbItem* item) {
    using Fn = int32_t(*)(const MbItem*);
    return GamePtr<Fn>(rva::mbItem_getLegArmor)(item);
}

int32_t CallItemGetDamage(const MbItem* item, bool isThrust) {
    using Fn = int32_t(*)(const MbItem*, bool);
    return GamePtr<Fn>(rva::mbItem_getDamage)(item, isThrust);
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
        // Natural cursor-following placement (Spec 4.4 / 5.1):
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

const char* DeltaStatLabelKey(CompareDeltaRow::StatKind kind, const char*& outFallback) {
    switch (kind) {
        case CompareDeltaRow::StatKind::HeadArmor:        outFallback = "Head Armor";    return "ui_head_armor";
        case CompareDeltaRow::StatKind::BodyArmor:        outFallback = "Body Armor";    return "ui_body_armor";
        case CompareDeltaRow::StatKind::LegArmor:         outFallback = "Leg Armor";     return "ui_leg_armor";
        case CompareDeltaRow::StatKind::SwingDamage:      outFallback = "Swing";         return "ui_swing";
        case CompareDeltaRow::StatKind::ThrustDamage:     outFallback = "Thrust";        return "ui_thrust";
        case CompareDeltaRow::StatKind::RangedDamage:     outFallback = "Damage";        return "ui_damage";
        case CompareDeltaRow::StatKind::ThrowDamage:      outFallback = "Ranged";        return "ui_ranged_damage";
        case CompareDeltaRow::StatKind::SpeedRating:      outFallback = "Speed";         return "ui_speed_rating";
        case CompareDeltaRow::StatKind::WeaponLength:     outFallback = "Reach";         return "ui_weapon_reach";
        case CompareDeltaRow::StatKind::MissileSpeed:     outFallback = "Shot Speed";    return "ui_inv_stat_shot_speed";
        case CompareDeltaRow::StatKind::HitPoints:        outFallback = "Hit Points";    return "ui_hit_points";
        case CompareDeltaRow::StatKind::MaxAmmo:          outFallback = "Ammo";          return "ui_inv_stat_ammo";
        case CompareDeltaRow::StatKind::HorseArmor:       outFallback = "Armor";         return "ui_armor";
        case CompareDeltaRow::StatKind::HorseSpeed:       outFallback = "Speed";         return "ui_speed";
        case CompareDeltaRow::StatKind::HorseManeuver:    outFallback = "Maneuver";      return "ui_maneuver";
        case CompareDeltaRow::StatKind::HorseCharge:      outFallback = "Charge";        return "ui_charge";
        case CompareDeltaRow::StatKind::ShieldResistance: outFallback = "Resistance";    return "ui_resistance";
        case CompareDeltaRow::StatKind::ShieldSize:       outFallback = "Size";          return "ui_size";
        case CompareDeltaRow::StatKind::Weight:           outFallback = "Weight";        return "ui_weight";
    }
    outFallback = "";
    return "";
}

std::string StripFormatSpecifiers(std::string s) {
    const size_t colonAscii = s.find(':');
    const size_t colonFull  = s.find("\xEF\xBC\x9A");
    size_t cut = std::string::npos;
    if (colonAscii != std::string::npos) cut = colonAscii;
    if (colonFull != std::string::npos && (cut == std::string::npos || colonFull < cut)) cut = colonFull;
    if (cut != std::string::npos) {
        s.resize(cut);
    }
    return TrimTrailingSpaces(std::move(s));
}

std::string LocalizedStatLabel(CompareDeltaRow::StatKind kind) {
    const char* fb = "";
    const char* key = DeltaStatLabelKey(kind, fb);
    std::string label = StripFormatSpecifiers(LocText(key, fb));
    if (label.empty() || label.find('%') != std::string::npos) {
        label = fb;
    }
    return label;
}

void AppendCompareBlock(const ItemCompareSpec& hoverSpec,
                        const ItemCompareSpec& eqSpec,
                        bool hasAltWeaponSlot) {
    auto* wm = GamePtr<RglWindowManager*>(rva::g_windowManager);
    if (!wm || wm->tooltipCurLine() >= kTooltipMaxLines - 2) return;

    const bool isIdentical = IsSameItemAndModifier(hoverSpec, eqSpec);

    if (isIdentical) {
        if (hasAltWeaponSlot && wm->tooltipCurLine() < kTooltipMaxLines) {
            AppendNativeTooltipLine(" ", kLineScaleSpacer, kColorMuted, true);
            const std::string clickWep = NormalizeTooltipText(
                LocText("ui_inv_click_weapon_compare", "Click an equipped weapon to compare"));
            AppendNativeTooltipLine(clickWep.c_str(), kLineScaleHint, kColorMuted, true);
        }
        return;
    }

    AppendNativeTooltipLine(" ", kLineScaleSpacer, kColorMuted, true);

    const std::string cmpHeader = NormalizeTooltipText(
        FormatLoc1Str("ui_inv_comparing", "Comparing: %s", TrimTrailingSpaces(eqSpec.displayName).c_str()));
    AppendNativeTooltipLine(cmpHeader.c_str(), kLineScaleBody, kColorGold, true);

    const bool isCjkUi = ContainsCjkIdeograph(LocText("ui_inv_cat_all", "All"));
    const int32_t reserveLines = hasAltWeaponSlot ? 2 : 1;
    const auto deltas = ComputeCompareDeltas(hoverSpec, eqSpec);
    for (const auto& d : deltas) {
        if (wm->tooltipCurLine() >= kTooltipMaxLines - reserveLines) break;
        const std::string label = LocalizedStatLabel(d.kind);
        const uint32_t color = d.isImprovement() ? kColorGreen
                             : (d.isRegression() ? kColorRed : kColorNormal);
        const char* sep = ContainsCjkIdeograph(label) ? "  " : " ";
        char lineBuf[192]{};
        if (d.isFloat) {
            std::snprintf(lineBuf, sizeof(lineBuf), isCjkUi ? "%s%s(%+.1f )" : "%s%s(%+.1f)",
                          label.c_str(), sep, static_cast<double>(d.floatDelta));
        } else {
            std::snprintf(lineBuf, sizeof(lineBuf), isCjkUi ? "%s%s(%+d )" : "%s%s(%+d)",
                          label.c_str(), sep, d.intDelta);
        }
        AppendNativeTooltipLine(lineBuf, kLineScaleBody, color, true);
    }

    if (hasAltWeaponSlot && wm->tooltipCurLine() < kTooltipMaxLines) {
        const std::string clickWep = NormalizeTooltipText(
            LocText("ui_inv_click_weapon_compare", "Click an equipped weapon to compare"));
        AppendNativeTooltipLine(clickWep.c_str(), kLineScaleHint, kColorMuted, true);
    }
}

void SanitizeShowTooltipArgs(int32_t& gridType, int32_t& slotNo) {
    if (gridType < -1 || gridType > 3) {
        gridType = -1;
        slotNo = 0;
        return;
    }
    if (gridType == 0 || gridType == 1) {
        if (slotNo < 0 || slotNo >= kVanillaMaxInvSlots) slotNo = 0;
    } else if (gridType == 2 || gridType == 3) {
        if (slotNo < 0 || slotNo >= kNumEquipSlots) slotNo = 0;
    }
}

void RewriteUnitConsumableTooltipLines(const MbItem& item, const HoverTooltipContext& ctx) {
    if (!g_gameBase || !g_config.stack_consumables_by_unit || !ctx.active ||
        ctx.isFromEquipmentSlot || !ctx.isUnitConsumable || ctx.hoveredMaxAmmo <= 0) {
        return;
    }
    auto* wm = GamePtr<RglWindowManager*>(rva::g_windowManager);
    if (!wm) return;

    const int32_t lineCount = std::min(wm->tooltipCurLine(), kTooltipMaxLines);
    if (lineCount <= 0) return;

    const int32_t rem = std::max(0, ctx.hoveredMaxAmmo - static_cast<int32_t>(item.getConsumedAmmo()));
    const std::string ammoLine = "(" + std::to_string(rem) + " / " + std::to_string(ctx.hoveredMaxAmmo) + ")";
    const std::string buyTmpl  = LocText("ui_buying_price", "Buying price: %d");
    const std::string sellTmpl = LocText("ui_sell_price", "Sell price: %d");
    const std::string wtTmpl   = LocText("ui_weight", "Weight: %2.1f");
    const std::string unitPriceStr =
        (ctx.hoveredUnitPrice >= 0) ? std::to_string(ctx.hoveredUnitPrice) : std::string{};
    const std::string unitWeightStr =
        (ctx.hoveredUnitWeight > 0.0f) ? FormatUnitConsumableWeight(ctx.hoveredUnitWeight) : std::string{};

    struct CapturedLine {
        std::string text;
        float       scale    = kLineScaleBody;
        uint32_t    color    = kColorNormal;
        bool        centered = true;
    };
    std::vector<CapturedLine> kept;
    kept.reserve(static_cast<size_t>(lineCount));

    RglString* lines    = wm->tooltipLines();
    float*     sizes    = wm->tooltipFontSizes();
    uint32_t*  colors   = wm->tooltipColors();
    bool*      centered = wm->tooltipCentered();

    bool changed       = false;
    bool strippedAmmo  = false;
    bool rewrotePrice  = false;
    bool rewroteWeight = false;

    for (int32_t i = 0; i < lineCount; ++i) {
        std::string text(lines[i].c_str());
        if (!strippedAmmo && TrimTrailingSpaces(text) == ammoLine) {
            strippedAmmo = true;
            changed      = true;
            continue;
        }
        std::string rewritten;
        if (!rewrotePrice && !unitPriceStr.empty() &&
            (RewriteLocSingleNumberLine(text, buyTmpl, unitPriceStr, rewritten) ||
             RewriteLocSingleNumberLine(text, sellTmpl, unitPriceStr, rewritten))) {
            text         = std::move(rewritten);
            rewrotePrice = true;
            changed      = true;
        } else if (!rewroteWeight && !unitWeightStr.empty() &&
                   RewriteLocSingleNumberLine(text, wtTmpl, unitWeightStr, rewritten)) {
            text          = std::move(rewritten);
            rewroteWeight = true;
            changed       = true;
        }
        kept.push_back(CapturedLine{std::move(text), sizes[i], colors[i], centered[i]});
    }

    if (!changed) return;

    wm->tooltipCurLine() = 0;
    for (const auto& c : kept) {
        AppendNativeTooltipLine(c.text.c_str(), c.scale, c.color, c.centered);
    }
}

void HookShowItemTooltip(MbInventoryWindow* win,
                         const MbItem* item,
                         const RglVector2* pos,
                         int32_t gridType,
                         int32_t slotNo,
                         int32_t pricePercent) {
    if (!g_origShowItemTooltip || !win || !item || !item->isValid() || !pos) return;
    if (!IsListInventoryWindowOpen()) {
        g_origShowItemTooltip(win, item, pos, gridType, slotNo, pricePercent);
        return;
    }

    SanitizeShowTooltipArgs(gridType, slotNo);

    const int32_t effectiveTroopNo =
        (g_activeTroopOverride >= 0) ? g_activeTroopOverride
                                     : (g_hoverCtx.active ? g_hoverCtx.centerTroopNo : -1);

    ItemCompareSpec equipped[9]{};
    ItemCompareSpec hoverSpec = BuildLiveItemCompareSpec(*item);
    int32_t cmpSlot = -1;

    if (g_hoverCtx.active && !g_hoverCtx.isFromEquipmentSlot) {
        IInventoryStorageAdapter* adapter = GetActiveStorageAdapter();
        if (adapter) {
            for (int s = 0; s < 9; ++s) {
                const MbItem eq = adapter->getEquipment(g_hoverCtx.centerTroopNo, s);
                if (eq.isValid()) {
                    equipped[s] = BuildLiveItemCompareSpec(eq);
                }
            }
            cmpSlot = FindCompareTargetSlot(hoverSpec, equipped, g_hoverCtx.selectedWeaponSlot);
        }
    }

    bool nativePrintedReturnReclaim = false;
    if (g_hoverCtx.active && !g_hoverCtx.isFromEquipmentSlot && (gridType == 0 || gridType == 1)) {
        const uint32_t savedFlags = win->invFlags(gridType, slotNo);
        const int32_t  savedPrice = win->invPrices(gridType, slotNo);
        if (g_hoverCtx.hasReturnReclaimPrice && g_hoverCtx.returnReclaimPrice > 0) {
            win->invFlags(gridType, slotNo)  = savedFlags | 1U;
            win->invPrices(gridType, slotNo) = g_hoverCtx.returnReclaimPrice;
            nativePrintedReturnReclaim       = true;
        } else {
            win->invFlags(gridType, slotNo)  = savedFlags & ~1U;
        }
        {
            ScopedPlayerTroopSwap troopGuard(effectiveTroopNo);
            g_origShowItemTooltip(win, item, pos, gridType, slotNo, pricePercent);
        }
        win->invFlags(gridType, slotNo)  = savedFlags;
        win->invPrices(gridType, slotNo) = savedPrice;
    } else if (g_hoverCtx.active && g_hoverCtx.isFromEquipmentSlot && (gridType == 2 || gridType == 3)) {
        const int32_t eqGrid = gridType - 2;
        const uint32_t savedEqFlags = win->equipFlags(eqGrid, slotNo);
        win->equipFlags(eqGrid, slotNo) &= ~1U;
        {
            ScopedPlayerTroopSwap troopGuard(effectiveTroopNo);
            g_origShowItemTooltip(win, item, pos, gridType, slotNo, pricePercent);
        }
        win->equipFlags(eqGrid, slotNo) = savedEqFlags;
    } else {
        ScopedPlayerTroopSwap troopGuard(effectiveTroopNo);
        g_origShowItemTooltip(win, item, pos, gridType, slotNo, pricePercent);
    }

    if (g_hoverCtx.active) {
        RewriteUnitConsumableTooltipLines(*item, g_hoverCtx);

        if (!nativePrintedReturnReclaim && g_hoverCtx.hasReturnReclaimPrice && g_hoverCtx.returnReclaimPrice > 0) {
            const char* pKey = g_hoverCtx.isReturnPrice ? "ui_return_price" : "ui_reclaim_price";
            const char* pFb  = g_hoverCtx.isReturnPrice ? "Return price: %d" : "Reclaim price: %d";
            const std::string pLine = FormatLoc1Int(pKey, pFb, g_hoverCtx.returnReclaimPrice);
            AppendNativeTooltipLine(pLine.c_str(), kLineScaleBody, kColorGold, true);
        }

        if (g_hoverCtx.hoveredQuantity > 1 && g_hoverCtx.hoveredUnitWeight > 0.0f) {
            const float totalW = g_hoverCtx.hoveredUnitWeight * static_cast<float>(g_hoverCtx.hoveredQuantity);
            const std::string twLine = FormatLoc1Float("ui_inv_total_weight", "Total weight: %.1f", totalW);
            AppendNativeTooltipLine(twLine.c_str(), kLineScaleBody, kColorNormal, true);
        }

        if (g_hoverCtx.hasExtraModTooltip && !g_hoverCtx.extraModTooltipText.empty()) {
            const auto extraLines = SplitTooltipSectionLines(g_hoverCtx.extraModTooltipText);
            const uint32_t col = (g_hoverCtx.extraModTooltipColor > 1U) ? g_hoverCtx.extraModTooltipColor : kColorGold;
            for (const auto& line : extraLines) {
                AppendNativeTooltipLine(line.c_str(), kLineScaleBody, col, true);
            }
        }

        if (cmpSlot >= 0) {
            bool hasAltWeaponSlot = false;
            if (cmpSlot <= 3) {
                for (int32_t s = 0; s <= 3; ++s) {
                    if (s != cmpSlot && equipped[s].isValid() &&
                        IsBroadWeaponFamilyCompatible(hoverSpec, equipped[s])) {
                        hasAltWeaponSlot = true;
                        break;
                    }
                }
            }
            AppendCompareBlock(hoverSpec,
                               equipped[cmpSlot],
                               hasAltWeaponSlot);
        }
    }

    FinalizeStyledTooltipLayout(*pos, g_anchorSideOverride, g_anchorEdgeXOverride);
}

} // namespace

void SetHoverTooltipContext(const HoverTooltipContext& ctx) {
    g_hoverCtx = ctx;
}

void ClearHoverTooltipContext() {
    g_hoverCtx = HoverTooltipContext{};
}

void ClearNativeTooltip() {
    if (!g_gameBase) return;
    auto* wm = GamePtr<RglWindowManager*>(rva::g_windowManager);
    if (!wm) return;
    using SetMeshFn = void(*)(RglWindowManager*, RglMesh*, bool);
    GamePtr<SetMeshFn>(rva::rglWindowManager_setTooltipMesh)(wm, nullptr, true);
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

void RestoreNativeTooltipStyle() {
    if (!g_gameBase || !g_nativeTooltipSnap.styled) return;
    auto* wm = GamePtr<RglWindowManager*>(rva::g_windowManager);
    if (!wm) return;
    RestoreNativeTooltipFrameStyleInternal(wm);
}

ItemCompareSpec BuildLiveItemCompareSpec(const MbItem& item) {
    ItemCompareSpec spec{};
    if (!item.isValid()) return spec;
    const MbItemKind* kind = GetItemKindSafe(item.m_itemKindNo);
    if (!kind) return spec;

    spec.itemId       = item.m_itemKindNo;
    spec.itemFlags    = item.m_itemFlags;
    spec.itemType     = kind->itemType();
    spec.properties   = kind->properties();
    spec.capabilities = kind->capabilities();
    spec.headArmor    = CallItemGetHeadArmor(&item);
    spec.bodyArmor    = CallItemGetBodyArmor(&item);
    spec.legArmor     = CallItemGetLegArmor(&item);
    spec.hitPoints    = CallItemGetMaxHitPoints(&item);
    spec.speedRating  = kind->speedRating();
    spec.missileSpeed = kind->missileSpeed();
    spec.weaponLength = kind->weaponLength();
    spec.maxAmmo      = CallItemGetMaxAmmo(&item);
    spec.weight       = kind->weight();

    const int32_t swRaw = kind->swingDamageRaw();
    const int32_t thRaw = kind->thrustDamageRaw();
    spec.swingDamageType  = MbItemKind::decodeDamageType(swRaw);
    spec.thrustDamageType = MbItemKind::decodeDamageType(thRaw);
    spec.swingDamage      = (MbItemKind::decodeDamageVal(swRaw) > 0) ? CallItemGetDamage(&item, false) : 0;
    spec.thrustDamage     = (MbItemKind::decodeDamageVal(thRaw) > 0) ? CallItemGetDamage(&item, true)  : 0;
    spec.displayName      = GetItemDisplayName(item);
    return spec;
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

void AppendNativeTooltipLine(const char* text, float scale, uint32_t argbColor, bool centered) {
    if (!g_gameBase || !text || text[0] == '\0') return;
    auto* wm = GamePtr<RglWindowManager*>(rva::g_windowManager);
    if (!wm || wm->tooltipCurLine() >= kTooltipMaxLines) return;

    ScopedRglString rText(text);
    using AddLineFn = void(*)(RglWindowManager*, const RglString*, float, uint32_t, bool);
    GamePtr<AddLineFn>(rva::rglWindowManager_addTooltipLine)(wm, &rText.get(), scale, argbColor, centered);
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

void ShowMultiLineStyledTooltip(const std::string& section1,
                                const std::string& section2,
                                const RglVector2& cursorPos) {
    std::vector<std::string> sections;
    if (!section1.empty()) sections.push_back(section1);
    if (!section2.empty()) sections.push_back(section2);
    ShowMultiLineStyledTooltip(sections, cursorPos);
}

bool InstallTooltipCompareHook() {
    const bool okTooltip = InstallHookT(
        "mbInventoryWindow::showItemTooltip",
        rva::mbInventoryWindow_showItemTooltip,
        prolog::mbInventoryWindow_showItemTooltip,
        sizeof(prolog::mbInventoryWindow_showItemTooltip),
        &HookShowItemTooltip,
        &g_origShowItemTooltip);
    const bool okFrame = InstallHookT(
        "rglWindowManager::adjustTooltipFrame",
        rva::rglWindowManager_adjustTooltipFrame,
        prolog::rglWindowManager_adjustTooltipFrame,
        sizeof(prolog::rglWindowManager_adjustTooltipFrame),
        &HookAdjustTooltipFrame,
        &g_origAdjustTooltipFrame);
    return okTooltip && okFrame;
}

void InvokeEnhancedItemTooltip(MbInventoryWindow* win,
                               const MbItem& item,
                               const RglVector2& pos,
                               int32_t gridType,
                               int32_t slotNo,
                               int32_t pricePercent,
                               int32_t activeTroopNo,
                               int32_t anchorSide,
                               float anchorEdgeX) {
    const int32_t prevTroop = g_activeTroopOverride;
    const int32_t prevSide  = g_anchorSideOverride;
    const float   prevEdge  = g_anchorEdgeXOverride;

    g_activeTroopOverride = activeTroopNo;
    g_anchorSideOverride  = anchorSide;
    g_anchorEdgeXOverride = anchorEdgeX;

    HookShowItemTooltip(win, &item, &pos, gridType, slotNo, pricePercent);

    g_activeTroopOverride = prevTroop;
    g_anchorSideOverride  = prevSide;
    g_anchorEdgeXOverride = prevEdge;
}

} // namespace wse2inv
