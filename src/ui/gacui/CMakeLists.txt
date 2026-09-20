add_library(aegisub_gacui_host STATIC
    runtime_host.cpp
    ui_services.cpp
    subtitle_document.cpp
    subtitle_loader.cpp
    subtitle_grid.cpp
    editor_window.cpp
)
target_compile_features(aegisub_gacui_host PUBLIC cxx_std_20)
target_compile_options(aegisub_gacui_host PRIVATE /W4 /utf-8)
target_link_libraries(aegisub_gacui_host PUBLIC aegisub_app_runtime aegisub_gacui_runtime)

add_executable(AegisubGac WIN32 main.cpp)
target_compile_features(AegisubGac PRIVATE cxx_std_20)
target_compile_options(AegisubGac PRIVATE /W4 /utf-8)
target_link_libraries(AegisubGac PRIVATE aegisub_gacui_host)
set_target_properties(AegisubGac PROPERTIES
    CXX_EXTENSIONS OFF
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}"
)
