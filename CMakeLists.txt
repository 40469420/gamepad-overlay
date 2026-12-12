cmake_minimum_required(VERSION 3.24)
project(gamepad-overlay VERSION 1.0.0 LANGUAGES CXX)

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

add_library(gamepad-overlay MODULE src/plugin.cpp src/update-check.cpp src/media.cpp)
target_compile_features(gamepad-overlay PRIVATE cxx_std_17)
target_compile_definitions(gamepad-overlay PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
  GAMEPAD_OVERLAY_VERSION="${PROJECT_VERSION}" GAMEPAD_OVERLAY_VERSION_W=L"${PROJECT_VERSION}")
if(MSVC)
  target_compile_options(gamepad-overlay PRIVATE /utf-8)
endif()
target_link_libraries(gamepad-overlay PRIVATE ${libobs_target} gdiplus xinput winhttp shell32 windowsapp shlwapi comdlg32)
install(TARGETS gamepad-overlay RUNTIME DESTINATION obs-plugins/64bit
        LIBRARY DESTINATION obs-plugins/64bit)
install(DIRECTORY data/ DESTINATION data)


