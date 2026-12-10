add_test(
    NAME osaka_sim_version
    COMMAND $<TARGET_FILE:osaka-sim> --version
)
set_tests_properties(osaka_sim_version PROPERTIES
    PASS_REGULAR_EXPRESSION "osaka-sim [0-9]+\\.[0-9]+\\.[0-9]+"
)

add_executable(test_bin_archive
    test_bin_archive.cpp
)

target_link_libraries(test_bin_archive
    PRIVATE
        osaka_assets
        osaka_warnings
)

add_test(
    NAME bin_archive_unit
    COMMAND $<TARGET_FILE:test_bin_archive>
)

add_executable(test_hg_loader
    test_hg_loader.cpp
)

target_link_libraries(test_hg_loader
    PRIVATE
        osaka_assets
        osaka_hg
        osaka_warnings
)

add_test(
    NAME hg_loader_unit
    COMMAND $<TARGET_FILE:test_hg_loader>
)

add_executable(test_render
    test_render.cpp
)

target_link_libraries(test_render
    PRIVATE
        osaka_render
        osaka_warnings
)

add_test(
    NAME render_unit
    COMMAND $<TARGET_FILE:test_render>
)

add_executable(test_platform
    test_platform.cpp
)

target_link_libraries(test_platform
    PRIVATE
        osaka_platform
        osaka_warnings
)

add_test(
    NAME platform_unit
    COMMAND $<TARGET_FILE:test_platform>
)

add_executable(test_audio
    test_audio.cpp
)

target_link_libraries(test_audio
    PRIVATE
        osaka_audio
        osaka_warnings
)

add_test(
    NAME audio_unit
    COMMAND $<TARGET_FILE:test_audio>
)

add_executable(test_engine_ui
    test_engine_ui.cpp
)

target_link_libraries(test_engine_ui
    PRIVATE
        osaka_audio
        osaka_engine
        osaka_ui
        osaka_warnings
)

add_test(
    NAME engine_ui_unit
    COMMAND $<TARGET_FILE:test_engine_ui>
)

add_executable(test_game
    test_game.cpp
)

target_link_libraries(test_game
    PRIVATE
        osaka_audio
        osaka_engine
        osaka_game
        osaka_platform
        osaka_render
        osaka_warnings
)

add_test(
    NAME game_unit
    COMMAND $<TARGET_FILE:test_game>
)

set(OSAKA_ORIG_DATA_DIR "${CMAKE_SOURCE_DIR}/Osaka Simulator FINAL")
if(EXISTS "${OSAKA_ORIG_DATA_DIR}/model/model00.bin")
    add_test(
        NAME bin_archive_validate_all_17
        COMMAND $<TARGET_FILE:test_bin_archive> --data-dir "${OSAKA_ORIG_DATA_DIR}"
    )

    add_test(
        NAME hg_loader_validate_all_229
        COMMAND $<TARGET_FILE:test_hg_loader> --data-dir "${OSAKA_ORIG_DATA_DIR}"
    )

    add_test(
        NAME render_validate_tga_and_skinning
        COMMAND $<TARGET_FILE:test_render> --data-dir "${OSAKA_ORIG_DATA_DIR}"
    )

    add_test(
        NAME platform_validate_cfg_dat_clipper
        COMMAND $<TARGET_FILE:test_platform>
            --data-dir "${OSAKA_ORIG_DATA_DIR}"
            --tmp-dir "${CMAKE_BINARY_DIR}/test_platform_tmp"
    )

    add_test(
        NAME audio_validate_all_25_wavs
        COMMAND $<TARGET_FILE:test_audio> --data-dir "${OSAKA_ORIG_DATA_DIR}"
    )

    add_test(
        NAME engine_ui_validate_cloth_camera_ui
        COMMAND $<TARGET_FILE:test_engine_ui> --data-dir "${OSAKA_ORIG_DATA_DIR}"
    )

    add_test(
        NAME game_validate_full_loop
        COMMAND $<TARGET_FILE:test_game>
            --data-dir "${OSAKA_ORIG_DATA_DIR}"
            --tmp-dir "${CMAKE_BINARY_DIR}/test_game_tmp"
    )

    if(TARGET sound_test)
        add_test(
            NAME sound_test_list
            COMMAND $<TARGET_FILE:sound_test> --list
        )
        set_tests_properties(sound_test_list PROPERTIES
            PASS_REGULAR_EXPRESSION "Audio Catalog \\(25 entries\\)"
        )
    endif()

    if(TARGET bin_extractor)
        add_test(
            NAME bin_extractor_list
            COMMAND $<TARGET_FILE:bin_extractor> --list
        )
        set_tests_properties(bin_extractor_list PROPERTIES
            PASS_REGULAR_EXPRESSION "Listed 509 entries \\(49067651 bytes\\) across 17 archive\\(s\\)\\."
        )

        add_test(
            NAME bin_extractor_refuses_data_dir_write
            COMMAND $<TARGET_FILE:bin_extractor> --data-dir "${OSAKA_ORIG_DATA_DIR}" --out-dir "${OSAKA_ORIG_DATA_DIR}/sub"
        )
        set_tests_properties(bin_extractor_refuses_data_dir_write PROPERTIES
            WILL_FAIL TRUE
        )
    endif()

    if(TARGET hgm_inspect)
        add_test(
            NAME hgm_inspect_export_osaka
            COMMAND $<TARGET_FILE:hgm_inspect>
                --data-dir "${OSAKA_ORIG_DATA_DIR}"
                --archive model04
                --entry model/osaka/osaka.hgm
                --export-obj "${CMAKE_BINARY_DIR}/test_exports/osaka.obj"
                --export-gltf "${CMAKE_BINARY_DIR}/test_exports/osaka.gltf"
        )
        set_tests_properties(hgm_inspect_export_osaka PROPERTIES
            PASS_REGULAR_EXPRESSION "Exported glTF 2\\.0"
        )

        add_test(
            NAME hgm_inspect_refuses_data_dir_write
            COMMAND $<TARGET_FILE:hgm_inspect>
                --data-dir "${OSAKA_ORIG_DATA_DIR}"
                --archive model04
                --entry OSAKA
                --export-obj "${OSAKA_ORIG_DATA_DIR}/bad.obj"
        )
        set_tests_properties(hgm_inspect_refuses_data_dir_write PROPERTIES
            WILL_FAIL TRUE
        )
    endif()
endif()
