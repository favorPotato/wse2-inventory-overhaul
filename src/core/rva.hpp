#pragma once

#include <cstddef>
#include <cstdint>

namespace wse2inv {

// Target PE identity: mb_warband_wse2_x64.exe (WSE2 x64 v1.1.5.8)
constexpr uint32_t  kExpectedTimeDateStamp = 0x6b1a8927U;
constexpr uint32_t  kExpectedSizeOfImage   = 0x007f5000U;
constexpr uintptr_t kOrigImageBase         = 0x140000000ULL;

// Verified RVAs from mb_warband_wse2_x64.exe + mb_warband_wse2_x64.pdb (WSE2 v1.1.5.8)
namespace rva {

// Boot & module.ini lifecycle
constexpr uintptr_t WinMain                         = 0x2a43a0;
constexpr uintptr_t mbCoreGame_initialize           = 0x08b950;
constexpr uintptr_t mbCoreGame_parseModuleIniLine   = 0x08e3e0;

// Globals
constexpr uintptr_t g_moduleName                    = 0x6357b0; // rglString
constexpr uintptr_t g_modulePath                    = 0x635800; // rglString
constexpr uintptr_t g_itemKinds                     = 0x638190; // mbItemKind*
constexpr uintptr_t g_numItemKinds                  = 0x6381cc; // int32_t
constexpr uintptr_t g_game                          = 0x6381a0; // mbGame*
constexpr uintptr_t g_mission                       = 0x6381a8; // mbMission*
constexpr uintptr_t g_scriptError                   = 0x637f87; // uint8_t
constexpr uintptr_t g_skipStatement                 = 0x637fd0; // int32_t
constexpr uintptr_t g_stringManager                 = 0x63a920; // mbStringManager
constexpr uintptr_t s_randSeed                      = 0x630d84; // uint32_t
constexpr uintptr_t g_canEquipExtraFlag             = 0x637ff3; // uint8_t (used in findSuitableItem)
constexpr uintptr_t g_equipRandSeed                 = 0x63818c; // uint32_t (PRNG state in findSuitableItem)
constexpr uintptr_t g_skills                        = 0x678ae0; // mbSkill[42] inline array (stride 0xE0)
constexpr uintptr_t g_invMgmtMaxSkill               = 0x679638; // int32_t (max level of skl_inventory_management)
constexpr uintptr_t g_basicGame                     = 0x67bca0; // mbBasicGame
constexpr uintptr_t g_triggerParams                 = 0x67be10; // int64_t[16] (g_basicGame + 0x170)
constexpr uintptr_t g_triggerResult                 = 0x67be90; // int64_t
constexpr uintptr_t g_globalVars                    = 0x67bef8; // mbSlots
constexpr uintptr_t g_registers                     = 0x67bf10; // int64_t[128]
constexpr uintptr_t g_stringRegisters               = 0x67e310; // rglString[128]
constexpr uintptr_t g_itemModifiers                 = 0x6b1e60; // mbItemModifier[43]
constexpr uintptr_t g_gameScreen                    = 0x6b3840; // mbGameScreen
constexpr uintptr_t g_scriptManager                 = 0x6b8da0; // mbScriptManager

// Phase 2 & 3 UI / RGL / DX9 Globals
constexpr uintptr_t g_defaultFont                   = 0x638240; // rglFont*
constexpr uintptr_t g_messagesFont                  = 0x638238; // rglFont*
constexpr uintptr_t g_pD3DApp                       = 0x637f90; // CD3DApplication*
constexpr uintptr_t g_resourceManager               = 0x63cbd0; // rglResourceManager
constexpr uintptr_t g_windowManager                 = 0x661630; // rglWindowManager
constexpr uintptr_t g_languageManager               = 0x677150; // mbLanguageManager
constexpr uintptr_t g_inputManager                  = 0x67afa0; // rglInputManager
constexpr uintptr_t g_graphicsContext               = 0x70ce70; // rglGraphicsContext
constexpr uintptr_t g_screenWidth                   = 0x662320; // int32_t
constexpr uintptr_t g_screenHeight                  = 0x662324; // int32_t
constexpr uintptr_t g_tableauCharMatNo              = 0x67bc74; // int32_t
constexpr uintptr_t g_showCursorFlag                = 0x680711; // uint8_t
constexpr uintptr_t g_widescreenAspectComp          = 0x66e3f8; // float: (H/W)/0.75 (0.75 on 16:9)
constexpr uintptr_t imp_D3DXCreateTextureFromMemEx  = 0x516c08; // IAT ptr -> D3DXCreateTextureFromFileInMemoryEx

// Engine CRT heap allocators (mandatory for engine-owned RGL objects)
constexpr uintptr_t op_new                          = 0x4a8fe4;
constexpr uintptr_t op_delete                       = 0x4a8adc;
constexpr uintptr_t op_new_array                    = 0x41ba14;
constexpr uintptr_t op_delete_array                 = 0x4aa2c4;
constexpr uintptr_t aligned_malloc                  = 0x4ab1e4;

// Callable engine helpers (not hooked)
constexpr uintptr_t mbGame_executeScript            = 0x0e0030;
constexpr uintptr_t mbGame_enqueueWindow            = 0x0dff80;
constexpr uintptr_t mbGame_getBuySellPrice          = 0x0e9120;
constexpr uintptr_t mbItem_initializeFlags          = 0x111d00;
constexpr uintptr_t mbItem_getMaxHitPoints          = 0x111dd0;
constexpr uintptr_t mbItem_getMaxAmmo               = 0x111f40;
constexpr uintptr_t mbItem_getRemainingAmmo         = 0x111ff0;
constexpr uintptr_t mbItem_setAmmo                  = 0x112010;
constexpr uintptr_t mbItem_setModifier              = 0x1120a0;
constexpr uintptr_t mbItem_getValue                 = 0x1127f0;
constexpr uintptr_t mbItem_isOrChargesAmmo          = 0x112870;
constexpr uintptr_t mbItem_refill                   = 0x1129d0;
constexpr uintptr_t mbItem_setModifierQuality       = 0x112d50;
constexpr uintptr_t mbItemKind_providesAmmo         = 0x114590;
constexpr uintptr_t mbSkill_getName                 = 0x114dc0;
constexpr uintptr_t mbStatement_parseOperand        = 0x1cc770;
constexpr uintptr_t mbStatement_returnValue         = 0x1cc800;
constexpr uintptr_t mbStringManager_getString       = 0x220730;
constexpr uintptr_t mbTroop_canEquipItemInSlot      = 0x24db90;
constexpr uintptr_t rglString_assignCopy            = 0x32c270;
constexpr uintptr_t rglString_assignCstr            = 0x32c2d0;

// Phase 2 & 3 Callable Engine Helpers (not hooked)
constexpr uintptr_t rglHashVector_findParty         = 0x0861e0;
constexpr uintptr_t mbGame_executeMappedScript      = 0x0e00c0;
constexpr uintptr_t mbGame_addGold                  = 0x0e6a50;
constexpr uintptr_t mbGame_removeGold               = 0x0e6c40;
constexpr uintptr_t mbGame_getCurrencyString        = 0x0e71f0;
constexpr uintptr_t mbGameScreen_changeWindow       = 0x0f50a0;
constexpr uintptr_t mbGameScreen_openWindow         = 0x0f51f0;
constexpr uintptr_t mbInventoryWindow_updateSlot    = 0x10f410;
constexpr uintptr_t mbInventoryWindow_updateCharImg = 0x10fdb0;
constexpr uintptr_t mbInventoryWindow_resizeCharImg = 0x110020;
constexpr uintptr_t mbInventoryWindow_addCost       = 0x111a30;
constexpr uintptr_t mbItem_getHeadArmor             = 0x112150;
constexpr uintptr_t mbItem_getBodyArmor             = 0x112270;
constexpr uintptr_t mbItem_getLegArmor              = 0x112390;
constexpr uintptr_t mbItem_getDifficulty            = 0x1120d0;
constexpr uintptr_t mbItem_getDamage                = 0x112710;
constexpr uintptr_t mbItem_getName                  = 0x112a90;
constexpr uintptr_t mbItem_getInventoryMetaMesh     = 0x113840;
constexpr uintptr_t mbMeetingRedirector_return      = 0x124850;
constexpr uintptr_t mbSlots_get                     = 0x21ee60;
constexpr uintptr_t mbTroop_getName                 = 0x24dcf0;
constexpr uintptr_t mbGetSavegamePath               = 0x257540;
constexpr uintptr_t mbMessageWindow_setMessage      = 0x259a30;
constexpr uintptr_t mbMessageWindow_setQuestion     = 0x259b20;
constexpr uintptr_t mbLanguageManager_getText       = 0x2a35f0;
constexpr uintptr_t mbLanguageManager_tryGetText    = 0x2a36f0;
constexpr uintptr_t rglString_dtor                  = 0x028c90;
constexpr uintptr_t rglString_ctorCstr              = 0x32ad30;
constexpr uintptr_t rglContainerWidget_ctor         = 0x29f4d0;
constexpr uintptr_t rglWidget_ctor                  = 0x338140;
constexpr uintptr_t rglFont_measureText             = 0x2b0860;
constexpr uintptr_t rglImageWidget_setColor         = 0x2bcf40;
constexpr uintptr_t rglImageButtonWidget_setColor   = 0x2bcd70;
constexpr uintptr_t rglInputManager_keyDown         = 0x2c3470;
constexpr uintptr_t rglInputManager_keyClicked      = 0x2c3480;
constexpr uintptr_t rglMesh_ctor                    = 0x2cdff0;
constexpr uintptr_t rglMesh_rebuildVertexBuffer     = 0x2cf530;
constexpr uintptr_t rglMesh_makeUnique              = 0x2d04c0;
constexpr uintptr_t rglMesh_updateBoundingBox       = 0x2d05a0;
constexpr uintptr_t rglMesh_replaceMaterial         = 0x2d07d0;
constexpr uintptr_t rglMesh_makeRectangleFace       = 0x2d3940;
constexpr uintptr_t rglMesh_makeRectangleFaceWithBorder = 0x2d3b20;
constexpr uintptr_t rglMesh_translateVertices       = 0x2d7540;
constexpr uintptr_t rglMesh_setVertexColorAlpha     = 0x2d7d00;
constexpr uintptr_t rglMesh_storeBounds             = 0x2d7e50;
constexpr uintptr_t rglVector_rglMesh_dtor          = 0x2dbc50;
constexpr uintptr_t rglMetaMesh_clearLods           = 0x2dc750;
constexpr uintptr_t rglResMgr_getDefaultFontMat     = 0x30cd60;
constexpr uintptr_t rglResMgr_tryGetMesh            = 0x30da00;
constexpr uintptr_t rglResMgr_tryGetMaterial        = 0x30e2b0;
constexpr uintptr_t rglResMgr_getDynamicMaterial    = 0x30eea0;
constexpr uintptr_t rglResMgr_tryGetShader          = 0x30f160;
constexpr uintptr_t rglShader_isSuitable            = 0x31dba0;
constexpr uintptr_t rglScrollbar_getRelPos          = 0x31d420;
constexpr uintptr_t rglScrollbar_setRelPos          = 0x31d470;
constexpr uintptr_t rglScrollbar_scroll             = 0x31d770;
constexpr uintptr_t rglSimpleTextBox_setWidth       = 0x323b00;
constexpr uintptr_t rglSlider_setAbsPos             = 0x32a100;
constexpr uintptr_t rglSlider_getPercentage         = 0x32a180;
constexpr uintptr_t rglTexture_ctor                 = 0x333bc0;
constexpr uintptr_t rglCreateTextWidget             = 0x33b180;
constexpr uintptr_t rglCreateImageWidget            = 0x33b270;
constexpr uintptr_t rglCreateSimpleButtonWidget     = 0x33b760;
constexpr uintptr_t rglCreateHorizontalSliderWidget = 0x33c160;
constexpr uintptr_t rglCreateVerticalScrollbarWidget= 0x33cf10;
constexpr uintptr_t rglCreateScrollableWidget       = 0x33d360;
constexpr uintptr_t rglCreateCustomSizeButtonWidget = 0x33e730;
constexpr uintptr_t rglCreateShortButtonWidget      = 0x33eae0;
constexpr uintptr_t rglCreateSimpleTextBoxWidget    = 0x3424e0;
constexpr uintptr_t rglCreateTextBoxWidget          = 0x342770;
constexpr uintptr_t rglWindowManager_setTooltipMesh = 0x348e10;
constexpr uintptr_t rglWindowManager_addTooltipLine = 0x348ee0;
constexpr uintptr_t rglWindowManager_setTooltipPosition = 0x349200;
constexpr uintptr_t rglWindowManager_adjustTooltipFrame = 0x3493f0;
constexpr uintptr_t rglWindowManager_redrawTooltip  = 0x3497c0;
constexpr uintptr_t rglWindowManager_update         = 0x34a250;
constexpr uintptr_t rglClipboardTake                = 0x34caf0;

// ---------------------------------------------------------------------------
// Section 3.3: Dynamic Inventory 34 Hook Points + Independent Feature Patches
// ---------------------------------------------------------------------------

// 1. Save / Load & Troop Template Initialization (5)
constexpr uintptr_t mbGame_readTroops               = 0x0cfe50;
constexpr uintptr_t mbGame_unload                   = 0x0cbfe0;
constexpr uintptr_t mbTroop_readStream              = 0x24d600;
constexpr uintptr_t mbGame_saveTroops_invLoop       = 0x0ceb82; // resumes at 0x0cebb2
constexpr uintptr_t mbGame_saveTroops_invResume     = 0x0cebb2;
constexpr uintptr_t mbGame_loadTroops_errorCall     = 0x0cd8e1; // call rglLoadError (0x34bb40) inside .pdata frame
constexpr uintptr_t mbGame_loadTroops_invLoop       = 0x0cdace; // resumes at 0x0cdb05
constexpr uintptr_t mbGame_loadTroops_invResume     = 0x0cdb05;

// 2. mbTroopInventory & mbTroop (12)
constexpr uintptr_t mbTroopInventory_clear          = 0x24d260;
constexpr uintptr_t mbTroopInventory_getFirstFree   = 0x24d290;
constexpr uintptr_t mbTroopInventory_compactSort    = 0x24d2c0;
constexpr uintptr_t mbTroop_getNumInventorySlots    = 0x24e6a0;
constexpr uintptr_t mbTroop_getFirstFreeInvSlot     = 0x24e760;
constexpr uintptr_t mbTroop_setItem                 = 0x24e7b0;
constexpr uintptr_t mbTroop_unequipItem             = 0x24e810;
constexpr uintptr_t mbTroop_unequipItems            = 0x24e890;
constexpr uintptr_t mbTroop_equipItems              = 0x24e910;
constexpr uintptr_t mbTroop_equipItemSlot           = 0x24f260;
constexpr uintptr_t mbTroop_findSuitableItem        = 0x24f310;
constexpr uintptr_t mbTroop_sortInventoryByValue    = 0x24f790;

// 3. mbGame Global Inventory Operations (6)
constexpr uintptr_t mbGame_addItemToPlayer          = 0x0e0480;
constexpr uintptr_t mbGame_addItemsToTroop          = 0x0e0710;
constexpr uintptr_t mbGame_removeItemsFromTroop     = 0x0e07b0;
constexpr uintptr_t mbGame_ensureTroopInvSpace      = 0x0e6510;
constexpr uintptr_t mbGame_addMerchandiseToTroop    = 0x0e6610;
constexpr uintptr_t mbGame_countItemsOfTroop        = 0x0e6f70;

// 4. Mission, TempTroop, Hourly Heal, Refill/Discharge, Party Speed, Chest Horse (10 sites)
constexpr uintptr_t mbMission_storeInventory        = 0x12daa0;
constexpr uintptr_t mbMission_synchInventory        = 0x12db90;
constexpr uintptr_t mbMission_replaceInventoryItem  = 0x12dc80;
constexpr uintptr_t mbMetaMission_prepareEvent      = 0x128520;
constexpr uintptr_t mbInventoryWindow_open          = 0x108ff0;
constexpr uintptr_t mbParty_updateHour_lameLoop     = 0x1c5474; // resumes at 0x1c553b
constexpr uintptr_t mbParty_updateHour_lameResume   = 0x1c553b;
constexpr uintptr_t mbGame_refillTroops             = 0x0e0af0;
constexpr uintptr_t mbTroop_refillItems             = 0x24fab0;
constexpr uintptr_t mbTroop_dischargeItems          = 0x24fc30;
constexpr uintptr_t mbParty_calculateSpeed_invLoop  = 0x1c2a14; // resumes at 0x1c2b76
constexpr uintptr_t mbParty_calculateSpeed_invResume= 0x1c2b76;
constexpr uintptr_t mbInvWindow_chestHorseCheck     = 0x110ea3; // patch +3: 0x75 0x36 -> 0xEB 0x36

// 5. Script VM Pre-Dispatch & Extended WSE Opcodes (2)
constexpr uintptr_t mbStatement_execute             = 0x1cc850;
constexpr uintptr_t mbStatement_executeWSE          = 0x1eb4c0;

// 6. Phase 2 & 3 Native List UI, Tooltip Comparison, Slot Undo & DX9 Lifecycle Hooks (17)
constexpr uintptr_t mbInventoryWindow_frameMove          = 0x10aa50;
constexpr uintptr_t mbInventoryWindow_createInvGrid      = 0x10e100;
constexpr uintptr_t mbInventoryWindow_createEquipGrid    = 0x10e510;
constexpr uintptr_t mbInventoryWindow_updateGrids        = 0x10f1b0;
constexpr uintptr_t mbInventoryWindow_updateInvGrid      = 0x10f240;
constexpr uintptr_t mbInventoryWindow_updateEquipGrid    = 0x10f340;
constexpr uintptr_t mbInventoryWindow_updateArmor        = 0x10f830;
constexpr uintptr_t mbInventoryWindow_updateGold         = 0x10fc60;
constexpr uintptr_t mbInventoryWindow_updateGridActions  = 0x1102b0;
constexpr uintptr_t mbInventoryWindow_updateItemAction   = 0x110e20;
constexpr uintptr_t mbInventoryWindow_showItemTooltip    = 0x10b570;
constexpr uintptr_t mbSlots_set                          = 0x21ee90;
constexpr uintptr_t CD3DApplication_MsgProc              = 0x09f900;
constexpr uintptr_t CD3DApplication_RestoreDeviceObjects = 0x0a0550;
constexpr uintptr_t CD3DApplication_DeleteDeviceObjects  = 0x0a08e0;
constexpr uintptr_t rglWindowManager_clear               = 0x345d10;
constexpr uintptr_t WSELuaManager_onSave                 = 0x35a430;
constexpr uintptr_t WSELuaManager_onLoadSave             = 0x35a530;
constexpr uintptr_t mbLoadSaveWindow_frameMove           = 0x117f90;

} // namespace rva

// Exact verified prologue/patch byte expectations from mb_warband_wse2_x64.exe (WSE2 v1.1.5.8).
// Verified programmatically by tests/verify_prologues.py.
namespace prolog {

inline constexpr uint8_t WinMain[14]                         = { 0x40, 0x55, 0x41, 0x54, 0x41, 0x56, 0x48, 0x8d, 0xac, 0x24, 0x90, 0xf6, 0xff, 0xff };
inline constexpr uint8_t mbCoreGame_initialize[11]           = { 0x48, 0x89, 0x4c, 0x24, 0x08, 0x55, 0x48, 0x8d, 0x6c, 0x24, 0xb0 };
inline constexpr uint8_t mbCoreGame_parseModuleIniLine[14]   = { 0x40, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8d, 0xac, 0x24, 0x80, 0xab, 0xff, 0xff };
inline constexpr uint8_t mbGame_readTroops[16]               = { 0x48, 0x8b, 0xc4, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8d, 0x6c, 0x24 };
inline constexpr uint8_t mbGame_unload[15]                   = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20 };
inline constexpr uint8_t mbTroop_readStream[13]              = { 0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57 };
inline constexpr uint8_t mbGame_saveTroops_invLoop[12]       = { 0x48, 0x8d, 0xbe, 0xa0, 0x01, 0x00, 0x00, 0xbd, 0x60, 0x00, 0x00, 0x00 };
inline constexpr uint8_t mbGame_loadTroops_errorCall[5]      = { 0xe8, 0x5a, 0xe2, 0x27, 0x00 };
inline constexpr uint8_t mbGame_loadTroops_invLoop[12]       = { 0x48, 0x8d, 0xbe, 0xa0, 0x01, 0x00, 0x00, 0xbd, 0x60, 0x00, 0x00, 0x00 };
inline constexpr uint8_t mbTroopInventory_clear[16]          = { 0x33, 0xc0, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00 };
inline constexpr uint8_t mbTroopInventory_getFirstFree[13]   = { 0x45, 0x33, 0xc0, 0x4c, 0x63, 0xca, 0x41, 0x8b, 0xc0, 0x85, 0xd2, 0x7e, 0x14 };
inline constexpr uint8_t mbTroopInventory_compactSort[13]    = { 0xb8, 0x60, 0x00, 0x00, 0x00, 0x85, 0xd2, 0x4c, 0x8b, 0xd1, 0x0f, 0x4e, 0xd0 };
inline constexpr uint8_t mbTroop_getNumInventorySlots[14]    = { 0x0f, 0xb6, 0x81, 0x28, 0x01, 0x00, 0x00, 0xc0, 0xe8, 0x04, 0xa8, 0x01, 0x74, 0x7d };
inline constexpr uint8_t mbTroop_getFirstFreeInvSlot[12]     = { 0x48, 0x83, 0xec, 0x28, 0x4c, 0x8b, 0xc9, 0xe8, 0x34, 0xff, 0xff, 0xff };
inline constexpr uint8_t mbTroop_setItem[13]                 = { 0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x81, 0xc1, 0xa0, 0x01, 0x00, 0x00 };
inline constexpr uint8_t mbTroop_unequipItem[14]             = { 0x48, 0x83, 0xec, 0x28, 0x48, 0x63, 0xc2, 0x4c, 0x8b, 0xd1, 0x4c, 0x8d, 0x1c, 0xc1 };
inline constexpr uint8_t mbTroop_unequipItems[14]            = { 0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x4c, 0x8b, 0xd9, 0x4c, 0x8d, 0x89, 0xb8, 0x09 };
inline constexpr uint8_t mbTroop_equipItems[14]              = { 0x48, 0x8b, 0xc4, 0x53, 0x41, 0x54, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xec, 0x68 };
inline constexpr uint8_t mbTroop_equipItemSlot[15]           = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x50 };
inline constexpr uint8_t mbTroop_findSuitableItem[15]        = { 0x48, 0x89, 0x5c, 0x24, 0x10, 0x44, 0x89, 0x4c, 0x24, 0x20, 0x44, 0x89, 0x44, 0x24, 0x18 };
inline constexpr uint8_t mbTroop_sortInventoryByValue[14]    = { 0x40, 0x57, 0x48, 0x83, 0xec, 0x60, 0x48, 0xc7, 0x44, 0x24, 0x30, 0xfe, 0xff, 0xff };
inline constexpr uint8_t mbGame_addItemToPlayer[15]          = { 0x48, 0x8b, 0xc4, 0x57, 0x48, 0x81, 0xec, 0xc0, 0x00, 0x00, 0x00, 0x48, 0xc7, 0x40, 0xa0 };
inline constexpr uint8_t mbGame_addItemsToTroop[15]          = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18 };
inline constexpr uint8_t mbGame_removeItemsFromTroop[15]     = { 0x48, 0x89, 0x5c, 0x24, 0x10, 0x44, 0x89, 0x44, 0x24, 0x18, 0x48, 0x89, 0x4c, 0x24, 0x08 };
inline constexpr uint8_t mbGame_ensureTroopInvSpace[15]      = { 0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0x05, 0x7f, 0x1c };
inline constexpr uint8_t mbGame_addMerchandiseToTroop[15]    = { 0x48, 0x8b, 0xc4, 0x44, 0x89, 0x40, 0x18, 0x89, 0x50, 0x10, 0x48, 0x89, 0x48, 0x08, 0x55 };
inline constexpr uint8_t mbGame_countItemsOfTroop[14]        = { 0x48, 0x83, 0xec, 0x28, 0x48, 0x8b, 0x05, 0x25, 0x12, 0x55, 0x00, 0x4c, 0x63, 0xda };
inline constexpr uint8_t mbMission_storeInventory[14]        = { 0x48, 0x8b, 0x05, 0xf9, 0xa6, 0x50, 0x00, 0x4c, 0x8b, 0xc9, 0x4c, 0x63, 0x80, 0x2c };
inline constexpr uint8_t mbMission_synchInventory[13]        = { 0x48, 0x8b, 0x05, 0x09, 0xa6, 0x50, 0x00, 0x48, 0x8b, 0xd1, 0x4c, 0x8b, 0xc9 };
inline constexpr uint8_t mbMission_replaceInventoryItem[15]  = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18 };
inline constexpr uint8_t mbMetaMission_prepareEvent[15]      = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20 };
inline constexpr uint8_t mbInventoryWindow_open[14]          = { 0x48, 0x8b, 0xc4, 0x48, 0x89, 0x48, 0x08, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41 };
inline constexpr uint8_t mbParty_updateHour_lameLoop[13]     = { 0x49, 0x8b, 0xcb, 0xe8, 0x24, 0x92, 0x08, 0x00, 0x48, 0x63, 0xf8, 0x85, 0xc0 };
inline constexpr uint8_t mbGame_refillTroops[13]             = { 0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57 };
inline constexpr uint8_t mbTroop_refillItems[14]             = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24 };
inline constexpr uint8_t mbTroop_dischargeItems[14]          = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x4c, 0x8b, 0x1d, 0x4f };
inline constexpr uint8_t mbParty_calculateSpeed_invLoop[19]  = { 0x41, 0x0f, 0xb6, 0x83, 0x28, 0x01, 0x00, 0x00, 0xc0, 0xe8, 0x04, 0xa8, 0x01, 0x0f, 0x84, 0x4f, 0x01, 0x00, 0x00 };
inline constexpr uint8_t mbInvWindow_chestHorseCheck[11]     = { 0x83, 0xfe, 0x01, 0x75, 0x36, 0x83, 0x79, 0x08, 0x03, 0x75, 0x30 };
inline constexpr uint8_t mbStatement_execute[15]             = { 0x44, 0x88, 0x4c, 0x24, 0x20, 0x44, 0x89, 0x44, 0x24, 0x18, 0x48, 0x89, 0x54, 0x24, 0x10 };
inline constexpr uint8_t mbStatement_executeWSE[15]          = { 0x4c, 0x89, 0x44, 0x24, 0x18, 0x48, 0x89, 0x54, 0x24, 0x10, 0x48, 0x89, 0x4c, 0x24, 0x08 };

// Phase 2 & 3 Verified Hook Prologues
inline constexpr uint8_t mbInventoryWindow_frameMove[19]          = { 0x48, 0x8b, 0xc4, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8d, 0xa8, 0xd8, 0xfe, 0xff, 0xff };
inline constexpr uint8_t mbInventoryWindow_createInvGrid[15]      = { 0x48, 0x8b, 0xc4, 0x89, 0x50, 0x10, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56 };
inline constexpr uint8_t mbInventoryWindow_createEquipGrid[14]    = { 0x48, 0x8b, 0xc4, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57 };
inline constexpr uint8_t mbInventoryWindow_updateGrids[15]        = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20 };
inline constexpr uint8_t mbInventoryWindow_updateInvGrid[15]      = { 0x48, 0x89, 0x5c, 0x24, 0x18, 0x48, 0x89, 0x6c, 0x24, 0x20, 0x56, 0x41, 0x54, 0x41, 0x56 };
inline constexpr uint8_t mbInventoryWindow_updateEquipGrid[15]    = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18 };
inline constexpr uint8_t mbInventoryWindow_updateArmor[15]        = { 0x48, 0x8b, 0xc4, 0x89, 0x50, 0x10, 0x48, 0x89, 0x48, 0x08, 0x55, 0x56, 0x57, 0x41, 0x54 };
inline constexpr uint8_t mbInventoryWindow_updateGold[20]         = { 0x48, 0x8b, 0xc4, 0x57, 0x48, 0x81, 0xec, 0x00, 0x01, 0x00, 0x00, 0x48, 0xc7, 0x44, 0x24, 0x68, 0xfe, 0xff, 0xff, 0xff };
inline constexpr uint8_t mbInventoryWindow_updateGridActions[15]  = { 0x48, 0x89, 0x4c, 0x24, 0x08, 0x53, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56 };
inline constexpr uint8_t mbInventoryWindow_updateItemAction[14]   = { 0x48, 0x89, 0x54, 0x24, 0x10, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56 };
inline constexpr uint8_t mbInventoryWindow_showItemTooltip[14]    = { 0x48, 0x8b, 0xc4, 0x44, 0x89, 0x48, 0x20, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55 };
inline constexpr uint8_t mbSlots_set[15]                          = { 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7c, 0x24, 0x20 };
inline constexpr uint8_t CD3DApplication_MsgProc[15]              = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18 };
inline constexpr uint8_t CD3DApplication_RestoreDeviceObjects[16] = { 0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0xd9, 0x48, 0x8b, 0x0d, 0x18, 0xc9, 0x66, 0x00 };
inline constexpr uint8_t CD3DApplication_DeleteDeviceObjects[20]  = { 0x48, 0x83, 0xec, 0x28, 0x80, 0x3d, 0x12, 0x00, 0x59, 0x00, 0x00, 0x74, 0x0d, 0x48, 0x8d, 0x0d, 0x14, 0xd5, 0x61, 0x00 };
inline constexpr uint8_t rglWindowManager_clear[18]               = { 0x40, 0x56, 0x57, 0x41, 0x56, 0x48, 0x83, 0xec, 0x30, 0x48, 0xc7, 0x44, 0x24, 0x20, 0xfe, 0xff, 0xff, 0xff };
inline constexpr uint8_t rglWindowManager_adjustTooltipFrame[15]  = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18 };
inline constexpr uint8_t WSELuaManager_onSave[15]                 = { 0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0xff, 0xe8, 0x35, 0x00, 0x00, 0x8b, 0xda };
inline constexpr uint8_t WSELuaManager_onLoadSave[15]             = { 0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0xff, 0xe7, 0x35, 0x00, 0x00, 0x8b, 0xda };
inline constexpr uint8_t mbLoadSaveWindow_frameMove[16]           = { 0x48, 0x8b, 0xc4, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8d, 0x68, 0xb8 };

} // namespace prolog

} // namespace wse2inv
