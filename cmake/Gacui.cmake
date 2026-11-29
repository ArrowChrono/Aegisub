include_guard(GLOBAL)

if(NOT WIN32 OR NOT MSVC)
    message(FATAL_ERROR "The experimental GacUI host currently requires Windows and an MSVC-compatible toolchain")
endif()

# The submodule pins Release 1.5.2.1. Wrap only its Lite runtime, rather than
# importing the upstream INTERFACE source targets and unit-test components.
set(_gacui_source "${PROJECT_SOURCE_DIR}/vendor/gacui")
if(NOT EXISTS "${_gacui_source}/Import/GacUI.cpp")
    message(FATAL_ERROR
        "The GacUI submodule is not initialized. Run: git submodule update --init vendor/gacui")
endif()

# Windows/DarkSkin subset of Tutorial/Lib/GacUILite/GacUILite.vcxproj.
# A project-owned entry keeps Debug builds from starting the upstream launcher's
# unauthenticated HTTP service: https://github.com/vczh-libraries/Release/releases/tag/1.5.2.1
set(_gacui_import "${_gacui_source}/Import")
include("${CMAKE_CURRENT_LIST_DIR}/GacuiAsyncDelay.cmake")
set(_gacui_runtime_source "${PROJECT_BINARY_DIR}/gacui-patched/GacUI.cpp")
set(_gacui_windows_source "${PROJECT_BINARY_DIR}/gacui-patched/GacUI.Windows.cpp")
set(_gacui_windows_paths_source "${PROJECT_BINARY_DIR}/gacui-patched/VlppOS.Windows.cpp")
aegisub_prepare_gacui_async_delay("${_gacui_import}/GacUI.cpp" "${_gacui_runtime_source}")
aegisub_prepare_gacui_windows("${_gacui_import}/GacUI.Windows.cpp" "${_gacui_windows_source}")
aegisub_prepare_gacui_windows_paths("${_gacui_import}/VlppOS.Windows.cpp" "${_gacui_windows_paths_source}")
# The released UIA provider relies on SDK min/max macros despite our global
# NOMINMAX: https://github.com/vczh-libraries/Release/releases/tag/1.5.2.1
set_source_files_properties("${_gacui_windows_source}" PROPERTIES
    COMPILE_OPTIONS /UNOMINMAX)
add_library(aegisub_gacui_runtime STATIC
    "${_gacui_import}/Vlpp.cpp"
    "${_gacui_import}/Vlpp.Windows.cpp"
    "${_gacui_import}/VlppOS.cpp"
    "${_gacui_windows_paths_source}"
    "${_gacui_import}/VlppRegex.cpp"
    "${_gacui_import}/VlppReflection.cpp"
    "${_gacui_import}/VlppGlrParser.cpp"
    "${_gacui_import}/VlppWorkflowLibrary.cpp"
    "${_gacui_runtime_source}"
    "${_gacui_windows_source}"
    "${_gacui_import}/Skins/DarkSkin/DarkSkin.cpp"
    "${PROJECT_SOURCE_DIR}/src/ui/gacui/native_entry.cpp"
    "${PROJECT_SOURCE_DIR}/src/ui/gacui/native_main.cpp"
    "${PROJECT_SOURCE_DIR}/src/ui/gacui/wgl_context.cpp"
)
target_compile_features(aegisub_gacui_runtime PUBLIC cxx_std_20)
target_include_directories(aegisub_gacui_runtime SYSTEM PUBLIC "${_gacui_import}")
target_include_directories(aegisub_gacui_runtime PRIVATE "${PROJECT_SOURCE_DIR}/src/ui/gacui")
target_link_libraries(aegisub_gacui_runtime PRIVATE opengl32)
# These usage requirements reach the GacUI host, never aegisub_core.
target_compile_definitions(aegisub_gacui_runtime PUBLIC
    VCZH_DEBUG_NO_REFLECTION UNICODE _UNICODE
)
target_compile_options(aegisub_gacui_runtime PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacui_runtime PROPERTIES
    CXX_CLANG_TIDY ""
    CXX_EXTENSIONS OFF
    UNITY_BUILD OFF
    FOLDER "External/GacUI"
)
include("${CMAKE_CURRENT_LIST_DIR}/GacuiCodegen.cmake")
unset(_gacui_import)
unset(_gacui_source)
unset(_gacui_runtime_source)
unset(_gacui_windows_source)
unset(_gacui_windows_paths_source)
