# GacGen can return success after reporting a resource error. Generate into a
# clean, build-local directory and validate fresh outputs before writing a stamp.
foreach(required GACGEN INPUT_XML BUILD_ROOT STAGE_DIR RESOURCE_NAME ARCH_BITS)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
        message(FATAL_ERROR "Missing GacUI codegen argument: ${required}")
    endif()
endforeach()
if(NOT RESOURCE_NAME MATCHES "^[A-Za-z_][A-Za-z0-9_]*$"
        OR NOT ARCH_BITS MATCHES "^(32|64)$")
    message(FATAL_ERROR "Invalid GacUI resource name or architecture")
endif()

# Resolve and check the recursive-delete target before touching existing files.
get_filename_component(build_root "${BUILD_ROOT}" REALPATH)
get_filename_component(stage "${STAGE_DIR}" REALPATH)
file(TO_CMAKE_PATH "${build_root}" build_root)
file(TO_CMAKE_PATH "${stage}" stage)
string(TOLOWER "${build_root}/gacui-generated/" allowed_root)
string(TOLOWER "${stage}/" normalized_stage)
string(FIND "${normalized_stage}" "${allowed_root}" inside_build)
if(NOT inside_build EQUAL 0 OR normalized_stage STREQUAL allowed_root)
    message(FATAL_ERROR "GacUI codegen staging must be below the build's gacui-generated directory")
endif()

file(READ "${INPUT_XML}" resource_xml)
if(resource_xml MATCHES "content[ \t\r\n]*=[ \t\r\n]*[\"'](File|Link)[\"']")
    message(FATAL_ERROR "The GacUI layout codegen currently requires a self-contained XML resource")
endif()
file(REMOVE_RECURSE "${stage}")
file(MAKE_DIRECTORY "${stage}/Source")
configure_file("${INPUT_XML}" "${stage}/Resource.xml" COPYONLY)
execute_process(
    COMMAND "${GACGEN}" "/C${ARCH_BITS}" "${stage}/Resource.xml"
    WORKING_DIRECTORY "${BUILD_ROOT}"
    TIMEOUT 120
    RESULT_VARIABLE result
    OUTPUT_FILE "${stage}/stdout.log"
    ERROR_FILE "${stage}/stderr.log"
)
if(NOT "${result}" STREQUAL "0")
    message(FATAL_ERROR
        "GacUI resource generation failed (${result}); see ${stage}/stdout.log and stderr.log")
endif()
set(errors "${stage}/Resource.xml.log/x${ARCH_BITS}/Errors.txt")
if(EXISTS "${errors}")
    file(READ "${errors}" error_text)
    message(FATAL_ERROR "GacUI resource generation reported errors:\n${error_text}")
endif()
foreach(suffix .h PartialClasses.h PartialClasses.cpp Reflection.h Reflection.cpp Resource.cpp)
    set(output "${stage}/Source/${RESOURCE_NAME}${suffix}")
    if(NOT EXISTS "${output}")
        message(FATAL_ERROR
            "GacUI did not generate ${RESOURCE_NAME}${suffix}; see ${stage}/stdout.log")
    endif()
    file(SIZE "${output}" output_size)
    if(output_size EQUAL 0)
        message(FATAL_ERROR "GacUI generated an empty ${RESOURCE_NAME}${suffix}")
    endif()
endforeach()
file(WRITE "${stage}/codegen.stamp" "GacUI ${RESOURCE_NAME} ${ARCH_BITS}-bit resource generated\n")
