# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Patrick Baumgartner
cmake_minimum_required(VERSION 3.16)
project(lgcast VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
add_compile_options(-Wall -Wextra)
if(WIN32)
  add_compile_options(-Wno-cast-function-type)
endif()

find_package(Threads REQUIRED)

# --- core: DLNA discovery/control, media analysis, HTTP media server -------
add_library(lgcast_core STATIC
  src/util.cpp
  src/icy.cpp
  src/songinfo.cpp
  src/net.cpp
  src/ssdp.cpp
  src/renderer.cpp
  src/media.cpp
  src/http_server.cpp
  src/cast.cpp
  src/group_sync.cpp
  src/remote.cpp
  src/exif.cpp
  src/firetv.cpp
  src/pcsound.cpp
  src/plugins.cpp
  src/i18n.cpp
)
if(WIN32)
  target_sources(lgcast_core PRIVATE src/process_win.cpp src/platform_win.cpp)
else()
  target_sources(lgcast_core PRIVATE src/process_posix.cpp)
endif()
target_include_directories(lgcast_core PUBLIC src)
target_link_libraries(lgcast_core PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
target_compile_definitions(lgcast_core PRIVATE LGCAST_VERSION="${PROJECT_VERSION}")
if(WIN32)
  # Winsock, adapter list; Windows 10 is the minimum (Desktop Duplication, AudioPlaybackConnection)
  target_link_libraries(lgcast_core PUBLIC ws2_32 iphlpapi)
  target_compile_definitions(lgcast_core PUBLIC _WIN32_WINNT=0x0A00 WINVER=0x0A00 NOMINMAX WIN32_LEAN_AND_MEAN)
  add_link_options(-static-libgcc -static-libstdc++)
endif()

# --- music visualizer (no Qt): effects + standalone streamer -----------------
add_library(lgcast_viz STATIC
  src/viz/canvas.cpp
  src/viz/analyzer.cpp
  src/viz/effects.cpp
  src/viz/effects_extra.cpp
  src/viz/effects_more.cpp
  src/viz/effects_scenes.cpp
  src/viz/effects_cosmos.cpp
  src/viz/effects_games.cpp
  src/viz/effects_club.cpp
  src/viz/structure.cpp
  src/viz/effects_nature.cpp
  src/viz/effects_abstract.cpp
  src/viz/effects_world.cpp
  src/viz/engine.cpp
  src/viz/text.cpp
  src/viz/track_assets.cpp
  src/viz/slideshow.cpp
  src/viz/plugin_effects.cpp
  src/viz/style.cpp
  src/viz/effects_dance.cpp
  src/viz/effects_line.cpp
  src/viz/effects_beasts.cpp
)
target_include_directories(lgcast_viz PUBLIC src)
target_link_libraries(lgcast_viz PUBLIC lgcast_core Threads::Threads)
target_compile_options(lgcast_viz PRIVATE -O3)

add_executable(lgcast-viz src/viz/viz_main.cpp)
target_link_libraries(lgcast-viz PRIVATE lgcast_viz lgcast_core)

# --- translations: language/<code>.json → <build>/language (found next to the programs during development),
# installed to share/lgcast/language (Linux) or language\ next to the .exe (Windows)
add_custom_target(lgcast-language ALL
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/language ${CMAKE_BINARY_DIR}/language
  COMMENT "Sprachdateien kopieren")
if(WIN32)
  install(DIRECTORY language/ DESTINATION language FILES_MATCHING PATTERN "*.json" PATTERN "*.png")
else()
  install(DIRECTORY language/ DESTINATION share/lgcast/language FILES_MATCHING PATTERN "*.json" PATTERN "*.png")
endif()

# --- plugins shipped with the application (sdk/lgcast_plugin.h) -----------------
# Built as loadable modules into <build>/plugins (found there next to the programs during development),
# installed to lib/lgcast/plugins (Linux) or plugins\ next to the .exe (Windows).
set(LGCAST_PLUGINS "")
function(lgcast_plugin name)
  add_library(${name} MODULE ${ARGN})
  set_target_properties(${name} PROPERTIES PREFIX "" LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins"
                        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins"
                        CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
  target_include_directories(${name} PRIVATE sdk)
  target_compile_options(${name} PRIVATE -O3)
  if(WIN32)
    target_link_options(${name} PRIVATE -static)
  endif()
  set(LGCAST_PLUGINS ${LGCAST_PLUGINS} ${name} PARENT_SCOPE)
endfunction()
lgcast_plugin(lgcast-formwelle plugins/formwelle/formwelle.cpp)
lgcast_plugin(lgcast-klang plugins/klang/klang.cpp)
lgcast_plugin(lgcast-tempo plugins/tempo/tempo.cpp)
lgcast_plugin(lgcast-bild plugins/bild/bild.cpp)
lgcast_plugin(lgcast-themes plugins/themes/themes.cpp)
lgcast_plugin(lgcast-diashow plugins/diashow/diashow.cpp)
lgcast_plugin(lgcast-cec plugins/cec/cec.cpp)

# --- command line tool -------------------------------------------------------
add_executable(lgcast src/cli.cpp)
target_link_libraries(lgcast PRIVATE lgcast_core)
if(WIN32)
  # tools without Qt: fully static (no libwinpthread-1.dll next to them needed)
  target_link_options(lgcast PRIVATE -static)
  target_link_options(lgcast-viz PRIVATE -static)
  # manifest (UTF-8 code page, long paths, Windows 10+) + icon + version info for every program
  enable_language(RC)
  # PC sound helper (WASAPI loopback → named pipe), Windows only
  add_executable(lgcast-audio src/capture/audio_win_main.cpp win/lgcast.rc)
  target_link_libraries(lgcast-audio PRIVATE ole32)
  target_link_options(lgcast-audio PRIVATE -static)
  foreach(t lgcast lgcast-viz)
    target_sources(${t} PRIVATE win/lgcast.rc)
  endforeach()
endif()

# --- Qt6 tray application ----------------------------------------------------
if(WIN32)
  find_package(Qt6 REQUIRED COMPONENTS Widgets Network)
else()
  find_package(Qt6 REQUIRED COMPONENTS Widgets Network DBus)
endif()
set(CMAKE_AUTOMOC ON)
add_executable(lgcast-gui
  gui/main.cpp
  gui/controller.cpp
  gui/mainwindow.cpp
  gui/appicon.cpp
  gui/theme.cpp
  gui/widgets.cpp
  gui/vizconfig.cpp
  gui/vizrunner.cpp
  gui/vizdialog.cpp
  gui/radiodialog.cpp
  gui/optionsdialog.cpp
  gui/pluginui.cpp
  gui/ffmpegsetup.cpp
  gui/settings.cpp
  gui/phoneremote.cpp
  gui/qrcode.cpp
  gui/firetvclient.cpp
  gui/firetvdialog.cpp
  gui/firetvwizard.cpp
)
target_include_directories(lgcast-gui PRIVATE gui)
set(LGCAST_WEBSITE "https://github.com/BP-Kurii/VisualTV" CACHE STRING "project web page shown in the About tab (empty: not shown)")
target_compile_definitions(lgcast-gui PRIVATE LGCAST_VERSION="${PROJECT_VERSION}" LGCAST_WEBSITE="${LGCAST_WEBSITE}")
target_link_libraries(lgcast-gui PRIVATE lgcast_viz lgcast_core Qt6::Widgets Qt6::Network)
if(WIN32)
  set_target_properties(lgcast-gui PROPERTIES WIN32_EXECUTABLE ON)  # no console window
  # Windows counterparts: media keys (mpris_win), phone sound placeholder (phoneaudio_win)
  target_sources(lgcast-gui PRIVATE gui/mpris_win.cpp gui/phoneaudio_win.cpp gui/mpris.hpp gui/phoneaudio.hpp)
  target_sources(lgcast-gui PRIVATE win/lgcast.rc)
  target_link_libraries(lgcast-gui PRIVATE advapi32 user32)  # ffmpeg setup: user PATH in the registry
else()
  # Linux desktop integration: MPRIS (media keys), Bluetooth phone audio (BlueZ + PipeWire)
  target_sources(lgcast-gui PRIVATE gui/mpris.cpp gui/phoneaudio.cpp)
  target_link_libraries(lgcast-gui PRIVATE Qt6::DBus)
endif()

if(NOT WIN32)

# Screen capture helper (Linux: xdg-desktop-portal + PipeWire). Builds without PipeWire headers too,
# but then can only ask for the permission (sudo apt install libpipewire-0.3-dev for the real thing).
add_executable(lgcast-capture src/capture/capture_main.cpp)
target_link_libraries(lgcast-capture PRIVATE lgcast_core Qt6::Core Qt6::DBus)
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
  pkg_check_modules(PIPEWIRE QUIET IMPORTED_TARGET libpipewire-0.3)
endif()
if(PIPEWIRE_FOUND)
  target_link_libraries(lgcast-capture PRIVATE PkgConfig::PIPEWIRE)
  target_compile_definitions(lgcast-capture PRIVATE LGCAST_HAVE_PIPEWIRE)
  message(STATUS "lgcast-capture: PipeWire ${PIPEWIRE_VERSION}")
else()
  message(WARNING "lgcast-capture: libpipewire-0.3 not found – screen mirroring disabled")
endif()

# Miracast sender (Linux: NetworkManager Wi-Fi Direct + RTSP/Wi-Fi Display + lgcast-capture over RTP)
add_executable(lgcast-miracast src/capture/miracast_main.cpp)
target_link_libraries(lgcast-miracast PRIVATE lgcast_core Qt6::Core Qt6::DBus Qt6::Network)

install(TARGETS lgcast lgcast-gui lgcast-viz lgcast-capture lgcast-miracast RUNTIME DESTINATION bin)
install(TARGETS ${LGCAST_PLUGINS} LIBRARY DESTINATION lib/lgcast/plugins)
endif()  # NOT WIN32
if(WIN32)
  install(TARGETS lgcast lgcast-gui lgcast-viz lgcast-audio RUNTIME DESTINATION .)
  install(TARGETS ${LGCAST_PLUGINS} LIBRARY DESTINATION plugins RUNTIME DESTINATION plugins)
endif()
