add_executable(AegisubGac WIN32 main.cpp)
target_compile_features(AegisubGac PRIVATE cxx_std_20)
target_compile_options(AegisubGac PRIVATE /W4 /utf-8)
target_link_libraries(AegisubGac PRIVATE aegisub_core aegisub_gacui_runtime)
set_target_properties(AegisubGac PROPERTIES
    CXX_EXTENSIONS OFF
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}"
)
