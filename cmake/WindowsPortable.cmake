# The portable presets use vcpkg. Keep these notices separate from CoreAPI.
if(NOT WIN32 OR NOT VCPKG_INSTALLED_DIR OR NOT AEGISUB_LUAJIT_SHARED)
    return()
endif()

if(AEGISUB_STATIC_RUNTIME AND AEGISUB_SYSTEM_ICU AND VCPKG_TARGET_TRIPLET STREQUAL "x64-windows-static-release")
    install(FILES "$<TARGET_FILE:Aegisub>" "$<TARGET_FILE:luajit>"
        DESTINATION . COMPONENT WindowsStaticApp EXCLUDE_FROM_ALL)
endif()

function(install_portable_notice source name)
    install(FILES "${source}" DESTINATION portable-notices RENAME "${name}.txt"
        COMPONENT WindowsNotices EXCLUDE_FROM_ALL)
endfunction()

if(_rid STREQUAL "win-x64")
    install_portable_notice("${_publish}/notices/LICENSE.TXT" NativeAOT)
    install_portable_notice("${_publish}/notices/THIRD-PARTY-NOTICES.TXT" NativeAOT-third-party)
endif()

set(_share "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share")
# Shared texts are attributed to each component in build/windows-notices.txt.
install_portable_notice("${_share}/boost-regex/copyright" BSL-1.0)
install_portable_notice("${_share}/ebml/copyright" LGPL-2.1)
install_portable_notice("${_share}/highway/copyright" Apache-2.0)
foreach(_port IN ITEMS cli11 expat icu libiconv libjpeg-turbo liblzma libpng libwebp
        miniaudio nanosvg pffft pugixml skia tiff uchardet wxwidgets zlib)
    install_portable_notice("${_share}/${_port}/copyright" "${_port}")
endforeach()
