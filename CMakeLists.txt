cmake_minimum_required(VERSION 3.16)

project(renderme_cursor_tool LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(renderme src/main.cpp)

if(MSVC)
  target_compile_options(renderme PRIVATE /W4 /permissive-)
else()
  target_compile_options(renderme PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(WIN32)
  find_package(SDL2 CONFIG REQUIRED)
  target_link_libraries(renderme PRIVATE SDL2::SDL2)
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
  target_link_libraries(renderme PRIVATE PkgConfig::SDL2)
endif()
