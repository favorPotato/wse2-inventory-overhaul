# WSE2 1.1.5.9 x64 Binary ABI Reference

This document specifies the verified binary ABI, struct layouts, virtual tables, calling conventions, rendering internals, and engine heap contracts for **Mount & Blade: Warband Script Enhancer 2 (WSE2) x64 `v1.1.5.9`** (`mb_warband_wse2_x64.exe`, build string `"1.174 1159 Dec 26 2026 11:51:28"`).

For the previous verified baseline, see [wse2-1.1.5.8.md](./wse2-1.1.5.8.md). For high-level architecture and module boundaries, see [architecture.md](../architecture.md). For user-facing configuration, VM opcodes, and savegame formats, see [modding-api.md](../modding-api.md). For build and verification instructions, see [README.md](../../README.md).

---

## 1. Scope, Verification Methodology & Source-of-Truth Division

- **Target binary**: `mb_warband_wse2_x64.exe` (PE32+ / x86-64, WSE2 `v1.1.5.9`, build `"1.174 1159 Dec 26 2026 11:51:28"`, `TimeDateStamp = 0x6b2f8052`, `SizeOfImage = 0x00859000`, `ImageBase = 0x140000000`).
- **PDB TPI caution**: Official WSE2 PDB files contain stale incremental TPI type records carried over from earlier builds; several PDB-reported class sizes and member displacements disagree with live machine code. Every class size, field offset, calling convention, and vtable offset in this reference is verified against live executable disassembly (`operator new` allocation sizes and instruction displacements) and frozen runtime views enforced by `static_assert`s in [`src/core/game_types.hpp`](../../src/core/game_types.hpp). Fields known only from PDB records without independent machine-code verification are explicitly labeled `[PDB-observed]`.
- **Non-duplication boundary**: Volatile build coordinates—specifically the PE header identity constants (`kExpectedTimeDateStamp`, `kExpectedSizeOfImage`, `kOrigImageBase`), every function/global RVA (`rva::*`), and all `62` hook/patch machine-code prologue expectations (`prolog::*`)—live exclusively in [`src/core/rva.hpp`](../../src/core/rva.hpp). Verify them mechanically against a target binary with:

  ```bash
  uv run tests/verify_prologues.py --exe <path/to/mb_warband_wse2_x64.exe>
  ```

  The script also accepts a positional executable path or the `WSE2_EXE` environment variable.

---

## 2. Summary of ABI & Behavioral Deltas (`1.1.5.8` -> `1.1.5.9`)

- **PE Identity & RVAs**: All `203` `rva::*` entries shifted in `1.1.5.9` (`TimeDateStamp = 0x6b2f8052`, `SizeOfImage = 0x00859000`; `rglClipboardTake` was dropped after removing manual `Ctrl+V` handling, and `mbStatementBlock_execute` was added for N-parameter script callbacks). `47/60` hook prologues remain byte-identical; `13/60` changed (`WinMain` `14 -> 17` B, `rglWindowManager_clear` `18 -> 19` B, plus `11` displacement-only updates).
- **`rglWidget` vtable shift (`+0x08` from old `+0x180` onward)**: New virtual slot inserted at `+0x180` (`rglWidget::getCursorOffsetX`, overridden by `rglTextBoxWidget`). `rglContainerWidget` (`+0x238/+0x240/+0x250`) and `rglScrollbarWidget` (`+0x238`) shift accordingly.
- **`rglWidget` & subclass size/offset shifts**: `m_meshes` grew `10 -> 11` (slot `10` = text selection mesh) and a new `float m_textScrollOffset` was added at `+0x238` (init `-1.0f`).
  - `rglWidget`: `0x278 -> 0x288` (`+0x10`).
  - `rglContainerWidget`: `0x2e0 -> 0x2f0` (`+0x10`; children `+0x2d0/+0x2d8`).
  - `rglScrollableWidget`: `0x7b0 -> 0x7c0` (`+0x10`; `vScrollbar +0x790`, `scrollPlate +0x7a0`).
  - `rglScrollbarWidget`: `0x448 -> 0x458` (`+0x10`; `direction +0x440`, `handleLength +0x444`, `handleRatio +0x448`).
  - `rglSliderWidget`: `0x288 -> 0x298` (`+0x10`; `range +0x28c`).
  - `rglSimpleButtonWidget`: `0x288 -> 0x298` (`+0x10`; `buttonState +0x288`, `isDown +0x290`, `buttonFlags +0x294`).
  - `rglTextBoxWidget` / `rglSimpleTextBoxWidget`: `0x2a0 -> 0x310` (`+0x70`; `mouseInside +0x2a0`, `focused +0x2a1`, `clearOnFirstClick +0x2a2`, `maxLength +0x2a4`, `isNumeric +0x2a8`).
- **`mbItemKind`**: Stride grew `0x750 -> 0x770`. All accessed field offsets (`+0x000..+0x718`) are unchanged.
- **`mbGame`**: Post-trigger fields shifted `+0x40`: `troops +0x13e70`, `numTroops +0x13e78`, `merchantQuality +0x13e9c`, `lootTroopNo +0x13fd8`.
- **`rglWindowManager`**: Total size grew `0xedc0 -> 0xf6c0` at tail; `m_aspectRatio` (`rva::g_widescreenAspectComp`) shifted `+0x900` (`+0xcdc8 -> +0xd6c8`, RVA `0x6cf168`). All tooltip, typing, scroll, cursor, and focus offsets (`+0x0018..+0x34b4`) are unchanged.
- **`rglTextBoxWidget` native clipboard/caret/undo**: `1.1.5.9` adds native caret, mouse/keyboard selection, copy/cut/paste (`pasteText()` called from `frameMove` on `Ctrl+V`), and undo/redo. Plugin UI code must not manually handle `Ctrl+V` after `rglWindowManager::update()` or it double-pastes.
- **Unchanged contracts**: All `4` mid-function stub register/stack contracts (`saveTroops_invLoop`, `loadTroops_invLoop` + `errorCall`, `updateHour_lameLoop`, `calculateSpeed_invLoop`), the `mbInvWindow_chestHorseCheck` inline patch bytes (`+3`: `0x75 0x36 -> 0xEB 0x36`), `mbTroop::getNumInventorySlots` (`90` non-hero / `30 + 6*skl` / `>=10 -> 96`), `op_delete` (5-byte jump thunk), `mbInventoryWindow::close` (12-byte tail-jump thunk), `mbInventoryWindow` layout & vtable, `RglStream` vtable, `RglInputManager`, and all 2D DX9 atlas / render-order bucket / blend mode semantics are unchanged.
- **Opcode space**: Upstream `1.1.5.9` defines zero opcodes in `4000..4099`; no collision with plugin opcodes `4000..4013`.
- **Internal refactors (wrapper-compatible)**:
  - `mbStatement::execute` extracted the vanilla switch into `mbStatement::executeVanilla`; entry signature, prologue, `g_scriptError`/`g_skipStatement`, and `WSELuaManager::OnOperationExecute` dispatch are unchanged.
  - `mbInventoryWindow::updateItemAction` calls `rglWindowManager::setCursorOverlayMetaMesh`.
  - `CD3DApplication::MsgProc` adds `mbEditModeNet::askBeforeClosing`.
  - `rglWindowManager::clear` calls `rglMetaMesh::~rglMetaMesh`.
  - Rendering additions (`bThreadedCharacterSubmit`, `bThreadedMeshSnapshot`, `bKeepUnchangedEquipmentMeshes`, DXVK 3 preview fix) introduce no incompatibility with plugin 2D atlas rendering or preview hooks.

---

## 3. Global Singletons, Arrays, Core Structs & Engine Heap Ownership

### 3.1 Global Address Semantics

All global coordinates reside in [`src/core/rva.hpp`](../../src/core/rva.hpp) under `namespace rva`. Distinguishing **pointer globals** (dereference once to obtain the object pointer) from **inline/static globals** (take the computed address directly) is mandatory.

#### Pointer Globals (Dereference Once)

| Symbol | Type | Notes |
| --- | --- | --- |
| `rva::g_game` | `mbGame*` | Active game state singleton. |
| `rva::g_mission` | `mbMission*` | Active mission state; `nullptr` outside scenes. |
| `rva::g_itemKinds` | `mbItemKind*` | Base pointer to item definition array (stride `0x770` / 1904 B). |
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
| `rva::g_windowManager` | `rglWindowManager` (`0xf6c0` B) | UI hierarchy, focus, cursor, tooltip, and IME state. |
| `rva::g_languageManager` | `mbLanguageManager` (`0x110` B) | Localized CSV string lookup singleton (`+0x00c8` holds current language `rglString`). |
| `rva::g_skills` | `mbSkill[42]` (stride `0xe0` / 224 B) | Inline skill descriptor array. |
| `rva::g_invMgmtMaxSkill` | `int32_t` | Max level of `skl_inventory_management` (`g_skills + 0xb58`). |
| `rva::g_inputManager` | `rglInputManager` (`0xca0` B) | Keyboard, mouse button, and axis polling state. |
| `rva::g_basicGame` | `mbBasicGame` (`0x361b0` B) | VM registers, trigger state, and global variables. |
| `rva::g_triggerParams` | `int64_t[16]` | Alias of `g_basicGame + 0x0170`. |
| `rva::g_triggerResult` | `int64_t` | Alias of `g_basicGame + 0x01f0`. |
| `rva::g_globalVars` | `mbSlots` | Alias of `g_basicGame + 0x0258`. |
| `rva::g_registers` | `int64_t[128]` | Alias of `g_basicGame + 0x0270`. |
| `rva::g_stringRegisters` | `rglString[128]` | Alias of `g_basicGame + 0x2670`. |
| `rva::g_itemModifiers` | `mbItemModifier[43]` (stride `0x98` B) | Per-modifier table: `+0x90 float priceFactor`, `+0x94 float rarity`. |
| `rva::g_gameScreen` | `mbGameScreen` | `m_windows[7]` at `+0x38` holds `mbInventoryWindow*`. |
| `rva::g_luaManager` | `WSELuaManager` (`lua_State*` at `+0x00`) | Dereference once for active `lua_State*`; `+0x539c` holds `bool luaStateIsReady`. `WSELuaManager::doMainScript` executes before `luaStateIsReady = 1`; `WSELuaManager::~WSELuaManager` closes the `lua_State*`. |
| `rva::g_scriptManager` | `mbScriptManager` | `+0x00 mbScript* m_scripts` (stride `0xb0` B), `+0x08 int32_t m_numScripts`. |
| `rva::g_graphicsContext` | `rglGraphicsContext` (`0x1300` B) | Active D3D9 device pointer (`+0x08`) and Direct3D9Ex flag (`+0x11`). |
| `rva::g_screenWidth` | `int32_t` | Back-buffer width in pixels. |
| `rva::g_screenHeight` | `int32_t` | Back-buffer height in pixels. |
| `rva::g_tableauCharMatNo` | `int32_t` | Character preview tableau material index. |
| `rva::g_showCursorFlag` | `uint8_t` | Engine hardware/UI cursor visibility flag. |
| `rva::g_widescreenAspectComp` | `float` | `rglWindowManager::m_aspectRatio` (`+0xd6c8`, shifted `+0x900` from `1.1.5.8`); `(4.0f / 3.0f) * (H / W)` (equals `0.75f` on 16:9 displays). |

### 3.2 Mandatory Engine CRT Heap Ownership

Any object whose lifetime or internal buffer may be freed, cleared, or resized by WSE2 must be allocated and released through WSE2's own CRT entry points in [`src/core/rva.hpp`](../../src/core/rva.hpp):

- `rva::op_new`: Scalar allocation (mandatory for `rglWidget` subclasses, `rglMesh`, `rglTexture`).
- `rva::op_delete`: Scalar deallocation. This entry point is a **5-byte jump thunk**: it is **callable only** and must never be inline-hooked.
- `rva::op_new_array`: Array allocation (mandatory for `rglTexture::m_textures` and heap-backed `rglString` buffers).
- `rva::op_delete_array`: Array deallocation.
- `rva::aligned_malloc`: Aligned allocation required for 16-byte-aligned types such as `rglScrollableWidget`.

Allocating engine-owned objects from a plugin DLL's private CRT heap causes cross-heap corruption and crashes during window teardown or mesh cleanup.

### 3.3 Core Game Data Layouts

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
- `mbParty` (verified fields): `+0x0c int32_t m_no`, `+0x160 const mbPartyStack* m_stacks`, `+0x178 int32_t m_numStacks`.

#### `mbGame` (verified fields; post-trigger fields shifted `+0x40` vs `1.1.5.8`)

| Offset | Type | Field |
| --- | --- | --- |
| `+0x418` | `int32_t` | `mainPartyNo`. |
| `+0x42c` | `int32_t` | `playerTroopNo`. |
| `+0x430` | `int32_t` | `tempTroopNo`. |
| `+0x4f8` | `rglHashVector` | `partiesHashVector` (queried via `rva::rglHashVector_findParty`; blocks pointer at `+0x138d8`). |
| `+0x13e70` | `mbTroop*` | `troops` base array (was `+0x13e30`). |
| `+0x13e78` | `int32_t` | `numTroops` (was `+0x13e38`). |
| `+0x13e98` | `uint8_t` | `showPlayerItemGainMessage` (enabled after `game_start` / initial troop refill). |
| `+0x13e9c` | `float` | `merchantQuality` (was `+0x13e5c`). |
| `+0x13fd8` | `int32_t` | `lootTroopNo` (was `+0x13f98`). |

#### `mbMission` (verified fields)

| Offset | Type | Field |
| --- | --- | --- |
| `+0xc4` | `int32_t` | `playerHorseAgentNo`. |
| `+0xc8` | `mbTroopInventory` | `startingInventory` (`0x300` B). |
| `+0x3c8` | `mbTroopEquipment` | `startingEquipment` (`0x50` B). |
| `+0xa4d0` | `uint32_t` | `flags` (`kMtfBattleMode = 0x00000002`, `kMtfSynchInventory = 0x00010000`). |

#### `mbStatement` (`0x110` B), `mbScript` (`0xb0` B), `mbStatementBlock::execute` & `rglStream`

- `mbStatement`: `+0x000 uint32_t m_opcode`, `+0x004 int32_t m_numOperands`, `+0x008 int64_t m_operands[32]`, `+0x108 int32_t m_endStatement`.
- `mbScript`: `+0x00 rglString m_id` (`0x48` B), `+0x48 float m_interval` + 4 B pad, `+0x50 mbStatementBlock m_statementBlock` (`0x60` B, verified in `mbGame::executeScript` `add rax, 0x50` / `imul rcx, rcx, 0xb0`).
- `mbStatementBlock::execute` (`rva::mbStatementBlock_execute = 0x22d610`, PDB symbol `?execute@mbStatementBlock@@QEAA_NHHHPEA_JPEAVmbCallStack@@@Z`): `bool (*)(void* block, int32_t contextFlags, int32_t depth, int32_t numParams, int64_t* params, void* callStack)` (MSVC x64 `__cdecl`). `mbGame::executeScript` (`0x10d3f0`) passes `contextFlags = 0x200000`, `depth = 0`, `params = int64_t[32]` (zero-padded), and `callStack = nullptr` (hardcoding `numParams = 2`); plugin N-parameter callbacks call `mbStatementBlock::execute` directly with `0 <= numParams <= 32`.
- `rglStream` virtual table offsets:
  - `+0x28`: `writeUInt32(const uint32_t* value)`
  - `+0x30`: `writeInt32(const int32_t* value)`
  - `+0x78`: `readUInt32(uint32_t* out)`
  - `+0x80`: `readInt32(int32_t* out)`

---

## 4. `mbInventoryWindow` Layout, Virtual Table & Core Methods

`mbInventoryWindow` has total size `0xed8` B and inherits `mbGameWindow` (`0x68` B). Layout and vtable offsets are unchanged from `1.1.5.8`.

### 4.1 Window Modes & Battle-Baggage Predicate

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

### 4.2 Virtual Table (`[0..10]`)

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

### 4.3 Member Offset Table (`+0x0008` through `+0x0ed0`)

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

### 4.4 Key Method Contracts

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
| `resizeCharacterImage` | `void (*)(MbInventoryWindow* self, RglWidget** btn, int32_t tableauMatNo)` — **3 active parameters** (4th bool param in mangled symbol is unused, `r9` never read; `rva::mbInventoryWindow_resizeCharImg`). |
| `updateGridActions` | Dispatches click/drag/drop state transitions across grids (`rva::mbInventoryWindow_updateGridActions`). |
| `updateItemAction` | Evaluates valid drag-drop target actions for an item (`rva::mbInventoryWindow_updateItemAction`). In `1.1.5.9`, uses `rglWindowManager::setCursorOverlayMetaMesh`. |
| `showItemTooltip` | `void (*)(MbInventoryWindow* self, const MbItem* item, const RglVector2* pos, int32_t gridType, int32_t slotNo, int32_t pricePercent)` — **6 parameters**. `gridType`: `-1` none, `0` player inventory, `1` other inventory, `2` player equipment, `3` other equipment. Swap and restore `g_game->playerTroopNo` around the call when evaluating attribute/skill requirements for a non-player companion (`rva::mbInventoryWindow_showItemTooltip`). |
| `addCost` | Adjusts `m_totalCost` and refreshes `m_totalCostWidget` (`rva::mbInventoryWindow_addCost`). |
| `chestHorseCheck` | Patch site `rva::mbInvWindow_chestHorseCheck` (`+3`: `JNE` -> `JMP` relative `+0x36`). Removes the restriction blocking horses (`itemType == 1`) from storage in `m_mode == 3` (`iwm_chest`). |

---

## 5. Native `rglWidget` Hierarchy, Flags, Vtables, Factories & 3D Mesh Internals

### 5.1 Verified Runtime Class Sizes & Subclass Fields

Standalone `rglVerticalScrollbarWidget`, `rglHorizontalSliderWidget`, `rglTextWidget`, and `rglMeshWidget` classes do not exist in `mb_warband_wse2_x64.exe`; their factories return parameterized instances of the base classes listed below.

| Class | Size (`1.1.5.9`) | Verified Subclass Offsets & Notes |
| --- | --- | --- |
| `rglWidget` | `0x288` B | Base UI object (`+0x10` vs `1.1.5.8`; see Section 5.2). |
| `rglContainerWidget` | `0x2f0` B | Children vector: begin `+0x2d0`, end `+0x2d8` (`+0x10` vs `1.1.5.8`). `vfunc_070` clips child widgets to container bounds. |
| `rglScrollableWidget` | `0x7c0` B | **16-byte aligned** (allocate via `rva::aligned_malloc`). `+0x790 vScrollbar`, `+0x7a0 scrollPlate` (`rglContainerWidget*`). |
| `rglScrollbarWidget` | `0x458` B | `+0x440 int32_t direction` (`0` = horizontal, `1` = vertical), `+0x444 float handleLength`, `+0x448 float handleRatio`. |
| `rglSimpleButtonWidget` | `0x298` B | `+0x288 int32_t buttonState`, `+0x290 bool isDown`, `+0x294 int32_t buttonFlags`. |
| `rglSliderWidget` | `0x298` B | `+0x28c float range`. Base mesh `slider_hor` width is `0.25f`; track occupies `meshes[0]`, knob occupies `meshes[4]`. |
| `rglTextBoxWidget` / `rglSimpleTextBoxWidget` | `0x310` B | Grew `+0x70` vs `1.1.5.8` for caret/selection/undo state. Verified live offsets: `+0x2a0 bool mouseInside`, `+0x2a1 bool focused`, `+0x2a2 bool clearOnFirstClick`, `+0x2a4 int32_t maxLength`, `+0x2a8 bool isNumeric`. |

### 5.2 `rglWidget` Member Offsets & Coordinate Space

RGL UI coordinates use a bottom-left origin with `x` in `[0.0, 1.0]` and `y` in `[0.0, 0.75]`. The orthographic UI camera sits at `Z = +400` looking toward `-Z`.

| Offset (`1.1.5.9`) | Type | Field & Notes |
| --- | --- | --- |
| `+0x00d8` | `uint32_t` | `m_stateFlags` (edge-triggered interaction bits). |
| `+0x014c` | `RglVector2` | `m_scale`. |
| `+0x0154` | `RglVector2` | `m_absPos` (computed screen-space origin). |
| `+0x015c` | `RglVector2` | `m_relPos` (parent-relative origin). |
| `+0x0164` | `RglVector2` | `m_upperRight` (local hit-box/clip upper-right corner). |
| `+0x016c` | `RglVector2` | `m_lowerLeft` (local hit-box/clip lower-left corner). |
| `+0x0174` | `uint32_t` | `m_flags` (bit 0 = hidden, bit 1 = disabled). |
| `+0x0178` | `rglMesh*[11]` | `m_meshes` (expanded `10 -> 11`): slot `0` = background/well; `{1, 2, 3, 4, 7, 9}` = up to 6 item/equipment submeshes; `3` = button down/selected; `4` = button idle; `5` = hover overlay; `6` = text mesh; `8` = border; `10` = text selection mesh. |
| `+0x01d0` | `bool[11]` | `m_meshesInUse` (was `+0x1c8`). |
| `+0x01db` | `bool` | `m_highlighted` (was `+0x1d2`). |
| `+0x01e8` | `rglString` | `m_text` (`0x48` B; was `+0x1e0`). |
| `+0x0230` | `RglVector2` | `m_textPosition` (was `+0x228`). |
| `+0x0238` | `float` | `m_textScrollOffset` (new in `1.1.5.9`, init `-1.0f`). |
| `+0x023c` | `RglVector2` | `m_textSize` (was `+0x230`). |
| `+0x0248` | `uint32_t` | `m_textFlags` (was `+0x23c`). |
| `+0x024c` | `uint32_t` | `m_textColor` (ARGB; was `+0x240`). |
| `+0x0250` | `uint32_t` | `m_textHighlightColor` (ARGB; was `+0x244`). |
| `+0x0268` | `int32_t` | `m_intValue` (was `+0x258`). |
| `+0x026c` | `int32_t` | `m_intValueMin` (was `+0x25c`). |
| `+0x0270` | `int32_t` | `m_intValueMax` (was `+0x260`). |
| `+0x0274` | `float` | `m_floatValue` (was `+0x264`). |
| `+0x0278` | `float` | `m_floatValueMin` (was `+0x268`). |
| `+0x027c` | `float` | `m_floatValueMax` (was `+0x26c`). |
| `+0x0280` | `float` | `m_zOffset` (was `+0x270`). |

### 5.3 Flag Bit Tables

`m_flags` (`+0x0174`), `m_stateFlags` (`+0x00d8`), and `m_textFlags` (`+0x0248`) bit definitions are unchanged from `1.1.5.8`:

- `m_flags`: `0x01` hidden, `0x02` disabled.
- `m_stateFlags`: `0x00001` mouse move, `0x00002` hover enter, `0x00004` hover leave, `0x00008` LMB up, `0x00010` LMB down, `0x00020` RMB up, `0x00040` RMB down, `0x01000` key input, `0x10000` action triggered.
- `m_textFlags`: `0x01` button VCenter, `0x02` auto height, `0x04` left, `0x08` right, `0x10` center, `0x100` multiline, `0x1000` vertical center, `0x4000` single line, `0x10000` side margin (`kTextFlagSideMargin`).

### 5.4 Virtual Table Offsets & MSVC x64 Hidden `sret` ABI

Under the MSVC x64 ABI, functions returning structs larger than 8 bytes (or non-trivial types such as `rglString`) accept a hidden output pointer (`sret`):

- **Member functions**: `rcx` = `this`, **`rdx` = `sret`**, explicit parameters start at **`r8`**.
- **Free functions**: **`rcx` = `sret`**, explicit parameters start at **`rdx`**.

#### `rglWidget` Vtable (`+0x180` onward shifted `+0x08` vs `1.1.5.8`)

| Offset (`1.1.5.9`) | Method | Signature / ABI Notes |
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
| `+0x180` | `getCursorOffsetX` | **New in `1.1.5.9`** (overridden by `rglTextBoxWidget`). |
| `+0x188` | `setTextColor` | `void (this, uint32_t argb)` (was `+0x180`). |
| `+0x190` | `setTextHighlightColor` | `void (this, uint32_t argb)` (was `+0x188`). |
| `+0x1a0` | `setText` | **`RglVector2* (this, RglVector2* sret, const rglString* text)`** — hidden `sret` in `rdx`; `text` shifts to `r8` (was `+0x198`). |
| `+0x1a8` | `getText` | **`rglString* (this, rglString* sret)`** — hidden `sret` in `rdx` (was `+0x1a0`). |
| `+0x1c0` | `hide` | `void (this)` (was `+0x1b8`). |
| `+0x1c8` | `show` | `void (this)` (was `+0x1c0`). |
| `+0x1d0` | `disable` | `void (this)` (was `+0x1c8`). |
| `+0x1d8` | `enable` | `void (this)` (was `+0x1d0`). |
| `+0x1f8` | `setPosition` | `void (this, const RglVector2* pos)` (was `+0x1f0`). |
| `+0x200` | `setScale` | `void (this, const RglVector2* scale)` (was `+0x1f8`). |
| `+0x208` | `setColorAlpha` | `void (this, uint32_t argb)` (was `+0x200`). |
| `+0x210` | `setColor` | `void (this, uint32_t rgb)` (was `+0x208`). |
| `+0x218` | `setAlpha` | `void (this, uint32_t alpha)` (was `+0x210`). |

#### `rglContainerWidget` & `rglScrollbarWidget` Extensions

- `rglContainerWidget`: `+0x238 clearChildren()`, `+0x240 addChild(rglWidget* child)`, `+0x250 removeChild(rglWidget* child, bool destroy)`.
- `rglScrollbarWidget`: `+0x238 setHandleSize(float size)`.

### 5.5 3D Mesh, Material, Shader & `rglMetaMesh` Internals

Unchanged from `1.1.5.8`:

- `rglMesh` = `0x368` B (`+0xb0 m_material`, `+0xc0 m_materialColor`, `+0xd8/+0xe0` face span stride `0x44` color `+0x38`, `+0x128/+0x130` vertex buffer span, `+0x1a0/+0x1b0` frame vertex array, `+0x21c` dirty flag, `+0x355` render-order updated flag).
- `rglMaterial` = `0x278` B (`+0x58` blend mode flags: mode `1` = `0x100`, mode `7` = `0x700` bypasses blend at alpha `0xFF`, `+0x68 m_shaderName`, `+0x238 m_diffuseTexture`).
- `rglShader` (`+0x08 m_name`, `+0x58 m_flags`, `+0x148 m_techniqueName`, `+0x190 m_technique`).
- `rglResourceManager::m_shaders` span: `+0x4a0..+0x4a8`.
- `rglMetaMesh` LOD 0 mesh pointers: `+0x48..+0x50`, string buffer `+0x118` (SSO at `+0x128`).
- `mbItem::getInventoryMetaMesh` ownership transfer and shell teardown sequence unchanged.

---

## 6. Pricing, `mbSlots::set` Undo, `rglString`, Tooltips & `mbItemKind`

All contracts below are unchanged from `1.1.5.8` except `mbItemKind` stride (`0x750 -> 0x770`):

- **`rglString`** (`0x48` B): `+0x00 m_unk0`, `+0x08 m_buffer`, `+0x10 m_capacity`, `+0x14 m_length`, `+0x18..+0x47 m_staticBuffer`.
- **`mbSkill`** (stride `0xe0` B in `rva::g_skills`): verified indices `kSkillTrade = 0`, `kSkillInvManagement = 12`, `kSkillRiding = 24`, `kSkillShield = 26`, `kSkillPowerDraw = 33`, `kSkillPowerThrow = 34`.
- **`rglWindowManager`** (`0xf6c0` B at `rva::g_windowManager`): `+0x0018 m_focusedWidget`, `+0x0020 cursorPos`, `+0x0d10 tooltipMesh`, `+0x1098 tooltipLines[80]`, `+0x2718 tooltipCentered[80]`, `+0x2768 tooltipFontSizes[80]`, `+0x28a8 tooltipColors[80]`, `+0x29e8 tooltipCurLine`, `+0x29ec maxLineW`, `+0x29f0 curLeftX`, `+0x29f8 tooltipFrameMesh`, `+0x2d60 tooltipFrameCornerMesh[]`, `+0x347c tooltipBorderColor`, `+0x3480 tooltipBgColor`, `+0x3488 tooltipPosition`, `+0x3490 tooltipScale`, `+0x34b0 typing`, `+0x34b4 scrollAmount`, `+0xd6c8 m_aspectRatio` (`rva::g_widescreenAspectComp`). `redrawTooltip` still does not reset `+0x29ec` or `+0x29f0`.
- **`mbItemKind`** (stride **`0x770`** B, was `0x750` B): all accessed field offsets (`+0x000..+0x718`) unchanged.
- **`rglInputManager`** (`0xca0` B): `+0x0018 keyDown[256]`, `+0x0418 keyPrevDown[256]`.
- **`mbLoadSaveWindow`**: `+0x670 selectedSlot`, `+0x674 deleteConfirm`.
- **`mbCoreGame`**: `parseModuleIniLine` line buffers at `+0x998` (primary) and `+0x9b0` (extra).
- **`mbMessageWindow`**: mode at `+0x08` (`2` for question dialog).
- **`rglGraphicsContext`** (`0x1300` B): `+0x08 m_device`, `+0x11 m_isDeviceEx`.
- **`rglTexture`** (`0x120` B): `+0x58 m_flags`, `+0x60 m_valid`, `+0x64 m_type`, `+0x68 m_numFrames`, `+0x6c m_width`, `+0x70 m_height`, `+0x88 m_textures`, `+0x114 m_managed`.
- **Mid-function hook & patch sites** (see [`src/core/rva.hpp`](../../src/core/rva.hpp)):
  - `mbGame_saveTroops_invLoop` (`0x0fb792` -> resume `0x0fb7c2`, span `12`, `rsi`/`rbx`).
  - `mbGame_loadTroops_invLoop` (`0x0fa6de` -> resume `0x0fa715`, span `12`, `rsi`/`rbx`, `errorCall = 0x0fa4f1`, stack restores `[rsp+0x28/0x38/0x40/0x78]`).
  - `mbParty_updateHour_lameLoop` (`0x1f63c4` -> resume `0x1f648b`, span `13`, `r11`/`xmm13`).
  - `mbParty_calculateSpeed_invLoop` (`0x1f3964` -> resume `0x1f3ac6`, span `19`, `r11` = `mbTroop*`, `xmm6` = `cargoWeight`, `ebx` = `spareHorses`, `[rsp+0x58c0]` = `mbParty* self` (`[rsp+0x58f0]` after stub `sub rsp, 0x30`); `r8` holds `g_itemKinds` and is volatile across C++ calls, so stubs must always resume at `0x1f3ac6`).
  - `mbInvWindow_chestHorseCheck` (`0x13e293`, `+3`: `0x75 0x36 -> 0xEB 0x36`).
