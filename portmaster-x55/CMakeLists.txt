cmake_minimum_required(VERSION 3.16)
project(neon85_x55 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(X55_OPTIMIZE_RK3566 "Enable Cortex-A55 optimization flags for Powkiddy X55" OFF)

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED sdl2)
pkg_check_modules(FREETYPE REQUIRED freetype2)

# Check local third_party/miniaudio.h first; if missing, auto-fetch header-only miniaudio
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/miniaudio.h")
  include(FetchContent)
  message(STATUS "third_party/miniaudio.h not found locally — downloading miniaudio...")
  file(MAKE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/third_party")
  file(DOWNLOAD
    "https://raw.githubusercontent.com/mackron/miniaudio/master/miniaudio.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/miniaudio.h"
    SHOW_PROGRESS
    STATUS DL_STATUS
  )
  list(GET DL_STATUS 0 DL_CODE)
  if(NOT DL_CODE EQUAL 0)
    message(FATAL_ERROR "Could not download miniaudio.h. Please place miniaudio.h manually inside portmaster-x55/third_party/.")
  endif()
endif()

add_executable(neon85
  src/main.cpp
  src/theme.cpp
  src/lunar_calendar.cpp
  src/weather_client.cpp
  src/audio_engine.cpp
  src/shader_backdrop.cpp
  src/ui_renderer.cpp
  src/clock_faces.cpp
  src/views.cpp
)

target_include_directories(neon85 PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
  "${CMAKE_CURRENT_SOURCE_DIR}/third_party"
  ${SDL2_INCLUDE_DIRS}
  ${FREETYPE_INCLUDE_DIRS}
)

target_link_libraries(neon85 PRIVATE
  ${SDL2_LIBRARIES}
  ${FREETYPE_LIBRARIES}
  GLESv2
  EGL
  pthread
  dl
  m
)

target_compile_options(neon85 PRIVATE
  -Wall -Wextra -Wno-unused-parameter -O3
  ${SDL2_CFLAGS_OTHER}
  ${FREETYPE_CFLAGS_OTHER}
)

if(X55_OPTIMIZE_RK3566)
  target_compile_options(neon85 PRIVATE -mcpu=cortex-a55)
endif()
