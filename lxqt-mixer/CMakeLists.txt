cmake_minimum_required(VERSION 3.18)
project(lxqt-mixer VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC ON)
include(GNUInstallDirs)

find_path(LXQT_PANEL_INCLUDE_DIR ilxqtpanelplugin.h
    PATH_SUFFIXES lxqt)
if(NOT LXQT_PANEL_INCLUDE_DIR)
    message(WARNING "lxqt-panel headers not found: skipping lxqt-mixer")
    return()
endif()
find_package(Qt6 REQUIRED COMPONENTS Widgets DBus LinguistTools)
add_library(lxqt-mixer MODULE src/backend.cpp src/plugin.cpp)
qt_add_translations(lxqt-mixer
    TS_FILES translations/lxqt-mixer_en.ts translations/lxqt-mixer_es.ts translations/lxqt-mixer_pt.ts
        translations/lxqt-mixer_ca.ts translations/lxqt-mixer_ja.ts translations/lxqt-mixer_ko.ts
    RESOURCE_PREFIX "/lxqt-mixer/i18n")
target_include_directories(lxqt-mixer PRIVATE ${LXQT_PANEL_INCLUDE_DIR})
target_link_libraries(lxqt-mixer PRIVATE Qt6::Widgets Qt6::DBus)
install(TARGETS lxqt-mixer DESTINATION ${CMAKE_INSTALL_LIBDIR}/lxqt-panel)
install(FILES lxqt-mixer.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/lxqt/lxqt-panel)
