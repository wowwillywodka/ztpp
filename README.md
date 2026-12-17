# ztpp 0.8.1 — Zero Tolerance port (C++ / SDL2)

[What's new in the 0.8.1 release candidate](CHANGELOG.md#english)

A from-scratch reimplementation of **Zero Tolerance** (Sega Mega Drive / Genesis, 1994) in
C++/SDL2 — a first-person engine rebuilt from behaviour, not a decompilation. Work in progress.

> 🎮 **The ztpp 0.8 demo is out.** Download it from the
> [demo-v0.8 GitHub Release](https://github.com/wowwillywodka/ztpp/releases/tag/demo-v0.8).

![ztpp running in reference mode — the original Zero Tolerance cockpit HUD](screenshot.png)

*Reference mode — the original ZT cockpit HUD with the first-person view, radar and inventory (macOS build).*

> Created with heavy use of **Claude (Anthropic's AI)** — the reverse-engineering,
> analysis, and most of the implementation were done together with it.

> ZTPP supports **Zero Tolerance** (US/EU Rev A and German editions) and **Zero Tolerance Underground** 1.5.
> Beyond Zero Tolerance prototypes are [planned](#planned).

> Development is intentionally **very slow-paced** — this is a hobby project.

> Development and gameplay testing primarily use macOS. Linux and Windows still need
> gameplay testing on real hardware.

## Demo release 0.8

The demo supports the original **Zero Tolerance (ZT)** and **Zero Tolerance Underground (ZTU)**.
Both games can be completed from start to finish.

**Passwords are not fully implemented yet.** Use in-game save files to keep progress; save-file
compatibility with future versions is not guaranteed.

**ROMs are not included.** Put your legally obtained original ROM files next to `ztpp`, then select
the game in the launcher. You can also use **Browse** or drag and drop.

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

The launcher checks the original ZT Rev A, German and ZTU 1.5 ROMs by SHA-256. For a modified ZT Rev A
ROM, it checks the 2 MiB layout and all three ZMAP signatures. ZTU hacks and Beyond Zero Tolerance
are disabled. A compatible layout does not guarantee a playable campaign.

1. Put the ROM next to `ztpp`, in `hacks/` or in `hacks/zt/`, or open it directly in the launcher.
2. Select the ROM, tick **Level Hack** (H in the SDL launcher), press **Play** and confirm the warning.
   For a direct first launch, `./ztpp "path/to/hack.bin" --level-hack` accepts the same risk.
3. After the game starts, you can reopen that ROM without confirmation. Renaming or moving it keeps
   the same saves. Changing any byte gives it a new profile and requires confirmation again.

Each hack has its own settings and saves in `profiles/hacks/<SHA-256>/`. The original games keep
`profiles/zt/`, `profiles/zt_german/` and `profiles/ztu/`. Delete only `level_hack.ok` in a hack's profile to ask again.
Diagnostic dumps do not record approval.

The macOS release archives are self-contained: they include SDL2 and SDL3, so end users do **not**
need Homebrew or a separate SDL installation. Run `./ztpp` from Terminal. The Intel build was also
tested on Apple Silicon through Rosetta 2.

Found a bug, startup issue, or have an idea? Please [open an issue](https://github.com/wowwillywodka/ztpp/issues/new).
Include the OS and version, CPU architecture, ROM used, steps to reproduce, and a screenshot or log
when possible.

## Custom music

Turn on **PCM MUSIC** in the launcher or **Options → Audio**. It defaults to off for each game.
Keep **Sound** and **Music** on. Place the folders beside the executable or beside `ztpp.app`
on macOS. For example, a local build can use `build/zt/title.mp3` and `build/ztu/ep1.ogg`.

| Folder | File names without extensions |
| --- | --- |
| `zt/` | `title`, `ep1`, `ep2`, `ep3`, `ending`, `gameover`, `elevator` |
| `ztu/` | `title`, `briefing`, `ep1`, `ending`, `gameover`, `elevator` |

For each segment the port tries `.mp3`, `.wav`, then `.ogg` (Vorbis) and loops the first playable
file. If none plays, that segment keeps its original ROM music. ZT uses `title` for its briefings
as well. ZTU uses `briefing` for its briefings, including the subway intro. Both YM2612 modes support PCM MUSIC.

With **PCM MUSIC** on, **PCM music volume** adjusts custom tracks from 0 to 100% of the master
volume. Each game remembers its own level, initially 33%. The slider leaves ROM music, speech
and sound effects unchanged.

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
Modern mode uses analog movement and turning. Classic mode treats directions as digital.
The test page displays inputs and lets you try rumble on supported devices.

Changes save immediately to `ztpp_gamepad.ini` in the working directory (macOS app
bundle uses `~/Library/Application Support/ztpp`). All ROMs share this file. Optional
extra SDL mappings are read from `gamecontrollerdb.txt` in that directory at startup.

## Goal
Build a port that is as **accurate to the original as possible** — reference-faithful to the Mega Drive
game — plus modern **quality-of-life** features that don't change the game itself (rebindable controls,
gamepad, save games, resolution / full-screen options, …). The game is playable start to finish —
the **v0.8 demo is available now**.

## What works
- **Options → Game → Enemy Count** defaults to **Original**, which tracks the first
  unsecured floor. Choose **Current Floor** to count enemies on the player's floor,
  including dormant enemies. Floor clearance, messages and passwords keep their original rules.
- **Options → Video → Mega Scaling** enables subpixel movement and scaling for enemies,
  scenery and pickups in ZT and ZTU. The scaler samples a single palette color per pixel
  to keep sprites crisp. Set the frame limit above the gameplay tick rate to see
  intermediate positions without changing game speed. The mode defaults to off.
- Rendering as close to the original as possible, reconstructed from the reverse-engineered draw
  algorithm (reference cockpit HUD, per-column CLUT shading, sprite scaling, panorama backgrounds)
- Original player physics (ZT inertia, integer Mega-Drive movement path, knockback/stun, stances)
- All 10 enemy types with byte-audited AI: attack cycles, telegraphs, walk-by-distance animation,
  death sequences, stealth/darkness rolls, pack alerts — no artificial i-frames, ROM damage model
- Bosses and the full episode-completion flow (briefings, MISSION CODE, gear carries over,
  victory returns to the intro)
- All weapons and items: cone auto-aim, distance damage curves, 5-slot inventory carousel,
  consumable drain, vest, corpse looting
- Stairs, elevators, doors, destructible & secret walls, explosions and chain detonations
- The background sniper on the rooftops (building overlay, ricochets, rocket tracer kill)
- "Sky walls": station windows and roof parapets swallow shots, the laser sight aims through them
- Character selection (perks, DECEASED cards), boot intro (SEGA / Accolade / Technopop / title),
  cutscenes, pause map (TAB)
- Sound through a **YM2612 / YM3438** chip emulator: GEMS music (FM/PSG/DAC), PCM voice samples,
  per-event SFX
- Set sound, music, volume, voice on/off and YM2612 mode in the ROM launcher before pressing
  **Play**. The game saves these settings per build on exit. Closing the launcher discards edits.
- In **Options**, use ↑/↓ to select a row, ←/→ to adjust a value and Enter to confirm.
  Tab and Shift+Tab switch pages. You can also click the arrows, +/− or the scale below a value.
- **Options → Audio** defaults to **Original YM2612**. With the Rev A driver the Z80 executes
  GEMS from your ROM. Other drivers use the single-chip player. **Dual YM2612** uses the
  port sequencer, up to 12 FM voices and two DACs. Each active DAC occupies one FM voice.
  In Sound Test (F2), press Enter to play, D to switch hardware, Backspace to stop.
  Switching restarts the current FM song and clears effects. Speech uses the ROM word delays on the audio clock, independent of simulation and rendering rates.
- Save/load (6 slots + quick), rebindable controls (4 presets), GZDoom-style console
- Mouse control with adjustable sensitivity and smooth camera turning (frame-interpolated view
  with a default simulation rate of 12 Hz)
- Optional unlimited inventory (the original 5-slot carousel stays the default)
- ROM launcher (native on macOS, SDL fallback everywhere; Win32/GTK best-effort)
- **Zero Tolerance Underground** — playable from start to finish

## Not done yet
- The password system (ROM-compatible encode/decode and entry screen exist, but open questions remain)
- A fully fixed-point render path (the math is float today, verified against MAME within 0.1%)
- There are still some discrepancies with the original here and there — behaviour keeps being
  verified against the disassembly and MAME and fixed as they are found
- Minor polish: elevator blue-void edge cases, exact flashlight ramp, small HUD discrepancies

## Planned
- Full support for **Beyond Zero Tolerance** (June & July prototypes);
  finishing **Zero Tolerance Underground**
- A "what if the game had shipped on Sega CD / 32X" mode — a purely visual what-if on the more capable
  hardware; gameplay and mechanics stay identical to the original.

## Requirements
- A C++17 compiler and **CMake ≥ 3.16**
- **SDL2**:
  - macOS: `brew install sdl2`
  - Linux (Debian/Ubuntu): `sudo apt install libsdl2-dev`
  - Windows: vcpkg (`vcpkg install sdl2`) or MSYS2 (`pacman -S mingw-w64-x86_64-SDL2`)
- **Nuked-OPN2** chip core — **not bundled**. Download `ym3438.c` and `ym3438.h` from
  <https://github.com/nukeykt/Nuked-OPN2> into [`src/opn2/`](src/opn2/) (see the note there).
- **Your own copy of the ROM.** It is **not** included — you supply the file yourself. No game data
  ships in this repo.

## Build
> The gamepad test ran with virtual controllers on macOS (Apple Silicon and Intel via Rosetta)
> and Linux (Ubuntu 24.04, SDL launcher). Windows x64 was cross-compiled with MinGW.

1. **Install SDL2** — `brew install sdl2` (Linux/Windows: see [Requirements](#requirements)).
2. **Add the Nuked-OPN2 chip core** (LGPL-2.1, *not* bundled): download `ym3438.c` and `ym3438.h`
   from <https://github.com/nukeykt/Nuked-OPN2> into [`src/opn2/`](src/opn2/).
3. **Configure & build:**
   ```bash
   cmake -B build
   cmake --build build --parallel
   ```
   On macOS you can instead just run `./build.sh` — it does both steps.

The project is built as **several translation units** (`src/`, `src/rom/`, `src/render/`) rather than one
unity file, so incremental rebuilds are quick and `--parallel` speeds up a clean build. Sources are globbed
with `CONFIGURE_DEPENDS`, so adding or removing a `.cpp` is picked up on the next build without re-running
`cmake` by hand.

The resulting binary is `build/ztpp` (see [Run](#run) below).
On Windows pass your toolchain, e.g. `cmake -B build -DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake`.

### Docker (optional)
A `Dockerfile` builds it reproducibly (Linux container, fetches Nuked-OPN2 for you):
```bash
docker build -t ztpp .
docker run --rm -v "$PWD/roms:/roms" -v "$PWD/out:/out" ztpp "/roms/your.gen" --dump /out/frame.ppm
```
(The interactive window needs OS-specific X11/Wayland forwarding; headless `--dump` works as-is.)

## Run
```bash
./build/ztpp "path/to/Zero Tolerance (ROM).gen"
```
Headless render of one frame (no window): `./build/ztpp <rom> --dump out.ppm`.
Controls and the in-game console are documented in [`CONSOLE.md`](CONSOLE.md).

## License
- Port source code: **LGPL-2.1** — © **Willy Wodka**.
- [superzazu/z80](src/z80/README.md) © Nicolas Allemand, [MIT](src/z80/LICENSE).
- `src/opn2/ym3438.*` (Nuked-OPN2): **LGPL-2.1**, fetched separately, © Alexey Khokholov.
- *Zero Tolerance* and all its data/assets are © their respective rights holders and are **not** part
  of this repository.

## Related repositories
- **ztextractor** — data inspection/extraction tool for the ROM: <https://github.com/wowwillywodka/ztextractor>

## Acknowledgements
- **Smoke** — the **BZTEdit** editor; the map-cell icons used in the port come from it.
- **alex-west** — **zmap-tools** (ZMAP level format and ZT texture-bank references).
- **Firewing** & **Lurler** — **ZTEdit** / its modified version (ZMAP format).
- **Dr MeFiSto** (<https://github.com/lab313ru>) — the Ghidra plugin for reverse-engineering Mega Drive games.
- **realmonster** — GEMS tools (<https://github.com/realmonster/GEMS>); the port's understanding of GEMS sound is based on them.
- **ValleyBell** — GEMSPlay (GEMS PCM sample-bank format).
- **Nuked-OPN2** by **nukeykt** — the YM2612 / YM3438 emulator used for sound playback.
- **Claude (Anthropic)** — reverse-engineering, analysis, and most of the implementation.

---
---

<a id="руководство"></a>

# ztpp 0.8.1 — порт Zero Tolerance (C++ / SDL2)

[Что нового в релиз-кандидате 0.8.1](CHANGELOG.md#русский)

Реимплементация игры **Zero Tolerance** (Sega Mega Drive / Genesis, 1994) на C++/SDL2 с нуля —
движок от первого лица, воссозданный по поведению (это **не** декомпиляция). В разработке.

> 🎮 **Вышла демоверсия ztpp 0.8.** Скачать её можно на
> [странице релиза demo-v0.8 на GitHub](https://github.com/wowwillywodka/ztpp/releases/tag/demo-v0.8).

![ztpp в reference-режиме — оригинальный кокпит-HUD Zero Tolerance](screenshot.png)

*Reference-режим — оригинальный кокпит-HUD ZT: вид от первого лица, радар и инвентарь (сборка на macOS).*

> Сделано при активном участии **Claude (ИИ от Anthropic)** — реверс-инжиниринг,
> анализ и бо́льшая часть реализации выполнены вместе с ним.

> ZTPP поддерживает **Zero Tolerance** (US/EU Rev A и немецкое издание) и **Zero Tolerance Underground** 1.5.
> Поддержка прототипов Beyond Zero Tolerance [планируется](#планируется).

> Разработка сознательно ведётся **очень неспешно** — это хобби-проект.

> Основная разработка и игровые проверки идут на macOS. На Linux и Windows
> ещё нужна проверка игрового процесса на реальных устройствах.

## Демоверсия 0.8

Демоверсия поддерживает оригинальные **Zero Tolerance (ZT)** и **Zero Tolerance Underground (ZTU)**.
Обе игры можно пройти от начала до конца.

**Пароли пока реализованы не полностью.** Для сохранения прогресса используйте внутриигровые
сохранения; совместимость файлов сохранений между будущими версиями пока не гарантируется.

**ROM’ы в архив не входят.** Положите легально полученные оригинальные ROM-файлы рядом с `ztpp`,
затем выберите игру в лаунчере. Ещё можно нажать **Browse** или перетащить файл в окно.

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

Лаунчер сверяет SHA-256 оригинальных ROM ZT Rev A, немецкого издания и ZTU 1.5. Для изменённого ROM ZT Rev A
он проверяет размер 2 МиБ и сигнатуры всех трёх карт ZMAP. Хаки ZTU и Beyond Zero Tolerance
отключены. Совместимость формата не гарантирует, что все уровни можно пройти.

1. Положите ROM рядом с `ztpp`, в `hacks/` или `hacks/zt/`. Можно также открыть файл через лаунчер.
2. Выберите ROM, отметьте **Level Hack** (в SDL можно нажать H), нажмите **Play** и подтвердите
   запуск на свой риск. При первом запуске из терминала согласие даёт флаг
   `./ztpp "путь/к/хаку.bin" --level-hack`.
3. После старта игры повторное подтверждение для этого ROM не нужно. При переименовании или
   переносе файла сохранения остаются доступны. Изменение даже одного байта создаёт новый
   профиль и требует повторного подтверждения.

Настройки и сохранения каждого хака лежат в `profiles/hacks/<SHA-256>/`. Оригинальные игры
по-прежнему используют `profiles/zt/`, `profiles/zt_german/` и `profiles/ztu/`. Чтобы вернуть предупреждение, удалите
только `level_hack.ok` из профиля хака. Вывод диагностических кадров не запоминает согласие.

Архивы macOS самодостаточны: SDL2 и SDL3 уже находятся внутри, поэтому конечному пользователю не
нужны Homebrew и отдельная установка SDL. Запускайте `./ztpp` из Терминала. Intel-версия также
проверялась на Apple Silicon через Rosetta 2.

Нашли баг, проблему с запуском или хотите предложить улучшение? Пожалуйста,
[создайте issue](https://github.com/wowwillywodka/ztpp/issues/new). Укажите ОС и её версию,
архитектуру компьютера, используемый ROM, шаги воспроизведения и, если возможно, приложите
скриншот или лог.

## Своя музыка

Включи **PCM MUSIC** в лаунчере или в **Options → Audio**. По умолчанию эта настройка выключена
для каждой игры. **Sound** и **Music** должны быть включены. Папки положи рядом с исполняемым
файлом или рядом с `ztpp.app` на macOS. Для локальной сборки подойдут, например,
`build/zt/title.mp3` и `build/ztu/ep1.ogg`.

| Папка | Имена файлов без расширения |
| --- | --- |
| `zt/` | `title`, `ep1`, `ep2`, `ep3`, `ending`, `gameover`, `elevator` |
| `ztu/` | `title`, `briefing`, `ep1`, `ending`, `gameover`, `elevator` |

Для каждого сегмента порт проверяет по очереди `.mp3`, `.wav` и `.ogg` (Vorbis) и зацикливает
первый подходящий файл. Если файлы отсутствуют или не читаются, для этого сегмента звучит
оригинальная музыка из ROM. В ZT на брифингах звучит `title`. В ZTU для брифингов, включая
вступление в метро, используется `briefing`. PCM MUSIC работает в обоих режимах YM2612.

Когда включён **PCM MUSIC**, ползунок **PCM music volume** задаёт громкость треков из файлов
от 0 до 100% общей громкости. У каждой игры свой уровень, по умолчанию 33%. Громкость музыки
из ROM, речи и эффектов этот ползунок не меняет.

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
В современном режиме скорость зависит от отклонения стиков, в классическом
направления работают как кнопки. На странице теста можно проверить ввод
и вибрацию, если устройство её поддерживает.

Изменения сразу сохраняются в общий для всех ROM файл `ztpp_gamepad.ini` в рабочей
папке (для macOS .app в `~/Library/Application Support/ztpp`). При запуске из этой
же папки загружается необязательный файл дополнительных раскладок SDL `gamecontrollerdb.txt`.

## Цель
Сделать максимально **точный порт оригинала** — референс-достоверность к игре на Mega Drive — плюс современные
**quality-of-life** фичи, которые не меняют саму игру (переназначаемое управление, геймпад, сохранения, настройки
разрешения / полноэкранного режима, …). Игра проходится от начала до конца — **демоверсия v0.8 уже доступна**.

## Что готово
- **Настройки → Игра → Враги на HUD**. По умолчанию выбран «Оригинал», и счётчик показывает
  врагов на первом незачищенном этаже. В режиме «Текущий этаж» он показывает всех врагов
  на этаже игрока, включая ещё не обнаруженных. Правила зачистки, сообщений и выдачи паролей сохраняются.
- **Настройки → Видео → Mega Scaling** включает субпиксельное движение и плавное
  масштабирование врагов, декораций и предметов в ZT и ZTU. Каждый пиксель получает
  один цвет из палитры, поэтому контуры остаются чёткими. По умолчанию режим выключен.
  Если лимит кадров выше частоты игровых тиков, между ними видны промежуточные положения
  движущихся объектов. Скорость игры сохраняется.
- Максимально близкий к оригиналу рендер по реверсу оригинального алгоритма отрисовки
  (reference-кокпит HUD, поколоночный CLUT-шейдинг, масштабирование спрайтов, фоны-панорамы)
- Оригинальная физика игрока (ZT-инерция, целочисленный MD-путь движения, нокбэк/стан, стойки)
- Все 10 типов врагов с побайтно выверенным ИИ: боевые циклы, телеграфы атак, анимация ходьбы
  по пройденному пути, последовательности смерти, стелс/тьма, пак-алерты — без искусственных
  i-frames, модель урона как в ROM
- Боссы и полный флоу завершения эпизодов (брифинги, MISSION CODE, перенос снаряжения,
  после победы — возврат на заставку)
- Всё оружие и предметы: конус-автонаведение, дистанционные кривые урона, карусель-инвентарь
  на 5 слотов, расход пассивок, жилет, лут с трупов
- Лестницы, лифты, двери, разрушаемые и секретные стены, взрывы и цепные детонации
- Фоновый снайпер на крышах (здание на панораме, рикошеты, убийство ракетой-трассером)
- «Небесные стены»: окна станции и парапеты крыши глотают выстрелы, лазерный прицел
  смотрит сквозь них
- Выбор бойца (перки, карточки DECEASED), boot-интро (SEGA / Accolade / Technopop / титул),
  заставки, пауза-карта (TAB)
- Звук через эмулятор чипа **YM2612 / YM3438**: музыка GEMS (FM/PSG/DAC), PCM-озвучка,
  событийные SFX
- В лаунчере до нажатия **Play** можно настроить звук, музыку, громкость, озвучку и режим
  YM2612. Игра сохраняет их при выходе отдельно для каждого билда. Закрытие лаунчера отменяет правки.
- В **Options** стрелки ↑/↓ выбирают строку, ←/→ меняют значение, Enter подтверждает выбор.
  Tab и Shift+Tab листают страницы. Мышью можно нажимать на стрелки, +/− и шкалу под значением.
- **Options → Audio** по умолчанию использует **Original YM2612**. Для Rev A эмулятор Z80
  исполняет GEMS из загруженного ROM. Для других драйверов остаётся одночиповый плеер порта.
  **Dual YM2612** использует секвенсор порта, до 12 FM-голосов и два DAC. Каждый активный DAC
  занимает один FM-голос. В Sound Test (F2) Enter запускает трек или эффект, D меняет режим,
  Backspace останавливает звук. Смена режима начинает FM-трек заново и сбрасывает эффекты.
  Озвучку можно включить или выключить. Аудиодвижок отсчитывает интервалы между словами по данным ROM независимо от частоты симуляции и кадров.
- Сейвы (6 слотов + quick), переназначаемое управление (4 пресета), консоль в стиле GZDoom
- Управление мышью с настраиваемой чувствительностью и механизм плавного поворота камеры
  (интерполяция кадров при частоте симуляции по умолчанию 12 Гц)
- Возможность сделать инвентарь безграничным (по умолчанию — оригинальная карусель на 5 слотов)
- Лаунчер выбора ROM (нативный на macOS, SDL-фолбэк везде; Win32/GTK best-effort)
- **Zero Tolerance Underground** — проходится от начала до конца

## Что не сделано
- Система паролей (ROM-совместимые кодирование/декодирование и экран ввода есть, но остаются
  открытые вопросы)
- Полностью целочисленный (fixed-point) рендер-путь (математика пока float, сверена с MAME
  в пределах 0.1%)
- Местами ещё встречаются расхождения с оригиналом — поведение продолжает сверяться
  с дизассемблированием и MAME, найденное исправляется
- Мелкая полировка: краевые случаи синего фона лифта, точная рампа фонаря, мелкие расхождения HUD

## Планируется
- Полная поддержка **Beyond Zero Tolerance** (июньский и июльский прототипы);
  доведение **Zero Tolerance Underground**
- Режим «что, если бы игра вышла на Sega CD / 32X» — чисто визуальный what-if на более мощном железе;
  геймплей и механики — как в оригинале, без изменений.

## Требования
- Компилятор C++17 и **CMake ≥ 3.16**
- **SDL2**:
  - macOS: `brew install sdl2`
  - Linux (Debian/Ubuntu): `sudo apt install libsdl2-dev`
  - Windows: vcpkg (`vcpkg install sdl2`) или MSYS2 (`pacman -S mingw-w64-x86_64-SDL2`)
- Ядро чипа **Nuked-OPN2** — **в репозиторий не входит**. Скачай `ym3438.c` и `ym3438.h` с
  <https://github.com/nukeykt/Nuked-OPN2> в [`src/opn2/`](src/opn2/) (см. заметку там).
- **Свой ROM.** В репозитории его **нет** — файл предоставляешь сам. Никаких игровых данных в
  репозитории нет.

## Сборка
> Тест виртуального геймпада прошёл на macOS (Apple Silicon и Intel через Rosetta)
> и Linux (Ubuntu 24.04, SDL-лаунчер). Сборку Windows x64 проверили кросс-компиляцией в MinGW.

1. **Установи SDL2** — `brew install sdl2` (Linux/Windows — см. [Требования](#требования)).
2. **Добавь ядро чипа Nuked-OPN2** (LGPL-2.1, в репозиторий *не* входит): скачай `ym3438.c` и `ym3438.h`
   с <https://github.com/nukeykt/Nuked-OPN2> в [`src/opn2/`](src/opn2/).
3. **Конфигурация и сборка:**
   ```bash
   cmake -B build
   cmake --build build --parallel
   ```
   На macOS можно вместо этого просто запустить `./build.sh` — он делает оба шага.

Проект собирается из **нескольких единиц трансляции** (`src/`, `src/rom/`, `src/render/`), а не одним
unity-файлом, — поэтому инкрементальная пересборка быстрая, а `--parallel` ускоряет чистую сборку.
Исходники подхватываются через `CONFIGURE_DEPENDS`, так что добавление/удаление `.cpp` подхватится при
следующей сборке без ручного перезапуска `cmake`.

Готовый бинарник — `build/ztpp` (см. [Запуск](#запуск) ниже).
На Windows укажи тулчейн, напр. `cmake -B build -DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake`.

### Docker (опционально)
`Dockerfile` собирает воспроизводимо (Linux-контейнер, сам качает Nuked-OPN2):
```bash
docker build -t ztpp .
docker run --rm -v "$PWD/roms:/roms" -v "$PWD/out:/out" ztpp "/roms/your.gen" --dump /out/frame.ppm
```
(Интерактивное окно требует проброса X11/Wayland под конкретную ОС; безоконный `--dump` работает сразу.)

## Запуск
```bash
./build/ztpp "путь/к/Zero Tolerance (ROM).gen"
```
Безоконный рендер одного кадра: `./build/ztpp <rom> --dump out.ppm`.
Управление и встроенная консоль — в [`CONSOLE.md`](CONSOLE.md).

## Лицензия
- Код порта: **LGPL-2.1** — © **Willy Wodka**.
- [superzazu/z80](src/z80/README.md) © Nicolas Allemand, [MIT](src/z80/LICENSE).
- `src/opn2/ym3438.*` (Nuked-OPN2): **LGPL-2.1**, качается отдельно, © Alexey Khokholov.
- *Zero Tolerance* и все её данные/ассеты © правообладателям и **не** входят в этот репозиторий.

## Связанные репозитории
- **ztextractor** — инструмент инспекции/извлечения данных из ROM: <https://github.com/wowwillywodka/ztextractor>

## Благодарности
- **Smoke** — редактор **BZTEdit**; иконки клеток карты в порте взяты из него.
- **alex-west** — **zmap-tools** (формат уровней ZMAP и банки текстур ZT).
- **Firewing** и **Lurler** — **ZTEdit** / его модифицированная версия (формат ZMAP).
- **Dr MeFiSto** (<https://github.com/lab313ru>) — плагин для Ghidra под реверс игр Mega Drive.
- **realmonster** — инструменты GEMS (<https://github.com/realmonster/GEMS>); понимание звука GEMS в порте сделано на их основе.
- **ValleyBell** — GEMSPlay (формат банка PCM-сэмплов GEMS).
- **Nuked-OPN2** от **nukeykt** — эмулятор YM2612 / YM3438 для воспроизведения звука.
- **Claude (Anthropic)** — реверс-инжиниринг, анализ и бо́льшая часть реализации.
