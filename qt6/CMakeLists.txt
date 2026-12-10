cmake_minimum_required(VERSION 3.21)

project(FitsViewerQt VERSION 1.4.0 LANGUAGES C CXX
    DESCRIPTION "Qt6 FITS/DNG image viewer with Bayer debayering and RGB histograms")

include(GNUInstallDirs)
include(CTest)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

find_package(Qt6 6.2 REQUIRED COMPONENTS Core Gui Widgets Concurrent)

if(WIN32)
    # MSYS2 .pc files contain POSIX prefixes (/ucrt64/include) that native
    # Windows CMake does not understand, so locate the libraries directly.
    find_path(CFITSIO_INCLUDE_DIR NAMES fitsio.h)
    find_library(CFITSIO_LIBRARY NAMES cfitsio)
    if(NOT CFITSIO_INCLUDE_DIR OR NOT CFITSIO_LIBRARY)
        message(FATAL_ERROR "cfitsio not found (fitsio.h / libcfitsio)")
    endif()
    add_library(PkgConfig::CFITSIO UNKNOWN IMPORTED)
    set_target_properties(PkgConfig::CFITSIO PROPERTIES
        IMPORTED_LOCATION "${CFITSIO_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${CFITSIO_INCLUDE_DIR}"
    )

    find_path(LIBRAW_INCLUDE_DIR NAMES libraw/libraw.h)
    find_library(LIBRAW_LIBRARY NAMES raw libraw)
    if(LIBRAW_INCLUDE_DIR AND LIBRAW_LIBRARY)
        add_library(PkgConfig::LIBRAW UNKNOWN IMPORTED)
        set_target_properties(PkgConfig::LIBRAW PROPERTIES
            IMPORTED_LOCATION "${LIBRAW_LIBRARY}"
            INTERFACE_INCLUDE_DIRECTORIES "${LIBRAW_INCLUDE_DIR}"
        )
        set(LIBRAW_FOUND TRUE)
        set(LIBRAW_VERSION "system")
    endif()
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(CFITSIO REQUIRED IMPORTED_TARGET cfitsio)
    pkg_check_modules(LIBRAW IMPORTED_TARGET libraw)
endif()

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

set(FITSVIEWER_SOURCES
    src/ImageTypes.h
    src/ImageAlgorithms.h
    src/ImageAlgorithms.cpp
    src/FitsLoader.h
    src/FitsLoader.cpp
    src/TiffReader.h
    src/TiffReader.cpp
    src/DngLoader.h
    src/DngLoader.cpp
    src/Loader.h
    src/Loader.cpp
    src/ImageView.h
    src/ImageView.cpp
    src/HistogramWidget.h
    src/HistogramWidget.cpp
    src/TableModels.h
    src/TableModels.cpp
    src/MainWindow.h
    src/MainWindow.cpp
    src/MtfStretch.h
    src/MtfStretch.cpp
)

# edssdk's RGB48 MTF/LUT implementation is vendored under third_party/edssdk.
# It is compiled directly into the viewer, so no external edssdk checkout or
# runtime dependency is required (including on Windows).
list(APPEND FITSVIEWER_SOURCES
    third_party/edssdk/include/eds_histogram.h
    third_party/edssdk/include/eds_rgb_stretch.h
    third_party/edssdk/include/eds_types.h
    third_party/edssdk/src/eds_histogram.c
    third_party/edssdk/src/eds_rgb_stretch.c
)
set(FITSVIEWER_HAVE_EDS_MTF ON)

add_library(fitsviewer_core STATIC ${FITSVIEWER_SOURCES})
target_include_directories(fitsviewer_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/edssdk/include
)
target_compile_definitions(fitsviewer_core PUBLIC FITSVIEWER_HAVE_EDS_MTF=1)
if(UNIX AND NOT APPLE)
    target_link_libraries(fitsviewer_core PUBLIC m)
endif()
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(fitsviewer_core PRIVATE -Wall -Wextra -Wpedantic)
endif()
target_link_libraries(fitsviewer_core
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Concurrent
        PkgConfig::CFITSIO
)

if(LIBRAW_FOUND)
    target_link_libraries(fitsviewer_core PUBLIC PkgConfig::LIBRAW)
    target_compile_definitions(fitsviewer_core PUBLIC FITSVIEWER_HAVE_LIBRAW=1)
    message(STATUS "LibRaw ${LIBRAW_VERSION} found - DNG support enabled")
else()
    message(WARNING "LibRaw not found - DNG support disabled")
endif()

if(APPLE)
    add_executable(fitsviewer MACOSX_BUNDLE
        src/main.cpp
        resources.qrc
    )
    set_target_properties(fitsviewer PROPERTIES
        MACOSX_BUNDLE_BUNDLE_NAME "FITS / DNG Image Viewer"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.fitsimageviewer.app"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    )
else()
    add_executable(fitsviewer
        src/main.cpp
        resources.qrc
    )
endif()
target_link_libraries(fitsviewer PRIVATE fitsviewer_core)
target_compile_definitions(fitsviewer PRIVATE FITSVIEWER_VERSION="${PROJECT_VERSION}")

# ---- install layout -----------------------------------------------------

install(TARGETS fitsviewer RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} BUNDLE DESTINATION .)
install(FILES packaging/fitsviewer.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
foreach(size 16 22 24 32 48 64 128 256)
    install(FILES packaging/icons/fitsviewer-${size}.png
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps
            RENAME fitsviewer.png)
endforeach()
install(FILES README.md DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/fitsviewer)
install(FILES docs/screenshot-fits.png docs/screenshot-dng-full.png docs/screenshot-mtf.png docs/screenshot-hover.png docs/screenshot-bayer-hist.png docs/screenshot-gray-hist.png
        DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/fitsviewer/docs)
install(FILES third_party/edssdk/README.md
        DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/fitsviewer/third_party/edssdk)

# ---- tests ---------------------------------------------------------------

if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)

    add_executable(test_algorithms tests/test_algorithms.cpp)
    target_link_libraries(test_algorithms PRIVATE fitsviewer_core Qt6::Test)
    add_test(NAME algorithms COMMAND test_algorithms)

    add_executable(test_loaders tests/test_loaders.cpp)
    target_link_libraries(test_loaders PRIVATE fitsviewer_core Qt6::Test)
    target_compile_definitions(test_loaders PRIVATE
        FITSVIEWER_SAMPLE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/..")
    add_test(NAME loaders COMMAND test_loaders)

    add_executable(test_ui tests/test_ui.cpp)
    target_link_libraries(test_ui PRIVATE fitsviewer_core Qt6::Test)
    target_compile_definitions(test_ui PRIVATE
        FITSVIEWER_SAMPLE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/.."
        FITSVIEWER_TEST_OUTPUT_DIR="${CMAKE_CURRENT_BINARY_DIR}")
    add_test(NAME ui COMMAND test_ui)

    add_executable(test_mtf tests/test_mtf.cpp)
    target_link_libraries(test_mtf PRIVATE fitsviewer_core Qt6::Test)
    add_test(NAME mtf COMMAND test_mtf)

    if(WIN32)
        set(FITSVIEWER_TEST_PLATFORM "windows")
    else()
        set(FITSVIEWER_TEST_PLATFORM "offscreen")
    endif()
    set_tests_properties(algorithms loaders ui mtf PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=${FITSVIEWER_TEST_PLATFORM}"
        TIMEOUT 300)
endif()

# ---- Debian packaging ----------------------------------------------------

if(UNIX AND NOT APPLE)
set(CPACK_PACKAGE_NAME "fitsviewer")
set(CPACK_PACKAGE_VENDOR "FitsImageView")
set(CPACK_PACKAGE_CONTACT "FitsImageView maintainers <nilicheng@localhost>")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "FITS and DNG astronomy image viewer")
set(CPACK_PACKAGE_DESCRIPTION
    "A Qt6 viewer for FITS and DNG astronomy images with Bayer debayering, edssdk MTF stretch, Bayer/grayscale histograms with axis ticks, pixel readout, zoom/pan and FITS/DNG header inspection.")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_INSTALL_DIRECTORY "fitsviewer")
set(CPACK_DEBIAN_PACKAGE_NAME "fitsviewer")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "FitsImageView maintainers <nilicheng@localhost>")
set(CPACK_DEBIAN_PACKAGE_SECTION "science")
set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "qt6-qpa-plugins, qt6-gtk-platformtheme")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_RPM_PACKAGE_NAME "fitsviewer")
set(CPACK_RPM_PACKAGE_LICENSE "Proprietary")
set(CPACK_RPM_PACKAGE_GROUP "Applications/Graphics")
set(CPACK_RPM_PACKAGE_SUMMARY "FITS and DNG astronomy image viewer")
set(CPACK_RPM_PACKAGE_DESCRIPTION
    "Qt6 viewer for FITS and DNG images with Bayer debayering, edssdk MTF stretch, histograms and pixel readout.")
set(CPACK_RPM_PACKAGE_AUTOREQ ON)
set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
set(CPACK_GENERATOR "DEB")
include(CPack)
endif()
