<div align="center">

![LCEReborn Live](docs/assets/lcereborn-live-banner.png)

# LCEReborn Live

**Legacy Console Edition with friends, online worlds, and mini-games.**

Windows · Linux · macOS · Wii U · Nintendo Switch

**[Download](https://github.com/LCEReborn-Live/LCEReborn/releases/latest)** &nbsp; · &nbsp; **[Live website](https://lcereborn.xyz)** &nbsp; · &nbsp; **[Release notes](https://github.com/LCEReborn-Live/LCEReborn/releases)**

[English](#en) · [Русский](#ru) · [Team / Команда](#contributors)

</div>

<a id="en"></a>

## About

**LCEReborn Live** is a fork of [LCEReborn](https://github.com/LCEReborn/LCEReborn) with Live accounts, friends, and online play. It builds on the reconstructed Minecraft: Wii U Edition code for the Aquatic Update and includes Village & Pillage content adapted from PS4 Legacy Edition.

### In the game

- **Survival and Creative.** Play alone, in local split screen, or online. Each local player can use their own profile, cosmetics, achievements, and statistics.
- **Battle, Tumble, Glide, and Build.** Join mini-games, compare leaderboard scores, or host a dedicated lobby. Compatible updated builds support sessions for up to 16 players.
- **Village & Pillage.** Villager professions and trading levels, raids, outposts, crossbows, cats, pandas, and new workstations.
- **Live.** Browser sign-in, friends, invites, available worlds, account skins and capes, synced achievements, and voice chat.
- **PC controls and graphics.** Keyboard and mouse, controllers, Java-style inventory controls, and OptiFine/Iris shader packs in single-player view. Old Textures is included on PC and Wii U.

### Download and play

Full packages include prepared game data. PC saves stay local.

| Platform | Download |
| :--- | :--- |
| <img src="docs/assets/platforms/windows11.svg" width="20" height="20" alt="" /> &nbsp; **Windows x64** | [Installer or portable ZIP](https://github.com/LCEReborn-Live/LCEReborn/releases/latest) |
| <img src="docs/assets/platforms/linux.svg" width="20" height="20" alt="" /> &nbsp; **Linux x64 / ARM64** | [AppImage or portable archive](https://github.com/LCEReborn-Live/LCEReborn/releases/latest) |
| <img src="docs/assets/platforms/apple.svg" width="20" height="20" alt="" /> &nbsp; **macOS** | [Downloads](https://github.com/LCEReborn-Live/LCEReborn/releases/latest) |
| <img src="docs/assets/platforms/wiiu.svg" width="20" height="20" alt="" /> &nbsp; **Wii U** | [Full `.wuhb` bundle](https://github.com/LCEReborn-Live/LCEReborn/releases/latest) |
| <img src="docs/assets/platforms/nintendoswitch.svg" width="20" height="20" alt="" /> &nbsp; **Nintendo Switch** | [`LCEReborn-Full.nro` in release assets](https://github.com/LCEReborn-Live/LCEReborn/releases) |

**On PC:** install or extract the package, open the launcher, choose a profile, and select **Play**. Link a Live account in the launcher for online features.

<details>
<summary><strong>Wii U and Switch setup</strong></summary>

- **Wii U:** copy the `.wuhb` bundle to `wiiu/apps/` on an Aroma SD card. For Cemu, run `python tools/launch_cemu.py "<path to Cemu>" --bundle "<file>.wuhb"`. [Wii U guide](docs/building.md)
- **Switch:** copy `LCEReborn-Full.nro` to `switch/` on the SD card and launch through Homebrew Menu in application mode. Emulators use their virtual SD card. [Switch guide](docs/switch-building.md)
- **Sign in:** open **LCE Live** in the main menu, then enter the displayed code at [lcereborn.xyz/authorize](https://lcereborn.xyz/authorize). Your sign-in is saved for the next launch.

</details>

### Play with friends

Open a world with online play enabled. Friends can find it in **LCE Live**. Enable **Voice Chat** in the audio settings to use your default microphone with noise suppression and automatic voice detection.

For a dedicated world or mini-game lobby, use the separate **Windows or Linux server package**. Players connect through **Add Server**. [Server setup](docs/dedicated-server.md)

<details>
<summary><strong>16-player sessions and networking</strong></summary>

Choose **Max players: 8 / 16** under **More Options** when creating a mini-game, or set `minigame-max-players=16` on a dedicated server. Use matching updated clients and check the selected release's notes. The HUD shows up to eight player icons; colours repeat after eight, and some maps share spawn points.

Battle's **Map size** setting offers **Auto / Small / Large / Large+**. Auto requests Large+ above eight players. Large+ requires a matching variant in your locally supplied map packs; when absent, the game falls back to Large, then Small. This repository does not include the map assets.

![Added Battle map size option: Large+](docs/assets/battle-largeplus.png)

The 21 Large+ variants are available as a separate [map ZIP](https://github.com/LCEReborn-Live/LCEReborn/releases/download/game-assets/battle-largeplus.zip). Release builds apply this pinned supplement over the unchanged base assets; compatible Windows and Linux x64/ARM64 partial updates deliver the added maps without downloading the base archive again. Switch full NRO and Wii U complete WUHB builds embed the maps; standalone builds use external content. The macOS build workflow restores the same supplement, but has no release packaging or automatic update workflow.

On PC, Live tries direct TCP, then ICE/STUN peer-to-peer, then relay. [Networking guide](docs/p2p-build.md)

</details>

### Guides and development

[Launcher & profiles](docs/pc-launcher.md) · [PC controls](docs/pc-input.md) · [Inventory](docs/java-inventory-controls.md) · [Graphics & packs](docs/pc-platform.md) · [Village & Pillage](docs/releases/v1.3.0.md)

**Build:** [Windows & Linux](docs/pc-platform.md) · [Wii U](docs/building.md) · [Switch](docs/switch-building.md)

Game assets are restored and verified separately for source builds; full player packages already include them. See [asset packaging](docs/asset-releases.md) and [release builds](docs/live-release.md). The Live backend and website live in [LiveAPI](https://github.com/LCEReborn-Live/LiveAPI).

---

<a id="ru"></a>

## О проекте

**LCEReborn Live** — форк [LCEReborn](https://github.com/LCEReborn/LCEReborn) с аккаунтами Live, друзьями и сетевой игрой. Основан на восстановленном коде Minecraft: Wii U Edition времён Aquatic Update и включает контент Village & Pillage из PS4 Legacy Edition.

### Что есть в игре

- **Выживание и творческий режим.** Играйте в одиночку, на разделённом экране или по сети. У каждого локального игрока могут быть свой профиль, косметика, достижения и статистика.
- **Battle, Tumble, Glide и Build.** Присоединяйтесь к мини-играм, сравнивайте рекорды или запускайте выделенное лобби. Совместимые обновлённые сборки поддерживают сессии до 16 игроков.
- **Village & Pillage.** Профессии и уровни торговли жителей, рейды, аванпосты, арбалеты, кошки, панды и новые рабочие блоки.
- **Live.** Вход через браузер, друзья, приглашения, доступные миры, скины и плащи аккаунта, синхронизация достижений и голосовой чат.
- **Управление и графика на ПК.** Клавиатура и мышь, геймпады, инвентарь в стиле Java и шейдерпаки OptiFine/Iris с одним игроком на экране. Old Textures входит в сборки для ПК и Wii U.

### Скачать и играть

Полные сборки уже содержат игровые данные. Сохранения на ПК хранятся локально.

| Платформа | Скачать |
| :--- | :--- |
| <img src="docs/assets/platforms/windows11.svg" width="20" height="20" alt="" /> &nbsp; **Windows x64** | [Установщик или портативный ZIP](https://github.com/LCEReborn-Live/LCEReborn/releases/latest) |
| <img src="docs/assets/platforms/linux.svg" width="20" height="20" alt="" /> &nbsp; **Linux x64 / ARM64** | [AppImage или портативный архив](https://github.com/LCEReborn-Live/LCEReborn/releases/latest) |
| <img src="docs/assets/platforms/apple.svg" width="20" height="20" alt="" /> &nbsp; **macOS** | [Скачать](https://github.com/LCEReborn-Live/LCEReborn/releases/latest) |
| <img src="docs/assets/platforms/wiiu.svg" width="20" height="20" alt="" /> &nbsp; **Wii U** | [Полный пакет `.wuhb`](https://github.com/LCEReborn-Live/LCEReborn/releases/latest) |
| <img src="docs/assets/platforms/nintendoswitch.svg" width="20" height="20" alt="" /> &nbsp; **Nintendo Switch** | [`LCEReborn-Full.nro` в файлах релиза](https://github.com/LCEReborn-Live/LCEReborn/releases) |

**На ПК:** установите или распакуйте сборку, откройте лаунчер, выберите профиль и нажмите **Play**. Для функций Live привяжите аккаунт в лаунчере.

<details>
<summary><strong>Установка на Wii U и Switch</strong></summary>

- **Wii U:** скопируйте пакет `.wuhb` в `wiiu/apps/` на SD-карте для Aroma. Для Cemu выполните `python tools/launch_cemu.py "<путь к Cemu>" --bundle "<файл>.wuhb"`. [Инструкция для Wii U](docs/building.md)
- **Switch:** скопируйте `LCEReborn-Full.nro` в `switch/` на SD-карте и запустите через Homebrew Menu в режиме приложения. Для эмулятора используйте виртуальную SD-карту. [Инструкция для Switch](docs/switch-building.md)
- **Вход в аккаунт:** откройте **LCE Live** в главном меню и введите код с экрана на [lcereborn.xyz/authorize](https://lcereborn.xyz/authorize). Вход сохранится после перезапуска.

</details>

### Играть с друзьями

Откройте мир с включённой сетевой игрой. Друзья найдут его в меню **LCE Live**. Включите **Voice Chat** в настройках звука: игра использует микрофон по умолчанию, подавляет шум и автоматически определяет речь.

Для отдельного мира или лобби мини-игры есть **серверные сборки Windows и Linux**. Игроки подключаются через **Add Server**. [Настройка сервера](docs/dedicated-server.md)

<details>
<summary><strong>Сессии на 16 игроков и подключение</strong></summary>

Выберите **Max players: 8 / 16** в **More Options** при создании мини-игры или задайте `minigame-max-players=16` на выделенном сервере. Нужны совместимые обновлённые клиенты; проверьте заметки выбранного релиза. Интерфейс показывает до восьми значков игроков, цвета повторяются после восьмого, а некоторые карты используют общие точки появления.

В Battle настройка **размера карты** предлагает **Auto / Small / Large / Large+**. Auto запрашивает Large+ при числе игроков больше восьми. Нужен соответствующий вариант карты в ваших локальных наборах; если его нет, игра выбирает Large, затем Small. Репозиторий не содержит файлов карт.

![Добавлен размер карты Battle: Large+](docs/assets/battle-largeplus.png)

21 вариант Large+ доступен отдельным [ZIP с картами](https://github.com/LCEReborn-Live/LCEReborn/releases/download/game-assets/battle-largeplus.zip). При сборке релиза дополнение накладывается на неизменённые базовые ассеты; совместимые частичные обновления Windows и Linux x64/ARM64 доставляют новые карты без повторной загрузки базового архива. Полные сборки Switch NRO и Wii U WUHB включают карты внутрь; отдельные клиенты используют внешние ассеты. Сборка macOS восстанавливает то же дополнение, но упаковка релизов и автоматическое обновление для неё пока не настроены.

На ПК Live пробует прямое TCP-подключение, затем P2P через ICE/STUN и подключение через ретранслятор. [Сеть на ПК](docs/p2p-build.md)

</details>

### Инструкции и разработка

[Лаунчер и профили](docs/pc-launcher.md) · [Управление на ПК](docs/pc-input.md) · [Инвентарь](docs/java-inventory-controls.md) · [Графика и наборы ресурсов](docs/pc-platform.md) · [Village & Pillage](docs/releases/v1.3.0.md)

**Сборка:** [Windows и Linux](docs/pc-platform.md) · [Wii U](docs/building.md) · [Switch](docs/switch-building.md)

При сборке из исходников игровые ассеты восстанавливаются и проверяются отдельно; в полные пакеты для игроков они уже включены. Подробнее: [упаковка ассетов](docs/asset-releases.md) и [сборка релизов](docs/live-release.md). Серверная часть Live и сайт находятся в [LiveAPI](https://github.com/LCEReborn-Live/LiveAPI).

---

<a id="contributors"></a>

<h2 align="center">Team · Команда</h2>

<p align="center">
  <a href="https://github.com/kkerneldev">
    <picture>
      <source media="(prefers-color-scheme: dark)" srcset="docs/assets/contributors/kkerneldev-dark.png" />
      <img src="docs/assets/contributors/kkerneldev-light.png" width="220" height="200" alt="@kkerneldev — Project owner" />
    </picture>
  </a>
  <a href="https://github.com/Hedwig7s">
    <picture>
      <source media="(prefers-color-scheme: dark)" srcset="docs/assets/contributors/hedwig-dark.png" />
      <img src="docs/assets/contributors/hedwig-light.png" width="220" height="200" alt="@Hedwig7s — Logo designer" />
    </picture>
  </a>
</p>

### Credits & license · Благодарности и лицензия

Thanks to the **[LCEReborn team and contributors](https://github.com/LCEReborn/LCEReborn)** for the PC port that made this fork possible. The launcher logo was created by **[hedwig](https://github.com/Hedwig7s)**.

Спасибо **[команде и участникам LCEReborn](https://github.com/LCEReborn/LCEReborn)** за PC-порт, ставший основой этого форка. Логотип лаунчера создал **[hedwig](https://github.com/Hedwig7s)**.

Code: **[GNU GPL v3 or later](LICENSE)**. Third-party components keep their own licenses. / Код: **GNU GPL v3 или новее**. Сторонние компоненты сохраняют свои лицензии.

<sub>Unofficial community project. Not affiliated with or endorsed by Mojang Studios, Microsoft, 4J Studios, or Nintendo. Minecraft is a trademark of Mojang Studios and Microsoft; Wii U is a trademark of Nintendo.</sub>

<sub>Неофициальный проект сообщества. Не связан с Mojang Studios, Microsoft, 4J Studios или Nintendo и не одобрен ими. Minecraft — товарный знак Mojang Studios и Microsoft; Wii U — товарный знак Nintendo.</sub>
