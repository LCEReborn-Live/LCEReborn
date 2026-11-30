# PC inventory controls

The reference is vanilla Java Edition 1.21.1 with touchscreen mode off. The click, drag, release and key handlers were compared with the official client and mappings. "Before" refers to the merged mouse-drag implementation. [Version manifest](https://piston-meta.mojang.com/v1/packages/dfd8a7b2515a97eeea2c32af7645bc7794911eec/1.21.1.json) · [Mojang mappings](https://piston-data.mojang.com/v1/objects/2244b6f072256667bcd9a73df124d6c58de77992/client.txt) · [Container action API](https://maven.fabricmc.net/docs/yarn-1.21.1%2Bbuild.3/net/minecraft/screen/slot/SlotActionType.html)

| Input | Java 1.21.1 | Before | Current action and result | Test |
|---|---|---|---|---|
| Left and right click | Take whole stack or round up half. Place all or one, merge or swap. Outside, drop all or one. | WORKS | [Container](../source/game/ui/AbstractContainerMenu.cpp) `PICKUP` | PC 2×2 and 3×3 check slots, cursor, output and outside drops. |
| Left or right drag | Unique eligible targets, including full matching stacks. Divide by target count or add one. One target uses pickup and has no distribution preview. | WORKS | [Scene](../source/game/ui/UIScene_AbstractContainerMenu.cpp) and [container](../source/game/ui/AbstractContainerMenu.cpp) `QUICK_CRAFT` | PC 2×2/3×3 with real preview frames, serialized masks and loopback. |
| Creative Pick Block and drag | Empty cursor clones. Multiple targets fill to their limit. One target uses no-op pickup with button 2. | WORKS | [Scene](../source/game/ui/UIScene_AbstractContainerMenu.cpp) and [container](../source/game/ui/AbstractContainerMenu.cpp) `CLONE` and `QUICK_CRAFT` | PC 2×2/3×3 for caps 1/16/64, preview, cursor and server denial in Survival. |
| Double left click | Collect partial stacks before full ones, matching item data and take permissions. | BROKEN on second-press pickup transition | [Scene](../source/game/ui/UIScene_AbstractContainerMenu.cpp) and [container](../source/game/ui/AbstractContainerMenu.cpp) `PICKUP_ALL` | PC 2×2/3×3 checks exact quantities and different NBT. Crafting outputs and merchant slots excluded. |
| Shift + left or right click | Merge before inserting into empty slots in the destination range. | BROKEN for some slot ranges | [Transfer](../source/game/ui/AbstractContainerMenu.cpp) `QUICK_MOVE` | Both shifts and buttons, chest, hopper, furnace, brewing, enchanting and the dedicated chest race. |
| Shift + double left click | Match a remembered quick-moved stack in the same backing container. | BROKEN for some preceding right clicks and queued moves | [Scene](../source/game/ui/UIScene_AbstractContainerMenu.cpp) and [server](../source/game/network/ServerGamePacketListenerImpl.cpp) `QUICK_MOVE` per eligible stack | PC 2×2/3×3 verifies matching and different-NBT stacks. |
| Shift + crafting result | Repeat while the recipe and destination permit. | BROKEN when only partial output fit | [Whole result transfer](../source/game/ui/AbstractContainerMenu.cpp) `QUICK_MOVE` | PC 2×2/3×3 and loopback, room for 3 versus 4 items, exact repeat count and three cake buckets. LCE leaves the craft in the grid when the entire result cannot fit. Java 3×3 can transfer part of a result and drop the rest. |
| Shift + equipment | Equip where the destination allows it. | WORKS in player inventory | [Inventory](../source/game/ui/InventoryMenu.cpp) `QUICK_MOVE` applies armor/offhand restrictions | Code audit and armor slot eligibility tests in 2×2. |
| Digits 1–9 over a slot | Exchange with hotbar when cursor is empty. Output can move to an empty hotbar slot. | WORKS | [Input](../source/platform/pc/KeyboardMouse.cpp) and [container](../source/game/ui/AbstractContainerMenu.cpp) `SWAP` | PC 2×2/3×3 and dedicated chest deposit. |
| Swap Off Hand | Default F swaps with offhand. | MISSING on PC | [Bindings](../source/game/ui/UIScene_ControlsMenu.cpp), [container](../source/game/ui/AbstractContainerMenu.cpp) and [server](../source/game/network/ServerGamePacketListenerImpl.cpp) use `SWAP` button 40 or the world offhand action | PC 2×2/3×3 and loopback shield exchange. Container uses the existing LCE offhand allowlist. |
| Drop and Ctrl + Drop | Default Q drops one. Either Ctrl drops the stack. | MISSING in container input | [Input](../source/platform/pc/KeyboardMouse.cpp) and [container](../source/game/ui/AbstractContainerMenu.cpp) `THROW`, world player drop actions | PC 2×2/3×3 and loopback, rebind, either Ctrl and blocked while typing. World path compiled. |
| Wheel | Switch selected item in the world and scroll supported menus. | WORKS | [Input](../source/platform/pc/KeyboardMouse.cpp) | Routes inspected. |
| Digits over the Creative catalogue | Copy a full stack into the chosen hotbar slot. | MISSING | [Creative scene](../source/game/ui/UIScene_CreativeMenu.cpp) `SetCreativeModeSlot` | PC Creative FUI, actual stack count. Catalogue mouse controls use the existing Legacy path. |
| C + digit and X + digit | Save or restore a Creative hotbar using rebindable modifiers. | MISSING | [Presets](../source/platform/pc/PcCreativeHotbars.cpp) and [storage](../source/platform/pc/CStorage.cpp), restore via `SetCreativeModeSlot` | Actual Creative FUI and file readback with NBT, quantities and empty slots. Nine per local profile. In a Creative world, a tap of the shared C binding opens the catalogue on release and C + digit saves a preset. LCE has no Saved Hotbars catalogue tab. |
| Ctrl + world Pick Block | Request block-entity data with the Creative picked item. | MISSING explicit PC modifier | [World pick](../source/game/world/generation/LocalPlayer.cpp) and [server payload](../source/game/network/ServerGamePacketListenerImpl.cpp) | PC local client/server verifies the copied sign text and the absence of private fields. Copies bounded visible sign text. Existing banner pattern copy applies. Other entity data is excluded. Sign placement uses LCE operator permissions. |

Digits and fixed left/right mouse buttons take precedence over conflicting slot bindings. Drop, Pick Block, Swap Off Hand and preset modifiers use the PC bindings. Open containers keep those inputs out of world actions. Text capture, focus loss, Escape, menu change and authoritative changes cancel unfinished gestures. Controller QuickCraft uses mode 0.


## Container audit

| Menu | Before | Current routing and constraints | Run coverage |
|---|---|---|---|
| Player inventory and crafting table | BROKEN at partial output capacity | [2×2](../source/game/ui/InventoryMenu.cpp) and [3×3](../source/game/ui/CraftingMenu.cpp) use normal grid, result, armor, offhand, bag and hotbar slots | PC FUI and 2×2 loopback |
| Chest, barrel and ender chest | WORKS for ordinary moves | [ChestMenu](../source/game/ui/ChestMenu.cpp) combines inventory and hotbar in reverse when taking from the chest. Minigames retain their own routing. | Chest model and two PC clients on a dedicated server. Barrel and ender chest share the menu. |
| Hopper and hopper minecart | BROKEN merge priority | [HopperMenu](../source/game/ui/HopperMenu.cpp) uses the combined player range when exporting | Actual HopperMenu fixture |
| Furnace, smoker and blast furnace | WORKS | [FurnaceMenu](../source/game/ui/FurnaceMenu.cpp) routes smeltable items by recipe type and fuel to fuel slots. Output rejects insertion. LCE smoker and blast furnace restrict input by recipe. | Actual furnace fixture. Variant rules inspected. |
| Brewing stand | BROKEN fuel priority and ingredient merging | [BrewingStandMenu](../source/game/ui/BrewingStandMenu.cpp) routes blaze powder to fuel first and merges into eligible ingredients. Bottle slots accept one. | Actual BrewingStandMenu fixture |
| Enchanting table | BROKEN destination range and item eligibility | [EnchantmentMenu](../source/game/ui/EnchantmentMenu.cpp) uses the full player range, routes lapis and accepts one item in the empty item slot | Actual EnchantmentMenu fixture |
| Anvil | BROKEN at partial output capacity | [AnvilMenu](../source/game/ui/AnvilMenu.cpp) checks capacity before taking output. XP, rename and repair still follow the anvil's rules. | Actual AnvilMenu fixture with rename, full inventory and level checks |
| Villager trades | BROKEN at partial output capacity and for pickup-all | [MerchantMenu](../source/game/ui/MerchantMenu.cpp) checks capacity and disallows pickup-all like Java | Code audit |
| Dispenser, dropper and shulker | WORKS for basic transfer | [DispenserMenu](../source/game/ui/DispenserMenu.cpp), [TrapMenu](../source/game/ui/TrapMenu.cpp) and [ShulkerBoxMenu](../source/game/ui/ShulkerBoxMenu.cpp) use separate container and player ranges. Shulker insertion restrictions apply. | Code audit |
| Horse and pack animals | BROKEN export range | [HorseInventoryMenu](../source/game/ui/HorseInventoryMenu.cpp) checks saddle, armor and storage slots and exports in reverse across the combined player range | Actual horse saddle transfer. Pack animal storage routing inspected. |
| Beacon | WORKS for basic transfer | [BeaconMenu](../source/game/ui/BeaconMenu.cpp) checks payment items | Actual BeaconMenu payment fixture |
| Smithing, stonecutter, grindstone, cartography and loom | WORKS for basic transfer | [TwoInputMenu](../source/game/ui/TwoInputMenu.cpp) applies station input conditions and excludes its result from pickup-all. Legacy pattern and recipe selectors use their own controls. | Code audit. Specialized screen interactions still need a runtime run. |
| Assisted Legacy crafting, banners, dyes and fireworks | NOT_APPLICABLE to Java's inventory layout | [Legacy crafting](../source/game/ui/IUIScene_CraftingMenu.cpp) keeps its own recipe packet and selection | Legacy suite including assisted and mixed recipes, banners, dyes and fireworks |
| Creative catalogue | MISSING keyboard actions | [Creative scene](../source/game/ui/UIScene_CreativeMenu.cpp) retains its item selector. New keyboard actions use the authorized Creative slot packet. | Actual PC FUI |

The dedicated-server test opens a shared chest from two Windows game processes. Both start with the chest holding 64 sticks and send overlapping Shift + right-click requests. It checks that the chest is empty on both clients and queries the server independently for both inventory counts. Physical controller and Wii U hardware interaction remain unverified.

## Running the checks

Use a Windows Ninja/clang-cl PC build and prepared game assets. Supply `--resource-dir` and `--packs-dir` if the prepared directories differ from the repository defaults. The runners use isolated test saves.

```powershell
cmake --build build/pc --target LCEReborn LCERebornServer
python tools/tests/run_texture_pack_regression.py --build-dir build/pc --content-dir assets --check-header tools/tests/container_mouse_runtime_check.hpp --check-function RunContainerMouseRegression --completion-marker "PASS: 2x2 SDL container gestures" --output-dir build/inventory-shortcuts-2x2
$env:LCE_MOUSE_TEST_TABLE = "1"
$env:LCE_MOUSE_TEST_SMALL = "1"
python tools/tests/run_texture_pack_regression.py --build-dir build/pc --content-dir assets --check-header tools/tests/container_mouse_runtime_check.hpp --check-function RunContainerMouseRegression --completion-marker "PASS: 3x3 SDL container gestures" --output-dir build/inventory-shortcuts-3x3
python tools/tests/run_inventory_lan_regression.py --build-dir build/pc --content-dir assets
```

The FUI tests save screenshots in the output directories under `runtime`. Frames 01–07 cover pickup and QuickCraft preview/commit, 08–12 cover number swap, drop and both double clicks, and 13–14 cover Creative numbers and a restored preset.
