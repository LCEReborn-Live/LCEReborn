# Experimental Nintendo Switch port

LCEReborn runs as native homebrew on the first Nintendo Switch. It shares game code and the OpenGL renderer with PC and uses prepared Legacy Console assets. Releases build PC and Switch from the same source tag.

## Try a build

1. Download `LCEReborn-Full.nro` from the release's assets and copy it to `switch/` on the SD card. Open it in the Homebrew Menu. It includes the prepared game assets, with the updated default Minecraft textures and the optional Old Textures pack.
2. With the regular `LCEReborn.nro`, copy the matching PC release's prepared `assets/` directory to `switch/LCEReborn/`. The regular NRO includes client resources but needs these game assets.
3. For an emulator, copy the NRO to its virtual SD card before opening the file. Game saves and startup logs are written to `switch/LCEReborn/saves/` and `switch/LCEReborn/logs/`.

Open **LCE Live** on the main menu and enter the displayed code at [lcereborn.xyz/authorize](https://lcereborn.xyz/authorize). The session is restored on the next launch. Use **LCE Live** for friends and invitations, and **Invite Friends** in the pause menu of a hosted online world.

On hardware, run homebrew in application mode so the game has enough memory. The Switch port currently uses the Wii U save buffer limit.

## Prepare a complete SD-card ZIP

Use the matching PC release's prepared `assets/` folder. This ZIP remains an option for installations using external game data.

```sh
python tools/package_switch.py --client nintendo-switch-nro.zip --assets assets --output build/LCEReborn-Switch-SD.zip
```

Extract the resulting ZIP at the root of the SD card or emulator SD card. It contains `switch/LCEReborn/` with the client and prepared game assets.

GitHub Actions builds the standalone NRO for pull requests. Branch and release builds also restore the same pinned game assets used by PC and build the full NRO.

## Compile using devkitPro

Install devkitA64, libnx, switch-cmake, switch-tools, switch-mesa, switch-curl and the host tools CMake 3.24+, Ninja and Python 3. Then run:

```sh
python3 tools/build/deps.py build/deps
python3 tools/build/layout.py build/deps build/third_party
cmake -S . -B build/switch -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$DEVKITPRO/cmake/Switch.cmake" -DCMAKE_BUILD_TYPE=Release \
  -DLCE_BUILD_LAUNCHER=OFF
cmake --build build/switch --target LCEReborn_nro
```

To also build a single-file NRO from your prepared game data, configure the same build with `-DLCE_SWITCH_ASSETS_DIR=/path/to/assets` and build the target `LCEReborn_full_nro`. Copy `build/switch/LCEReborn-Full.nro` to the SD card.
