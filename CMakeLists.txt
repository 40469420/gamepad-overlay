cmake_minimum_required(VERSION 3.24)
project(gamepad-overlay VERSION 1.5.1 LANGUAGES C CXX)
set(GAMEPAD_OVERLAY_PRERELEASE "")

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Gamepad Overlay requires 64-bit Windows.")
endif()

set(OBS_INCLUDE_DIR "" CACHE PATH "Directory containing obs-module.h")
set(OBS_IMPORT_LIBRARY "" CACHE FILEPATH "Matching x64 OBS import library")
if(OBS_INCLUDE_DIR OR OBS_IMPORT_LIBRARY)
  if(NOT EXISTS "${OBS_INCLUDE_DIR}/obs-module.h" OR NOT EXISTS "${OBS_IMPORT_LIBRARY}")
    message(FATAL_ERROR "Provide both OBS_INCLUDE_DIR and OBS_IMPORT_LIBRARY.")
  endif()
  add_library(gamepad_overlay_libobs UNKNOWN IMPORTED)
  set_target_properties(gamepad_overlay_libobs PROPERTIES
    IMPORTED_LOCATION "${OBS_IMPORT_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${OBS_INCLUDE_DIR}"
  )
  set(libobs_target gamepad_overlay_libobs)
else()
  find_package(libobs CONFIG REQUIRED)
  set(libobs_target OBS::libobs)
endif()

include(FetchContent)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
foreach(feature VIDEO AUDIO RENDER GPU CAMERA DIALOG HAPTIC SENSOR TRAY)
  set(SDL_${feature} OFF CACHE BOOL "" FORCE)
endforeach()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
FetchContent_Declare(SDL3
  URL https://codeload.github.com/libsdl-org/SDL/zip/refs/tags/release-3.2.28
  URL_HASH SHA256=a221b497324a2e6fe0543f55fde00e241f3e3f500e4a75c01d441a117911b89d)
FetchContent_MakeAvailable(SDL3)
install(FILES "${sdl3_SOURCE_DIR}/LICENSE.txt" DESTINATION data/obs-plugins/gamepad-overlay RENAME SDL-LICENSE.txt)

add_library(gamepad-overlay MODULE src/plugin.cpp src/update-check.cpp src/media.cpp src/twitch.cpp)
target_compile_features(gamepad-overlay PRIVATE cxx_std_17)
target_compile_definitions(gamepad-overlay PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
  GAMEPAD_OVERLAY_VERSION="${PROJECT_VERSION}${GAMEPAD_OVERLAY_PRERELEASE}" GAMEPAD_OVERLAY_VERSION_W=L"${PROJECT_VERSION}${GAMEPAD_OVERLAY_PRERELEASE}")
if(MSVC)
  set_property(TARGET gamepad-overlay PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_compile_options(gamepad-overlay PRIVATE /utf-8)
endif()
target_link_libraries(gamepad-overlay PRIVATE SDL3::SDL3-static ${libobs_target} gdiplus xinput winhttp advapi32 shell32 windowsapp shlwapi comdlg32 ws2_32 bcrypt crypt32)

# Developer checks are opt-in and never installed with the plugin.
foreach(check studio-check layout-check)
  add_executable(${check} EXCLUDE_FROM_ALL tools/${check}.cpp src/media.cpp src/twitch.cpp)
  target_compile_features(${check} PRIVATE cxx_std_17)
  target_compile_definitions(${check} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(${check} PRIVATE $<TARGET_PROPERTY:gamepad-overlay,LINK_LIBRARIES>)
  if(MSVC)
    target_compile_options(${check} PRIVATE /utf-8)
  endif()
endforeach()
# Optional portable companion for the gaming PC. No OBS runtime required.
add_executable(gamepad-sender WIN32 src/sender.cpp)
target_compile_features(gamepad-sender PRIVATE cxx_std_17)
target_compile_definitions(gamepad-sender PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
target_link_libraries(gamepad-sender PRIVATE SDL3::SDL3-static xinput ws2_32 bcrypt crypt32 advapi32 user32 gdi32)
if(MSVC)
  set_property(TARGET gamepad-sender PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_compile_options(gamepad-sender PRIVATE /utf-8)
endif()

install(TARGETS gamepad-overlay RUNTIME DESTINATION obs-plugins/64bit
        LIBRARY DESTINATION obs-plugins/64bit)
install(DIRECTORY data/ DESTINATION data)
install(FILES LICENSE DESTINATION data/obs-plugins/gamepad-overlay RENAME LICENSE.txt)
install(FILES NOTICE.txt DESTINATION data/obs-plugins/gamepad-overlay)


