cmake_minimum_required(VERSION 3.25)
if(POLICY CMP0207)
    cmake_policy(SET CMP0207 NEW)
endif()

set(CMAKE_GET_RUNTIME_DEPENDENCIES_PLATFORM windows+pe)
set(CMAKE_GET_RUNTIME_DEPENDENCIES_TOOL dumpbin)
set(vc_runtime [[(concrt|msvcp|vcamp|vccorlib|vcomp|vcruntime)140(_[a-z0-9_]+)?\.dll]])
file(GLOB payload_dlls "${PAYLOAD}/*.dll" "${PAYLOAD}/runtimes/*.dll")
file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES "${PAYLOAD}/AegisubGac.exe"
    LIBRARIES ${payload_dlls}
    DIRECTORIES "${PAYLOAD}"
    RESOLVED_DEPENDENCIES_VAR resolved
    UNRESOLVED_DEPENDENCIES_VAR missing
    CONFLICTING_DEPENDENCIES_PREFIX duplicates
    PRE_EXCLUDE_REGEXES [[^(api-ms-|ext-ms-)]]
    # Keep host VC++ hits visible so they cannot conceal missing app-local copies.
    POST_INCLUDE_REGEXES "[/\\\\]${vc_runtime}$"
    POST_EXCLUDE_REGEXES [=[[/\\][Ss]ystem32[/\\]]=]
)
foreach(dependency IN LISTS resolved duplicates_FILENAMES)
    get_filename_component(name "${dependency}" NAME)
    string(TOLOWER "${name}" name)
    if(name MATCHES "^${vc_runtime}$" AND NOT EXISTS "${PAYLOAD}/${name}")
        list(APPEND missing "${name}")
    endif()
endforeach()
foreach(name IN LISTS duplicates_FILENAMES)
    string(TOLOWER "${name}" lower_name)
    if(NOT lower_name MATCHES "^${vc_runtime}$")
        message(FATAL_ERROR "Conflicting GacUI portable DLLs named ${name}")
    endif()
endforeach()
if(missing)
    list(REMOVE_DUPLICATES missing)
    list(JOIN missing ", " missing_names)
    message(FATAL_ERROR "GacUI portable payload is missing imports: ${missing_names}")
endif()
