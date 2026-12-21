<a id="english"></a>

# ZTPP 0.8.1 — Zero Tolerance

[Русская версия](#руководство) · [Changelog](CHANGELOG.md#english) · [Build from source](#build-from-source) · [Report a bug](#report-a-bug)

ZTPP is a C++17 and SDL2 port of **Zero Tolerance** and **Zero Tolerance Underground**
for the Sega Mega Drive / Genesis. It recreates the original first-person view, cockpit HUD,
combat and campaigns, with optional improvements for modern displays and controls.

[Downloads](https://github.com/wowwillywodka/ztpp/releases) · [Customizable screenshots](#customizable-screenshots)

Highlights in **0.8.1** include the German edition, Russian translations and menus,
ZT level hacks, remappable gamepads, two expanded first-person views, Mega Scaling,
Dual YM2612 and custom music.
The [changelog](CHANGELOG.md#english) also covers fixes to enemy behaviour, weapons,
stairs, elevators and the Underground subway sequence.

![Zero Tolerance in ZTPP with the original HUD, radar and inventory](screenshot.png)

[Quick start](#quick-start) · [ROMs and saves](#roms-and-saves) · [Keyboard and mouse](#keyboard-and-mouse) · [Display](#display-and-gameplay) · [Audio](#audio) · [Custom music](#custom-music) · [Gamepads](#gamepads) · [Project goals](#project-goals)

## Quick start

On Windows, extract the entire **x64** or **x86** archive and keep `SDL2.dll` next
to `ztpp.exe`. The 32-bit **x86** build requires a CPU with SSE2.

On Mac, choose **x86_64** for Intel (macOS 10.15 Catalina or later) or **arm64** for
Apple Silicon (macOS 11 Big Sur or later). The release binaries include SDL2.

1. ROMs are not included. ZTPP scans `.gen`, `.bin` and `.md` files next to the executable.
   The interleaved `.smd` format is unsupported.
2. Start `ztpp` without arguments to open the launcher. Select a ROM from the list,
   use **Browse** or drop a file into the window. Choose the interface language and audio settings.
3. Press **Play**. During gameplay, press **Esc** for the menu. In **Options**, use
   **Tab** and **Shift+Tab** to change pages, the arrow keys to adjust settings and **Enter** to confirm.

To skip the launcher, pass the ROM path as the first argument.

```bash
./ztpp "path/to/game.gen"
```

## ROMs and saves

Both campaigns are playable from start to finish. The launcher identifies the ROM by its contents.

| Game | Profile folder |
| --- | --- |
| Zero Tolerance (USA, Europe) Rev A | `profiles/zt/` |
| Zero Tolerance (German), revisions `-00` and `-02` | `profiles/zt_german/` |
| Zero Tolerance Underground 1.5 | `profiles/ztu/` |
| Supported Russian translations and ZT level hacks | `profiles/hacks/<SHA-256>/` |

Each profile holds game settings, **five numbered saves and one quicksave**.
On the title screen, choose **Options → Load Game** to resume directly from any slot.
Press **Esc** in the slot list to return to Options.

Portable builds use the current working directory for profiles and shared settings.
If you launch from a terminal, run the program from the same directory each time.
The macOS app bundle uses `~/Library/Application Support/ztpp/`.

Keep a copy of your saves when upgrading. Compatibility across versions is not guaranteed.
Use in-game saves for ongoing campaigns while password support is still being verified.

### Interface language

Choose **English** (default) or **Русский** in the launcher or under **Options → Video → Language**
in the game. In the SDL launcher, **L** switches languages. The launcher and the in-game menus share
one setting in `ztpp_launcher.ini` across all ROMs. The menu font is built into the port. The ROM
still supplies the story text and voices.

### German edition of ZT

Select **Zero Tolerance (German)** in the launcher. Both known headers (`-00` and `-02`)
work without **Level Hack** and share saves and settings in `profiles/zt_german/`.
The German edition retains the English text and voices. It uses Sentries in place of
human soldiers, changes blood colours and restricts Sentry grenade attacks and grenade
loot to the second episode. Custom music uses the same `zt/` folder as Rev A.

### Russian translations of ZT

The launcher recognizes **Pirate**, **SergeyK (NewGame)**, **SergeyK & Pirate** and
**SeregaZ (30.07.2022)** by SHA-256.
Place them beside the executable or in its `zt_rus_roms/` directory, or use **Browse**.
These translations launch directly. A level hack based on one of them still requires **Level Hack**
on its first launch. Saves and settings stay in `profiles/hacks/<SHA-256>/` for each distinct ROM.

The cartridge supplies the in-game text, fonts and password keyboard independently of the
interface language. Passwords are case-sensitive. Use the on-screen keys, matching Cyrillic letters
or the original ASCII code.

For Russian speech, select the full SeregaZ ROM (2,819,417 bytes) and enable **Voice** in
the launcher or under **Options → Audio**. Both Original and Dual YM2612 use its built-in
recordings. The port uses the separate text and voice records for engine decks 2–4,
which the translation's floor table accidentally maps to deck 1.

### ZT level hacks

The launcher checks original ROMs and known translations by SHA-256. For modified ZT ROMs,
it checks the Rev A header, the standard 2 MiB or extended SeregaZ layout and all three ZMAP
level tables. Passing these checks does not guarantee a playable campaign.

1. Put the ROM next to `ztpp`, in `hacks/` or in `hacks/zt/`, or open it directly in the launcher.
2. Select the ROM, tick **Level Hack** (H in the SDL launcher), press **Play** and confirm the warning.
   For a direct first launch, `./ztpp "path/to/hack.bin" --level-hack` accepts the same risk.
3. After the game starts, you can reopen that ROM without confirmation. Renaming or moving it keeps
   the same saves. Changing any byte gives it a new profile and requires confirmation again.

To restore the warning for a hack, remove only `level_hack.ok` from its profile.
Diagnostic dumps do not record approval. Beyond Zero Tolerance prototypes and ZTU level hacks
are currently unsupported.

## Keyboard and mouse

| Action | Default input |
| --- | --- |
| Move forward / back, strafe left / right | W / S, A / D |
| Turn | Mouse or ← / → |
| Fire | Left mouse button or Space |
| Jump / crouch | J / C |
| Previous / next item | Z / X or mouse wheel |
| Map / pause menu | Tab / Esc |
| Quicksave / quickload | F5 / F9 |
| Fullscreen / sound test | F11 / F2 |
| Enter a password | P on the fighter selection screen |

Remap gameplay actions under **Options → Controls**. For console commands see [CONSOLE.md](CONSOLE.md).

## Display and gameplay

- **Game → Game Speed** sets the simulation rate. New profiles start at **12 Hz**.
  **Video → Frame Limit** controls rendering separately, from 5 to 60 FPS, with a default of 15.
  For smoother motion at the same gameplay speed, leave Game Speed at 12 Hz and try 60 FPS.
- **Video → Game View** defaults to **Classic**. Select **RealGecko** for a full-width
  world with instruments along the bottom. The horizontal field of view is 90° at 4:3
  and expands on wider displays. This works in a window and in fullscreen (**F11**).
  Menus and the map keep their original layout. The new view is based on
  [RealGecko’s Zero Tolerance port](https://github.com/Real-Gecko/zero-tolerance).
  Two independent settings appear on the Video page when this view is active.
  - **Shading** defaults to **RealGecko**, which blends adjacent lighting steps on walls
    and keeps the ROM's steps on sprites. **Smooth** also blends the sprite steps.
    Both modes derive RGB colours from the ROM lighting tables to remove alternating
    stripes without blurring textures. **Original** preserves the ROM steps and dithering.
    **Distance** darkens distant objects even on bright floors. **Off** disables distance
    shading. Night vision keeps its own palette.
  - **Gradient** controls the floor and ceiling. **Smooth** softens the original colour
    bands, **Dither** uses the ROM pixel pattern, **Extended** stretches the gradient
    over the full scene height, and **Flat** uses solid colours. The default is **Smooth**.
- Select **Video → Game View → Customizable** and choose **Customize View**, or press
  **F6** during gameplay to open the live editor. **F6** returns to the game.
  In **Shading → Original Smooth**, adjust the transition width between the
  game's lighting levels and the amount of wall dithering.
  Both expanded views show the enemy count at the left edge and health at
  the right, and the five inventory slots centred below the weapon. In
  **F6 → HUD**, choose the mini-map corner, size and transparency for both views.
  **F6 → Presets** saves up to eight custom views per game profile.
  Messages appear above the bar. Damage flashes follow the cockpit palette along the edges
  of the view, keeping the centre and weapon clear.
  In ZT both views extend the city and space panoramas above
  and below the original image using the ROM palette. The sniper building
  also extends beyond the original viewport. No extra files are needed.
  See [Fullscreen Customizable](CUSTOM_VIEW.md) for controls and Space Lab profiles.
- **Video → Aspect** offers 4:3, square pixels, 16:10, 16:9 and stretch. The window fits the selected
  aspect ratio automatically. The separate render scale setting has been removed.
- **Game → Enemy Count** defaults to **Original**, which tracks the first unsecured floor.
  **Current Floor** includes dormant enemies on your floor. Clearance and passwords follow the same rules in both modes.
- **Game → Inventory** lets you switch between the original five slots and unlimited inventory.

### Customizable screenshots

All three screenshots use **Customizable** at **16:9** with **Mega Scaling** enabled.
The space station shows the default preset. Press **F6** to adjust the view and
**F11** to enter or leave fullscreen.

![Zero Tolerance on the space station with the shotgun, expanded starfield and default HUD](docs/screenshots/customizable-station.png)

| Zero Tolerance · City skyline | Zero Tolerance Underground · Service corridor |
| --- | --- |
| ![City windows with the mini-map at the top right](docs/screenshots/customizable-city.png) | ![Two ceiling enemies with the mini-map at the bottom right](docs/screenshots/customizable-underground.png) |
| Mini-map at 105% size, 30% transparent | Mini-map at 95% size, 25% transparent |

### Mega Scaling

**Video → Mega Scaling** approximates how enemies, scenery and pickups might have moved
and scaled if Zero Tolerance had been released on Mega CD and used its built-in graphics
chip for these effects. The implementation draws on experiments with an AI-assisted port
of **Zero Tolerance Underground** to Mega CD.

Set **Video → Frame Limit** to **15 FPS** in ZTPP for a close match to the experimental
Mega CD port. Mega Scaling also works at higher frame rates, where movement and scaling
become much smoother while pixel edges stay sharp. The mode is off by default.

## Audio

Set volume, speech, music and sound hardware in the launcher or under **Options → Audio**.
Each game profile keeps its own settings.

- **Original YM2612** is the default. The emulated Z80 runs the GEMS driver from compatible Rev A ROMs.
  Other drivers use the port's single-chip player.
- **Dual YM2612** uses two chips and the port's sequencer for up to 12 FM voices.
  Each active DAC uses one FM voice. Speech timing follows the audio clock in both modes.
- In **Sound Test** (F2), **Enter** plays a selection, **Backspace** stops it and **D** switches
  hardware. Switching restarts the FM track and clears sound effects.

### Custom music

**Try one track first.** To replace the Zero Tolerance title music, put an MP3
at `zt/title.mp3` and enable **PCM MUSIC**. You should hear it on the title
screen and during briefings. Episodes keep their FM music unless you add more files.

1. Next to `ztpp.exe` on Windows or `ztpp` on macOS and Linux, create **`zt/`**
   for Zero Tolerance or **`ztu/`** for Underground. If you use `ztpp.app`, put the
   folders alongside the app. The German edition, supported translations and ZT
   level hacks share `zt/`.
2. Copy your tracks into the matching folder. Use the lowercase names below
   with **MP3**, **WAV** or **Ogg Vorbis** files. You can mix formats.
3. Select your ROM in the launcher. Enable **Sound**, **Music** and **PCM MUSIC**,
   then press **Play**. In game, use **Options → Audio** and **Save Settings**.
   PCM MUSIC starts off for each profile and works with both YM2612 modes.
4. Adjust **PCM Volume** for file playback. It defaults to **33%** of the master
   volume and ranges from 0 to 100%. It leaves FM music, speech and effects unchanged.

Example Windows installation with a partial soundtrack

```text
ztpp-win/
├── ztpp.exe
├── SDL2.dll
├── zt/
│   ├── title.mp3
│   ├── ep1.ogg
│   └── elevator.wav
└── ztu/
    ├── briefing.ogg
    └── ep1.mp3
```

| When it plays | Zero Tolerance | Underground |
| --- | --- | --- |
| Title screen | `zt/title.mp3` | `ztu/title.mp3` |
| Briefings, including the Underground subway intro | `zt/title.mp3` | `ztu/briefing.mp3` |
| Episode 1 | `zt/ep1.mp3` | `ztu/ep1.mp3` |
| Episode 2 | `zt/ep2.mp3` | — |
| Episode 3 | `zt/ep3.mp3` | — |
| Elevator | `zt/elevator.mp3` | `ztu/elevator.mp3` |
| Game over | `zt/gameover.mp3` | `ztu/gameover.mp3` |
| Ending | `zt/ending.mp3` | `ztu/ending.mp3` |

Every `.mp3` in the table can also be a `.wav` or `.ogg`. For each cue, ZTPP
tries **MP3 → WAV → OGG** and loops the first playable file. If none works,
only that cue falls back to the original ROM music.

**Still hearing FM?** Check that the music folder is next to the executable,
that PCM MUSIC is enabled for the selected ROM and that Windows hasn't hidden
a second extension such as `ep1.mp3.mp3`. After replacing a file, switch PCM MUSIC
off and back on to reload the current track.

## Gamepads

After selecting a ROM, open **Options → Gamepad**. From the Video page press
**LB** or **Shift+Tab** once. The native launcher uses the mouse and keyboard.
SDL2 controllers can connect during play. Disconnecting the active controller pauses the game.

| Action | Modern | Classic |
|---|---|---|
| Walk / turn | Left stick Y / right stick X | D-pad up/down and left/right |
| Strafe | Left stick X | LT / RT |
| Fire / jump / crouch | RT / A / LT | B / A / X |
| Previous / next item | LB / RB | LB / RB |
| Map / pause | Back / Start | Back / Start |

These are Xbox button names. Menus show labels for recognized PlayStation and Nintendo
controllers. Use the D-pad or left stick to navigate, A to select and B to go back.
On the fighter screen X opens the password grid. A enters a character, X deletes it,
and Start submits the password.

All four presets are editable. Select an action and press a button, pull a trigger or
move a stick. Repeat the same input to swap conflicting assignments. X or Delete clears
the selected binding. Quick save/load start unassigned. Reset restores the current preset.

**Modern** uses analog movement and turning. Full stick travel reaches walking speed in two
gameplay ticks. Changing direction carries that speed into a strafe. Release the stick to stop.
**Classic** treats directions as buttons and retains the original acceleration and coasting.
You can adjust dead zones, swap sticks and select a linear or quadratic response curve.
The test page displays inputs and lets you try rumble on supported devices.

Changes save immediately to `ztpp_gamepad.ini` in the working directory (macOS app
bundle uses `~/Library/Application Support/ztpp`). All ROMs share this file. Optional
extra SDL mappings are read from `gamecontrollerdb.txt` in that directory at startup.

## Project goals

- Online co-op for up to **8 players**.
- Support for **Beyond Zero Tolerance**.

## Build from source

Use a C++17 compiler, CMake 3.16 or later and SDL2.

| Platform | SDL2 setup |
| --- | --- |
| macOS | Xcode Command Line Tools and CMake 3.24+. CMake downloads and verifies SDL2 on first build. |
| Debian / Ubuntu | `sudo apt install libsdl2-dev`. Add `libgtk-3-dev` and `pkg-config` for the GTK launcher. |
| Windows | `vcpkg install sdl2` or `pacman -S mingw-w64-x86_64-SDL2` in MSYS2 MinGW64 |

Download `ym3438.c` and `ym3438.h` from [Nuked-OPN2](https://github.com/nukeykt/Nuked-OPN2)
into [src/opn2/](src/opn2/). The Z80 core and music decoders are included.
Run these commands from the repository root.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
cd build
./ztpp
```

On macOS, `./build.sh` builds for the current Mac. Use `./build_macos_arm64.sh` or
`./build_macos_x86_64.sh` to produce a portable ZIP in `dist/`. For an offline build,
set `-DFETCHCONTENT_SOURCE_DIR_SDL2=/path/to/SDL2-2.32.10` to an extracted source tree.
Local builds can use system SDL2 with `-DZTPP_BUNDLED_SDL2=OFF`.

With vcpkg, add
`-DCMAKE_TOOLCHAIN_FILE="<vcpkg>/scripts/buildsystems/vcpkg.cmake"` to the configure command.
Visual Studio normally places the executable in `build/Release/ztpp.exe`.

### Tests

Enable tests from the repository root. Substitute your own files for the sample paths.
The available tests depend on the supplied ROMs. Install Python 3 for the level hack and PCM music tests.

```bash
cmake -S . -B build-tests -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Release \
  -DZTPP_TEST_ROM="/roms/zt.gen" -DZTPP_TEST_ZTU_ROM="/roms/ztu.bin" \
  -DZTPP_TEST_GERMAN_ROM="/roms/ZEROTOL.BIN" -DZTPP_TRANSLATION_DIR="/roms/zt_rus_roms"
cmake --build build-tests --config Release --parallel
cd build-tests
ctest -C Release --output-on-failure
```

### Headless rendering

From the executable directory, run `./ztpp "path/to/game.gen" --dump frame.ppm` to render
one frame without a window. The [Dockerfile](Dockerfile) fetches Nuked-OPN2 during the build.
For Docker, run the commands below from the repository root.

```bash
mkdir -p out
docker build -t ztpp .
docker run --rm -v "$PWD/roms:/roms" -v "$PWD/out:/out" ztpp "/roms/your.gen" --dump /out/frame.ppm
```

## Report a bug

[Open an issue](https://github.com/wowwillywodka/ztpp/issues/new) with the port version,
OS, CPU architecture, ROM edition or SHA-256, and steps to reproduce. For a visual issue,
include the floor, viewing direction, Mega Scaling setting and a screenshot if possible.
Please keep ROM files out of reports.

Development and gameplay testing focus on macOS. Reports from Windows and Linux are welcome.
Rendering and gameplay can still differ from the original. The project uses the disassembly
and a fork of BlastEm to check specific scenarios.

## License

- ZTPP © **Willy Wodka** · **LGPL-2.1**.
- [superzazu/z80](src/z80/README.md) © Nicolas Allemand, [MIT](src/z80/LICENSE).
- [PCM music decoders and their licenses](src/third_party/README.md).
- `src/opn2/ym3438.*` (Nuked-OPN2), **LGPL-2.1**, fetched separately, © Alexey Khokholov.
- *Zero Tolerance* and all its data/assets are © their respective rights holders and are **not** part
  of this repository.

## Related repositories

- **ztextractor** — ROM data inspection and extraction tool · <https://github.com/wowwillywodka/ztextractor>

## Acknowledgements

- **DarthNuts088** and **Зиз** — for supporting my work.
- **Smoke** — the **BZTEdit** editor and map cell icons.
- **alex-west** — **zmap-tools** (ZMAP level format and ZT texture-bank references).
- **Firewing** & **Lurler** — **ZTEdit** / its modified version (ZMAP format).
- **Dr MeFiSto** (<https://github.com/lab313ru>) — the Ghidra plugin for reverse-engineering Mega Drive games.
- **realmonster** — [GEMS tools](https://github.com/realmonster/GEMS) used to study the sound driver.
- **ValleyBell** — GEMSPlay (GEMS PCM sample-bank format).
- **Nuked-OPN2** by **nukeykt** — the YM2612 / YM3438 emulator used for sound playback.
- **Claude (Anthropic)** — reverse-engineering, analysis, and most of the implementation.

---

<a id="руководство"></a>

# ZTPP 0.8.1 — порт Zero Tolerance

[English](#english) · [История изменений](CHANGELOG.md#русский) · [Сборка из исходников](#сборка-из-исходников) · [Сообщить об ошибке](#сообщить-об-ошибке)

ZTPP — порт **Zero Tolerance** и **Zero Tolerance Underground** с Sega Mega Drive / Genesis
на C++17 и SDL2. В нём воссозданы обе кампании, вид от первого лица, оригинальная приборная
панель и боевая система. Для современных экранов и устройств ввода есть дополнительные настройки.

[Скачать сборки](https://github.com/wowwillywodka/ztpp/releases) · [Скриншоты режима Customizable](#customizable-ru)

В **0.8.1** добавлены немецкая версия, русские переводы и меню, поддержка хаков уровней ZT,
настраиваемые геймпады, два расширенных вида от первого лица, Mega Scaling,
Dual YM2612 и своя музыка.
В [истории изменений](CHANGELOG.md#русский) также описаны исправления поведения врагов,
оружия, лестниц, лифтов и поездов в Underground.

![Zero Tolerance в ZTPP с оригинальной приборной панелью, радаром и инвентарём](screenshot.png)

[Быстрый старт](#быстрый-старт) · [Сохранения](#rom-и-сохранения) · [Клавиатура и мышь](#клавиатура-и-мышь) · [Изображение](#изображение-и-игровой-процесс) · [Звук](#звук) · [Своя музыка](#своя-музыка) · [Геймпады](#геймпады) · [Цели проекта](#цели-проекта)

## Быстрый старт

В Windows распакуйте архив **x64** или **x86** целиком. Оставьте `SDL2.dll` рядом
с `ztpp.exe`. Для 32-битной сборки **x86** нужен процессор с поддержкой SSE2.

Для Mac с процессором Intel выбирайте **x86_64** (от macOS 10.15 Catalina),
для Apple Silicon — **arm64** (от macOS 11 Big Sur). SDL2 уже входит в сборку.

1. ROM в комплект не входит. Лаунчер ищет файлы `.gen`, `.bin` и `.md` рядом с исполняемым
   файлом. Формат `.smd` с чередованием блоков не поддерживается.
2. Запустите `ztpp` без аргументов. Выберите ROM в списке, нажмите **Обзор** или перетащите
   файл в окно лаунчера. Выберите язык интерфейса и настройте звук.
3. Нажмите **Играть**. Во время игры клавиша **Esc** открывает меню. В **Настройках**
   переключайте страницы клавишами **Tab** и **Shift+Tab**, меняйте значения стрелками
   и подтверждайте выбор клавишей **Enter**.

Для запуска без лаунчера передайте путь к ROM первым аргументом.

```bash
./ztpp "путь/к/игре.gen"
```

## ROM и сохранения

Обе кампании можно пройти от начала до конца. Лаунчер определяет версию игры по содержимому файла.

| Игра | Папка профиля |
| --- | --- |
| Zero Tolerance (USA, Europe) Rev A | `profiles/zt/` |
| Zero Tolerance (немецкая версия), ревизии `-00` и `-02` | `profiles/zt_german/` |
| Zero Tolerance Underground 1.5 | `profiles/ztu/` |
| Поддерживаемые русские переводы и хаки уровней ZT | `profiles/hacks/<SHA-256>/` |

В профиле хранятся настройки игры, **пять нумерованных сохранений и одно быстрое**.
Чтобы продолжить с любого слота, на титульном экране выберите **Options → Загрузить**.
Клавиша **Esc** вернёт из списка слотов в настройки.

Портативная сборка хранит профили и общие настройки в текущей рабочей папке.
Если запускаете игру из терминала, каждый раз открывайте одну и ту же папку.
На macOS версия в виде приложения `.app` использует `~/Library/Application Support/ztpp/`.

Перед обновлением сохраните копию профиля. Совместимость сохранений между версиями
не гарантируется. Пока идёт проверка системы паролей, для продолжения кампании
лучше пользоваться внутриигровыми сохранениями.

### Язык интерфейса

Выберите **English** (по умолчанию) или **Русский** в лаунчере либо в игре через
**Options → Video → Language** (**Настройки → Видео → Язык**). В SDL-лаунчере язык можно
переключить клавишей **L**. Лаунчер и игровые меню используют общую настройку в
`ztpp_launcher.ini` для всех ROM. Шрифт меню встроен в порт. Сюжетные тексты и озвучка
по-прежнему берутся из ROM.

### Немецкое издание ZT

Выберите **Zero Tolerance (нем.)** в лаунчере. Обе версии заголовка (`-00` и `-02`)
запускаются без галочки **Хак уровней**. У них общая папка сохранений и настроек
`profiles/zt_german/`. Тексты и озвучка остались английскими. Солдат заменили на Sentry,
изменили цвет крови. Только во втором эпизоде Sentry бросают гранаты и их можно подобрать
с тел этих врагов. Для своей музыки используйте ту же папку `zt/`, что и для Rev A.

### Русские переводы ZT

Лаунчер распознаёт **Pirate**, **SergeyK (NewGame)**, **SergeyK & Pirate** и
**SeregaZ (30.07.2022)** по SHA-256.
Положите ROM рядом с исполняемым файлом, в подпапку `zt_rus_roms/` или выберите его через
**Обзор**. Эти переводы запускаются сразу. Для хака уровней на основе перевода при первом
запуске нужна галочка **Хак уровней**. У каждого образа свои сохранения и настройки в
`profiles/hacks/<SHA-256>/`.

Игровые тексты, шрифты и клавиатура пароля берутся из ROM независимо от языка интерфейса.
Пароль чувствителен к регистру. Можно выбрать символы на экране, набрать соответствующие
русские буквы или ввести исходный ASCII-код.

Для русской озвучки выберите полный ROM SeregaZ (2 819 417 байт) и включите **Голос**
в лаунчере или в разделе **Настройки → Звук**. Оба режима YM2612, Original и Dual,
воспроизводят записи из ROM. Для машинных отсеков 2–4 порт берёт отдельные записи
текста и голоса. В таблице перевода все четыре отсека ссылаются на первый.

### Хаки уровней ZT

Лаунчер сверяет оригинальные ROM и известные переводы по SHA-256. Для модификаций он
проверяет заголовок Rev A, стандартную структуру ROM на 2 МиБ или расширенную структуру
SeregaZ и все три таблицы уровней ZMAP. Успешная проверка не гарантирует проходимость кампании.

1. Положите ROM рядом с `ztpp`, в `hacks/` или `hacks/zt/`. Можно также открыть файл через лаунчер.
2. Выберите ROM, отметьте **Хак уровней** (в SDL можно нажать H), нажмите **Играть** и подтвердите
   запуск на свой риск. При первом запуске из терминала согласие даёт флаг
   `./ztpp "путь/к/хаку.bin" --level-hack`.
3. После старта игры повторное подтверждение для этого ROM не нужно. При переименовании или
   переносе файла сохранения остаются доступны. Изменение даже одного байта создаёт новый
   профиль и требует повторного подтверждения.

Чтобы снова увидеть предупреждение, удалите только `level_hack.ok` из профиля хака.
При выводе диагностического кадра подтверждение не запоминается. Прототипы Beyond Zero Tolerance
и хаки уровней ZTU пока не поддерживаются.

## Клавиатура и мышь

| Действие | По умолчанию |
| --- | --- |
| Вперёд / назад, шаг влево / вправо | W / S, A / D |
| Поворот | Мышь или ← / → |
| Огонь | Левая кнопка мыши или пробел |
| Прыжок / приседание | J / C |
| Предыдущий / следующий предмет | Z / X или колёсико мыши |
| Карта / меню паузы | Tab / Esc |
| Быстрое сохранение / загрузка | F5 / F9 |
| Полный экран / проверка звука | F11 / F2 |
| Ввод пароля | P на экране выбора бойца |

Назначения клавиш меняются в разделе **Настройки → Управление**. Команды консоли описаны в [CONSOLE.md](CONSOLE.md).

## Изображение и игровой процесс

- **Игра → Скорость игры** задаёт частоту игровой логики. Для новых профилей это **12 Гц**.
  **Видео → Лимит кадров** задаёт частоту отрисовки от 5 до 60 FPS, по умолчанию 15.
  Чтобы сделать движение плавнее и сохранить темп игры, оставьте 12 Гц и попробуйте 60 FPS.
- В **Видео → Вид игры** по умолчанию выбран **Classic**. В режиме **RealGecko** мир
  занимает всю ширину окна, а приборы собраны внизу. Угол обзора по горизонтали
  составляет 90° при 4:3 и увеличивается на широких экранах. Оба вида доступны
  в окне и на полном экране (**F11**). Меню и карта сохраняют исходную компоновку.
  Образцом для нового вида послужил [порт RealGecko](https://github.com/Real-Gecko/zero-tolerance).
  При выборе RealGecko в разделе «Видео» появляются две независимые настройки.
  - **Шейдинг** по умолчанию работает в режиме RealGecko. На стенах переходы между
    уровнями освещения плавные, а на спрайтах сохраняются ступени из ROM.
    «Плавный» сглаживает переходы и на спрайтах. Оба режима вычисляют цвета RGB
    по таблицам освещения из ROM, убирая полосы без размытия текстур.
    «Оригинал» сохраняет ступени и чередование пикселей из ROM. «По дальности»
    затемняет удалённые объекты даже на светлых этажах. «Выкл» отключает затенение по расстоянию.
    У ночного видения сохраняется своя палитра.
  - **Градиент** задаёт вид пола и потолка. «Плавный» сглаживает переходы цветов,
    «Дизеринг» возвращает узор из ROM, «Растянутый» распределяет градиент на всю
    высоту сцены, а «Однотонный» заливает пол и потолок сплошными цветами.
    По умолчанию выбран градиент «Плавный».
- Выберите **Видео → Вид игры → Настраиваемый**, затем **Настроить вид**.
  Во время игры **F6** открывает редактор и возвращает в игру.
  В разделе **Шейдинг → Ориг. плавный** можно настроить ширину переходов
  между ступенями освещения из игры и выраженность дизеринга на стенах.
  В обоих расширенных режимах число врагов находится слева, здоровье справа,
  пять слотов инвентаря по центру. В разделе **F6 → Интерфейс** выберите
  угол, размер и прозрачность мини-карты для обоих режимов. В разделе
  **F6 → Пресеты** можно сохранить до восьми вариантов вида для каждого
  игрового профиля. Сообщения появляются над панелью.
  При уроне края экрана вспыхивают в цвет фона кабины. Центр изображения
  и оружие сохраняют свои цвета.
  В ZT оба режима достраивают панорамы города и космоса сверху и снизу
  в палитре игры. Здание со снайпером видно и за границами исходного
  игрового окна. Дополнительные файлы для этого не нужны.
  [Управление и импорт настроек Space Lab](CUSTOM_VIEW.md#редактор-вида).
- **Видео → Формат экрана** позволяет выбрать 4:3, квадратные пиксели, 16:10, 16:9 или растяжение.
  Размер окна подбирается автоматически. Отдельная настройка масштаба рендеринга убрана.
- **Игра → Враги на HUD** по умолчанию показывает врагов на первом незачищенном этаже.
  Режим **Текущий этаж** учитывает всех врагов на этаже игрока, включая ещё не обнаруженных.
  Правила зачистки и выдачи паролей одинаковы в обоих режимах.
- **Игра → Инвентарь** позволяет выбрать пять слотов, как в оригинале, или снять ограничение.

<a id="customizable-ru"></a>

### Скриншоты режима Customizable

Все три кадра сняты в режиме **Настраиваемый** с форматом экрана **16:9**
и включённым **Mega Scaling**. На космической станции показан стандартный
пресет. Клавиша **F6** открывает редактор вида, **F11** переключает полноэкранный режим.

![Zero Tolerance на космической станции с дробовиком, звёздной панорамой и стандартной панелью режима Customizable](docs/screenshots/customizable-station.png)

| Zero Tolerance · Панорама города | Zero Tolerance Underground · Служебный коридор |
| --- | --- |
| ![Вид на город через окна и мини-карта справа сверху](docs/screenshots/customizable-city.png) | ![Два противника на потолке и мини-карта справа снизу](docs/screenshots/customizable-underground.png) |
| Размер карты 105%, прозрачность 30% | Размер карты 95%, прозрачность 25% |

### Mega Scaling

Режим **Видео → Mega Scaling** даёт примерное представление о том, как выглядели бы
перемещение и масштабирование врагов, декораций и предметов, если бы Zero Tolerance вышла
на Mega CD и использовала для этого встроенный графический чип консоли. В основе режима
лежат результаты экспериментов с портом **Zero Tolerance Underground** на Mega CD,
созданным с помощью ИИ.

Чтобы получить результат, очень близкий к экспериментальному порту на Mega CD, установите
в ZTPP лимит **15 FPS** в разделе **Видео → Лимит кадров**. Mega Scaling работает и при
более высокой частоте кадров. Движение и масштабирование становятся гораздо плавнее,
а пиксели остаются чёткими. По умолчанию режим выключен.

## Звук

Громкость, озвучку, музыку и режим YM2612 можно настроить в лаунчере или в разделе
**Настройки → Звук**. Параметры сохраняются отдельно для каждого профиля.

- **Original YM2612** включён по умолчанию. Эмулятор Z80 исполняет драйвер GEMS из совместимых
  ROM Rev A. Для остальных драйверов используется одночиповый проигрыватель порта.
- **Dual YM2612** использует два чипа и секвенсор порта. Доступно до 12 FM-каналов.
  Каждый активный ЦАП занимает один FM-канал. В обоих режимах темп речи задаётся аудиосистемой.
- В меню проверки звука (**F2**) клавиша **Enter** запускает трек или эффект, **Backspace**
  останавливает звук, **D** переключает режим YM2612. При переключении FM-трек начинается
  заново, звуковые эффекты сбрасываются.

### Своя музыка

**Для проверки хватит одного трека.** Положите MP3-файл в `zt/title.mp3`
и включите опцию **Музыка PCM**. В Zero Tolerance он заиграет на титульном экране
и во время брифингов. В самих эпизодах останется оригинальная FM-музыка.

1. Рядом с `ztpp.exe` в Windows или `ztpp` в macOS и Linux создайте папку **`zt/`**
   для Zero Tolerance или **`ztu/`** для Underground. Если используете `ztpp.app`,
   создайте папки рядом с приложением. Немецкая версия, поддерживаемые переводы
   и хаки уровней ZT используют общую папку `zt/`.
2. Скопируйте треки в нужную папку. Назовите файлы строчными буквами по таблице
   ниже. Поддерживаются **MP3**, **WAV** и **Ogg Vorbis**. Форматы можно сочетать.
3. Выберите ROM в лаунчере. Включите опции **Звук**, **Музыка** и **Музыка PCM**,
   затем нажмите **Играть**. Эти же опции доступны в игре в разделе
   **Настройки → Звук**. После изменения параметров нажмите **Сохранить настройки**.
   По умолчанию музыка PCM выключена для каждого профиля. Она работает в обоих режимах YM2612.
4. Настройте **Громкость PCM**. Диапазон ползунка — от 0 до 100% общей громкости,
   начальное значение — **33%**. Громкость FM-музыки, речи и эффектов останется прежней.

Пример для Windows с частичной заменой музыки

```text
ztpp-win/
├── ztpp.exe
├── SDL2.dll
├── zt/
│   ├── title.mp3
│   ├── ep1.ogg
│   └── elevator.wav
└── ztu/
    ├── briefing.ogg
    └── ep1.mp3
```

| Когда звучит музыка | Zero Tolerance | Underground |
| --- | --- | --- |
| Титульный экран | `zt/title.mp3` | `ztu/title.mp3` |
| Брифинги, включая вступление в метро в Underground | `zt/title.mp3` | `ztu/briefing.mp3` |
| Эпизод 1 | `zt/ep1.mp3` | `ztu/ep1.mp3` |
| Эпизод 2 | `zt/ep2.mp3` | — |
| Эпизод 3 | `zt/ep3.mp3` | — |
| Лифт | `zt/elevator.mp3` | `ztu/elevator.mp3` |
| Поражение | `zt/gameover.mp3` | `ztu/gameover.mp3` |
| Концовка | `zt/ending.mp3` | `ztu/ending.mp3` |

Вместо любого `.mp3` из таблицы можно использовать `.wav` или `.ogg`. Для каждой сцены
порт проверяет файлы в порядке **MP3 → WAV → OGG** и зацикливает первый, который
удалось воспроизвести. Если подходящего файла нет, только для этой сцены звучит
оригинальная музыка из ROM.

**Всё ещё слышна FM-музыка?** Проверьте, что папка с музыкой лежит рядом с исполняемым
файлом, а «Музыка PCM» включена для выбранного ROM. В Windows включите отображение
расширений, чтобы исключить двойное расширение вроде `ep1.mp3.mp3`. После замены файла
выключите и снова включите «Музыку PCM», чтобы перезагрузить текущий трек.

## Геймпады

После запуска ROM откройте **Настройки → Геймпад**. Со страницы «Видео» нажмите
**LB** или **Shift+Tab** один раз. В нативном лаунчере остаются мышь и клавиатура.
Контроллеры SDL2 можно подключать во время игры. При отключении активного геймпада
игра ставится на паузу.

| Действие | Современный | Классика |
|---|---|---|
| Ходьба / поворот | Левый стик по вертикали / правый по горизонтали | Крестовина вверх-вниз и влево-вправо |
| Шаг в сторону | Левый стик по горизонтали | LT / RT |
| Огонь / прыжок / приседание | RT / A / LT | B / A / X |
| Предыдущий / следующий предмет | LB / RB | LB / RB |
| Карта / пауза | Back / Start | Back / Start |

В таблице указаны кнопки Xbox. Для распознанных контроллеров PlayStation и Nintendo
подсказки в меню меняются автоматически. В меню используйте крестовину или левый стик,
A для выбора и B для возврата. На экране выбора бойца X открывает ввод пароля.
На экранной клавиатуре A вводит символ, X удаляет его, Start подтверждает пароль.

Все четыре раскладки можно менять. Выберите действие и нажмите кнопку или
триггер либо отклоните стик. Повторите ввод для обмена занятыми назначениями.
X или Delete очищает выбранное назначение. У быстрых сохранения и загрузки
по умолчанию кнопок нет. Сброс восстанавливает текущую раскладку.

В режиме **Современный** скорость зависит от отклонения стика. При полном отклонении
персонаж разгоняется за два игровых тика, сохраняет скорость при переходе в стрейф
и останавливается при отпускании стика. В режиме **Классика** направления работают
как кнопки, сохраняются оригинальные разгон и инерция.
Можно настроить мёртвые зоны, поменять стики местами, выбрать линейную или квадратичную
чувствительность. На странице проверки доступны тесты ввода и вибрации.

Изменения сразу сохраняются в общий для всех ROM файл `ztpp_gamepad.ini` в рабочей
папке (для macOS .app в `~/Library/Application Support/ztpp`). При запуске из этой
же папки загружается необязательный файл дополнительных раскладок SDL `gamecontrollerdb.txt`.

## Цели проекта

- Кооперативная игра по сети для **8 игроков**.
- Поддержка **Beyond Zero Tolerance**.

## Сборка из исходников

Понадобятся компилятор с поддержкой C++17, CMake версии 3.16 или новее и SDL2.

| Платформа | Установка SDL2 |
| --- | --- |
| macOS | Xcode Command Line Tools и CMake 3.24+. При первой сборке CMake скачает SDL2 и проверит контрольную сумму. |
| Debian / Ubuntu | `sudo apt install libsdl2-dev`. Для лаунчера GTK добавьте `libgtk-3-dev` и `pkg-config`. |
| Windows | `vcpkg install sdl2` или `pacman -S mingw-w64-x86_64-SDL2` в MSYS2 MinGW64 |

Скачайте `ym3438.c` и `ym3438.h` из [Nuked-OPN2](https://github.com/nukeykt/Nuked-OPN2)
в [src/opn2/](src/opn2/). Ядро Z80 и декодеры музыки уже включены в репозиторий.
Выполните команды из корня репозитория.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
cd build
./ztpp
```

На macOS команда `./build.sh` собирает игру под архитектуру текущего Mac.
Для переносимого ZIP-архива в `dist/` запустите `./build_macos_arm64.sh` или
`./build_macos_x86_64.sh`. Для сборки без сети укажите папку с распакованными
исходниками SDL2 через `-DFETCHCONTENT_SOURCE_DIR_SDL2=/path/to/SDL2-2.32.10`.
Для локального запуска можно выбрать системную SDL2 через `-DZTPP_BUNDLED_SDL2=OFF`.

Если используете vcpkg, добавьте
`-DCMAKE_TOOLCHAIN_FILE="<vcpkg>/scripts/buildsystems/vcpkg.cmake"` к команде конфигурации.
В Visual Studio исполняемый файл обычно находится в `build/Release/ztpp.exe`.

### Тесты

Запустите команды из корня репозитория. Подставьте пути к своим ROM. От доступных файлов
зависит набор проверок. Для тестирования хаков уровней и пользовательской музыки нужен Python 3.

```bash
cmake -S . -B build-tests -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Release \
  -DZTPP_TEST_ROM="/roms/zt.gen" -DZTPP_TEST_ZTU_ROM="/roms/ztu.bin" \
  -DZTPP_TEST_GERMAN_ROM="/roms/ZEROTOL.BIN" -DZTPP_TRANSLATION_DIR="/roms/zt_rus_roms"
cmake --build build-tests --config Release --parallel
cd build-tests
ctest -C Release --output-on-failure
```

### Отрисовка без окна

Для вывода одного кадра выполните `./ztpp "путь/к/игре.gen" --dump frame.ppm` из папки с программой.
При сборке через [Dockerfile](Dockerfile) ядро Nuked-OPN2 загружается автоматически.
Команды Docker выполняйте из корня репозитория.

```bash
mkdir -p out
docker build -t ztpp .
docker run --rm -v "$PWD/roms:/roms" -v "$PWD/out:/out" ztpp "/roms/your.gen" --dump /out/frame.ppm
```

## Сообщить об ошибке

[Создайте issue](https://github.com/wowwillywodka/ztpp/issues/new). Укажите версию порта,
ОС, архитектуру процессора, издание ROM или его SHA-256 и шаги для воспроизведения ошибки.
Если ошибка связана с графикой, укажите этаж, направление взгляда, включён ли Mega Scaling,
и по возможности приложите скриншот. Сам ROM прикладывать не нужно.

Основная разработка и игровые проверки идут на macOS. Особенно полезны отчёты с Windows
и Linux. В графике и игровой логике ещё встречаются расхождения с оригиналом.
Отдельные сценарии проверяем по дизассемблированному коду и в форке BlastEm.

## Лицензия

- ZTPP © **Willy Wodka** · **LGPL-2.1**.
- [superzazu/z80](src/z80/README.md) © Nicolas Allemand, [MIT](src/z80/LICENSE).
- [Декодеры пользовательской музыки и их лицензии](src/third_party/README.md).
- `src/opn2/ym3438.*` (Nuked-OPN2), **LGPL-2.1**, загружается отдельно, © Alexey Khokholov.
- *Zero Tolerance* и все её данные/ассеты © правообладателям и **не** входят в этот репозиторий.

## Связанные репозитории

- **ztextractor** — инструмент для анализа и извлечения данных из ROM · <https://github.com/wowwillywodka/ztextractor>

## Благодарности

- **DarthNuts088** и **Зиз** — за поддержку моей деятельности.
- **Smoke** — редактор **BZTEdit** и иконки клеток карты.
- **alex-west** — **zmap-tools** (формат уровней ZMAP и банки текстур ZT).
- **Firewing** и **Lurler** — **ZTEdit** / его модифицированная версия (формат ZMAP).
- **Dr MeFiSto** (<https://github.com/lab313ru>) — плагин для Ghidra под реверс игр Mega Drive.
- **realmonster** — [инструменты GEMS](https://github.com/realmonster/GEMS) для изучения звукового драйвера.
- **ValleyBell** — GEMSPlay (формат банка PCM-сэмплов GEMS).
- **Nuked-OPN2** от **nukeykt** — эмулятор YM2612 / YM3438 для воспроизведения звука.
- **Claude (Anthropic)** — реверс-инжиниринг, анализ и бо́льшая часть реализации.
