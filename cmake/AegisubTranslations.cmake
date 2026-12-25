find_package(Gettext)
option(WITH_TRANSLATION "Build translations" ${GETTEXT_FOUND})
if(WITH_TRANSLATION)
    find_package(Gettext REQUIRED)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS po/LINGUAS)
    file(READ po/LINGUAS LINGUAS)
    string (STRIP "${LINGUAS}" LINGUAS)
    string (REPLACE " " ";" LINGUAS "${LINGUAS}")
    # Only maintainers running po/make_pot.sh should update the source catalogs.
    foreach (_lang ${LINGUAS})
        set(_mergedPo "${CMAKE_CURRENT_BINARY_DIR}/${_lang}.merged.po")
        set(_gmoFile ${CMAKE_CURRENT_BINARY_DIR}/${_lang}.gmo)
        add_custom_command(
            OUTPUT ${_gmoFile}
            BYPRODUCTS "${_mergedPo}"
            COMMAND ${GETTEXT_MSGMERGE_EXECUTABLE} --quiet --no-fuzzy-matching --sort-by-file
                    -o "${_mergedPo}" "${_lang}.po" aegisub.pot
            COMMAND ${GETTEXT_MSGFMT_EXECUTABLE} -o "${_gmoFile}" "${_mergedPo}"
            # msgfmt can round the timestamp to whole seconds, predating a recent input edit.
            COMMAND ${CMAKE_COMMAND} -E touch_nocreate "${_gmoFile}"
            DEPENDS "${PROJECT_SOURCE_DIR}/po/${_lang}.po" "${PROJECT_SOURCE_DIR}/po/aegisub.pot"
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}/po"
            VERBATIM
        )
        install(FILES ${_gmoFile} DESTINATION share/locale/${_lang}/LC_MESSAGES RENAME aegisub.mo)
        set(_gmoFiles ${_gmoFiles} ${_gmoFile})
    endforeach ()
    add_custom_target(translations ALL DEPENDS ${_gmoFiles})
endif()
