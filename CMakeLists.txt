cmake_minimum_required(VERSION 3.16)

project(OsakaSimulatorRecomp
    VERSION 1.0.0
    DESCRIPTION "Native Linux/Windows port of Osaka Simulator (tsu_han.exe)"
    LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(OSAKA_BUILD_TOOLS "Build auxiliary inspection/extraction tools" ON)
option(OSAKA_BUILD_TESTS "Build automated tests" ON)
option(OSAKA_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer (GCC/Clang)" OFF)

if(ANDROID)
    # Android: SDL2 is compiled from source (CI clones it into android/third_party/SDL).
    if(NOT OSAKA_SDL2_SOURCE_DIR)
        message(FATAL_ERROR "Android build needs -DOSAKA_SDL2_SOURCE_DIR=<SDL2 source tree>")
    endif()
    set(SDL_SHARED ON CACHE BOOL "" FORCE)
    set(SDL_STATIC OFF CACHE BOOL "" FORCE)
    add_subdirectory(${OSAKA_SDL2_SOURCE_DIR} ${CMAKE_BINARY_DIR}/sdl2)
    set(SDL2_INCLUDE_DIRS ${OSAKA_SDL2_SOURCE_DIR}/include)
    set(SDL2_LIBRARIES SDL2)
    # OpenGL ES 3.0 comes from the NDK's libGLESv3 instead of desktop OpenGL.
    set(OSAKA_GL_LIBS GLESv3)
else()
    find_package(SDL2 REQUIRED)
    find_package(OpenGL REQUIRED)
    set(OSAKA_GL_LIBS OpenGL::GL)
endif()

add_library(osaka_warnings INTERFACE)
if(MSVC)
    target_compile_options(osaka_warnings INTERFACE /W4 /permissive-)
else()
    target_compile_options(osaka_warnings INTERFACE -Wall -Wextra -Wpedantic)
    if(OSAKA_ENABLE_SANITIZERS)
        target_compile_options(osaka_warnings INTERFACE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(osaka_warnings INTERFACE -fsanitize=address,undefined)
    endif()
endif()

add_library(osaka_assets STATIC
    src/assets/bin_manifest.cpp
    src/assets/bin_archive.cpp
)

target_include_directories(osaka_assets
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(osaka_assets
    PRIVATE
        osaka_warnings
)

add_library(osaka_hg STATIC
    src/hg/hg_loader.cpp
)

target_include_directories(osaka_hg
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(osaka_hg
    PRIVATE
        osaka_warnings
)

add_library(osaka_render STATIC
    src/render/gl_loader.cpp
    src/render/tga_loader.cpp
    src/render/hg_shaders.cpp
    src/render/hg_renderer.cpp
)

target_include_directories(osaka_render
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

if(TARGET SDL2::SDL2)
    target_link_libraries(osaka_render PUBLIC SDL2::SDL2)
else()
    target_include_directories(osaka_render PUBLIC ${SDL2_INCLUDE_DIRS})
    target_link_libraries(osaka_render PUBLIC ${SDL2_LIBRARIES})
endif()

target_link_libraries(osaka_render
    PUBLIC
        osaka_assets
        osaka_hg
        ${OSAKA_GL_LIBS}
    PRIVATE
        osaka_warnings
)

add_library(osaka_platform STATIC
    src/platform/config.cpp
    src/platform/save_data.cpp
    src/platform/clock.cpp
    src/platform/input.cpp
    src/platform/clipper.cpp
    src/platform/window.cpp
)

target_include_directories(osaka_platform
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

if(TARGET SDL2::SDL2)
    target_link_libraries(osaka_platform PUBLIC SDL2::SDL2)
else()
    target_include_directories(osaka_platform PUBLIC ${SDL2_INCLUDE_DIRS})
    target_link_libraries(osaka_platform PUBLIC ${SDL2_LIBRARIES})
endif()

target_link_libraries(osaka_platform
    PUBLIC
        osaka_assets
    PRIVATE
        osaka_warnings
)

add_library(osaka_audio STATIC
    src/audio/wav_decoder.cpp
    src/audio/sound_manager.cpp
)

target_include_directories(osaka_audio
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

if(TARGET SDL2::SDL2)
    target_link_libraries(osaka_audio PUBLIC SDL2::SDL2)
else()
    target_include_directories(osaka_audio PUBLIC ${SDL2_INCLUDE_DIRS})
    target_link_libraries(osaka_audio PUBLIC ${SDL2_LIBRARIES})
endif()

target_link_libraries(osaka_audio
    PUBLIC
        osaka_assets
        osaka_platform
    PRIVATE
        osaka_warnings
)

add_library(osaka_engine STATIC
    src/engine/cloth_dynamics.cpp
    src/engine/camera.cpp
    src/engine/raycast.cpp
)

target_include_directories(osaka_engine
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(osaka_engine
    PUBLIC
        osaka_hg
        osaka_platform
        osaka_render
    PRIVATE
        osaka_warnings
)

add_library(osaka_ui STATIC
    src/ui/bitmap_font.cpp
    src/ui/config_menu.cpp
    src/ui/config_menu_en.cpp
    src/ui/debug_badge.cpp
    src/ui/debug_panel.cpp
    src/ui/screen_saver.cpp
)

target_include_directories(osaka_ui
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(osaka_ui
    PUBLIC
        osaka_assets
        osaka_audio
        osaka_engine
        osaka_hg
        osaka_platform
        osaka_render
    PRIVATE
        osaka_warnings
)

add_library(osaka_game STATIC
    src/game/item_catalog.cpp
    src/game/osaka_fsm.cpp
    src/game/room_props.cpp
    src/game/tsuhan_tv.cpp
    src/game/ending_sequence.cpp
)

target_include_directories(osaka_game
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(osaka_game
    PUBLIC
        osaka_assets
        osaka_audio
        osaka_engine
        osaka_hg
        osaka_platform
        osaka_render
        osaka_ui
    PRIVATE
        osaka_warnings
)

if(ANDROID)
    # Android loads the app as libmain.so through SDLActivity.
    add_library(osaka-sim SHARED src/main.cpp)
    set_target_properties(osaka-sim PROPERTIES OUTPUT_NAME main)
else()
    add_executable(osaka-sim
        src/main.cpp
    )
endif()

if(WIN32 AND TARGET SDL2::SDL2main)
    target_link_libraries(osaka-sim PRIVATE SDL2::SDL2main)
endif()

target_link_libraries(osaka-sim
    PRIVATE
        osaka_audio
        osaka_engine
        osaka_game
        osaka_platform
        osaka_render
        osaka_ui
        osaka_warnings
)

if(OSAKA_BUILD_TOOLS AND NOT ANDROID)
    add_subdirectory(tools)
endif()

if(OSAKA_BUILD_TESTS AND NOT ANDROID)
    enable_testing()
    add_subdirectory(tests)
endif()

if(ANDROID)
    return()
endif()

# Portable packaging (never bundles proprietary assets from "Osaka Simulator FINAL/").
include(GNUInstallDirs)
install(TARGETS osaka-sim
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(FILES README.md
    DESTINATION .
)
install(DIRECTORY docs
    DESTINATION .
)

set(CPACK_PACKAGE_NAME "OsakaSimulatorRecomp")
set(CPACK_PACKAGE_VENDOR "OsakaSimulatorRecomp")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Native Linux/Windows port of Osaka Simulator (bring your own original game assets)")
if(WIN32)
    set(CPACK_GENERATOR "ZIP")
else()
    set(CPACK_GENERATOR "TGZ")
endif()
include(CPack)
