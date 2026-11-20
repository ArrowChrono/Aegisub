add_library(aegisub_gacui_host STATIC
    runtime_host.cpp
    localization.cpp
    ui_services.cpp
    row_clipboard.cpp
    paste_over_dialog.cpp
    subtitle_document.cpp
    subtitle_document_recombine.cpp
    subtitle_document_direct_timing.cpp
    editor_window_direct_timing.cpp
    subtitle_document_visual_edit.cpp
    subtitle_document_motion_track.cpp
    discord_presence_session.cpp
    periodic_autosave.cpp
    save_every_change.cpp
    staged_subtitle_write.cpp
    external_file_changes.cpp
    subtitle_document_automation.cpp
    automation_manager_dialog.cpp
    automation_parameter_dialog.cpp
    automation_session.cpp
    subtitle_document_export.cpp
    subtitle_export.cpp
    export_dialog.cpp
    subtitle_document_selection.cpp
    ../../subtitle_matcher.cpp
    preferences_dialog.cpp
    preferences_options.cpp
    theme_palette.cpp
    preferences_placeholders.cpp
    spell_checker_dialog.cpp
    subtitle_document_spell_check.cpp
    ../../spellchecker.cpp
    ../../thesaurus.cpp
    translation_assistant_dialog.cpp
    subtitle_document_translation.cpp
    select_lines_dialog.cpp
    karaoke_copier_dialog.cpp
    subtitle_document_karaoke_copier.cpp
    timing_processor_dialog.cpp
    subtitle_document_timing_processor.cpp
    styling_assistant_dialog.cpp
    subtitle_document_styling.cpp
    search_replace_dialog.cpp
    search_results_dialog.cpp
    subtitle_document_search_replace.cpp
    ../../subtitle_match_report.cpp
    subtitle_loader.cpp
    secondary_subtitle_loader.cpp
    directory_changes.cpp
    subtitle_grid.cpp
    subtitle_grid_metrics.cpp
    ../../grid_core/subtitle_grid_columns.cpp
    editor_window.cpp
    editor_panel.cpp
    editor_text_drag.cpp
    ass_syntax_style.cpp
    color_picker_dialog.cpp
    font_picker_dialog.cpp
    font_family_input.cpp
    style_editor_dialog.cpp
    style_manager_dialog.cpp
    subtitle_document_style_manager.cpp
    subtitle_document_attachments.cpp
    attachment_manager_dialog.cpp
    subtitle_document_resample.cpp
    resample_dialog.cpp
    timing_text_input.cpp
    shift_times_dialog.cpp
    subtitle_document_shift_times.cpp
    ../../charset_detect.cpp
    single_choice_dialog.cpp
    autosave_recovery_dialog.cpp
    text_import_options_dialog.cpp
    subtitle_properties_dialog.cpp
    keyboard_shortcuts.cpp
    native_bitmaps.cpp
    progress_dialog.cpp
    scenechange_progress_dialog.cpp
    font_check.cpp
    font_collector_dialog.cpp
    font_usage_inventory_dialog.cpp
    font_portability_audit_dialog.cpp
    subtitle_document_font_audit.cpp
    video_session.cpp
    audio_session.cpp
    audio_content.cpp
    audio_window.cpp
    audio_panel.cpp
    audio_waveform.cpp
    audio_spectrum_options.cpp
    ../../audio_player.cpp
)
add_library(aegisub_gacui_common_widgets_layout OBJECT numeric_spinner.cpp)
target_link_libraries(aegisub_gacui_common_widgets_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_common_widgets_layout
    resources/integer_spinner.xml AegisubIntegerSpinner)
aegisub_add_gacui_resource(aegisub_gacui_common_widgets_layout
    resources/color_swatch.xml AegisubColorSwatch)
aegisub_add_gacui_resource(aegisub_gacui_common_widgets_layout
    resources/toolbar_icon.xml AegisubToolbarIcon)
aegisub_add_gacui_resource(aegisub_gacui_common_widgets_layout
    resources/wrapping_label.xml AegisubWrappingLabel)
aegisub_add_gacui_resource(aegisub_gacui_common_widgets_layout
    resources/ass_calltip.xml AegisubAssCalltip)
target_compile_options(aegisub_gacui_common_widgets_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_common_widgets_layout PROPERTIES
    CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_common_widgets_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_common_widgets_layout>)

add_library(aegisub_gacui_editor_panel_layout OBJECT)
target_link_libraries(aegisub_gacui_editor_panel_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_editor_panel_layout
    resources/editor_panel.xml AegisubEditorPanel DEPENDENCIES AegisubIntegerSpinner)
target_compile_options(aegisub_gacui_editor_panel_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_editor_panel_layout PROPERTIES
    CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_editor_panel_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_editor_panel_layout>)

add_library(aegisub_gacui_commands_bar_layout OBJECT)
target_link_libraries(aegisub_gacui_commands_bar_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_commands_bar_layout
    resources/commands_bar.xml AegisubCommandsBar DEPENDENCIES AegisubWrappingLabel)
target_compile_options(aegisub_gacui_commands_bar_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_commands_bar_layout PROPERTIES
    CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_commands_bar_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_commands_bar_layout>)

add_library(aegisub_gacui_paste_over_layout OBJECT)
target_link_libraries(aegisub_gacui_paste_over_layout PUBLIC aegisub_gacui_runtime)

aegisub_add_gacui_resource(aegisub_gacui_paste_over_layout
    resources/paste_over.xml AegisubPasteOver)

target_compile_options(aegisub_gacui_paste_over_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_paste_over_layout PROPERTIES
    CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)

target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_paste_over_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_paste_over_layout>)

add_library(aegisub_gacui_progress_layout OBJECT)
target_link_libraries(aegisub_gacui_progress_layout PUBLIC aegisub_gacui_runtime)

aegisub_add_gacui_resource(aegisub_gacui_progress_layout
    resources/progress.xml AegisubProgress)

target_compile_options(aegisub_gacui_progress_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_progress_layout PROPERTIES
    CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)

target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_progress_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_progress_layout>)

add_library(aegisub_gacui_grid_row_layout OBJECT)
target_link_libraries(aegisub_gacui_grid_row_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_grid_row_layout
    resources/subtitle_grid_row.xml AegisubSubtitleGridRow)
target_compile_options(aegisub_gacui_grid_row_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_grid_row_layout PROPERTIES
    CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PRIVATE aegisub_gacui_grid_row_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_grid_row_layout>)

add_library(aegisub_gacui_collector_layout OBJECT)
target_link_libraries(aegisub_gacui_collector_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_collector_layout resources/font_collector.xml AegisubFontCollector)
target_compile_options(aegisub_gacui_collector_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_collector_layout PROPERTIES CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_collector_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_collector_layout>)

add_library(aegisub_gacui_font_usage_inventory_layout OBJECT)
target_link_libraries(aegisub_gacui_font_usage_inventory_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_font_usage_inventory_layout resources/font_usage_inventory.xml AegisubFontUsageInventory)
target_compile_options(aegisub_gacui_font_usage_inventory_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_font_usage_inventory_layout PROPERTIES CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_font_usage_inventory_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_font_usage_inventory_layout>)

add_library(aegisub_gacui_scenechange_progress_layout OBJECT)
target_link_libraries(aegisub_gacui_scenechange_progress_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_scenechange_progress_layout
    resources/scenechange_progress.xml AegisubSceneChangeProgress)
target_compile_options(aegisub_gacui_scenechange_progress_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_scenechange_progress_layout PROPERTIES
    CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_scenechange_progress_layout)
target_sources(aegisub_gacui_host INTERFACE
    $<TARGET_OBJECTS:aegisub_gacui_scenechange_progress_layout>)
target_compile_features(aegisub_gacui_host PUBLIC cxx_std_20)
target_compile_options(aegisub_gacui_host PRIVATE /W4 /utf-8)
target_include_directories(aegisub_gacui_host PRIVATE "${PROJECT_BINARY_DIR}/src")
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_app_runtime aegisub_gacui_runtime)
target_link_libraries(aegisub_gacui_host PRIVATE Boost::locale ICU::uc)
if(WITH_DISCORD_PRESENCE)
    target_link_libraries(aegisub_gacui_host PUBLIC aegisub_discord_presence)
    target_compile_definitions(aegisub_gacui_host PUBLIC WITH_DISCORD_PRESENCE=1)
endif()
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_audio_content aegisub_bitmaps)
if(TARGET aegisub_audio_xaudio2)
    target_link_libraries(aegisub_gacui_host PUBLIC aegisub_audio_xaudio2)
endif()

add_library(aegisub_gacui_choice_layout OBJECT)
target_link_libraries(aegisub_gacui_choice_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_choice_layout
    resources/single_choice.xml AegisubSingleChoice)
target_compile_options(aegisub_gacui_choice_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_choice_layout PROPERTIES
    CXX_CLANG_TIDY ""
    CXX_EXTENSIONS OFF
    UNITY_BUILD OFF
)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_choice_layout)
target_sources(aegisub_gacui_host INTERFACE
    $<TARGET_OBJECTS:aegisub_gacui_choice_layout>)

add_library(aegisub_gacui_autosave_recovery_layout OBJECT)
target_link_libraries(aegisub_gacui_autosave_recovery_layout PUBLIC aegisub_gacui_runtime)

aegisub_add_gacui_resource(aegisub_gacui_autosave_recovery_layout
    resources/autosave_recovery.xml AegisubAutosaveRecovery)
target_compile_options(aegisub_gacui_autosave_recovery_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_autosave_recovery_layout PROPERTIES
    CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)

target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_autosave_recovery_layout)
target_sources(aegisub_gacui_host INTERFACE
    $<TARGET_OBJECTS:aegisub_gacui_autosave_recovery_layout>)

add_library(aegisub_gacui_properties_layout OBJECT)
target_link_libraries(aegisub_gacui_properties_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_properties_layout
    resources/subtitle_properties.xml AegisubSubtitleProperties)
target_compile_options(aegisub_gacui_properties_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_properties_layout PROPERTIES CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_properties_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_properties_layout>)

add_library(aegisub_gacui_color_layout OBJECT)
target_link_libraries(aegisub_gacui_color_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_color_layout
    resources/color_picker.xml AegisubColorPicker)
target_compile_options(aegisub_gacui_color_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_color_layout PROPERTIES
    CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_color_layout)
target_sources(aegisub_gacui_host INTERFACE
    $<TARGET_OBJECTS:aegisub_gacui_color_layout>)

if(WITH_TRANSLATION)
    find_package(Gettext REQUIRED)
    file(STRINGS "${PROJECT_SOURCE_DIR}/po/LINGUAS" _gacui_linguas)
    string(REPLACE " " ";" _gacui_linguas "${_gacui_linguas}")
    set(_gacui_catalogs)
    foreach(_language IN LISTS _gacui_linguas)
        set(_catalog "${PROJECT_BINARY_DIR}/gacui-locales/${_language}/LC_MESSAGES/aegisub.mo")
        add_custom_command(OUTPUT "${_catalog}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${PROJECT_BINARY_DIR}/gacui-locales/${_language}/LC_MESSAGES"
            COMMAND "${GETTEXT_MSGFMT_EXECUTABLE}" --check-format -o "${_catalog}.tmp" "${PROJECT_SOURCE_DIR}/po/${_language}.po"
            COMMAND ${CMAKE_COMMAND} -E rename "${_catalog}.tmp" "${_catalog}"
            DEPENDS "${PROJECT_SOURCE_DIR}/po/${_language}.po"
            VERBATIM)
        list(APPEND _gacui_catalogs "${_catalog}")
    endforeach()
    add_custom_target(aegisub_gacui_catalogs DEPENDS ${_gacui_catalogs})
else()
    add_custom_target(aegisub_gacui_catalogs
        COMMAND ${CMAKE_COMMAND} -E make_directory "${PROJECT_BINARY_DIR}/gacui-locales")
endif()

# Several executables can share a runtime directory. Resolve their paths at
# generate time and let a single build target stage each destination once.
set(_staging_script "${CMAKE_CURRENT_BINARY_DIR}/stage-gacui-catalogs-$<CONFIG>.cmake")
string(CONFIGURE [=[
set(runtime_dirs "$<TARGET_GENEX_EVAL:aegisub_gacui_staged_catalogs,$<TARGET_PROPERTY:aegisub_gacui_staged_catalogs,AEGISUB_GACUI_CATALOG_RUNTIME_DIRS>>")
list(REMOVE_DUPLICATES runtime_dirs)
set(languages "@_gacui_linguas@")
foreach(runtime_dir IN LISTS runtime_dirs)
    set(locale_dir "${runtime_dir}/locale")
    file(MAKE_DIRECTORY "${locale_dir}")
    foreach(language IN LISTS languages)
        set(catalog "${language}/LC_MESSAGES/aegisub.mo")
        # Refresh by content even when the catalog timestamps match.
        configure_file("@PROJECT_BINARY_DIR@/gacui-locales/${catalog}" "${locale_dir}/${catalog}" COPYONLY)
    endforeach()
endforeach()
]=] _staging_content @ONLY)
file(GENERATE OUTPUT "${_staging_script}" CONTENT "${_staging_content}")
add_custom_target(aegisub_gacui_staged_catalogs
    COMMAND ${CMAKE_COMMAND} -P "${_staging_script}"
    DEPENDS aegisub_gacui_catalogs
    COMMENT "Staging GacUI catalogs"
    VERBATIM)

function(aegisub_stage_gacui_catalogs target)
    set_property(TARGET aegisub_gacui_staged_catalogs APPEND PROPERTY
        AEGISUB_GACUI_CATALOG_RUNTIME_DIRS "$<TARGET_FILE_DIR:${target}>")
    add_dependencies(${target} aegisub_gacui_staged_catalogs)
endfunction()

add_executable(AegisubGac WIN32 main.cpp main_entry.cpp)
target_compile_features(AegisubGac PRIVATE cxx_std_20)
target_compile_options(AegisubGac PRIVATE /W4 /utf-8)
target_link_libraries(AegisubGac PRIVATE aegisub_gacui_host)
target_link_libraries(AegisubGac PRIVATE aegisub_standalone_cli shell32)
if(AEGISUB_GACUI_AUTOMATION_TRIAL)
    target_include_directories(AegisubGac PRIVATE "${PROJECT_SOURCE_DIR}/tests/smoke")
    target_compile_definitions(AegisubGac PRIVATE AEGISUB_GACUI_ENTRY_AUTOMATION=1)
endif()
aegisub_stage_libass_runtime(AegisubGac)
aegisub_stage_gacui_catalogs(AegisubGac)
aegisub_stage_xaudio2_runtime(AegisubGac)
set_target_properties(AegisubGac PROPERTIES
    CXX_EXTENSIONS OFF
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}"
)

# Keep graphics devices out of aegisub_core. Reuse the wx renderer in a shared
# GL/D3D texture, then let GacUI present the video with the rest of the window.
find_package(OpenGL REQUIRED)
add_library(aegisub_gacui_gl_surface STATIC composited_gl_surface.cpp)
target_compile_features(aegisub_gacui_gl_surface PUBLIC cxx_std_20)
target_compile_definitions(aegisub_gacui_gl_surface PRIVATE CMAKE_BUILD)
target_compile_options(aegisub_gacui_gl_surface PRIVATE /W4 /utf-8)
target_include_directories(aegisub_gacui_gl_surface PRIVATE "${PROJECT_BINARY_DIR}/src")
target_link_libraries(aegisub_gacui_gl_surface PUBLIC aegisub_core aegisub_gacui_runtime OpenGL::GL d3d11 dxgi d2d1)

add_library(aegisub_gacui_style_layout OBJECT)
target_link_libraries(aegisub_gacui_style_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_style_layout
    resources/style_editor.xml AegisubStyleEditor DEPENDENCIES AegisubIntegerSpinner AegisubColorSwatch AegisubWrappingLabel)
target_compile_options(aegisub_gacui_style_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_style_layout PROPERTIES
    CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_style_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_style_layout>)


add_library(aegisub_gacui_font_layout OBJECT)
target_link_libraries(aegisub_gacui_font_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_font_layout resources/font_picker.xml AegisubFontPicker DEPENDENCIES AegisubIntegerSpinner)
target_compile_options(aegisub_gacui_font_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_font_layout PROPERTIES CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_font_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_font_layout>)


add_library(aegisub_gacui_audio_panel_layout OBJECT)
target_link_libraries(aegisub_gacui_audio_panel_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_audio_panel_layout
    resources/audio_panel.xml AegisubAudioPanel DEPENDENCIES AegisubToolbarIcon)
target_compile_options(aegisub_gacui_audio_panel_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_audio_panel_layout PROPERTIES
    CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_audio_panel_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_audio_panel_layout>)

add_library(aegisub_gacui_video_panel_layout OBJECT)
target_link_libraries(aegisub_gacui_video_panel_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_video_panel_layout
    resources/video_panel.xml AegisubVideoPanel DEPENDENCIES AegisubToolbarIcon)
target_compile_options(aegisub_gacui_video_panel_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_video_panel_layout PROPERTIES
    CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)

add_library(aegisub_gacui_workspace_layout OBJECT)
target_link_libraries(aegisub_gacui_workspace_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_workspace_layout
    resources/workspace.xml AegisubWorkspace DEPENDENCIES AegisubToolbarIcon)
target_compile_options(aegisub_gacui_workspace_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_workspace_layout PROPERTIES
    CXX_CLANG_TIDY ""
    CXX_EXTENSIONS OFF
    UNITY_BUILD OFF
)

add_library(aegisub_gacui_jump_layout OBJECT)
target_link_libraries(aegisub_gacui_jump_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_jump_layout
    resources/video_jump.xml AegisubVideoJump)
target_compile_options(aegisub_gacui_jump_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_jump_layout PROPERTIES
    CXX_CLANG_TIDY ""
    CXX_EXTENSIONS OFF
    UNITY_BUILD OFF
)

add_library(aegisub_gacui_video_surface STATIC
    video_jump_dialog.cpp
    composited_video_surface.cpp
    video_measure.cpp
    video_motion_track.cpp
    video_window_motion_track.cpp
    motion_track_dialog.cpp
    video_visual_tools.cpp
    video_visual_tools_motion_track.cpp
    ../../gl_wrap.cpp
    ../../video_overlay_draw_context_opengl.cpp
    ../../video_overlay_text_win.cpp
    video_color_zoom.cpp
    video_window.cpp
    video_panel.cpp
    video_slider_keyframes.cpp
    video_window_timing_files.cpp
    video_window_dummy.cpp
    dummy_video_dialog.cpp
    video_aspect_dialog.cpp
    video_window_aspect.cpp
    video_details_dialog.cpp
    workspace_window.cpp
    native_file_drop.cpp
    workspace_input.cpp
    workspace_secondary_subtitles.cpp
    secondary_subtitle_view.cpp
    secondary_subtitle_watch.cpp
    workspace_video_properties.cpp
    workspace_layout.cpp
    workspace_media_commands.cpp
    playback_controller.cpp
    ../../video_renderer_opengl.cpp
    ../../video_renderer_opengl_tile.cpp
)
target_compile_features(aegisub_gacui_video_surface PUBLIC cxx_std_20)
target_compile_definitions(aegisub_gacui_video_surface PRIVATE CMAKE_BUILD)
target_compile_options(aegisub_gacui_video_surface PRIVATE /W4 /utf-8)
target_include_directories(aegisub_gacui_video_surface PRIVATE "${PROJECT_BINARY_DIR}/src")
target_link_libraries(aegisub_gacui_video_surface PUBLIC aegisub_gacui_host aegisub_gacui_gl_surface)
target_link_libraries(aegisub_gacui_video_surface PRIVATE aegisub_core_features)
target_link_libraries(aegisub_gacui_video_surface PRIVATE windowscodecs)
if(WITH_LIBPLACEBO AND HAVE_LIBPLACEBO)
    target_sources(aegisub_gacui_video_surface PRIVATE ../../video_renderer_placebo_gl.cpp)
endif()
target_link_libraries(aegisub_gacui_video_surface PUBLIC aegisub_gacui_workspace_layout aegisub_gacui_video_panel_layout)

add_library(aegisub_gacui_details_layout OBJECT)
target_link_libraries(aegisub_gacui_details_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_details_layout
    resources/video_details.xml AegisubVideoDetails)
target_compile_options(aegisub_gacui_details_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_details_layout PROPERTIES
    CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_video_surface PUBLIC aegisub_gacui_details_layout)
target_sources(aegisub_gacui_video_surface INTERFACE
    $<TARGET_OBJECTS:aegisub_gacui_details_layout>)
add_library(aegisub_gacui_dummy_layout OBJECT)
target_link_libraries(aegisub_gacui_dummy_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_dummy_layout
    resources/dummy_video.xml AegisubDummyVideo DEPENDENCIES AegisubIntegerSpinner AegisubColorSwatch)
target_compile_options(aegisub_gacui_dummy_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_dummy_layout PROPERTIES
    CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_video_surface PUBLIC aegisub_gacui_dummy_layout)
target_sources(aegisub_gacui_video_surface INTERFACE
    $<TARGET_OBJECTS:aegisub_gacui_dummy_layout>)
add_library(aegisub_gacui_aspect_layout OBJECT)
target_link_libraries(aegisub_gacui_aspect_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_aspect_layout resources/video_aspect.xml AegisubVideoAspect)
target_compile_options(aegisub_gacui_aspect_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_aspect_layout PROPERTIES
    CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_video_surface PUBLIC aegisub_gacui_aspect_layout)
target_sources(aegisub_gacui_video_surface INTERFACE
    $<TARGET_OBJECTS:aegisub_gacui_aspect_layout>)
target_link_libraries(aegisub_gacui_video_surface PUBLIC aegisub_gacui_jump_layout)
# The resource TU contains plugin registration only. Forward both generated
# objects to final executables so static-library dead stripping cannot omit it.
target_sources(aegisub_gacui_video_surface INTERFACE
    $<TARGET_OBJECTS:aegisub_gacui_workspace_layout>
    $<TARGET_OBJECTS:aegisub_gacui_video_panel_layout>
    $<TARGET_OBJECTS:aegisub_gacui_jump_layout>)
target_link_libraries(AegisubGac PRIVATE aegisub_gacui_video_surface)

add_library(aegisub_gacui_motion_track_layout OBJECT)
target_link_libraries(aegisub_gacui_motion_track_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_motion_track_layout
    resources/motion_track.xml AegisubMotionTrack DEPENDENCIES AegisubIntegerSpinner)
target_compile_options(aegisub_gacui_motion_track_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_motion_track_layout PROPERTIES
    CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_video_surface PUBLIC aegisub_gacui_motion_track_layout)
target_sources(aegisub_gacui_video_surface INTERFACE
    $<TARGET_OBJECTS:aegisub_gacui_motion_track_layout>)

# Only the opt-in host uses the Skia view; OFF retains the mono waveform view.
# The low-level surfaces never link back to the host that owns AudioWindow.
if(WITH_GACUI_SKIA_AUDIO)
    add_library(aegisub_gacui_audio_surface STATIC composited_audio_surface.cpp)
    target_compile_features(aegisub_gacui_audio_surface PUBLIC cxx_std_20)
    target_compile_definitions(aegisub_gacui_audio_surface PRIVATE CMAKE_BUILD)
    target_compile_options(aegisub_gacui_audio_surface PRIVATE /W4 /utf-8)
    target_include_directories(aegisub_gacui_audio_surface PRIVATE "${PROJECT_BINARY_DIR}/src")
    target_link_libraries(aegisub_gacui_audio_surface PUBLIC
        aegisub_gacui_gl_surface aegisub_skia_audio_backend)
    target_sources(aegisub_gacui_host PRIVATE audio_skia_view.cpp)
    target_compile_definitions(aegisub_gacui_host PUBLIC AEGISUB_WITH_GACUI_SKIA_AUDIO=1)
    target_link_libraries(aegisub_gacui_host PRIVATE aegisub_gacui_audio_surface aegisub_core_features)
endif()

add_executable(AegisubGacVideoProbe WIN32 video_probe_main.cpp)
target_compile_features(AegisubGacVideoProbe PRIVATE cxx_std_20)
target_compile_options(AegisubGacVideoProbe PRIVATE /W4 /utf-8)
target_link_libraries(AegisubGacVideoProbe PRIVATE aegisub_gacui_video_surface)
if(AEGISUB_GACUI_AUTOMATION_TRIAL)
    target_compile_definitions(AegisubGacVideoProbe PRIVATE AEGISUB_GACUI_VIDEO_PROBE_AUTOMATION=1)
endif()
aegisub_stage_xaudio2_runtime(AegisubGacVideoProbe)
set_target_properties(AegisubGacVideoProbe PROPERTIES
    CXX_EXTENSIONS OFF
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}"
)

add_library(aegisub_gacui_manager_layout OBJECT)
target_link_libraries(aegisub_gacui_manager_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_manager_layout resources/style_manager.xml AegisubStyleManager)
target_compile_options(aegisub_gacui_manager_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_manager_layout PROPERTIES CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_manager_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_manager_layout>)

add_library(aegisub_gacui_text_import_layout OBJECT)
target_link_libraries(aegisub_gacui_text_import_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_text_import_layout
    resources/text_import_options.xml AegisubTextImportOptions)
target_compile_options(aegisub_gacui_text_import_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_text_import_layout PROPERTIES
    CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_text_import_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_text_import_layout>)

add_library(aegisub_gacui_resample_layout OBJECT)
target_link_libraries(aegisub_gacui_resample_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_resample_layout resources/resample.xml AegisubResample DEPENDENCIES AegisubIntegerSpinner)
target_compile_options(aegisub_gacui_resample_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_resample_layout PROPERTIES CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_resample_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_resample_layout>)

add_library(aegisub_gacui_select_lines_layout OBJECT)
target_link_libraries(aegisub_gacui_select_lines_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_select_lines_layout resources/select_lines.xml AegisubSelectLines)
target_compile_options(aegisub_gacui_select_lines_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_select_lines_layout PROPERTIES CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_select_lines_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_select_lines_layout>)

add_library(aegisub_gacui_shift_layout OBJECT)
target_link_libraries(aegisub_gacui_shift_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_shift_layout resources/shift_times.xml AegisubShiftTimes)
target_compile_options(aegisub_gacui_shift_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_shift_layout PROPERTIES CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_shift_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_shift_layout>)

add_library(aegisub_gacui_translation_layout OBJECT)
target_link_libraries(aegisub_gacui_translation_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_translation_layout resources/translation_assistant.xml AegisubTranslationAssistant)
target_compile_options(aegisub_gacui_translation_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_translation_layout PROPERTIES CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_translation_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_translation_layout>)

find_package(Hunspell)
option(WITH_HUNSPELL "Enable Hunspell support" ${HUNSPELL_FOUND})
if(WITH_HUNSPELL)
    find_package(Hunspell REQUIRED)
    target_compile_definitions(aegisub_gacui_host PRIVATE WITH_HUNSPELL)
    target_link_libraries(aegisub_gacui_host PRIVATE hunspell)
    target_sources(aegisub_gacui_host PRIVATE ../../spellchecker_hunspell.cpp)
endif()
add_library(aegisub_gacui_spell_checker_layout OBJECT)
target_link_libraries(aegisub_gacui_spell_checker_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_spell_checker_layout resources/spell_checker.xml AegisubSpellChecker)
target_compile_options(aegisub_gacui_spell_checker_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_spell_checker_layout PROPERTIES CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_spell_checker_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_spell_checker_layout>)

add_library(aegisub_gacui_timing_processor_layout OBJECT)
target_link_libraries(aegisub_gacui_timing_processor_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_timing_processor_layout resources/timing_processor.xml AegisubTimingProcessor)
target_compile_options(aegisub_gacui_timing_processor_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_timing_processor_layout PROPERTIES CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_timing_processor_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_timing_processor_layout>)
add_library(aegisub_gacui_styling_layout OBJECT)
target_link_libraries(aegisub_gacui_styling_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_styling_layout resources/styling_assistant.xml AegisubStylingAssistant)
target_compile_options(aegisub_gacui_styling_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_styling_layout PROPERTIES CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_styling_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_styling_layout>)
add_library(aegisub_gacui_attachments_layout OBJECT)
target_link_libraries(aegisub_gacui_attachments_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_attachments_layout resources/attachment_manager.xml AegisubAttachmentManager)
target_compile_options(aegisub_gacui_attachments_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_attachments_layout PROPERTIES CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_attachments_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_attachments_layout>)
add_library(aegisub_gacui_search_replace_layout OBJECT)
target_link_libraries(aegisub_gacui_search_replace_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_search_replace_layout resources/search_replace.xml AegisubSearchReplace)
target_compile_options(aegisub_gacui_search_replace_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_search_replace_layout PROPERTIES CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_search_replace_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_search_replace_layout>)
add_library(aegisub_gacui_search_results_layout OBJECT)
target_link_libraries(aegisub_gacui_search_results_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_search_results_layout resources/search_results.xml AegisubSearchResults)
target_compile_options(aegisub_gacui_search_results_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_search_results_layout PROPERTIES CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_search_results_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_search_results_layout>)
add_library(aegisub_gacui_export_layout OBJECT)
target_link_libraries(aegisub_gacui_export_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_export_layout resources/export.xml AegisubExport)
target_compile_options(aegisub_gacui_export_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_export_layout PROPERTIES CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_export_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_export_layout>)

add_library(aegisub_gacui_karaoke_copier_layout OBJECT)
target_link_libraries(aegisub_gacui_karaoke_copier_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_karaoke_copier_layout resources/karaoke_copier.xml AegisubKaraokeCopier)
target_compile_options(aegisub_gacui_karaoke_copier_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_karaoke_copier_layout PROPERTIES CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_karaoke_copier_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_karaoke_copier_layout>)

add_library(aegisub_gacui_preferences_layout OBJECT)
target_link_libraries(aegisub_gacui_preferences_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_preferences_layout resources/preferences.xml AegisubPreferences DEPENDENCIES AegisubIntegerSpinner AegisubColorSwatch AegisubWrappingLabel)
target_compile_options(aegisub_gacui_preferences_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_preferences_layout PROPERTIES CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_preferences_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_preferences_layout>)

add_library(aegisub_gacui_about_layout OBJECT)
target_link_libraries(aegisub_gacui_about_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_about_layout resources/about.xml AegisubAbout)
target_compile_options(aegisub_gacui_about_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_about_layout PROPERTIES CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_sources(aegisub_gacui_host PRIVATE about_dialog.cpp about_content.cpp)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_about_layout PRIVATE aegisub_core_features)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_about_layout>)
if(LUA_WITH_LUASOCKET)
    set_property(SOURCE about_content.cpp APPEND PROPERTY COMPILE_DEFINITIONS LUA_WITH_LUASOCKET)
endif()
if(WITH_AVISYNTH AND HAVE_AVISYNTH)
    set_property(SOURCE about_content.cpp APPEND PROPERTY COMPILE_DEFINITIONS WITH_AVISYNTH)
endif()
if(WITH_PORTAUDIO)
    set_property(SOURCE about_content.cpp APPEND PROPERTY COMPILE_DEFINITIONS WITH_PORTAUDIO)
endif()

add_library(aegisub_gacui_log_layout OBJECT)
target_link_libraries(aegisub_gacui_log_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_log_layout resources/log_viewer.xml AegisubLogViewer)
target_compile_options(aegisub_gacui_log_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_log_layout PROPERTIES CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_log_layout)
target_sources(aegisub_gacui_host PRIVATE log_viewer_dialog.cpp)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_log_layout>)

add_library(aegisub_gacui_font_audit_layout OBJECT)
target_link_libraries(aegisub_gacui_font_audit_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_font_audit_layout resources/font_portability_audit.xml AegisubFontPortabilityAudit)
target_compile_options(aegisub_gacui_font_audit_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_font_audit_layout PROPERTIES CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_font_audit_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_font_audit_layout>)

add_library(aegisub_gacui_ebu_options_layout OBJECT)
target_link_libraries(aegisub_gacui_ebu_options_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_ebu_options_layout resources/ebu_export_options.xml AegisubEbuExportOptions DEPENDENCIES AegisubIntegerSpinner)
target_compile_options(aegisub_gacui_ebu_options_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_ebu_options_layout PROPERTIES CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_gacui_ebu_options_layout)
target_sources(aegisub_gacui_host PRIVATE ebu_export_options_dialog.cpp)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_ebu_options_layout>)

add_library(aegisub_gacui_align_layout OBJECT)
target_link_libraries(aegisub_gacui_align_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_align_layout
    resources/align_to_video.xml AegisubAlignToVideo DEPENDENCIES AegisubIntegerSpinner AegisubColorSwatch)
target_compile_options(aegisub_gacui_align_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_align_layout PROPERTIES
    CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_video_surface PRIVATE aegisub_gacui_align_layout)
target_sources(aegisub_gacui_video_surface PRIVATE align_to_video_dialog.cpp)
target_sources(aegisub_gacui_video_surface INTERFACE $<TARGET_OBJECTS:aegisub_gacui_align_layout>)

add_library(aegisub_gacui_automation_manager_layout OBJECT)
target_link_libraries(aegisub_gacui_automation_manager_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_automation_manager_layout
    resources/automation_manager.xml AegisubAutomationManager)
target_compile_options(aegisub_gacui_automation_manager_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_automation_manager_layout PROPERTIES
    CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PRIVATE aegisub_gacui_automation_manager_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_automation_manager_layout>)
add_library(aegisub_gacui_automation_parameter_layout OBJECT)
target_link_libraries(aegisub_gacui_automation_parameter_layout PUBLIC aegisub_gacui_runtime)
aegisub_add_gacui_resource(aegisub_gacui_automation_parameter_layout
    resources/automation_parameter.xml AegisubAutomationParameter DEPENDENCIES AegisubIntegerSpinner AegisubColorSwatch)
target_compile_options(aegisub_gacui_automation_parameter_layout PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_automation_parameter_layout PROPERTIES
    CXX_CLANG_TIDY "" CXX_EXTENSIONS OFF UNITY_BUILD OFF)
target_link_libraries(aegisub_gacui_host PRIVATE aegisub_gacui_automation_parameter_layout)
target_sources(aegisub_gacui_host INTERFACE $<TARGET_OBJECTS:aegisub_gacui_automation_parameter_layout>)
