#include "ui/atlas_dx9.hpp"
#include "ui/rgl_utils.hpp"
#include "core/hook.hpp"
#include "ui_icons_atlas.hpp"
#include "ui_skin_atlas.hpp"

#include <cstring>
#include <string>

namespace wse2inv {

// ===========================================================================
// DX9 / Direct3D9Ex Embedded Icon Atlas Loader & Device Recovery
// ===========================================================================

namespace {

// Minimal COM IUnknown layout for IDirect3DTexture9::Release()
struct MinimalComObj {
    void** vtbl;
    ULONG Release() {
        using Fn = ULONG(WINAPI*)(void*);
        return reinterpret_cast<Fn>(vtbl[2])(this);
    }
};

// D3DXCreateTextureFromFileInMemoryEx signature (stdcall on Win32, unified __fastcall on Win64)
using D3DXCreateTexFromMemExFn = HRESULT(WINAPI*)(
    void*        pDevice,
    const void*  pSrcData,
    UINT         SrcDataSize,
    UINT         Width,
    UINT         Height,
    UINT         MipLevels,
    DWORD        Usage,
    DWORD        Format,
    DWORD        Pool,
    DWORD        Filter,
    DWORD        MipFilter,
    DWORD        ColorKey,
    void*        pSrcInfo,
    void*        pPalette,
    void**       ppTexture);

constexpr DWORD kD3dPoolDefault   = 0;
constexpr DWORD kD3dPoolManaged   = 1;
constexpr DWORD kD3dFmtA8R8G8B8   = 21;
constexpr DWORD kD3dxFilterNone   = 1;

RglTexture*  g_atlasRglTexture      = nullptr;
RglTexture*  g_skinRglTexture       = nullptr;
RglMaterial* g_atlasMaterial        = nullptr; // render_order = 6, blend (bucket 18: foreground icons)
RglMaterial* g_panelMaterial        = nullptr; // render_order = 1, blend (bucket 13: translucent panels/borders)
RglMaterial* g_overlayPanelMaterial = nullptr; // render_order = 2, blend (bucket 14: overlays above wood frames, below text/icons)
RglMaterial* g_opaquePopupMaterial  = nullptr; // render_order = 1, opaque, depth-write (bucket 9: hardware-occluding popups)
RglMaterial* g_skinBackdropMaterial = nullptr; // render_order = 12, opaque, no-depth-write (bucket 4: backdrop & char alcove)
RglMaterial* g_skinSlotWellMaterial = nullptr; // render_order = 13, opaque, no-depth-write (bucket 5: item slot wells)
RglMaterial* g_skinPanelMaterial    = nullptr; // render_order = 1, blend (bucket 13: frames/buttons)
bool         g_deviceHooksDone      = false;

using DeviceLifecycleFn = void(*)(void* d3dApp);
DeviceLifecycleFn g_origDeleteDeviceObjects  = nullptr;
DeviceLifecycleFn g_origRestoreDeviceObjects = nullptr;
DeviceLifecycleFn g_origReset3DEnvironment   = nullptr;

constexpr uintptr_t kD3dAppObjectsRestoredOffset = 0xcf; // CD3DApplication::m_bDeviceObjectsRestored

// Helper offsets inside verified 0x120B rglTexture & 0x278B rglMaterial
inline void** TexArraySlot(RglTexture* tex) {
    return *reinterpret_cast<void***>(reinterpret_cast<uint8_t*>(tex) + 0x88);
}

void UploadDdsIntoRglTexture(RglTexture* tex, const uint8_t* ddsData, size_t ddsSize,
                             int width, int height, const char* tag) {
    if (!g_gameBase || !tex || !ddsData || ddsSize == 0) return;

    uint8_t* gc = GamePtr<uint8_t*>(rva::g_graphicsContext);
    void* d3dDev = *reinterpret_cast<void**>(gc + 0x08);
    const bool isEx = (*reinterpret_cast<uint8_t*>(gc + 0x11) != 0);
    if (!d3dDev) return;

    auto createTexFn = *GamePtr<D3DXCreateTexFromMemExFn*>(rva::imp_D3DXCreateTextureFromMemEx);
    if (!createTexFn) {
        LogWarn("atlas_dx9: __imp_D3DXCreateTextureFromFileInMemoryEx is null");
        return;
    }

    void** arr = TexArraySlot(tex);
    if (arr && arr[0]) {
        reinterpret_cast<MinimalComObj*>(arr[0])->Release();
        arr[0] = nullptr;
    }

    void* d3dTex = nullptr;
    const DWORD pool = isEx ? kD3dPoolDefault : kD3dPoolManaged;
    const HRESULT hr = createTexFn(
        d3dDev,
        ddsData,
        static_cast<UINT>(ddsSize),
        static_cast<UINT>(width),
        static_cast<UINT>(height),
        1,
        0,
        kD3dFmtA8R8G8B8,
        pool,
        kD3dxFilterNone,
        kD3dxFilterNone,
        0,
        nullptr,
        nullptr,
        &d3dTex);

    if (FAILED(hr) || !d3dTex) {
        LogWarn("atlas_dx9: %s D3DXCreateTextureFromFileInMemoryEx failed (hr=0x%08lx, isEx=%d)",
                tag, static_cast<unsigned long>(hr), isEx ? 1 : 0);
        *reinterpret_cast<uint8_t*>(reinterpret_cast<uint8_t*>(tex) + 0x60) = 0;
        return;
    }

    if (!arr) {
        arr = static_cast<void**>(EngineNewArray(sizeof(void*)));
        *reinterpret_cast<void***>(reinterpret_cast<uint8_t*>(tex) + 0x88) = arr;
    }
    if (!arr) {
        reinterpret_cast<MinimalComObj*>(d3dTex)->Release();
        *reinterpret_cast<uint8_t*>(reinterpret_cast<uint8_t*>(tex) + 0x60) = 0;
        LogWarn("atlas_dx9: %s EngineNewArray failed for m_textures", tag);
        return;
    }
    arr[0] = d3dTex;
    *reinterpret_cast<uint8_t*>(reinterpret_cast<uint8_t*>(tex) + 0x60)  = 1; // m_valid = true
    *reinterpret_cast<uint8_t*>(reinterpret_cast<uint8_t*>(tex) + 0x114) = isEx ? 0 : 1; // m_managed
}

void UploadAtlasIntoRglTexture(RglTexture* tex) {
    UploadDdsIntoRglTexture(tex,
                            wse2_inv::assets::kUiIconsAtlasDds,
                            wse2_inv::assets::kUiIconsAtlasDdsSize,
                            wse2_inv::assets::kIconAtlasWidth,
                            wse2_inv::assets::kIconAtlasHeight,
                            "icons");
}

void UploadSkinIntoRglTexture(RglTexture* tex) {
    UploadDdsIntoRglTexture(tex,
                            wse2_inv::assets::kUiSkinAtlasDds,
                            wse2_inv::assets::kUiSkinAtlasDdsSize,
                            wse2_inv::assets::kUiSkinAtlasWidth,
                            wse2_inv::assets::kUiSkinAtlasHeight,
                            "skin");
}

RglTexture* CreateEmbeddedRglTexture(int width, int height) {
    auto* rawTex = static_cast<uint8_t*>(EngineNew(0x120));
    if (!rawTex) return nullptr;
    using TexCtorFn = RglTexture*(*)(void*);
    RglTexture* tex = GamePtr<TexCtorFn>(rva::rglTexture_ctor)(rawTex);

    // Verified rglTexture offsets from phase2_rgl_abi_guide.md
    *reinterpret_cast<uint32_t*>(rawTex + 0x58) = 0; // m_flags = 0 (bit28 onDemand = 0)
    *reinterpret_cast<int32_t*>(rawTex + 0x64)  = 0; // m_type = 0
    *reinterpret_cast<int32_t*>(rawTex + 0x68)  = 1; // m_numFrames = 1
    *reinterpret_cast<int32_t*>(rawTex + 0x6c)  = width;
    *reinterpret_cast<int32_t*>(rawTex + 0x70)  = height;
    return tex;
}

void ReleaseRglTextureD3D(RglTexture* tex) {
    if (!tex) return;
    void** arr = TexArraySlot(tex);
    if (arr && arr[0]) {
        reinterpret_cast<MinimalComObj*>(arr[0])->Release();
        arr[0] = nullptr;
    }
    *reinterpret_cast<uint8_t*>(reinterpret_cast<uint8_t*>(tex) + 0x60) = 0; // m_valid = false
}

inline void BindMaterialTexture(RglMaterial* mat, RglTexture* tex) {
    if (mat) {
        *reinterpret_cast<RglTexture**>(reinterpret_cast<uint8_t*>(mat) + 0x238) = tex;
    }
}

bool IsSuitableUiShader(void* resMgr, const RglString* name) {
    if (!resMgr || !name || name->c_str()[0] == '\0') return false;
    using TryGetShaderFn = void*(*)(void*, const RglString*);
    using IsSuitableFn   = bool(*)(const void*);
    auto* shader = reinterpret_cast<uint8_t*>(
        GamePtr<TryGetShaderFn>(rva::rglResMgr_tryGetShader)(resMgr, name));
    if (!shader) return false;
    const uint32_t shaderFlags = *reinterpret_cast<const uint32_t*>(shader + 0x58);
    if ((shaderFlags & 0x80000000U) != 0) return false; // skip skinned shaders
    if (*reinterpret_cast<void* const*>(shader + 0x190) == nullptr) return false; // m_technique
    return GamePtr<IsSuitableFn>(rva::rglShader_isSuitable)(shader);
}

// Scans g_resourceManager.m_shaders for a suitable, non-skinned shader bound to techniqueName.
const RglString* FindShaderNameByTechnique(void* resMgr, const char* techniqueName) {
    if (!resMgr || !techniqueName || techniqueName[0] == '\0') return nullptr;

    auto* rmRaw = reinterpret_cast<uint8_t*>(resMgr);
    auto** begin = *reinterpret_cast<uint8_t***>(rmRaw + 0x4a0); // m_shaders.begin
    auto** end   = *reinterpret_cast<uint8_t***>(rmRaw + 0x4a8); // m_shaders.end
    if (!begin || end <= begin) return nullptr;

    using IsSuitableFn   = bool(*)(const void*);
    using TryGetShaderFn = void*(*)(void*, const RglString*);
    auto isSuitableFn   = GamePtr<IsSuitableFn>(rva::rglShader_isSuitable);
    auto tryGetShaderFn = GamePtr<TryGetShaderFn>(rva::rglResMgr_tryGetShader);

    for (uint8_t** it = begin; it < end; ++it) {
        uint8_t* shader = *it;
        if (!shader) continue;

        const uint32_t shaderFlags = *reinterpret_cast<const uint32_t*>(shader + 0x58);
        if ((shaderFlags & 0x80000000U) != 0) continue; // skip skinned shaders
        if (*reinterpret_cast<void* const*>(shader + 0x190) == nullptr) continue; // m_technique
        if (!isSuitableFn(shader)) continue;

        const auto* tech = reinterpret_cast<const RglString*>(shader + 0x148); // m_techniqueName
        if (std::strcmp(tech->c_str(), techniqueName) != 0) continue;

        const auto* name = reinterpret_cast<const RglString*>(shader + 0x08); // rglResource::m_name
        if (name->c_str()[0] == '\0') continue;

        if (tryGetShaderFn(resMgr, name) == shader) {
            return name;
        }
    }
    return nullptr;
}

std::string ResolveSkinShaderName(void* resMgr, const RglString* fontShaderName) {
    // Prefer exact unlit full-RGBA "no_shading" (vs_font_compiled_2_0 + MeshTextureSampler s9, no gamma shift).
    if (const RglString* name = FindShaderNameByTechnique(resMgr, "no_shading")) {
        return std::string(name->c_str());
    }

    const char* fontShaderCStr = fontShaderName ? fontShaderName->c_str() : "";
    {
        ScopedRglString invName("inventory_window_b");
        using TryGetMeshFn = RglMesh*(*)(void*, const RglString*);
        if (RglMesh* invMesh = GamePtr<TryGetMeshFn>(rva::rglResMgr_tryGetMesh)(resMgr, &invName.get())) {
            RglMaterial* invMat = *reinterpret_cast<RglMaterial**>(reinterpret_cast<uint8_t*>(invMesh) + 0xb0);
            if (invMat) {
                const auto* sName = reinterpret_cast<const RglString*>(reinterpret_cast<uint8_t*>(invMat) + 0x68);
                if (std::strcmp(sName->c_str(), fontShaderCStr) != 0 && IsSuitableUiShader(resMgr, sName)) {
                    return std::string(sName->c_str());
                }
            }
        }
        using TryGetMatFn = RglMaterial*(*)(void*, const RglString*);
        if (RglMaterial* invMat = GamePtr<TryGetMatFn>(rva::rglResMgr_tryGetMaterial)(resMgr, &invName.get())) {
            const auto* sName = reinterpret_cast<const RglString*>(reinterpret_cast<uint8_t*>(invMat) + 0x68);
            if (std::strcmp(sName->c_str(), fontShaderCStr) != 0 && IsSuitableUiShader(resMgr, sName)) {
                return std::string(sName->c_str());
            }
        }
    }

    if (const RglString* name = FindShaderNameByTechnique(resMgr, "simple_shading")) {
        return std::string(name->c_str());
    }
    {
        ScopedRglString simpleName("simple_shader");
        using TryGetShaderFn = void*(*)(void*, const RglString*);
        if (GamePtr<TryGetShaderFn>(rva::rglResMgr_tryGetShader)(resMgr, &simpleName.get()) != nullptr) {
            return "simple_shader";
        }
    }
    return "def_shader";
}

RglMaterial* CreateDynamicMaterial(void* resMgr, const char* name, const RglString* shaderName,
                                   uint32_t flags, RglTexture* tex) {
    ScopedRglString matName(name);
    using GetDynMatFn = RglMaterial*(*)(void*, const RglString*, const RglString*, uint32_t);
    RglMaterial* mat = GamePtr<GetDynMatFn>(rva::rglResMgr_getDynamicMaterial)(
        resMgr, &matName.get(), shaderName, flags);
    if (!mat) return nullptr;

    auto* matRaw = reinterpret_cast<uint8_t*>(mat);
    *reinterpret_cast<uint32_t*>(matRaw + 0x58) = flags;
    BindMaterialTexture(mat, tex);
    return mat;
}

void RebuildAtlasTextures() {
    if (g_atlasRglTexture) {
        UploadAtlasIntoRglTexture(g_atlasRglTexture);
        BindMaterialTexture(g_atlasMaterial, g_atlasRglTexture);
        BindMaterialTexture(g_panelMaterial, g_atlasRglTexture);
        BindMaterialTexture(g_overlayPanelMaterial, g_atlasRglTexture);
        BindMaterialTexture(g_opaquePopupMaterial, g_atlasRglTexture);
    }
    if (g_skinRglTexture) {
        UploadSkinIntoRglTexture(g_skinRglTexture);
        BindMaterialTexture(g_skinBackdropMaterial, g_skinRglTexture);
        BindMaterialTexture(g_skinSlotWellMaterial, g_skinRglTexture);
        BindMaterialTexture(g_skinPanelMaterial, g_skinRglTexture);
    }
}

void HookDeleteDeviceObjects(void* d3dApp) {
    ReleaseIconAtlasD3DTexture();
    if (g_origDeleteDeviceObjects) {
        g_origDeleteDeviceObjects(d3dApp);
    }
}

void HookRestoreDeviceObjects(void* d3dApp) {
    if (g_origRestoreDeviceObjects) {
        g_origRestoreDeviceObjects(d3dApp);
    }
    RebuildAtlasTextures();
}

void HookReset3DEnvironment(void* d3dApp) {
    ReleaseIconAtlasD3DTexture();
    if (g_origReset3DEnvironment) {
        g_origReset3DEnvironment(d3dApp);
    }
    if (d3dApp && *reinterpret_cast<const uint8_t*>(
            static_cast<const uint8_t*>(d3dApp) + kD3dAppObjectsRestoredOffset) != 0) {
        RebuildAtlasTextures();
    }
}

} // namespace

bool InstallAtlasDeviceHooks() {
    if (g_deviceHooksDone) return true;
    const bool okDel = InstallHookT(
        "CD3DApplication::DeleteDeviceObjects",
        rva::CD3DApplication_DeleteDeviceObjects,
        prolog::CD3DApplication_DeleteDeviceObjects,
        sizeof(prolog::CD3DApplication_DeleteDeviceObjects),
        &HookDeleteDeviceObjects,
        &g_origDeleteDeviceObjects);
    const bool okRes = InstallHookT(
        "CD3DApplication::RestoreDeviceObjects",
        rva::CD3DApplication_RestoreDeviceObjects,
        prolog::CD3DApplication_RestoreDeviceObjects,
        sizeof(prolog::CD3DApplication_RestoreDeviceObjects),
        &HookRestoreDeviceObjects,
        &g_origRestoreDeviceObjects);
    const bool okReset = InstallHookT(
        "CD3DApplication::Reset3DEnvironment",
        rva::CD3DApplication_Reset3DEnvironment,
        prolog::CD3DApplication_Reset3DEnvironment,
        sizeof(prolog::CD3DApplication_Reset3DEnvironment),
        &HookReset3DEnvironment,
        &g_origReset3DEnvironment);
    g_deviceHooksDone = (okDel && okRes && okReset);
    return g_deviceHooksDone;
}

void ReleaseIconAtlasD3DTexture() {
    ReleaseRglTextureD3D(g_atlasRglTexture);
    ReleaseRglTextureD3D(g_skinRglTexture);
}

bool EnsureIconAtlasReady() {
    if (!g_gameBase) return false;

    if (!g_atlasRglTexture) {
        g_atlasRglTexture = CreateEmbeddedRglTexture(
            wse2_inv::assets::kIconAtlasWidth,
            wse2_inv::assets::kIconAtlasHeight);
        if (!g_atlasRglTexture) return false;
    }

    const uint8_t isValid = *reinterpret_cast<uint8_t*>(reinterpret_cast<uint8_t*>(g_atlasRglTexture) + 0x60);
    if (!isValid) {
        UploadAtlasIntoRglTexture(g_atlasRglTexture);
    }

    if (!g_atlasMaterial || !g_panelMaterial || !g_overlayPanelMaterial || !g_opaquePopupMaterial) {
        void* resMgr = GamePtr<void*>(rva::g_resourceManager);
        using GetFontMatFn = RglMaterial*(*)(void*);
        RglMaterial* fontMat = GamePtr<GetFontMatFn>(rva::rglResMgr_getDefaultFontMat)(resMgr);
        if (!fontMat) return false;

        auto* fontRaw = reinterpret_cast<uint8_t*>(fontMat);
        // Force blend mode 1 (0x100, SRCALPHA/INVSRCALPHA): mode 7 (0x700) disables blending when alpha == 0xFF.
        const uint32_t atlasFlags = (*reinterpret_cast<const uint32_t*>(fontRaw + 0x58) & ~0x700U) | 0x100U;
        // Set render_order (bits 24..27) to 1 (bucket 13) so panels/borders draw beneath ui_font (ro=6, bucket 18).
        const uint32_t panelFlags = (atlasFlags & ~0x0F000000U) | 0x01000000U;
        // Overlay solid material (ro=2, blend, keeps 0x08 NO_DEPTH_WRITE -> bucket 14, above wood frames and below text/icons).
        const uint32_t overlayPanelFlags = (atlasFlags & ~0x0F000000U) | 0x02000000U;
        // Opaque + depth-writing popup material (ro=1, no blend, clears 0x08 NO_DEPTH_WRITE -> bucket 9).
        const uint32_t popupFlags = panelFlags & ~0x708U;
        const RglString* shaderName = reinterpret_cast<const RglString*>(fontRaw + 0x68);

        if (!g_atlasMaterial) {
            g_atlasMaterial = CreateDynamicMaterial(resMgr, "wse2_inv_icons_mat", shaderName, atlasFlags, g_atlasRglTexture);
            if (!g_atlasMaterial) return false;
        }
        if (!g_panelMaterial) {
            g_panelMaterial = CreateDynamicMaterial(resMgr, "wse2_inv_panel_mat", shaderName, panelFlags, g_atlasRglTexture);
            if (!g_panelMaterial) return false;
        }
        if (!g_overlayPanelMaterial) {
            g_overlayPanelMaterial = CreateDynamicMaterial(resMgr, "wse2_inv_overlay_panel_mat", shaderName, overlayPanelFlags, g_atlasRglTexture);
            if (!g_overlayPanelMaterial) return false;
        }
        if (!g_opaquePopupMaterial) {
            g_opaquePopupMaterial = CreateDynamicMaterial(resMgr, "wse2_inv_popup_opaque_mat", shaderName, popupFlags, g_atlasRglTexture);
            if (!g_opaquePopupMaterial) return false;
        }
    }

    return g_atlasMaterial != nullptr &&
           g_panelMaterial != nullptr &&
           g_overlayPanelMaterial != nullptr &&
           g_opaquePopupMaterial != nullptr &&
           (*reinterpret_cast<uint8_t*>(reinterpret_cast<uint8_t*>(g_atlasRglTexture) + 0x60) != 0);
}

bool EnsureSkinAtlasReady() {
    if (!g_gameBase) return false;

    if (!g_skinRglTexture) {
        g_skinRglTexture = CreateEmbeddedRglTexture(
            wse2_inv::assets::kUiSkinAtlasWidth,
            wse2_inv::assets::kUiSkinAtlasHeight);
        if (!g_skinRglTexture) return false;
    }

    const uint8_t isValid = *reinterpret_cast<uint8_t*>(reinterpret_cast<uint8_t*>(g_skinRglTexture) + 0x60);
    if (!isValid) {
        UploadSkinIntoRglTexture(g_skinRglTexture);
    }

    if (!g_skinBackdropMaterial || !g_skinSlotWellMaterial || !g_skinPanelMaterial) {
        void* resMgr = GamePtr<void*>(rva::g_resourceManager);
        using GetFontMatFn = RglMaterial*(*)(void*);
        RglMaterial* fontMat = GamePtr<GetFontMatFn>(rva::rglResMgr_getDefaultFontMat)(resMgr);
        if (!fontMat) return false;

        auto* fontRaw = reinterpret_cast<uint8_t*>(fontMat);
        const uint32_t atlasFlags = (*reinterpret_cast<const uint32_t*>(fontRaw + 0x58) & ~0x700U) | 0x100U;
        // rglMesh::updateRenderOrder (0x2d0060): bucket = (((flags >> 24) - 8) & 0xF) + (isTransparent ? 4 : 0)
        //   backdrop: ro=12, opaque, keep 0x08 NO_DEPTH_WRITE -> bucket 4 (matches vanilla inventory_window)
        //   slotWell: ro=13, opaque, keep 0x08 NO_DEPTH_WRITE -> bucket 5 (over parchment, strictly before bucket 8 3D items)
        //   panel:    ro=1,  blend,  keep 0x08 NO_DEPTH_WRITE -> bucket 13 (wood frames/buttons, beneath bucket 18 text/icons)
        const uint32_t backdropFlags = (atlasFlags & ~0x0F000700U) | 0x0C000000U;
        const uint32_t slotWellFlags = (atlasFlags & ~0x0F000700U) | 0x0D000000U;
        const uint32_t panelFlags    = (atlasFlags & ~0x0F000000U) | 0x01000000U;
        const RglString* fontShaderName = reinterpret_cast<const RglString*>(fontRaw + 0x68);
        const std::string resolvedShader = ResolveSkinShaderName(resMgr, fontShaderName);
        ScopedRglString skinShaderName(resolvedShader.c_str());

        if (!g_skinBackdropMaterial) {
            g_skinBackdropMaterial = CreateDynamicMaterial(
                resMgr, "wse2_inv_skin_bg_mat", &skinShaderName.get(), backdropFlags, g_skinRglTexture);
            if (!g_skinBackdropMaterial) return false;
        }
        if (!g_skinSlotWellMaterial) {
            g_skinSlotWellMaterial = CreateDynamicMaterial(
                resMgr, "wse2_inv_skin_well_mat", &skinShaderName.get(), slotWellFlags, g_skinRglTexture);
            if (!g_skinSlotWellMaterial) return false;
        }
        if (!g_skinPanelMaterial) {
            g_skinPanelMaterial = CreateDynamicMaterial(
                resMgr, "wse2_inv_skin_panel_mat", &skinShaderName.get(), panelFlags, g_skinRglTexture);
            if (!g_skinPanelMaterial) return false;
        }

        const auto* boundShader = *reinterpret_cast<uint8_t* const*>(
            reinterpret_cast<uint8_t*>(g_skinPanelMaterial) + 0xc8);
        const char* boundTech = boundShader
            ? reinterpret_cast<const RglString*>(boundShader + 0x148)->c_str()
            : "<null>";
        LogInfo("atlas_dx9: skin materials bound shader='%s' technique='%s' (bgFlags=0x%08x, wellFlags=0x%08x, panelFlags=0x%08x)",
                resolvedShader.c_str(), boundTech, backdropFlags, slotWellFlags, panelFlags);
    }

    return g_skinBackdropMaterial != nullptr &&
           g_skinSlotWellMaterial != nullptr &&
           g_skinPanelMaterial != nullptr &&
           (*reinterpret_cast<uint8_t*>(reinterpret_cast<uint8_t*>(g_skinRglTexture) + 0x60) != 0);
}

namespace {

// RGL writeVertexData uploads v_gpu = 1.0f - v_cpu; pre-flip V so GPU samples the verified opaque white pixel in LockCircleFilled.
constexpr float kSolidU = (static_cast<float>(wse2_inv::assets::kIconSolidSampleX) + 0.5f) /
                          static_cast<float>(wse2_inv::assets::kIconAtlasWidth);
constexpr float kSolidV = 1.0f - ((static_cast<float>(wse2_inv::assets::kIconSolidSampleY) + 0.5f) /
                                  static_cast<float>(wse2_inv::assets::kIconAtlasHeight));

enum class AtlasMatKind : uint8_t { Icon = 0, Panel = 1, OpaquePopup = 2, OverlayPanel = 3 };
enum class SkinMatKind  : uint8_t { Panel = 0, Backdrop = 1, SlotWell = 2 };

RglMesh* AllocateMeshWithMaterial(RglMaterial* mat) {
    if (!mat) return nullptr;
    void* rawMesh = EngineNew(0x368);
    if (!rawMesh) return nullptr;

    using MeshCtorFn = RglMesh*(*)(void*);
    RglMesh* mesh = GamePtr<MeshCtorFn>(rva::rglMesh_ctor)(rawMesh);

    using ReplaceMatFn = void(*)(RglMesh*, RglMaterial*);
    GamePtr<ReplaceMatFn>(rva::rglMesh_replaceMaterial)(mesh, mat);
    return mesh;
}

RglMesh* AllocateAtlasMesh(AtlasMatKind kind) {
    if (!EnsureIconAtlasReady()) return nullptr;
    RglMaterial* mat = g_atlasMaterial;
    if (kind == AtlasMatKind::Panel) mat = g_panelMaterial;
    else if (kind == AtlasMatKind::OverlayPanel) mat = g_overlayPanelMaterial;
    else if (kind == AtlasMatKind::OpaquePopup) mat = g_opaquePopupMaterial;
    return AllocateMeshWithMaterial(mat);
}

RglMesh* AllocateSkinMesh(SkinMatKind kind) {
    if (!EnsureSkinAtlasReady()) return nullptr;
    RglMaterial* mat = g_skinPanelMaterial;
    if (kind == SkinMatKind::Backdrop) mat = g_skinBackdropMaterial;
    else if (kind == SkinMatKind::SlotWell) mat = g_skinSlotWellMaterial;
    return AllocateMeshWithMaterial(mat);
}

// Appends a quad mapping image-space (u0..u1, vTop..vBot) onto world-space (x..x+w, y..y+h) with V pre-flipped for RGL.
void AppendTexturedQuad(RglMesh* mesh, float x, float y, float w, float h,
                        float u0, float vTop, float u1, float vBot) {
    if (w <= 1e-6f || h <= 1e-6f) return;
    const RglVector4 p0{x, y, 0.0f, 0.0f};
    const RglVector4 p1{x + w, y + h, 0.0f, 0.0f};
    const RglVector2 uv0{u0, 1.0f - vBot};
    const RglVector2 uv1{u1, 1.0f - vTop};

    using MakeRectFn = void(*)(RglMesh*, const RglVector4*, const RglVector4*, const RglVector2*, const RglVector2*, uint32_t);
    GamePtr<MakeRectFn>(rva::rglMesh_makeRectangleFace)(mesh, &p0, &p1, &uv0, &uv1, 0xFFFFFFFFU);
}

void AppendSolidQuad(RglMesh* mesh, float x, float y, float width, float height) {
    const RglVector4 p0{x, y, 0.0f, 0.0f};
    const RglVector4 p1{x + width, y + height, 0.0f, 0.0f};
    const RglVector2 uv{kSolidU, kSolidV};

    using MakeRectFn = void(*)(RglMesh*, const RglVector4*, const RglVector4*, const RglVector2*, const RglVector2*, uint32_t);
    GamePtr<MakeRectFn>(rva::rglMesh_makeRectangleFace)(mesh, &p0, &p1, &uv, &uv, 0xFFFFFFFFU);
}

void FinalizeAtlasMesh(RglMesh* mesh, uint32_t argbColor) {
    using UpdateBBoxFn = void(*)(RglMesh*);
    GamePtr<UpdateBBoxFn>(rva::rglMesh_updateBoundingBox)(mesh);
    SetMeshMaterialColor(mesh, argbColor);
}

} // namespace

namespace {

RglMesh* CreateSolidRectMeshInternal(AtlasMatKind kind, float x, float y, float width, float height,
                                     uint32_t argbColor) {
    if (width <= 0.0f || height <= 0.0f) return nullptr;
    RglMesh* mesh = AllocateAtlasMesh(kind);
    if (!mesh) return nullptr;

    AppendSolidQuad(mesh, x, y, width, height);
    FinalizeAtlasMesh(mesh, (kind == AtlasMatKind::OpaquePopup) ? (argbColor | 0xFF000000U) : argbColor);
    return mesh;
}

} // namespace

RglMesh* CreateIconQuadMesh(wse2_inv::assets::UiIcon icon, float width, float height, uint32_t argbColor) {
    return CreateIconQuadMesh(icon, 0.0f, 0.0f, width, height, argbColor);
}

RglMesh* CreateIconQuadMesh(wse2_inv::assets::UiIcon icon, float x, float y, float width, float height, uint32_t argbColor) {
    if (width <= 0.0f || height <= 0.0f) return nullptr;
    RglMesh* mesh = AllocateAtlasMesh(AtlasMatKind::Icon);
    if (!mesh) return nullptr;

    const auto uv = wse2_inv::assets::getIconUV(icon);
    AppendTexturedQuad(mesh, x, y, width, height, uv.u0, uv.v0, uv.u1, uv.v1);
    FinalizeAtlasMesh(mesh, argbColor);
    return mesh;
}

RglMesh* CreateSolidRectMesh(float width, float height, uint32_t argbColor) {
    return CreateSolidRectMesh(0.0f, 0.0f, width, height, argbColor);
}

RglMesh* CreateSolidRectMesh(float x, float y, float width, float height, uint32_t argbColor) {
    return CreateSolidRectMeshInternal(AtlasMatKind::Panel, x, y, width, height, argbColor);
}

RglMesh* CreateOverlaySolidRectMesh(float width, float height, uint32_t argbColor) {
    return CreateOverlaySolidRectMesh(0.0f, 0.0f, width, height, argbColor);
}

RglMesh* CreateOverlaySolidRectMesh(float x, float y, float width, float height, uint32_t argbColor) {
    return CreateSolidRectMeshInternal(AtlasMatKind::OverlayPanel, x, y, width, height, argbColor);
}

RglMesh* CreateOpaqueDepthRectMesh(float x, float y, float width, float height, uint32_t argbColor) {
    return CreateSolidRectMeshInternal(AtlasMatKind::OpaquePopup, x, y, width, height, argbColor);
}

namespace {

RglMesh* CreateBorderFrameMeshInternal(AtlasMatKind kind, float x, float y, float width, float height,
                                       float borderW, float borderH, uint32_t argbColor) {
    if (width <= 0.0f || height <= 0.0f) return nullptr;
    const float bw = (borderW > 0.0f) ? borderW : 0.0f;
    const float bh = (borderH > 0.0f) ? borderH : 0.0f;
    if (bw <= 0.0f && bh <= 0.0f) return nullptr;

    RglMesh* mesh = AllocateAtlasMesh(kind);
    if (!mesh) return nullptr;

    if (2.0f * bw >= width || 2.0f * bh >= height) {
        AppendSolidQuad(mesh, x, y, width, height);
    } else {
        if (bh > 0.0f) {
            AppendSolidQuad(mesh, x, y, width, bh);
            AppendSolidQuad(mesh, x, y + height - bh, width, bh);
        }
        const float innerH = height - 2.0f * bh;
        if (bw > 0.0f && innerH > 0.0f) {
            AppendSolidQuad(mesh, x, y + bh, bw, innerH);
            AppendSolidQuad(mesh, x + width - bw, y + bh, bw, innerH);
        }
    }

    FinalizeAtlasMesh(mesh, (kind == AtlasMatKind::OpaquePopup) ? (argbColor | 0xFF000000U) : argbColor);
    return mesh;
}

} // namespace

RglMesh* CreateBorderFrameMesh(float x, float y, float width, float height,
                               float borderW, float borderH, uint32_t argbColor) {
    return CreateBorderFrameMeshInternal(AtlasMatKind::Panel, x, y, width, height, borderW, borderH, argbColor);
}

RglMesh* CreateOpaqueDepthBorderFrameMesh(float x, float y, float width, float height,
                                          float borderW, float borderH, uint32_t argbColor) {
    return CreateBorderFrameMeshInternal(AtlasMatKind::OpaquePopup, x, y, width, height, borderW, borderH, argbColor);
}

RglMesh* CreateSkinQuadMesh(UiSkinRegion region, float x, float y, float w, float h,
                            uint32_t argbTint, bool isBackdrop) {
    if (w <= 0.0f || h <= 0.0f) return nullptr;
    RglMesh* mesh = AllocateSkinMesh(isBackdrop ? SkinMatKind::Backdrop : SkinMatKind::Panel);
    if (!mesh) return nullptr;

    AppendTexturedQuad(mesh, x, y, w, h, region.u0, region.v0, region.u1, region.v1);
    FinalizeAtlasMesh(mesh, argbTint);
    return mesh;
}

RglMesh* CreateSkinSlotWellQuadMesh(float x, float y, float w, float h, uint32_t argbTint) {
    if (w <= 0.0f || h <= 0.0f) return nullptr;
    RglMesh* mesh = AllocateSkinMesh(SkinMatKind::SlotWell);
    if (!mesh) return nullptr;

    const auto& region = wse2_inv::assets::kSkinSlotWell;
    AppendTexturedQuad(mesh, x, y, w, h, region.u0, region.v0, region.u1, region.v1);
    FinalizeAtlasMesh(mesh, argbTint | 0xFF000000U);
    return mesh;
}

RglMesh* CreateSkinTiledMesh(UiSkinRegion region, float x, float y, float w, float h,
                             float tileWorldW, float tileWorldH, uint32_t argbTint, bool isBackdrop) {
    if (w <= 0.0f || h <= 0.0f || tileWorldW <= 1e-5f || tileWorldH <= 1e-5f) return nullptr;
    RglMesh* mesh = AllocateSkinMesh(isBackdrop ? SkinMatKind::Backdrop : SkinMatKind::Panel);
    if (!mesh) return nullptr;

    const float uSpan = region.u1 - region.u0;
    const float vSpan = region.v1 - region.v0;
    const int maxTilesPerAxis = 64;

    // Emit sub-quads confined to region UVs so atlas neighbors never bleed under hardware wrap.
    float curY = y;
    int ny = 0;
    while (curY < y + h - 1e-5f && ny < maxTilesPerAxis) {
        const float remH = (y + h) - curY;
        const float th = (remH < tileWorldH) ? remH : tileWorldH;
        const float fracV = th / tileWorldH;
        const float vTop = region.v0;
        const float vBot = region.v0 + vSpan * fracV;

        float curX = x;
        int nx = 0;
        while (curX < x + w - 1e-5f && nx < maxTilesPerAxis) {
            const float remW = (x + w) - curX;
            const float tw = (remW < tileWorldW) ? remW : tileWorldW;
            const float fracU = tw / tileWorldW;
            const float u0 = region.u0;
            const float u1 = region.u0 + uSpan * fracU;

            AppendTexturedQuad(mesh, curX, curY, tw, th, u0, vTop, u1, vBot);
            curX += tw;
            ++nx;
        }
        curY += th;
        ++ny;
    }

    FinalizeAtlasMesh(mesh, argbTint);
    return mesh;
}

RglMesh* CreateSkinNineSliceMesh(UiSkinRegion region, float x, float y, float w, float h,
                                 float borderH, float aspectComp, uint32_t argbTint, bool isBackdrop) {
    if (w <= 0.0f || h <= 0.0f) return nullptr;
    if (region.borderPx <= 0.0f || region.texW <= 0.0f || region.texH <= 0.0f || borderH <= 0.0f) {
        return CreateSkinQuadMesh(region, x, y, w, h, argbTint, isBackdrop);
    }

    RglMesh* mesh = AllocateSkinMesh(isBackdrop ? SkinMatKind::Backdrop : SkinMatKind::Panel);
    if (!mesh) return nullptr;

    float bh = borderH;
    float bw = (aspectComp > 0.0f) ? (borderH * aspectComp) : borderH;
    if (2.0f * bw > w) bw = w * 0.5f;
    if (2.0f * bh > h) bh = h * 0.5f;

    const float uSpan = region.u1 - region.u0;
    const float vSpan = region.v1 - region.v0;
    const float du = uSpan * (region.borderPx / region.texW);
    const float dv = vSpan * (region.borderPx / region.texH);

    const float xs[4] = { x, x + bw, x + w - bw, x + w };
    const float ys[4] = { y, y + bh, y + h - bh, y + h };
    const float us[4] = { region.u0, region.u0 + du, region.u1 - du, region.u1 };
    // Image V runs top (vs[0]) -> bottom (vs[3]), while world Y runs bottom (ys[0]) -> top (ys[3]).
    const float vs[4] = { region.v0, region.v0 + dv, region.v1 - dv, region.v1 };

    for (int row = 0; row < 3; ++row) {
        const float py0 = ys[row];
        const float py1 = ys[row + 1];
        const float vTop = vs[2 - row];
        const float vBot = vs[3 - row];
        for (int col = 0; col < 3; ++col) {
            const float px0 = xs[col];
            const float px1 = xs[col + 1];
            AppendTexturedQuad(mesh, px0, py0, px1 - px0, py1 - py0, us[col], vTop, us[col + 1], vBot);
        }
    }

    FinalizeAtlasMesh(mesh, argbTint);
    return mesh;
}

void SetMeshMaterialColor(RglMesh* mesh, uint32_t argbColor) {
    if (!mesh) return;
    auto* raw = reinterpret_cast<uint8_t*>(mesh);
    *reinterpret_cast<uint32_t*>(raw + 0xc0) = argbColor;
    *(raw + 0x355) = 0; // Invalidate m_renderCacheValid so runtime tint/alpha takes effect immediately.
}

} // namespace wse2inv
