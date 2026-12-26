#include "ui/list_internal.hpp"

#include <algorithm>
#include <cmath>

namespace wse2inv::list_ui {

// ===========================================================================
// UTF-8, CJK, Clipboard & Modifier Helpers
// ===========================================================================

std::string TrimSpaces(std::string s) {
    s = TrimTrailingSpaces(std::move(s));
    size_t start = 0;
    const size_t n = s.size();
    while (start < n) {
        const unsigned char c = static_cast<unsigned char>(s[start]);
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            ++start;
            continue;
        }
        if (start + 2U < n &&
            c == 0xE3U &&
            static_cast<unsigned char>(s[start + 1U]) == 0x80U &&
            static_cast<unsigned char>(s[start + 2U]) == 0x80U) {
            start += 3U;
            continue;
        }
        break;
    }
    return (start > 0) ? s.substr(start) : s;
}

bool EndsWithCjkIdeograph(const std::string& s) {
    return s.size() >= 3U && IsCjkIdeographAt(s, s.size() - 3U);
}

bool IsCjkUi() {
    return ContainsCjkIdeograph(LocText("ui_inv_cat_all", "All"));
}

bool UsesSpaceBeforeColon() {
    if (IsCjkUi()) return true;
    const std::string sample = LocText("ui_price", "Price: %d");
    return sample.find(" :") != std::string::npos;
}

std::string PadTrailingCjk(std::string s) {
    if (EndsWithCjkIdeograph(s)) {
        s.push_back(' ');
    }
    return s;
}

// Normalizes full-width/CJK colons to half-width while preserving each language's native colon spacing.
std::string NormalizeFooterColon(const std::string& raw) {
    const std::string s = TrimTrailingSpaces(raw);
    std::string out;
    out.reserve(s.size() + 4U);
    const size_t n = s.size();
    size_t i = 0;
    while (i < n) {
        const bool isFullColon =
            (i + 2U < n) &&
            static_cast<unsigned char>(s[i]) == 0xEFU &&
            static_cast<unsigned char>(s[i + 1U]) == 0xBCU &&
            static_cast<unsigned char>(s[i + 2U]) == 0x9AU;
        const bool isHalfColon = (s[i] == ':');
        if (isFullColon || isHalfColon) {
            const bool hadSpaceBefore = (!out.empty() && out.back() == ' ');
            while (!out.empty() && out.back() == ' ') {
                out.pop_back();
            }
            if (EndsWithCjkIdeograph(out) || (isHalfColon && hadSpaceBefore)) {
                out.push_back(' ');
            }
            out.push_back(':');
            i += isFullColon ? 3U : 1U;
            while (i < n && s[i] == ' ') {
                ++i;
            }
            if (i < n) {
                out.push_back(' ');
            }
            continue;
        }
        out.push_back(s[i]);
        ++i;
    }
    return out;
}

std::string GetTroopDisplayName(const MbTroop* troop) {
    if (!troop) return std::string();
    if (g_gameBase) {
        using GetTroopNameFn = const RglString*(*)(const MbTroop*);
        const RglString* localized = GamePtr<GetTroopNameFn>(rva::mbTroop_getName)(troop);
        if (localized && localized->c_str()[0] != '\0') {
            return TrimTrailingSpaces(localized->c_str());
        }
    }
    return TrimTrailingSpaces(troop->name().c_str());
}

float MeasureTextWidth(const std::string& text, const RglVector2& textSize) {
    if (!g_gameBase || text.empty()) return 0.0f;
    void* font = *GamePtr<void**>(rva::g_defaultFont);
    if (!font) return static_cast<float>(text.size()) * textSize.x * 0.55f;
    ScopedRglString rText(text.c_str());
    using MeasureFn = float(*)(void*, const RglString*, const RglVector2*);
    return GamePtr<MeasureFn>(rva::rglFont_measureText)(font, &rText.get(), &textSize);
}

namespace {

size_t NextUtf8Boundary(const std::string& s, size_t pos) {
    const size_t n = s.size();
    if (pos >= n) return n;
    ++pos;
    while (pos < n && (static_cast<unsigned char>(s[pos]) & 0xC0U) == 0x80U) {
        ++pos;
    }
    return pos;
}

} // namespace

std::string TruncateUtf8Bytes(const std::string& s, size_t maxBytes) {
    if (s.size() <= maxBytes) return s;
    size_t best = 0;
    size_t cur = 0;
    while (cur < s.size()) {
        const size_t next = NextUtf8Boundary(s, cur);
        if (next > maxBytes) break;
        best = next;
        cur = next;
    }
    return s.substr(0, best);
}

std::string TruncateSingleLineWithEllipsis(const std::string& text, float maxWidth, const RglVector2& textSize) {
    if (text.empty() || maxWidth <= 0.002f) return text;
    if (MeasureTextWidth(text, textSize) <= maxWidth) return text;
    const std::string kEllipsis = "...";
    size_t best = 0;
    size_t cur = 0;
    while (cur < text.size()) {
        const size_t next = NextUtf8Boundary(text, cur);
        std::string cand = PadTrailingCjk(TrimTrailingSpaces(text.substr(0, next)));
        if (MeasureTextWidth(cand + kEllipsis, textSize) > maxWidth) break;
        best = next;
        cur = next;
    }
    if (best == 0) return kEllipsis;
    return PadTrailingCjk(TrimTrailingSpaces(text.substr(0, best))) + kEllipsis;
}

std::string WrapTextTwoLinesWithEllipsis(const std::string& text, float maxWidth, const RglVector2& textSize, bool& outTwoLines) {
    outTwoLines = false;
    if (text.empty() || maxWidth <= 0.002f) return text;
    if (MeasureTextWidth(text, textSize) <= maxWidth) return text;

    size_t best1 = 0;
    size_t lastSpace1 = 0;
    size_t cur = 0;
    while (cur < text.size()) {
        const size_t next = NextUtf8Boundary(text, cur);
        const std::string sub = text.substr(0, next);
        if (MeasureTextWidth(sub, textSize) > maxWidth) {
            break;
        }
        best1 = next;
        if (text[cur] == ' ') lastSpace1 = next;
        cur = next;
    }
    if (best1 == 0) {
        best1 = NextUtf8Boundary(text, 0);
    } else if (lastSpace1 > 0 && lastSpace1 >= best1 / 2 && best1 < text.size()) {
        best1 = lastSpace1;
    }

    std::string line1 = TrimTrailingSpaces(text.substr(0, best1));

    size_t restStart = best1;
    while (restStart < text.size() && text[restStart] == ' ') ++restStart;
    if (restStart >= text.size()) {
        return line1;
    }

    outTwoLines = true;
    std::string rest = text.substr(restStart);
    if (MeasureTextWidth(rest, textSize) <= maxWidth) {
        return line1 + "\n" + rest;
    }

    const std::string kEllipsis = "...";
    size_t best2 = 0;
    size_t pos2 = 0;
    while (pos2 < rest.size()) {
        const size_t next = NextUtf8Boundary(rest, pos2);
        std::string cand = PadTrailingCjk(TrimTrailingSpaces(rest.substr(0, next)));
        if (MeasureTextWidth(cand + kEllipsis, textSize) > maxWidth) {
            break;
        }
        best2 = next;
        pos2 = next;
    }
    std::string line2 = (best2 > 0) ? PadTrailingCjk(TrimTrailingSpaces(rest.substr(0, best2))) : std::string();
    return line1 + "\n" + line2 + kEllipsis;
}

uint32_t GetModifierTierBorderColor(ModifierTier tier) {
    switch (tier) {
        case ModifierTier::Broken:     return kColorTierBroken;
        case ModifierTier::Worn:       return kColorTierWorn;
        case ModifierTier::Good:       return kColorTierGood;
        case ModifierTier::Fine:       return kColorTierFine;
        case ModifierTier::Rare:       return kColorTierRare;
        case ModifierTier::Masterwork: return kColorTierMasterwork;
        case ModifierTier::Plain:
        default:                       return kColorTierPlain;
    }
}

float QueryModifierPriceFactor(uint8_t imod) {
    if (!g_gameBase || imod >= kImodMaxCount) return -1.0f;
    const auto* mods = GamePtr<const MbItemModifier*>(rva::g_itemModifiers);
    return mods ? mods[imod].priceFactor() : -1.0f;
}

std::string ReadClipboardUtf8() {
    if (!g_gameBase) return std::string();
    RglString out{};
    using TakeFn = RglString*(*)(RglString*);
    RglString* res = GamePtr<TakeFn>(rva::rglClipboardTake)(&out);
    std::string text = (res && res->c_str()) ? std::string(res->c_str()) : std::string();
    using DtorFn = void(*)(RglString*);
    GamePtr<DtorFn>(rva::rglString_dtor)(&out);
    return text;
}

std::string SanitizeSingleLinePaste(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    bool prevWasSpace = false;
    for (size_t i = 0; i < raw.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(raw[i]);
        if (c == '\r' || c == '\n' || c == '\t') {
            if (!out.empty() && !prevWasSpace) {
                out.push_back(' ');
                prevWasSpace = true;
            }
            continue;
        }
        if (c < 0x20U || c == 0x7FU) {
            continue;
        }
        out.push_back(static_cast<char>(c));
        prevWasSpace = (c == ' ');
    }
    return TrimSpaces(std::move(out));
}

// ===========================================================================
// Safe RGL Text Mesh Building & Ink-Bounds Alignment
// ===========================================================================

void SetWidgetTextSafe(RglWidget* wgt, const std::string& text) {
    if (!wgt) return;
    const RglVector2 savedUr   = wgt->upperRight();
    const uint32_t   origFlags = wgt->textFlags();
    const RglVector2 textSize  = wgt->textSize();
    const RglVector2 textPos   = wgt->textPosition();

    // Prevent rglFont::addCharQuad (0x2b0aaf) from clipping leading/trailing glyphs whose
    // preshift < padding (e.g. Warband cns digits 0/2/3/4/6/7/8/9): build via updateTextMesh
    // with bit 16 (0.25*textSize.x inner margin, bypassing setText's outline material swap)
    // and shift the resulting mesh back by -pad for 0px visual drift.
    constexpr uint32_t kAutoLayoutMask = kTextFlagButtonVCenter | kTextFlagAutoHeight | 0x200U;
    const bool useMarginBuild =
        g_gameBase != 0 &&
        !text.empty() &&
        savedUr.x > 0.0f &&
        textSize.x > 1e-5f &&
        (origFlags & (kTextFlagCenterAlign | kTextFlagSideMargin | kAutoLayoutMask)) == 0U &&
        !((origFlags & kTextFlagSingleLine) != 0U &&
          MeasureTextWidth(text, textSize) > (savedUr.x - textPos.x) - 0.0005f);

    if (useMarginBuild) {
        const float pad = 0.25f * textSize.x;
        const float widthExpand = ((origFlags & kTextFlagRightAlign) != 0U) ? (4.0f * pad) : (2.0f * pad);
        using AssignCstrFn = RglString*(*)(RglString*, const char*);
        GamePtr<AssignCstrFn>(rva::rglString_assignCstr)(&wgt->field<RglString>(0x1e0), text.c_str());

        wgt->textFlags() = origFlags | kTextFlagSideMargin;
        wgt->field<RglVector2>(0x164) = RglVector2{savedUr.x + widthExpand, savedUr.y};
        (void)wgt->updateTextMesh();
        wgt->textFlags() = origFlags;
        wgt->field<RglVector2>(0x164) = savedUr;
        wgt->meshesInUse()[6] = true;
        TranslateWidgetTextMesh(wgt, -pad, 0.0f);
        return;
    }

    ScopedRglString s(text.c_str());
    wgt->setText(s.get());
    if (savedUr.x > 0.0f && savedUr.y > 0.0f) {
        wgt->setUpperRight(savedUr);
    }
}

void FitSingleLineTextToWidget(RglWidget* wgt, const std::string& text,
                               float maxWidth, float baseFontH, float minScale, float aspect) {
    if (!wgt) return;
    const RglVector2 baseSize{baseFontH * aspect, baseFontH};
    const float rawW     = MeasureTextWidth(text, baseSize);
    const float fitFontH = ComputeFittedFontHeight(rawW, maxWidth, baseFontH, minScale);
    const RglVector2 fitSize{fitFontH * aspect, fitFontH};
    std::string fitted = text;
    if (rawW > maxWidth && MeasureTextWidth(fitted, fitSize) > maxWidth) {
        fitted = TruncateSingleLineWithEllipsis(fitted, maxWidth, fitSize);
    }
    const RglVector2 curPos = wgt->textPosition();
    const RglVector2 ur     = wgt->upperRight();
    wgt->setTextSize(fitSize);
    wgt->setTextPosition(RglVector2{curPos.x, CalcSingleLineTextY(ur.y, fitFontH)});
    SetWidgetTextSafe(wgt, fitted);
}

bool GetWidgetTextInkBounds(RglWidget* wgt, RglVector4& outMin, RglVector4& outMax) {
    if (!wgt || !g_gameBase) return false;
    RglMesh* tm = wgt->meshes()[6];
    if (!tm) return false;
    using StoreBoundsFn = void(*)(RglMesh*, RglVector4*, RglVector4*);
    GamePtr<StoreBoundsFn>(rva::rglMesh_storeBounds)(tm, &outMin, &outMax);
    return (outMin.x <= outMax.x && outMin.y <= outMax.y);
}

void TranslateAndUpdateMesh(RglMesh* mesh, float dx, float dy, float dz) {
    if (!mesh || !g_gameBase) return;
    const RglVector4 delta{dx, dy, dz, 0.0f};
    using TransFn = void(*)(RglMesh*, const RglVector4*);
    using BBoxFn  = void(*)(RglMesh*);
    GamePtr<TransFn>(rva::rglMesh_translateVertices)(mesh, &delta);
    GamePtr<BBoxFn>(rva::rglMesh_updateBoundingBox)(mesh);
}

void TranslateWidgetTextMesh(RglWidget* wgt, float dx, float dy) {
    if (!wgt || !g_gameBase) return;
    if (std::fabs(dx) < 1e-5f && std::fabs(dy) < 1e-5f) return;
    TranslateAndUpdateMesh(wgt->meshes()[6], dx, dy, 0.0f);
}

void CenterWidgetTextInk(RglWidget* wgt, bool centerX, bool centerY) {
    RglVector4 bMin{}, bMax{};
    if (!GetWidgetTextInkBounds(wgt, bMin, bMax)) return;
    const RglVector2 ur = wgt->upperRight();
    const float dx = centerX ? (ur.x * 0.5f - 0.5f * (bMin.x + bMax.x)) : 0.0f;
    const float dy = centerY ? (ur.y * 0.5f - 0.5f * (bMin.y + bMax.y)) : 0.0f;
    TranslateWidgetTextMesh(wgt, dx, dy);
}

void AlignWidgetTextInkLeft(RglWidget* wgt, float targetLeftX, bool centerY) {
    RglVector4 bMin{}, bMax{};
    if (!GetWidgetTextInkBounds(wgt, bMin, bMax)) return;
    const RglVector2 ur = wgt->upperRight();
    const float dx = targetLeftX - bMin.x;
    const float dy = centerY ? (ur.y * 0.5f - 0.5f * (bMin.y + bMax.y)) : 0.0f;
    TranslateWidgetTextMesh(wgt, dx, dy);
}

void AlignWidgetTextInkRight(RglWidget* wgt, float targetRightX, bool centerY) {
    RglVector4 bMin{}, bMax{};
    if (!GetWidgetTextInkBounds(wgt, bMin, bMax)) return;
    const RglVector2 ur = wgt->upperRight();
    const float dx = targetRightX - bMax.x;
    const float dy = centerY ? (ur.y * 0.5f - 0.5f * (bMin.y + bMax.y)) : 0.0f;
    TranslateWidgetTextMesh(wgt, dx, dy);
}

// Matches rglFont::drawText baseline (glyph spans [y - 0.27*h, y + 0.63*h]).
float CalcSingleLineTextY(float widgetH, float fontH) {
    return widgetH * 0.50f - fontH * 0.18f;
}

float CalcTwoLineTextY(float widgetH, float fontH) {
    return widgetH * 0.50f + fontH * 0.27f;
}

// ===========================================================================
// 3D Mesh Scaling, Quad Clipping & Item/Equipment Thumbnail Binding
// ===========================================================================

namespace {

void DestroyMetaMeshShell(RglMetaMesh* mm) {
    if (!mm || !g_gameBase) return;
    auto* mmRaw = reinterpret_cast<uint8_t*>(mm);

    using ClearLodsFn = void(*)(RglMetaMesh*);
    GamePtr<ClearLodsFn>(rva::rglMetaMesh_clearLods)(mm);

    void* strBuf = *reinterpret_cast<void**>(mmRaw + 0x118);
    if (strBuf && strBuf != (mmRaw + 0x128)) {
        EngineDeleteArray(strBuf);
    }

    using VecDtorFn = void(*)(void*);
    auto vecDtor = GamePtr<VecDtorFn>(rva::rglVector_rglMesh_dtor);
    for (int lod = 0; lod < 5; ++lod) {
        vecDtor(mmRaw + 0x48 + static_cast<size_t>(lod) * 0x18);
    }

    EngineDelete(mm);
}

void AttachItemMetaMeshToWidget(RglWidget* wgt, const MbItem& item, int32_t ownerTroopNo,
                                float fitSize, float boxW, float boxH, float aspectComp) {
    if (!wgt || !g_gameBase || !item.isValid()) return;
    const MbItem previewItem{item.m_itemKindNo, static_cast<uint32_t>(item.getModifierRaw()) << 24};
    using GetMmFn = RglMetaMesh*(*)(const MbItem*, float, int32_t);
    RglMetaMesh* mm = GamePtr<GetMmFn>(rva::mbItem_getInventoryMetaMesh)(&previewItem, fitSize, ownerTroopNo);
    if (!mm) return;

    auto* mmRaw = reinterpret_cast<uint8_t*>(mm);
    RglMesh** begin = *reinterpret_cast<RglMesh***>(mmRaw + 0x48);
    RglMesh** end   = *reinterpret_cast<RglMesh***>(mmRaw + 0x50);

    int slot = 0;
    const float halfW = boxW * 0.5f;
    const float halfH = boxH * 0.5f;
    for (RglMesh** it = begin; it && it < end && slot < 6; ++it, ++slot) {
        if (!*it) continue;
        ScaleMeshVerticesXY(*it, aspectComp, 1.0f);
        TranslateAndUpdateMesh(*it, halfW, halfH, -static_cast<float>(slot));
        const int32_t ms = kEquipItemMeshSlots[slot];
        wgt->setMesh(ms, *it);
        wgt->meshesInUse()[ms] = true;
        *it = nullptr;
    }

    DestroyMetaMeshShell(mm);
}

} // namespace

void ScaleMeshVerticesXY(RglMesh* mesh, float scaleX, float scaleY) {
    if (!mesh || !g_gameBase) return;
    using MakeUniqueFn = void(*)(RglMesh*);
    GamePtr<MakeUniqueFn>(rva::rglMesh_makeUnique)(mesh);

    auto* raw = reinterpret_cast<uint8_t*>(mesh);

    uint8_t* pBegin = *reinterpret_cast<uint8_t**>(raw + 0x128);
    uint8_t* pEnd   = *reinterpret_cast<uint8_t**>(raw + 0x130);
    if (pBegin && pEnd > pBegin) {
        const size_t count = static_cast<size_t>(pEnd - pBegin) / 24U;
        for (size_t i = 0; i < count; ++i) {
            auto* f = reinterpret_cast<float*>(pBegin + i * 24U);
            f[0] *= scaleX;
            f[1] *= scaleY;
            f[3] *= scaleX;
            f[4] *= scaleY;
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
                vf[0] *= scaleX;
                vf[1] *= scaleY;
            }
        }
    }

    *(raw + 0x21c) = 1;
    *(raw + 0x355) = 0;
}

// Hard-clips an axis-aligned textured quad rglMesh to [clipMinX..clipMaxX] x [clipMinY..clipMaxY],
// linearly adjusting UVs so protruding parts truncate cleanly at the border with zero stretching.
void ClipTexturedQuadMeshToRect(RglMesh* mesh, float clipMinX, float clipMinY,
                                float clipMaxX, float clipMaxY) {
    if (!mesh || !g_gameBase || clipMaxX <= clipMinX || clipMaxY <= clipMinY) return;

    using MakeUniqueFn = void(*)(RglMesh*);
    using BBoxFn       = void(*)(RglMesh*);
    GamePtr<MakeUniqueFn>(rva::rglMesh_makeUnique)(mesh);

    auto* raw = reinterpret_cast<uint8_t*>(mesh);
    uint8_t* pBegin = *reinterpret_cast<uint8_t**>(raw + 0x128);
    uint8_t* pEnd   = *reinterpret_cast<uint8_t**>(raw + 0x130);
    if (!pBegin || pEnd <= pBegin) return;
    const size_t pCount = static_cast<size_t>(pEnd - pBegin) / 24U;
    if (pCount < 4U) return;

    float minX =  1e30f, maxX = -1e30f;
    float minY =  1e30f, maxY = -1e30f;
    for (size_t i = 0; i < pCount; ++i) {
        const auto* f = reinterpret_cast<const float*>(pBegin + i * 24U);
        minX = std::min(minX, f[0]);
        maxX = std::max(maxX, f[0]);
        minY = std::min(minY, f[1]);
        maxY = std::max(maxY, f[1]);
    }
    const float spanX = maxX - minX;
    const float spanY = maxY - minY;
    if (spanX < 1e-5f || spanY < 1e-5f) return;

    const bool needClip = (minX < clipMinX || maxX > clipMaxX || minY < clipMinY || maxY > clipMaxY);
    if (!needClip) return;

    // rglMesh::m_vertices (+0xd8, stride 0x44): uv @ +0x30 (2 floats), posIndex @ +0x40 (uint16)
    uint8_t* vBegin = *reinterpret_cast<uint8_t**>(raw + 0xd8);
    uint8_t* vEnd   = *reinterpret_cast<uint8_t**>(raw + 0xe0);
    if (vBegin && vEnd > vBegin) {
        const size_t vCount = static_cast<size_t>(vEnd - vBegin) / 0x44U;
        float uMinXSum = 0.0f, uMaxXSum = 0.0f;
        int   uMinXCnt = 0,    uMaxXCnt = 0;
        float vMinYSum = 0.0f, vMaxYSum = 0.0f;
        int   vMinYCnt = 0,    vMaxYCnt = 0;
        const float epsX = spanX * 0.05f;
        const float epsY = spanY * 0.05f;

        for (size_t i = 0; i < vCount; ++i) {
            uint8_t* ve = vBegin + i * 0x44U;
            const uint16_t pi = *reinterpret_cast<const uint16_t*>(ve + 0x40);
            if (pi >= pCount) continue;
            const auto* pf = reinterpret_cast<const float*>(pBegin + static_cast<size_t>(pi) * 24U);
            const auto* uv = reinterpret_cast<const float*>(ve + 0x30);
            if (pf[0] <= minX + epsX) { uMinXSum += uv[0]; ++uMinXCnt; }
            if (pf[0] >= maxX - epsX) { uMaxXSum += uv[0]; ++uMaxXCnt; }
            if (pf[1] <= minY + epsY) { vMinYSum += uv[1]; ++vMinYCnt; }
            if (pf[1] >= maxY - epsY) { vMaxYSum += uv[1]; ++vMaxYCnt; }
        }

        const float duDx = (uMinXCnt > 0 && uMaxXCnt > 0)
            ? ((uMaxXSum / static_cast<float>(uMaxXCnt)) - (uMinXSum / static_cast<float>(uMinXCnt))) / spanX
            : 0.0f;
        const float dvDy = (vMinYCnt > 0 && vMaxYCnt > 0)
            ? ((vMaxYSum / static_cast<float>(vMaxYCnt)) - (vMinYSum / static_cast<float>(vMinYCnt))) / spanY
            : 0.0f;

        for (size_t i = 0; i < vCount; ++i) {
            uint8_t* ve = vBegin + i * 0x44U;
            const uint16_t pi = *reinterpret_cast<const uint16_t*>(ve + 0x40);
            if (pi >= pCount) continue;
            const auto* pf = reinterpret_cast<const float*>(pBegin + static_cast<size_t>(pi) * 24U);
            auto* uv = reinterpret_cast<float*>(ve + 0x30);
            const float newX = std::clamp(pf[0], clipMinX, clipMaxX);
            const float newY = std::clamp(pf[1], clipMinY, clipMaxY);
            uv[0] += (newX - pf[0]) * duDx;
            uv[1] += (newY - pf[1]) * dvDy;
        }
    }

    for (size_t i = 0; i < pCount; ++i) {
        auto* f = reinterpret_cast<float*>(pBegin + i * 24U);
        f[0] = std::clamp(f[0], clipMinX, clipMaxX);
        f[1] = std::clamp(f[1], clipMinY, clipMaxY);
        f[3] = std::clamp(f[3], clipMinX, clipMaxX);
        f[4] = std::clamp(f[4], clipMinY, clipMaxY);
    }

    const int32_t numFrames = *reinterpret_cast<int32_t*>(raw + 0x1b0);
    uint8_t* frames = *reinterpret_cast<uint8_t**>(raw + 0x1a0);
    if (numFrames > 0 && frames) {
        for (int32_t fr = 0; fr < numFrames; ++fr) {
            uint8_t* fEntry = frames + static_cast<size_t>(fr) * 0x30U;
            uint8_t* fb = *reinterpret_cast<uint8_t**>(fEntry + 0x00);
            uint8_t* fe = *reinterpret_cast<uint8_t**>(fEntry + 0x08);
            if (!fb || fe <= fb) continue;
            const size_t vc = static_cast<size_t>(fe - fb) / 12U;
            for (size_t v = 0; v < vc; ++v) {
                auto* vf = reinterpret_cast<float*>(fb + v * 12U);
                vf[0] = std::clamp(vf[0], clipMinX, clipMaxX);
                vf[1] = std::clamp(vf[1], clipMinY, clipMaxY);
            }
        }
    }

    *(raw + 0x21c) = 1;
    *(raw + 0x355) = 0;
    GamePtr<BBoxFn>(rva::rglMesh_updateBoundingBox)(mesh);
}

void BindItemThumbnailToWidget(RglWidget* iconWidget, const MbItem& item, int32_t ownerTroopNo,
                               float boxW, float boxH, float aspectComp) {
    if (!iconWidget || !g_gameBase) return;
    iconWidget->setMesh(0, nullptr);
    iconWidget->meshesInUse()[0] = false;
    iconWidget->setMesh(5, nullptr);
    iconWidget->meshesInUse()[5] = false;
    iconWidget->setMesh(8, nullptr);
    iconWidget->meshesInUse()[8] = false;
    for (int i = 0; i < 6; ++i) {
        const int32_t ms = kEquipItemMeshSlots[i];
        iconWidget->setMesh(ms, nullptr);
        iconWidget->meshesInUse()[ms] = false;
    }
    if (!item.isValid()) return;

    const float innerH = std::max(0.016f, boxH - 2.0f * kRarityBorderH);
    AttachItemMetaMeshToWidget(iconWidget, item, ownerTroopNo, innerH * 0.96f, boxW, boxH, aspectComp);
}

void BindEquipmentSlotVisual(RglWidget* ew, RglWidget* borderFrame, const MbItem& eq, int32_t ownerTroopNo,
                             float slotW, float slotH, float aspectComp) {
    if (!ew || !g_gameBase) return;

    // Slot 0: recessed kSkinSlotWell inset inside border frame so zero pixels overlap the 7-tier border;
    // slots 5 and 8 MUST stay null/unused because rglWidget::render hides slot 4 on hover if slot 5 exists
    // and dereferences meshes[6] (null here) if slot 8 is enabled.
    const float borderH = kRarityBorderH;
    const float borderW = borderH * aspectComp;
    const float innerW  = std::max(0.016f, slotW - 2.0f * borderW);
    const float innerH  = std::max(0.016f, slotH - 2.0f * borderH);
    if (!ew->meshes()[0]) {
        if (RglMesh* well = CreateSkinSlotWellQuadMesh(borderW, borderH, innerW, innerH, 0xFFFFFFFFU)) {
            ew->setMesh(0, well);
        }
    }
    ew->meshesInUse()[0] = (ew->meshes()[0] != nullptr);
    ew->setMesh(5, nullptr);
    ew->meshesInUse()[5] = false;
    ew->setMesh(8, nullptr);
    ew->meshesInUse()[8] = false;

    uint32_t borderCol = kColorEquipEmptyBrd;
    if (eq.isValid()) {
        const uint8_t imod = eq.getModifierRaw();
        const ModifierTier tier = ClassifyModifierTier(imod, QueryModifierPriceFactor(imod));
        borderCol = GetModifierTierBorderColor(tier);
    }
    if (borderFrame && borderFrame->meshes()[0]) {
        SetMeshMaterialColor(borderFrame->meshes()[0], borderCol);
    }

    for (int j = 0; j < 6; ++j) {
        const int32_t ms = kEquipItemMeshSlots[j];
        ew->setMesh(ms, nullptr);
        ew->meshesInUse()[ms] = false;
    }

    if (!eq.isValid()) return;

    const float fitSpan = std::min(innerH, innerW / std::max(0.25f, aspectComp));
    AttachItemMetaMeshToWidget(ew, eq, ownerTroopNo, fitSpan * 0.94f, slotW, slotH, aspectComp);
}

} // namespace wse2inv::list_ui
