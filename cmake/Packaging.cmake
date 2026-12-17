# =============================================================================
#
#  Snake - Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
#
#  You may distribute this code under the terms of the GNU LGPL license
#  (http://www.gnu.org/licenses/lgpl.html).
#
# =============================================================================
#
# Installation layout and packages (CPack), the "package" phase:
#
#   Linux   snake-<version>-linux-amd64.tar.gz   portable archive
#           snake_<version>_amd64.deb            Debian / Ubuntu package
#   Windows snake-<version>-win64.zip            portable archive: the .exe,
#                                                and Mesa's OpenGL in mesa\
#
# The packages hold the game and its documentation only: the tests are not
# installed.

include(GNUInstallDirs)

if(WIN32)
    install(TARGETS snake RUNTIME DESTINATION . COMPONENT game)
    install(FILES README.md DESTINATION . COMPONENT game)
    if(SNAKE_BUNDLE_MESA)
        install(FILES ${SNAKE_MESA_FILES} packaging/windows/mesa/README.txt DESTINATION mesa COMPONENT game)
    endif()
else()
    install(TARGETS snake RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT game)
    install(FILES README.md DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/snake COMPONENT game)
    install(FILES packaging/linux/snake.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications COMPONENT game)
endif()

set(CPACK_PACKAGE_NAME "snake")
set(CPACK_PACKAGE_VENDOR "niceideas.ch")
set(CPACK_PACKAGE_CONTACT "niceideas.ch")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${PROJECT_DESCRIPTION}")
set(CPACK_PACKAGE_HOMEPAGE_URL "${PROJECT_HOMEPAGE_URL}")
set(CPACK_PACKAGE_VERSION "${SNAKE_VERSION}")
# Debian: "2.3~SNAPSHOT" sorts before "2.3", so the release replaces it.
string(REPLACE "-" "~" CPACK_DEBIAN_PACKAGE_VERSION "${SNAKE_VERSION}")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "Snake")
set(CPACK_STRIP_FILES ON)
set(CPACK_PACKAGE_DIRECTORY "${CMAKE_BINARY_DIR}/packages")
set(CPACK_VERBATIM_VARIABLES ON)

if(WIN32)
    set(CPACK_GENERATOR "ZIP")
    set(CPACK_PACKAGE_FILE_NAME "snake-${SNAKE_VERSION}-win64")
    set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)
else()
    set(CPACK_GENERATOR "TGZ")
    set(CPACK_PACKAGE_FILE_NAME "snake-${SNAKE_VERSION}-linux-amd64")
    find_program(SNAKE_DPKG dpkg-deb)
    if(SNAKE_DPKG)
        list(APPEND CPACK_GENERATOR "DEB")
    endif()
    # Debian package: standard name, and the libraries the game opens at run
    # time (GLFW loads X11 and OpenGL, miniaudio the sound system).
    set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
    set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE amd64)
    set(CPACK_DEBIAN_PACKAGE_SECTION games)
    set(CPACK_DEBIAN_PACKAGE_PRIORITY optional)
    set(CPACK_DEBIAN_PACKAGE_MAINTAINER "niceideas.ch")
    set(CPACK_DEBIAN_PACKAGE_DEPENDS
        "libc6 (>= 2.34), libstdc++6, libgcc-s1, libx11-6, libxrandr2, libxinerama1, libxcursor1, libxi6, libgl1")
    set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "libasound2 | libpulse0")
endif()

include(CPack)
