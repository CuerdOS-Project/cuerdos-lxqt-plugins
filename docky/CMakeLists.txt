cmake_minimum_required(VERSION 3.19)
project(lxqt-docky LANGUAGES C CXX)
include(GNUInstallDirs)

set(LXQT_PANEL_SOURCE "" CACHE PATH "lxqt-panel source tree, if headers are not installed")
find_path(PANEL_INCLUDE ilxqtpanelplugin.h
    HINTS ${LXQT_PANEL_SOURCE}/panel
    PATH_SUFFIXES lxqt)
if(NOT PANEL_INCLUDE)
    message(WARNING "lxqt-panel headers not found: skipping docky")
    return()
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets WaylandClient LinguistTools)
find_package(Qt6Xdg REQUIRED)
find_package(KF6WindowSystem REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(WAYLAND REQUIRED IMPORTED_TARGET wayland-client)
pkg_check_modules(XCB REQUIRED IMPORTED_TARGET xcb xcb-composite)
set(EXT /usr/share/wayland-protocols/staging)


set(WLR_XML ${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-foreign-toplevel-management-unstable-v1.xml
    CACHE FILEPATH "wlr foreign toplevel protocol")

add_library(docky MODULE backend.cpp capture.cpp config.cpp docky.cpp popup.cpp trash.cpp)
qt6_generate_wayland_protocol_client_sources(docky FILES ${WLR_XML}
    ${EXT}/ext-foreign-toplevel-list/ext-foreign-toplevel-list-v1.xml
    ${EXT}/ext-image-capture-source/ext-image-capture-source-v1.xml
    ${EXT}/ext-image-copy-capture/ext-image-copy-capture-v1.xml)
qt_add_translations(docky TS_FILES 
    i18n/docky_en.ts i18n/docky_es.ts i18n/docky_pt.ts i18n/docky_ca.ts i18n/docky_ja.ts i18n/docky_ko.ts
    RESOURCE_PREFIX /docky/i18n)
target_include_directories(docky PRIVATE ${PANEL_INCLUDE})
target_link_libraries(docky PRIVATE
    Qt6::Widgets Qt6::WaylandClient Qt6Xdg KF6::WindowSystem PkgConfig::WAYLAND PkgConfig::XCB)

install(TARGETS docky LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/lxqt-panel)
install(FILES docky.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/lxqt/lxqt-panel)
