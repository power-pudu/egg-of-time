cmake_minimum_required(VERSION 3.25)
project(EggOfTime C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

# 64-bit Android phones may use 16 KB memory pages: every library and program of the APK (SDL's too, so before
# SDL's own folder) is laid out for them. The game library the phone builds needs nothing: TinyCC lays it out on
# 64 KB pages, and runtime/elf_load.c maps it by the phone's own page size.
if(ANDROID AND ANDROID_ABI STREQUAL "arm64-v8a")
    add_link_options(LINKER:-z,max-page-size=16384)
endif()

# SDL3: an installed package (Windows SDK zip, Homebrew, distro), else built from the pinned source release
# (Ubuntu 24.04 and other distros without SDL3 packages; needs the X11/Wayland/ALSA/PulseAudio development
# packages for a usable window and sound).
if(NOT ANDROID)
    find_package(SDL3 CONFIG QUIET)
endif()
if(NOT SDL3_FOUND)
    message(STATUS "SDL3 not installed: building SDL 3.4.18 from source")
    include(FetchContent)
    if(ANDROID) # SDLActivity loads libSDL3.so before libmain.so
        set(SDL_SHARED ON CACHE BOOL "" FORCE)
        set(SDL_STATIC OFF CACHE BOOL "" FORCE)
    else()
        set(SDL_SHARED OFF CACHE BOOL "" FORCE)
        set(SDL_STATIC ON CACHE BOOL "" FORCE)
    endif()
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(SDL3
        URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.18/SDL3-3.4.18.tar.gz
        URL_HASH SHA256=9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3)
    FetchContent_MakeAvailable(SDL3)
endif()

# FFmpeg (libavformat, libavcodec, libavutil, libswscale, libswresample) plays the replacement cutscenes of movie
# mods (runtime/movie.c): Windows, a shared build's folder in CMAKE_PREFIX_PATH (its DLLs are copied next to the
# executable); macOS, Homebrew; Linux, the distro's development packages.
# EGG_MEDIA=OFF builds without them (runtime/media_stubs.c: no movie, music or sound mods).
option(EGG_MEDIA "Movie, music and sound mods (FFmpeg)" ON)
set(FFMPEG_LIBRARIES)
if(EGG_MEDIA AND ANDROID) # android/build_ffmpeg.sh's, a folder per ABI (build_apk.py packs the libraries)
    set(FFMPEG_ANDROID ${CMAKE_SOURCE_DIR}/build-android-ffmpeg/${ANDROID_ABI})
    if(NOT EXISTS ${FFMPEG_ANDROID}/lib/libavcodec.so)
        message(FATAL_ERROR "No FFmpeg for ${ANDROID_ABI}: run android/build_ffmpeg.sh, or set EGG_MEDIA=OFF")
    endif()
    set(FFMPEG_INCLUDE_DIR ${FFMPEG_ANDROID}/include)
    foreach(lib avformat avcodec avutil swscale swresample)
        list(APPEND FFMPEG_LIBRARIES ${FFMPEG_ANDROID}/lib/lib${lib}.so)
    endforeach()
elseif(EGG_MEDIA)
    find_path(FFMPEG_INCLUDE_DIR libavcodec/avcodec.h REQUIRED)
    foreach(lib avformat avcodec avutil swscale swresample)
        find_library(FFMPEG_${lib}_LIBRARY ${lib} REQUIRED)
        list(APPEND FFMPEG_LIBRARIES ${FFMPEG_${lib}_LIBRARY})
    endforeach()
endif()

# RetroAchievements (runtime/cheevos.c): rcheevos, built from its pinned source release, talks to the server through
# libcurl: Windows, curl's official mingw build in CMAKE_PREFIX_PATH (its DLL is copied next to the executable);
# macOS, the system's; Linux, the distro's development package; Android, none (the system's HttpURLConnection, through
# EggActivity.http).
# EGG_RETROACHIEVEMENTS=OFF builds without them (runtime/cheevos_stubs.c: logged out).
option(EGG_RETROACHIEVEMENTS "RetroAchievements (rcheevos, libcurl)" ON)
if(EGG_RETROACHIEVEMENTS)
if(NOT ANDROID)
    find_package(CURL REQUIRED)
endif()
include(FetchContent)
FetchContent_Declare(rcheevos
    URL https://github.com/RetroAchievements/rcheevos/archive/refs/tags/v12.5.0.tar.gz
    URL_HASH SHA256=e6df83de4e18f0a19206e711e1e589624dcfcf6bf529c14f6dd2bb2d1ced983f)
FetchContent_MakeAvailable(rcheevos)
file(GLOB RCHEEVOS_SOURCES ${rcheevos_SOURCE_DIR}/src/*.c ${rcheevos_SOURCE_DIR}/src/rapi/*.c
     ${rcheevos_SOURCE_DIR}/src/rcheevos/*.c ${rcheevos_SOURCE_DIR}/src/rhash/*.c)
list(FILTER RCHEEVOS_SOURCES EXCLUDE REGEX "/(rc_libretro|cdreader|hash_disc|hash_zip|hash_encrypted|aes)\.c$")
add_library(rcheevos STATIC ${RCHEEVOS_SOURCES})
target_include_directories(rcheevos PUBLIC ${rcheevos_SOURCE_DIR}/include)
# rc_client identifies the game by its hash; only cartridge hashes (the DS ROM's) are built.
target_compile_definitions(rcheevos PUBLIC RC_CLIENT_SUPPORTS_HASH RC_HASH_NO_DISC RC_HASH_NO_ZIP RC_HASH_NO_ENCRYPTED)
target_compile_options(rcheevos PRIVATE -w)
# rcheevos calls POSIX strdup and strncasecmp, which glibc hides under strict -std=c11: gnu11 for it.
set_target_properties(rcheevos PROPERTIES C_EXTENSIONS ON)
if(WIN32)
    # rc_client's clock, mingw's clock_gettime, is in winpthreads: linked in statically, so no DLL beside the executable.
    target_link_libraries(rcheevos PUBLIC -l:libwinpthread.a)
endif()
endif()

# RecompLauncher's achievements (third_party/rl_achievements, used by runtime/local_achievements.c): reports the
# game's achievements to the launcher as events when it started the game; does nothing otherwise. Events only:
# events_only/rc_runtime.h stands in for the SDK's own rcheevos (see there).
add_library(rl_achievements STATIC third_party/rl_achievements/rl_achievements.c
    third_party/rl_achievements/cjson/cJSON.c)
target_include_directories(rl_achievements PUBLIC third_party/rl_achievements
    PRIVATE third_party/rl_achievements/events_only third_party/rl_achievements/cjson)
target_compile_options(rl_achievements PRIVATE -w)
set_target_properties(rl_achievements PROPERTIES C_EXTENSIONS ON)

# The version the runtime writes to its log and gives RetroAchievements (its user agent); releases set it to their tag.
set(EGG_VERSION "dev" CACHE STRING "Version of this build")

set(RUNTIME_SOURCES
    runtime/main.c
    runtime/strips.c
    runtime/boot.c
    runtime/controls.c
    runtime/crash.c
    runtime/cpu.c
    runtime/display.c
    runtime/game_build.c
    runtime/gfx_dump.c
    runtime/gfx_font.c
    runtime/gfx_mod.c
    runtime/minimap.c
    runtime/gfx_rom.c
    runtime/card.c
    runtime/cheats.c
    runtime/code_hint.c
    runtime/gx.c
    runtime/hw.c
    runtime/inflate.c
    runtime/memory.c
    runtime/sdat.c
    runtime/sound_dump.c
    runtime/patches.c
    runtime/attract.c
    runtime/attract_data.c
    runtime/pxi.c
    runtime/rompatch.c
    runtime/rt_dispatch.c
    runtime/sched.c
    runtime/snd.c
    runtime/spu.c
    runtime/state.c
    runtime/resume.c
    runtime/resume_files.c
    runtime/android_files.c
    runtime/ui_panel.c
    runtime/battle_list.c
    runtime/auto_battle.c
    runtime/shop_list.c
    runtime/equip_list.c
    runtime/game_list.c
    runtime/extras_list.c
    runtime/touch_menu.c
    runtime/screen_fit.c
    runtime/second_display.c
    runtime/battle_ui.c
    runtime/vpad.c
    runtime/steam_edges.c
    runtime/steam_music.c
    runtime/steam_presence.c
    runtime/discord_presence.c
    runtime/blz.c
    runtime/steam_text.c
    runtime/local_achievements.c
    runtime/system_menu.c
    runtime/modern_menu.c
    runtime/mm_data.c
    runtime/mm_draw.c
    runtime/mm_game.c
    runtime/mm_gear.c
    runtime/mm_shop.c
    runtime/mm_arena.c
    runtime/mm_arena_battle.c
    runtime/mm_battle.c
    runtime/mm_dialog.c
    runtime/mm_pad.c
    runtime/mm_ages.c
    runtime/mm_touch.c
    runtime/mm_party.c
    runtime/mm_save.c
    runtime/mm_title.c
    runtime/mm_name.c
    runtime/mm_clear.c
    runtime/mm_hint.c
    runtime/mm_start.c
    runtime/mm_snes.c
    runtime/mm_beast.c
    runtime/mm_extras.c
    runtime/mm_settings.c
    runtime/mm_rules.c
    runtime/mm_pages.c
    runtime/selftest.c
    runtime/shader.c
    runtime/shader_glsl.c
    runtime/single_screen.c
    runtime/thread.c
    runtime/translation.c
    runtime/vcdiff.c
    runtime/ui_buttons.c
    runtime/button_art.c
    runtime/ui_font.c
    runtime/ui_text.c
    runtime/video.c
    runtime/sampler.c
    runtime/widescreen.c
    runtime/movie_theater.c)
if(EGG_MEDIA)
    list(APPEND RUNTIME_SOURCES runtime/movie.c runtime/music.c runtime/sound_mod.c)
else()
    list(APPEND RUNTIME_SOURCES runtime/media_stubs.c)
endif()
if(EGG_RETROACHIEVEMENTS)
    list(APPEND RUNTIME_SOURCES runtime/cheevos.c)
else()
    list(APPEND RUNTIME_SOURCES runtime/cheevos_stubs.c)
endif()

# Single screen mode: the boot and title screens laid out on the top screen, the top screen alone shown by
# default, Classic (one-screen) battles by default. OFF keeps the DS's two-screen presentation and defaults,
# for ports to devices with two screens.
option(EGG_SINGLE_SCREEN "Lay the game out for one screen" ON)
if(EGG_SINGLE_SCREEN)
    add_compile_definitions(EGG_SINGLE_SCREEN=1)
else()
    add_compile_definitions(EGG_SINGLE_SCREEN=0)
endif()

# EGG_RUNTIME_ONLY=ON builds the executable without the game library (no ROM needed): CI and releases, on
# machines that must not hold ROM-derived data. A release builds the game library on the player's machine
# (runtime/game_build.c, scripts/package.py).
option(EGG_RUNTIME_ONLY "Build only the runtime executable (CI, releases)" OFF)

if(ANDROID)
    # The phone's game build: dsd's and the recompiler's C copies, and the game library's loader.
    list(APPEND RUNTIME_SOURCES runtime/rom_extract.c runtime/recomp_project.c runtime/recomp_translate.c
        runtime/recomp_gen.c runtime/elf_load.c)
    add_library(eggoftime SHARED ${RUNTIME_SOURCES})
    set_target_properties(eggoftime PROPERTIES OUTPUT_NAME "main")
    target_link_libraries(eggoftime PRIVATE log android EGL GLESv2)
    # The phone builds the game library itself (runtime/game_build.c) with TinyCC, run as a program: libtcc.so,
    # an executable named like a library so that the APK installs it in the one folder Android lets an app run
    # programs from. libtcc1.a is TCC's runtime library for the code it compiles. TinyCC is LGPL: it stays a
    # separate program, and android/build_apk.py packs its licence.
    include(FetchContent)
    FetchContent_Declare(tinycc
        GIT_REPOSITORY https://repo.or.cz/tinycc.git
        GIT_TAG 79ba990875c3c316f8cd06672896063e38f40887)
    FetchContent_MakeAvailable(tinycc)
    set(TINYCC_SOURCE_DIR ${tinycc_SOURCE_DIR} CACHE INTERNAL "TinyCC's source, for android/build_apk.py")
    if(ANDROID_ABI STREQUAL "arm64-v8a")
        set(TCC_TARGET TCC_TARGET_ARM64)
        set(TCC_INTERP /system/bin/linker64)
        set(TCC_RUNTIME ${tinycc_SOURCE_DIR}/lib/lib-arm64.c)
    else()
        set(TCC_TARGET TCC_TARGET_ARM TCC_ARM_EABI TCC_ARM_VFP)
        set(TCC_INTERP /system/bin/linker)
        set(TCC_RUNTIME ${tinycc_SOURCE_DIR}/lib/armeabi.c)
        set(TCC_RUNTIME_FLAGS -marm) # its assembly is ARM code, not Thumb (the NDK's default)
    endif()
    file(WRITE ${CMAKE_BINARY_DIR}/tcc/config.h
        "#define TCC_VERSION \"0.9.28rc\"\n#define CONFIG_TCCDIR \".\"\n#define TARGETOS_ANDROID 1\n"
        "#define CONFIG_TCC_ELFINTERP \"${TCC_INTERP}\"\n#define CONFIG_TCC_SYSINCLUDEPATHS \"{B}/include\"\n"
        "#define CONFIG_TCC_LIBPATHS \"{B}\"\n#define CONFIG_TCC_CRTPREFIX \"{B}\"\n#define CONFIG_TCC_PIE 1\n")
    add_executable(egg_tcc ${tinycc_SOURCE_DIR}/tcc.c)
    target_compile_definitions(egg_tcc PRIVATE ONE_SOURCE=1 ${TCC_TARGET})
    target_include_directories(egg_tcc PRIVATE ${CMAKE_BINARY_DIR}/tcc ${tinycc_SOURCE_DIR})
    target_compile_options(egg_tcc PRIVATE -w)
    target_link_libraries(egg_tcc PRIVATE dl m)
    set_target_properties(egg_tcc PROPERTIES OUTPUT_NAME "libtcc.so" SUFFIX "")
    add_library(tcc1 STATIC ${tinycc_SOURCE_DIR}/lib/libtcc1.c ${TCC_RUNTIME})
    target_include_directories(tcc1 PRIVATE ${CMAKE_BINARY_DIR}/tcc ${tinycc_SOURCE_DIR}/include)
    target_compile_options(tcc1 PRIVATE -w ${TCC_RUNTIME_FLAGS})
    add_dependencies(eggoftime egg_tcc tcc1)
    # Translation mods' xdelta patches: the phone cannot run the xdelta3 program, so its decoder is built in, with
    # liblzma (xz) for the patches that LZMA-compress their sections. android/build_apk.py packs their licences.
    set(XZ_NLS OFF CACHE BOOL "" FORCE)
    set(XZ_DOC OFF CACHE BOOL "" FORCE)
    set(XZ_THREADS no CACHE STRING "" FORCE)
    set(XZ_ENCODERS "lzma1;lzma2" CACHE STRING "" FORCE) # xdelta3 links its encoder even to decode
    foreach(tool XZ_MICROLZMA_ENCODER XZ_TOOL_XZ XZ_TOOL_XZDEC XZ_TOOL_LZMADEC XZ_TOOL_LZMAINFO XZ_TOOL_SCRIPTS XZ_TOOL_SYMLINKS
            XZ_TOOL_SYMLINKS_LZMA BUILD_TESTING)
        set(${tool} OFF CACHE BOOL "" FORCE)
    endforeach()
    FetchContent_Declare(xz
        URL https://github.com/tukaani-project/xz/releases/download/v5.8.1/xz-5.8.1.tar.gz
        URL_HASH SHA256=507825b599356c10dca1cd720c9d0d0c9d5400b9de300af00e4d1ea150795543
        EXCLUDE_FROM_ALL)
    FetchContent_MakeAvailable(xz)
    set(XZ_SOURCE_DIR ${xz_SOURCE_DIR} CACHE INTERNAL "xz's source, for android/build_apk.py")
    FetchContent_Declare(xdelta # 3.3.0 (Apache 2.0, as 3.2 and later are)
        GIT_REPOSITORY https://github.com/jmacd/xdelta.git
        GIT_TAG ea1ecfb50afc333a5f446ee7cf1cf697fd03ff2a
        SOURCE_SUBDIR none) # its own CMake build makes the program; the library is built here
    FetchContent_MakeAvailable(xdelta)
    set(XDELTA_SOURCE_DIR ${xdelta_SOURCE_DIR} CACHE INTERNAL "xdelta's source, for android/build_apk.py")
    add_library(xdelta3 STATIC ${xdelta_SOURCE_DIR}/xdelta3/xdelta3.c)
    target_include_directories(xdelta3 PUBLIC ${xdelta_SOURCE_DIR}/xdelta3)
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(XD3_SIZE_T 8)
    else()
        set(XD3_SIZE_T 4)
    endif()
    target_compile_definitions(xdelta3 PUBLIC XD3_MAIN=0 SECONDARY_LZMA=1 SECONDARY_DJW=1 SECONDARY_FGK=1
        SIZEOF_SIZE_T=${XD3_SIZE_T} SIZEOF_UNSIGNED_INT=4 SIZEOF_UNSIGNED_LONG=${XD3_SIZE_T}
        SIZEOF_UNSIGNED_LONG_LONG=8 XD3_USE_LARGEFILE64=1 XD3_DEBUG=0)
    target_compile_options(xdelta3 PRIVATE -w)
    target_include_directories(xdelta3 PRIVATE ${xz_SOURCE_DIR}/src/liblzma/api) # xz exports it only installed
    target_link_libraries(xdelta3 PRIVATE liblzma)
    target_link_libraries(eggoftime PRIVATE xdelta3)
else()
    add_executable(eggoftime ${RUNTIME_SOURCES})
endif()
# The executable exports the runtime (RT_API in runtime/recomp.h) to the game library; on Windows that also
# writes its import library, libeggoftime.a, which the game library links against.
if(NOT ANDROID)
set_target_properties(eggoftime PROPERTIES OUTPUT_NAME "Egg of Time" ENABLE_EXPORTS ON
    IMPORT_PREFIX "" IMPORT_SUFFIX ".a" ARCHIVE_OUTPUT_NAME "libeggoftime")
endif()
if(WIN32)
    target_link_options(eggoftime PRIVATE -Wl,--export-all-symbols)
    # Executable icon (also used by SDL for the window and taskbar).
    enable_language(RC)
    target_sources(eggoftime PRIVATE res/icon.rc)
endif()
target_compile_options(eggoftime PRIVATE -Wall -Wextra -fwrapv $<$<BOOL:${EGG_RUNTIME_ONLY}>:-Werror>)
if(EGG_MEDIA)
    target_include_directories(eggoftime PRIVATE ${FFMPEG_INCLUDE_DIR})
    target_compile_definitions(eggoftime PRIVATE EGG_MEDIA)
endif()
target_compile_definitions(eggoftime PRIVATE EGG_VERSION="${EGG_VERSION}")
target_link_libraries(eggoftime PRIVATE SDL3::SDL3 ${FFMPEG_LIBRARIES})
# The renderer's strip pool test (tools/strips_test.c), built on request.
if(NOT ANDROID)
    add_executable(strips_test EXCLUDE_FROM_ALL tools/strips_test.c runtime/strips.c)
    target_link_libraries(strips_test PRIVATE SDL3::SDL3)
    # The phone's game build steps against dsd and recomp.py (tools/gen_test.c), built on request.
    add_executable(gen_test EXCLUDE_FROM_ALL tools/gen_test.c runtime/rom_extract.c runtime/blz.c runtime/recomp_project.c
        runtime/recomp_gen.c runtime/recomp_translate.c)
    target_link_libraries(gen_test PRIVATE SDL3::SDL3)
    # The resume state's start-up decision (tools/resume_test.c), built on request.
    add_executable(resume_test EXCLUDE_FROM_ALL tools/resume_test.c runtime/resume_files.c)
    target_link_libraries(resume_test PRIVATE SDL3::SDL3)
    # The attract mode's rules (tools/attract_test.c), built on request.
    add_executable(attract_test EXCLUDE_FROM_ALL tools/attract_test.c runtime/attract_data.c)
    # The one-screen DS battle UI on captured bottom screens (tools/battle_ui_test.c), built on request.
    add_executable(battle_ui_test EXCLUDE_FROM_ALL tools/battle_ui_test.c runtime/battle_ui.c runtime/ui_panel.c runtime/ui_font.c)
    target_link_libraries(battle_ui_test PRIVATE SDL3::SDL3)
    # The steel System Settings screen on a fake menu (tools/touch_menu_test.c), built on request.
    add_executable(touch_menu_test EXCLUDE_FROM_ALL tools/touch_menu_test.c runtime/touch_menu.c runtime/battle_ui.c
        runtime/ui_panel.c)
    target_link_libraries(touch_menu_test PRIVATE SDL3::SDL3)
    # The Android layouts' geometry (tools/layout_test.c), built on request.
    add_executable(layout_test EXCLUDE_FROM_ALL tools/layout_test.c runtime/screen_fit.c runtime/vpad.c runtime/second_display.c)
    target_link_libraries(layout_test PRIVATE SDL3::SDL3)
endif()
target_link_libraries(eggoftime PRIVATE rl_achievements)
if(EGG_RETROACHIEVEMENTS)
    target_link_libraries(eggoftime PRIVATE rcheevos)
    if(NOT ANDROID)
        target_link_libraries(eggoftime PRIVATE CURL::libcurl)
    endif()
endif()
if(UNIX)
    target_link_libraries(eggoftime PRIVATE m)
endif()
if(UNIX AND NOT APPLE AND NOT ANDROID)
    # Only $ORIGIN, not the build machine's library folders: the Linux release keeps FFmpeg next to the executable.
    set_target_properties(eggoftime PROPERTIES
        BUILD_WITH_INSTALL_RPATH ON
        INSTALL_RPATH "$ORIGIN")
endif()

if(WIN32 AND TARGET SDL3::SDL3-shared)
    add_custom_command(TARGET eggoftime POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL3::SDL3-shared> $<TARGET_FILE_DIR:eggoftime>)
endif()
if(WIN32)
    get_filename_component(FFMPEG_ROOT ${FFMPEG_INCLUDE_DIR} DIRECTORY)
    file(GLOB FFMPEG_DLLS ${FFMPEG_ROOT}/bin/avformat-*.dll ${FFMPEG_ROOT}/bin/avcodec-*.dll ${FFMPEG_ROOT}/bin/avutil-*.dll
         ${FFMPEG_ROOT}/bin/swscale-*.dll ${FFMPEG_ROOT}/bin/swresample-*.dll)
    if(FFMPEG_DLLS)
        add_custom_command(TARGET eggoftime POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${FFMPEG_DLLS} $<TARGET_FILE_DIR:eggoftime>)
    endif()
    get_filename_component(CURL_ROOT_DIR ${CURL_INCLUDE_DIRS} DIRECTORY)
    file(GLOB CURL_DLLS ${CURL_ROOT_DIR}/bin/libcurl*.dll)
    if(CURL_DLLS)
        add_custom_command(TARGET eggoftime POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CURL_DLLS} $<TARGET_FILE_DIR:eggoftime>)
    endif()
endif()

# The Steam helper (tools/steam_helper): a 32-bit program that loads the player's Steam copy's steam_api.dll, built
# with the same compiler for 32-bit Windows (llvm-mingw targets both), next to the executable.
if(WIN32)
    set(EGG_STEAM_HELPER $<TARGET_FILE_DIR:eggoftime>/egg-steam.exe)
    add_custom_command(TARGET eggoftime POST_BUILD
        COMMAND ${CMAKE_C_COMPILER} --target=i686-w64-mingw32 -O2 -Wall -Wextra -mwindows -s
                -o ${EGG_STEAM_HELPER} ${CMAKE_SOURCE_DIR}/tools/steam_helper/egg_steam.c -lshell32
        COMMENT "Building the Steam helper (32-bit)")
endif()

# Movie, music, sound, translation, shader and graphics mods: empty mods/cutscenes, mods/music, mods/sounds,
# mods/translation, mods/shaders and mods/graphics folders next to the executable, each with a readme (the list of file names, or how
# to use the folder).
add_custom_command(TARGET eggoftime POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:eggoftime>/mods/cutscenes
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_SOURCE_DIR}/res/mods/cutscenes/readme.txt
            $<TARGET_FILE_DIR:eggoftime>/mods/cutscenes
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:eggoftime>/mods/music
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_SOURCE_DIR}/res/mods/music/readme.txt
            $<TARGET_FILE_DIR:eggoftime>/mods/music
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:eggoftime>/mods/sounds
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_SOURCE_DIR}/res/mods/sounds/readme.txt
            $<TARGET_FILE_DIR:eggoftime>/mods/sounds
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:eggoftime>/mods/translation
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_SOURCE_DIR}/res/mods/translation/readme.txt
            $<TARGET_FILE_DIR:eggoftime>/mods/translation
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:eggoftime>/mods/shaders
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_SOURCE_DIR}/res/mods/shaders/readme.txt
            $<TARGET_FILE_DIR:eggoftime>/mods/shaders
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:eggoftime>/mods/graphics
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_SOURCE_DIR}/res/mods/graphics/readme.txt
            $<TARGET_FILE_DIR:eggoftime>/mods/graphics)

# Slang shader mods run in librashader (runtime/shader.c), loaded at run time: a librashader library given here
# (librashader.dll / .so / .dylib) is copied next to the executable.
set(EGG_LIBRASHADER "" CACHE FILEPATH "librashader library to put next to the executable (Slang shaders)")
if(EGG_LIBRASHADER)
    get_filename_component(LIBRASHADER_EXT ${EGG_LIBRASHADER} LAST_EXT)
    add_custom_command(TARGET eggoftime POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${EGG_LIBRASHADER}
                $<TARGET_FILE_DIR:eggoftime>/librashader${LIBRASHADER_EXT})
endif()

if(EGG_RUNTIME_ONLY OR ANDROID) # Android: the phone builds the game library (runtime/game_build.c)
    return()
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)

# Recompiled game code. Needs the dsd project (extract/ + config/) from NOTES.md. EGG_EXTRACT picks the extraction:
# the game library is built for the version of the game it holds, and refuses to start with another's ROM.
set(EGG_EXTRACT "${CMAKE_SOURCE_DIR}/extract" CACHE PATH "dsd extraction of the ROM to recompile")
set(GEN_DIR ${CMAKE_BINARY_DIR}/gen)
set(RECOMP_DIR ${CMAKE_SOURCE_DIR}/tools/recomp)
file(GLOB_RECURSE RECOMP_CONFIG ${CMAKE_SOURCE_DIR}/config/*.txt)
file(GLOB RECOMP_INPUTS ${RECOMP_DIR}/*.py ${RECOMP_DIR}/*.txt)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${RECOMP_INPUTS} ${RECOMP_CONFIG})
execute_process(
    COMMAND ${Python3_EXECUTABLE} -I ${RECOMP_DIR}/recomp.py ${CMAKE_SOURCE_DIR} ${GEN_DIR} --extract ${EGG_EXTRACT}
    RESULT_VARIABLE recomp_result)
if(NOT recomp_result EQUAL 0)
    message(FATAL_ERROR "recompiler failed")
endif()
include(${GEN_DIR}/sources.cmake)

# The game library: the recompiled code, in game/ next to the executable, loaded at start (rt_game_load). Release
# builds make it on the player's machine instead (runtime/game_build.c); this target is the same build.
add_library(eggoftime_game MODULE ${GEN_SOURCES})
set_target_properties(eggoftime_game PROPERTIES PREFIX "" OUTPUT_NAME "eggoftime_game"
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/game LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/game)
target_include_directories(eggoftime_game PRIVATE ${CMAKE_SOURCE_DIR}/runtime ${GEN_DIR})
target_compile_definitions(eggoftime_game PRIVATE RT_GAME_LIB)
# Generated code: huge functions with many labels; keep optimisation moderate so builds stay fast.
target_compile_options(eggoftime_game PRIVATE -O1 -w -fwrapv)
target_link_libraries(eggoftime_game PRIVATE eggoftime)
