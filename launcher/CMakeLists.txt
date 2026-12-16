# The PC launcher: profiles, the game's live log, news and setting up the game files from the player's own dumps.
# It is built with the Qt that tools/build/qt.py installs into build/qt.

file(READ "${CMAKE_SOURCE_DIR}/tools/build/qt.json" LCE_QT_PINS)
string(JSON LCE_QT_VERSION GET "${LCE_QT_PINS}" version)
if(WIN32)
  set(LCE_QT_HOST windows)
elseif(APPLE)
  set(LCE_QT_HOST darwin)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
  set(LCE_QT_HOST linux_arm64)
else()
  set(LCE_QT_HOST linux)
endif()
string(JSON LCE_QT_FOLDER GET "${LCE_QT_PINS}" hosts ${LCE_QT_HOST} folder)
list(APPEND CMAKE_PREFIX_PATH "${CMAKE_SOURCE_DIR}/build/qt/${LCE_QT_VERSION}/${LCE_QT_FOLDER}")

find_package(Qt6 ${LCE_QT_VERSION} QUIET COMPONENTS Widgets Network)
if(NOT Qt6_FOUND)
  message(FATAL_ERROR "Qt ${LCE_QT_VERSION} was not found for the launcher. Run:\n"
                      "  python tools/build/qt.py\n"
                      "or configure with -DLCE_BUILD_LAUNCHER=OFF to build only the game.")
endif()

qt_standard_project_setup()

# The portable unzip reader is part of the project's pinned zlib distribution.
set(minizip "${LCE_THIRD_PARTY}/zlib/contrib/minizip")
add_library(lce_game_archive STATIC "${minizip}/unzip.c" "${minizip}/ioapi.c" GameArchive.cpp)
if(WIN32)
  target_sources(lce_game_archive PRIVATE "${minizip}/iowin32.c")
endif()
target_compile_features(lce_game_archive PRIVATE cxx_std_17)
target_include_directories(lce_game_archive PRIVATE "${minizip}")
target_link_libraries(lce_game_archive PRIVATE Qt6::Widgets lce_zlib)
if(APPLE)
  # Darwin's off_t is already 64-bit; it has no separate *64 stdio symbols.
  target_compile_definitions(lce_game_archive PRIVATE
    fopen64=fopen ftello64=ftello fseeko64=fseeko)
endif()

qt_add_executable(LCERebornLauncher WIN32 MACOSX_BUNDLE
  BlockIcons.cpp
  BuildVersion.cpp
  GameArt.cpp
  GameDownload.cpp
  GameFiles.cpp
  GameLog.cpp
  GameRunner.cpp
  LauncherPaths.cpp
  LiveAccounts.cpp
  LiveCosmeticPack.cpp
  MainWindow.cpp
  NewsTab.cpp
  ProfileDialog.cpp
  ProfilePopup.cpp
  Profiles.cpp
  ProfilesTab.cpp
  ReleaseNotes.cpp
  SetupPage.cpp
  Skins.cpp
  Theme.cpp
  UpdateCheck.cpp
  Widgets.cpp
  main.cpp)

set_source_files_properties("${CMAKE_SOURCE_DIR}/resources/launcher/icon.png" PROPERTIES QT_RESOURCE_ALIAS icon.png)
set_source_files_properties("${CMAKE_SOURCE_DIR}/resources/pc/icon.png" PROPERTIES QT_RESOURCE_ALIAS mark.png)
foreach(mode battle tumble glide)
  set_source_files_properties("${CMAKE_SOURCE_DIR}/resources/pc/minigames/${mode}.png" PROPERTIES QT_RESOURCE_ALIAS "${mode}.png")
endforeach()
qt_add_resources(LCERebornLauncher launcher_resources
  PREFIX /launcher
  FILES "${CMAKE_SOURCE_DIR}/resources/launcher/icon.png" "${CMAKE_SOURCE_DIR}/resources/pc/icon.png"
        "${CMAKE_SOURCE_DIR}/resources/pc/minigames/battle.png"
        "${CMAKE_SOURCE_DIR}/resources/pc/minigames/tumble.png"
        "${CMAKE_SOURCE_DIR}/resources/pc/minigames/glide.png")

add_custom_target(lce_launcher_build_info
  COMMAND "${CMAKE_COMMAND}" -DSOURCE_DIR="${CMAKE_SOURCE_DIR}" -DOUTPUT="${CMAKE_CURRENT_BINARY_DIR}/BuildInfo.hpp"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/BuildInfo.cmake"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/BuildInfo.hpp")
add_dependencies(LCERebornLauncher lce_launcher_build_info)
target_include_directories(LCERebornLauncher PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_SOURCE_DIR}/source")
target_link_libraries(LCERebornLauncher PRIVATE Qt6::Widgets Qt6::Network lce_game_archive)
if(APPLE)
  include("${CMAKE_SOURCE_DIR}/tools/build/macos-updater.cmake")
  target_sources(LCERebornLauncher PRIVATE MacKeychain.cpp)
  target_link_libraries(LCERebornLauncher PRIVATE "-framework Security" "-framework CoreFoundation" "-framework CoreServices")
  set_target_properties(LCERebornLauncher PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/MacInfo.plist.in")
endif()
option(LCE_BUILD_NETWORK_DEVELOPER_TOOLS "Include the network developer menu in non-Debug builds" OFF)
target_compile_definitions(LCERebornLauncher PRIVATE
  $<$<OR:$<CONFIG:Debug>,$<BOOL:${LCE_BUILD_NETWORK_DEVELOPER_TOOLS}>>:LCE_NETWORK_DEVELOPER_TOOLS=1>)
option(LCE_BUILD_NATIVE_LIVE "Build the in-process Live session" ON)
if(LCE_BUILD_NATIVE_LIVE)
  include("${CMAKE_SOURCE_DIR}/tools/build/native-live.cmake")
  if(WIN32)
    set(rtc_runtime "datachannel.dll")
  elseif(UNIX AND NOT APPLE)
    set(rtc_runtime "lib/$<TARGET_SONAME_FILE_NAME:LibDataChannel::LibDataChannel>")
    set_target_properties(LCEReborn PROPERTIES BUILD_RPATH "\$ORIGIN/lib")
  else()
    set(rtc_runtime "$<TARGET_FILE_NAME:LibDataChannel::LibDataChannel>")
  endif()
  add_custom_target(lce_native_live_runtime
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_BINARY_DIR}/lib"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:LibDataChannel::LibDataChannel>"
            "${CMAKE_BINARY_DIR}/${rtc_runtime}" VERBATIM)
  add_dependencies(LCEReborn lce_native_live_runtime)
  set(live_dir "${CMAKE_SOURCE_DIR}/source/live/pc")
  add_library(lce_native_live STATIC "${live_dir}/PcNativeLive.cpp" "${live_dir}/LiveApi.cpp"
              "${live_dir}/LiveWorlds.cpp" "${live_dir}/LiveIce.cpp" "${live_dir}/LiveProfile.cpp" "${live_dir}/LiveMapping.cpp" LiveCosmeticPack.cpp)
  target_link_libraries(lce_native_live PRIVATE LibDataChannel::LibDataChannel libminiupnpc-static Qt6::Gui)
  target_include_directories(lce_native_live PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
  target_compile_features(lce_native_live PRIVATE cxx_std_17)
  target_link_libraries(lce_native_live PRIVATE Qt6::Core Qt6::Network)
  target_link_libraries(LCEReborn PRIVATE lce_native_live)
  target_compile_definitions(LCEReborn PRIVATE LCE_NATIVE_LIVE=1)
  target_compile_definitions(LCERebornLauncher PRIVATE LCE_NATIVE_LIVE=1)
endif()

if(APPLE AND NOT LCE_BUILD_NATIVE_LIVE)
  message(FATAL_ERROR "The macOS client requires LCE_BUILD_NATIVE_LIVE=ON")
endif()

option(LCE_BUILD_LIVE_JOIN_TESTS "Build standalone Live join URL and local IPC checks" OFF)
if(LCE_BUILD_LIVE_JOIN_TESTS AND LCE_BUILD_NATIVE_LIVE)
  add_executable(LCERebornNativeLiveTest "${CMAKE_SOURCE_DIR}/tools/tests/native_live_test.cpp")
  target_include_directories(LCERebornNativeLiveTest PRIVATE "${CMAKE_SOURCE_DIR}/source")
  target_link_libraries(LCERebornNativeLiveTest PRIVATE lce_native_live Qt6::Core Qt6::Network)
endif()
if(LCE_BUILD_LIVE_JOIN_TESTS)
  add_executable(LCERebornLiveJoinUrlTest "${CMAKE_SOURCE_DIR}/tools/tests/live_join_test.cpp")
  target_link_libraries(LCERebornLiveJoinUrlTest PRIVATE Qt6::Core)
  if(APPLE)
    target_link_libraries(LCERebornLiveJoinUrlTest PRIVATE "-framework CoreServices")
  endif()
  add_executable(LCERebornLiveJoinIpcTest "${CMAKE_SOURCE_DIR}/tools/tests/live_join_ipc_test.cpp")
  target_link_libraries(LCERebornLiveJoinIpcTest PRIVATE Qt6::Core Qt6::Network)
  if(APPLE)
    target_link_libraries(LCERebornLiveJoinIpcTest PRIVATE "-framework CoreServices")
    add_executable(LCERebornMacKeychainTest "${CMAKE_SOURCE_DIR}/tools/tests/mac_keychain_test.cpp" MacKeychain.cpp)
    target_link_libraries(LCERebornMacKeychainTest PRIVATE Qt6::Core "-framework Security" "-framework CoreFoundation")
    set_target_properties(LCERebornMacKeychainTest PROPERTIES CXX_STANDARD 17)
    add_executable(LCERebornMacOpenUrlTest "${CMAKE_SOURCE_DIR}/tools/tests/mac_open_url_test.cpp")
    target_link_libraries(LCERebornMacOpenUrlTest PRIVATE Qt6::Widgets "-framework CoreServices")
    set_target_properties(LCERebornMacOpenUrlTest PROPERTIES CXX_STANDARD 17)
  endif()
  set_target_properties(LCERebornLiveJoinUrlTest LCERebornLiveJoinIpcTest PROPERTIES
    CXX_STANDARD 17 RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
endif()
option(LCE_BUILD_GAME_DOWNLOAD_TESTS "Build the isolated game download/import integration check" OFF)
option(LCE_BUILD_LIVE_UI_TESTS "Build isolated Live profile card rendering checks" OFF)
option(LCE_BUILD_PROFILE_TESTS "Build launcher profile/account regression checks" OFF)
option(LCE_BUILD_RELEASE_NOTES_TESTS "Build launcher release notes rendering checks" OFF)
if(LCE_BUILD_RELEASE_NOTES_TESTS)
  add_executable(LCERebornReleaseNotesTest "${CMAKE_SOURCE_DIR}/tools/tests/release_notes_test.cpp" ReleaseNotes.cpp)
  target_link_libraries(LCERebornReleaseNotesTest PRIVATE Qt6::Gui)
  set_target_properties(LCERebornReleaseNotesTest PROPERTIES
    CXX_STANDARD 17 RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
endif()
if(LCE_BUILD_PROFILE_TESTS)
  add_executable(LCERebornProfileAccountsTest "${CMAKE_SOURCE_DIR}/tools/tests/profile_accounts_test.cpp"
    Profiles.cpp LiveAccounts.cpp ProfileDialog.cpp Widgets.cpp Theme.cpp GameArt.cpp LauncherPaths.cpp)
  target_link_libraries(LCERebornProfileAccountsTest PRIVATE Qt6::Widgets Qt6::Network)
  if(APPLE)
    target_sources(LCERebornProfileAccountsTest PRIVATE MacKeychain.cpp)
    target_link_libraries(LCERebornProfileAccountsTest PRIVATE "-framework Security" "-framework CoreFoundation")
  endif()
  if(WIN32)
    target_link_libraries(LCERebornProfileAccountsTest PRIVATE crypt32)
  endif()
  set_target_properties(LCERebornProfileAccountsTest PROPERTIES
    CXX_STANDARD 17 RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
endif()
if(LCE_BUILD_LIVE_UI_TESTS)
  add_executable(LCERebornProfileAvatarTest "${CMAKE_SOURCE_DIR}/tools/tests/profile_avatar_test.cpp"
    Skins.cpp Profiles.cpp LiveAccounts.cpp LiveCosmeticPack.cpp LauncherPaths.cpp)
  target_link_libraries(LCERebornProfileAvatarTest PRIVATE Qt6::Widgets Qt6::Network)
  if(APPLE)
    target_sources(LCERebornProfileAvatarTest PRIVATE MacKeychain.cpp)
    target_link_libraries(LCERebornProfileAvatarTest PRIVATE "-framework Security" "-framework CoreFoundation")
  endif()
  if(WIN32)
    target_link_libraries(LCERebornProfileAvatarTest PRIVATE crypt32)
  endif()
  set_target_properties(LCERebornProfileAvatarTest PROPERTIES
    CXX_STANDARD 17 RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
  add_executable(LCERebornProfileCardTest "${CMAKE_SOURCE_DIR}/tools/tests/profile_card_test.cpp"
    Widgets.cpp Theme.cpp GameArt.cpp LauncherPaths.cpp)
  target_link_libraries(LCERebornProfileCardTest PRIVATE Qt6::Widgets)
  set_target_properties(LCERebornProfileCardTest PROPERTIES
    CXX_STANDARD 17 RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
endif()
if(LCE_BUILD_GAME_DOWNLOAD_TESTS)
  add_executable(LCERebornGameFilesTest "${CMAKE_SOURCE_DIR}/tools/tests/game_files_test.cpp"
    GameDownload.cpp GameFiles.cpp)
  target_link_libraries(LCERebornGameFilesTest PRIVATE Qt6::Widgets Qt6::Network lce_game_archive)
  target_include_directories(LCERebornGameFilesTest PRIVATE "${CMAKE_SOURCE_DIR}/source")
  target_compile_definitions(LCERebornGameFilesTest PRIVATE LCE_INSTALLER_LOOPBACK_TEST=1)
  set_target_properties(LCERebornGameFilesTest PROPERTIES
    CXX_STANDARD 17 RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
  add_executable(LCERebornSetupPageTest "${CMAKE_SOURCE_DIR}/tools/tests/setup_page_test.cpp"
    SetupPage.cpp GameDownload.cpp GameFiles.cpp Widgets.cpp Theme.cpp GameArt.cpp)
  target_link_libraries(LCERebornSetupPageTest PRIVATE Qt6::Widgets Qt6::Network lce_game_archive)
  target_include_directories(LCERebornSetupPageTest PRIVATE "${CMAKE_SOURCE_DIR}/source")
  set_target_properties(LCERebornSetupPageTest PROPERTIES
    CXX_STANDARD 17 RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
  qt_add_resources(LCERebornSetupPageTest launcher_setup_test_resources PREFIX /launcher
    FILES "${CMAKE_SOURCE_DIR}/resources/launcher/icon.png" "${CMAKE_SOURCE_DIR}/resources/pc/icon.png")
endif()
set_target_properties(LCERebornLauncher PROPERTIES
  CXX_STANDARD 17
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

if(NOT LCE_BUILD_NATIVE_LIVE)
  add_custom_command(TARGET LCERebornLauncher POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_SOURCE_DIR}/live" "$<TARGET_FILE_DIR:LCERebornLauncher>/live")
endif()
if(APPLE)
  set(launcher_resources_dir "$<TARGET_BUNDLE_CONTENT_DIR:LCERebornLauncher>/Resources")
else()
  set(launcher_resources_dir "$<TARGET_FILE_DIR:LCERebornLauncher>")
endif()
add_custom_command(TARGET LCERebornLauncher POST_BUILD
  COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_SOURCE_DIR}/resources/pc" "${launcher_resources_dir}/resources")

if(WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_sources(LCERebornLauncher PRIVATE PartialUpdate.cpp PartialUpdateDownload.cpp)
  target_link_libraries(LCERebornLauncher PRIVATE lce_zlib)
  option(LCE_BUILD_PARTIAL_UPDATE_TESTS "Build the isolated update transfer test" OFF)
  if(LCE_BUILD_PARTIAL_UPDATE_TESTS)
    add_executable(LCERebornUpdateTransferTest "${CMAKE_SOURCE_DIR}/tools/tests/partial_update_transfer.cpp"
      PartialUpdate.cpp PartialUpdateDownload.cpp)
    target_link_libraries(LCERebornUpdateTransferTest PRIVATE Qt6::Core Qt6::Network lce_zlib)
    set_target_properties(LCERebornUpdateTransferTest PROPERTIES CXX_STANDARD 17
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
  endif()
endif()

if(WIN32)
  add_executable(LCERebornUpdateHelper WIN32 UpdateHelper.cpp PartialUpdate.cpp)
  target_compile_definitions(LCERebornUpdateHelper PRIVATE UNICODE _UNICODE)
  target_link_libraries(LCERebornUpdateHelper PRIVATE shell32 Qt6::Core lce_zlib)
  set_target_properties(LCERebornUpdateHelper PROPERTIES CXX_STANDARD 17
    QT_NO_ENTRYPOINT TRUE
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
  set(embedded_helper "${CMAKE_CURRENT_BINARY_DIR}/LCERebornUpdateHelper.exe")
  add_custom_command(OUTPUT "${embedded_helper}"
    COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:LCERebornUpdateHelper>" "${embedded_helper}"
    DEPENDS LCERebornUpdateHelper
    VERBATIM)
  qt_add_resources(LCERebornLauncher update_helper
    PREFIX /updater BASE "${CMAKE_CURRENT_BINARY_DIR}" FILES "${embedded_helper}")
  target_link_libraries(LCERebornLauncher PRIVATE winmm shell32)
  set(LCE_LAUNCHER_ICON "${CMAKE_SOURCE_DIR}/resources/launcher/icon.ico")
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/LCERebornLauncher.rc" "1 ICON \"${LCE_LAUNCHER_ICON}\"\n")
  target_sources(LCERebornLauncher PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/LCERebornLauncher.rc")
  set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/LCERebornLauncher.rc" PROPERTIES
    OBJECT_DEPENDS "${LCE_LAUNCHER_ICON}")

  get_target_property(LCE_QMAKE Qt6::qmake IMPORTED_LOCATION)
  get_filename_component(LCE_QT_BIN "${LCE_QMAKE}" DIRECTORY)
  add_custom_command(TARGET LCERebornLauncher POST_BUILD
    COMMAND "${LCE_QT_BIN}/windeployqt.exe" --no-translations --no-compiler-runtime --no-system-d3d-compiler
            --no-system-dxc-compiler --no-opengl-sw --no-quick-import --verbose 0 "$<TARGET_FILE:LCERebornLauncher>")
elseif(NOT APPLE)
  # The Linux package keeps Qt's libraries in lib/ beside the launcher (tools/package_pc.py).
  set_target_properties(LCERebornLauncher PROPERTIES BUILD_RPATH "\$ORIGIN/lib")
endif()
