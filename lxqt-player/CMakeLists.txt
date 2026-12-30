cmake_minimum_required(VERSION 3.18)
project(lxqt-player VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC ON)
include(GNUInstallDirs)

find_path(LXQT_PANEL_INCLUDE_DIR ilxqtpanelplugin.h
    PATH_SUFFIXES lxqt)
if(NOT LXQT_PANEL_INCLUDE_DIR)
    message(WARNING "lxqt-panel headers not found: skipping lxqt-player")
    return()
endif()
find_package(Qt6 REQUIRED COMPONENTS Widgets DBus Network LinguistTools)
add_library(lxqt-player MODULE src/backend.cpp src/player.cpp src/plugin.cpp)
qt_add_translations(lxqt-player
    TS_FILES translations/lxqt-player_en.ts translations/lxqt-player_es.ts translations/lxqt-player_pt.ts
        translations/lxqt-player_ca.ts translations/lxqt-player_ja.ts translations/lxqt-player_ko.ts
    RESOURCE_PREFIX "/lxqt-player/i18n")
target_include_directories(lxqt-player PRIVATE ${LXQT_PANEL_INCLUDE_DIR})
target_link_libraries(lxqt-player PRIVATE Qt6::Widgets Qt6::DBus Qt6::Network)
install(TARGETS lxqt-player DESTINATION ${CMAKE_INSTALL_LIBDIR}/lxqt-panel)
install(FILES lxqt-player.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/lxqt/lxqt-panel)
