cmake_minimum_required(VERSION 3.16)

# Set the deployment target before project() checks the compilers. A universal
# build shares the Apple Silicon baseline. Respect explicit local overrides.
if(CMAKE_HOST_APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET AND NOT DEFINED ENV{MACOSX_DEPLOYMENT_TARGET})
  set(ztpp_arch "${CMAKE_OSX_ARCHITECTURES}")
  if(NOT ztpp_arch)
    execute_process(COMMAND uname -m OUTPUT_VARIABLE ztpp_arch OUTPUT_STRIP_TRAILING_WHITESPACE)
  endif()
  if(ztpp_arch STREQUAL "x86_64")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Minimum macOS version" FORCE)
  else()
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version" FORCE)
  endif()
endif()

# ⭐ВЕРСИЯ ПРОЕКТА — источник истины (транслируется в код дефайном ZTPP_VERSION; см. src/version.hpp)
project(ztpp VERSION 0.8.1 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 99)
set(CMAKE_OBJCXX_STANDARD 17)
set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(ZTPP_NO_SDL "Собрать без SDL (только режим --dump)" OFF)
option(BUILD_TESTING "Build regression tests" OFF)
if(BUILD_TESTING)
  enable_testing()
  add_executable(stair_camera_test tests/stair_camera.cpp src/raycaster.cpp
                 src/render/transit_view.cpp src/rom/level.cpp src/rom/rom.cpp)
  target_include_directories(stair_camera_test PRIVATE src src/render src/rom)
  add_test(NAME stair_camera COMMAND stair_camera_test)
  find_file(ZTPP_TEST_ROM "Zero Tolerance (USA, Europe) (Rev A).gen"
            PATHS "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/.." NO_DEFAULT_PATH)
  find_file(ZTPP_TEST_ZTU_ROM NAMES ZEROTOL_1_5.bin ztu.bin
            PATHS "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/.." "${CMAKE_SOURCE_DIR}/../zt_disasm/ztu/build" NO_DEFAULT_PATH)
  if(ZTPP_TEST_ROM)
    add_test(NAME stair_landing_faces COMMAND stair_camera_test "${ZTPP_TEST_ROM}")
    add_executable(world_render_test tests/world_render.cpp src/render/game_view.cpp src/render/sniper_overlay.cpp src/raycaster.cpp src/zt_random.cpp
                   src/render/transit_view.cpp src/render/effect_sprite.cpp src/render/smooth_sprite.cpp src/render/shading.cpp src/render/custom_view.cpp src/render/custom_scene.cpp
                   src/rom/background.cpp src/rom/enemy_sprites.cpp src/rom/gamedata.cpp
                   src/rom/level.cpp src/rom/rom.cpp)
    target_include_directories(world_render_test PRIVATE src src/render src/rom)
    add_test(NAME world_render COMMAND world_render_test "${ZTPP_TEST_ROM}")
  endif()
endif()

# ── Multi-TU: исходники собираются из нескольких единиц трансляции ──────────────
# Раньше проект был unity-build (один main.cpp инклудил все .hpp). Теперь определения
# живут в .cpp (заголовки — только объявления), что даёт РАЗДЕЛЬНУЮ компиляцию и быструю
# инкрементальную пересборку. Слои: src/rom (ROM→ассеты декодер, переносим в новый движок),
# src/render (рендер/рантайм ztpp), src/ (приложение/точка входа).
file(GLOB_RECURSE ZTPP_CXX_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/*.cpp)
# Платформенные нативные лаунчеры (.cpp) добавляются УСЛОВНО ниже (Win32/GTK) — исключаем из
# общего glob, иначе Windows/GTK-код собирался бы на всех ОС. (macOS-лаунчер — .mm, в glob не попадает.)
list(REMOVE_ITEM ZTPP_CXX_SOURCES
  ${CMAKE_SOURCE_DIR}/src/render/pcm_music.cpp
  ${CMAKE_SOURCE_DIR}/src/launcher_win.cpp
  ${CMAKE_SOURCE_DIR}/src/launcher_gtk.cpp)

# Nuked-OPN2 (Yamaha YM2612/YM3438) — vendored C-эмулятор чипа (LGPL 2.1).
add_executable(ztpp ${ZTPP_CXX_SOURCES} src/opn2/ym3438.c src/z80/z80.c)

# Заголовки модулей резолвятся плоско: `#include "gfx.hpp"` находит src/rom/gfx.hpp и т.д.
# (физический каталог задаёт границу модуля; общий include-путь избавляет от правки всех #include).
target_include_directories(ztpp PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/rom
  ${CMAKE_SOURCE_DIR}/src/render)

# Версия из project(VERSION …) → код (src/version.hpp: ztppVersion())
target_compile_definitions(ztpp PRIVATE ZTPP_VERSION="${PROJECT_VERSION}")

if(ZTPP_NO_SDL)
  target_compile_definitions(ztpp PRIVATE ZTPP_NO_SDL)
else()
  if(APPLE)
    enable_language(OBJC OBJCXX)
  endif()
  # Homebrew's SDL2 compatibility layer can load SDL3 built for a newer OS.
  # Build native SDL2 with the same SDK and target as the game for distribution.
  option(ZTPP_BUNDLED_SDL2 "Build static SDL2 for portable macOS binaries" ${APPLE})
  if(APPLE AND ZTPP_BUNDLED_SDL2)
    if(CMAKE_VERSION VERSION_LESS 3.24)
      message(FATAL_ERROR "Building SDL2 on macOS requires CMake 3.24+ (or use -DZTPP_BUNDLED_SDL2=OFF with system SDL2)")
    endif()
    include(FetchContent)
    FetchContent_Declare(SDL2
      URL https://www.libsdl.org/release/SDL2-2.32.10.tar.gz
      DOWNLOAD_EXTRACT_TIMESTAMP FALSE
      URL_HASH SHA256=5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(SDL2)
    set(ZTPP_SDL_TARGET SDL2::SDL2-static)
  else()
    # SDL2 ставится через Homebrew: `brew install sdl2`.
    # Предпочитаем pkg-config: даёт dylib с абсолютным install-name (find_package на macOS
    # цепляет SDL2.framework через @rpath без RPATH -> ошибка загрузки в рантайме).
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
      pkg_check_modules(SDL2 QUIET IMPORTED_TARGET sdl2)
    endif()
    if(TARGET PkgConfig::SDL2)
      set(ZTPP_SDL_TARGET PkgConfig::SDL2)
    else()
      find_package(SDL2 REQUIRED)
      set(ZTPP_SDL_TARGET SDL2::SDL2)
      # rpath для Homebrew SDL2 на macOS (framework-линковка); на Linux/Windows не нужно
      if(APPLE)
        set_target_properties(ztpp PROPERTIES BUILD_RPATH "/opt/homebrew/lib;/usr/local/lib")
      endif()
    endif()
  endif()
  # Share the decoder implementation across the port and audio tests.
  add_library(pcm_music STATIC src/render/pcm_music.cpp)
  target_include_directories(pcm_music PRIVATE src src/rom)
  target_link_libraries(pcm_music PUBLIC ${ZTPP_SDL_TARGET})
  if(WIN32 AND TARGET SDL2::SDL2main)
    target_link_libraries(ztpp PRIVATE SDL2::SDL2main)
  endif()
  target_link_libraries(ztpp PRIVATE pcm_music)
  if(BUILD_TESTING)
    add_executable(gamepad_test tests/gamepad.cpp src/gamepad.cpp src/input.cpp
                   src/gamepad_menu.cpp src/menu_font.cpp src/language.cpp)
    target_include_directories(gamepad_test PRIVATE src src/render src/rom)
    target_link_libraries(gamepad_test PRIVATE ${ZTPP_SDL_TARGET})
    if(MSVC)
      target_compile_options(gamepad_test PRIVATE /utf-8)
    endif()
    add_test(NAME gamepad COMMAND gamepad_test)
    set_tests_properties(gamepad PROPERTIES TIMEOUT 20)
  endif()
endif()

# ── Нативный лаунчер выбора ROM на macOS (Cocoa) ───────────────────────────────
# Как в eduke32 (startup-window per-platform): на macOS используем реальные виджеты ОС
# (NSWindow/NSTableView/NSOpenPanel) вместо самодельного SDL-фреймбуфера. launcher::run()
# в launcher.hpp сам выбирает runNative() (этот .mm) на APPLE или runSdl() на прочих ОС.
if(APPLE AND NOT ZTPP_NO_SDL)
  target_sources(ztpp PRIVATE ${CMAKE_SOURCE_DIR}/src/launcher_osx.mm)
  set_source_files_properties(${CMAKE_SOURCE_DIR}/src/launcher_osx.mm PROPERTIES
    COMPILE_FLAGS "-fobjc-arc")
  target_link_libraries(ztpp PRIVATE "-framework Cocoa")
endif()

# Windows: нативный Win32-диалог (launcher_win.cpp, по образцу eduke32 startwin.game.c)
# + иконка exe (ztpp.rc → ztpp.ico из логотипа).
if(WIN32 AND NOT ZTPP_NO_SDL)
  enable_language(RC)
  target_sources(ztpp PRIVATE ${CMAKE_SOURCE_DIR}/src/launcher_win.cpp ${CMAKE_SOURCE_DIR}/ztpp.rc)
  target_link_libraries(ztpp PRIVATE comctl32 comdlg32 shell32)
endif()

# Linux: нативный GTK3-лаунчер (launcher_gtk.cpp, по образцу eduke32 startgtk.game.c) — ОПЦИОНАЛЬНО.
# Если gtk+-3.0 не найден, Linux остаётся на SDL-фолбэке. ⚠ best-effort, НЕ проверен сборкой.
if(UNIX AND NOT APPLE AND NOT ZTPP_NO_SDL)
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(GTK3 QUIET IMPORTED_TARGET gtk+-3.0)
  endif()
  if(TARGET PkgConfig::GTK3)
    target_sources(ztpp PRIVATE ${CMAKE_SOURCE_DIR}/src/launcher_gtk.cpp)
    target_link_libraries(ztpp PRIVATE PkgConfig::GTK3)
    target_compile_definitions(ztpp PRIVATE ZTPP_GTK_LAUNCHER)  # диспетчер run() выберет runNative
    message(STATUS "ztpp: native GTK3 launcher enabled")
  else()
    message(STATUS "ztpp: gtk+-3.0 not found — Linux launcher uses SDL fallback")
  endif()
endif()

if(MSVC)
  target_compile_options(ztpp PRIVATE /utf-8)
endif()

if(BUILD_TESTING AND ZTPP_TEST_ROM AND NOT ZTPP_NO_SDL)
  add_executable(audio_test tests/audio.cpp src/soundtest.cpp src/rom/rom.cpp
                 src/render/sound.cpp src/render/gems_original.cpp
                 src/opn2/ym3438.c src/z80/z80.c)
  add_executable(elevator_test tests/elevator.cpp src/raycaster.cpp src/render/transit_view.cpp
                 src/rom/level.cpp src/rom/rom.cpp src/render/sound.cpp src/render/gems_original.cpp
                 src/opn2/ym3438.c src/z80/z80.c)
  target_include_directories(elevator_test PRIVATE src src/render src/rom)
  target_include_directories(audio_test PRIVATE src src/render src/rom)
  target_link_libraries(audio_test PRIVATE pcm_music)
  target_link_libraries(elevator_test PRIVATE pcm_music)
  add_test(NAME audio COMMAND audio_test "${ZTPP_TEST_ROM}")
  add_test(NAME elevator COMMAND elevator_test "${ZTPP_TEST_ROM}")
  set_tests_properties(audio elevator PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy" TIMEOUT 60)
endif()

if(BUILD_TESTING AND (ZTPP_TEST_ROM OR ZTPP_TEST_ZTU_ROM) AND NOT ZTPP_NO_SDL)
  add_library(weapon_test_support STATIC src/profile.cpp src/rom/rom_identity.cpp src/menu_font.cpp src/language.cpp src/weapons.cpp src/actors.cpp src/zt_random.cpp
              src/raycaster.cpp src/render/transit_view.cpp src/render/effect_sprite.cpp src/render/smooth_sprite.cpp src/render/shading.cpp src/render/custom_view.cpp src/render/custom_scene.cpp
              src/rom/gamedata.cpp src/rom/background.cpp src/rom/enemy_sprites.cpp
              src/rom/level.cpp src/rom/rom.cpp src/render/sound.cpp src/render/gems_original.cpp
              src/opn2/ym3438.c src/z80/z80.c)
  target_include_directories(weapon_test_support PUBLIC src src/render src/rom)
  target_link_libraries(weapon_test_support PUBLIC pcm_music)
  find_file(ZTPP_TEST_GERMAN_ROM NAMES ZEROTOL.BIN "Zero Tolerance (German).BIN" "ZERO TOLERANCE (W).bin"
            PATHS "${CMAKE_SOURCE_DIR}/build" "${CMAKE_SOURCE_DIR}/.." NO_DEFAULT_PATH)
  if(ZTPP_TEST_ROM AND ZTPP_TEST_GERMAN_ROM)
    add_executable(german_test tests/german.cpp src/launcher_data.cpp src/audio_settings.cpp)
    target_link_libraries(german_test PRIVATE weapon_test_support)
    add_test(NAME german COMMAND german_test "${ZTPP_TEST_ROM}" "${ZTPP_TEST_GERMAN_ROM}")
    set_tests_properties(german PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy" TIMEOUT 60)
  endif()
  set(ZTPP_TRANSLATION_DIR "${CMAKE_SOURCE_DIR}/../zt_rus_roms" CACHE PATH "Local ZT Russian translation fixtures")
  if(IS_DIRECTORY "${ZTPP_TRANSLATION_DIR}")
    add_executable(translations_test tests/translations.cpp src/translation.cpp src/launcher_data.cpp src/audio_settings.cpp)
    target_link_libraries(translations_test PRIVATE weapon_test_support)
    add_test(NAME translations COMMAND translations_test "${ZTPP_TRANSLATION_DIR}")
    set_tests_properties(translations PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy" TIMEOUT 60)
  endif()
  find_package(Python3 QUIET COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND AND ZTPP_TEST_ROM)
    add_executable(level_hack_test tests/level_hack.cpp src/launcher_data.cpp src/audio_settings.cpp)
    target_link_libraries(level_hack_test PRIVATE weapon_test_support)
    add_test(NAME level_hack COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tests/level_hack.py"
             $<TARGET_FILE:level_hack_test> $<TARGET_FILE:ztpp> "${ZTPP_TEST_ROM}" "${ZTPP_TEST_ZTU_ROM}")

    add_executable(pcm_music_test tests/pcm_music.cpp src/audio_settings.cpp
                   src/launcher_audio_sdl.cpp src/launcher_data.cpp src/ui.cpp src/custom_menu.cpp src/soundtest.cpp)
    target_link_libraries(pcm_music_test PRIVATE weapon_test_support)
    add_test(NAME pcm_music COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tests/pcm_music.py"
             $<TARGET_FILE:pcm_music_test> "${ZTPP_TEST_ROM}" "${ZTPP_TEST_ZTU_ROM}")
    set_tests_properties(pcm_music PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy" TIMEOUT 60)
  endif()
  if(ZTPP_TEST_ZTU_ROM)
    add_executable(ztu_campaign_test tests/ztu_campaign.cpp src/briefing.cpp src/select_screen.cpp)
    target_link_libraries(ztu_campaign_test PRIVATE weapon_test_support)
    add_test(NAME ztu_campaign COMMAND ztu_campaign_test "${ZTPP_TEST_ZTU_ROM}")
  endif()
  foreach(name pause_map menu_font menu_navigation voice_timing walking_view player_damage world_state hitscan melee_hud flame grenade enemy_doors enemy_parity enemy_sprites bosses inventory billboards objects_and_lighting)
    add_executable(${name}_test tests/${name}.cpp)
    target_link_libraries(${name}_test PRIVATE weapon_test_support)
    if(ZTPP_TEST_ROM)
      add_test(NAME ${name} COMMAND ${name}_test "${ZTPP_TEST_ROM}")
      set_tests_properties(${name} PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy" TIMEOUT 60)
    endif()
    if(ZTPP_TEST_ZTU_ROM)
      add_test(NAME ztu_${name} COMMAND ${name}_test "${ZTPP_TEST_ZTU_ROM}")
      set_tests_properties(ztu_${name} PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy" TIMEOUT 60)
    endif()
  endforeach()
  if(ZTPP_TEST_GERMAN_ROM)
    add_test(NAME german_objects_and_lighting COMMAND objects_and_lighting_test "${ZTPP_TEST_GERMAN_ROM}")
    set_tests_properties(german_objects_and_lighting PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy" TIMEOUT 60)
  endif()
  target_sources(pause_map_test PRIVATE src/mapview.cpp src/map_icons.cpp src/ui.cpp src/custom_menu.cpp src/audio_settings.cpp)
  target_sources(menu_navigation_test PRIVATE src/ui.cpp src/custom_menu.cpp src/audio_settings.cpp)
endif()
