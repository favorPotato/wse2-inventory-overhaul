#pragma once

#include <cstddef>
#include <cstdint>

namespace wse2inv {

// Target PE identity: mb_warband_wse2_x64.exe (WSE2 x64 v1.1.5.9)
constexpr uint32_t  kExpectedTimeDateStamp = 0x6b2f8052U;
constexpr uint32_t  kExpectedSizeOfImage   = 0x00859000U;
constexpr uintptr_t kOrigImageBase         = 0x140000000ULL;

// Verified RVAs from mb_warband_wse2_x64.exe + mb_warband_wse2_x64.pdb (WSE2 v1.1.5.9)
namespace rva {

// Boot & module.ini lifecycle
constexpr uintptr_t WinMain                         = 0x2e6440;
constexpr uintptr_t mbCoreGame_initialize           = 0x08b8e0;
constexpr uintptr_t mbCoreGame_parseModuleIniLine   = 0x08e520;

// Globals
constexpr uintptr_t g_moduleName                    = 0x695380; // rglString
constexpr uintptr_t g_modulePath                    = 0x6953d0; // rglString
constexpr uintptr_t g_itemKinds                     = 0x697e30; // mbItemKind*
constexpr uintptr_t g_numItemKinds                  = 0x697e74; // int32_t
constexpr uintptr_t g_game                          = 0x697e40; // mbGame*
constexpr uintptr_t g_mission                       = 0x697e48; // mbMission*
constexpr uintptr_t g_scriptError                   = 0x697c74; // uint8_t
constexpr uintptr_t g_skipStatement                 = 0x697c70; // int32_t
constexpr uintptr_t g_stringManager                 = 0x69ac30; // mbStringManager
constexpr uintptr_t s_randSeed                      = 0x6907b4; // uint32_t
constexpr uintptr_t g_canEquipExtraFlag             = 0x697d87; // uint8_t (used in findSuitableItem)
constexpr uintptr_t g_equipRandSeed                 = 0x697e28; // uint32_t (PRNG state in findSuitableItem)
constexpr uintptr_t g_skills                        = 0x6d9850; // mbSkill[42] inline array (stride 0xE0)
constexpr uintptr_t g_invMgmtMaxSkill               = 0x6da3a8; // int32_t (max level of skl_inventory_management)
constexpr uintptr_t g_basicGame                     = 0x6dca10; // mbBasicGame
constexpr uintptr_t g_triggerParams                 = 0x6dcb80; // int64_t[16] (g_basicGame + 0x170)
constexpr uintptr_t g_triggerResult                 = 0x6dcc00; // int64_t
constexpr uintptr_t g_globalVars                    = 0x6dcc68; // mbSlots
constexpr uintptr_t g_registers                     = 0x6dcc80; // int64_t[128]
constexpr uintptr_t g_stringRegisters               = 0x6df080; // rglString[128]
constexpr uintptr_t g_itemModifiers                 = 0x712bf0; // mbItemModifier[43]
constexpr uintptr_t g_gameScreen                    = 0x7145d0; // mbGameScreen
constexpr uintptr_t g_luaManager                    = 0x714730; // lua_State* (+0x00), bool luaStateIsReady (+0x539c)
constexpr uintptr_t g_scriptManager                 = 0x719b30; // mbScriptManager

// Phase 2 & 3 UI / RGL / DX9 Globals
constexpr uintptr_t g_defaultFont                   = 0x697ee8; // rglFont*
constexpr uintptr_t g_messagesFont                  = 0x697ee0; // rglFont*
constexpr uintptr_t g_pD3DApp                       = 0x697c10; // CD3DApplication*
constexpr uintptr_t g_resourceManager               = 0x69cee0; // rglResourceManager
constexpr uintptr_t g_windowManager                 = 0x6c1aa0; // rglWindowManager
constexpr uintptr_t g_languageManager               = 0x6d7ec0; // mbLanguageManager
constexpr uintptr_t g_inputManager                  = 0x6dbd10; // rglInputManager
constexpr uintptr_t g_graphicsContext               = 0x76db90; // rglGraphicsContext
constexpr uintptr_t g_screenWidth                   = 0x6c2790; // int32_t
constexpr uintptr_t g_screenHeight                  = 0x6c2794; // int32_t
constexpr uintptr_t g_tableauCharMatNo              = 0x6dc9e4; // int32_t
constexpr uintptr_t g_showCursorFlag                = 0x6e1481; // uint8_t
constexpr uintptr_t g_widescreenAspectComp          = 0x6cf168; // float: (H/W)/0.75 (0.75 on 16:9)
constexpr uintptr_t imp_D3DXCreateTextureFromMemEx  = 0x563bf8; // IAT ptr -> D3DXCreateTextureFromFileInMemoryEx

// Engine CRT heap allocators (mandatory for engine-owned RGL objects)
constexpr uintptr_t op_new                          = 0x4f3174;
constexpr uintptr_t op_delete                       = 0x4f2c6c;
constexpr uintptr_t op_new_array                    = 0x465b94;
constexpr uintptr_t op_delete_array                 = 0x4f4454;
constexpr uintptr_t aligned_malloc                  = 0x4f5374;

// Callable engine helpers (not hooked)
constexpr uintptr_t mbGame_executeScript            = 0x10d3f0;
constexpr uintptr_t mbStatementBlock_execute        = 0x22d610;
constexpr uintptr_t mbGame_enqueueWindow            = 0x10d340;
constexpr uintptr_t mbGame_getBuySellPrice          = 0x116450;
constexpr uintptr_t mbItem_initializeFlags          = 0x13f0a0;
constexpr uintptr_t mbItem_getMaxHitPoints          = 0x13f170;
constexpr uintptr_t mbItem_getMaxAmmo               = 0x13f2e0;
constexpr uintptr_t mbItem_getRemainingAmmo         = 0x13f390;
constexpr uintptr_t mbItem_setAmmo                  = 0x13f3b0;
constexpr uintptr_t mbItem_setModifier              = 0x13f440;
constexpr uintptr_t mbItem_getValue                 = 0x13fb90;
constexpr uintptr_t mbItem_isOrChargesAmmo          = 0x13fc10;
constexpr uintptr_t mbItem_refill                   = 0x13fd70;
constexpr uintptr_t mbItem_setModifierQuality       = 0x1400f0;
constexpr uintptr_t mbItemKind_providesAmmo         = 0x141910;
constexpr uintptr_t mbItemKind_getName              = 0x142140; // ICF-merged with mbSkill_getName
constexpr uintptr_t mbSkill_getName                 = 0x142140;
constexpr uintptr_t mbStatement_parseOperand        = 0x1fd6e0;
constexpr uintptr_t mbStatement_returnValue         = 0x1fd770;
constexpr uintptr_t mbStringManager_getString       = 0x2502e0;
constexpr uintptr_t mbTroop_canEquipItemInSlot      = 0x28bb10;
constexpr uintptr_t rglString_assignCopy            = 0x3734b0;
constexpr uintptr_t rglString_assignCstr            = 0x373510;
constexpr uintptr_t rglString_format                = 0x3969b0;
constexpr uintptr_t displayMessage                  = 0x39ce20;

// Phase 2 & 3 Callable Engine Helpers (not hooked)
constexpr uintptr_t rglHashVector_findParty         = 0x086160;
constexpr uintptr_t mbGame_executeMappedScript      = 0x10d480;
constexpr uintptr_t mbGame_addGold                  = 0x113d90;
constexpr uintptr_t mbGame_removeGold               = 0x113f70;
constexpr uintptr_t mbGame_getCurrencyString        = 0x114520;
constexpr uintptr_t mbGameScreen_changeWindow       = 0x122100;
constexpr uintptr_t mbGameScreen_openWindow         = 0x122260;
constexpr uintptr_t mbInventoryWindow_updateSlot    = 0x13c7f0;
constexpr uintptr_t mbInventoryWindow_updateCharImg = 0x13d1a0;
constexpr uintptr_t mbInventoryWindow_resizeCharImg = 0x13d410;
constexpr uintptr_t mbInventoryWindow_addCost       = 0x13ede0;
constexpr uintptr_t mbItem_getHeadArmor             = 0x13f4f0;
constexpr uintptr_t mbItem_getBodyArmor             = 0x13f610;
constexpr uintptr_t mbItem_getLegArmor              = 0x13f730;
constexpr uintptr_t mbItem_getDifficulty            = 0x13f470;
constexpr uintptr_t mbItem_getDamage                = 0x13fab0;
constexpr uintptr_t mbItem_getName                  = 0x13fe30;
constexpr uintptr_t mbItem_getInventoryMetaMesh     = 0x140be0;
constexpr uintptr_t mbMeetingRedirector_return      = 0x151d10;
constexpr uintptr_t mbSlots_get                     = 0x24e9e0;
constexpr uintptr_t mbTroop_getName                 = 0x28bc70;
constexpr uintptr_t mbGetSavegamePath               = 0x295be0;
constexpr uintptr_t mbMessageWindow_setMessage      = 0x298230;
constexpr uintptr_t mbMessageWindow_setQuestion     = 0x298320;
constexpr uintptr_t mbLanguageManager_getText       = 0x2e5690;
constexpr uintptr_t mbLanguageManager_tryGetText    = 0x2e5790;
constexpr uintptr_t rglString_dtor                  = 0x028c90;
constexpr uintptr_t rglString_ctorCstr              = 0x371f70;
constexpr uintptr_t rglContainerWidget_ctor         = 0x2e1570;
constexpr uintptr_t rglWidget_ctor                  = 0x381ec0;
constexpr uintptr_t rglFont_measureText             = 0x2f2a00;
constexpr uintptr_t rglImageWidget_setColor         = 0x300a20;
constexpr uintptr_t rglImageButtonWidget_setColor   = 0x300850;
constexpr uintptr_t rglInputManager_keyDown         = 0x306f60;
constexpr uintptr_t rglInputManager_keyClicked      = 0x306f70;
constexpr uintptr_t rglMesh_ctor                    = 0x311a20;
constexpr uintptr_t rglMesh_rebuildVertexBuffer     = 0x312f60;
constexpr uintptr_t rglMesh_makeUnique              = 0x313f30;
constexpr uintptr_t rglMesh_updateBoundingBox       = 0x314010;
constexpr uintptr_t rglMesh_replaceMaterial         = 0x314240;
constexpr uintptr_t rglMesh_makeRectangleFace       = 0x317770;
constexpr uintptr_t rglMesh_makeRectangleFaceWithBorder = 0x317950;
constexpr uintptr_t rglMesh_translateVertices       = 0x31b480;
constexpr uintptr_t rglMesh_setVertexColorAlpha     = 0x31bc40;
constexpr uintptr_t rglMesh_storeBounds             = 0x31bd90;
constexpr uintptr_t rglVector_rglMesh_dtor          = 0x31fa70;
constexpr uintptr_t rglMetaMesh_clearLods           = 0x3205a0;
constexpr uintptr_t rglResMgr_getDefaultFontMat     = 0x3526c0;
constexpr uintptr_t rglResMgr_tryGetMesh            = 0x353400;
constexpr uintptr_t rglResMgr_tryGetMaterial        = 0x353cb0;
constexpr uintptr_t rglResMgr_getDynamicMaterial    = 0x3548a0;
constexpr uintptr_t rglResMgr_tryGetShader          = 0x354b60;
constexpr uintptr_t rglShader_isSuitable            = 0x364340;
constexpr uintptr_t rglScrollbar_getRelPos          = 0x363bc0;
constexpr uintptr_t rglScrollbar_setRelPos          = 0x363c10;
constexpr uintptr_t rglScrollbar_scroll             = 0x363f10;
constexpr uintptr_t rglSimpleTextBox_setWidth       = 0x36a270;
constexpr uintptr_t rglSlider_setAbsPos             = 0x371340;
constexpr uintptr_t rglSlider_getPercentage         = 0x3713c0;
constexpr uintptr_t rglTexture_ctor                 = 0x37dbe0;
constexpr uintptr_t rglCreateTextWidget             = 0x384fc0;
constexpr uintptr_t rglCreateImageWidget            = 0x3850b0;
constexpr uintptr_t rglCreateSimpleButtonWidget     = 0x3855a0;
constexpr uintptr_t rglCreateHorizontalSliderWidget = 0x385fa0;
constexpr uintptr_t rglCreateVerticalScrollbarWidget= 0x386d50;
constexpr uintptr_t rglCreateScrollableWidget       = 0x3871a0;
constexpr uintptr_t rglCreateCustomSizeButtonWidget = 0x388570;
constexpr uintptr_t rglCreateShortButtonWidget      = 0x388920;
constexpr uintptr_t rglCreateSimpleTextBoxWidget    = 0x38c320;
constexpr uintptr_t rglCreateTextBoxWidget          = 0x38c5b0;
constexpr uintptr_t rglWindowManager_setTooltipMesh = 0x392d60;
constexpr uintptr_t rglWindowManager_addTooltipLine = 0x392e30;
constexpr uintptr_t rglWindowManager_setTooltipPosition = 0x393160;
constexpr uintptr_t rglWindowManager_adjustTooltipFrame = 0x393350;
constexpr uintptr_t rglWindowManager_redrawTooltip  = 0x393720;
constexpr uintptr_t rglWindowManager_update         = 0x3941c0;

// ---------------------------------------------------------------------------
// Section 3.3: Dynamic Inventory 34 Hook Points + Independent Feature Patches
// ---------------------------------------------------------------------------

// 1. Save / Load & Troop Template Initialization (5)
constexpr uintptr_t mbGame_readTroops               = 0x0fd150;
constexpr uintptr_t mbGame_unload                   = 0x0f8ca0;
constexpr uintptr_t mbTroop_readStream              = 0x28b580;
constexpr uintptr_t mbGame_saveTroops_invLoop       = 0x0fb792; // resumes at 0x0fb7c2
constexpr uintptr_t mbGame_saveTroops_invResume     = 0x0fb7c2;
constexpr uintptr_t mbGame_loadTroops_errorCall     = 0x0fa4f1; // call rglLoadError (0x395b80) inside .pdata frame
constexpr uintptr_t mbGame_loadTroops_invLoop       = 0x0fa6de; // resumes at 0x0fa715
constexpr uintptr_t mbGame_loadTroops_invResume     = 0x0fa715;

// 2. mbTroopInventory & mbTroop (12)
constexpr uintptr_t mbTroopInventory_clear          = 0x28b1e0;
constexpr uintptr_t mbTroopInventory_getFirstFree   = 0x28b210;
constexpr uintptr_t mbTroopInventory_compactSort    = 0x28b240;
constexpr uintptr_t mbTroop_getNumInventorySlots    = 0x28c620;
constexpr uintptr_t mbTroop_getFirstFreeInvSlot     = 0x28c6e0;
constexpr uintptr_t mbTroop_setItem                 = 0x28c730;
constexpr uintptr_t mbTroop_unequipItem             = 0x28c790;
constexpr uintptr_t mbTroop_unequipItems            = 0x28c810;
constexpr uintptr_t mbTroop_equipItems              = 0x28c890;
constexpr uintptr_t mbTroop_equipItemSlot           = 0x28d1e0;
constexpr uintptr_t mbTroop_findSuitableItem        = 0x28d290;
constexpr uintptr_t mbTroop_sortInventoryByValue    = 0x28d710;

// 3. mbGame Global Inventory Operations (6)
constexpr uintptr_t mbGame_addItemToPlayer          = 0x10d840;
constexpr uintptr_t mbGame_addItemsToTroop          = 0x10dad0;
constexpr uintptr_t mbGame_removeItemsFromTroop     = 0x10db70;
constexpr uintptr_t mbGame_ensureTroopInvSpace      = 0x113850;
constexpr uintptr_t mbGame_addMerchandiseToTroop    = 0x113950;
constexpr uintptr_t mbGame_countItemsOfTroop        = 0x1142a0;

// 4. Mission, TempTroop, Hourly Heal, Refill/Discharge, Party Speed, Chest Horse (10 sites)
constexpr uintptr_t mbMission_storeInventory        = 0x15b190;
constexpr uintptr_t mbMission_synchInventory        = 0x15b280;
constexpr uintptr_t mbMission_replaceInventoryItem  = 0x15b370;
constexpr uintptr_t mbMetaMission_prepareEvent      = 0x1559f0;
constexpr uintptr_t mbInventoryWindow_open          = 0x1362b0;
constexpr uintptr_t mbParty_updateHour_lameLoop     = 0x1f63c4; // resumes at 0x1f648b
constexpr uintptr_t mbParty_updateHour_lameResume   = 0x1f648b;
constexpr uintptr_t mbGame_refillTroops             = 0x10deb0;
constexpr uintptr_t mbTroop_refillItems             = 0x28da30;
constexpr uintptr_t mbTroop_dischargeItems          = 0x28dbb0;
constexpr uintptr_t mbParty_calculateSpeed_invLoop  = 0x1f3964; // resumes at 0x1f3ac6
constexpr uintptr_t mbParty_calculateSpeed_invResume= 0x1f3ac6;
constexpr uintptr_t mbInvWindow_chestHorseCheck     = 0x13e293; // patch +3: 0x75 0x36 -> 0xEB 0x36

// 5. Script VM Pre-Dispatch & Extended WSE Opcodes (2)
constexpr uintptr_t mbStatement_execute             = 0x1fd7c0;
constexpr uintptr_t mbStatement_executeWSE          = 0x21b6b0;

// 6. Phase 2 & 3 Native List UI, Tooltip Comparison, Slot Undo & DX9 Lifecycle Hooks (18)
constexpr uintptr_t mbInventoryWindow_frameMove          = 0x137d10;
constexpr uintptr_t mbInventoryWindow_createInvGrid      = 0x13b4e0;
constexpr uintptr_t mbInventoryWindow_createEquipGrid    = 0x13b8f0;
constexpr uintptr_t mbInventoryWindow_updateGrids        = 0x13c590;
constexpr uintptr_t mbInventoryWindow_updateInvGrid      = 0x13c620;
constexpr uintptr_t mbInventoryWindow_updateEquipGrid    = 0x13c720;
constexpr uintptr_t mbInventoryWindow_updateArmor        = 0x13cc20;
constexpr uintptr_t mbInventoryWindow_updateGold         = 0x13d050;
constexpr uintptr_t mbInventoryWindow_updateGridActions  = 0x13d6a0;
constexpr uintptr_t mbInventoryWindow_updateItemAction   = 0x13e210;
constexpr uintptr_t mbInventoryWindow_showItemTooltip    = 0x138840;
constexpr uintptr_t mbSlots_set                          = 0x24ea10;
constexpr uintptr_t CD3DApplication_Reset3DEnvironment   = 0x09eba0;
constexpr uintptr_t CD3DApplication_MsgProc              = 0x09fc20;
constexpr uintptr_t CD3DApplication_RestoreDeviceObjects = 0x0a0840;
constexpr uintptr_t CD3DApplication_DeleteDeviceObjects  = 0x0a0b90;
constexpr uintptr_t rglWindowManager_clear               = 0x38fc80;
constexpr uintptr_t WSELuaManager_doMainScript         = 0x3a8bd0;
constexpr uintptr_t WSELuaManager_dtor                 = 0x3a3560;
constexpr uintptr_t WSELuaManager_onSave               = 0x3a4580;
constexpr uintptr_t WSELuaManager_onLoadSave           = 0x3a4680;
constexpr uintptr_t mbLoadSaveWindow_frameMove           = 0x145400;

} // namespace rva

// Exact verified prologue/patch byte expectations from mb_warband_wse2_x64.exe (WSE2 v1.1.5.9).
// Verified programmatically by tests/verify_prologues.py.
namespace prolog {

inline constexpr uint8_t WinMain[17]                         = { 0x40, 0x55, 0x56, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8d, 0xac, 0x24, 0x90, 0xf6, 0xff, 0xff };
inline constexpr uint8_t mbCoreGame_initialize[11]           = { 0x48, 0x89, 0x4c, 0x24, 0x08, 0x55, 0x48, 0x8d, 0x6c, 0x24, 0xb0 };
inline constexpr uint8_t mbCoreGame_parseModuleIniLine[14]   = { 0x40, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8d, 0xac, 0x24, 0x80, 0xab, 0xff, 0xff };
inline constexpr uint8_t mbGame_readTroops[17]               = { 0x48, 0x8b, 0xc4, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8d, 0x6c, 0x24, 0x80 };
inline constexpr uint8_t mbGame_unload[15]                   = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20 };
inline constexpr uint8_t mbTroop_readStream[13]              = { 0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57 };
inline constexpr uint8_t mbGame_saveTroops_invLoop[12]       = { 0x48, 0x8d, 0xbe, 0xa0, 0x01, 0x00, 0x00, 0xbd, 0x60, 0x00, 0x00, 0x00 };
inline constexpr uint8_t mbGame_loadTroops_errorCall[5]      = { 0xe8, 0x8a, 0xb6, 0x29, 0x00 };
inline constexpr uint8_t mbGame_loadTroops_invLoop[12]       = { 0x48, 0x8d, 0xbe, 0xa0, 0x01, 0x00, 0x00, 0xbd, 0x60, 0x00, 0x00, 0x00 };
inline constexpr uint8_t mbTroopInventory_clear[16]          = { 0x33, 0xc0, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00 };
inline constexpr uint8_t mbTroopInventory_getFirstFree[13]   = { 0x45, 0x33, 0xc0, 0x4c, 0x63, 0xca, 0x41, 0x8b, 0xc0, 0x85, 0xd2, 0x7e, 0x14 };
inline constexpr uint8_t mbTroopInventory_compactSort[13]    = { 0xb8, 0x60, 0x00, 0x00, 0x00, 0x85, 0xd2, 0x4c, 0x8b, 0xd1, 0x0f, 0x4e, 0xd0 };
inline constexpr uint8_t mbTroop_getNumInventorySlots[14]    = { 0x0f, 0xb6, 0x81, 0x28, 0x01, 0x00, 0x00, 0xc0, 0xe8, 0x04, 0xa8, 0x01, 0x74, 0x7d };
inline constexpr uint8_t mbTroop_getFirstFreeInvSlot[12]     = { 0x48, 0x83, 0xec, 0x28, 0x4c, 0x8b, 0xc9, 0xe8, 0x34, 0xff, 0xff, 0xff };
inline constexpr uint8_t mbTroop_setItem[13]                 = { 0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x81, 0xc1, 0xa0, 0x01, 0x00, 0x00 };
inline constexpr uint8_t mbTroop_unequipItem[14]             = { 0x48, 0x83, 0xec, 0x28, 0x48, 0x63, 0xc2, 0x4c, 0x8b, 0xd1, 0x4c, 0x8d, 0x1c, 0xc1 };
inline constexpr uint8_t mbTroop_unequipItems[16]            = { 0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x4c, 0x8b, 0xd9, 0x4c, 0x8d, 0x89, 0xb8, 0x09, 0x00, 0x00 };
inline constexpr uint8_t mbTroop_equipItems[14]              = { 0x48, 0x8b, 0xc4, 0x53, 0x41, 0x54, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xec, 0x68 };
inline constexpr uint8_t mbTroop_equipItemSlot[15]           = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x50 };
inline constexpr uint8_t mbTroop_findSuitableItem[15]        = { 0x48, 0x89, 0x5c, 0x24, 0x10, 0x44, 0x89, 0x4c, 0x24, 0x20, 0x44, 0x89, 0x44, 0x24, 0x18 };
inline constexpr uint8_t mbTroop_sortInventoryByValue[15]    = { 0x40, 0x57, 0x48, 0x83, 0xec, 0x60, 0x48, 0xc7, 0x44, 0x24, 0x30, 0xfe, 0xff, 0xff, 0xff };
inline constexpr uint8_t mbGame_addItemToPlayer[19]          = { 0x48, 0x8b, 0xc4, 0x57, 0x48, 0x81, 0xec, 0xc0, 0x00, 0x00, 0x00, 0x48, 0xc7, 0x40, 0xa0, 0xfe, 0xff, 0xff, 0xff };
inline constexpr uint8_t mbGame_addItemsToTroop[15]          = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18 };
inline constexpr uint8_t mbGame_removeItemsFromTroop[15]     = { 0x48, 0x89, 0x5c, 0x24, 0x10, 0x44, 0x89, 0x44, 0x24, 0x18, 0x48, 0x89, 0x4c, 0x24, 0x08 };
inline constexpr uint8_t mbGame_ensureTroopInvSpace[17]      = { 0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0x05, 0xdf, 0x45, 0x58, 0x00 };
inline constexpr uint8_t mbGame_addMerchandiseToTroop[15]    = { 0x48, 0x8b, 0xc4, 0x44, 0x89, 0x40, 0x18, 0x89, 0x50, 0x10, 0x48, 0x89, 0x48, 0x08, 0x55 };
inline constexpr uint8_t mbGame_countItemsOfTroop[14]        = { 0x48, 0x83, 0xec, 0x28, 0x48, 0x8b, 0x05, 0x95, 0x3b, 0x58, 0x00, 0x4c, 0x63, 0xda };
inline constexpr uint8_t mbMission_storeInventory[17]        = { 0x48, 0x8b, 0x05, 0xa9, 0xcc, 0x53, 0x00, 0x4c, 0x8b, 0xc9, 0x4c, 0x63, 0x80, 0x2c, 0x04, 0x00, 0x00 };
inline constexpr uint8_t mbMission_synchInventory[13]        = { 0x48, 0x8b, 0x05, 0xb9, 0xcb, 0x53, 0x00, 0x48, 0x8b, 0xd1, 0x4c, 0x8b, 0xc9 };
inline constexpr uint8_t mbMission_replaceInventoryItem[15]  = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18 };
inline constexpr uint8_t mbMetaMission_prepareEvent[15]      = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20 };
inline constexpr uint8_t mbInventoryWindow_open[15]          = { 0x48, 0x8b, 0xc4, 0x48, 0x89, 0x48, 0x08, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55 };
inline constexpr uint8_t mbParty_updateHour_lameLoop[13]     = { 0x49, 0x8b, 0xcb, 0xe8, 0x54, 0x62, 0x09, 0x00, 0x48, 0x63, 0xf8, 0x85, 0xc0 };
inline constexpr uint8_t mbGame_refillTroops[13]             = { 0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57 };
inline constexpr uint8_t mbTroop_refillItems[15]             = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18 };
inline constexpr uint8_t mbTroop_dischargeItems[17]          = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x4c, 0x8b, 0x1d, 0x6f, 0xa2, 0x40, 0x00 };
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
inline constexpr uint8_t CD3DApplication_Reset3DEnvironment[14]   = { 0x48, 0x8b, 0xc4, 0x48, 0x83, 0xec, 0x78, 0x80, 0x3d, 0x5e, 0x17, 0x5f, 0x00, 0x00 };
inline constexpr uint8_t CD3DApplication_MsgProc[15]              = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18 };
inline constexpr uint8_t CD3DApplication_RestoreDeviceObjects[16] = { 0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0xd9, 0x48, 0x8b, 0x0d, 0x48, 0xd3, 0x6c, 0x00 };
inline constexpr uint8_t CD3DApplication_DeleteDeviceObjects[20]  = { 0x48, 0x83, 0xec, 0x28, 0x80, 0x3d, 0x71, 0xf7, 0x5e, 0x00, 0x00, 0x74, 0x0d, 0x48, 0x8d, 0x0d, 0xf4, 0xdf, 0x67, 0x00 };
inline constexpr uint8_t rglWindowManager_clear[19]               = { 0x48, 0x89, 0x5c, 0x24, 0x20, 0x55, 0x48, 0x83, 0xec, 0x20, 0xf3, 0x48, 0x0f, 0x2c, 0x15, 0x41, 0x22, 0x25, 0x00 };
inline constexpr uint8_t rglWindowManager_adjustTooltipFrame[15]  = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18 };
inline constexpr uint8_t WSELuaManager_doMainScript[15]           = { 0x48, 0x8b, 0xc4, 0x57, 0x48, 0x81, 0xec, 0xb0, 0x01, 0x00, 0x00, 0x48, 0xc7, 0x44, 0x24 };
inline constexpr uint8_t WSELuaManager_dtor[14]                   = { 0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0x0d, 0xc3, 0x11, 0x37, 0x00, 0x48 };
inline constexpr uint8_t WSELuaManager_onSave[15]                 = { 0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x3f, 0x55, 0x37, 0x00, 0x00, 0x8b, 0xda };
inline constexpr uint8_t WSELuaManager_onLoadSave[15]             = { 0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x3f, 0x54, 0x37, 0x00, 0x00, 0x8b, 0xda };
inline constexpr uint8_t mbLoadSaveWindow_frameMove[16]           = { 0x48, 0x8b, 0xc4, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8d, 0x68, 0xb8 };

} // namespace prolog

} // namespace wse2inv
