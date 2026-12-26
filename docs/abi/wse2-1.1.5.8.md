# WSE2 1.1.5.8 x64 Binary ABI Reference

This document specifies the verified binary ABI, struct layouts, virtual tables, calling conventions, rendering internals, and engine heap contracts for **Mount & Blade: Warband Script Enhancer 2 (WSE2) x64 `v1.1.5.8`** (`mb_warband_wse2_x64.exe`).

For high-level architecture and module boundaries, see [architecture.md](../architecture.md). For user-facing configuration, VM opcodes, and savegame formats, see [modding-api.md](../modding-api.md). For build and verification instructions, see [README.md](../../README.md).

---

## 1. Scope, Verification Methodology & Source-of-Truth Division

- **Target binary**: `mb_warband_wse2_x64.exe` (PE32+ / x86-64, WSE2 `v1.1.5.8`).
- **Single-file layout**: `v1.1.5.8` is the sole empirically verified x64 binary baseline in this repository. Struct layouts, virtual table slots, engine behavioral contracts, and symbol mappings remain consolidated in this single document rather than split into a shared `common.md` until a second WSE2 release establishes cross-version invariants.
- **PDB TPI caution**: Official WSE2 PDB files contain stale incremental TPI type records carried over from earlier builds; several PDB-reported class sizes and member displacements disagree with live machine code. Every class size, field offset, calling convention, and vtable offset in this reference is verified against live executable disassembly (`operator new` allocation sizes and instruction displacements) and frozen runtime views enforced by `static_assert`s in [`src/core/game_types.hpp`](../../src/core/game_types.hpp). Fields known only from PDB records without independent machine-code verification are explicitly labeled `[PDB-observed]`. Unverified types (such as `rglBoardWidget` and `rglInventorySlotWidget`) are omitted rather than inferred.
- **Non-duplication boundary**: Volatile build coordinates—specifically the PE header identity constants (`kExpectedTimeDateStamp`, `kExpectedSizeOfImage`, `kOrigImageBase`), every function/global RVA (`rva::*`), and all `60` hook/patch machine-code prologue expectations (`prolog::*`)—live exclusively in [`src/core/rva.hpp`](../../src/core/rva.hpp). Verify them mechanically against a target binary with:

  ```bash
  uv run tests/verify_prologues.py --exe <path/to/mb_warband_wse2_x64.exe>
  ```

  The script also accepts a positional executable path or the `WSE2_EXE` environment variable.

---

## 2. Global Singletons, Arrays, Core Structs & Engine Heap Ownership

### 2.1 Global Address Semantics

All global coordinates reside in [`src/core/rva.hpp`](../../src/core/rva.hpp) under `namespace rva`. Distinguishing **pointer globals** (dereference once to obtain the object pointer) from **inline/static globals** (take the computed address directly) is mandatory.

#### Pointer Globals (Dereference Once)

| Symbol | Type | Notes |
| --- | --- | --- |
| `rva::g_game` | `mbGame*` | Active game state singleton. |
| `rva::g_mission` | `mbMission*` | Active mission state; `nullptr` outside scenes. |
| `rva::g_itemKinds` | `mbItemKind*` | Base pointer to item definition array (stride `0x750` / 1872 B). |
| `rva::g_defaultFont` | `rglFont*` | Primary UI font instance. |
| `rva::g_messagesFont` | `rglFont*` | Secondary/message UI font instance. |
| `rva::g_pD3DApp` | `CD3DApplication*` | Direct3D 9 application host object. |
| `rva::imp_D3DXCreateTextureFromMemEx` | Function pointer slot (IAT) | Dereference IAT slot to obtain `D3DXCreateTextureFromFileInMemoryEx`. |

#### Inline / Static Globals (Take Address Directly)

| Symbol | Type & Size | Notes |
| --- | --- | --- |
| `rva::g_numItemKinds` | `int32_t` (scalar) | Number of entries in `g_itemKinds`. |
| `rva::g_moduleName` | `rglString` (`0x48` B) | Active module short name. |
| `rva::g_modulePath` | `rglString` (`0x48` B) | Active module directory path. |
| `rva::g_scriptError` | `uint8_t` | VM error flag; back up across synchronous nested script calls. |
| `rva::g_skipStatement` | `int32_t` | VM statement-skip counter; back up across synchronous nested script calls. |
| `rva::g_stringManager` | `mbStringManager` | Module string table manager. |
| `rva::s_randSeed` | `uint32_t` | CRT LCG state: `s = s * 0x343fdU + 0x269ec3U; return (s >> 16) & 0x7fffU;`. |
| `rva::g_canEquipExtraFlag` | `uint8_t` | Secondary equipment-scoring flag read by `mbTroop::findSuitableItem`. |
| `rva::g_equipRandSeed` | `uint32_t` | Dedicated PRNG state mutated by `mbTroop::findSuitableItem`. |
| `rva::g_resourceManager` | `rglResourceManager` (`0x758` B) | Shader vector `m_shaders` spans begin `+0x4a0` to end `+0x4a8`. |
| `rva::g_windowManager` | `rglWindowManager` (`0xedc0` B) | UI hierarchy, focus, cursor, tooltip, and IME state. |
| `rva::g_languageManager` | `mbLanguageManager` (`0x110` B) | Localized CSV string lookup singleton. |
| `rva::g_skills` | `mbSkill[42]` (stride `0xe0` / 224 B) | Inline skill descriptor array. |
| `rva::g_invMgmtMaxSkill` | `int32_t` | Max level of `skl_inventory_management` (`g_skills[12] + 0xd8`). |
| `rva::g_inputManager` | `rglInputManager` (`0xca0` B) | Keyboard, mouse button, and axis polling state. |
| `rva::g_basicGame` | `mbBasicGame` (`0x361b0` B) | VM registers, trigger state, and global variables. |
| `rva::g_triggerParams` | `int64_t[16]` | Alias of `g_basicGame + 0x0170`. |
| `rva::g_triggerResult` | `int64_t` | Alias of `g_basicGame + 0x01f0`. |
| `rva::g_globalVars` | `mbSlots` | Alias of `g_basicGame + 0x0258`. |
| `rva::g_registers` | `int64_t[128]` | Alias of `g_basicGame + 0x0270`. |
| `rva::g_stringRegisters` | `rglString[128]` | Alias of `g_basicGame + 0x2670`. |
| `rva::g_itemModifiers` | `mbItemModifier[43]` (stride `0x98` B) | Per-modifier table: `+0x90 float priceFactor`, `+0x94 float rarity`. |
| `rva::g_gameScreen` | `mbGameScreen` | `m_windows[7]` at `+0x38` holds `mbInventoryWindow*`. |
| `rva::g_scriptManager` | `mbScriptManager` | `+0x00 mbScript* m_scripts` (stride `0xb0` B), `+0x08 int32_t m_numScripts`. |
| `rva::g_graphicsContext` | `rglGraphicsContext` (`0x1300` B) | Active D3D9 device pointer (`+0x08`) and Direct3D9Ex flag (`+0x11`). |
| `rva::g_screenWidth` | `int32_t` | Back-buffer width in pixels. |
| `rva::g_screenHeight` | `int32_t` | Back-buffer height in pixels. |
| `rva::g_tableauCharMatNo` | `int32_t` | Character preview tableau material index. |
| `rva::g_showCursorFlag` | `uint8_t` | Engine hardware/UI cursor visibility flag. |
| `rva::g_widescreenAspectComp` | `float` | `(4.0f / 3.0f) * (H / W)` (equals `0.75f` on 16:9 displays). |

### 2.2 Mandatory Engine CRT Heap Ownership

Any object whose lifetime or internal buffer may be freed, cleared, or resized by WSE2 must be allocated and released through WSE2's own CRT entry points in [`src/core/rva.hpp`](../../src/core/rva.hpp):

- `rva::op_new`: Scalar allocation (mandatory for `rglWidget` subclasses, `rglMesh`, `rglTexture`).
- `rva::op_delete`: Scalar deallocation. This entry point is a **5-byte jump thunk**: it is **callable only** and must never be inline-hooked.
- `rva::op_new_array`: Array allocation (mandatory for `rglTexture::m_textures` and heap-backed `rglString` buffers).
- `rva::op_delete_array`: Array deallocation.
- `rva::aligned_malloc`: Aligned allocation required for 16-byte-aligned types such as `rglScrollableWidget`.

Allocating engine-owned objects from a plugin DLL's private CRT heap causes cross-heap corruption and crashes during window teardown or mesh cleanup.

### 2.3 Core Game Data Layouts

All layouts below match `static_assert`s in [`src/core/game_types.hpp`](../../src/core/game_types.hpp).

#### `mbItem` (`8` B)

| Offset | Type | Field & Encoding |
| --- | --- | --- |
| `+0x00` | `int32_t` | `m_itemKindNo` (`-1` for empty slot). |
| `+0x04` | `uint32_t` | `m_itemFlags`: bits `24..31` store modifier `imod` (`0..42`, `kImodLame = 30`; out-of-range clamps to `0`). Low 24 bits encode consumed ammo (`flags & 0xFF`) or shield/horse hit points (`flags & 0xFFFF`). |

#### `mbTroopInventory` (`0x300` B) & `mbTroopEquipment` (`0x50` B)

- `mbTroopInventory`: `mbItem m_items[96]` (`96 * 8 = 0x300` B).
- `mbTroopEquipment`: `mbItem m_items[10]` (`10 * 8 = 0x50` B). Slot assignment: `0..3` weapons, `4..7` head/body/foot/hand armor, `8` horse, `9` hidden.

#### `mbTroop` (`0xa28` B)

| Offset | Type | Field & Encoding |
| --- | --- | --- |
| `+0x008` | `rglString` | `m_name` (`0x48` B). |
| `+0x128` | `uint64_t` | `m_flags` (`0x10` = `tf_hero`, `0x20` = skip auto-equip). |
| `+0x140` | `int32_t[4]` | `m_attributes`: `STR`, `AGI`, `INT`, `CHA`. |
| `+0x150` | `uint32_t[6]` | `m_skills`: 4-bit nibble-packed up to 48 skills: `(m_skills[idx >> 3] >> ((idx & 7) << 2)) & 0xF`. |
| `+0x198` | `int32_t` | `m_level`. |
| `+0x1a0` | `mbTroopInventory` | Fixed 96-slot inventory (`0x300` B). |
| `+0x4a0` | `int32_t` | `m_gold`. |
| `+0x9b8` | `mbTroopEquipment` | Fixed 10-slot equipment (`0x50` B). |

#### `mbPartyStack` (`0x1c` B) & `mbParty` (stride `0x5810` B)

- `mbPartyStack`: `+0x00 int32_t m_numTroops`, `+0x04 int32_t m_troopNo`, `+0x08 uint32_t m_flags` (bit 0 = `pmf_is_prisoner`), `+0x10 int32_t m_numWounded`.
- `mbParty` (verified fields): `+0x160 const mbPartyStack* m_stacks`, `+0x178 int32_t m_numStacks`.

#### `mbGame` (verified fields)

| Offset | Type | Field |
| --- | --- | --- |
| `+0x418` | `int32_t` | `mainPartyNo`. |
| `+0x42c` | `int32_t` | `playerTroopNo`. |
| `+0x430` | `int32_t` | `tempTroopNo`. |
| `+0x4f8` | `rglHashVector` | `partiesHashVector` (queried via `rva::rglHashVector_findParty`). |
| `+0x13e30` | `mbTroop*` | `troops` base array. |
| `+0x13e38` | `int32_t` | `numTroops`. |
| `+0x13e5c` | `float` | `merchantQuality`. |
| `+0x13f98` | `int32_t` | `lootTroopNo`. |

#### `mbMission` (verified fields)

| Offset | Type | Field |
| --- | --- | --- |
| `+0xc4` | `int32_t` | `playerHorseAgentNo`. |
| `+0xc8` | `mbTroopInventory` | `startingInventory` (`0x300` B). |
| `+0x3c8` | `mbTroopEquipment` | `startingEquipment` (`0x50` B). |
| `+0xa4d0` | `uint32_t` | `flags` (`kMtfBattleMode = 0x00000002`, `kMtfSynchInventory = 0x00010000`). |

#### `mbStatement` (`0x110` B), `mbScript` (`0xb0` B) & `rglStream`

- `mbStatement`: `+0x000 uint32_t m_opcode`, `+0x004 int32_t m_numOperands`, `+0x008 int64_t m_operands[32]`, `+0x108 int32_t m_endStatement`.
- `mbScript`: `+0x00 rglString m_id` (`0x48` B), followed by `0x68` B of metadata/body pointers.
- `rglStream` virtual table offsets:
  - `+0x28`: `writeUInt32(const uint32_t* value)`
  - `+0x30`: `writeInt32(const int32_t* value)`
  - `+0x78`: `readUInt32(uint32_t* out)`
  - `+0x80`: `readInt32(int32_t* out)`

---

## 3. `mbInventoryWindow` Layout, Virtual Table & Core Methods

`mbInventoryWindow` has total size `0xed8` B and inherits `mbGameWindow` (`0x68` B).

### 3.1 Window Modes & Battle-Baggage Predicate

`m_mode` (`+0x0008`) values:

- `0`: `iwm_view` (player inventory/equipment).
- `1`: `iwm_loot` (post-battle loot transfer).
- `2`: `iwm_trade` (merchant buying/selling).
- `3`: `iwm_chest` (container storage).
- `4`: `iwm_equip_other` (companion equipment).

Battle-baggage access check:

```cpp
m_sourceWindowNo == 0x0a && g_mission != nullptr &&
    (g_mission->flags & (kMtfBattleMode | kMtfSynchInventory)) != 0
```

A `m_sourceWindowNo` value of `100` denotes a dialog redirect (returned via `rva::mbMeetingRedirector_return`).

### 3.2 Virtual Table (`[0..10]`)

| Vtable Offset | Signature / Method | Contract & Notes |
| --- | --- | --- |
| `+0x00` | `~mbInventoryWindow()` | Scalar deleting destructor. |
| `+0x08` | `close()` | 12-byte tail-jump thunk into `rglWindowManager::clear`. Do not inline-hook; hook `rva::rglWindowManager_clear` instead. |
| `+0x10` | `loseFocus()` | Focus loss transition. |
| `+0x18` | `open()` | Builds native grids, initializes state (`rva::mbInventoryWindow_open`). |
| `+0x20` | `obtainFocus()` | Focus acquisition transition. |
| `+0x28` | `frameMove(float dt)` | Calls `rva::rglWindowManager_update` and polls widget `m_stateFlags`. No event-callback virtual exists (`rva::mbInventoryWindow_frameMove`). |
| `+0x30` | `reset()` | Empty `ret`. |
| `+0x38` | `save()` | Empty `ret`. |
| `+0x40` | `restore()` | Empty `ret`. Rendering executes inside `rglWindowManager`. |
| `+0x48` | `isFullscreen()` | Returns `true`. |
| `+0x50` | `hasCursor()` | Returns `true`. |

### 3.3 Member Offset Table (`+0x0008` through `+0x0ed0`)

| Offset | Type | Field |
| --- | --- | --- |
| `+0x0008` | `int32_t` | `m_mode` (`0..4`). |
| `+0x000c` | `int32_t` | `m_value` `[PDB-observed]`. |
| `+0x0010` | `int32_t` | `m_object2`. |
| `+0x0014` | `int32_t` | `m_object` / `otherTroopNo`. |
| `+0x0018` | `int32_t` | `m_sourceWindowNo`. |
| `+0x0020` | `rglString` | `m_text` (`0x48` B) `[PDB-observed]`. |
| `+0x0068` | `rglContainerWidget*[2]` | `m_inventoryGridWidgets`. |
| `+0x0078` | `rglScrollableWidget*[2]` | `m_scrollableWidgets`. |
| `+0x0088` | `rglContainerWidget*[2]` | `m_equipmentGridWidgets`. |
| `+0x0098` | `rglWidget*[2]` | `m_goldWidgets`. |
| `+0x00a8` | `rglWidget*[2]` | `m_nameWidgets`. |
| `+0x00b8` | `rglWidget*[4]` | `m_hingeWidgets`. |
| `+0x00d8` | `rglWidget*[2][96]` | `m_inventorySlotWidgets` (`0x600` B) `[PDB-observed]`. |
| `+0x06d8` | `uint32_t[2][96]` | `m_inventoryFlags` (`0x300` B). |
| `+0x09d8` | `int32_t[2][96]` | `m_inventoryPrices` (`0x300` B). |
| `+0x0cd8` | `int32_t` | `m_numInventoryGrids`. |
| `+0x0cdc` | `int32_t` | `m_numEquipmentGrids`. |
| `+0x0ce0` | `rglContainerWidget*` | `m_popupWidget`. |
| `+0x0ce8` | `rglWidget*[2][10]` | `m_equipmentSlotWidgets` (`0xa0` B). |
| `+0x0d88` | `uint32_t[2][10]` | `m_equipmentFlags` (`0x50` B). |
| `+0x0dd8` | `int32_t[2][10]` | `m_equipmentPrices` (`0x50` B). |
| `+0x0e28` | `rglWidget*` | `m_totalCostWidget`. |
| `+0x0e30` | `rglWidget*[2][4]` | `m_armorRatingWidgets` (`0x40` B). |
| `+0x0e70` | `rglWidget*[2]` | `m_characterButtonWidgets`. |
| `+0x0e80` | `rglWidget*[2]` | `m_characterShadowButtonWidgets`. |
| `+0x0e90` | `int32_t` | `m_totalCost`. |
| `+0x0e98` | `rglSimpleButtonWidget*` | `m_leaveButtonWidget` (vanilla has no Cancel or Reset button). |
| `+0x0ea0` | `int32_t` | `m_draggingItem`. |
| `+0x0ea4` | `mbItem` | `m_draggedItem` (`8` B). |
| `+0x0eac` | `bool` | `m_draggedItemIsBorrowed`. |
| `+0x0eb0` | `int32_t` | `m_draggedItemPrice`. |
| `+0x0eb4` | `int32_t` | `m_draggedSourceGridType`. |
| `+0x0eb8` | `int32_t` | `m_notEnoughMoneyQuestionResult`. |
| `+0x0ebc` | `int32_t` | `m_dumpQuestionResult`. |
| `+0x0ec0` | `bool` | `m_isMainPartyTroop`. |
| `+0x0ec4` | `int32_t[2]` | `m_characterRotations`. |
| `+0x0ed0` | `rglWidget*` | `m_equipmentPanelBackgroundWidget`. |

### 3.4 Troop Resolution & `iwm_equip_other` Normalization

Vanilla `mbInventoryWindow` has no standalone `m_selectedTroopNo` field. Grid index `0` resolves to `g_game->playerTroopNo`, and grid index `1` resolves to `m_object` (`+0x0014`). Normalizing `m_mode == 4` (`iwm_equip_other`) into `m_mode == 0` (`iwm_view`) with `otherTroopNo = g_game->tempTroopNo` (restored on window close) enables unified three-pane companion equipment editing using the native preview and grid infrastructure.

### 3.5 Key Method Contracts

| Method | Signature & Behavioral Contract |
| --- | --- |
| `open` | Initializes window grids, character previews, and drag state (`rva::mbInventoryWindow_open`). |
| `frameMove` | Calls `rglWindowManager::update` and processes widget interactions (`rva::mbInventoryWindow_frameMove`). |
| `createInventoryGridWidget` | Constructs an inventory grid container and scrollable viewport (`rva::mbInventoryWindow_createInvGrid`). |
| `createEquipmentGrid` | Constructs an equipment slot grid (`rva::mbInventoryWindow_createEquipGrid`). |
| `updateGrids` | Refreshes all visible inventory and equipment grids (`rva::mbInventoryWindow_updateGrids`). |
| `updateInventoryGrid` | Re-syncs inventory slot widgets, flags, and prices for one grid (`rva::mbInventoryWindow_updateInvGrid`). |
| `updateEquipmentGrid` | Re-syncs equipment slot widgets, flags, and prices for one grid (`rva::mbInventoryWindow_updateEquipGrid`). |
| `updateSlot` | Updates a single slot widget thumbnail and flag state (`rva::mbInventoryWindow_updateSlot`). |
| `updateArmor` | Computes total encumbrance across equipment slots `0..7` only. Ammo weight scales by `(maxAmmo - consumed) / maxAmmo`. Shields count toward armor/weight if and only if `hitPointsRaw > 0` (`rva::mbInventoryWindow_updateArmor`). |
| `updateGold` | Formats and assigns displayed troop gold totals (`rva::mbInventoryWindow_updateGold`). |
| `updateCharacterImage` | Refreshes the 3D character tableau preview (`rva::mbInventoryWindow_updateCharImg`). |
| `resizeCharacterImage` | `void (*)(MbInventoryWindow* self, RglWidget** btn, int32_t tableauMatNo)` — **3 parameters** (`rva::mbInventoryWindow_resizeCharImg`). |
| `updateGridActions` | Dispatches click/drag/drop state transitions across grids (`rva::mbInventoryWindow_updateGridActions`). |
| `updateItemAction` | Evaluates valid drag-drop target actions for an item (`rva::mbInventoryWindow_updateItemAction`). |
| `showItemTooltip` | `void (*)(MbInventoryWindow* self, const MbItem* item, const RglVector2* pos, int32_t gridType, int32_t slotNo, int32_t pricePercent)` — **6 parameters**. `gridType`: `-1` none, `0` player inventory, `1` other inventory, `2` player equipment, `3` other equipment. Swap and restore `g_game->playerTroopNo` around the call when evaluating attribute/skill requirements for a non-player companion (`rva::mbInventoryWindow_showItemTooltip`). |
| `addCost` | Adjusts `m_totalCost` and refreshes `m_totalCostWidget` (`rva::mbInventoryWindow_addCost`). |
| `chestHorseCheck` | Patch site `rva::mbInvWindow_chestHorseCheck` (`+3`: `JNE` -> `JMP` relative `+0x36`). Removes the restriction blocking horses (`itemType == 1`) from storage in `m_mode == 3` (`iwm_chest`). |

---

## 4. Native `rglWidget` Hierarchy, Flags, Vtables, Factories & 3D Mesh Internals

### 4.1 Verified Runtime Class Sizes & Subclass Fields

Standalone `rglVerticalScrollbarWidget`, `rglHorizontalSliderWidget`, `rglTextWidget`, and `rglMeshWidget` classes do not exist in `mb_warband_wse2_x64.exe`; their factories return parameterized instances of the base classes listed below.

| Class | Size | Verified Subclass Offsets & Notes |
| --- | --- | --- |
| `rglWidget` | `0x278` B | Base UI object (see Section 4.2). |
| `rglContainerWidget` | `0x2e0` B | Children vector: begin `+0x2c0`, end `+0x2c8`. `vfunc_070` clips child widgets to container bounds. |
| `rglPopupWidget` | `0x2e8` B | Inherits `rglContainerWidget`. |
| `rglScrollableWidget` | `0x7b0` B | **16-byte aligned** (allocate via `rva::aligned_malloc`). `+0x780 vScrollbar`, `+0x790 scrollPlate` (`rglContainerWidget*`). |
| `rglScrollbarWidget` | `0x448` B | `+0x430 int32_t direction` (`0` = horizontal, `1` = vertical), `+0x434 float handleLength`, `+0x438 float handleRatio`. |
| `rglButtonWidget` | `0x280` B | Base button widget. |
| `rglSimpleButtonWidget` | `0x288` B | `+0x278 int32_t buttonState`, `+0x280 bool isDown`, `+0x284 int32_t buttonFlags`. |
| `rglImageButtonWidget` | `0x288` B | Image-backed button widget. |
| `rglImageWidget` | `0x278` B | Same size as `rglWidget`. |
| `rglSliderWidget` | `0x288` B | `+0x27c float range`. Base mesh `slider_hor` width is `0.25f`; track occupies `meshes[0]`, knob occupies `meshes[4]`. |
| `rglTextBoxWidget` | `0x2a0` B | PDB records conflict at base `m_focusTimer` (`+0x280`). Verified live offsets: `+0x290 bool mouseInside`, `+0x291 bool focused`, `+0x292 bool clearOnFirstClick`, `+0x294 int32_t maxLength`, `+0x298 bool isNumeric` (numeric mode clamps to `[min, max)`). |
| `rglMetaMeshWidget` | `0x280` B | Meta-mesh display widget. |

### 4.2 `rglWidget` Member Offsets & Coordinate Space

RGL UI coordinates use a bottom-left origin with `x` in `[0.0, 1.0]` and `y` in `[0.0, 0.75]`. The orthographic UI camera sits at `Z = +400` looking toward `-Z`.

| Offset | Type | Field & Notes |
| --- | --- | --- |
| `+0x00d8` | `uint32_t` | `m_stateFlags` (edge-triggered interaction bits; see Section 4.3). |
| `+0x014c` | `RglVector2` | `m_scale`. |
| `+0x0154` | `RglVector2` | `m_absPos` (computed screen-space origin). |
| `+0x015c` | `RglVector2` | `m_relPos` (parent-relative origin). |
| `+0x0164` | `RglVector2` | `m_upperRight` (local hit-box/clip upper-right corner). |
| `+0x016c` | `RglVector2` | `m_lowerLeft` (local hit-box/clip lower-left corner). |
| `+0x0174` | `uint32_t` | `m_flags` (visibility/interaction bits; see Section 4.3). |
| `+0x0178` | `rglMesh*[10]` | `m_meshes`: slot `0` = background/well; `{1, 2, 3, 4, 7, 9}` = up to 6 item/equipment submeshes; `3` = button down/selected; `4` = button idle; `5` = hover overlay; `6` (`+0x1a8`) = text mesh; `8` = border. |
| `+0x01c8` | `bool[10]` | `m_meshesInUse`. |
| `+0x01d2` | `bool` | `m_highlighted`. |
| `+0x01e0` | `rglString` | `m_text` (`0x48` B). |
| `+0x0228` | `RglVector2` | `m_textPosition`. |
| `+0x0230` | `RglVector2` | `m_textSize`. |
| `+0x023c` | `uint32_t` | `m_textFlags` (see Section 4.3). |
| `+0x0240` | `uint32_t` | `m_textColor` (ARGB). |
| `+0x0244` | `uint32_t` | `m_textHighlightColor` (ARGB). |
| `+0x0258` | `int32_t` | `m_intValue`. |
| `+0x025c` | `int32_t` | `m_intValueMin`. |
| `+0x0260` | `int32_t` | `m_intValueMax`. |
| `+0x0264` | `float` | `m_floatValue`. |
| `+0x0268` | `float` | `m_floatValueMin`. |
| `+0x026c` | `float` | `m_floatValueMax`. |
| `+0x0270` | `float` | `m_zOffset`. |

### 4.3 Flag Bit Tables

#### `m_flags` (`+0x0174`)

- `0x00000001` (bit 0): Hidden.
- `0x00000002` (bit 1): Disabled.

#### `m_stateFlags` (`+0x00d8`)

| Mask | Meaning |
| --- | --- |
| `0x00001` | Mouse moved over widget. |
| `0x00002` | Hover enter. |
| `0x00004` | Hover leave. |
| `0x00008` | Left mouse button up. |
| `0x00010` | Left mouse button down. |
| `0x00020` | Right mouse button up. |
| `0x00040` | Right mouse button down. |
| `0x01000` | Key input received. |
| `0x10000` | Action triggered (button press, value commit, etc.). |

#### `m_textFlags` (`+0x023c`)

| Mask | Constant | Behavior |
| --- | --- | --- |
| `0x00000001` | `kTextFlagButtonVCenter` | Button-specific vertical centering. |
| `0x00000002` | `kTextFlagAutoHeight` | Expands height to fit rendered text. |
| `0x00000004` | `kTextFlagLeftAlign` | Left-aligned text. |
| `0x00000008` | `kTextFlagRightAlign` | Right-aligned text. |
| `0x00000010` | `kTextFlagCenterAlign` | Horizontally centered text. |
| `0x00000100` | `kTextFlagMultiline` | Enables line wrapping. |
| `0x00001000` | `kTextFlagVerticalCenter` | Vertical centering. |
| `0x00004000` | `kTextFlagSingleLine` | Constrains rendering to a single line. |
| `0x00010000` | `kTextFlagSideMargin` | Instructs `rglFont::makeTextMesh` to add a `0.25 * textSize.x` inner margin (vanilla `tf_with_outline` bit). Applying this flag with `updateTextMesh()` prevents `rglFont::addCharQuad` narrow-preshift glyph clipping without triggering `setText`'s outline material swap. |

`rglFont::drawText` places glyphs across vertical span `[y - 0.27 * h, y + 0.63 * h]` relative to the baseline `y` and font height `h`.

### 4.4 Virtual Table Offsets & MSVC x64 Hidden `sret` ABI

Under the MSVC x64 ABI, functions returning structs larger than 8 bytes (or non-trivial types such as `rglString`) accept a hidden output pointer (`sret`):

- **Member functions**: `rcx` = `this`, **`rdx` = `sret`**, explicit parameters start at **`r8`**.
- **Free functions**: **`rcx` = `sret`**, explicit parameters start at **`rdx`**.

#### `rglWidget` Vtable

| Offset | Method | Signature / ABI Notes |
| --- | --- | --- |
| `+0x020` | `setTooltipText` | `void (this, const rglString* text, bool centered)`. |
| `+0x078` | `setIntValue` | `void (this, int32_t value)`. |
| `+0x080` | `getIntValue` | `int32_t (this)`. |
| `+0x098` | `setFloatValue` | `void (this, float value)`. |
| `+0x0a0` | `getFloatValue` | `float (this)`. |
| `+0x0a8` | `hasState` | `bool (this, uint32_t mask)`. |
| `+0x0b0` | `clearStates` | `void (this)`. |
| `+0x0b8` | `checkState` | `bool (this, uint32_t mask)`. |
| `+0x0f0` | `setUpperRight` | `void (this, const RglVector2* v)`. |
| `+0x0f8` | `setLowerLeft` | `void (this, const RglVector2* v)`. |
| `+0x100` | `setTextSize` | `void (this, const RglVector2* v)`. |
| `+0x108` | `setTextPosition` | `void (this, const RglVector2* v)`. |
| `+0x110` | `setTextFlags` | `void (this, uint32_t flags)`. |
| `+0x130` | `setMesh` | `void (this, int32_t slot, rglMesh* mesh)`. |
| `+0x168` | `loseFocus` | `void (this)`. |
| `+0x170` | `obtainFocus` | `void (this)`. |
| `+0x178` | `updateTextMesh` | **`RglVector2* (this, RglVector2* sret)`** — hidden `sret` in `rdx`. |
| `+0x180` | `setTextColor` | `void (this, uint32_t argb)`. |
| `+0x188` | `setTextHighlightColor` | `void (this, uint32_t argb)`. |
| `+0x198` | `setText` | **`RglVector2* (this, RglVector2* sret, const rglString* text)`** — hidden `sret` in `rdx`; `text` shifts to `r8`. |
| `+0x1a0` | `getText` | **`rglString* (this, rglString* sret)`** — hidden `sret` in `rdx`. |
| `+0x1b8` | `hide` | `void (this)`. |
| `+0x1c0` | `show` | `void (this)`. |
| `+0x1c8` | `disable` | `void (this)`. |
| `+0x1d0` | `enable` | `void (this)`. |
| `+0x1f0` | `setPosition` | `void (this, const RglVector2* pos)`. |
| `+0x1f8` | `setScale` | `void (this, const RglVector2* scale)`. |
| `+0x200` | `setColorAlpha` | `void (this, uint32_t argb)`. |
| `+0x208` | `setColor` | `void (this, uint32_t rgb)`. |
| `+0x210` | `setAlpha` | `void (this, uint32_t alpha)`. |

#### `rglContainerWidget` & `rglScrollbarWidget` Extensions

- `rglContainerWidget`: `+0x230 clearChildren()`, `+0x238 addChild(rglWidget* child)`, `+0x248 removeChild(rglWidget* child, bool destroy)`.
- `rglScrollbarWidget`: `+0x230 setHandleSize(float size)`.

### 4.5 Factory Functions & IME State

Engine widget factories reside in [`src/core/rva.hpp`](../../src/core/rva.hpp): `rglCreateTextWidget`, `rglCreateImageWidget`, `rglCreateSimpleButtonWidget`, `rglCreateHorizontalSliderWidget`, `rglCreateVerticalScrollbarWidget`, `rglCreateScrollableWidget`, `rglCreateCustomSizeButtonWidget`, `rglCreateShortButtonWidget`, `rglCreateSimpleTextBoxWidget`, and `rglCreateTextBoxWidget`.

When an `rglTextBoxWidget` gains focus, `rglWindowManager::typing` (`+0x34b0`) toggles to `true`, enabling Win32 IMM/IME text composition and suppressing global gameplay hotkeys until focus clears.

### 4.6 3D Mesh, Material, Shader & `rglMetaMesh` Internals

- **Class sizes**: `rglMesh` = `0x368` B, `rglMaterial` = `0x278` B.
- **Verified `rglMesh` offsets**:
  - `+0xb0`: `rglMaterial* m_material`.
  - `+0xc0`: `uint32_t m_materialColor` (ARGB tint applied to vertex/material color).
  - `+0x128` / `+0x130`: Position/vertex buffer span (`begin` / `end`, 24 B stride per entry).
  - `+0x1a0`: Frame vertex array pointer; `+0x1b0 int32_t numFrames` (frame entry stride `0x30`, inner vertex span `begin +0x00` / `end +0x08`, 12 B stride per vertex).
  - `+0x21c`: Dirty vertex-buffer flag (`1` forces GPU buffer rebuild).
  - `+0x355`: `m_renderOrderUpdated` / render-cache valid flag (set to `0` after color, vertex, or material changes).
- **Verified `rglMaterial` offsets**:
  - `+0x58`: `uint32_t m_flags` (blend mode bits `0x700`: mode `1` = `0x100` `SRCALPHA`/`INVSRCALPHA`; mode `7` = `0x700` **disables blending when alpha equals `0xFF`**).
  - `+0x68`: `rglString m_shaderName`.
  - `+0x238`: `rglTexture* m_diffuseTexture`.
- **Verified `rglShader` offsets**:
  - `+0x08`: `rglString m_name` (`rglResource::m_name`).
  - `+0x58`: `uint32_t m_flags` (bit 31 `0x80000000` marks skinned shaders; skip for UI quads).
  - `+0x148`: `rglString m_techniqueName`.
  - `+0x190`: `void* m_technique` (must be non-null).
- **Render-order bucket formula** (`rglMesh::updateRenderOrder`):

  ```cpp
  int bucket = (((materialFlags >> 24) - 8) & 0xF) + (isTransparent ? 4 : 0);
  ```

  Valid buckets observed in UI rendering: `4, 5, 8, 9, 13, 14, 18`.
- **Blend mode pitfall**: Inheriting flags from the default font material may retain blend mode `7` (`0x700`), which bypasses alpha blending whenever alpha is `0xFF`. Mask off `0x700` and force `0x100` (mode `1`) for RGBA atlas materials.
- **`mbItem::getInventoryMetaMesh` ownership transfer & shell teardown**:
  1. Call `rva::mbItem_getInventoryMetaMesh(&previewItem, fitSize, ownerTroopNo)` to obtain a heap-allocated `rglMetaMesh*`.
  2. Read LOD 0 mesh pointers from `mm + 0x48` (`begin`) to `mm + 0x50` (`end`) and transfer up to 6 submeshes into widget mesh slots `{1, 2, 3, 4, 7, 9}` (leaving slot `0` for background/well, `6` for text, `8` for border).
  3. Tear down the remaining `rglMetaMesh` shell in exact order:
     1. Call `rva::rglMetaMesh_clearLods(mm)`.
     2. Read `void* strBuf = *(void**)(mm + 0x118)`; if non-null and not equal to `mm + 0x128` (SSO buffer), call `rva::op_delete_array(strBuf)`.
     3. For `lod` in `0..4`, invoke `rva::rglVector_rglMesh_dtor(mm + 0x48 + lod * 0x18)`.
     4. Call `rva::op_delete(mm)`.

---

## 5. Pricing, `mbSlots::set` Undo, Script State, `rglString`, Localization, Skills, Tooltips & `mbItemKind`

### 5.1 Pricing & Mapped Script Execution

- `rva::mbGame_getBuySellPrice`: 6-argument helper computing buy/sell item pricing with trade skill and merchant factors.
- `rva::mbGame_executeMappedScript`: Dispatches module script callbacks by mapped ID; pricing and inventory hooks use IDs `7..10`.

### 5.2 `mbSlots::set` Undo & VM Backup Region

- All `*_set_slot` VM opcodes and mutations to `g_basicGame.m_globalVariables` (`+0x258`) converge through `rva::mbSlots_set` (reads converge through `rva::mbSlots_get`).
- Hook-based undo records the first write per `(slotsObj, slotNo) -> prevVal` pair only while an explicit nesting-depth counter is greater than zero. Replay invokes the unhooked trampoline so undo writes do not re-enter recording.
- Before invoking synchronous script callbacks from UI or engine hooks, back up and restore:
  - `g_basicGame + 0x0170` (`m_triggerParams`, `int64_t[16]`)
  - `g_basicGame + 0x01f0` (`m_triggerResult`, `int64_t`)
  - `g_basicGame + 0x0270` (`m_registers`, `int64_t[128]`)
  - `g_basicGame + 0x2670` (`m_stringRegisters`, `rglString[128]`)
  - `rva::g_scriptError` (`uint8_t`)
  - `rva::g_skipStatement` (`int32_t`)

### 5.3 `rglString` (`0x48` B) & `sret` Helpers

| Offset | Type | Field |
| --- | --- | --- |
| `+0x00` | `int32_t` | `m_unk0`. |
| `+0x04` | `uint32_t` | Padding. |
| `+0x08` | `char*` | `m_buffer` (points to `m_staticBuffer` or engine heap). |
| `+0x10` | `int32_t` | `m_capacity`. |
| `+0x14` | `int32_t` | `m_length`. |
| `+0x18..+0x47` | `char[48]` | `m_staticBuffer` (48-byte SSO storage). |

Helpers in [`src/core/rva.hpp`](../../src/core/rva.hpp): `rglString_ctorCstr`, `rglString_dtor`, `rglString_assignCopy`, and `rglString_assignCstr`.

Functions returning `rglString` by value require the MSVC x64 hidden `sret` pointer (`rcx` for free functions, `rdx` for member methods): `rva::mbGame_getCurrencyString`, `rva::mbItem_getName`, and `rva::rglClipboardTake`.

### 5.4 Localization (`mbLanguageManager`) & Skills (`mbSkill`)

- `mbLanguageManager` (`0x110` B at `rva::g_languageManager`): Automatically loads `languages/<lang>/*.csv`. `rva::mbLanguageManager_tryGetText` returns `nullptr` on a missing key; `rva::mbLanguageManager_getText` returns a fallback string.
- `mbSkill` (stride `0xe0` B in `rva::g_skills`): `rva::mbSkill_getName` performs a dynamic lookup by `m_id`, falling back to `m_name`. Verified 0-based skill indices:

  | Index | Constant | Skill |
  | --- | --- | --- |
  | `0` | `kSkillTrade` | Trade |
  | `12` | `kSkillInvManagement` | Inventory Management |
  | `24` | `kSkillRiding` | Riding |
  | `26` | `kSkillShield` | Shield |
  | `33` | `kSkillPowerDraw` | Power Draw |
  | `34` | `kSkillPowerThrow` | Power Throw |

### 5.5 `rglWindowManager` (`0xedc0` B) & Tooltip Pipeline

| Offset | Type | Field & Notes |
| --- | --- | --- |
| `+0x0018` | `rglWidget*` | `m_focusedWidget`. |
| `+0x0020` | `RglVector2` | `cursorPos`. |
| `+0x0d10` | `rglMesh*` | `tooltipMesh` (single shared instance). |
| `+0x1098` | `rglString[80]` | `tooltipLines` (hard cap of 80 lines, `0x1680` B). |
| `+0x2718` | `bool[80]` | `tooltipCentered`. |
| `+0x2768` | `float[80]` | `tooltipFontSizes`. |
| `+0x28a8` | `uint32_t[80]` | `tooltipColors`. |
| `+0x29e8` | `int32_t` | `tooltipCurLine`. |
| `+0x29ec` | `float` | `maxLineW` (internal accumulator). |
| `+0x29f0` | `float` | `curLeftX` (internal accumulator). |
| `+0x29f8` | `rglMesh` | `tooltipFrameMesh` (inline `0x368` B). |
| `+0x2d60` | `rglMesh*[]` | `tooltipFrameCornerMesh` array. |
| `+0x347c` | `uint32_t` | `tooltipBorderColor`. |
| `+0x3480` | `uint32_t` | `tooltipBgColor`. |
| `+0x3488` | `RglVector2` | `tooltipPosition`. |
| `+0x3490` | `float` | `tooltipScale`. |
| `+0x34b0` | `bool` | `typing` (Win32 IMM/IME active flag). |
| `+0x34b4` | `int32_t` | `scrollAmount` (UI mouse-wheel delta). |

Tooltip construction pitfalls:

1. `rva::rglWindowManager_addTooltipLine` appends into the 80-line single-instance arrays without dynamic reallocation; clamp `tooltipCurLine` to `80`.
2. **`rva::rglWindowManager_redrawTooltip` does not reset its width/offset accumulators.** Write `*(float*)(wm + 0x29ec) = 0.0f` and `*(float*)(wm + 0x29f0) = -0.03f` immediately before calling `redrawTooltip`.
3. **Pass `alignMode = 0` to `rva::rglWindowManager_setTooltipPosition`.** `alignMode == 2` triggers widescreen center-outward horizontal stretching. When native auto-shrink did not trigger (`tooltipScale >= 0.999f`), write the exact anchor directly to `tooltipPosition` (`+0x3488`) after the call.

### 5.6 `mbItemKind` (`0x750` B) & Item Helper Bitmasks

| Offset | Type | Field |
| --- | --- | --- |
| `+0x000` | `rglString` | `pluralName`. |
| `+0x048` | `rglString` | `name`. |
| `+0x090` | `rglString` | `id`. |
| `+0x0d8` | `int32_t[]` | `factions`. |
| `+0x118` | `int32_t` | `numFactions`. |
| `+0x6c0` | `uint64_t` | `properties` (low byte `properties & 0xFF` is `itemType`). |
| `+0x6c8` | `uint64_t` | `capabilities`. |
| `+0x6d0` | `int32_t` | `value`. |
| `+0x6e0` | `int32_t` | `hitPoints`. |
| `+0x6e4` | `int32_t` | `difficulty`. |
| `+0x6e8` | `int32_t` | `speedRating`. |
| `+0x6ec` | `int32_t` | `missileSpeed`. |
| `+0x6f0` | `int32_t` | `headArmor`. |
| `+0x6f4` | `int32_t` | `bodyArmor`. |
| `+0x6f8` | `int32_t` | `legArmor`. |
| `+0x6fc` | `float` | `weight`. |
| `+0x700` | `int32_t` | `weaponLength`. |
| `+0x704` | `int32_t` | `maxAmmo`. |
| `+0x708` | `int32_t` | `thrustDamageRaw`. |
| `+0x70c` | `int32_t` | `swingDamageRaw`. |
| `+0x714` | `int32_t` | `abundance`. |
| `+0x718` | `float` | `abundanceFactor`. |

- **Item type enum (`properties & 0xFF`)**: `1` horse, `2` one-handed, `3` two-handed, `4` polearm, `5` arrows, `6` bolts, `7` shield, `8` bow, `9` crossbow, `10` thrown, `11` goods, `12` head armor, `13` body armor, `14` foot armor, `15` hand armor, `16` pistol, `17` musket, `18` bullets, `19` animal, `20` book.
- **Property bitmasks (`m_properties`)**: `0x00001000` (`itp_unique`), `0x00002000` (`itp_always_loot`), `0x00010000` (`itp_merchandise`), `0x00080000` (`itp_food`), `0x00200000` (`itp_two_handed`), `0x02000000` (`itp_consumable`, bit 25), `0x10000000` (`itp_cant_use_on_horseback`, bit 28), `0x80000000` (`itp_couchable`, bit 31), `0x400000000` (no player refill, bit 34 — skipped by `mbTroop::refillItems` for the player).
- **Polearm slash capabilities mask (`m_capabilities`)**: `0x200` (`itcf_overswing_polearm`) | `0x400` (`itcf_slashright_polearm`) | `0x800` (`itcf_slashleft_polearm`) | `0x0010000000000000` (`itcf_horseback_slash_polearm`). Strictly excludes `0x0020000000000000` (`itcf_overswing_spear`).
- **Damage encoding**: value = `raw & 0xFF`; type = `(raw >> 8) & 3` (`0` cut, `1` pierce, `2` blunt).
- **Category predicates**:
  - `ProvidesAmmoType(t)`: `t <= 18 && ((0x40460U >> t) & 1U) != 0` (arrows, bolts, bullets).
  - `IsOrChargesAmmoType(t)`: true for arrows, bolts, crossbow, thrown, pistol, musket, bullets.
  - `UsesHitPointsLow16Type(t)`: true for horse, shield, animal.
- **Modifier-adjusted `mbItem` getters**: `mbItem_getValue`, `mbItem_getHeadArmor`, `mbItem_getBodyArmor`, `mbItem_getLegArmor`, `mbItem_getDifficulty`, `mbItem_getDamage`, `mbItem_getMaxHitPoints`, `mbItem_getMaxAmmo`, `mbItem_getRemainingAmmo`, `mbItem_setAmmo`, `mbItem_setModifier`, `mbItem_setModifierQuality`, `mbItem_isOrChargesAmmo`, `mbItem_refill`, `mbItem_initializeFlags`, and `mbItemKind_providesAmmo`.

---

## 6. Input (`rglInputManager`), `CD3DApplication::MsgProc` & `mbLoadSaveWindow`

### 6.1 `rglInputManager` (`0xca0` B)

- `+0x0018`: `int32_t keyDown[256]` (current-frame key/button state).
- `+0x0418`: `int32_t keyPrevDown[256]` (previous-frame state; click edge = `down && !prev`, release edge = `!down && prev`).
- DirectInput / RGL key codes span `0x01..0xEF`. Verified codes: `Esc 0x01`, `Q 0x10`, `E 0x12`, `Return 0x1C`, `LCtrl 0x1D`, `LShift 0x2A`, `V 0x2F`, `RShift 0x36`, `LAlt 0x38`, `NumpadEnter 0x9C`, `RCtrl 0x9D`, `RAlt 0xB8`, `LMB 0xE0`, `RMB 0xE1`.
- UI scroll-wheel deltas are consumed through `rglWindowManager::scrollAmount` (`+0x34b4`), not raw input axes.

### 6.2 `CD3DApplication::MsgProc`

- **Windowed-mode single-tap `Alt` freeze**: WSE2 only suppresses `SC_KEYMENU` when `m_bWindowed == 0`. In windowed mode, releasing a bare `Alt` press sends `WM_SYSCOMMAND` (`0x112`) with `(wParam & 0xFFF0) == SC_KEYMENU` (`0xF100`) into `DefWindowProcW`, stalling the message loop until a key or click dismisses the hidden menu loop. Returning `0` for `WM_SYSCOMMAND` + `SC_KEYMENU` eliminates the freeze while preserving `Alt+Tab`, `Alt+F4`, and `Alt+Enter`.
- **Focus-loss cleanup**: Intercept `WM_KILLFOCUS` and `WM_ACTIVATE` with `LOWORD(wParam) == WA_INACTIVE` to clear active UI drags and latched modifier states so keys/items do not stick after task switching.

### 6.3 `mbLoadSaveWindow`

- `+0x670`: `int32_t selectedSlot`.
- `+0x674`: `int32_t deleteConfirm` (`0` indicates no active confirmation or confirmed reset boundary).
- Paired with `rva::mbGetSavegamePath` to resolve the target savegame path during deletion hooks triggered from `rva::mbLoadSaveWindow_frameMove`.

---

## 7. Direct3D 9 / Direct3D9Ex In-Memory DDS Atlas Injection & Device Recovery

### 7.1 Verified `rglGraphicsContext` & `rglTexture` Offsets

- `rglGraphicsContext` (`rva::g_graphicsContext`, `0x1300` B):
  - `+0x08`: `IDirect3DDevice9* m_device`.
  - `+0x11`: `uint8_t m_isDeviceEx` (non-zero when running under Direct3D9Ex).
- `rglTexture` (`0x120` B):
  - `+0x58`: `uint32_t m_flags` (set to `0` so bit 28 `onDemand` remains cleared).
  - `+0x60`: `uint8_t m_valid`.
  - `+0x64`: `int32_t m_type` (`0` for standard 2D texture).
  - `+0x68`: `int32_t m_numFrames` (`1`).
  - `+0x6c`: `int32_t m_width`.
  - `+0x70`: `int32_t m_height`.
  - `+0x88`: `IDirect3DTexture9** m_textures` (array allocated via `rva::op_new_array`).
  - `+0x114`: `uint8_t m_managed` (`1` for `D3DPOOL_MANAGED`, `0` for Direct3D9Ex `D3DPOOL_DEFAULT`).

### 7.2 Four-Step Construction & Mount Sequence

1. **Allocate and construct `rglTexture`**: Allocate `0x120` B via `rva::op_new`, run `rva::rglTexture_ctor`, initialize `m_flags = 0`, `m_type = 0`, `m_numFrames = 1`, `m_width`, and `m_height`. Do **not** register the object inside `g_resourceManager.m_textures` (it is owned directly by the plugin across device resets).
2. **Upload in-memory DDS**: Select `D3DPOOL_DEFAULT` when `m_isDeviceEx != 0` and `D3DPOOL_MANAGED` otherwise. Invoke `D3DXCreateTextureFromFileInMemoryEx` via the dereferenced `rva::imp_D3DXCreateTextureFromMemEx` IAT slot. Store the returned COM interface in `m_textures[0]` (allocating the pointer array with `rva::op_new_array`), set `m_valid = 1`, and set `m_managed = !isEx`.
3. **Create dynamic material & resolve shader**: Allocate via `rva::rglResMgr_getDynamicMaterial`. Force blend mode `1` (`(flags & ~0x700U) | 0x100U`) at material `+0x58` and bind `m_diffuseTexture` at `+0x238`. Scan `g_resourceManager.m_shaders` (`+0x4a0..+0x4a8`) for an unlit `no_shading` technique while skipping any shader with bit 31 (`0x80000000`) set in `+0x58`, a null `m_technique` (`+0x190`), or `rva::rglShader_isSuitable == false`.
4. **Build quads with deterministic UV pre-flip**: RGL's `writeVertexData` uploads `v_gpu = 1.0f - v_cpu`. Pass pre-flipped coordinates `uv0 = {u0, 1.0f - vBot}` and `uv1 = {u1, 1.0f - vTop}` into `rva::rglMesh_makeRectangleFace`. After updating bounds (`rva::rglMesh_updateBoundingBox`), write tint/alpha into `rglMesh + 0xc0` (`m_materialColor`) and reset `rglMesh + 0x355 = 0` (`m_renderOrderUpdated`).

### 7.3 Device Reset Lifecycle

- **`rva::CD3DApplication_DeleteDeviceObjects`**: Call `Release()` on `m_textures[0]`, null the slot, and set `m_valid = 0`.
- **`rva::CD3DApplication_RestoreDeviceObjects`**: Re-run the original engine method first; on `SUCCEEDED(hr)`, re-upload the in-memory DDS into `m_textures[0]` (selecting the pool from `m_isDeviceEx`) and rebind `rglMaterial + 0x238` for every atlas-backed material.

---

## 8. Source-of-Truth Symbol Mapping

Every identifier below maps directly to a `constexpr uintptr_t` constant in `namespace rva` inside [`src/core/rva.hpp`](../../src/core/rva.hpp). The file currently defines `203` `rva::*` constants and `60` matching `prolog::*` byte-expectation arrays verified by [`tests/verify_prologues.py`](../../tests/verify_prologues.py).

### 8.1 Boot & `module.ini` Lifecycle

- `WinMain` *(prolog)*
- `mbCoreGame_initialize` *(prolog)*
- `mbCoreGame_parseModuleIniLine` *(prolog)*

### 8.2 Globals

- `g_moduleName`, `g_modulePath`, `g_itemKinds`, `g_numItemKinds`, `g_game`, `g_mission`, `g_scriptError`, `g_skipStatement`, `g_stringManager`, `s_randSeed`, `g_canEquipExtraFlag`, `g_equipRandSeed`, `g_skills`, `g_invMgmtMaxSkill`, `g_basicGame`, `g_triggerParams`, `g_triggerResult`, `g_globalVars`, `g_registers`, `g_stringRegisters`, `g_itemModifiers`, `g_gameScreen`, `g_scriptManager`, `g_defaultFont`, `g_messagesFont`, `g_pD3DApp`, `g_resourceManager`, `g_windowManager`, `g_languageManager`, `g_inputManager`, `g_graphicsContext`, `g_screenWidth`, `g_screenHeight`, `g_tableauCharMatNo`, `g_showCursorFlag`, `g_widescreenAspectComp`, `imp_D3DXCreateTextureFromMemEx`.

### 8.3 Engine CRT Allocators

- `op_new`, `op_delete` *(5-byte jump thunk — call only)*, `op_new_array`, `op_delete_array`, `aligned_malloc`.

### 8.4 Callable Engine Helpers (Not Hooked)

- **Game, script & mission**: `mbGame_executeScript`, `mbGame_executeMappedScript`, `mbGame_enqueueWindow`, `mbGame_getBuySellPrice`, `mbGame_addGold`, `mbGame_removeGold`, `mbGame_getCurrencyString`, `mbGameScreen_changeWindow`, `mbGameScreen_openWindow`, `mbMeetingRedirector_return`, `mbGetSavegamePath`, `mbMessageWindow_setMessage`, `mbMessageWindow_setQuestion`, `mbStatement_parseOperand`, `mbStatement_returnValue`, `mbSlots_get`, `rglHashVector_findParty`.
- **Item, troop, skill & localization**: `mbItem_initializeFlags`, `mbItem_getMaxHitPoints`, `mbItem_getMaxAmmo`, `mbItem_getRemainingAmmo`, `mbItem_setAmmo`, `mbItem_setModifier`, `mbItem_setModifierQuality`, `mbItem_getValue`, `mbItem_getHeadArmor`, `mbItem_getBodyArmor`, `mbItem_getLegArmor`, `mbItem_getDifficulty`, `mbItem_getDamage`, `mbItem_getName`, `mbItem_getInventoryMetaMesh`, `mbItem_isOrChargesAmmo`, `mbItem_refill`, `mbItemKind_providesAmmo`, `mbSkill_getName`, `mbTroop_canEquipItemInSlot`, `mbTroop_getName`, `mbStringManager_getString`, `mbLanguageManager_getText`, `mbLanguageManager_tryGetText`.
- **Inventory window helpers**: `mbInventoryWindow_updateSlot`, `mbInventoryWindow_updateCharImg`, `mbInventoryWindow_resizeCharImg`, `mbInventoryWindow_addCost`.
- **RGL strings, widgets, fonts, input & clipboard**: `rglString_dtor`, `rglString_ctorCstr`, `rglString_assignCopy`, `rglString_assignCstr`, `rglContainerWidget_ctor`, `rglWidget_ctor`, `rglFont_measureText`, `rglImageWidget_setColor`, `rglImageButtonWidget_setColor`, `rglInputManager_keyDown`, `rglInputManager_keyClicked`, `rglScrollbar_getRelPos`, `rglScrollbar_setRelPos`, `rglScrollbar_scroll`, `rglSimpleTextBox_setWidth`, `rglSlider_setAbsPos`, `rglSlider_getPercentage`, `rglClipboardTake`.
- **RGL factories**: `rglCreateTextWidget`, `rglCreateImageWidget`, `rglCreateSimpleButtonWidget`, `rglCreateHorizontalSliderWidget`, `rglCreateVerticalScrollbarWidget`, `rglCreateScrollableWidget`, `rglCreateCustomSizeButtonWidget`, `rglCreateShortButtonWidget`, `rglCreateSimpleTextBoxWidget`, `rglCreateTextBoxWidget`.
- **RGL mesh, material, shader, texture & window manager**: `rglMesh_ctor`, `rglMesh_rebuildVertexBuffer`, `rglMesh_makeUnique`, `rglMesh_updateBoundingBox`, `rglMesh_replaceMaterial`, `rglMesh_makeRectangleFace`, `rglMesh_makeRectangleFaceWithBorder`, `rglMesh_translateVertices`, `rglMesh_setVertexColorAlpha`, `rglMesh_storeBounds`, `rglVector_rglMesh_dtor`, `rglMetaMesh_clearLods`, `rglResMgr_getDefaultFontMat`, `rglResMgr_tryGetMesh`, `rglResMgr_tryGetMaterial`, `rglResMgr_getDynamicMaterial`, `rglResMgr_tryGetShader`, `rglShader_isSuitable`, `rglTexture_ctor`, `rglWindowManager_setTooltipMesh`, `rglWindowManager_addTooltipLine`, `rglWindowManager_setTooltipPosition`, `rglWindowManager_adjustTooltipFrame`, `rglWindowManager_redrawTooltip`, `rglWindowManager_update`.

### 8.5 Hook & Patch Sites *(all carry `prolog::*` entries)*

- **Save/load & troop initialization**: `mbGame_readTroops`, `mbGame_unload`, `mbTroop_readStream`, `mbGame_saveTroops_invLoop`, `mbGame_loadTroops_errorCall`, `mbGame_loadTroops_invLoop`.
- **`mbTroopInventory` & `mbTroop`**: `mbTroopInventory_clear`, `mbTroopInventory_getFirstFree`, `mbTroopInventory_compactSort`, `mbTroop_getNumInventorySlots`, `mbTroop_getFirstFreeInvSlot`, `mbTroop_setItem`, `mbTroop_unequipItem`, `mbTroop_unequipItems`, `mbTroop_equipItems`, `mbTroop_equipItemSlot`, `mbTroop_findSuitableItem`, `mbTroop_sortInventoryByValue`.
- **`mbGame` global inventory operations**: `mbGame_addItemToPlayer`, `mbGame_addItemsToTroop`, `mbGame_removeItemsFromTroop`, `mbGame_ensureTroopInvSpace`, `mbGame_addMerchandiseToTroop`, `mbGame_countItemsOfTroop`.
- **Mission, party, refill & chest horse patch**: `mbMission_storeInventory`, `mbMission_synchInventory`, `mbMission_replaceInventoryItem`, `mbMetaMission_prepareEvent`, `mbInventoryWindow_open`, `mbParty_updateHour_lameLoop`, `mbGame_refillTroops`, `mbTroop_refillItems`, `mbTroop_dischargeItems`, `mbParty_calculateSpeed_invLoop`, `mbInvWindow_chestHorseCheck`.
- **Script VM dispatch**: `mbStatement_execute`, `mbStatement_executeWSE`.
- **Inventory UI, tooltip, undo, DX9 & savegame hooks**: `mbInventoryWindow_frameMove`, `mbInventoryWindow_createInvGrid`, `mbInventoryWindow_createEquipGrid`, `mbInventoryWindow_updateGrids`, `mbInventoryWindow_updateInvGrid`, `mbInventoryWindow_updateEquipGrid`, `mbInventoryWindow_updateArmor`, `mbInventoryWindow_updateGold`, `mbInventoryWindow_updateGridActions`, `mbInventoryWindow_updateItemAction`, `mbInventoryWindow_showItemTooltip`, `mbSlots_set`, `CD3DApplication_MsgProc`, `CD3DApplication_RestoreDeviceObjects`, `CD3DApplication_DeleteDeviceObjects`, `rglWindowManager_clear`, `rglWindowManager_adjustTooltipFrame`, `WSELuaManager_onSave`, `WSELuaManager_onLoadSave`, `mbLoadSaveWindow_frameMove`.

### 8.6 Mid-Hook Resume Targets *(no separate `prolog::*` array)*

- `mbGame_saveTroops_invResume`
- `mbGame_loadTroops_invResume`
- `mbParty_updateHour_lameResume`
- `mbParty_calculateSpeed_invResume`

### 8.7 PDB-Observed Symbols Not Mapped in `src/core/rva.hpp`

The following symbols and types are referenced in this ABI analysis from WSE2 disassembly/PDB records but are not currently mapped as constants in [`src/core/rva.hpp`](../../src/core/rva.hpp):

- `rglLoadError` (call target patched indirectly through `rva::mbGame_loadTroops_errorCall`).
- `rglFont::makeTextMesh`, `rglFont::addCharQuad`, and `rglFont::drawText` (internal font-mesh generation and baseline geometry routines).
- `rglMesh::updateRenderOrder` (render-order bucket calculation).
- `rglMesh::writeVertexData` (GPU vertex-buffer UV inversion behavior).
- `rglBoardWidget` and `rglInventorySlotWidget` (unverified layouts; omitted from Section 4).
