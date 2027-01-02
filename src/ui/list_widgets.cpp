#include "ui/list_internal.hpp"

#include <algorithm>
#include <cmath>

namespace wse2inv::list_ui {

// ===========================================================================
// Geometry, Hit-Testing & Tooltip Helpers
// ===========================================================================

float GetStatCellIconH(int32_t idx) {
    if (idx < 4) return kArmorStatIconH;
    if (idx == 5) return kSkillStatIconH * 1.10f; // Optical weight compensation for winged agility icon
    return kSkillStatIconH;
}

bool IsPointInRect(const RglVector2& p, float x, float y, float w, float h) {
    return p.x >= x && p.x <= (x + w) && p.y >= y && p.y <= (y + h);
}

bool IsCursorOverHelp(const ListWindowState& st, const RglVector2& cursor) {
    return st.helpOpen && st.helpBg && !st.helpBg->isHidden() &&
           IsPointInRect(cursor, st.helpX, st.helpY, st.helpW, st.helpH);
}

int32_t GetDropdownMaxVisible(const ListWindowState& st) {
    const float dropTopY  = kHeaderY - 0.004f;
    const float minBotY   = st.statBandY + st.statBandH + 0.008f;
    const float availH    = dropTopY - minBotY - kDropTopPad - kDropBotPad;
    const int32_t fitRows = static_cast<int32_t>(std::floor(availH / kDropRowStep));
    return std::clamp(fitRows, 1, kDropdownMaxVisible);
}

void SetWidgetTooltipSafe(RglWidget* wgt, const std::string& text) {
    if (!wgt) return;
    ScopedRglString s(text.c_str());
    wgt->setTooltipText(s.get(), false);
}

// ===========================================================================
// Native RGL Widget Factory & Medieval Skin Helpers
// ===========================================================================

RglWidget* CreateCleanText(RglContainerWidget* parent, const char* text,
                           float x, float y, float w, float h,
                           float fontH,
                           uint32_t colorArgb,
                           uint32_t textFlags,
                           float padX) {
    if (!g_gameBase || !parent) return nullptr;
    ScopedRglString empty("");
    using Fn = RglWidget*(*)(RglContainerWidget*, const RglString*, float, float, float, float);
    RglWidget* wgt = GamePtr<Fn>(rva::rglCreateTextWidget)(parent, &empty.get(), x, y, w, h);
    if (!wgt) return nullptr;

    const float aspect = GetAspectComp();
    wgt->setTextFlags(textFlags);
    wgt->setTextColor(colorArgb);
    wgt->setTextHighlightColor(colorArgb);
    wgt->setTextSize(RglVector2{fontH * aspect, fontH});
    wgt->setTextPosition(RglVector2{padX, CalcSingleLineTextY(h, fontH)});
    if (text && text[0] != '\0') {
        SetWidgetTextSafe(wgt, text);
    }
    return wgt;
}

namespace {

RglSimpleButtonWidget* AllocateCleanSimpleButton(RglContainerWidget* parent,
                                                 float x, float y, float w, float h,
                                                 float fontH) {
    if (!g_gameBase || !parent) return nullptr;
    ScopedRglString prop("");
    ScopedRglString empty("");
    using Fn = RglSimpleButtonWidget*(*)(RglContainerWidget*, const RglString*, const RglString*, float, float, float);
    RglSimpleButtonWidget* btn = GamePtr<Fn>(rva::rglCreateSimpleButtonWidget)(
        parent, &prop.get(), &empty.get(), x, y, fontH);
    if (!btn) return nullptr;

    btn->setPosition(RglVector2{x, y});
    btn->setUpperRight(RglVector2{w, h});
    for (int i = 0; i < 10; ++i) {
        if (i == 6) continue;
        btn->setMesh(i, nullptr);
        btn->meshesInUse()[i] = false;
    }
    return btn;
}

void FinalizeSimpleButtonText(RglSimpleButtonWidget* btn, const char* text,
                              float w, float h, float fontH,
                              uint32_t textColor, uint32_t textFlags) {
    const float aspect = GetAspectComp();
    btn->setTextFlags(textFlags);
    btn->setTextColor(textColor);
    btn->setTextHighlightColor(textColor);
    btn->setTextSize(RglVector2{fontH * aspect, fontH});
    btn->setTextPosition(RglVector2{0.0f, CalcSingleLineTextY(h, fontH)});
    if (text && text[0] != '\0') {
        SetWidgetTextSafe(btn, text);
    }
    btn->setUpperRight(RglVector2{w, h});
}

void ApplySlimScrollbarThumbVisual(SlimScrollbar& sb, uint32_t thumbCol) {
    if (!sb.thumb) return;
    if ((thumbCol & 0xFF000000U) == 0U) {
        sb.thumb->hide();
        sb.lastThumbColor = 0U;
        return;
    }
    auto makeRect = [&](float rw, float rh, uint32_t col) -> RglMesh* {
        return sb.useOverlayBucket ? CreateOverlaySolidRectMesh(rw, rh, col)
                                   : CreateSolidRectMesh(rw, rh, col);
    };
    if (std::fabs(sb.thumbH - sb.lastThumbH) > 0.0005f) {
        if (RglMesh* m = makeRect(sb.w, sb.thumbH, thumbCol)) {
            sb.thumb->setMesh(0, m);
            sb.thumb->meshesInUse()[0] = true;
        }
        sb.lastThumbH     = sb.thumbH;
        sb.lastThumbColor = thumbCol;
    } else if (thumbCol != sb.lastThumbColor) {
        if (RglMesh* m = sb.thumb->meshes()[0]) {
            SetMeshMaterialColor(m, thumbCol);
        } else if (RglMesh* mNew = makeRect(sb.w, sb.thumbH, thumbCol)) {
            sb.thumb->setMesh(0, mNew);
            sb.thumb->meshesInUse()[0] = true;
        }
        sb.lastThumbColor = thumbCol;
    }
    sb.thumb->setPosition(RglVector2{sb.x, sb.thumbY});
    sb.thumb->setUpperRight(RglVector2{sb.w, sb.thumbH});
    sb.thumb->show();
}

} // namespace

RglSimpleButtonWidget* CreateFlatButton(RglContainerWidget* parent, const char* text,
                                        float x, float y, float w, float h,
                                        float fontH,
                                        uint32_t normalFill,
                                        uint32_t hoverFill,
                                        uint32_t downFill,
                                        uint32_t borderArgb,
                                        uint32_t textColor,
                                        uint32_t textFlags) {
    RglSimpleButtonWidget* btn = AllocateCleanSimpleButton(parent, x, y, w, h, fontH);
    if (!btn) return nullptr;

    if ((normalFill & 0xFF000000U) != 0U) {
        if (RglMesh* m = CreateSolidRectMesh(w, h, normalFill)) {
            btn->setMesh(4, m);
            btn->meshesInUse()[4] = true;
        }
    }
    if ((downFill & 0xFF000000U) != 0U) {
        if (RglMesh* m = CreateSolidRectMesh(w, h, downFill)) {
            btn->setMesh(3, m);
            btn->meshesInUse()[3] = true;
        }
    }
    if ((hoverFill & 0xFF000000U) != 0U) {
        if (RglMesh* m = CreateSolidRectMesh(w, h, hoverFill)) {
            btn->setMesh(5, m);
            btn->meshesInUse()[5] = true;
        }
    }
    if ((borderArgb & 0xFF000000U) != 0U) {
        const float bH = 0.0018f;
        const float bW = bH * GetAspectComp();
        if (RglMesh* bm = CreateBorderFrameMesh(0.0f, 0.0f, w, h, bW, bH, borderArgb)) {
            btn->setMesh(7, bm);
            btn->meshesInUse()[7] = true;
        }
    }

    FinalizeSimpleButtonText(btn, text, w, h, fontH, textColor, textFlags);
    return btn;
}

RglSimpleButtonWidget* CreateInlineRowArrowButton(RglContainerWidget* parent,
                                                  float x, float y, float w, float h,
                                                  wse2_inv::assets::UiIcon icon,
                                                  float iconH,
                                                  uint32_t idleColor,
                                                  uint32_t hoverColor,
                                                  uint32_t downColor) {
    RglSimpleButtonWidget* btn = AllocateCleanSimpleButton(parent, x, y, w, h, 0.012f);
    if (!btn) return nullptr;

    const float iconW = iconH * GetAspectComp();
    const float ix    = (w - iconW) * 0.5f;
    const float iy    = (h - iconH) * 0.5f;

    if (RglMesh* m = CreateIconQuadMesh(icon, ix, iy, iconW, iconH, idleColor)) {
        btn->setMesh(4, m);
        btn->meshesInUse()[4] = true;
    }
    if (RglMesh* m = CreateIconQuadMesh(icon, ix, iy, iconW, iconH, hoverColor)) {
        btn->setMesh(5, m);
        btn->meshesInUse()[5] = true;
    }
    if (RglMesh* m = CreateIconQuadMesh(icon, ix, iy, iconW, iconH, downColor)) {
        btn->setMesh(3, m);
        btn->meshesInUse()[3] = true;
    }
    btn->setUpperRight(RglVector2{w, h});
    return btn;
}

// Layers circular icons (0=bottom-right pale highlight, 4/5/3=recessed dark circle well, 9=ring/stud).
void ApplyLockBadgeVisual(RglSimpleButtonWidget* btn, float btnW, float btnH, bool locked) {
    if (!btn) return;
    const float aspect = GetAspectComp();
    for (int i = 0; i < 10; ++i) {
        if (i == 6) continue;
        btn->setMesh(i, nullptr);
        btn->meshesInUse()[i] = false;
    }

    auto setCircleSlot = [&](int32_t slotIdx, wse2_inv::assets::UiIcon icon, float sizeH,
                             float offX, float offY, uint32_t col) {
        const float sizeW = sizeH * aspect;
        const float cx = (btnW - sizeW) * 0.5f + offX;
        const float cy = (btnH - sizeH) * 0.5f + offY;
        if (RglMesh* m = CreateIconQuadMesh(icon, cx, cy, sizeW, sizeH, col)) {
            btn->setMesh(slotIdx, m);
            btn->meshesInUse()[slotIdx] = true;
        }
    };

    constexpr float kWellH = 0.0118f;
    const float rimOffY = 0.0007f;
    const float rimOffX = rimOffY * aspect;
    setCircleSlot(0, wse2_inv::assets::UiIcon::LockCircleFilled, kWellH, rimOffX, -rimOffY, kColorLockWellHighlight);
    setCircleSlot(4, wse2_inv::assets::UiIcon::LockCircleFilled, kWellH, 0.0f, 0.0f, kColorLockWellIdle);
    setCircleSlot(5, wse2_inv::assets::UiIcon::LockCircleFilled, kWellH + 0.0006f, 0.0f, 0.0f, kColorLockWellHover);
    setCircleSlot(3, wse2_inv::assets::UiIcon::LockCircleFilled, kWellH, 0.0f, 0.0f, kColorLockWellDown);

    if (locked) {
        setCircleSlot(9, wse2_inv::assets::UiIcon::LockCircleFilled, 0.0088f, 0.0f, 0.0f, kColorLockedDot);
    } else {
        setCircleSlot(9, wse2_inv::assets::UiIcon::LockCircleEmpty, 0.0102f, 0.0f, 0.0f, kColorColHdrIdle);
    }
}

RglSimpleButtonWidget* CreateBeveledButton(RglContainerWidget* parent, const char* text,
                                           float x, float y, float w, float h,
                                           float fontH,
                                           uint32_t normalTint,
                                           uint32_t hoverTint,
                                           uint32_t downTint,
                                           uint32_t textColor,
                                           uint32_t textFlags) {
    RglSimpleButtonWidget* btn = AllocateCleanSimpleButton(parent, x, y, w, h, fontH);
    if (!btn) return nullptr;

    const float aspect  = GetAspectComp();
    const float borderH = std::clamp(h * 0.22f, 0.004f, 0.008f);

    if ((normalTint & 0xFF000000U) != 0U) {
        if (RglMesh* m = CreateSkinNineSliceMesh(wse2_inv::assets::kSkinBevelButton9Slice,
                                                 0.0f, 0.0f, w, h, borderH, aspect, normalTint, false)) {
            btn->setMesh(4, m);
            btn->meshesInUse()[4] = true;
        }
    }
    if ((downTint & 0xFF000000U) != 0U) {
        if (RglMesh* m = CreateSkinNineSliceMesh(wse2_inv::assets::kSkinBevelButton9Slice,
                                                 0.0f, 0.0f, w, h, borderH, aspect, downTint, false)) {
            btn->setMesh(3, m);
            btn->meshesInUse()[3] = true;
        }
    }
    if ((hoverTint & 0xFF000000U) != 0U) {
        if (RglMesh* m = CreateSkinNineSliceMesh(wse2_inv::assets::kSkinBevelButton9Slice,
                                                 0.0f, 0.0f, w, h, borderH, aspect, hoverTint, false)) {
            btn->setMesh(5, m);
            btn->meshesInUse()[5] = true;
        }
    }

    FinalizeSimpleButtonText(btn, text, w, h, fontH, textColor, textFlags);
    return btn;
}

void SetButtonIconOverlay(RglSimpleButtonWidget* btn, wse2_inv::assets::UiIcon icon,
                          float btnW, float btnH, float iconH, uint32_t argbColor,
                          float explicitX) {
    if (!btn) return;
    const float iconW = iconH * GetAspectComp();
    const float ix = (explicitX >= 0.0f) ? explicitX : ((btnW - iconW) * 0.5f);
    const float iy = (btnH - iconH) * 0.5f;
    if (RglMesh* m = CreateIconQuadMesh(icon, ix, iy, iconW, iconH, argbColor)) {
        btn->setMesh(9, m);
        btn->meshesInUse()[9] = true;
    }
}

void SetSortButtonDirectionIcon(RglSimpleButtonWidget* btn, bool active, bool asc,
                                uint32_t iconColor, float triH, float explicitX) {
    if (!btn) return;
    if (!active) {
        btn->setMesh(9, nullptr);
        btn->meshesInUse()[9] = false;
        return;
    }
    const RglVector2 ur = btn->upperRight();
    const float aspect = GetAspectComp();
    const float triW = triH * aspect;
    const float ix = (explicitX >= 0.0f)
        ? explicitX
        : std::max(0.002f, ur.x - triW - 0.0055f);
    const float iy = (ur.y - triH) * 0.5f;

    RglMesh* m = nullptr;
    if (asc) {
        // Rotate 180 deg around Z (det = +1) so backface culling stays satisfied.
        m = CreateIconQuadMesh(wse2_inv::assets::UiIcon::DropdownTriangle, 0.0f, 0.0f, triW, triH, iconColor);
        if (m) {
            ScaleMeshVerticesXY(m, -1.0f, -1.0f);
            TranslateAndUpdateMesh(m, ix + triW, iy + triH, 0.0f);
        }
    } else {
        m = CreateIconQuadMesh(wse2_inv::assets::UiIcon::DropdownTriangle, ix, iy, triW, triH, iconColor);
    }
    if (m) {
        btn->setMesh(9, m);
        btn->meshesInUse()[9] = true;
    }
}

void SetRowHitBtnMesh(RglSimpleButtonWidget* btn, int32_t slotIdx,
                      float glazeOffX, float glazeW, float h, uint32_t fillArgb) {
    if (!btn) return;
    if ((fillArgb & 0xFF000000U) == 0U) {
        btn->setMesh(slotIdx, nullptr);
        btn->meshesInUse()[slotIdx] = false;
        return;
    }
    if (RglMesh* m = CreateSolidRectMesh(glazeOffX, 0.0f, glazeW, h, fillArgb)) {
        btn->setMesh(slotIdx, m);
        btn->meshesInUse()[slotIdx] = true;
    }
}

void UpdateButtonSlotTintOrSolid(RglSimpleButtonWidget* btn, int32_t slotIdx, float w, float h, uint32_t fillArgb) {
    if (!btn) return;
    if ((fillArgb & 0xFF000000U) == 0U) {
        btn->setMesh(slotIdx, nullptr);
        btn->meshesInUse()[slotIdx] = false;
        return;
    }
    if (RglMesh* cur = btn->meshes()[slotIdx]) {
        SetMeshMaterialColor(cur, fillArgb);
        btn->meshesInUse()[slotIdx] = true;
    } else if (RglMesh* m = CreateSolidRectMesh(w, h, fillArgb)) {
        btn->setMesh(slotIdx, m);
        btn->meshesInUse()[slotIdx] = true;
    }
}

void ApplyButtonStateTints(RglSimpleButtonWidget* btn,
                           uint32_t normalTint, uint32_t hoverTint, uint32_t downTint) {
    if (!btn) return;
    const RglVector2 ur = btn->upperRight();
    UpdateButtonSlotTintOrSolid(btn, 4, ur.x, ur.y, normalTint);
    UpdateButtonSlotTintOrSolid(btn, 5, ur.x, ur.y, hoverTint);
    UpdateButtonSlotTintOrSolid(btn, 3, ur.x, ur.y, downTint);
}

RglWidget* CreateIconWidget(RglContainerWidget* parent, wse2_inv::assets::UiIcon icon,
                            float x, float y, float w, float h, uint32_t argbColor) {
    if (!g_gameBase || !parent) return nullptr;
    RglWidget* wgt = CreateCleanText(parent, "", x, y, w, h, h * 0.5f, argbColor);
    if (!wgt) return nullptr;
    if (RglMesh* m = CreateIconQuadMesh(icon, 0.0f, 0.0f, w, h, argbColor)) {
        wgt->setMesh(0, m);
        wgt->meshesInUse()[0] = true;
    }
    return wgt;
}

RglWidget* CreateParchmentFramedPanel(RglContainerWidget* parent,
                                      float x, float y, float w, float h, float zOffset,
                                      bool isBackdrop, float frameBorderH,
                                      uint32_t parchmentTint) {
    RglWidget* wgt = CreateCleanText(parent, "", x, y, w, h, 0.014f, kColorInkDark);
    if (!wgt) return nullptr;
    const float aspect = GetAspectComp();
    if (RglMesh* tile = CreateSkinTiledMesh(wse2_inv::assets::kSkinParchmentTile,
                                            0.0f, 0.0f, w, h, 0.14f * aspect, 0.14f, parchmentTint, isBackdrop)) {
        wgt->setMesh(0, tile);
        wgt->meshesInUse()[0] = true;
    }
    if (RglMesh* frame = CreateSkinNineSliceMesh(wse2_inv::assets::kSkinWoodFrame9Slice,
                                                 0.0f, 0.0f, w, h, frameBorderH, aspect, 0xFFFFFFFFU, /*isBackdrop=*/false)) {
        wgt->setMesh(1, frame);
        wgt->meshesInUse()[1] = true;
    }
    wgt->zOffset() = zOffset;
    return wgt;
}

RglWidget* CreateDarkWoodPanel(RglContainerWidget* parent,
                               float x, float y, float w, float h, float zOffset) {
    RglWidget* wgt = CreateCleanText(parent, "", x, y, w, h, 0.014f, kColorInkLight);
    if (!wgt) return nullptr;
    const float aspect = GetAspectComp();
    if (RglMesh* tile = CreateSkinTiledMesh(wse2_inv::assets::kSkinDarkWoodTile,
                                            0.0f, 0.0f, w, h, 0.12f * aspect, 0.12f, 0xFFFFFFFFU, /*isBackdrop=*/false)) {
        wgt->setMesh(0, tile);
        wgt->meshesInUse()[0] = true;
    }
    if (RglMesh* frame = CreateSkinNineSliceMesh(wse2_inv::assets::kSkinWoodFrame9Slice,
                                                 0.0f, 0.0f, w, h, 0.008f, aspect, 0xFFFFFFFFU, /*isBackdrop=*/false)) {
        wgt->setMesh(1, frame);
        wgt->meshesInUse()[1] = true;
    }
    wgt->zOffset() = zOffset;
    return wgt;
}

RglWidget* CreateSolidBarWidget(RglContainerWidget* parent,
                                float x, float y, float w, float h, float zOffset,
                                uint32_t fillArgb, bool useOverlayBucket) {
    RglWidget* wgt = CreateCleanText(parent, "", x, y, w, h, 0.010f, kColorInkDark);
    if (!wgt) return nullptr;
    RglMesh* m = useOverlayBucket ? CreateOverlaySolidRectMesh(w, h, fillArgb)
                                  : CreateSolidRectMesh(w, h, fillArgb);
    if (m) {
        wgt->setMesh(0, m);
        wgt->meshesInUse()[0] = true;
    }
    wgt->zOffset() = zOffset;
    return wgt;
}

void RebuildSolidFramedBoxMeshes(RglWidget* wgt, float w, float h,
                                 uint32_t fillArgb, uint32_t borderArgb,
                                 float borderH,
                                 uint32_t outerOutlineArgb,
                                 bool opaqueDepthWrite) {
    if (!wgt) return;
    const float aspect    = GetAspectComp();
    const bool  hasBorder = ((borderArgb & 0xFF000000U) != 0U) && borderH > 0.0f;
    const float bW        = hasBorder ? (borderH * aspect) : 0.0f;
    const float bH        = hasBorder ? borderH : 0.0f;

    if (opaqueDepthWrite) {
        // Inset opaque fill strictly inside the border to avoid Z-fighting; both write depth at zOffset (bucket 9).
        const float fx = hasBorder ? bW : 0.0f;
        const float fy = hasBorder ? bH : 0.0f;
        const float fw = std::max(0.0f, w - 2.0f * fx);
        const float fh = std::max(0.0f, h - 2.0f * fy);
        if (RglMesh* fill = CreateOpaqueDepthRectMesh(fx, fy, fw, fh, fillArgb)) {
            wgt->setMesh(0, fill);
            wgt->meshesInUse()[0] = true;
        }
        if (hasBorder) {
            if (RglMesh* brd = CreateOpaqueDepthBorderFrameMesh(0.0f, 0.0f, w, h, bW, bH, borderArgb)) {
                wgt->setMesh(1, brd);
                wgt->meshesInUse()[1] = true;
            }
        } else {
            wgt->setMesh(1, nullptr);
            wgt->meshesInUse()[1] = false;
        }
        if ((outerOutlineArgb & 0xFF000000U) != 0U) {
            const float oH = 0.0012f;
            const float oW = oH * aspect;
            if (RglMesh* out = CreateOpaqueDepthBorderFrameMesh(-oW, -oH, w + 2.0f * oW, h + 2.0f * oH, oW, oH, outerOutlineArgb)) {
                wgt->setMesh(2, out);
                wgt->meshesInUse()[2] = true;
            }
        } else {
            wgt->setMesh(2, nullptr);
            wgt->meshesInUse()[2] = false;
        }
    } else {
        if (RglMesh* fill = CreateSolidRectMesh(w, h, fillArgb)) {
            wgt->setMesh(0, fill);
            wgt->meshesInUse()[0] = true;
        }
        if (hasBorder) {
            if (RglMesh* brd = CreateBorderFrameMesh(0.0f, 0.0f, w, h, bW, bH, borderArgb)) {
                wgt->setMesh(1, brd);
                wgt->meshesInUse()[1] = true;
            }
        } else {
            wgt->setMesh(1, nullptr);
            wgt->meshesInUse()[1] = false;
        }
        if ((outerOutlineArgb & 0xFF000000U) != 0U) {
            const float oH = 0.0012f;
            const float oW = oH * aspect;
            if (RglMesh* out = CreateBorderFrameMesh(-oW, -oH, w + 2.0f * oW, h + 2.0f * oH, oW, oH, outerOutlineArgb)) {
                wgt->setMesh(2, out);
                wgt->meshesInUse()[2] = true;
            }
        } else {
            wgt->setMesh(2, nullptr);
            wgt->meshesInUse()[2] = false;
        }
    }
}

RglWidget* CreateSolidFramedBox(RglContainerWidget* parent,
                                float x, float y, float w, float h, float zOffset,
                                uint32_t fillArgb, uint32_t borderArgb,
                                float borderH,
                                uint32_t outerOutlineArgb,
                                bool opaqueDepthWrite) {
    RglWidget* wgt = CreateCleanText(parent, "", x, y, w, h, 0.012f, kColorInkDark);
    if (!wgt) return nullptr;
    RebuildSolidFramedBoxMeshes(wgt, w, h, fillArgb, borderArgb, borderH, outerOutlineArgb, opaqueDepthWrite);
    wgt->zOffset() = zOffset;
    return wgt;
}

RglTextBoxWidget* CreateCleanTextBox(RglContainerWidget* parent, const char* initText,
                                     float x, float y, float w, float h,
                                     float fontH, float textPadX,
                                     bool numeric) {
    if (!g_gameBase || !parent) return nullptr;
    ScopedRglString prop("");
    ScopedRglString init(initText ? initText : "");
    using CreateFn = RglTextBoxWidget*(*)(
        RglContainerWidget*, const RglString*, const RglString*,
        float, float, float, float, uint32_t);
    RglTextBoxWidget* box = GamePtr<CreateFn>(rva::rglCreateSimpleTextBoxWidget)(
        parent, &prop.get(), &init.get(), x, y, w, fontH, kTextFlagLeftAlign | kTextFlagSingleLine);
    if (!box) return nullptr;

    using SetWidthFn = void(*)(RglTextBoxWidget*, float);
    GamePtr<SetWidthFn>(rva::rglSimpleTextBox_setWidth)(box, w);

    box->focused()     = false;
    box->mouseInside() = false;
    box->isNumeric()   = numeric;

    const float aspect = GetAspectComp();
    box->setPosition(RglVector2{x, y});
    box->setUpperRight(RglVector2{w, h});

    for (int i = 0; i < 6; ++i) {
        box->setMesh(i, nullptr);
        box->meshesInUse()[i] = false;
    }
    if (RglMesh* bg = CreateSolidRectMesh(w, h, kColorInputBg)) {
        box->setMesh(0, bg);
        box->meshesInUse()[0] = true;
    }
    const float bH = 0.0018f;
    if (RglMesh* brd = CreateBorderFrameMesh(0.0f, 0.0f, w, h, bH * aspect, bH, kColorInputBorder)) {
        box->setMesh(1, brd);
        box->meshesInUse()[1] = true;
    }

    box->setTextFlags(kTextFlagLeftAlign | kTextFlagSingleLine);
    box->setTextColor(kColorInkDark);
    box->setTextHighlightColor(kColorInkDark);
    box->setTextSize(RglVector2{fontH * aspect, fontH});
    box->setTextPosition(RglVector2{textPadX, CalcSingleLineTextY(h, fontH)});
    SetWidgetTextSafe(box, initText ? initText : "");
    box->setUpperRight(RglVector2{w, h});
    return box;
}

RglSliderWidget* CreateNativeSlider(RglContainerWidget* parent, float x, float y, float scale) {
    if (!g_gameBase || !parent) return nullptr;
    using Fn = RglSliderWidget*(*)(RglContainerWidget*, float, float, float);
    return GamePtr<Fn>(rva::rglCreateHorizontalSliderWidget)(parent, x, y, scale);
}

// ===========================================================================
// Native Message Dialogs
// ===========================================================================

void ShowNativeMessageOkDialog(const std::string& bodyText) {
    if (!g_gameBase) return;
    void* msgWin = *GamePtr<void**>(rva::g_gameScreen);
    if (!msgWin) return;
    ScopedRglString title("");
    ScopedRglString body(bodyText.c_str());
    using SetMsgFn = void(*)(void*, const RglString*, const RglString*);
    GamePtr<SetMsgFn>(rva::mbMessageWindow_setMessage)(msgWin, &title.get(), &body.get());
    using OpenWinFn = void(*)(void*, int32_t);
    GamePtr<OpenWinFn>(rva::mbGameScreen_openWindow)(GamePtr<void*>(rva::g_gameScreen), 0);
}

namespace {

void ShowNativeQuestionDialog(const std::string& msgBody,
                              const std::string& btn0,
                              const std::string& btn1,
                              int32_t& outResult) {
    if (!g_gameBase) return;
    void* msgWin = *GamePtr<void**>(rva::g_gameScreen);
    if (!msgWin) return;

    outResult = -1;
    ScopedRglString rBody(msgBody.c_str());
    ScopedRglString rBtn0(btn0.c_str());
    ScopedRglString rBtn1(btn1.c_str());
    using SetQuestionFn = void(*)(void*, const RglString*, const RglString*, const RglString*, int32_t*);
    GamePtr<SetQuestionFn>(rva::mbMessageWindow_setQuestion)(
        msgWin, &rBody.get(), &rBtn0.get(), &rBtn1.get(), &outResult);
    *reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(msgWin) + 0x08) = 2;

    using OpenWinFn = void(*)(void*, int32_t);
    GamePtr<OpenWinFn>(rva::mbGameScreen_openWindow)(GamePtr<void*>(rva::g_gameScreen), 0);
}

} // namespace

void ShowNativeMerchantCantAffordDialog(MbInventoryWindow* win, const MbTroop* merchant, int32_t net) {
    if (!g_gameBase || !win || !merchant) return;

    const std::string merchantName = GetTroopDisplayName(merchant);
    const std::string needStr = FormatCurrencyNative(net);
    const std::string haveStr = FormatCurrencyNative(merchant->gold());
    const std::string msgBody = FormatLoc3Str(
        "ui_merchant_cant_afford_value",
        "%s cannot afford %s. He can only pay %s.",
        merchantName.c_str(), needStr.c_str(), haveStr.c_str());
    const std::string btn0 = LocText("ui_merchant_pay_whatever", "That's fine, pay whatever you have.");
    const std::string btn1 = LocText("ui_merchant_think_of_something_else", "Let me think of something else.");

    ShowNativeQuestionDialog(msgBody, btn0, btn1, win->notEnoughMoneyResult());
}

void ShowNativeDiscardConfirmDialog(MbInventoryWindow* win, int32_t itemCount) {
    if (!g_gameBase || !win || itemCount <= 0) return;

    // Exact parity with mbInventoryWindow::frameMove (0x14010b2bf..0x14010b48f):
    // ui_dumping_value_item (count == 1) / ui_dumping_value_items (count > 1), ui_yes (0), ui_no (1).
    const std::string msgBody = (itemCount == 1)
        ? FormatLoc1Int("ui_dumping_value_item", "Are you sure you want to discard %d item?", itemCount)
        : FormatLoc1Int("ui_dumping_value_items", "Are you sure you want to discard %d items?", itemCount);
    const std::string btnYes = LocText("ui_yes", "Yes");
    const std::string btnNo  = LocText("ui_no", "No");

    ShowNativeQuestionDialog(msgBody, btnYes, btnNo, win->dumpQuestionResult());
}

// ===========================================================================
// Self-Drawn Slim Scrollbar (Bucket 14 Overlay or Standard Bucket 13)
// ===========================================================================

bool IsCursorOnSlimScrollbar(const SlimScrollbar& sb, const RglVector2& cursor) {
    if (!sb.visible) return false;
    if (sb.hitW > 0.0f) {
        return IsPointInRect(cursor, sb.hitX, sb.y, sb.hitW, sb.h);
    }
    constexpr float kHitPadX = 0.004f;
    return IsPointInRect(cursor, sb.x - kHitPadX, sb.y, sb.w + 2.0f * kHitPadX, sb.h);
}

SlimScrollbar CreateSlimScrollbar(RglContainerWidget* parent,
                                  float x, float y, float w, float h, float zOffset,
                                  uint32_t trackColor, uint32_t thumbIdleColor,
                                  float hitX, float hitW,
                                  bool useOverlayBucket) {
    SlimScrollbar sb{};
    sb.x                = x;
    sb.y                = y;
    sb.w                = w;
    sb.h                = h;
    sb.hitX             = hitX;
    sb.hitW             = hitW;
    sb.useOverlayBucket = useOverlayBucket;
    sb.track = CreateSolidBarWidget(parent, x, y, w, h, zOffset, trackColor, useOverlayBucket);
    sb.thumb = CreateSolidBarWidget(parent, x, y, w, std::min(h, 0.040f), zOffset, thumbIdleColor, useOverlayBucket);
    if (sb.track) {
        sb.lastTrackH = h;
        sb.track->hide();
    }
    if (sb.thumb) {
        sb.thumb->hide();
    }
    return sb;
}

void SyncSlimScrollbar(SlimScrollbar& sb,
                       float x, float y, float w, float h,
                       int32_t scrollTop, int32_t visibleCount, int32_t totalCount,
                       bool forceHide,
                       uint32_t trackColor, uint32_t thumbIdleColor, uint32_t thumbHiColor,
                       const RglVector2& cursor) {
    if (forceHide || totalCount <= visibleCount || visibleCount <= 0 || h <= 0.0005f) {
        if (sb.track) sb.track->hide();
        if (sb.thumb) sb.thumb->hide();
        sb.visible        = false;
        sb.dragging       = false;
        sb.lastThumbColor = 0U;
        return;
    }

    sb.x       = x;
    sb.y       = y;
    sb.w       = w;
    sb.h       = h;
    sb.visible = true;

    if (sb.track) {
        if ((trackColor & 0xFF000000U) == 0U) {
            sb.track->hide();
        } else {
            if (std::fabs(h - sb.lastTrackH) > 0.0005f) {
                RglMesh* m = sb.useOverlayBucket ? CreateOverlaySolidRectMesh(w, h, trackColor)
                                                 : CreateSolidRectMesh(w, h, trackColor);
                if (m) {
                    sb.track->setMesh(0, m);
                    sb.track->meshesInUse()[0] = true;
                }
                sb.lastTrackH = h;
            }
            sb.track->setPosition(RglVector2{x, y});
            sb.track->setUpperRight(RglVector2{w, h});
            sb.track->show();
        }
    }

    const float ratio       = std::clamp(static_cast<float>(visibleCount) / static_cast<float>(totalCount), 0.10f, 1.0f);
    const float thumbH      = std::clamp(h * ratio, std::min(0.024f, h), h);
    const int32_t maxScroll = std::max(1, totalCount - visibleCount);
    const float norm        = std::clamp(static_cast<float>(scrollTop) / static_cast<float>(maxScroll), 0.0f, 1.0f);
    const float thumbY      = y + (h - thumbH) * (1.0f - norm);

    sb.thumbH = thumbH;
    sb.thumbY = thumbY;

    const bool hovered      = IsCursorOnSlimScrollbar(sb, cursor);
    const uint32_t thumbCol = (sb.dragging || hovered) ? thumbHiColor : thumbIdleColor;
    ApplySlimScrollbarThumbVisual(sb, thumbCol);
}

bool ProcessSlimScrollbarInput(SlimScrollbar& sb,
                               const RglInputManager* input,
                               const RglVector2& cursor,
                               int32_t& scrollTop,
                               int32_t maxScroll,
                               uint32_t thumbIdleColor,
                               uint32_t thumbHiColor,
                               bool& outConsumedPointer,
                               bool allowInteract) {
    outConsumedPointer = false;
    if (!sb.visible || maxScroll <= 0 || !input) {
        sb.dragging = false;
        return false;
    }

    const bool wasDragging = sb.dragging;
    const bool onTrack     = allowInteract && IsCursorOnSlimScrollbar(sb, cursor);
    bool scrollChanged     = false;

    if (!sb.dragging && onTrack && input->keyClicked(kKeyLmb)) {
        const bool onThumb = (cursor.y >= sb.thumbY && cursor.y <= sb.thumbY + sb.thumbH);
        sb.dragGrabOffsetY = onThumb ? (cursor.y - sb.thumbY) : (sb.thumbH * 0.5f);
        sb.dragging = true;
    }

    if (sb.dragging) {
        if (!input->keyDown(kKeyLmb)) {
            sb.dragging = false;
        } else {
            const float travel = std::max(0.0001f, sb.h - sb.thumbH);
            const float desiredThumbY = std::clamp(cursor.y - sb.dragGrabOffsetY, sb.y, sb.y + sb.h - sb.thumbH);
            const float norm = std::clamp(1.0f - (desiredThumbY - sb.y) / travel, 0.0f, 1.0f);
            const int32_t newScroll = std::clamp(
                static_cast<int32_t>(std::lround(norm * static_cast<float>(maxScroll))),
                0, maxScroll);
            if (newScroll != scrollTop) {
                scrollTop = newScroll;
                scrollChanged = true;
            }
        }
    }

    outConsumedPointer = wasDragging || sb.dragging || onTrack;
    const uint32_t thumbCol = (sb.dragging || onTrack) ? thumbHiColor : thumbIdleColor;
    ApplySlimScrollbarThumbVisual(sb, thumbCol);
    return scrollChanged;
}

} // namespace wse2inv::list_ui
