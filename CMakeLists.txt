cmake_minimum_required(VERSION 3.13)
project(MacOS9Video C)
set(CMAKE_C_STANDARD 99)
add_compile_options(-Wno-multichar -Wall)

add_application(MonitorCheck check/monitorcheck.c TYPE "APPL" CREATOR "MonC")
target_link_libraries(MonitorCheck NameRegistryLib)

# the driver as an ndrv: no runtime library, linked as classicvirtio does (driver/ndrv.lds, MIT)
foreach(output "" "2")
    add_library(snowy${output} SHARED driver/snowy.c)
    target_compile_options(snowy${output} PRIVATE -Os -ffunction-sections -fdata-sections -fno-builtin -fno-tree-loop-distribute-patterns --param=min-pagesize=0)
    if(output)
        target_sources(snowy2 PRIVATE driver/modes.c)
        target_compile_definitions(snowy2 PRIVATE SECOND_OUTPUT)
    endif()
    set_target_properties(snowy${output} PROPERTIES
        LINK_FLAGS "-T ${CMAKE_CURRENT_SOURCE_DIR}/driver/ndrv.lds -Wl,-bE:${CMAKE_CURRENT_SOURCE_DIR}/driver/ndrv.exp -Wl,--gc-sections -Wl,--gc-keep-exported")
    target_link_libraries(snowy${output} DriverServicesLib NameRegistryLib VideoServicesLib PCILib)
    add_custom_command(OUTPUT snowy${output}.pef COMMAND ${MAKE_PEF} libsnowy${output}.so -o snowy${output}.pef DEPENDS snowy${output})
    add_custom_target(snowy${output}pef ALL DEPENDS snowy${output}.pef)
endforeach()

# the extension Monitor Support: a 68K INIT (built before, see extension/CMakeLists.txt) that loads this PowerPC
# part; tools/mkext.py puts them together with the two drivers
foreach(kind "" "Emulator")
    set(lib monitor${kind})
    add_library(${lib} SHARED extension/monitor.c)
    target_compile_options(${lib} PRIVATE -Os -ffunction-sections -fdata-sections -fno-builtin -fno-tree-loop-distribute-patterns --param=min-pagesize=0)
    if(kind)
        target_compile_definitions(${lib} PRIVATE MONITOR_SUPPORT_EMULATOR)
    endif()
    set_target_properties(${lib} PROPERTIES
        LINK_FLAGS "-T ${CMAKE_CURRENT_SOURCE_DIR}/driver/ndrv.lds -Wl,-bE:${CMAKE_CURRENT_SOURCE_DIR}/extension/monitor.exp -Wl,--gc-sections -Wl,--gc-keep-exported")
    target_link_libraries(${lib} NameRegistryLib InterfaceLib)
    add_custom_command(OUTPUT monitor${kind}.pef COMMAND ${MAKE_PEF} lib${lib}.so -o monitor${kind}.pef DEPENDS ${lib})
    add_custom_target(${lib}pef ALL DEPENDS monitor${kind}.pef)
endforeach()
