# ZTPP changelog / История изменений

[English](#english) · [Русский](#русский)

## English

### 0.8.1

Changes since [demo 0.8](https://github.com/wowwillywodka/ztpp/releases/tag/demo-v0.8).

#### Games and translations

- Added the German edition of Zero Tolerance. Both known ROM revisions share a profile. Sentries replace live soldiers, while fallen squad members retain their human sprites. Sentries can throw and drop grenades only in the second episode.
- Added support for the Pirate, SergeyK (NewGame), SergeyK & Pirate and SeregaZ translations of ZT, including the Russian voice recordings in SeregaZ. Fixed garbled HUD warnings in translated games.
- Added **Level Hack** for compatible ZT Rev A maps and hacks based on supported translations. Confirm the warning once per ROM. Each distinct ROM gets its own saves and settings under `profiles/hacks/<SHA-256>/`.
- The launcher no longer offers the experimental Beyond Zero Tolerance June prototype. ZTU level hacks remain unsupported.

#### Controls and display

- Added English and Russian menus to the launcher and game. The interface language is independent of the ROM.
- Added SDL2 gamepad support with four editable presets, Modern and Classic controls, adjustable dead zones, vibration and a test screen. Modern movement carries speed into a strafe, reaches full speed in two ticks and stops when you release the stick.
- Added **Mega Scaling** for smooth, sharp movement and resizing of enemies, scenery and pickups. Enable it in **Options → Video** and set the frame limit above the gameplay rate.
- Added **RealGecko** and **Customizable** views with a compact HUD, extended panoramas and adjustable mini-map placement, size and transparency. Press **F6** to edit the camera, lighting and HUD and save up to eight presets.
- Added **Options → Load Game** on the title screen for all five save slots and the quicksave.
- Added 16:10 and 16:9 display support and removed the render scale control that could push the window off screen. New profiles default to 12 Hz gameplay.
- Added **Enemy Count → Current Floor** to include dormant enemies on the floor you are visiting. **Original** remains the default and follows the first unsecured floor.

#### Sound

- Added audio settings to the launcher. **Original YM2612** is the default and runs the GEMS driver from compatible Rev A ROMs. **Dual YM2612** provides up to 12 FM voices across two chips.
- Added optional **PCM MUSIC** for MP3, WAV and Ogg Vorbis tracks in `zt/` and `ztu/`. Each missing or unplayable track falls back to ROM music. Custom music has a separate volume control, initially 33%.
- Corrected laser and burst-fire sounds. Speech now follows the audio clock, keeping announcements such as “ENTERING” independent of the gameplay and frame rates.

#### Gameplay and rendering fixes

- Corrected enemy activation, movement through doors, attacks and boss projectiles. Dormant enemies survive when all actor slots are in use.
- Reworked grenade throws and bounces, rockets, explosions, flamethrower particles, pistol recoil and melee attacks. Fixed rapid weapon cycling with the mouse wheel.
- Corrected fighter abilities, health and armour, inventory recovery after death and the last squad member's defeat. Fixed fighter availability and briefing selection when starting from a password.
- Updated the pause map, radar, HUD, night vision, weapon sway and walking camera. Corrected diagonal walls, opening doors, stairs, elevators, panoramas and sprite animation.
- Corrected Underground's movement speeds, subway briefing, train arrivals and departures, and floor clearance checks.

See the [setup guide](README.md) for ROM locations, gamepad bindings and music filenames.

## Русский

### 0.8.1

Изменения с [демоверсии 0.8](https://github.com/wowwillywodka/ztpp/releases/tag/demo-v0.8).

#### Игры и переводы

- Добавлена немецкая Zero Tolerance. Обе известные ревизии используют общий профиль. Живых солдат заменяют инопланетяне Sentry, а погибшие бойцы отряда сохраняют человеческий облик. Sentry бросают гранаты и оставляют их после гибели только во втором эпизоде.
- Поддерживаются переводы ZT от Pirate, SergeyK (NewGame), SergeyK & Pirate и SeregaZ, включая русскую озвучку SeregaZ. Исправлены нечитаемые предупреждения на HUD в русификациях.
- Режим **Level Hack** позволяет запускать совместимые модификации уровней ZT Rev A и поддерживаемых переводов. Предупреждение нужно подтвердить один раз для каждого ROM. Настройки и сохранения каждой модификации хранятся отдельно в `profiles/hacks/<SHA-256>/`.
- Из лаунчера временно убран экспериментальный июньский прототип Beyond Zero Tolerance. Модификации уровней ZTU пока не поддерживаются.

#### Управление и изображение

- В лаунчере и игре можно выбрать русский или английский язык меню независимо от языка ROM.
- Добавлена поддержка геймпадов через SDL2. Доступны четыре настраиваемых профиля, режимы Modern и Classic, настройка стиков, вибрация и экран проверки. В Modern персонаж сохраняет скорость при переходе в стрейф, разгоняется за два тика и останавливается при отпускании стика.
- **Mega Scaling** делает движение и масштабирование врагов, декораций и предметов плавными, сохраняя чёткие пиксели. Включите режим в **Настройки → Видео** и выставьте лимит кадров выше частоты игровой логики.
- Добавлены виды **RealGecko** и **Настраиваемый** с компактной панелью и расширенными панорамами. У мини-карты можно менять положение, размер и прозрачность. В редакторе **F6** доступны настройки камеры, освещения и интерфейса, а также восемь слотов для пресетов.
- В опциях на титульном экране появился пункт **Загрузить** с доступом к пяти обычным сохранениям и одному быстрому.
- Добавлены форматы экрана 16:10 и 16:9. Убрана настройка масштаба рендеринга, из-за которой окно могло выйти за границы экрана. В новых профилях частота игровой логики по умолчанию составляет 12 Гц.
- Счётчик врагов можно переключить на текущий этаж с учётом ещё не активированных противников. По умолчанию он показывает первый незачищенный этаж, как в оригинале.

#### Звук

- Звук можно настроить в лаунчере. По умолчанию выбран **Original YM2612**. На совместимых ROM Rev A он запускает драйвер GEMS из самой игры. В **Dual YM2612** доступны до 12 FM-каналов на двух чипах.
- Режим **PCM MUSIC** воспроизводит MP3, WAV и Ogg Vorbis из папок `zt/` и `ztu/`. Если отдельный трек отсутствует или не читается, для этого фрагмента звучит музыка из ROM. У пользовательской музыки есть отдельный регулятор громкости с начальным значением 33%.
- Исправлены звуки лазера и стрельбы очередями. Темп речи, включая объявление «ENTERING», теперь задаётся аудиосистемой и не зависит от частоты игровой логики и отрисовки.

#### Исправления игрового процесса и графики

- Исправлены активация врагов, проход через двери, атаки и снаряды боссов. Если все слоты объектов заняты, ещё не активированные враги остаются на карте.
- Доработаны броски и отскоки гранат, ракеты, взрывы, частицы огнемёта, отдача пистолета и рукопашные удары. Исправлена слишком быстрая смена оружия колёсиком мыши.
- Исправлены особенности бойцов, расчёт здоровья и брони, передача инвентаря после гибели и завершение игры при потере последнего бойца. При старте по паролю учитываются погибшие бойцы и положенный брифинг.
- Обновлены карта на паузе, радар, HUD, ночное видение и покачивание камеры и оружия при ходьбе. Исправлена отрисовка диагональных стен, открывающихся дверей, лестниц, лифтов, панорам и анимаций спрайтов.
- В Underground исправлены скорости движения, брифинг метро, прибытие и отправление поезда, а также проверка зачистки этажей.

В [руководстве](README.md#руководство) указаны папки для ROM, раскладки геймпада и имена музыкальных файлов.
