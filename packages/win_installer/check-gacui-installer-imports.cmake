cmake_minimum_required(VERSION 3.25)
if(POLICY CMP0207)
    cmake_policy(SET CMP0207 NEW)
endif()

set(CMAKE_GET_RUNTIME_DEPENDENCIES_PLATFORM windows+pe)
set(CMAKE_GET_RUNTIME_DEPENDENCIES_TOOL dumpbin)
file(GLOB payload_dlls "${PAYLOAD}/*.dll" "${PAYLOAD}/runtimes/*.dll")
file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES "${PAYLOAD}/AegisubGac.exe"
    LIBRARIES ${payload_dlls}
    DIRECTORIES "${PAYLOAD}"
    UNRESOLVED_DEPENDENCIES_VAR missing
    # The installer provisions the VC v14 runtime. Windows provides its API sets.
    PRE_EXCLUDE_REGEXES
        [[^(api-ms-|ext-ms-)]]
        [[^(concrt|msvcp|vccorlib|vcruntime)140(_[a-z0-9_]+)?\.dll$]]
    # Stop at OS DLLs, whose optional imports depend on the host Windows edition.
    POST_EXCLUDE_REGEXES [=[[/\\][Ss]ystem32[/\\]]=]
)
if(missing)
    list(JOIN missing ", " missing_names)
    message(FATAL_ERROR "GacUI installer payload is missing imports: ${missing_names}")
endif()
