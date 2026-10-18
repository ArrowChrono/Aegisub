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
set(gacgen_arguments "/C${ARCH_BITS}" "${stage}/Resource.xml")
if(RESOURCE_DEPENDENCIES)
    set(dependency_metadata "")
    set(dependency_includes "")
    set(resource_mapping "")
    foreach(dependency IN LISTS RESOURCE_DEPENDENCIES)
        if(NOT dependency MATCHES "^([A-Za-z_][A-Za-z0-9_]*)=>(.+)$")
            message(FATAL_ERROR "Invalid GacUI dependency mapping")
        endif()
        set(dependency_name "${CMAKE_MATCH_1}")
        set(dependency_xml "${CMAKE_MATCH_2}")
        if(NOT EXISTS "${dependency_xml}.log/x${ARCH_BITS}/ScriptedResource.bin")
            message(FATAL_ERROR "GacUI dependency ${dependency_name} has not been generated")
        endif()
        string(APPEND dependency_metadata "<Resource Name=\"${dependency_name}\"/>")
        list(APPEND dependency_includes "${dependency_name}.h")
        string(APPEND resource_mapping "${dependency_name}=>${dependency_xml}\n")
    endforeach()
    if(resource_xml MATCHES "<Xml[ \t\r\n]+name=[\"']Metadata[\"']")
        message(FATAL_ERROR "Dependent GacUI resource metadata is managed by the codegen runner")
    endif()
    string(REPLACE "<Folder name=\"GacGenConfig\">"
        "<Folder name=\"GacGenConfig\"><Xml name=\"Metadata\"><ResourceMetadata Name=\"${RESOURCE_NAME}\" Version=\"1.0\"><Dependencies>${dependency_metadata}</Dependencies></ResourceMetadata></Xml>"
        resource_xml "${resource_xml}")
    if(resource_xml MATCHES "<Text name=\"NormalInclude\">([^<]*)</Text>")
        set(existing_includes "${CMAKE_MATCH_1}")
        string(REPLACE "<Text name=\"NormalInclude\">${existing_includes}</Text>"
            "<Text name=\"NormalInclude\">${existing_includes};${dependency_includes}</Text>"
            resource_xml "${resource_xml}")
    else()
        string(REPLACE "<Folder name=\"Cpp\">"
            "<Folder name=\"Cpp\"><Text name=\"NormalInclude\">${dependency_includes}</Text>"
            resource_xml "${resource_xml}")
    endif()
    file(WRITE "${stage}/Resource.xml" "${resource_xml}")
    file(WRITE "${stage}/Dependencies.txt" "${resource_mapping}")
    set(gacgen_arguments "/P${ARCH_BITS}" "${stage}/Resource.xml" "${stage}/Dependencies.txt")
else()
    configure_file("${INPUT_XML}" "${stage}/Resource.xml" COPYONLY)
endif()
execute_process(
    COMMAND "${GACGEN}" ${gacgen_arguments}
    WORKING_DIRECTORY "${BUILD_ROOT}"
    TIMEOUT 300
    RESULT_VARIABLE result
    OUTPUT_FILE "${stage}/stdout.log"
    ERROR_FILE "${stage}/stderr.log"
)
file(READ "${stage}/stdout.log" generator_stdout)
file(READ "${stage}/stderr.log" generator_stderr)
if(NOT "${result}" STREQUAL "0")
    message(FATAL_ERROR
        "GacUI resource generation failed (${result}):\n${generator_stdout}\n${generator_stderr}")
endif()
set(errors "${stage}/Resource.xml.log/x${ARCH_BITS}/Errors.txt")
if(EXISTS "${errors}")
    file(READ "${errors}" error_text)
    message(FATAL_ERROR "GacUI resource generation reported errors:\n${error_text}")
endif()
if(RESOURCE_DEPENDENCIES)
    if(NOT IS_DIRECTORY "${stage}/Resource.xml.log/x${ARCH_BITS}/Source")
        message(FATAL_ERROR "GacUI did not generate C++ sources:\n${generator_stdout}\n${generator_stderr}")
    endif()
    file(COPY "${stage}/Resource.xml.log/x${ARCH_BITS}/Source/" DESTINATION "${stage}/Source")
endif()
foreach(suffix .h PartialClasses.h PartialClasses.cpp Reflection.h Reflection.cpp Resource.cpp)
    set(output "${stage}/Source/${RESOURCE_NAME}${suffix}")
    if(NOT EXISTS "${output}")
        message(FATAL_ERROR
            "GacUI did not generate ${RESOURCE_NAME}${suffix}:\n${generator_stdout}\n${generator_stderr}")
    endif()
    file(SIZE "${output}" output_size)
    if(output_size EQUAL 0)
        message(FATAL_ERROR "GacUI generated an empty ${RESOURCE_NAME}${suffix}:\n${generator_stdout}\n${generator_stderr}")
    endif()
endforeach()
file(WRITE "${stage}/codegen.stamp" "GacUI ${RESOURCE_NAME} ${ARCH_BITS}-bit resource generated\n")
