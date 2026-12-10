cmake_minimum_required(VERSION 3.21)

project(FitsViewerQt VERSION 1.3.0 LANGUAGES C CXX
    DESCRIPTION "Qt6 FITS/DNG image viewer with Bayer debayering and RGB histograms")

include(GNUInstallDirs)
include(CTest)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

find_package(Qt6 6.2 REQUIRED COMPONENTS Core Gui Widgets Concurrent)
find_package(PkgConfig REQUIRED)
pkg_check_modules(CFITSIO REQUIRED IMPORTED_TARGET cfitsio)
pkg_check_modules(LIBRAW IMPORTED_TARGET libraw)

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

# edssdk's RGB48 MTF/LUT implementation is compiled directly from its source
# tree so the viewer uses the exact same algorithm as the SDK.  The resulting
# binary is self-contained for packaging.
set(EDS_SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../edssdk" CACHE PATH
    "Path to the edssdk source tree")
if(EXISTS "${EDS_SDK_DIR}/image/eds_rgb_stretch.c"
   AND EXISTS "${EDS_SDK_DIR}/image/eds_histogram.c")
    list(APPEND FITSVIEWER_SOURCES
        "${EDS_SDK_DIR}/image/eds_rgb_stretch.c"
        "${EDS_SDK_DIR}/image/eds_histogram.c")
    set(FITSVIEWER_HAVE_EDS_MTF ON)
    message(STATUS "edssdk MTF stretch enabled from ${EDS_SDK_DIR}")
else()
    set(FITSVIEWER_HAVE_EDS_MTF OFF)
    message(WARNING "edssdk not found at ${EDS_SDK_DIR} - MTF stretch disabled")
endif()

add_library(fitsviewer_core STATIC ${FITSVIEWER_SOURCES})
target_include_directories(fitsviewer_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
if(FITSVIEWER_HAVE_EDS_MTF)
    target_include_directories(fitsviewer_core PUBLIC "${EDS_SDK_DIR}/include")
    target_compile_definitions(fitsviewer_core PUBLIC FITSVIEWER_HAVE_EDS_MTF=1)
    if(UNIX)
        target_link_libraries(fitsviewer_core PUBLIC m)
    endif()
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

add_executable(fitsviewer
    src/main.cpp
    resources.qrc
)
target_link_libraries(fitsviewer PRIVATE fitsviewer_core)
target_compile_definitions(fitsviewer PRIVATE FITSVIEWER_VERSION="${PROJECT_VERSION}")

# ---- install layout -----------------------------------------------------

install(TARGETS fitsviewer RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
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

    set_tests_properties(algorithms loaders ui mtf PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 300)
endif()

# ---- Debian packaging ----------------------------------------------------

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
set(CPACK_GENERATOR "DEB")
include(CPack)
