cmake_minimum_required(VERSION 3.16)
project(pasogoemu VERSION 0.1.1 LANGUAGES C)

set(PSG_VERSION_SUFFIX "-dev" CACHE STRING "Appended to the version number")
set(PSG_VERSION "${PROJECT_VERSION}${PSG_VERSION_SUFFIX}")

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_EXTENSIONS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

add_compile_options(-Wall -Wextra -Wno-unused-parameter)

# the machine
add_library(psgcore STATIC src/v30.c src/pasogo.c src/goban.c src/png.c src/zip.c)
target_compile_definitions(psgcore PUBLIC PSG_VERSION="${PSG_VERSION}")
if(UNIX)
  target_link_libraries(psgcore PUBLIC m)
endif()

# headless: frames, pictures, logs, traces
add_executable(pasogo-cli src/headless.c)
target_link_libraries(pasogo-cli PRIVATE psgcore)

# the window (SDL2)
option(PSG_SDL "Build the SDL2 frontend" ON)
if(PSG_SDL)
  find_package(PkgConfig)
  if(PkgConfig_FOUND)
    pkg_check_modules(SDL2 sdl2)
  endif()
  if(SDL2_FOUND)
    add_executable(pasogo-emu src/main.c)
    target_link_libraries(pasogo-emu PRIVATE psgcore)
    target_compile_definitions(pasogo-emu PRIVATE SDL_MAIN_HANDLED)
    target_include_directories(pasogo-emu PRIVATE ${SDL2_INCLUDE_DIRS})
    target_link_directories(pasogo-emu PRIVATE ${SDL2_LIBRARY_DIRS})
    target_link_libraries(pasogo-emu PRIVATE SDL2)
    if(WIN32)
      enable_language(RC)
      # icon (res/pasogo-emu.ico, made by tools/mkicon.py) and version information
      set(PSG_ICON "${CMAKE_SOURCE_DIR}/res/pasogo-emu.ico")
      configure_file(res/pasogo-emu.rc.in "${CMAKE_BINARY_DIR}/pasogo-emu.rc" @ONLY)
      target_sources(pasogo-emu PRIVATE "${CMAKE_BINARY_DIR}/pasogo-emu.rc")
      set_target_properties(pasogo-emu PROPERTIES WIN32_EXECUTABLE TRUE)
      if(EXISTS "${SDL2_PREFIX}/bin/SDL2.dll")
        # so that the build folder runs with a double click
        add_custom_command(TARGET pasogo-emu POST_BUILD COMMAND ${CMAKE_COMMAND} -E
          copy_if_different "${SDL2_PREFIX}/bin/SDL2.dll" "$<TARGET_FILE_DIR:pasogo-emu>")
      endif()
    endif()
  else()
    message(STATUS "SDL2 not found: headless-only build")
  endif()
endif()
