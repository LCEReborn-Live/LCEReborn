<div align="center">

![LCEReborn Live banner](docs/assets/lcereborn-live-banner.png)


**Legacy Console Edition with Live accounts and online play on Windows, Linux, Wii U, and Nintendo Switch (Beta).**

[English](#en) · [Русский](#ru) · [Website](https://lcereborn.xyz) · [Downloads](https://github.com/LCEReborn-Live/LCEReborn/releases/latest) · [LiveAPI](https://github.com/LCEReborn-Live/LiveAPI)

</div>

<a id="en"></a>

## English

**LCEReborn Live** brings Live accounts, friends, online worlds, and mini-games to Legacy Console Edition. It builds on the reconstructed Minecraft: Wii U Edition code for Aquatic Update 1.13 and includes Village & Pillage content adapted from the PS4 Legacy Edition update.

### Gameplay

- Play Survival or Creative alone, in local split screen, or online. Join compatible open sessions for Battle, Tumble, Glide, and Build. Leaderboards show global results, friends' scores, and personal records.
- Village & Pillage adds villages by biome, villager jobs and trading levels, the Wandering Trader, pillager outposts and raids, crossbows, cats, and pandas. Workstations include the cartography table, grindstone, stonecutter, smoker, and blast furnace. [Village & Pillage release notes](docs/releases/v1.3.0.md)
- The PC version supports keyboard and mouse, controller-specific button hints, and Java-style inventory controls, including dragging stacks, number-key swaps, offhand shortcuts, and Creative hotbar presets. [PC controls](docs/pc-input.md) · [Inventory controls](docs/java-inventory-controls.md)
- **Old Textures** ships with the PC and Wii U packages. PC players can also use OptiFine and Iris shader packs in single-player view. [PC graphics and packs](docs/pc-platform.md)

### Launcher and Live

- Sign in through your browser. The in-game **LCE Live** menu shows friends, invites, available worlds, and achievements your friends share. Live also syncs your achievements and supports account skins and capes. A friend's join link on the Live website opens the launcher. [Live website](https://lcereborn.xyz)
- The launcher shows formatted release notes and artwork from LCEReborn Live and upstream LCEReborn. It can receive notifications in the system tray and offers partial updates on Windows and Linux when compatible manifests are available. Supported Linux desktops store the Live session in the keyring. Discord Rich Presence shows your current activity and skin. [Launcher guide](docs/pc-launcher.md) · [Release notes](https://github.com/LCEReborn-Live/LCEReborn/releases/latest)

### Install on PC

Hosting a world? Separate **Windows and Linux dedicated-server packages** are also produced for releases. See [server setup](docs/dedicated-server.md).

1. Choose the Windows x64 installer or portable ZIP, or the Linux x64/ARM64 AppImage or portable archive. [Latest stable release](https://github.com/LCEReborn-Live/LCEReborn/releases/latest)
2. Start the launcher. All game assets are included; no separate download or import is needed.
3. Choose a profile and select **Play**. For Live features, sign in from the launcher.

The PC package includes prepared game data and stores your saves locally. [Bundled game data](docs/game-downloads.md)

### Install on Wii U or Nintendo Switch

The full console packages include prepared game data. The stable release includes Wii U alongside the PC builds. The Nintendo Switch Beta has its own download.

| Platform | File | How to start |
| --- | --- | --- |
| Wii U | Complete `.wuhb` bundle | Copy it to `wiiu/apps/` on an Aroma SD card, or run `python tools/launch_cemu.py "<path to Cemu>" --bundle "<file>.wuhb"`. [Stable release](https://github.com/LCEReborn-Live/LCEReborn/releases/latest) · [Wii U guide](docs/building.md) |
| Nintendo Switch (Beta) | `LCEReborn-Full.nro` | Copy it to `switch/` on the SD card and launch from the Homebrew Menu in application mode. An emulator uses its virtual SD card. [Switch Beta download](https://github.com/LCEReborn-Live/LCEReborn/releases/tag/v1.2.7) · [Switch guide](docs/switch-building.md) |

Open **LCE Live** in the game's main menu and enter the displayed code on your phone or PC. Your sign-in is saved for the next launch. Friends can see **Playing on Nintendo Switch** or **Playing on Wii U** when you're in a world or mini-game. [Enter your code](https://lcereborn.xyz/authorize)

### Live networking

To host for friends, open a world with online play enabled. Available friends' worlds appear in the **LCE Live** menu. On PC, the Live client tries direct TCP, then ICE/STUN peer-to-peer, then the relay. [PC networking](docs/p2p-build.md)

Enable **Voice Chat** in the audio settings during online play to use the default microphone with noise suppression and automatic voice detection. Hosts can adjust per-player voice traffic limits with `LCE_VOICE_MAX_PACKETS_PER_SECOND` and `LCE_VOICE_MAX_BYTES_PER_SECOND`. [Dedicated server guide](docs/dedicated-server.md)

### Build from source

See the build guides for [Windows and Linux](docs/pc-platform.md), [Nintendo Switch](docs/switch-building.md), and [Wii U](docs/building.md). Release build details are in [`docs/live-release.md`](docs/live-release.md). The separate server and website are maintained in [LiveAPI](https://github.com/LCEReborn-Live/LiveAPI).

The `main` branch also includes fixes made after v1.3.7 for minecart motion on powered loops in multiplayer and split-screen join prompts on PC. [Changes since v1.3.7](https://github.com/LCEReborn-Live/LCEReborn/compare/v1.3.7...main)

## Disclaimers

LCEReborn is a community reconstruction project and is not affiliated with or endorsed by Mojang Studios, Microsoft, 4J Studios, or Nintendo. Minecraft is a trademark of Mojang Studios and Microsoft; Wii U is a trademark of Nintendo.

## Special thanks

Special thanks to the team and contributors behind **[LCEReborn](https://github.com/LCEReborn/LCEReborn)**. LCEReborn Live is a fork of their project, and their work on the PC port is the foundation for our client and Live integration.

## Credits and license

The LCEReborn Live launcher logo was created by **hedwig**.

LCEReborn code is licensed under the [GNU GPL v3 or later](LICENSE). Third-party components retain their respective licenses.

<a id="ru"></a>

## Русский

**LCEReborn Live** добавляет в Legacy Console Edition аккаунты Live, друзей, сетевые миры и мини-игры. Игра основана на восстановленном коде Minecraft: Wii U Edition версии Aquatic Update 1.13 и включает контент Village & Pillage из обновления PS4 Legacy Edition.

### Игровые возможности

- Выживание и творческий режим в одиночку, на разделённом экране или по сети. Поиск открытых сессий Battle, Tumble, Glide и Build. В таблицах рекордов доступны общие результаты, результаты друзей и личные рекорды.
- Village & Pillage добавляет деревни по биомам, профессии и уровни торговли жителей, странствующего торговца, аванпосты и рейды разбойников, арбалеты, кошек и панд. Среди новых рабочих блоков — стол картографа, точило, камнерез, коптильня и плавильная печь. [Заметки к Village & Pillage](docs/releases/v1.3.0.md)
- На ПК есть клавиатура и мышь, подсказки для разных геймпадов и управление инвентарём в стиле Java Edition. Можно распределять стопки перетаскиванием, менять предметы клавишами 1–9, переключать вторую руку и сохранять наборы хотбара в творческом режиме. [Управление на ПК](docs/pc-input.md) · [Управление инвентарём](docs/java-inventory-controls.md)
- Набор **Old Textures** входит в сборки для ПК и Wii U. На ПК с одним игроком на экране можно использовать шейдерпаки OptiFine и Iris. [Графика и наборы ресурсов на ПК](docs/pc-platform.md)

### Лаунчер и Live

- Вход через браузер. В меню **LCE Live** видны друзья, приглашения, доступные миры и достижения, которыми поделились друзья. Live синхронизирует ваши достижения и поддерживает скины и плащи аккаунта. Ссылка для входа в мир друга с сайта открывает лаунчер. [Сайт Live](https://lcereborn.xyz)
- В лаунчере есть новости с иллюстрациями о релизах LCEReborn Live и оригинального LCEReborn, фоновые уведомления в трее и частичные обновления для Windows и Linux при наличии совместимого манифеста. В поддерживаемых средах Linux сессия Live хранится в системной связке ключей. Discord Rich Presence показывает, где вы играете, и отображает ваш скин. [Инструкция по лаунчеру](docs/pc-launcher.md) · [Заметки к релизу](https://github.com/LCEReborn-Live/LCEReborn/releases/latest)

### Установка на ПК

Для хостинга мира также собираются отдельные **dedicated-серверы для Windows и Linux**. Подробнее: [настройка сервера](docs/dedicated-server.md).

1. Выберите установщик или портативный ZIP для Windows x64 либо AppImage или портативный архив для Linux x64/ARM64. [Последний стабильный релиз](https://github.com/LCEReborn-Live/LCEReborn/releases/latest)
2. Запустите лаунчер. Все игровые ассеты уже включены; отдельное скачивание или импорт не нужны.
3. Выберите профиль и нажмите **Play**. Для функций Live войдите в аккаунт в лаунчере.

Игровые данные уже включены в сборку. Сохранения хранятся локально. [Игровые ассеты](docs/game-downloads.md)

### Установка на Wii U и Nintendo Switch

Полные консольные пакеты включают подготовленные игровые данные. Стабильный релиз включает Wii U и сборки для ПК. Для Nintendo Switch Beta есть отдельная ссылка.

| Платформа | Файл | Как запустить |
| --- | --- | --- |
| Wii U | Полный пакет `.wuhb` | Скопируйте файл в `wiiu/apps/` на SD-карте для Aroma или выполните `python tools/launch_cemu.py "<путь к Cemu>" --bundle "<файл>.wuhb"`. [Стабильный релиз](https://github.com/LCEReborn-Live/LCEReborn/releases/latest) · [Инструкция для Wii U](docs/building.md) |
| Nintendo Switch (Beta) | `LCEReborn-Full.nro` | Скопируйте файл в `switch/` на SD-карте и запустите через Homebrew Menu в режиме приложения. Для эмулятора используйте виртуальную SD-карту. [Скачать Switch Beta](https://github.com/LCEReborn-Live/LCEReborn/releases/tag/v1.2.7) · [Инструкция для Switch](docs/switch-building.md) |

Откройте **LCE Live** в главном меню игры и введите код с экрана на телефоне или ПК. Вход сохранится после перезапуска. Когда вы в мире или мини-игре, друзья увидят **Playing on Nintendo Switch** или **Playing on Wii U**. [Ввести код](https://lcereborn.xyz/authorize)

### Сеть Live

Чтобы друзья могли подключиться, откройте мир с включённой сетевой игрой. Доступные миры друзей появятся в меню **LCE Live**. На ПК клиент пробует прямое TCP-подключение, затем P2P через ICE/STUN и, если нужно, подключение через ретранслятор. [Сеть на ПК](docs/p2p-build.md)

Чтобы включить голосовой чат в сетевой игре, выберите **Voice Chat** в настройках звука. Игра использует микрофон по умолчанию, подавляет шум и автоматически определяет речь. Хост может настроить ограничения голосового трафика на игрока через `LCE_VOICE_MAX_PACKETS_PER_SECOND` и `LCE_VOICE_MAX_BYTES_PER_SECOND`. [Инструкция по выделенному серверу](docs/dedicated-server.md)

### Сборка из исходников

Инструкции по сборке есть для [Windows и Linux](docs/pc-platform.md), [Nintendo Switch](docs/switch-building.md) и [Wii U](docs/building.md). Сведения о сборке релизов находятся в [`docs/live-release.md`](docs/live-release.md). Сервер и сайт находятся в отдельном репозитории [LiveAPI](https://github.com/LCEReborn-Live/LiveAPI).

В ветке `main` после v1.3.7 исправлены движение вагонетки на кольце с энергорельсами в мультиплеере и подсказки входа в разделённый экран на ПК. [Изменения после v1.3.7](https://github.com/LCEReborn-Live/LCEReborn/compare/v1.3.7...main)

### Отдельная благодарность

Спасибо команде и участникам **[LCEReborn](https://github.com/LCEReborn/LCEReborn)**. LCEReborn Live — форк этого проекта: их работа над PC-портом стала основой нашего клиента и интеграции Live.

### Благодарности и лицензия

Логотип лаунчера LCEReborn Live создал **hedwig**.

LCEReborn основан на восстановленном коде Minecraft: Wii U Edition и других открытых компонентах. Проект не связан с Mojang Studios, Microsoft, 4J Studios или Nintendo и не одобрен ими. Minecraft — товарный знак Mojang Studios и Microsoft; Wii U — товарный знак Nintendo.

Код LCEReborn распространяется по лицензии [GNU GPL v3 или новее](LICENSE). Сторонние компоненты распространяются по своим лицензиям.

## Contributors

- [@kkerneldev](https://github.com/kkerneldev)
# Game assets and update metadata

Prepared game content is downloaded from the permanent `game-assets` release,
verified against `resources/game-assets.json`, and restored to ignored `assets/`.
GitHub Actions performs this automatically before packaging. Update manifests live
in the separate `update-manifests` release; binaries remain versioned.
See [asset and release pipeline documentation](docs/asset-releases.md).

