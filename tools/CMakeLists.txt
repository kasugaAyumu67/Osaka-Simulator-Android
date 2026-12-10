add_executable(bin_extractor
    bin_extractor/main.cpp
)

target_link_libraries(bin_extractor
    PRIVATE
        osaka_assets
        osaka_warnings
)

add_executable(hgm_inspect
    hgm_inspect/main.cpp
)

target_link_libraries(hgm_inspect
    PRIVATE
        osaka_assets
        osaka_hg
        osaka_warnings
)

add_executable(hg_viewer
    hg_viewer/main.cpp
)

if(WIN32 AND TARGET SDL2::SDL2main)
    target_link_libraries(hg_viewer PRIVATE SDL2::SDL2main)
endif()

target_link_libraries(hg_viewer
    PRIVATE
        osaka_render
        osaka_warnings
)

add_executable(sound_test
    sound_test/main.cpp
)

target_link_libraries(sound_test
    PRIVATE
        osaka_audio
        osaka_warnings
)
