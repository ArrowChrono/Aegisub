# Optional runtimes may be supplied after configuration or at deployment.
if(NOT EXISTS "${source}")
    message(STATUS "Skipping ${name}.dll (missing ${source}). Existing output is unchanged.")
    return()
endif()

file(MAKE_DIRECTORY "${output}/runtimes")
configure_file("${source}" "${output}/runtimes/${name}.dll" COPYONLY)
if(name STREQUAL "ass")
    # A legacy root copy can mask version drift in runtimes/.
    file(REMOVE "${output}/ass.dll")
endif()
