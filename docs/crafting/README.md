# Legacy Crafting reference

The target is the assisted crafting menu in Minecraft PlayStation 4 Edition 1.95, dated September 9, 2019. The menu uses LCEReborn's existing FUI, item rendering and input hints. **[The manifest](ps4-1.95-layout.tsv)** records each registry index with a concrete output, its metadata and count, inclusion and grid size, tab, horizontal family, vertical position, evidence and confidence. Tabs, families and rows are zero based. Columns with the `_2x2` suffix give the positions in the inventory menu. That menu omits Armor, filters the same mapping by recipe size and closes spaces left by unavailable families.

| Source | Evidence used |
| --- | --- |
| A | [4J Studios PS4 patch log](https://www.minecraftforum.net/forums/minecraft-editions/minecraft-playstation-4-edition/mcps4-discussion/2230179-ps4-patch-change-logs). 1.88 lists the walls, stairs, slabs and signs. 1.90 adds the loom, lectern, lantern, shield and crossbow. 1.91 adds the other workstations. 1.93 corrects the Classic stone slab recipe. 1.95 adds the wood-to-planks path. |
| B | [Crafting → Layout](https://minecraft.wiki/w/Legacy_Console_Edition_exclusive_features#Layout), read from the [November 2025 mirror](https://wiki.ronlab.site/content/minecraftwiki_en_all_maxi_2025-11/Legacy_Console_Edition_exclusive_features#Layout). It gives the seven tabs, named families and many relative positions. Its open questions cover stripped wood, dyed wool, coloured shulker boxes, maps, books and the three side modes. |
| C | [ibxtoycat, 07:50](https://www.youtube.com/watch?v=q0YRgyApB-Q&t=470s) shows the six inventory tabs, seven Structures families and the two stick results. [07:57](https://www.youtube.com/watch?v=q0YRgyApB-Q&t=477s) shows all twelve Food families. [08:00](https://www.youtube.com/watch?v=q0YRgyApB-Q&t=480s) and [08:40](https://www.youtube.com/watch?v=q0YRgyApB-Q&t=520s) show the twelve Tools families, with the wooden pickaxe between gold and stone. |
| D | [PS4 1.91 screenshots](https://muratcha.com/ps4-update-v191) confirm the nine recipes listed below. The article shows the grid and output. |
| E | The author identifies this run as vanilla 1.95. The 1080p frames at [01:01:50](https://www.youtube.com/watch?v=nrlrE6KMQpw&t=3710s), [03:01:10](https://www.youtube.com/watch?v=nrlrE6KMQpw&t=10870s) and [04:06:30](https://www.youtube.com/watch?v=nrlrE6KMQpw&t=14790s) show the Structures, Armor and Decorations family layouts. [04:06:35](https://www.youtube.com/watch?v=nrlrE6KMQpw&t=14795s) shows banner patterns in the paper family. |
| F | [PS4 1.90 player captures](https://muratcha.com/ps4-update-v190) document the loom, lectern, lantern, shield, crossbow and six banner patterns. |

| Tab | 3×3 groups in order |
| --- | --- |
| Structures | Planks and wood, sticks and ladders, quartz and bricks, sandstone, workstations, chests, beds, fences and walls, gates, doors and trapdoors, stairs, slabs |
| Tools and Weapons | Pickaxes, shovels, axes, hoes, shears, fishing rods, bows, swords, shield, buckets, torches, clocks |
| Food | Golden apples, soups, cookies, melon, seeds, pumpkin pie, fermented spider eye, blaze powder, magma cream, cake, sugar, bread |
| Armor | Helmets, chestplates, leggings, boots, leather horse armor |
| Mechanisms | Lamps, beacons, levers, redstone torches, repeaters, daylight sensors, end crystals, hoppers, buttons, pressure plates, observers, pistons |
| Transport | Rails, minecart, chest minecart, furnace minecart, TNT minecart, hopper minecart, boats |
| Decorations | Glass, resource blocks, terracotta, concrete powder, dyes, carpets, wool, pots, stands, end rods, paper, unpacking blocks |

| Recipe | Ingredients and evidence |
| --- | --- |
| Smoker | Furnace plus four logs. D shows logs and documents stripped logs. LCEReborn also accepts the six bark inputs it previously registered. |
| Campfire | Three sticks, coal or charcoal, three compatible wood inputs. D confirms the cost. LCEReborn retains its registered stripped wood forms. |
| Barrel | Six sticks and two wooden slabs, visible in D. |
| Composter | Seven wooden slabs, visible in D. |
| Blast furnace | Five iron ingots, furnace and three smooth stone, visible in D. |
| Smithing table, fletching table, cartography table | Four planks per recipe, with two iron ingots, flint or paper respectively. D. |
| Grindstone | Two sticks, two planks and one stone slab. D. |
| Stonecutter | Three stone and one iron ingot. D. |
| Loom, lectern, lantern | Two strings and two planks, four wooden slabs and a bookshelf, eight iron nuggets and a torch respectively. F. |
| Packed ice | Nine ice. Documented in the [Legacy edition history](https://minecraft.wiki/w/Packed_ice#Legacy_Console_Edition) from PS4 1.83. The new recipe is appended to preserve existing wire indices. |
| Scaffolding, signs, decorative stone | Scaffolding is in the sticks family. Signs retain their wood type. Stairs, slabs and walls retain the input material and go in their corresponding groups. A, B. |

The table keeps distinct counts and paths, such as four sticks from planks and one from bamboo, glass panes via different recipes, and separate bed colours. Equivalent material choices share a display entry. The registry export and the runtime test cover every displayed recipe ID, including paths with item metadata or tags. Entries outside the ordinary menu carry no vertical position.

Unverified historical details include the internal order of most wood, material and colour sets, exact 1.95 placement of stripped wood and dyed wool, map/book cloning and shulker choices, the full side-mode navigation, and starting icons of Mechanisms and Transport. Existing entries in those areas stay available in the documented family where known. The stone button stays in the button family, with its vertical placement provisional. Individual layouts in the source sometimes use broad labels such as “all colours,” and the numeric rows in the manifest for those cases describe the project build.

To verify against the Windows build:

```powershell
cmake --build build/pc --target LCEReborn LCERebornServer LCERebornLauncher --parallel 6
$env:LCE_CRAFTING_CAPTURE_DIR = (New-Item -ItemType Directory -Force build/legacy-crafting-check).FullName
python tools/tests/run_texture_pack_regression.py --build-dir build/pc --content-dir assets --check-header tools/tests/legacy_crafting_runtime_check.hpp --check-function RunLegacyCraftingRegression --completion-marker "PASS: legacy crafting regression" --output-dir build/legacy-crafting-check
python tools/tests/generate_legacy_layout.py build/legacy-crafting-check/runtime/registered-crafting.tsv
python tools/tests/run_texture_pack_regression.py --build-dir build/pc --content-dir assets --check-header tools/tests/smoker_runtime_check.hpp --check-function RunSmokerRegression --completion-marker "PASS: blast furnace smelts ore" --output-dir build/legacy-crafting-smoker-check
```

The first runner opens the real PC FUI scenes at 1920×1080, creates a fresh inventory for each recipe, runs the Classic matcher and the shared client/server craft handler, checks refusal without a debit when one unit is missing, tests the side-mode operations and captures the menus. Its registry, availability and persistence checks are automated. The game has separate keyboard and gamepad hint resources. The isolated render captures the menus without the live input hint overlay or a world behind them.

A separate Windows client connected to a Windows dedicated server over loopback. It opened a server-side crafting table and created a smoker through the ordinary menu with one oak, birch, acacia and dark oak log each. A server console inventory query counted one smoker and zero furnaces or logs. The client retained those counts after synchronization. A second run supplied a fifth log and changed the client's local slot order. The client predicted leaving oak, then received the authoritative inventory with the spruce log and one smoker. The broader matrix of stale requests and special operations was exercised through the shared craft handler. Wii U hardware testing remains unverified.
