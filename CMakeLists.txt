# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.16)
project(id6_drive_deck LANGUAGES C CXX)

# Builds for the host (with an SDL2 viewer when SDL2 is found) and, through scripts/build-qnx.sh, for QNX 6.5 armv7.
# FreeType, RmlUi and the font are vendored and pinned so the host renders exactly the same pixels as the car.

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# No fused multiply-add, so the host and the car compute the same pixels.
add_compile_options(-ffp-contract=off)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(DECK_QNX OFF)
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
  set(DECK_QNX ON)
endif()

set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)
set(SKIP_INSTALL_ALL ON CACHE BOOL "" FORCE)
add_subdirectory(third_party/freetype EXCLUDE_FROM_ALL)
add_library(Freetype::Freetype ALIAS freetype)
# RmlUi calls find_package(Freetype); make it use the vendored target above, never a system copy.
set(CMAKE_DISABLE_FIND_PACKAGE_Freetype ON)

set(RMLUI_SAMPLES OFF CACHE BOOL "" FORCE)
set(RMLUI_PRECOMPILED_HEADERS OFF CACHE BOOL "" FORCE)
set(RMLUI_FONT_ENGINE "freetype" CACHE STRING "" FORCE)
set(RMLUI_LUA_BINDINGS OFF CACHE BOOL "" FORCE)
set(RMLUI_SVG_PLUGIN OFF CACHE BOOL "" FORCE)
set(RMLUI_LOTTIE_PLUGIN OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/RmlUi EXCLUDE_FROM_ALL)

add_library(deck_core STATIC
  src/render/SoftRenderer.cpp
  src/render/Raster.cpp
  src/render/ImageIO.cpp
  src/platform/SystemInterface.cpp
  src/app/DeckApp.cpp
  src/app/Signals.cpp
  src/app/ArcGauge.cpp
  src/app/DataSource.cpp
)
target_include_directories(deck_core PUBLIC src third_party/stb)
target_link_libraries(deck_core PUBLIC RmlUi::Core)
target_compile_definitions(deck_core PUBLIC RMLUI_STATIC_LIB)
if(DECK_QNX)
  target_link_libraries(deck_core PUBLIC socket m)
endif()

set(DECK_MAIN_SOURCES src/main.cpp)
if(DECK_QNX)
  list(APPEND DECK_MAIN_SOURCES src/platform/SinkQnxScreen.cpp)
endif()

find_package(SDL2 QUIET CONFIG)  # host viewer only; src/platform/ViewerSdl.inl is compiled into main.cpp

add_executable(deck ${DECK_MAIN_SOURCES})
target_link_libraries(deck PRIVATE deck_core)
if(NOT DECK_QNX AND SDL2_FOUND)
  target_compile_definitions(deck PRIVATE DECK_HAVE_SDL=1)
  target_link_libraries(deck PRIVATE SDL2::SDL2)
endif()
if(DECK_QNX)
  # The car's libstdc++.so.6 is too old for C++17: link the C++ runtime statically.
  # libscreen is opened with dlopen at run time, so it is not linked here.
  target_link_options(deck PRIVATE -static-libstdc++ -static-libgcc)
endif()

add_executable(deck-feed tools/deck_feed.cpp)
target_include_directories(deck-feed PRIVATE src)
if(DECK_QNX)
  target_link_libraries(deck-feed PRIVATE socket m)
  target_link_options(deck-feed PRIVATE -static-libstdc++ -static-libgcc)
endif()

add_executable(deck-tests tests/test_main.cpp)
target_link_libraries(deck-tests PRIVATE deck_core)
if(DECK_QNX)
  target_link_options(deck-tests PRIVATE -static-libstdc++ -static-libgcc)
endif()

# platform/LayerOrder.h against tests/fake_lmc.sh (host only): layer-tests <fake_lmc.sh> <scratch dir>
if(NOT DECK_QNX)
  add_executable(layer-tests tests/test_layer.cpp)
  target_include_directories(layer-tests PRIVATE src)
endif()
