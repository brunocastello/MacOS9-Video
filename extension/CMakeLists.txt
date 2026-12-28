cmake_minimum_required(VERSION 3.16)
project(MonitorSupportLoader C)

# 68K: configure this directory with the m68k Retro68 toolchain. The result is the INIT resource (see ../CMakeLists.txt).
add_executable(MonitorLoader loader.c)
target_compile_definitions(MonitorLoader PRIVATE "LOAD_SELECTOR='MonS'" "LOAD_RESOURCE='MonP'" "LOAD_ENTRY=\"\\pMonitorSupportEntry\"" "LOAD_NAME=\"\\pMonitor Support\"")
set_target_properties(MonitorLoader PROPERTIES OUTPUT_NAME MonitorLoader.flt COMPILE_FLAGS "-Os -ffunction-sections" LINK_FLAGS "-Wl,--mac-flat -Wl,--gc-sections")
