cmake_minimum_required(VERSION 3.16)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" LMP_VERSION_FILE)
string(STRIP "${LMP_VERSION_FILE}" LMP_VERSION_FILE)
project(lmp VERSION ${LMP_VERSION_FILE} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Wno-unused-parameter)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Network Sql Concurrent DBus WebEngineWidgets Test)
find_package(Qt6Keychain REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(GST REQUIRED IMPORTED_TARGET gstreamer-1.0)
pkg_check_modules(GST_VIDEO REQUIRED IMPORTED_TARGET gstreamer-video-1.0 gstreamer-app-1.0 gstreamer-pbutils-1.0)
pkg_check_modules(TAGLIB REQUIRED IMPORTED_TARGET taglib)

include(GNUInstallDirs)

set(LMP_CORE_SOURCES
    src/core/Naming.cpp
    src/core/Playlists.cpp
    src/core/PlaylistResolve.cpp
    src/core/Manifest.cpp
    src/core/SyncPlan.cpp
    src/core/SyncExecute.cpp
    src/core/Vehicle.cpp
    src/core/Paths.cpp
    src/core/DeviceProbe.cpp
    src/core/TagReader.cpp
    src/core/Scanner.cpp
    src/core/Database.cpp
    src/core/CoverArt.cpp
    src/core/Metadata.cpp
    src/core/Visualizer.cpp
    src/core/Dlna.cpp
    src/core/StreamServer.cpp
    src/core/Settings.cpp
    src/core/CdRip.cpp
    src/core/MediaLibrary.cpp
    src/core/Session.cpp
    src/core/YouTubeSync.cpp
    src/core/GoogleClient.cpp
    src/core/GoogleStore.cpp
)

add_library(lmp-core STATIC ${LMP_CORE_SOURCES})
target_include_directories(lmp-core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src/core")
target_link_libraries(lmp-core PUBLIC Qt6::Core Qt6::Network Qt6::Sql PkgConfig::TAGLIB)
target_compile_definitions(lmp-core PUBLIC LMP_VERSION="${PROJECT_VERSION}")

set(LMP_GOOGLE_CLIENT_ID "" CACHE STRING "Built-in Google OAuth desktop client id, injected at build time")
set(LMP_GOOGLE_CLIENT_SECRET "" CACHE STRING "Built-in Google OAuth desktop client secret, injected at build time")
mark_as_advanced(LMP_GOOGLE_CLIENT_ID LMP_GOOGLE_CLIENT_SECRET)
string(REPLACE "\\" "\\\\" LMP_GOOGLE_CLIENT_ID_ESCAPED "${LMP_GOOGLE_CLIENT_ID}")
string(REPLACE "\"" "\\\"" LMP_GOOGLE_CLIENT_ID_ESCAPED "${LMP_GOOGLE_CLIENT_ID_ESCAPED}")
string(REPLACE "\\" "\\\\" LMP_GOOGLE_CLIENT_SECRET_ESCAPED "${LMP_GOOGLE_CLIENT_SECRET}")
string(REPLACE "\"" "\\\"" LMP_GOOGLE_CLIENT_SECRET_ESCAPED "${LMP_GOOGLE_CLIENT_SECRET_ESCAPED}")
configure_file(src/app/GoogleCredentials.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/GoogleCredentials.h" @ONLY)

set(LMP_APP_SOURCES
    src/app/main.cpp
    src/app/PlaybackEngine.cpp
    src/app/TransportBar.cpp
    src/app/Dialogs.cpp
    src/app/OptionsDialog.cpp
    src/app/CoverArtService.cpp
    src/app/MetadataService.cpp
    src/app/NowPlayingView.cpp
    src/app/AlbumStrip.cpp
    src/app/PlaylistFixDialog.cpp
    src/app/Thumbnails.cpp
    src/app/MainWindow.cpp
    src/app/Mpris.cpp
    src/app/GoogleSession.cpp
    src/app/YouTubeView.cpp
    src/app/KeychainStore.cpp
    data/lmp.qrc
)

add_executable(lmp ${LMP_APP_SOURCES})
target_include_directories(lmp PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(lmp PRIVATE lmp-core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::WebEngineWidgets Qt6::Concurrent Qt6::DBus Qt6Keychain::Qt6Keychain PkgConfig::GST PkgConfig::GST_VIDEO)
file(RELATIVE_PATH LMP_BIN_TO_PRIVATE "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}/lmp")
set_target_properties(lmp PROPERTIES
    INSTALL_RPATH "\$ORIGIN/${LMP_BIN_TO_PRIVATE}"
    INSTALL_RPATH_USE_LINK_PATH FALSE
    BUILD_WITH_INSTALL_RPATH FALSE)
target_link_options(lmp PRIVATE "LINKER:--enable-new-dtags")
target_compile_definitions(lmp PRIVATE LMP_VERSION="${PROJECT_VERSION}" "LMP_PRIVATE_RUNTIME=\"${CMAKE_INSTALL_FULL_LIBDIR}/lmp\"")

add_executable(lmp-tests tests/test_main.cpp src/app/PlaybackEngine.cpp)
target_include_directories(lmp-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/app")
target_link_libraries(lmp-tests PRIVATE lmp-core Qt6::Test Qt6::Gui PkgConfig::GST PkgConfig::GST_VIDEO)
target_compile_definitions(lmp-tests PRIVATE LMP_VERSION="${PROJECT_VERSION}")

enable_testing()
add_test(NAME lmp-tests COMMAND lmp-tests)
set_tests_properties(lmp-tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

install(TARGETS lmp RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES man/lmp.1 DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)
install(FILES data/firewalld/lmp.xml DESTINATION lib/firewalld/services)
install(FILES data/lmp.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES data/icons/hicolor/scalable/apps/com.zwiegnet.lmp.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES data/lmp.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
foreach(LMP_ICON_SIZE 16 22 24 32 48 64 128 256 512)
    install(FILES data/icons/hicolor/${LMP_ICON_SIZE}x${LMP_ICON_SIZE}/apps/com.zwiegnet.lmp.png
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${LMP_ICON_SIZE}x${LMP_ICON_SIZE}/apps)
endforeach()
