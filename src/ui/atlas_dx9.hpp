#pragma once

#include <cstdint>

#include "core/common.hpp"
#include "ui_icons_defs.hpp"
#include "ui_skin_defs.hpp"

namespace wse2inv {

using wse2_inv::assets::UiSkinRegion;

// DX9 / D3D9Ex embedded icon & skin atlas manager
bool     InstallAtlasDeviceHooks();
bool     EnsureIconAtlasReady();
bool     EnsureSkinAtlasReady();
void     ReleaseIconAtlasD3DTexture();
RglMesh* CreateIconQuadMesh(wse2_inv::assets::UiIcon icon, float width, float height, uint32_t argbColor);
RglMesh* CreateIconQuadMesh(wse2_inv::assets::UiIcon icon, float x, float y, float width, float height, uint32_t argbColor);
RglMesh* CreateSolidRectMesh(float width, float height, uint32_t argbColor);
RglMesh* CreateSolidRectMesh(float x, float y, float width, float height, uint32_t argbColor);
RglMesh* CreateOverlaySolidRectMesh(float width, float height, uint32_t argbColor);
RglMesh* CreateOverlaySolidRectMesh(float x, float y, float width, float height, uint32_t argbColor);
RglMesh* CreateOpaqueDepthRectMesh(float x, float y, float width, float height, uint32_t argbColor);
RglMesh* CreateBorderFrameMesh(float x, float y, float width, float height, float borderW, float borderH, uint32_t argbColor);
RglMesh* CreateOpaqueDepthBorderFrameMesh(float x, float y, float width, float height, float borderW, float borderH, uint32_t argbColor);
RglMesh* CreateSkinQuadMesh(UiSkinRegion region, float x, float y, float w, float h, uint32_t argbTint = 0xFFFFFFFFU, bool isBackdrop = false);
RglMesh* CreateSkinSlotWellQuadMesh(float x, float y, float w, float h, uint32_t argbTint = 0xFFFFFFFFU);
RglMesh* CreateSkinTiledMesh(UiSkinRegion region, float x, float y, float w, float h, float tileWorldW, float tileWorldH, uint32_t argbTint = 0xFFFFFFFFU, bool isBackdrop = false);
RglMesh* CreateSkinNineSliceMesh(UiSkinRegion region, float x, float y, float w, float h, float borderH, float aspectComp, uint32_t argbTint = 0xFFFFFFFFU, bool isBackdrop = false);
void     SetMeshMaterialColor(RglMesh* mesh, uint32_t argbColor);

} // namespace wse2inv
