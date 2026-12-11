cmake_minimum_required(VERSION 3.24)
project(pallastrike_wrapper C)
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "The game is 32-bit: configure with -A Win32")
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# The port's ddraw.dll, next to LaPallastrike.exe: our DirectDraw 7 / Direct3D 7 on Direct3D 9Ex, our DirectInput 7,
# the movies, the files kept in the game folder, the window, the test runs.
add_library(ddraw SHARED src/main.c src/game.c src/input.c src/files.c src/movie.c src/startpage.c src/test.c src/dd7_ddraw.c
            src/dd7_device.c src/gpu9.c src/log.c src/ddraw.def)
set_target_properties(ddraw PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/out ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/out)
target_compile_definitions(ddraw PRIVATE WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_compile_options(ddraw PRIVATE /W3 /utf-8 /Zi)
target_link_options(ddraw PRIVATE /DEBUG /OPT:REF /OPT:ICF /MAP)
# Media Foundation (the movies) delay-loaded: Windows N editions have none until the Media Feature Pack is installed
target_link_libraries(ddraw PRIVATE d3d9 dxguid ole32 user32 gdi32 shell32 winmm strmiids mfplat mfreadwrite mfuuid delayimp)
target_link_options(ddraw PRIVATE /DELAYLOAD:mfplat.dll /DELAYLOAD:mfreadwrite.dll)
