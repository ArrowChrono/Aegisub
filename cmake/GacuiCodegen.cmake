include_guard(GLOBAL)

# Keep the METAONLY resource compiler separate from the application's Lite
# runtime. This is the Windows source list from the pinned GacGen.vcxproj.
set(_gacui_codegen_import "${PROJECT_SOURCE_DIR}/vendor/gacui/Import")
set(_gacui_codegen_tools "${PROJECT_SOURCE_DIR}/vendor/gacui/Tools")
set(_AEGISUB_GACUI_CODEGEN_RUNNER "${CMAKE_CURRENT_LIST_DIR}/RunGacuiCodegen.cmake")
add_executable(aegisub_gacgen EXCLUDE_FROM_ALL
    "${_gacui_codegen_import}/GacUI.cpp"
    "${_gacui_codegen_import}/GacUICompiler.cpp"
    "${_gacui_codegen_import}/GacUIReflection.cpp"
    "${_gacui_codegen_import}/Vlpp.cpp"
    "${_gacui_codegen_import}/Vlpp.Windows.cpp"
    "${_gacui_codegen_import}/VlppOS.cpp"
    "${_gacui_codegen_import}/VlppOS.Windows.cpp"
    "${_gacui_codegen_import}/VlppReflection.cpp"
    "${_gacui_codegen_import}/VlppRegex.cpp"
    "${_gacui_codegen_import}/VlppGlrParser.cpp"
    "${_gacui_codegen_import}/VlppWorkflowCompiler.cpp"
    "${_gacui_codegen_import}/VlppWorkflowLibrary.cpp"
    "${_gacui_codegen_import}/VlppWorkflowRuntime.cpp"
    "${_gacui_codegen_tools}/Executables/GacGen/GacGen.cpp"
    "${_gacui_codegen_tools}/Executables/GacGen/Main.cpp"
)
target_compile_features(aegisub_gacgen PRIVATE cxx_std_20)
target_include_directories(aegisub_gacgen SYSTEM PRIVATE "${_gacui_codegen_import}")
target_compile_definitions(aegisub_gacgen PRIVATE
    VCZH_DEBUG_METAONLY_REFLECTION UNICODE _UNICODE
)
target_compile_options(aegisub_gacgen PRIVATE /W3 /bigobj /utf-8)
set_target_properties(aegisub_gacgen PROPERTIES
    CXX_CLANG_TIDY ""
    CXX_EXTENSIONS OFF
    UNITY_BUILD OFF
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/gacui-tools"
    FOLDER "External/GacUI"
)
unset(_gacui_codegen_import)
unset(_gacui_codegen_tools)

# The initial layout resource is self-contained, with ref.CodeBehind="false".
# Its GacGenConfig/Cpp must use SourceFolder=Source, Name=<name>, and
# CppResource=<name>Resource.cpp. Generated reflection files are not compiled.
function(aegisub_add_gacui_resource target xml name)
    if(NOT name MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
        message(FATAL_ERROR "GacUI resource names must be C++ identifiers")
    endif()
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(bits 64)
    elseif(CMAKE_SIZEOF_VOID_P EQUAL 4)
        set(bits 32)
    else()
        message(FATAL_ERROR "GacUI resource generation requires an x86 or x64 target")
    endif()

    get_filename_component(xml "${xml}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
    # CMAKE_CFG_INTDIR also works with the project's CMake 3.16 minimum.
    set(stage "${PROJECT_BINARY_DIR}/gacui-generated/${name}/${CMAKE_CFG_INTDIR}")
    set(generated "${stage}/Source")
    set(metadata "${PROJECT_SOURCE_DIR}/vendor/gacui/Tools/Reflection${bits}.bin")
    set(outputs
        "${generated}/${name}.h"
        "${generated}/${name}PartialClasses.h"
        "${generated}/${name}PartialClasses.cpp"
        "${generated}/${name}Reflection.h"
        "${generated}/${name}Reflection.cpp"
        "${generated}/${name}Resource.cpp"
    )
    add_custom_command(
        OUTPUT "${stage}/codegen.stamp" ${outputs}
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${metadata}" "$<TARGET_FILE_DIR:aegisub_gacgen>/Reflection${bits}.bin"
        COMMAND "${CMAKE_COMMAND}"
            "-DGACGEN=$<TARGET_FILE:aegisub_gacgen>"
            "-DINPUT_XML=${xml}"
            "-DBUILD_ROOT=${PROJECT_BINARY_DIR}"
            "-DSTAGE_DIR=${stage}"
            "-DRESOURCE_NAME=${name}"
            "-DARCH_BITS=${bits}"
            -P "${_AEGISUB_GACUI_CODEGEN_RUNNER}"
        DEPENDS aegisub_gacgen "${xml}" "${metadata}"
            "${_AEGISUB_GACUI_CODEGEN_RUNNER}"
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        COMMENT "Compiling GacUI resource ${name} for ${bits}-bit Lite"
        VERBATIM
    )
    add_custom_target(${target}_${name}_codegen
        DEPENDS "${stage}/codegen.stamp" ${outputs})
    add_dependencies(${target} ${target}_${name}_codegen)
    set(generated_include "${generated}")
    if(CMAKE_CONFIGURATION_TYPES)
        set(generated_include "${PROJECT_BINARY_DIR}/gacui-generated/${name}/$<CONFIG>/Source")
    endif()
    target_include_directories(${target} PUBLIC "$<BUILD_INTERFACE:${generated_include}>")
    # Use an executable or OBJECT target so the registration-only resource TU
    # is not discarded by static-library dead stripping.
    target_sources(${target} PRIVATE
        "${generated}/${name}PartialClasses.cpp"
        "${generated}/${name}Resource.cpp"
    )
endfunction()
