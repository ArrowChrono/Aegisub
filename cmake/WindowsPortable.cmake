# The portable presets use vcpkg. Keep these notices separate from CoreAPI.
if(NOT WIN32 OR NOT VCPKG_INSTALLED_DIR OR NOT AEGISUB_LUAJIT_SHARED)
    return()
endif()

if(AEGISUB_STATIC_RUNTIME AND AEGISUB_SYSTEM_ICU AND VCPKG_TARGET_TRIPLET STREQUAL "x64-windows-static-release")
    install(FILES "$<TARGET_FILE:Aegisub>" "$<TARGET_FILE:luajit>"
        DESTINATION . COMPONENT WindowsStaticApp EXCLUDE_FROM_ALL)
endif()

if(_rid STREQUAL "win-x64")
    install(FILES "${_publish}/notices/LICENSE.TXT" "${_publish}/notices/THIRD-PARTY-NOTICES.TXT"
        DESTINATION notices/NativeAOT COMPONENT WindowsNotices EXCLUDE_FROM_ALL)
endif()

set(_share "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share")
foreach(_port IN ITEMS boost-regex cli11 ebml expat highway icu libiconv libjpeg-turbo
        liblzma libpng libwebp matroska miniaudio nanosvg pffft pugixml skia
        stringzilla tiff uchardet wxwidgets zlib)
    install(FILES "${_share}/${_port}/copyright" DESTINATION notices
        RENAME "${_port}.txt" COMPONENT WindowsNotices EXCLUDE_FROM_ALL)
endforeach()
