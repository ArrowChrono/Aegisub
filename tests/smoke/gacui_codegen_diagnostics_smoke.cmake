# Run from the repository root with the matching GacGen/Reflection64.bin pair.
foreach(required GACGEN ARTIFACT_DIR)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
        message(FATAL_ERROR "Missing codegen diagnostics argument: ${required}")
    endif()
endforeach()
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
get_filename_component(artifacts "${ARTIFACT_DIR}" ABSOLUTE)
get_filename_component(gacgen "${GACGEN}" ABSOLUTE)
if(EXISTS "${artifacts}")
    message(FATAL_ERROR "Use a fresh diagnostics artifact directory")
endif()
file(MAKE_DIRECTORY "${artifacts}")
set(stage "${artifacts}/gacui-generated/RpcDiagnostics")
execute_process(
    COMMAND "${CMAKE_COMMAND}"
        "-DGACGEN=${gacgen}"
        "-DINPUT_XML=${CMAKE_CURRENT_LIST_DIR}/fixtures/gacui/rpc-diagnostics.xml"
        "-DBUILD_ROOT=${artifacts}"
        "-DSTAGE_DIR=${stage}"
        -DRESOURCE_NAME=RpcDiagnostics -DARCH_BITS=64
        -P "${root}/cmake/RunGacuiCodegen.cmake"
    WORKING_DIRECTORY "${root}"
    RESULT_VARIABLE result
    OUTPUT_FILE "${artifacts}/stdout.log"
    ERROR_FILE "${artifacts}/stderr.log"
    TIMEOUT 15
)
if(NOT "${result}" STREQUAL "1")
    message(FATAL_ERROR "Invalid RPC declaration must fail the runner with exit 1, got ${result}")
endif()
if(EXISTS "${stage}/codegen.stamp")
    message(FATAL_ERROR "Invalid RPC declaration must not publish a success stamp")
endif()
file(READ "${stage}/Resource.xml.log/x64/Errors.txt" errors)
# The invalid attribute is at the start of XML line 15, not the resource root
# or a generated Workflow line. Lazy diagnostic mapping must retain that origin.
string(FIND "${errors}" "(15, 1): H0: @rpc:Interface can only apply to an interface definition" diagnostic_at)
if(diagnostic_at LESS 0)
    message(FATAL_ERROR "RPC diagnostic lost its XML position or validation rule:\n${errors}")
endif()
message(STATUS "RPC validation rejected the declaration at XML (15, 1); no stamp published")
