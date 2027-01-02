cmake_minimum_required(VERSION 3.16)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" LMP_VERSION_FILE)
string(STRIP "${LMP_VERSION_FILE}" LMP_VERSION_FILE)
project(lmp VERSION ${LMP_VERSION_FILE} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Wno-unused-parameter)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Network Sql Concurrent DBus Test)
find_package(PkgConfig REQUIRED)
pkg_check_modules(GST REQUIRED IMPORTED_TARGET gstreamer-1.0)
pkg_check_modules(GST_VIDEO REQUIRED IMPORTED_TARGET gstreamer-video-1.0 gstreamer-app-1.0 gstreamer-pbutils-1.0)
pkg_check_modules(TAGLIB REQUIRED IMPORTED_TARGET taglib)
pkg_check_modules(DAV1D REQUIRED IMPORTED_TARGET dav1d)

include(GNUInstallDirs)

set(LMP_CORE_SOURCES
    src/core/Naming.cpp
    src/core/Playlists.cpp
    src/core/PlaylistResolve.cpp
    src/core/Manifest.cpp
    src/core/SyncPlan.cpp
    src/core/SyncExecute.cpp
    src/core/SyncLog.cpp
    src/core/Vehicle.cpp
    src/core/Paths.cpp
    src/core/DeviceProbe.cpp
    src/core/UsbReformat.cpp
    src/core/TagReader.cpp
    src/core/Scanner.cpp
    src/core/Database.cpp
    src/core/CoverArt.cpp
    src/core/Metadata.cpp
    src/core/Visualizer.cpp
    src/core/Dlna.cpp
    src/core/CastSession.cpp
    src/core/StreamServer.cpp
    src/core/Settings.cpp
    src/core/CdRip.cpp
    src/core/MediaLibrary.cpp
    src/core/Session.cpp
)

add_library(lmp-core STATIC ${LMP_CORE_SOURCES})
target_include_directories(lmp-core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src/core")
target_link_libraries(lmp-core PUBLIC Qt6::Core Qt6::Network Qt6::Sql PkgConfig::TAGLIB PRIVATE PkgConfig::GST_VIDEO)
target_compile_definitions(lmp-core PUBLIC LMP_VERSION="${PROJECT_VERSION}")

set(LMP_APP_SOURCES
    src/app/main.cpp
    src/app/PlaybackEngine.cpp src/app/Av1Decoder.cpp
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
    src/app/UDisksReformat.cpp
    src/app/Mpris.cpp
    data/lmp.qrc
)

add_executable(lmp ${LMP_APP_SOURCES})
target_link_libraries(lmp PRIVATE lmp-core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Concurrent Qt6::DBus PkgConfig::GST PkgConfig::GST_VIDEO PkgConfig::DAV1D)
target_compile_definitions(lmp PRIVATE LMP_VERSION="${PROJECT_VERSION}")

add_library(lmp-fail-reorder-moveback MODULE tests/fail_reorder_moveback.c)
set_target_properties(lmp-fail-reorder-moveback PROPERTIES
    PREFIX ""
    C_STANDARD 11
    AUTOMOC OFF
    AUTOUIC OFF
    AUTORCC OFF
)
target_link_libraries(lmp-fail-reorder-moveback PRIVATE ${CMAKE_DL_LIBS})

add_executable(lmp-reorder-moveback-check tests/reorder_moveback_check.cpp)
target_link_libraries(lmp-reorder-moveback-check PRIVATE lmp-core Qt6::Core)
add_dependencies(lmp-reorder-moveback-check lmp-fail-reorder-moveback)

add_executable(lmp-tests tests/test_main.cpp src/app/PlaybackEngine.cpp src/app/Av1Decoder.cpp)
target_include_directories(lmp-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/app")
target_link_libraries(lmp-tests PRIVATE lmp-core Qt6::Test Qt6::Gui PkgConfig::GST PkgConfig::GST_VIDEO PkgConfig::DAV1D)
target_compile_definitions(lmp-tests PRIVATE
    LMP_VERSION="${PROJECT_VERSION}"
    LMP_FAIL_REORDER_MOVEBACK_LIB="$<TARGET_FILE:lmp-fail-reorder-moveback>"
    LMP_REORDER_MOVEBACK_CHECK="$<TARGET_FILE:lmp-reorder-moveback-check>"
)
add_dependencies(lmp-tests lmp-fail-reorder-moveback lmp-reorder-moveback-check)

enable_testing()
add_test(NAME lmp-tests COMMAND lmp-tests)
set_tests_properties(lmp-tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
find_package(Python3 COMPONENTS Interpreter REQUIRED)
add_test(NAME lmp-log-routing COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_lmp_log.py)

install(TARGETS lmp RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/man/lmp.1" "${CMAKE_CURRENT_BINARY_DIR}/man/lmp.1" @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/man/lmp.1" DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)
install(FILES data/firewalld/lmp.xml DESTINATION lib/firewalld/services)
install(FILES data/lmp.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES data/icons/hicolor/scalable/apps/com.zwiegnet.lmp.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES data/lmp.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
foreach(LMP_ICON_SIZE 16 22 24 32 48 64 128 256 512)
    install(FILES data/icons/hicolor/${LMP_ICON_SIZE}x${LMP_ICON_SIZE}/apps/com.zwiegnet.lmp.png
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${LMP_ICON_SIZE}x${LMP_ICON_SIZE}/apps)
endforeach()
