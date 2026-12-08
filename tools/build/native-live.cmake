include(FetchContent)

function(lce_native_live_dependencies)
  set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
  set(CMAKE_AUTOMOC OFF)
  set(CMAKE_AUTOUIC OFF)
  set(UPNPC_BUILD_SHARED OFF)
  set(UPNPC_BUILD_TESTS OFF)
  set(UPNPC_BUILD_SAMPLE OFF)
  set(UPNPC_NO_INSTALL ON)
  FetchContent_Declare(live_miniupnp GIT_REPOSITORY https://github.com/miniupnp/miniupnp.git
    GIT_TAG bf4215a7574f88aa55859db9db00e3ae58cf42d6 SOURCE_SUBDIR miniupnpc)
  FetchContent_MakeAvailable(live_miniupnp)

  find_package(LibDataChannel 0.23.2 EXACT CONFIG QUIET)
  if(NOT TARGET LibDataChannel::LibDataChannel)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
      # The shared libdatachannel links static Mbed TLS archives.
      set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    endif()
    set(ENABLE_PROGRAMS OFF)
    set(ENABLE_TESTING OFF)
    set(MBEDTLS_FATAL_WARNINGS OFF)
    set(DISABLE_PACKAGE_CONFIG_AND_INSTALL OFF)
    set(MBEDTLS_USER_CONFIG_FILE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/native-live-mbedtls.h" CACHE FILEPATH
        "Mbed TLS configuration for Live DataChannels")
    FetchContent_Declare(live_mbedtls GIT_REPOSITORY https://github.com/Mbed-TLS/mbedtls.git
      GIT_TAG e185d7fd85499c8ce5ca2a54f5cf8fe7dbe3f8df)
    FetchContent_MakeAvailable(live_mbedtls)
    add_library(MbedTLS::MbedTLS ALIAS mbedtls)
    set(USE_MBEDTLS ON)
    set(NO_MEDIA ON)
    set(NO_WEBSOCKET ON)
    set(NO_EXAMPLES ON)
    set(NO_TESTS ON)
    set(BUILD_SHARED_LIBS ON)
    FetchContent_Declare(live_datachannel GIT_REPOSITORY https://github.com/paullouisageneau/libdatachannel.git
      GIT_TAG 9e6a13abbb6846c003d817d0387b6706466e2b03 GIT_SUBMODULES deps/libjuice deps/usrsctp deps/plog)
    FetchContent_MakeAvailable(live_datachannel)
  endif()
endfunction()

lce_native_live_dependencies()
