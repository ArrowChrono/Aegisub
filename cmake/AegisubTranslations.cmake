find_package(Gettext)
option(WITH_TRANSLATION "Build translations" ${GETTEXT_FOUND})
if(WITH_TRANSLATION)
    find_package(Gettext REQUIRED)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS po/LINGUAS)
    file(READ po/LINGUAS LINGUAS)
    string (STRIP "${LINGUAS}" LINGUAS)
    string (REPLACE " " ";" LINGUAS "${LINGUAS}")
    foreach (_lang ${LINGUAS})
        set(_gmoFile ${CMAKE_CURRENT_BINARY_DIR}/${_lang}.gmo)
        add_custom_command(
            OUTPUT ${_gmoFile}
            COMMAND ${GETTEXT_MSGMERGE_EXECUTABLE} --quiet --update --backup=none --no-fuzzy-matching --sort-by-file ${_lang}.po aegisub.pot
            COMMAND ${GETTEXT_MSGFMT_EXECUTABLE} -o ${_gmoFile} ${_lang}.po
            # msgfmt can round the catalog timestamp to whole seconds, leaving it
            # older than the PO just updated by msgmerge.
            COMMAND ${CMAKE_COMMAND} -E touch_nocreate "${_gmoFile}"
            DEPENDS "${PROJECT_SOURCE_DIR}/po/${_lang}.po" "${PROJECT_SOURCE_DIR}/po/aegisub.pot"
            WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}/po
        )
        install(FILES ${_gmoFile} DESTINATION share/locale/${_lang}/LC_MESSAGES RENAME aegisub.mo)
        set(_gmoFiles ${_gmoFiles} ${_gmoFile})
    endforeach ()
    add_custom_target(translations ALL DEPENDS ${_gmoFiles})
endif()
