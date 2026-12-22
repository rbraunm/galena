cmake_minimum_required(VERSION 3.24)
project(galena LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_executable(galena WIN32
  source/main.cpp
  source/character.cpp
  source/commandPipe.cpp
  source/journal.cpp
  source/offers.cpp
  source/place.cpp
  source/pets.cpp
  source/pose.cpp
  source/process.cpp
  source/question.cpp
  source/session.cpp
  source/screen.cpp
  source/secretStore.cpp
  source/settings.cpp
  source/speech.cpp
  source/surface.cpp
  source/text.cpp
  source/usage.cpp)
target_compile_definitions(galena PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(galena PRIVATE /W4 /WX /permissive- /utf-8)
target_link_libraries(galena PRIVATE comctl32 d2d1 d3d11 dcomp dwmapi dwrite dxgi userenv uxtheme windowscodecs winhttp winmm)
