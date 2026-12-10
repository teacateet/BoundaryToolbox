cmake_minimum_required(VERSION 3.25)
project(brt_steam_link LANGUAGES CXX)
if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Windows x64 required")
endif()
include(deps/cmake/Steamworks.cmake)
add_executable(brt-steam-link main.cpp
  src/network/vpn/heartbeat_manager.cpp src/network/vpn/ip_negotiator.cpp
  src/network/vpn/node_identity.cpp src/network/vpn/sha256.cpp
  src/platform/tun/tun_windows.cpp src/platform/tun/windows_network_config.cpp
  src/integrations/steam/steam_vpn_bridge.cpp src/integrations/steam/steam_vpn_networking_manager.cpp
  src/integrations/steam/vpn_message_handler.cpp)
set_property(TARGET brt-steam-link PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_compile_features(brt-steam-link PRIVATE cxx_std_23)
target_compile_definitions(brt-steam-link PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
target_compile_options(brt-steam-link PRIVATE /utf-8 /EHsc)
target_include_directories(brt-steam-link PRIVATE src)
target_link_libraries(brt-steam-link PRIVATE Steamworks::Steamworks iphlpapi ws2_32 rpcrt4)
install(TARGETS brt-steam-link RUNTIME DESTINATION .)
install(FILES ${STEAMWORKS_RUNTIME_LIBRARIES} LICENSE THIRD_PARTY_NOTICES.md DESTINATION .)
