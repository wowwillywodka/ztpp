# Fullscreen Customizable

Press **F6** in gameplay to select Customizable and pause on a live preview. Press
**F6** again to play, or **Esc** to go to Video. **F11** toggles the desktop
fullscreen window independently. Classic and RealGecko retain their own rendering.

| Control | Action |
|---|---|
| Tab / Shift+Tab | Next / previous section |
| Up / Down | Select a row |
| Left / Right | Adjust the selected value or change section in the first row |
| Shift + Left / Right | Adjust by ten steps |
| Enter | Change the value or activate an action |
| Reset Page | Restore this section of the current profile |
| Save Settings | Save to the current game's profile |

The editor also accepts mouse and gamepad input. The same view settings
apply on every floor, including after console jumps. Older profiles use
their shared settings. Separate atmosphere slots are ignored.

### HUD

The five inventory slots are centred below the weapon. **Map position** places
the mini-map in any of the four corners, initially top left. **Map size** adjusts the
mini-map from 50% to 200% in 5% steps. The game limits its size on small
viewports to keep the crosshair visible. **Map transparency** runs from 0% (opaque) to 100% (hidden) in 5% steps. Messages move around the map.
Both RealGecko and Customizable use these map settings. F6 selects Customizable,
so reselect RealGecko in Video to use that view. **HUD size** scales the panel
independently in Customizable. The full map on Tab is unchanged.

### Camera, Geometry and Environment

The camera, map scale, wall inset and door openings affect rendering only.
Extreme changes can expose seams or make the apparent passage wider or narrower
than the collision boundary. Use the default geometry for accurate movement.
Environment offers the background gradient, flashlight and fire lighting.
Room lighting follows the floor. Night vision retains its own palette.
The 32X and RealGecko modes are visual approximations.

### Original Smooth

In **Shading (4/6)** choose **Original Smooth**. New profiles start here.
Existing profiles keep their mode. Walls and sprites use separate light tables
from the running game. Hazy floors use their own tables. Bright floors stay
bright.

- **Smoothness** widens transitions around the game's distance thresholds.
  At 0% the original steps and pixel pattern return. At 100% the transitions meet.
- **Light range** moves the transitions. 100% uses the game's distances.
- **ROM dither** restores the alternating wall colours. At full smoothness
  and 0% dither, each texel uses the mean of its two ROM shades.

Older profiles using CLUT, Gouraud, Half or Material shading open in Original
Smooth. The other shading modes keep their existing IDs.

### Presets

**F6 → Presets → Load default preset** restores the built-in Customizable view
used by new profiles. It sets both map axes to 0.8, uses the Extended gradient,
Original flashlight and Original Smooth shading, and places the mini-map at
120% in the upper left. All eight user slots stay intact.

Choose a slot with Left or Right and select **Create
preset**. The eight slots belong to the current game profile. A preset stores
all Customizable settings, including the position, size and transparency of
the mini-map. Select **Load preset** to apply a saved view. Confirm an overwrite
or deletion by activating the same action again. Moving to another row cancels it.

The files are `view_presets/preset1.ini` through `preset8.ini` under the game
profile directory. You can copy them or open them with `--view-profile`.
External texture files are referenced by path.

## Importing Space Lab settings

From the ZTPP source directory, convert a Space Lab v1 file and load it once.

```sh
python3 -B tools/import_space_lab.py /path/to/preset.json /path/to/preset.ini
./build/ztpp "/path/to/game.gen" --view-profile /path/to/preset.ini
```

This imports the view settings into the game's custom profile. Omit
`--view-profile` on later launches to keep edits. Use `--game-view customizable`
to select the view without importing a file. The converter imports the shared settings, including
fog and surfaces. These advanced parameters
remain available through imported profiles. Camera location, doors, actors and the lab comparison window are
outside the profile. Texture numbers use the active game's ROM. Optional external
images require Pillow during conversion and are exported as 128×128 PPM files,
one per plane. Keep these files at their exported paths.

## Редактор вида

В игре нажмите **F6**. Игра встанет на паузу, а изменения сразу отобразятся
на текущем этаже. Ещё раз нажмите **F6** для продолжения или **Esc** для
перехода в меню «Видео». **F11** отдельно переключает полноэкранное окно.

| Управление | Действие |
|---|---|
| Tab / Shift+Tab | Следующий или предыдущий раздел |
| Вверх / вниз | Выбрать строку |
| Влево / вправо | Изменить значение, в заголовке сменить раздел |
| Shift + влево / вправо | Изменить значение на десять шагов |
| Enter | Изменить значение или выполнить команду |
| Сбросить раздел | Вернуть значения раздела по умолчанию |
| Сохранить настройки | Записать настройки в профиль игры |

Настройки вида действуют на всех этажах и сохраняются при переходах через
консоль. Из старых профилей загружаются общие настройки. Отдельные настройки
для разных атмосфер игнорируются.

### Интерфейс

Пять слотов инвентаря расположены по центру под оружием. Пункт **Положение
карты** позволяет выбрать любой угол экрана. По умолчанию мини-карта слева
сверху. **Размер карты** регулируется от 50% до 200% с шагом 5%.
На небольших экранах игра ограничивает размер карты, чтобы она не перекрывала
прицел. **Прозрачность** меняется с шагом 5%. При 0% карта непрозрачна,
при 100% скрыта. Сообщения смещаются, чтобы не закрывать карту.

Положение, размер и прозрачность общие для RealGecko и Customizable. Клавиша F6
переключает вид на Customizable. Чтобы вернуться в RealGecko, выберите его
в меню «Видео». **Размер панели** меняет масштаб нижней панели
в Customizable. Полная карта по Tab остаётся прежней.

**Камера и геометрия.** Начните с автоматической ширины и высоты. Проекция X
меняет угол обзора, проекция Y задаёт вертикальный масштаб. Для более высоких
коридоров увеличьте высоту стен. Повтор текстуры сохраняет её пропорции.
Масштаб карты, отступ стен и ширина дверей меняют только изображение.
При крайних значениях возможны швы и расхождения с границами столкновений.

**Окружение.** Здесь настраиваются градиент, фонарик и свет огня.
Освещение берётся с текущего этажа.

**Шейдинг → Ориг. плавный** (4/6) включён для новых профилей. Стены
и спрайты используют разные таблицы освещения из запущенной игры.
У этажей с дымкой есть свой набор. На светлых этажах затемнения нет.

- **Плавность** расширяет переходы вокруг исходных порогов освещения.
  При 0% видны исходные ступени и узор. При 100% переходы смыкаются.
- **Дальность света** сдвигает пороги. 100% соответствует исходным расстояниям.
- **Дизеринг ROM** возвращает чередование оттенков на стенах. При плавности
  100% и дизеринге 0% каждый пиксель получает среднее двух своих оттенков.

Старые профили с режимами CLUT, Gouraud, Half и Material открываются
с шейдингом «Ориг. плавный». Номера остальных режимов сохранены.

### Пресеты

**F6 → Пресеты → Загрузить стандартный пресет** возвращает вид Customizable
для новых профилей. Масштаб мира по обеим осям равен 0,8. Градиент растянут,
фонарик работает в режиме «Оригинал», шейдинг — «Ориг. плавный».
Мини-карта расположена слева сверху, её размер равен 120%.
Все восемь пользовательских слотов сохраняются.

Выберите свободный слот стрелками влево и вправо
и нажмите **Создать пресет**. В каждом игровом профиле восемь слотов.
Пресет сохраняет все параметры настраиваемого вида, включая угол, размер
и прозрачность мини-карты. Для загрузки выберите **Применить пресет**.
Чтобы подтвердить перезапись или удаление, нажмите на тот же пункт ещё раз.
Переход на другую строку отменяет подтверждение.

В папке игрового профиля файлы лежат в `view_presets` под именами
`preset1.ini`–`preset8.ini`. Их можно копировать и открывать с помощью
`--view-profile`. Для внешних текстур сохраняются пути к файлам.

**Импорт Space Lab.** Конвертер использует общие настройки, включая дымку,
параметры поверхностей. Эти дополнительные параметры
доступны через файлы профилей.

Для импорта сохранённых настроек Space Lab используйте команды выше.
При следующих запусках уберите `--view-profile`, чтобы сохранить свои правки.
Номера текстур относятся к запущенной игре, поэтому рисунок может отличаться
от BZT. Для внешних изображений конвертеру нужен Pillow. Он сохраняет по
одному файлу PPM на плоскость. Позиция камеры и состояние дверей из лаборатории
в игру не переносятся.
