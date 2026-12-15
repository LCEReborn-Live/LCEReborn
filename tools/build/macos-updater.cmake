# Sparkle performs signed archive verification and out-of-process app replacement.
include(FetchContent)
FetchContent_Declare(live_sparkle
  URL https://github.com/sparkle-project/Sparkle/releases/download/2.11.0/Sparkle-2.11.0.tar.xz
  URL_HASH SHA256=34940e60a4f8a0b1c3bcbb8a6ecc15a0708b55d0b667e9a3bfc732df354bb89e
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(live_sparkle)
set(LCE_MACOS_UPDATE_FEED "" CACHE STRING "HTTPS URL of the signed macOS Sparkle appcast")
set(LCE_MACOS_UPDATE_PUBLIC_KEY "" CACHE STRING "Sparkle Ed25519 public key (never the private key)")
set(LCE_MACOS_BUNDLE_VERSION "1.3.9" CACHE STRING "Numeric macOS bundle version used by Sparkle")
if(NOT LCE_MACOS_BUNDLE_VERSION MATCHES "^[0-9]+(\\.[0-9]+)*$")
  message(FATAL_ERROR "LCE_MACOS_BUNDLE_VERSION must be a dotted numeric version")
endif()
if(LCE_MACOS_UPDATE_FEED AND NOT LCE_MACOS_UPDATE_FEED MATCHES "^https://")
  message(FATAL_ERROR "LCE_MACOS_UPDATE_FEED must use HTTPS")
endif()
foreach(value LCE_MACOS_UPDATE_FEED LCE_MACOS_UPDATE_PUBLIC_KEY)
  if("${${value}}" MATCHES "[<>&\"']")
    message(FATAL_ERROR "${value} contains characters that cannot be embedded in the bundle plist")
  endif()
endforeach()
add_library(lce_sparkle SHARED IMPORTED)
set_target_properties(lce_sparkle PROPERTIES
  IMPORTED_LOCATION "${live_sparkle_SOURCE_DIR}/Sparkle.framework/Sparkle"
  INTERFACE_INCLUDE_DIRECTORIES "${live_sparkle_SOURCE_DIR}/Sparkle.framework/Headers"
  FRAMEWORK TRUE)
target_sources(LCERebornLauncher PRIVATE MacUpdater.mm)
set_source_files_properties(MacUpdater.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_link_libraries(LCERebornLauncher PRIVATE lce_sparkle "-framework Cocoa")
add_custom_command(TARGET LCERebornLauncher POST_BUILD
  COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_BUNDLE_DIR:LCERebornLauncher>/Contents/Frameworks"
  COMMAND /usr/bin/ditto "${live_sparkle_SOURCE_DIR}/Sparkle.framework"
    "$<TARGET_BUNDLE_DIR:LCERebornLauncher>/Contents/Frameworks/Sparkle.framework"
  VERBATIM)
